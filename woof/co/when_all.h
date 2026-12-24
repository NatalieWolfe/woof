#pragma once

#include <array>
#include <atomic>
#include <coroutine>
#include <cstddef>
#include <exception>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "woof/co/future.h"
#include "woof/co/scheduler.h"

namespace woof::co {

namespace _when_all_internal {

template <typename T>
using _slot_value_t = std::conditional_t<std::is_void_v<T>, std::monostate, T>;

// Self-destroying coroutine running one child future and signaling completion.
struct _child_task {
  struct promise_type {
    scheduler* current_scheduler = nullptr;
    std::atomic<std::size_t>* remaining = nullptr;
    std::coroutine_handle<> continuation = std::noop_coroutine();

    _child_task get_return_object() noexcept {
      return _child_task{
          std::coroutine_handle<promise_type>::from_promise(*this)};
    }

    std::suspend_always initial_suspend() const noexcept { return {}; }

    struct _final_awaiter {
      bool await_ready() const noexcept { return false; }

      std::coroutine_handle<>
      await_suspend(std::coroutine_handle<promise_type> self) const noexcept {
        std::atomic<std::size_t>* rem = self.promise().remaining;
        std::coroutine_handle<> next = self.promise().continuation;
        self.destroy();
        if (rem->fetch_sub(1, std::memory_order_acq_rel) == 1) { return next; }
        return std::noop_coroutine();
      }

      void await_resume() const noexcept {}
    };

    _final_awaiter final_suspend() const noexcept { return {}; }
    void return_void() noexcept {}
    void unhandled_exception() noexcept { std::terminate(); }
  };

  std::coroutine_handle<promise_type> handle;
};

template <typename T, typename ResultSlot>
_child_task _run_child(
    future<T> fut,
    ResultSlot& result_slot,
    std::exception_ptr& exception_slot) {
  try {
    if constexpr (std::is_void_v<T>) {
      co_await std::move(fut);
      result_slot.emplace(std::monostate{});
    } else {
      result_slot.emplace(co_await std::move(fut));
    }
  } catch (...) { exception_slot = std::current_exception(); }
}

template <typename State>
struct _when_all_awaiter {
  State& state;
  std::vector<_child_task> children;

  bool await_ready() const noexcept { return false; }

  template <typename ParentPromise>
  bool await_suspend(std::coroutine_handle<ParentPromise> parent) {
    scheduler* sched = nullptr;
    if constexpr (requires { parent.promise().current_scheduler; }) {
      sched = parent.promise().current_scheduler;
    }
    if (sched == nullptr) { sched = &default_scheduler(); }

    state.continuation = parent;
    state.remaining.store(children.size() + 1, std::memory_order_relaxed);

    for (_child_task& child : children) {
      child.handle.promise().current_scheduler = sched;
      child.handle.promise().remaining = &state.remaining;
      child.handle.promise().continuation = parent;
      sched->schedule(child.handle);
    }

    return state.remaining.fetch_sub(1, std::memory_order_acq_rel) != 1;
  }

  void await_resume() const noexcept {}
};

template <typename... Ts>
struct _tuple_state {
  std::atomic<std::size_t> remaining{0};
  std::coroutine_handle<> continuation = std::noop_coroutine();
  std::tuple<std::optional<_slot_value_t<Ts>>...> results;
  std::array<std::exception_ptr, sizeof...(Ts)> exceptions{};
};

template <typename T>
struct _vector_state {
  explicit _vector_state(std::size_t count)
      : results(count), exceptions(count) {}

