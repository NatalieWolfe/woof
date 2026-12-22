#pragma once

#include <algorithm>
#include <any>
#include <charconv>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <ratio>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "woof/flags/fixed_string.h"

namespace woof {

namespace flags_internal {

/**
 * @brief Precedence tier of a flag's active value.
 */
enum class flag_tier {
  DEFAULT = 0,
  CONFIG = 1,
  CLI = 2,
  OVERRIDE = 3,
};

template <typename T>
struct _is_chrono_duration : std::false_type {};

template <typename Rep, typename Period>
struct _is_chrono_duration<std::chrono::duration<Rep, Period>> :
    std::true_type {};

/**
 * @brief Type trait identifying std::chrono::duration specializations.
 */
template <typename T>
inline constexpr bool IS_CHRONO_DURATION_V = _is_chrono_duration<T>::value;

/**
 * @brief Concept constraining types supported by woof::flag_registry.
 */
template <typename T>
concept is_supported_flag_type = std::same_as<T, std::string> ||
    std::same_as<T, bool> || std::same_as<T, double> ||
    (std::integral<T> && !std::same_as<T, bool>) || IS_CHRONO_DURATION_V<T>;

/**
 * @brief Structural NTTP wrapper for flag default values.
 *
 * @tparam T Flag value type.
 */
template <typename T>
struct flag_default {
  T value{};

  /**
   * @brief Constructs a zero-initialized default value.
   */
  constexpr flag_default() noexcept = default;

