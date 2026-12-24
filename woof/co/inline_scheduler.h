#pragma once

#include <chrono>
#include <coroutine>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <queue>
#include <unordered_set>
#include <vector>

#include "woof/co/scheduler.h"

namespace woof::co {

/**
 * @brief Deterministic thread-safe scheduler with virtual monotonic time.
 *
 * Executes scheduled coroutines in FIFO order using an internal queue and an
 * active-drain guard to prevent recursive stack growth on re-entrant
 * schedule() calls. Timers are stored in a min-heap keyed by virtual time and
 * fired via run_until_idle() or advance_by().
 */
class inline_scheduler final : public scheduler {
public:
  /**
   * @brief Schedules a coroutine handle for FIFO execution.
   *
   * If called while no task is currently draining on this scheduler, drains
   * queued tasks iteratively before returning. Re-entrant calls enqueue the
   * handle without recursing.
   *
   * @param handle Non-null coroutine handle to resume.
   *
   * @throws std::invalid_argument If handle is null.
   */
  void schedule(std::coroutine_handle<> handle) override;

  /**
   * @brief Schedules a callback at virtual time now() + delay.
   *
   * Negative delays are clamped to zero.
   *
   * @param delay    Relative virtual delay before firing.
   * @param callback Non-empty move-only callback to invoke on expiration.
   *
   * @throws std::invalid_argument If callback is empty.
   *
   * @return Opaque timer handle usable with cancel().
   */
  timer_handle schedule_after(
      std::chrono::nanoseconds delay,
      std::move_only_function<void()> callback) override;

  /**
   * @brief Cancels a pending timer so its callback will not run.
   *
   * @param handle Timer handle returned by schedule_after().
   *
   * @return True if the timer was pending and removed; false otherwise.
   */
  bool cancel(timer_handle handle) override;

  /**
   * @brief Returns the current virtual monotonic time since construction.
   */
  [[nodiscard]] std::chrono::nanoseconds now() const;

  /**
   * @brief Advances virtual time by delay, firing due timers in order.
   *
   * Timers and tasks scheduled at intermediate timestamps execute at their
   * exact scheduled virtual time in (deadline, sequence) order.
   *
   * @param delay Non-negative virtual time delta to advance.
   *
   * @throws std::invalid_argument If delay is negative.
   */
  void advance_by(std::chrono::nanoseconds delay);

  /**
   * @brief Drains all queued tasks and timers due at or before now().
   */
  void run_until_idle();

  /**
   * @brief Returns the number of currently active (uncancelled) timers.
   */
  [[nodiscard]] std::size_t pending_timer_count() const;

private:
  struct _timer_entry {
    std::chrono::nanoseconds deadline{};
    std::uint64_t sequence = 0;
    timer_handle handle = INVALID_TIMER_HANDLE;
    std::move_only_function<void()> callback;
  };

  struct _timer_compare {
    bool operator()(const _timer_entry& lhs, const _timer_entry& rhs) const {
      if (lhs.deadline != rhs.deadline) return lhs.deadline > rhs.deadline;
      return lhs.sequence > rhs.sequence;
    }
  };

  // Drains queued tasks iteratively. Caller must hold _mutex via lock.
  void _drain_tasks_unsafe(std::unique_lock<std::mutex>& lock);

  // Advances virtual time up to target_time, firing due timers and tasks.
  // Caller must hold _mutex via lock.
  void _advance_to_unsafe(
      std::unique_lock<std::mutex>& lock, std::chrono::nanoseconds target_time);

  mutable std::mutex _mutex;
  std::queue<std::coroutine_handle<>> _task_queue;
  bool _draining = false;
  std::chrono::nanoseconds _now{0};
  timer_handle _next_handle = 1;
  std::uint64_t _next_sequence = 0;
  std::unordered_set<timer_handle> _active_timers;
  std::priority_queue<_timer_entry, std::vector<_timer_entry>, _timer_compare>
      _timer_heap;
};

} // namespace woof::co
