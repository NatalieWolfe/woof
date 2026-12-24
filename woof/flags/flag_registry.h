#pragma once

#include <algorithm>
#include <any>
#include <charconv>
#include <chrono>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <ratio>
#include <source_location>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "woof/flags/fixed_string.h"

namespace woof {
namespace flags_internal {

// Precedence source of a flag's active value.
enum class flag_value_source {
  DEFAULT = 0,
  CONFIG = 1,
  CLI = 2,
  OVERRIDE = 3,
};

template <typename T>
struct is_chrono_duration : std::false_type {};

template <typename Rep, typename Period>
struct is_chrono_duration<std::chrono::duration<Rep, Period>> :
    std::true_type {};

// Type trait identifying std::chrono::duration specializations.
template <typename T>
inline constexpr bool is_chrono_duration_v = is_chrono_duration<T>::value;

// Parsed numeric value and unit ratio for a single duration component.
struct parsed_duration_component {
  std::variant<std::int64_t, double> value{std::int64_t{0}};
  std::int64_t unit_numerator = 1;
  std::int64_t unit_denominator = 1;
};

// Snapshot of a flag's prior value and source for RAII restoration.
struct override_snapshot {
  std::string name;
  std::any previous_value;
  flag_value_source previous_source = flag_value_source::DEFAULT;
};

// Read-only summary of a registered flag descriptor.
struct flag_info {
  std::string name;
  std::string type_name;
  std::string help;
  std::string default_value;
  std::string current_value;
  std::source_location defined_at = std::source_location::current();
  bool is_bool = false;
  flag_value_source source = flag_value_source::DEFAULT;
};

// Internal descriptor stored in the global flag registry table.
struct flag_descriptor {
  std::uint64_t registration_id = 0;
  std::string name;
  std::string type_name;
  std::string help;
  std::string default_value;
  std::source_location defined_at = std::source_location::current();
  bool is_bool = false;
  flag_value_source source = flag_value_source::DEFAULT;
  std::any storage;
  std::any (*snapshot)(const std::any& storage) = nullptr;
  void (*restore)(std::any& storage, std::any&& value) noexcept = nullptr;
  void (*parse_and_set)(std::any& storage, std::string_view raw) = nullptr;
  void (*set_typed)(std::any& storage, std::any&& value) = nullptr;
  void (*reset)(std::any& storage) = nullptr;
  std::string (*format)(const std::any& storage) = nullptr;
};

// Parses a case-insensitive boolean flag literal.
[[nodiscard]] bool parse_bool(std::string_view raw);

// Parses a finite floating-point flag literal.
[[nodiscard]] double parse_double(std::string_view raw);

// Parses one or more chained duration components (for example, "4h3m2s").
[[nodiscard]] std::vector<parsed_duration_component>
parse_duration_parts(std::string_view raw);

// Formats a duration with its canonical unit suffix.
[[nodiscard]] std::string format_duration_parts(
    std::int64_t count, std::int64_t numerator, std::int64_t denominator);

// Adds two durations, throwing std::invalid_argument on overflow.
template <typename Duration>
[[nodiscard]] Duration checked_add_duration(Duration left, Duration right) {
  using rep = typename Duration::rep;
  if constexpr (std::is_floating_point_v<rep>) {
    const rep sum = left.count() + right.count();
    if (!std::isfinite(sum)) {
      throw std::invalid_argument("Duration flag value out of range.");
    }
    return Duration(sum);
  } else {
    const rep left_count = left.count();
    const rep right_count = right.count();
    if ((right_count > 0 &&
         left_count > std::numeric_limits<rep>::max() - right_count) ||
        (right_count < 0 &&
         left_count < std::numeric_limits<rep>::min() - right_count)) {
      throw std::invalid_argument("Duration flag value out of range.");
    }
    return Duration(left_count + right_count);
  }
}

// Accumulates a parsed duration component into whole and fractional totals.
template <typename Duration, typename UnitRatio>
void accumulate_duration_component(
    const parsed_duration_component& component,
    Duration& whole_total,
    std::chrono::duration<double, typename Duration::period>&
        fractional_total) {
  using target_period = typename Duration::period;
  using target_double = std::chrono::duration<double, target_period>;

  if (const double* double_value = std::get_if<double>(&component.value)) {
    const std::chrono::duration<double, UnitRatio> source(*double_value);
    const target_double converted =
        std::chrono::duration_cast<target_double>(source);
    if (!std::isfinite(converted.count())) {
      throw std::invalid_argument("Duration flag value out of range.");
    }
    fractional_total += converted;
    return;
  }

  const std::int64_t integer_value = std::get<std::int64_t>(component.value);
  using source_duration = std::chrono::duration<std::int64_t, UnitRatio>;
  const source_duration source(integer_value);

  const target_double source_as_double =
      std::chrono::duration_cast<target_double>(source);
  const double min_double = static_cast<double>(Duration::min().count());
  const double max_double = static_cast<double>(Duration::max().count());
  if (!std::isfinite(source_as_double.count()) ||
      source_as_double.count() < min_double ||
      source_as_double.count() > max_double) {
    throw std::invalid_argument("Duration flag value out of range.");
  }

  using ratio_type = std::ratio_divide<UnitRatio, target_period>;
  if constexpr (ratio_type::num >= ratio_type::den) {
    const auto min_in_source =
        std::chrono::duration_cast<source_duration>(Duration::min());
    const auto max_in_source =
        std::chrono::duration_cast<source_duration>(Duration::max());
    if (source < min_in_source || source > max_in_source) {
      throw std::invalid_argument("Duration flag value out of range.");
    }
  }

  const Duration whole_ticks = std::chrono::duration_cast<Duration>(source);
  whole_total = checked_add_duration(whole_total, whole_ticks);

  if constexpr (ratio_type::den != 1) {
    const source_duration remainder =
        source - std::chrono::duration_cast<source_duration>(whole_ticks);
    if (remainder.count() != 0) {
      fractional_total += std::chrono::duration_cast<target_double>(remainder);
    }
  }
}

// Dispatches a single duration component by its parsed unit ratio.
template <typename Duration>
void accumulate_duration_by_ratio(
    const parsed_duration_component& component,
    Duration& whole_total,
    std::chrono::duration<double, typename Duration::period>&
        fractional_total) {
  if (component.unit_numerator == 1 &&
      component.unit_denominator == 1000000000LL) {
    accumulate_duration_component<Duration, std::nano>(
        component, whole_total, fractional_total);
    return;
  }
  if (component.unit_numerator == 1 &&
      component.unit_denominator == 1000000LL) {
    accumulate_duration_component<Duration, std::micro>(
        component, whole_total, fractional_total);
    return;
  }
  if (component.unit_numerator == 1 && component.unit_denominator == 1000LL) {
    accumulate_duration_component<Duration, std::milli>(
        component, whole_total, fractional_total);
    return;
  }
  if (component.unit_numerator == 1 && component.unit_denominator == 1) {
    accumulate_duration_component<Duration, std::ratio<1>>(
        component, whole_total, fractional_total);
    return;
  }
  if (component.unit_numerator == 60 && component.unit_denominator == 1) {
    accumulate_duration_component<Duration, std::ratio<60>>(
        component, whole_total, fractional_total);
    return;
  }
  if (component.unit_numerator == 3600 && component.unit_denominator == 1) {
    accumulate_duration_component<Duration, std::ratio<3600>>(
        component, whole_total, fractional_total);
    return;
  }
  throw std::invalid_argument("Unsupported duration unit.");
}

// Registers a flag descriptor in the global synchronized table.
[[nodiscard]] std::uint64_t register_flag(flag_descriptor descriptor);

// Unregisters a flag descriptor if its registration ID matches.
void unregister_flag(
    std::string_view name, std::uint64_t registration_id) noexcept;

// Returns sorted snapshots of all registered flag descriptors.
[[nodiscard]] std::vector<flag_info> list_flag_descriptors();

// Returns true if a flag with the given name is registered.
[[nodiscard]] bool has_flag(std::string_view name);

// Returns true if the registered flag has boolean type.
[[nodiscard]] bool is_bool_flag(std::string_view name);

// Resets all registered flags to their compiled default values and sources.
void reset_all_flags();

// Sets a registered flag by parsing raw string at the given value source.
void set_flag_from_string(
    std::string_view name, std::string_view raw, flag_value_source source);

// Sets a registered flag from raw string only if source has higher priority.
void apply_flag_if_higher_priority_source(
    std::string_view name, std::string_view raw, flag_value_source source);

// Sets a typed override on a registered flag and returns its snapshot.
[[nodiscard]] override_snapshot
set_flag_override_typed(std::string_view name, std::any value);

// Sets a string-parsed override on a flag and returns its snapshot.
[[nodiscard]] override_snapshot
set_flag_override_string(std::string_view name, std::string_view raw);

// Restores a flag's value and source from a prior override snapshot.
void restore_flag_override(override_snapshot&& snapshot) noexcept;

} // namespace flags_internal

/**
 * @brief Customization point for parsing, formatting, and naming flag types.
 *
 * Specialize this template in namespace woof to register custom flag types
 * (for example, comma-separated values parsed into std::vector<T>).
 * Specializations must provide:
 *   - static std::string type_name();
 *   - static T parse(std::string_view raw);
 *   - static std::string format(const T& value);
 *
 * @tparam T Flag value type.
 */
template <typename T>
struct flag_traits;

/**
 * @brief Built-in flag traits for std::string.
 */
template <>
struct flag_traits<std::string> {
  /**
   * @brief Returns the canonical type name string.
   */
  [[nodiscard]] static std::string type_name() { return "string"; }

