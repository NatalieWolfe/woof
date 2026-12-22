#include "woof/co/inline_scheduler.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace woof::co {

namespace {

// RAII guard resetting the draining flag if an exception leaves the loop.
class _drain_guard {
public:
  explicit _drain_guard(std::unique_lock<std::mutex>& lock, bool& draining)
      : _lock(lock), _draining(draining) {
    _draining = true;
  }

  ~_drain_guard() {
    if (!_lock.owns_lock()) { _lock.lock(); }
    _draining = false;
  }

  _drain_guard(const _drain_guard&) = delete;
  _drain_guard& operator=(const _drain_guard&) = delete;

private:
  std::unique_lock<std::mutex>& _lock;
  bool& _draining;
};

} // namespace

void inline_scheduler::schedule(std::coroutine_handle<> handle) {
  if (!handle) {
    throw std::invalid_argument("Coroutine handle must not be null.");
  }

  std::unique_lock<std::mutex> lock(_mutex);
  _task_queue.push(handle);
  if (_draining) { return; }

  const _drain_guard guard(lock, _draining);
  _drain_tasks_locked(lock);
}

timer_handle inline_scheduler::schedule_after(
    std::chrono::nanoseconds delay, std::move_only_function<void()> callback) {
  if (!callback) {
    throw std::invalid_argument("Timer callback must not be empty.");
  }

  const std::chrono::nanoseconds clamped_delay =
      std::max(delay, std::chrono::nanoseconds::zero());

  std::lock_guard<std::mutex> lock(_mutex);
  timer_handle handle = _next_handle++;
  if (handle == INVALID_TIMER_HANDLE) { handle = _next_handle++; }

  _active_timers.insert(handle);
  _timer_heap.push(
      _timer_entry{
          .deadline = _now + clamped_delay,
          .sequence = _next_sequence++,
          .handle = handle,
          .callback = std::move(callback),
      });
  return handle;
}

bool inline_scheduler::cancel(timer_handle handle) {
  if (handle == INVALID_TIMER_HANDLE) { return false; }
  std::lock_guard<std::mutex> lock(_mutex);
  return _active_timers.erase(handle) > 0;
}

std::chrono::nanoseconds inline_scheduler::now() const {
  std::lock_guard<std::mutex> lock(_mutex);
  return _now;
}

void inline_scheduler::advance_by(std::chrono::nanoseconds delay) {
  if (delay < std::chrono::nanoseconds::zero()) {
    throw std::invalid_argument("Advance delay must not be negative.");
  }

  std::unique_lock<std::mutex> lock(_mutex);
  const std::chrono::nanoseconds target_time = _now + delay;
  if (_draining) {
    _now = std::max(_now, target_time);
    return;
  }

  const _drain_guard guard(lock, _draining);
  _advance_to_locked(lock, target_time);
}

void inline_scheduler::run_until_idle() {
  std::unique_lock<std::mutex> lock(_mutex);
  if (_draining) { return; }

  const _drain_guard guard(lock, _draining);
  _advance_to_locked(lock, _now);
}

std::size_t inline_scheduler::pending_timer_count() const {
  std::lock_guard<std::mutex> lock(_mutex);
  return _active_timers.size();
}

void inline_scheduler::_drain_tasks_locked(std::unique_lock<std::mutex>& lock) {
  while (!_task_queue.empty()) {
    std::coroutine_handle<> next = _task_queue.front();
    _task_queue.pop();
    lock.unlock();
    next.resume();
    lock.lock();
  }
}

void inline_scheduler::_advance_to_locked(
    std::unique_lock<std::mutex>& lock, std::chrono::nanoseconds target_time) {
  while (true) {
    _drain_tasks_locked(lock);

    // Discard any cancelled timers at the top of the heap.
    while (!_timer_heap.empty() &&
           !_active_timers.contains(_timer_heap.top().handle)) {
      _timer_heap.pop();
    }

    if (_timer_heap.empty() || _timer_heap.top().deadline > target_time) {
      break;
    }

    _timer_entry entry =
        std::move(const_cast<_timer_entry&>(_timer_heap.top()));
    _timer_heap.pop();
    _active_timers.erase(entry.handle);
    _now = std::max(_now, entry.deadline);

    lock.unlock();
    entry.callback();
    lock.lock();
  }

  _drain_tasks_locked(lock);
  _now = std::max(_now, target_time);
}

} // namespace woof::co
