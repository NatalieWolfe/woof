#pragma once

#include <algorithm>
#include <cstddef>
#include <string_view>

namespace woof {

/**
 * @brief Structural compile-time string wrapper usable as an NTTP.
 *
 * @tparam N Character buffer size including the null terminator.
 */
template <std::size_t N>
struct fixed_string {
  static_assert(N > 0, "fixed_string requires at least a null terminator.");

  char value[N]{};

  /**
   * @brief Constructs a fixed_string from a string literal at compile time.
   *
   * @param str Null-terminated character array literal.
   */
  consteval fixed_string(const char (&str)[N]) noexcept {
    std::copy_n(str, N, value);
  }

  /**
   * @brief Returns a non-owning view excluding the trailing null terminator.
   */
  [[nodiscard]] constexpr std::string_view view() const noexcept {
    return std::string_view(value, N - 1);
  }

  /**
   * @brief Implicitly converts to std::string_view.
   */
  constexpr operator std::string_view() const noexcept { return view(); }

  /**
   * @brief Compares two fixed_string values of equal buffer length.
   */
  friend constexpr bool
  operator==(const fixed_string&, const fixed_string&) = default;
};

} // namespace woof
