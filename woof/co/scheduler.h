#pragma once

#include <chrono>
#include <coroutine>
#include <cstdint>
#include <functional>

namespace woof::co {

/**
 * @brief Opaque handle identifying a scheduled timer; 0 denotes invalid.
 */
using timer_handle = std::uint64_t;

/**
 * @brief Sentinel value representing an invalid or unset timer handle.
 */
inline constexpr timer_handle INVALID_TIMER_HANDLE = 0;

/**
 * @brief Abstract execution scheduler for coroutines and timed callbacks.
 */
class scheduler {
public:
  virtual ~scheduler() = default;

  /**
   * @brief Schedules a coroutine handle to be resumed on this scheduler.
   *
   * @param handle Suspended coroutine handle to resume.
   */
  virtual void schedule(std::coroutine_handle<> handle) = 0;

  /**
   * @brief Schedules a callback to execute after the specified delay.
   *
   * @param delay    Relative duration to wait before invoking callback.
   * @param callback Move-only callable invoked when the timer expires.
   *
   * @return Opaque handle that may be passed to cancel().
   */
  virtual timer_handle schedule_after(
      std::chrono::nanoseconds delay,
      std::move_only_function<void()> callback) = 0;

  /**
   * @brief Attempts to cancel a pending timer before it executes.
   *
   * @param handle Handle returned by schedule_after().
   *
   * @return True if the timer was still pending and cancelled; false otherwise.
   */
  virtual bool cancel(timer_handle handle) = 0;
};

/**
 * @brief Returns the process-wide default scheduler backed by EventEngine.
 *
 * @return Reference to the singleton default scheduler.
 */
[[nodiscard]] scheduler& default_scheduler();

} // namespace woof::co