  /**
   * @brief Constructs a flag_default from a scalar value.
   *
   * @param val Default scalar value.
   */
  constexpr flag_default(T val) noexcept : value(val) {}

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
   * @param str Null-terminated string literal.
   */
  template <std::size_t N>
  consteval flag_default(const char (&str)[N]) noexcept : length(N - 1) {
    static_assert(N > 0, "String default requires null terminator.");
    static_assert(
        N <= MAX_LENGTH, "String flag default exceeds 1024-byte limit.");
    std::copy_n(str, N, value);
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
   * @param dur Source duration converted to Rep/Period.
   */
  template <typename OtherRep, typename OtherPeriod>
    requires std::convertible_to<
        std::chrono::duration<OtherRep, OtherPeriod>,
        std::chrono::duration<Rep, Period>>
  constexpr flag_default(
      std::chrono::duration<OtherRep, OtherPeriod> dur) noexcept
      : count(std::chrono::duration<Rep, Period>(dur).count()) {}

  /**
   * @brief Converts the stored tick count back to std::chrono::duration.
   */
  [[nodiscard]] constexpr std::chrono::duration<Rep, Period>
  to_value() const noexcept {
    return std::chrono::duration<Rep, Period>(count);
  }
};

/**
 * @brief Parsed numeric/unit components for a duration string.
 */
struct parsed_duration {
  bool is_double = false;
  std::int64_t int_value = 0;
  double double_value = 0.0;
  std::int64_t unit_num = 1;
  std::int64_t unit_den = 1;
};

/**
 * @brief Snapshot of a flag's prior value and tier for RAII restoration.
 */
struct override_snapshot {
  std::string name;
  std::any previous_value;
  flag_tier previous_tier = flag_tier::DEFAULT;
};

/**
 * @brief Read-only summary of a registered flag descriptor.
 */
struct flag_info {
  std::string name;
  std::string type_name;
  std::string help;
  std::string default_value_str;
  std::string current_value_str;
  bool is_bool = false;
  flag_tier tier = flag_tier::DEFAULT;
};

/**
 * @brief Internal descriptor stored in the global flag registry table.
 */
struct flag_descriptor {
  std::string name;
  std::string type_name;
  std::string help;
  std::string default_value_str;
  bool is_bool = false;
  flag_tier tier = flag_tier::DEFAULT;
  void* storage = nullptr;
  std::any (*snapshot_fn)(const void* storage) = nullptr;
  void (*restore_fn)(void* storage, std::any&& value) noexcept = nullptr;
  void (*parse_and_set_fn)(void* storage, std::string_view raw) = nullptr;
  void (*set_typed_fn)(void* storage, std::any&& value) = nullptr;
  void (*reset_fn)(void* storage) = nullptr;
  std::string (*format_fn)(const void* storage) = nullptr;
};

/**
 * @brief Parses a case-insensitive boolean flag literal.
 */
[[nodiscard]] bool parse_bool(std::string_view raw);

/**
 * @brief Parses a finite floating-point flag literal.
 */
[[nodiscard]] double parse_double(std::string_view raw);

/**
 * @brief Parses a duration literal with ns, us, ms, s, m, or h suffix.
 */
[[nodiscard]] parsed_duration parse_duration_parts(std::string_view raw);

/**
 * @brief Formats a duration with its canonical unit suffix.
 */
[[nodiscard]] std::string
format_duration_parts(std::int64_t count, std::int64_t num, std::int64_t den);

// Converts an integer tick count and unit ratio into Duration with bounds
// checks.
template <typename Duration, typename SourceDuration>
[[nodiscard]] Duration _convert_duration_checked(SourceDuration source) {
  const auto min_in_source =
      std::chrono::duration_cast<SourceDuration>(Duration::min());
  const auto max_in_source =
      std::chrono::duration_cast<SourceDuration>(Duration::max());
  if (source < min_in_source || source > max_in_source) {
    throw std::invalid_argument("Duration flag value out of range.");
  }
  return std::chrono::duration_cast<Duration>(source);
}

// Converts parsed duration components to Duration for any supported unit.
template <typename Duration, typename UnitRatio>
[[nodiscard]] Duration _apply_duration_unit(const parsed_duration& parsed) {
  if (parsed.is_double) {
    const std::chrono::duration<double, UnitRatio> source(parsed.double_value);
    const auto min_d =
        std::chrono::duration<double, UnitRatio>(Duration::min());
    const auto max_d =
        std::chrono::duration<double, UnitRatio>(Duration::max());
    if (source < min_d || source > max_d) {
      throw std::invalid_argument("Duration flag value out of range.");
    }
    return std::chrono::round<Duration>(source);
  }
  return _convert_duration_checked<Duration>(
      std::chrono::duration<std::int64_t, UnitRatio>(parsed.int_value));
}

/**
 * @brief Parses a string representation into typed flag value T.
 *
 * @tparam T Supported flag type.
 *
 * @param raw Raw string token to parse.
 *
 * @throws std::invalid_argument If raw is not valid for T.
 *
 * @return Parsed value of type T.
 */
template <typename T>
[[nodiscard]] T parse_flag_value(std::string_view raw) {
  if constexpr (std::same_as<T, std::string>) {
    return std::string(raw);
  } else if constexpr (std::same_as<T, bool>) {
    return parse_bool(raw);
  } else if constexpr (std::same_as<T, double>) {
    return parse_double(raw);
  } else if constexpr (std::integral<T>) {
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
  } else if constexpr (IS_CHRONO_DURATION_V<T>) {
    const parsed_duration parts = parse_duration_parts(raw);
    if (parts.unit_num == 1 && parts.unit_den == 1000000000LL) {
      return _apply_duration_unit<T, std::nano>(parts);
    }
    if (parts.unit_num == 1 && parts.unit_den == 1000000LL) {
      return _apply_duration_unit<T, std::micro>(parts);
    }
    if (parts.unit_num == 1 && parts.unit_den == 1000LL) {
      return _apply_duration_unit<T, std::milli>(parts);
    }
    if (parts.unit_num == 1 && parts.unit_den == 1) {
      return _apply_duration_unit<T, std::ratio<1>>(parts);
    }
    if (parts.unit_num == 60 && parts.unit_den == 1) {
      return _apply_duration_unit<T, std::ratio<60>>(parts);
    }
    if (parts.unit_num == 3600 && parts.unit_den == 1) {
      return _apply_duration_unit<T, std::ratio<3600>>(parts);
    }
    throw std::invalid_argument("Unsupported duration unit.");
  }
}

/**
 * @brief Formats a typed flag value T into a human-readable string.
 */
template <typename T>
[[nodiscard]] std::string format_flag_value(const T& value) {
  if constexpr (std::same_as<T, std::string>) {
    return value;
  } else if constexpr (std::same_as<T, bool>) {
    return value ? "true" : "false";
  } else if constexpr (std::same_as<T, double>) {
    return std::format("{}", value);
  } else if constexpr (std::integral<T>) {
    return std::to_string(value);
  } else if constexpr (IS_CHRONO_DURATION_V<T>) {
    using period = typename T::period;
    return format_duration_parts(
        static_cast<std::int64_t>(value.count()),
        static_cast<std::int64_t>(period::num),
        static_cast<std::int64_t>(period::den));
  }
}

/**
 * @brief Returns the canonical type name string for T.
 */
template <typename T>
[[nodiscard]] std::string flag_type_name() {
  if constexpr (std::same_as<T, std::string>) {
    return "string";
  } else if constexpr (std::same_as<T, bool>) {
    return "bool";
  } else if constexpr (std::same_as<T, double>) {
    return "double";
  } else if constexpr (std::same_as<T, int>) {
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
  } else if constexpr (std::unsigned_integral<T>) {
    return "uint";
  } else if constexpr (IS_CHRONO_DURATION_V<T>) {
    return "duration";
  }
}

/**
 * @brief Registers a flag descriptor in the global synchronized table.
 *
 * @throws std::invalid_argument If name is empty.
 * @throws std::runtime_error    If another flag already uses the same name.
 */
void register_flag(flag_descriptor descriptor);

/**
 * @brief Unregisters a flag descriptor if its storage matches.
 */
void unregister_flag(std::string_view name, const void* storage) noexcept;

/**
 * @brief Returns sorted snapshots of all registered flag descriptors.
 */
[[nodiscard]] std::vector<flag_info> list_flag_descriptors();

/**
 * @brief Returns true if a flag with the given name is registered.
 */
[[nodiscard]] bool has_flag(std::string_view name);

/**
 * @brief Returns true if the registered flag has boolean type.
 *
 * @throws std::invalid_argument If name is not registered.
 */
[[nodiscard]] bool is_bool_flag(std::string_view name);

/**
 * @brief Resets all registered flags to their compiled default values/tiers.
 */
void reset_all_flags();

/**
 * @brief Sets a registered flag by parsing raw string at the given tier.
 *
 * @throws std::invalid_argument If name is unknown or raw fails to parse.
 */
void set_flag_from_string(
    std::string_view name, std::string_view raw, flag_tier tier);

/**
 * @brief Sets a registered flag from raw string only if current tier is lower.
 *
 * @throws std::invalid_argument If name is unknown or raw fails to parse.
 */
void apply_flag_if_lower_tier(
    std::string_view name, std::string_view raw, flag_tier tier);

/**
 * @brief Sets a typed override on a registered flag and returns its snapshot.
 *
 * @throws std::invalid_argument If name is unknown or value type mismatches.
 */
[[nodiscard]] override_snapshot
set_flag_override_typed(std::string_view name, std::any value);

/**
 * @brief Sets a string-parsed override on a flag and returns its snapshot.
 *
 * @throws std::invalid_argument If name is unknown or raw fails to parse.
 */
[[nodiscard]] override_snapshot
set_flag_override_string(std::string_view name, std::string_view raw);

/**
 * @brief Restores a flag's value and tier from a prior override snapshot.
 */
void restore_flag_override(override_snapshot&& snapshot) noexcept;

} // namespace flags_internal

/**
 * @brief Declares and registers a typed command-line/config flag.
 *
 * Thread safety: Registration and override/parse mutations are internally
 * synchronized. Read access via operator()() and get() is lock-free and safe
 * after startup flag resolution completes.
 *
 * @tparam T       Supported flag value type.
 * @tparam Name    Unique compile-time flag name.
 * @tparam Default Compile-time default value.
 * @tparam Help    Human-readable description shown in --help output.
 */
template <
    typename T,
    fixed_string Name,
    flags_internal::flag_default<T> Default,
    fixed_string Help>
  requires flags_internal::is_supported_flag_type<T>
class flag_registry {
public:
  using value_type = T;