  /**
   * @brief Parses a raw flag token into a std::string.
   */
  [[nodiscard]] static std::string parse(std::string_view raw) {
    return std::string(raw);
  }

  /**
   * @brief Formats a std::string flag value.
   */
  [[nodiscard]] static std::string format(const std::string& value) {
    return value;
  }
};

/**
 * @brief Built-in flag traits for bool.
 */
template <>
struct flag_traits<bool> {
  /**
   * @brief Returns the canonical type name string.
   */
  [[nodiscard]] static std::string type_name() { return "bool"; }

  /**
   * @brief Parses a case-insensitive boolean literal.
   */
  [[nodiscard]] static bool parse(std::string_view raw) {
    return flags_internal::parse_bool(raw);
  }

  /**
   * @brief Formats a boolean flag value as "true" or "false".
   */
  [[nodiscard]] static std::string format(bool value) {
    return value ? "true" : "false";
  }
};

/**
 * @brief Built-in flag traits for double.
 */
template <>
struct flag_traits<double> {
  /**
   * @brief Returns the canonical type name string.
   */
  [[nodiscard]] static std::string type_name() { return "double"; }

  /**
   * @brief Parses a finite floating-point literal.
   */
  [[nodiscard]] static double parse(std::string_view raw) {
    return flags_internal::parse_double(raw);
  }

