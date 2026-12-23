#include "woof/service/handler.h"

#include <cstdint>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace woof::service_internal {
namespace {

struct _registered_service {
  std::uint64_t id = 0;
  service_descriptor descriptor;
};

struct _registered_handler {
  std::uint64_t id = 0;
  handler_descriptor descriptor;
};

struct _registry_state {
  std::mutex mutex;
  std::uint64_t next_service_id = 1;
  std::uint64_t next_handler_id = 1;
  std::unordered_map<std::string, _registered_service> services;
  std::unordered_map<std::string, _registered_handler> handlers;
};

// Returns the heap-allocated service and handler registry (never destroyed).
_registry_state& _get_registry_state() {
  static _registry_state* state = new _registry_state();
  return *state;
}

// Formats a canonical key for (service_name, method_name) lookup.
std::string
_make_handler_key(std::string_view service_name, std::string_view method_name) {
  std::string key;
  key.reserve(service_name.size() + method_name.size() + 1);
  key.append(service_name);
  key.push_back('/');
  key.append(method_name);
  return key;
}

} // namespace

std::uint64_t register_service_descriptor(service_descriptor descriptor) {
  if (descriptor.service_name.empty()) {
    throw std::invalid_argument("Service name must not be empty.");
  }
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  if (state.services.contains(descriptor.service_name)) {
    throw std::runtime_error(
        "Duplicate service_registry registration for: " +
        descriptor.service_name);
  }
  const std::uint64_t id = state.next_service_id++;
  const std::string key = descriptor.service_name;
  state.services.emplace(key, _registered_service{id, std::move(descriptor)});
  return id;
}

void unregister_service_descriptor(std::uint64_t registration_id) noexcept {
  if (registration_id == 0) { return; }
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  for (auto itr = state.services.begin(); itr != state.services.end(); ++itr) {
    if (itr->second.id == registration_id) {
      state.services.erase(itr);
      return;
    }
  }
}

std::optional<service_descriptor>
find_service_descriptor(std::string_view service_name) {
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  auto itr = state.services.find(std::string(service_name));
  if (itr == state.services.end()) { return std::nullopt; }
  return itr->second.descriptor;
}

std::uint64_t register_handler_descriptor(handler_descriptor descriptor) {
  if (descriptor.service_name.empty() || descriptor.method_name.empty()) {
    throw std::invalid_argument(
        "Handler service_name and method_name must not be empty.");
  }
  const std::string key =
      _make_handler_key(descriptor.service_name, descriptor.method_name);

  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  if (state.handlers.contains(key)) {
    throw std::runtime_error(
        "Duplicate handler_registry registration for: " + key);
  }
  const std::uint64_t id = state.next_handler_id++;
  state.handlers.emplace(key, _registered_handler{id, std::move(descriptor)});
  return id;
}

void unregister_handler_descriptor(std::uint64_t registration_id) noexcept {
  if (registration_id == 0) { return; }
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  for (auto itr = state.handlers.begin(); itr != state.handlers.end(); ++itr) {
    if (itr->second.id == registration_id) {
      state.handlers.erase(itr);
      return;
    }
  }
}

std::optional<handler_descriptor> find_handler_descriptor(
    std::string_view service_name, std::string_view method_name) {
  const std::string key = _make_handler_key(service_name, method_name);
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  auto itr = state.handlers.find(key);
  if (itr == state.handlers.end()) { return std::nullopt; }
  return itr->second.descriptor;
}

std::vector<handler_descriptor>
list_service_handlers(std::string_view service_name) {
  std::vector<handler_descriptor> result;
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  for (const auto& [key, entry] : state.handlers) {
    if (entry.descriptor.service_name == service_name) {
      result.push_back(entry.descriptor);
    }
  }
  return result;
}

std::vector<handler_descriptor> list_all_handlers() {
  std::vector<handler_descriptor> result;
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  result.reserve(state.handlers.size());
  for (const auto& [key, entry] : state.handlers) {
    result.push_back(entry.descriptor);
  }
  return result;
}

} // namespace woof::service_internal
