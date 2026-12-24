#pragma once

#include <coroutine>

#include "woof/co/future.h"
#include "woof/co/scheduler.h"

namespace woof::co {

namespace _yield_internal {

// Awaitable that suspends and reschedules the caller onto a scheduler.
class _yield_awaiter {
public:
  explicit _yield_awaiter(scheduler* explicit_scheduler) noexcept
      : _explicit_scheduler(explicit_scheduler) {}

  [[nodiscard]] bool await_ready() const noexcept { return false; }

  template <typename ParentPromise>
  void await_suspend(std::coroutine_handle<ParentPromise> awaiting) const {
    scheduler* active_scheduler = _explicit_scheduler;
    if (active_scheduler == nullptr) {
      if constexpr (requires { awaiting.promise().current_scheduler; }) {
        active_scheduler = awaiting.promise().current_scheduler;
      }
      if (active_scheduler == nullptr) {
        active_scheduler = &default_scheduler();
      }
    }
    active_scheduler->schedule(awaiting);
  }

  void await_resume() const noexcept {}

private:
  scheduler* _explicit_scheduler;
};

} // namespace _yield_internal

/**
 * @brief Yields execution by rescheduling the current coroutine on its
 * scheduler.
 *
 * Uses the awaiting coroutine's propagated scheduler, or default_scheduler()
 * if none was propagated.
 */
[[nodiscard]] inline future<void> yield() {
  co_await _yield_internal::_yield_awaiter{nullptr};
}

/**
 * @brief Yields execution by rescheduling the current coroutine onto sched.
 *
 * @param sched Scheduler on which the coroutine will be resumed.
 */
[[nodiscard]] inline future<void> yield(scheduler& sched) {
  co_await _yield_internal::_yield_awaiter{&sched};
}

} // namespace woof::co
