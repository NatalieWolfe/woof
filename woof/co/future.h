#pragma once

#include <coroutine>
#include <exception>
#include <functional>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include "woof/co/scheduler.h"

namespace woof {

template <typename T>
class future;

namespace co_internal {

struct future_access;

// Base promise fields shared by future<T> and future<void>.
struct promise_base {
  std::coroutine_handle<> continuation = std::noop_coroutine();
  co::scheduler* current_scheduler = nullptr;
  std::exception_ptr exception = nullptr;

  struct final_awaiter {
    [[nodiscard]] bool await_ready() const noexcept { return false; }

    template <typename Promise>
    [[nodiscard]] std::coroutine_handle<>
    await_suspend(std::coroutine_handle<Promise> self) const noexcept {
      std::coroutine_handle<> next = self.promise().continuation;
      return next ? next : std::noop_coroutine();
    }

    void await_resume() const noexcept {}
  };

  [[nodiscard]] std::suspend_always initial_suspend() const noexcept {
    return {};
  }

  [[nodiscard]] final_awaiter final_suspend() const noexcept { return {}; }

  void unhandled_exception() noexcept { exception = std::current_exception(); }
};

// Awaiter returned by co_await on woof::future<T>.
template <typename T>
struct future_awaiter {
  using promise_type = typename future<T>::promise_type;

  std::coroutine_handle<promise_type> handle;

  [[nodiscard]] bool await_ready() const noexcept {
    return !handle || handle.done();
  }

  template <typename ParentPromise>
  [[nodiscard]] std::coroutine_handle<>
  await_suspend(std::coroutine_handle<ParentPromise> awaiting) noexcept {
    promise_type& child = handle.promise();
    child.continuation = awaiting;
    if constexpr (requires { awaiting.promise().current_scheduler; }) {
      if (child.current_scheduler == nullptr) {
        child.current_scheduler = awaiting.promise().current_scheduler;
      }
    }
    return handle;
  }

  T await_resume() {
    promise_type& child = handle.promise();
    if (child.exception != nullptr) { std::rethrow_exception(child.exception); }
    if constexpr (!std::is_void_v<T>) { return std::move(*child.value); }
  }
};

struct future_access {
  template <typename T>
  static std::coroutine_handle<typename future<T>::promise_type>
  release_handle(future<T>& fut) noexcept {
    return std::exchange(fut._handle, nullptr);
  }

  template <typename T>
  static std::coroutine_handle<typename future<T>::promise_type>
  handle(const future<T>& fut) noexcept {
    return fut._handle;
  }
};

} // namespace co_internal

/**
 * @brief Lazy, move-only C++23 coroutine return type.
 *
 * @tparam T Result type produced on completion, or void.
 */
template <typename T = void>
class [[nodiscard]] future {
public:
  struct promise_type : co_internal::promise_base {
    std::optional<T> value;

    /**
     * @brief Constructs the future object associated with this promise.
     */
    [[nodiscard]] future get_return_object() noexcept {
      return future{std::coroutine_handle<promise_type>::from_promise(*this)};
    }

    /**
     * @brief Stores the coroutine's co_return value.
     *
     * @param result Value returned from the coroutine body.
     */
    template <typename U>
      requires std::convertible_to<U&&, T>
    void
    return_value(U&& result) noexcept(std::is_nothrow_constructible_v<T, U&&>) {
      value.emplace(std::forward<U>(result));
    }
  };

  using value_type = T;

  future() noexcept = default;

  ~future() {
    if (_handle) { _handle.destroy(); }
  }

  future(const future&) = delete;
  future& operator=(const future&) = delete;

  /**
   * @brief Move-constructs a future, transferring coroutine ownership.
   */
  future(future&& other) noexcept
      : _handle(std::exchange(other._handle, nullptr)) {}

  /**
   * @brief Move-assigns a future, destroying any previously owned frame.
   */
  future& operator=(future&& other) noexcept {
    if (this != &other) {
      if (_handle) { _handle.destroy(); }
      _handle = std::exchange(other._handle, nullptr);
    }
    return *this;
  }

  /**
   * @brief Returns true if this future owns a coroutine handle.
   */
  [[nodiscard]] bool valid() const noexcept { return _handle != nullptr; }

  /**
   * @brief Suspends the caller and transfers execution to this future.
   *
   * @throws std::logic_error If this future is empty or moved-from.
   */
  [[nodiscard]] co_internal::future_awaiter<T> operator co_await() {
    if (!_handle) {
      throw std::logic_error("Cannot co_await an empty future.");
    }
    return co_internal::future_awaiter<T>{_handle};
  }

private:
  friend struct co_internal::future_access;

