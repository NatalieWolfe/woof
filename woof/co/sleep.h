#pragma once

#include <atomic>
#include <chrono>
#include <coroutine>
#include <memory>
#include <mutex>
#include <utility>

#include "woof/co/future.h"
#include "woof/co/scheduler.h"

namespace woof::co {

namespace _sleep_internal {

struct _timer_state {
  std::mutex mutex;
  std::atomic<bool> cancelled{false};
  bool completed = false;
  scheduler* sched = nullptr;
  timer_handle handle = INVALID_TIMER_HANDLE;
  std::coroutine_handle<> continuation = nullptr;
};

// Awaitable suspending the current coroutine until a scheduler timer expires.
class _sleep_awaiter {
public:
  _sleep_awaiter(
      std::chrono::nanoseconds delay, scheduler* explicit_scheduler) noexcept
      : _delay(delay), _explicit_scheduler(explicit_scheduler) {}

  ~_sleep_awaiter() {
    if (!_state) { return; }
    scheduler* sched = nullptr;
    timer_handle handle = INVALID_TIMER_HANDLE;
    {
      std::lock_guard<std::mutex> lock(_state->mutex);
      _state->cancelled.store(true, std::memory_order_release);
      if (!_state->completed) {
        sched = _state->sched;
        handle = _state->handle;
        _state->continuation = nullptr;
      }
    }
    if (sched != nullptr && handle != INVALID_TIMER_HANDLE) {
      sched->cancel(handle);
    }
  }

  _sleep_awaiter(const _sleep_awaiter&) = delete;
  _sleep_awaiter& operator=(const _sleep_awaiter&) = delete;

  _sleep_awaiter(_sleep_awaiter&& other) noexcept
      : _delay(other._delay), _explicit_scheduler(other._explicit_scheduler),
        _state(std::move(other._state)) {}

  _sleep_awaiter& operator=(_sleep_awaiter&&) = delete;

  [[nodiscard]] bool await_ready() const noexcept {
    return _delay <= std::chrono::nanoseconds::zero();
  }

  template <typename ParentPromise>
  void await_suspend(std::coroutine_handle<ParentPromise> awaiting) {
    scheduler* active_scheduler = _explicit_scheduler;
    if (active_scheduler == nullptr) {
      if constexpr (requires { awaiting.promise().current_scheduler; }) {
        active_scheduler = awaiting.promise().current_scheduler;
      }
      if (active_scheduler == nullptr) {
        active_scheduler = &default_scheduler();
      }
    }

    _state = std::make_shared<_timer_state>();
    std::lock_guard<std::mutex> lock(_state->mutex);
    _state->sched = active_scheduler;
    _state->continuation = awaiting;
    _state->handle =
        active_scheduler->schedule_after(_delay, [state = _state]() {
          std::coroutine_handle<> to_resume = nullptr;
          {
            std::lock_guard<std::mutex> cb_lock(state->mutex);
            if (state->cancelled.load(std::memory_order_acquire) ||
                state->completed) {
              return;
            }
            state->completed = true;
            to_resume = state->continuation;
            state->continuation = nullptr;
          }
          if (to_resume) { to_resume.resume(); }
        });
  }

  void await_resume() const noexcept {}

private:
  std::chrono::nanoseconds _delay;
  scheduler* _explicit_scheduler;
  std::shared_ptr<_timer_state> _state;
};

} // namespace _sleep_internal

/**
 * @brief Suspends the awaiting coroutine for delay on its active scheduler.
 *
 * Uses the awaiting coroutine's propagated scheduler, or default_scheduler()
 * if none was propagated. Non-positive delays complete without suspending.
 *
 * @param delay Relative duration to sleep.
 */
[[nodiscard]] inline future<void> sleep_for(std::chrono::nanoseconds delay) {
  co_await _sleep_internal::_sleep_awaiter{delay, nullptr};
}

/**
 * @brief Suspends the awaiting coroutine for delay on the given scheduler.
 *
 * Non-positive delays complete without suspending.
 *
 * @param delay Relative duration to sleep.
 * @param sched Scheduler whose timer facility executes the delay.
 */
[[nodiscard]] inline future<void>
sleep_for(std::chrono::nanoseconds delay, scheduler& sched) {
  co_await _sleep_internal::_sleep_awaiter{delay, &sched};
}

} // namespace woof::co