  /**
   * @brief Constructs the flag storage and registers its descriptor globally.
   *
   * @throws std::runtime_error If another flag already registered Name.
   */
  flag_registry() : _value(Default.to_value()) {
    flags_internal::flag_descriptor descriptor;
    descriptor.name = std::string(Name.view());
    descriptor.type_name = flags_internal::flag_type_name<T>();
    descriptor.help = std::string(Help.view());
    descriptor.default_value_str = flags_internal::format_flag_value(_value);
    descriptor.is_bool = std::same_as<T, bool>;
    descriptor.tier = flags_internal::flag_tier::DEFAULT;
    descriptor.storage = &_value;
    descriptor.snapshot_fn = +[](const void* storage) -> std::any {
      return std::any(*static_cast<const T*>(storage));
    };
    descriptor.restore_fn = +[](void* storage, std::any&& value) noexcept {
      *static_cast<T*>(storage) = std::move(*std::any_cast<T>(&value));
    };
    descriptor.parse_and_set_fn = +[](void* storage, std::string_view raw) {
      *static_cast<T*>(storage) = flags_internal::parse_flag_value<T>(raw);
    };
    descriptor.set_typed_fn = +[](void* storage, std::any&& value) {
      T* typed = std::any_cast<T>(&value);
      if (typed == nullptr) {
        throw std::invalid_argument("Flag override type mismatch.");
      }
      *static_cast<T*>(storage) = std::move(*typed);
    };
    descriptor.reset_fn =
        +[](void* storage) { *static_cast<T*>(storage) = Default.to_value(); };
    descriptor.format_fn = +[](const void* storage) -> std::string {
      return flags_internal::format_flag_value(*static_cast<const T*>(storage));
    };
    flags_internal::register_flag(std::move(descriptor));
  }

  flag_registry(const flag_registry&) = delete;
  flag_registry& operator=(const flag_registry&) = delete;
  flag_registry(flag_registry&&) = delete;
  flag_registry& operator=(flag_registry&&) = delete;

  /**
   * @brief Unregisters this flag descriptor if it still owns the entry.
   */
  ~flag_registry() { flags_internal::unregister_flag(Name.view(), &_value); }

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
};

} // namespace woof