  explicit future(std::coroutine_handle<promise_type> handle) noexcept
      : _handle(handle) {}

  std::coroutine_handle<promise_type> _handle = nullptr;
};

/**
 * @brief Specialization of future for coroutines returning void.
 */
template <>
class [[nodiscard]] future<void> {
public:
  struct promise_type : co_internal::promise_base {
    /**
     * @brief Constructs the future object associated with this promise.
     */
    [[nodiscard]] future get_return_object() noexcept {
      return future{std::coroutine_handle<promise_type>::from_promise(*this)};
    }

    /**
     * @brief Completes the void coroutine without a value.
     */
    void return_void() noexcept {}
  };

  using value_type = void;

  future() noexcept = default;

  ~future() {
    if (_handle) { _handle.destroy(); }
  }

  future(const future&) = delete;
  future& operator=(const future&) = delete;

  /**
   * @brief Move-constructs a future, transferring coroutine ownership.
   */
  future(future&& other) noexcept
      : _handle(std::exchange(other._handle, nullptr)) {}

  /**
   * @brief Move-assigns a future, destroying any previously owned frame.
   */
  future& operator=(future&& other) noexcept {
    if (this != &other) {
      if (_handle) { _handle.destroy(); }
      _handle = std::exchange(other._handle, nullptr);
    }
    return *this;
  }

  /**
   * @brief Returns true if this future owns a coroutine handle.
   */
  [[nodiscard]] bool valid() const noexcept { return _handle != nullptr; }

  /**
   * @brief Suspends the caller and transfers execution to this future.
   *
   * @throws std::logic_error If this future is empty or moved-from.
   */
  [[nodiscard]] co_internal::future_awaiter<void> operator co_await() {
    if (!_handle) {
      throw std::logic_error("Cannot co_await an empty future.");
    }
    return co_internal::future_awaiter<void>{_handle};
  }

private:
  friend struct co_internal::future_access;

  explicit future(std::coroutine_handle<promise_type> handle) noexcept
      : _handle(handle) {}

  std::coroutine_handle<promise_type> _handle = nullptr;
};

} // namespace woof

namespace woof::co {

namespace _spawn_internal {

// Self-destroying fire-and-forget coroutine driving a spawned future.
struct _spawn_task {
  struct promise_type {
    scheduler* current_scheduler = nullptr;

    _spawn_task get_return_object() noexcept {
      return _spawn_task{
          std::coroutine_handle<promise_type>::from_promise(*this)};
    }

    std::suspend_always initial_suspend() const noexcept { return {}; }

    struct _final_awaiter {
      bool await_ready() const noexcept { return false; }
      void
      await_suspend(std::coroutine_handle<promise_type> self) const noexcept {
        self.destroy();
      }
      void await_resume() const noexcept {}
    };

    _final_awaiter final_suspend() const noexcept { return {}; }
    void return_void() noexcept {}
    void unhandled_exception() noexcept { std::terminate(); }
  };

  std::coroutine_handle<promise_type> handle;
};

template <typename T>
_spawn_task _make_spawn_driver(
    future<T> fut, std::move_only_function<void(std::exception_ptr)> on_error) {
  try {
    if constexpr (std::is_void_v<T>) {
      co_await std::move(fut);
    } else {
      (void)co_await std::move(fut);
    }
  } catch (...) {
    if (on_error) { on_error(std::current_exception()); }
  }
}

} // namespace _spawn_internal

/**
 * @brief Launches a future on sched without blocking the caller.
 *
 * Propagates sched as the active scheduler to fut and any nested co_await
 * calls. Any uncaught exception from fut is forwarded to on_error if provided.
 *
 * @param fut      Valid coroutine future to execute.
 * @param sched    Scheduler on which to run fut.
 * @param on_error Optional callback invoked if fut completes with an exception.
 *
 * @throws std::invalid_argument If fut is empty or moved-from.
 */
template <typename T>
void spawn(
    future<T> fut,
    scheduler& sched = default_scheduler(),
    std::move_only_function<void(std::exception_ptr)> on_error = {}) {
  if (!fut.valid()) {
    throw std::invalid_argument("Cannot spawn an empty future.");
  }

  _spawn_internal::_spawn_task driver =
      _spawn_internal::_make_spawn_driver(std::move(fut), std::move(on_error));
  driver.handle.promise().current_scheduler = &sched;
  sched.schedule(driver.handle);
}

} // namespace woof::co
