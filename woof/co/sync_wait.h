#pragma once

#include <coroutine>
#include <exception>
#include <optional>
#include <semaphore>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include "woof/co/future.h"
#include "woof/co/scheduler.h"

namespace woof::co {

namespace _sync_wait_internal {

template <typename T>
struct _sync_wait_state {
  std::binary_semaphore done{0};
  std::optional<T> value;
  std::exception_ptr exception = nullptr;
};

template <>
struct _sync_wait_state<void> {
  std::binary_semaphore done{0};
  std::exception_ptr exception = nullptr;
};

// Stack-owned wrapper coroutine that releases the semaphore at final_suspend.
struct _sync_wait_task {
  struct promise_type {
    scheduler* current_scheduler = nullptr;
    std::binary_semaphore* done = nullptr;

    _sync_wait_task get_return_object() noexcept {
      return _sync_wait_task{
          std::coroutine_handle<promise_type>::from_promise(*this)};
    }

    std::suspend_always initial_suspend() const noexcept { return {}; }

    struct _final_awaiter {
      bool await_ready() const noexcept { return false; }

      void
      await_suspend(std::coroutine_handle<promise_type> self) const noexcept {
        if (self.promise().done != nullptr) { self.promise().done->release(); }
      }

      void await_resume() const noexcept {}
    };

    _final_awaiter final_suspend() const noexcept { return {}; }
    void return_void() noexcept {}
    void unhandled_exception() noexcept { std::terminate(); }
  };

  explicit _sync_wait_task(std::coroutine_handle<promise_type> handle) noexcept
      : _handle(handle) {}

  ~_sync_wait_task() {
    if (_handle) { _handle.destroy(); }
  }

  _sync_wait_task(const _sync_wait_task&) = delete;
  _sync_wait_task& operator=(const _sync_wait_task&) = delete;
  _sync_wait_task(_sync_wait_task&&) = delete;
  _sync_wait_task& operator=(_sync_wait_task&&) = delete;

  std::coroutine_handle<promise_type> handle() const noexcept {
    return _handle;
  }

private:
  std::coroutine_handle<promise_type> _handle = nullptr;
};

template <typename T>
_sync_wait_task
_make_sync_wait_task(future<T> fut, _sync_wait_state<T>& state) {
  try {
    if constexpr (std::is_void_v<T>) {
      co_await std::move(fut);
    } else {
      state.value.emplace(co_await std::move(fut));
    }
  } catch (...) { state.exception = std::current_exception(); }
}

} // namespace _sync_wait_internal

/**
 * @brief Executes fut on sched and blocks the calling thread until completion.
 *
 * Propagates sched to fut and any nested co_await expressions. Rethrows any
 * exception raised by fut.
 *
 * @param fut   Valid coroutine future to execute and await.
 * @param sched Scheduler on which to run fut (defaults to default_scheduler()).
 *
 * @throws std::invalid_argument If fut is empty or moved-from.
 *
 * @return Result produced by fut, or void.
 */
template <typename T>
T sync_wait(future<T> fut, scheduler& sched = default_scheduler()) {
  if (!fut.valid()) {
    throw std::invalid_argument("Cannot sync_wait on an empty future.");
  }

  _sync_wait_internal::_sync_wait_state<T> state;
  _sync_wait_internal::_sync_wait_task task =
      _sync_wait_internal::_make_sync_wait_task(std::move(fut), state);
  task.handle().promise().current_scheduler = &sched;
  task.handle().promise().done = &state.done;

  sched.schedule(task.handle());
  state.done.acquire();

  if (state.exception != nullptr) { std::rethrow_exception(state.exception); }
  if constexpr (!std::is_void_v<T>) { return std::move(*state.value); }
}

} // namespace woof::co