  /**
   * @brief Formats a double flag value.
   */
  [[nodiscard]] static std::string format(double value) {
    return std::format("{}", value);
  }
};

/**
 * @brief Built-in flag traits for integral types other than bool.
 *
 * @tparam T Integral flag value type.
 */
template <std::integral T>
  requires(!std::same_as<T, bool>)
struct flag_traits<T> {
  /**
   * @brief Returns the canonical type name string for T.
   */
  [[nodiscard]] static std::string type_name() {
    if constexpr (std::same_as<T, int>) {
      return "int";
    } else if constexpr (std::same_as<T, std::int64_t>) {
      return "int64_t";
    } else if constexpr (std::same_as<T, std::uint16_t>) {
      return "uint16_t";
    } else if constexpr (std::same_as<T, std::uint32_t>) {
      return "uint32_t";
    } else if constexpr (std::same_as<T, std::uint64_t>) {
      return "uint64_t";
    } else if constexpr (std::signed_integral<T>) {
      return "int";
    } else {
      return "uint";
    }
  }

  /**
   * @brief Parses a base-10 integral literal into T.
   *
   * @throws std::invalid_argument If raw is empty or cannot be parsed as T.
   */
  [[nodiscard]] static T parse(std::string_view raw) {
    if (raw.empty()) {
      throw std::invalid_argument("Empty integral flag value.");
    }
    T parsed{};
    const char* begin = raw.data();
    const char* end = raw.data() + raw.size();
    const std::from_chars_result result = std::from_chars(begin, end, parsed);
    if (result.ec != std::errc{} || result.ptr != end) {
      throw std::invalid_argument(
          "Invalid integral flag value: " + std::string(raw));
    }
    return parsed;
  }

