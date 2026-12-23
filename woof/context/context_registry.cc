#include "woof/context/context_registry.h"

#include <cstdlib>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <utility>

#if __has_include(<cxxabi.h>)
#include <cxxabi.h>
#endif

namespace woof::context_internal {

namespace {

struct _registry_state {
  std::mutex mutex;
  std::unordered_map<std::type_index, context_descriptor> descriptors;
};

// Returns the process-wide synchronized descriptor registry state.
_registry_state& _get_registry_state() {
  static _registry_state state;
  return state;
}

} // namespace

std::string readable_type_name(std::type_index type) {
  const char* raw_name = type.name();
#if __has_include(<cxxabi.h>)
  int status = 0;
  std::unique_ptr<char, decltype(&std::free)> demangled(
      abi::__cxa_demangle(raw_name, nullptr, nullptr, &status), &std::free);
  if (status == 0 && demangled != nullptr) {
    return std::string(demangled.get());
  }
#endif
  return std::string(raw_name);
}

void register_context_descriptor(
    context_descriptor descriptor, bool is_default) {
  descriptor.is_default = is_default;
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  auto itr = state.descriptors.find(descriptor.type);
  if (itr == state.descriptors.end()) {
    state.descriptors.emplace(descriptor.type, std::move(descriptor));
    return;
  }
  if (itr->second.is_default && !is_default) {
    itr->second = std::move(descriptor);
    return;
  }
  if (!itr->second.is_default && is_default) { return; }
  if (!itr->second.is_default && !is_default) {
    throw std::runtime_error(
        "Duplicate context_registry registration for: " +
        readable_type_name(descriptor.type));
  }
}

std::optional<context_descriptor>
find_context_descriptor(std::type_index type) {
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  auto itr = state.descriptors.find(type);
  if (itr == state.descriptors.end()) { return std::nullopt; }
  return itr->second;
}

bool has_context_descriptor(std::type_index type) {
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  return state.descriptors.contains(type);
}

} // namespace woof::context_internal
