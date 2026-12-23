#include "woof/co/event_engine_scheduler.h"

#include <algorithm>
#include <chrono>
#include <coroutine>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <utility>

#include "grpc/event_engine/event_engine.h"

namespace woof::co {
namespace {

using grpc_event_engine::experimental::EventEngine;

// Thread-safe scheduler delegating execution and timers to gRPC EventEngine.
class _event_engine_scheduler_impl final : public scheduler {
public:
  _event_engine_scheduler_impl()
      : _engine(grpc_event_engine::experimental::GetDefaultEventEngine()) {}

  void schedule(std::coroutine_handle<> handle) override {
    if (!handle) {
      throw std::invalid_argument("Coroutine handle must not be null.");
    }
    _engine->Run([handle]() mutable { handle.resume(); });
  }

  timer_handle schedule_after(
      std::chrono::nanoseconds delay,
      std::move_only_function<void()> callback) override {
    if (!callback) {
      throw std::invalid_argument("Timer callback must not be empty.");
    }

    const std::chrono::nanoseconds clamped_delay =
        std::max(delay, std::chrono::nanoseconds::zero());

    timer_handle handle_id = INVALID_TIMER_HANDLE;
    {
      std::lock_guard<std::mutex> lock(_mutex);
      handle_id = _next_handle++;
      if (handle_id == INVALID_TIMER_HANDLE) { handle_id = _next_handle++; }
      // Reserve slot before RunAfter so immediate callbacks cannot race ahead.
      _active_timers.emplace(handle_id, std::nullopt);
    }

    const EventEngine::TaskHandle engine_handle = _engine->RunAfter(
        clamped_delay, [this, handle_id, cb = std::move(callback)]() mutable {
          {
            std::lock_guard<std::mutex> lock(_mutex);
            _active_timers.erase(handle_id);
          }
          cb();
        });

    {
      std::lock_guard<std::mutex> lock(_mutex);
      auto itr = _active_timers.find(handle_id);
      if (itr != _active_timers.end()) {
        if (engine_handle == EventEngine::TaskHandle::kInvalid) {
          _active_timers.erase(itr);
        } else {
          itr->second = engine_handle;
        }
      }
    }

    return handle_id;
  }

  bool cancel(timer_handle handle) override {
    if (handle == INVALID_TIMER_HANDLE) { return false; }

    std::optional<EventEngine::TaskHandle> engine_handle;
    {
      std::lock_guard<std::mutex> lock(_mutex);
      auto itr = _active_timers.find(handle);
      if (itr == _active_timers.end() || !itr->second.has_value()) {
        return false;
      }
      engine_handle = itr->second;
      _active_timers.erase(itr);
    }

    return _engine->Cancel(*engine_handle);
  }

private:
  std::shared_ptr<EventEngine> _engine;
  std::mutex _mutex;
  timer_handle _next_handle = 1;
  std::unordered_map<timer_handle, std::optional<EventEngine::TaskHandle>>
      _active_timers;
};

} // namespace

scheduler& event_engine_scheduler() {
  static _event_engine_scheduler_impl instance;
  return instance;
}

scheduler& default_scheduler() {
  return event_engine_scheduler();
}

} // namespace woof::co