  /**
   * @brief Formats an integral flag value.
   */
  [[nodiscard]] static std::string format(T value) {
    return std::to_string(value);
  }
};

/**
 * @brief Built-in flag traits for std::chrono::duration specializations.
 *
 * Supports single and chained unit literals such as "250ms", "4h3m2s", and
 * "-1m30s".
 *
 * @tparam Rep    Underlying tick count representation.
 * @tparam Period Tick period ratio.
 */
template <typename Rep, typename Period>
struct flag_traits<std::chrono::duration<Rep, Period>> {
  using duration_type = std::chrono::duration<Rep, Period>;

  /**
   * @brief Returns the canonical type name string.
   */
  [[nodiscard]] static std::string type_name() { return "duration"; }

  /**
   * @brief Parses a single or chained duration literal into duration_type.
   *
   * @throws std::invalid_argument If raw is malformed or overflows Rep.
   */
  [[nodiscard]] static duration_type parse(std::string_view raw) {
    const std::vector<flags_internal::parsed_duration_component> components =
        flags_internal::parse_duration_parts(raw);
    duration_type whole_total{0};
    std::chrono::duration<double, Period> fractional_total{0.0};
    for (const flags_internal::parsed_duration_component& component :
         components) {
      flags_internal::accumulate_duration_by_ratio(
          component, whole_total, fractional_total);
    }
    if (fractional_total.count() != 0.0) {
      const double min_double =
          static_cast<double>(duration_type::min().count());
      const double max_double =
          static_cast<double>(duration_type::max().count());
      if (!std::isfinite(fractional_total.count()) ||
          fractional_total.count() < min_double ||
          fractional_total.count() > max_double) {
        throw std::invalid_argument("Duration flag value out of range.");
      }
      if constexpr (std::chrono::treat_as_floating_point_v<Rep>) {
        whole_total = flags_internal::checked_add_duration(
            whole_total,
            std::chrono::duration_cast<duration_type>(fractional_total));
      } else {
        const duration_type rounded =
            std::chrono::round<duration_type>(fractional_total);
        whole_total =
            flags_internal::checked_add_duration(whole_total, rounded);
      }
    }
    return whole_total;
  }

  /**
   * @brief Formats a duration flag value with its canonical unit suffix.
   */
  [[nodiscard]] static std::string format(duration_type value) {
    return flags_internal::format_duration_parts(
        static_cast<std::int64_t>(value.count()),
        static_cast<std::int64_t>(Period::num),
        static_cast<std::int64_t>(Period::den));
  }
};

/**
 * @brief Concept constraining types supported by woof::flag_registry.
 *
 * Any type with a valid woof::flag_traits<T> specialization satisfies this
 * concept.
 */
template <typename T>
concept is_supported_flag_type =
    requires(std::string_view raw, const T& value) {
      { flag_traits<T>::type_name() } -> std::convertible_to<std::string>;
      { flag_traits<T>::parse(raw) } -> std::same_as<T>;
      { flag_traits<T>::format(value) } -> std::convertible_to<std::string>;
    };

/**
 * @brief Structural NTTP wrapper for custom non-scalar flag default values.
 *
 * Accepts either default construction (yielding T{}) or a string literal parsed
 * via flag_traits<T>::parse. Specialize flag_default<T> for custom compile-time
 * default representations.
 *
 * @tparam T Flag value type.
 */
template <typename T>
struct flag_default {
  static constexpr std::size_t MAX_LENGTH = 1024;

