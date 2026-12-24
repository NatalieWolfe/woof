#include "woof/flags/scoped_override.h"

#include <string_view>
#include <utility>

#include "woof/flags/flag_registry.h"

namespace woof {

scoped_flag_override::scoped_flag_override(
    std::string_view name, std::string_view value)
    : _snapshot(flags_internal::set_flag_override_string(name, value)) {}

scoped_flag_override::scoped_flag_override(
    scoped_flag_override&& other) noexcept
    : _snapshot(std::move(other._snapshot)) {
  other._snapshot.name.clear();
}

scoped_flag_override::~scoped_flag_override() noexcept {
  flags_internal::restore_flag_override(std::move(_snapshot));
}

scoped_flag_override&
scoped_flag_override::operator=(scoped_flag_override&& other) noexcept {
  if (this != &other) {
    flags_internal::restore_flag_override(std::move(_snapshot));
    _snapshot = std::move(other._snapshot);
    other._snapshot.name.clear();
  }
  return *this;
}

} // namespace woof
