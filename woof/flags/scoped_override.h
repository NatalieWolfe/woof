#pragma once

#include <any>
#include <string_view>
#include <utility>

#include "woof/flags/fixed_string.h"
#include "woof/flags/flag_registry.h"

namespace woof {

/**
 * @brief Move-only RAII guard temporarily overriding a registered flag's value.
 */
class scoped_flag_override {
public:
  /**
   * @brief Overrides the given flag_registry instance with a typed value.
   *
   * @param flag  Target flag descriptor.
   * @param value Temporary value installed for the guard's lifetime.
   */
  template <
      typename T,
      fixed_string Name,
      flags_internal::flag_default<T> Default,
      fixed_string Help>
  scoped_flag_override(
      const flag_registry<T, Name, Default, Help>& flag, T value)
      : _snapshot(
            flags_internal::set_flag_override_typed(
                flag.name(), std::any(std::move(value)))) {}

  /**
   * @brief Overrides a registered flag by name after parsing raw string value.
   *
   * @param name  Registered flag name.
   * @param value Raw string representation parsed into the flag's type.
   *
   * @throws std::invalid_argument If name is unknown or value fails to parse.
   */
  scoped_flag_override(std::string_view name, std::string_view value);

  scoped_flag_override(const scoped_flag_override&) = delete;
  scoped_flag_override& operator=(const scoped_flag_override&) = delete;

  /**
   * @brief Transfers ownership of the flag restoration responsibility.
   */
  scoped_flag_override(scoped_flag_override&& other) noexcept;

  /**
   * @brief Restores any currently held override and takes ownership of other.
   */
  scoped_flag_override& operator=(scoped_flag_override&& other) noexcept;

  /**
   * @brief Restores the flag's prior value and tier without throwing.
   */
  ~scoped_flag_override() noexcept;

private:
  flags_internal::override_snapshot _snapshot;
};

} // namespace woof