  char raw[MAX_LENGTH]{};
  std::size_t length{};
  bool has_raw = false;

  /**
   * @brief Constructs a default-initialized value (yields T{}).
   */
  constexpr flag_default() noexcept = default;

  /**
   * @brief Constructs a custom flag default from a string literal parsed via
   *        flag_traits<T>::parse.
   *
   * @tparam N Literal array size including null terminator.
   *
   * @param literal Null-terminated string literal.
   */
  template <std::size_t N>
  consteval flag_default(const char (&literal)[N]) noexcept
      : length(N - 1), has_raw(true) {
    static_assert(N > 0, "Flag default string requires null terminator.");
    static_assert(
        N <= MAX_LENGTH, "Flag default string exceeds 1024-byte limit.");
    std::copy_n(literal, N, raw);
  }

  /**
   * @brief Converts the structural wrapper to the runtime flag type.
   */
  [[nodiscard]] T to_value() const {
    if (!has_raw) return T{};
    return flag_traits<T>::parse(std::string_view(raw, length));
  }
};

/**
 * @brief Structural NTTP wrapper specialization for arithmetic and enum types.
 *
 * @tparam T Arithmetic or enum flag value type.
 */
template <typename T>
  requires(std::is_arithmetic_v<T> || std::is_enum_v<T>)
struct flag_default<T> {
  T value{};

  /**
   * @brief Constructs a zero-initialized default value.
   */
  constexpr flag_default() noexcept = default;

  /**
   * @brief Constructs a flag_default from a scalar value.
   *
   * @param initial_value Default scalar value.
   */
  constexpr flag_default(T initial_value) noexcept : value(initial_value) {}

  /**
   * @brief Converts the structural wrapper to the runtime flag type.
   */
  [[nodiscard]] constexpr T to_value() const noexcept { return value; }
};

/**
 * @brief Structural NTTP wrapper specialization for std::string defaults.
 */
template <>
struct flag_default<std::string> {
  static constexpr std::size_t MAX_LENGTH = 1024;

  char value[MAX_LENGTH]{};
  std::size_t length{};

  /**
   * @brief Constructs an empty string default.
   */
  constexpr flag_default() noexcept = default;

  /**
   * @brief Constructs a string default from a string literal up to 1024 bytes.
   *
   * @tparam N Literal array size including null terminator.
   *
   * @param literal Null-terminated string literal.
   */
  template <std::size_t N>
  consteval flag_default(const char (&literal)[N]) noexcept : length(N - 1) {
    static_assert(N > 0, "String default requires null terminator.");
    static_assert(
        N <= MAX_LENGTH, "String flag default exceeds 1024-byte limit.");
    std::copy_n(literal, N, value);
  }

  /**
   * @brief Converts the structural buffer to a std::string.
   */
  [[nodiscard]] std::string to_value() const {
    return std::string(value, length);
  }
};

/**
 * @brief Structural NTTP wrapper specialization for std::chrono::duration.
 *
 * @tparam Rep    Underlying tick count representation.
 * @tparam Period Tick period ratio.
 */
template <typename Rep, typename Period>
struct flag_default<std::chrono::duration<Rep, Period>> {
  Rep count{};

  /**
   * @brief Constructs a zero-duration default.
   */
  constexpr flag_default() noexcept = default;

  /**
   * @brief Constructs a duration default from any convertible duration.
   *
   * @param duration Source duration converted to Rep/Period.
   */
  template <typename OtherRep, typename OtherPeriod>
    requires std::convertible_to<
        std::chrono::duration<OtherRep, OtherPeriod>,
        std::chrono::duration<Rep, Period>>
  constexpr flag_default(
      std::chrono::duration<OtherRep, OtherPeriod> duration) noexcept
      : count(std::chrono::duration<Rep, Period>(duration).count()) {}

