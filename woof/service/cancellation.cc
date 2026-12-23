#include "woof/service/cancellation.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include "woof/context/context_registry.h"

namespace woof {

struct cancellation::_state {
  struct callback_entry {
    callback_id id = INVALID_CALLBACK_ID;
    std::move_only_function<void()> fn;
  };

  mutable std::mutex mutex;
  bool cancelled = false;
  callback_id next_id = 1;
  std::vector<callback_entry> callbacks;
  std::optional<time_point> deadline;
};

namespace {

const context_registry<cancellation> _cancellation_registry;

} // namespace

cancellation::cancellation() : _state_ptr(std::make_shared<_state>()) {}

cancellation::cancellation(std::shared_ptr<_state> state) noexcept
    : _state_ptr(std::move(state)) {}

cancellation::~cancellation() = default;

std::unique_ptr<cancellation> cancellation::create_linked() const {
  return std::unique_ptr<cancellation>(new cancellation(_state_ptr));
}

bool cancellation::is_cancelled() const noexcept {
  std::lock_guard<std::mutex> lock(_state_ptr->mutex);
  return _state_ptr->cancelled;
}

void cancellation::cancel() {
  std::vector<_state::callback_entry> pending;
  {
    std::lock_guard<std::mutex> lock(_state_ptr->mutex);
    if (_state_ptr->cancelled) { return; }
    _state_ptr->cancelled = true;
    pending.swap(_state_ptr->callbacks);
  }
  for (_state::callback_entry& entry : pending) {
    if (entry.fn) { entry.fn(); }
  }
}

cancellation::callback_id
cancellation::on_cancel(std::move_only_function<void()> callback) {
  if (!callback) {
    throw std::invalid_argument("Cancellation callback must not be empty.");
  }
  {
    std::lock_guard<std::mutex> lock(_state_ptr->mutex);
    if (!_state_ptr->cancelled) {
      const callback_id id = _state_ptr->next_id++;
      if (_state_ptr->next_id == INVALID_CALLBACK_ID) {
        _state_ptr->next_id = 1;
      }
      _state_ptr->callbacks.push_back(
          _state::callback_entry{id, std::move(callback)});
      return id;
    }
  }
  callback();
  return INVALID_CALLBACK_ID;
}

bool cancellation::remove_callback(callback_id id) noexcept {
  if (id == INVALID_CALLBACK_ID) { return false; }
  std::lock_guard<std::mutex> lock(_state_ptr->mutex);
  for (auto itr = _state_ptr->callbacks.begin();
       itr != _state_ptr->callbacks.end();
       ++itr) {
    if (itr->id == id) {
      _state_ptr->callbacks.erase(itr);
      return true;
    }
  }
  return false;
}

void cancellation::set_deadline(time_point deadline) noexcept {
  std::lock_guard<std::mutex> lock(_state_ptr->mutex);
  _state_ptr->deadline = deadline;
}

std::optional<cancellation::time_point>
cancellation::deadline() const noexcept {
  std::lock_guard<std::mutex> lock(_state_ptr->mutex);
  return _state_ptr->deadline;
}

std::optional<std::chrono::nanoseconds>
cancellation::remaining_time() const noexcept {
  std::optional<time_point> current_deadline;
  {
    std::lock_guard<std::mutex> lock(_state_ptr->mutex);
    current_deadline = _state_ptr->deadline;
  }
  if (!current_deadline.has_value()) { return std::nullopt; }
  const clock::duration diff = *current_deadline - clock::now();
  if (diff <= clock::duration::zero()) {
    return std::chrono::nanoseconds::zero();
  }
  return std::chrono::duration_cast<std::chrono::nanoseconds>(diff);
}

} // namespace woof