  std::atomic<std::size_t> remaining{0};
  std::coroutine_handle<> continuation = std::noop_coroutine();
  std::vector<std::optional<_slot_value_t<T>>> results;
  std::vector<std::exception_ptr> exceptions;
};

template <typename... Ts, std::size_t... Is>
std::vector<_child_task> _build_tuple_children(
    _tuple_state<Ts...>& state,
    std::tuple<future<Ts>...>& futures,
    std::index_sequence<Is...>) {
  std::vector<_child_task> children;
  children.reserve(sizeof...(Ts));
  (children.push_back(_run_child(
       std::move(std::get<Is>(futures)),
       std::get<Is>(state.results),
       state.exceptions[Is])),
   ...);
  return children;
}

template <typename... Ts, std::size_t... Is>
auto _collect_tuple_result(
    _tuple_state<Ts...>& state, std::index_sequence<Is...>) {
  return std::tuple<_slot_value_t<Ts>...>{
      std::move(*std::get<Is>(state.results))...};
}

template <typename... Ts>
future<std::conditional_t<
    (std::is_void_v<Ts> && ...),
    void,
    std::tuple<_slot_value_t<Ts>...>>>
_when_all_tuple_impl(std::tuple<future<Ts>...> futures) {
  _tuple_state<Ts...> state;
  std::vector<_child_task> children =
      _build_tuple_children(state, futures, std::index_sequence_for<Ts...>{});
  co_await _when_all_awaiter<_tuple_state<Ts...>>{state, std::move(children)};

  for (const std::exception_ptr& err : state.exceptions) {
    if (err != nullptr) { std::rethrow_exception(err); }
  }

  if constexpr (!(std::is_void_v<Ts> && ...)) {
    co_return _collect_tuple_result(state, std::index_sequence_for<Ts...>{});
  }
}

template <typename T>
future<std::conditional_t<std::is_void_v<T>, void, std::vector<T>>>
_when_all_vector_impl(std::vector<future<T>> futures) {
  if (futures.empty()) {
    if constexpr (std::is_void_v<T>) {
      co_return;
    } else {
      co_return std::vector<T>{};
    }
  }

  _vector_state<T> state(futures.size());
  std::vector<_child_task> children;
  children.reserve(futures.size());
  for (std::size_t i = 0; i < futures.size(); ++i) {
    children.push_back(_run_child(
        std::move(futures[i]), state.results[i], state.exceptions[i]));
  }

  co_await _when_all_awaiter<_vector_state<T>>{state, std::move(children)};

  for (const std::exception_ptr& err : state.exceptions) {
    if (err != nullptr) { std::rethrow_exception(err); }
  }

  if constexpr (!std::is_void_v<T>) {
    std::vector<T> out;
    out.reserve(state.results.size());
    for (std::optional<T>& item : state.results) {
      out.push_back(std::move(*item));
    }
    co_return out;
  }
}

} // namespace _when_all_internal

/**
 * @brief Returns an immediately completing future<void> for zero arguments.
 */
[[nodiscard]] inline future<void> when_all() {
  co_return;
}

/**
 * @brief Concurrently executes all futures and waits for all to settle.
 *
 * Returns future<void> if every argument is future<void>; otherwise returns
 * future<std::tuple<...>> where future<void> positions map to std::monostate.
 * Waits for every child future to settle before rethrowing the first exception.
 *
 * @param futures Valid coroutine futures to run concurrently.
 *
 * @throws std::invalid_argument If any supplied future is empty or moved-from.
 */
template <typename... Ts>
  requires(sizeof...(Ts) > 0)
[[nodiscard]] auto when_all(future<Ts>... futures) -> future<std::conditional_t<
    (std::is_void_v<Ts> && ...),
    void,
    std::tuple<_when_all_internal::_slot_value_t<Ts>...>>> {
  if ((!futures.valid() || ...)) {
    throw std::invalid_argument("Cannot pass an empty future to when_all.");
  }
  return _when_all_internal::_when_all_tuple_impl<Ts...>(
      std::tuple<future<Ts>...>{std::move(futures)...});
}

/**
 * @brief Concurrently executes a vector of futures and collects their results.
 *
 * Waits for every child future to settle before rethrowing the first exception.
 *
 * @param futures Vector of valid coroutine futures to run concurrently.
 *
 * @throws std::invalid_argument If any future in futures is empty.
 *
 * @return Future yielding a vector of results in input order.
 */
template <typename T>
[[nodiscard]] future<std::vector<T>> when_all(std::vector<future<T>> futures) {
  for (const future<T>& fut : futures) {
    if (!fut.valid()) {
      throw std::invalid_argument("Cannot pass an empty future to when_all.");
    }
  }
  return _when_all_internal::_when_all_vector_impl<T>(std::move(futures));
}

/**
 * @brief Concurrently executes a vector of void futures until all settle.
 *
 * Waits for every child future to settle before rethrowing the first exception.
 *
 * @param futures Vector of valid void futures to run concurrently.
 *
 * @throws std::invalid_argument If any future in futures is empty.
 */
[[nodiscard]] inline future<void> when_all(std::vector<future<void>> futures) {
  for (const future<void>& fut : futures) {
    if (!fut.valid()) {
      throw std::invalid_argument("Cannot pass an empty future to when_all.");
    }
  }
  return _when_all_internal::_when_all_vector_impl<void>(std::move(futures));
}

} // namespace woof::co