  /**
   * @brief Converts the stored tick count back to std::chrono::duration.
   */
  [[nodiscard]] constexpr std::chrono::duration<Rep, Period>
  to_value() const noexcept {
    return std::chrono::duration<Rep, Period>(count);
  }
};

/**
 * @brief Declares and registers a typed command-line/config flag.
 *
 * Thread safety: Registration and override/parse mutations are internally
 * synchronized. Read access via operator()() and get() is lock-free and safe
 * after startup flag resolution completes.
 *
 * @tparam T       Supported flag value type (built-in or custom flag_traits).
 * @tparam Name    Unique compile-time flag name.
 * @tparam Default Compile-time default value.
 * @tparam Help    Human-readable description shown in --help output.
 */
template <
    typename T,
    fixed_string Name,
    flag_default<T> Default,
    fixed_string Help>
  requires is_supported_flag_type<T>
class flag_registry {
public:
  using value_type = T;

  /**
   * @brief Constructs the flag storage and registers its descriptor globally.
   *
   * @param location Source location where the flag was defined.
   *
   * @throws std::runtime_error If another flag already registered Name.
   */
  explicit flag_registry(
      std::source_location location = std::source_location::current())
      : _value(Default.to_value()) {
    flags_internal::flag_descriptor descriptor{
        .name = std::string(Name.view()),
        .type_name = flag_traits<T>::type_name(),
        .help = std::string(Help.view()),
        .default_value = flag_traits<T>::format(_value),
        .defined_at = location,
        .is_bool = std::same_as<T, bool>,
        .source = flags_internal::flag_value_source::DEFAULT,
        .storage = std::any(&_value),
        .snapshot = +[](const std::any& storage) -> std::any {
          return std::any(*std::any_cast<T*>(storage));
        },
        .restore =
            +[](std::any& storage, std::any&& value) noexcept {
              T* const* target = std::any_cast<T*>(&storage);
              T* typed = std::any_cast<T>(&value);
              if (target != nullptr && typed != nullptr) {
                **target = std::move(*typed);
              }
            },
        .parse_and_set =
            +[](std::any& storage, std::string_view raw) {
              *std::any_cast<T*>(storage) = flag_traits<T>::parse(raw);
            },
        .set_typed =
            +[](std::any& storage, std::any&& value) {
              T* typed = std::any_cast<T>(&value);
              if (typed == nullptr) {
                throw std::invalid_argument("Flag override type mismatch.");
              }
              *std::any_cast<T*>(storage) = std::move(*typed);
            },
        .reset =
            +[](std::any& storage) {
              *std::any_cast<T*>(storage) = Default.to_value();
            },
        .format = +[](const std::any& storage) -> std::string {
          return flag_traits<T>::format(*std::any_cast<T*>(storage));
        },
    };
    _registration_id = flags_internal::register_flag(std::move(descriptor));
  }

  flag_registry(const flag_registry&) = delete;
  flag_registry& operator=(const flag_registry&) = delete;
  flag_registry(flag_registry&&) = delete;
  flag_registry& operator=(flag_registry&&) = delete;

  /**
   * @brief Unregisters this flag descriptor if it still owns the entry.
   */
  ~flag_registry() {
    flags_internal::unregister_flag(Name.view(), _registration_id);
  }

  /**
   * @brief Returns the flag's registered name.
   */
  [[nodiscard]] static constexpr std::string_view name() noexcept {
    return Name.view();
  }

  /**
   * @brief Returns the flag's help description.
   */
  [[nodiscard]] static constexpr std::string_view help() noexcept {
    return Help.view();
  }

  /**
   * @brief Returns a const reference to the flag's current value.
   */
  [[nodiscard]] const T& operator()() const noexcept { return _value; }

  /**
   * @brief Returns a const reference to the flag's current value.
   */
  [[nodiscard]] const T& get() const noexcept { return _value; }

private:
  T _value;
  std::uint64_t _registration_id = 0;
};

} // namespace woof
