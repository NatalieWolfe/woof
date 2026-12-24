#include "woof/flags/flag_registry.h"

#include <algorithm>
#include <any>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <limits>
#include <mutex>
#include <source_location>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace woof::flags_internal {
namespace {

struct duration_unit {
  std::string_view suffix;
  std::int64_t numerator;
  std::int64_t denominator;
};

// Ordered longest suffix first so multi-character units match before "s"/"m".
constexpr duration_unit DURATION_UNITS[] = {
    {.suffix = "ns", .numerator = 1, .denominator = 1000000000LL},
    {.suffix = "us", .numerator = 1, .denominator = 1000000LL},
    {.suffix = "ms", .numerator = 1, .denominator = 1000LL},
    {.suffix = "s", .numerator = 1, .denominator = 1},
    {.suffix = "m", .numerator = 60, .denominator = 1},
    {.suffix = "h", .numerator = 3600, .denominator = 1},
};

struct transparent_string_hash {
  using is_transparent = void;

  [[nodiscard]] std::size_t operator()(std::string_view value) const noexcept {
    return std::hash<std::string_view>{}(value);
  }
};

struct registry_state {
  std::mutex mutex;
  std::uint64_t next_registration_id = 1;
  std::unordered_map<
      std::string,
      flag_descriptor,
      transparent_string_hash,
      std::equal_to<>>
      descriptors;
};

// Acquires the global registry mutex and returns the lock with the state.
std::pair<std::unique_lock<std::mutex>, registry_state&> get_registry_state() {
  static registry_state* state = new registry_state();
  return {std::unique_lock<std::mutex>(state->mutex), *state};
}

// Lowercases an ASCII string view for case-insensitive keyword matching.
std::string ascii_lower(std::string_view input) {
  std::string lowered;
  lowered.reserve(input.size());
  for (unsigned char character : input) {
    lowered.push_back(static_cast<char>(std::tolower(character)));
  }
  return lowered;
}

// Looks up a flag descriptor by name. Caller must hold state.mutex.
flag_descriptor&
find_descriptor_unsafe(registry_state& state, std::string_view name) {
  auto iterator = state.descriptors.find(name);
  if (iterator == state.descriptors.end()) {
    throw std::invalid_argument("Unknown flag: " + std::string(name));
  }
  return iterator->second;
}

// Extracts an unsigned numeric prefix token from remaining duration text.
std::string_view consume_duration_number_token(
    std::string_view& remaining, std::string_view raw) {
  std::size_t index = 0;
  bool has_digit = false;
  bool has_decimal_point = false;

  while (index < remaining.size()) {
    const unsigned char character =
        static_cast<unsigned char>(remaining[index]);
    if (std::isdigit(character) != 0) {
      has_digit = true;
      ++index;
    } else if (remaining[index] == '.' && !has_decimal_point) {
      has_decimal_point = true;
      ++index;
    } else {
      break;
    }
  }

  if (has_digit && index < remaining.size() &&
      (remaining[index] == 'e' || remaining[index] == 'E')) {
    ++index;
    if (index < remaining.size() &&
        (remaining[index] == '+' || remaining[index] == '-')) {
      ++index;
    }
    bool has_exponent_digit = false;
    while (index < remaining.size() &&
           std::isdigit(static_cast<unsigned char>(remaining[index])) != 0) {
      has_exponent_digit = true;
      ++index;
    }
    if (!has_exponent_digit) {
      throw std::invalid_argument(
          "Invalid duration flag value: " + std::string(raw));
    }
  }

  if (!has_digit) {
    throw std::invalid_argument(
        "Invalid duration flag value: " + std::string(raw));
  }

  const std::string_view token = remaining.substr(0, index);
  remaining.remove_prefix(index);
  return token;
}

// Parses a duration component's numeric value with the overall duration sign.
std::variant<std::int64_t, double> parse_duration_number(
    std::string_view token, bool is_negative, std::string_view raw) {
  const bool looks_decimal = token.find('.') != std::string_view::npos ||
      token.find('e') != std::string_view::npos ||
      token.find('E') != std::string_view::npos;
  const char* begin = token.data();
  const char* end = token.data() + token.size();

  if (looks_decimal) {
    double double_value = 0.0;
    const std::from_chars_result result =
        std::from_chars(begin, end, double_value);
    if (result.ec != std::errc{} || result.ptr != end ||
        !std::isfinite(double_value)) {
      throw std::invalid_argument(
          "Invalid duration flag value: " + std::string(raw));
    }
    return is_negative ? -double_value : double_value;
  }

  std::uint64_t magnitude = 0;
  const std::from_chars_result result = std::from_chars(begin, end, magnitude);
  if (result.ec != std::errc{} || result.ptr != end) {
    throw std::invalid_argument(
        "Invalid duration flag value: " + std::string(raw));
  }

  constexpr std::uint64_t MAX_POSITIVE =
      static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
  if (!is_negative) {
    if (magnitude > MAX_POSITIVE) {
      throw std::invalid_argument(
          "Duration flag value out of range: " + std::string(raw));
    }
    return static_cast<std::int64_t>(magnitude);
  }

  constexpr std::uint64_t MAX_NEGATIVE = MAX_POSITIVE + 1ULL;
  if (magnitude > MAX_NEGATIVE) {
    throw std::invalid_argument(
        "Duration flag value out of range: " + std::string(raw));
  }
  if (magnitude == MAX_NEGATIVE) {
    return std::numeric_limits<std::int64_t>::min();
  }
  return -static_cast<std::int64_t>(magnitude);
}

// Matches and consumes a duration unit suffix at the start of remaining text.
duration_unit
match_duration_unit(std::string_view& remaining, std::string_view raw) {
  for (const duration_unit& unit : DURATION_UNITS) {
    if (remaining.starts_with(unit.suffix)) {
      remaining.remove_prefix(unit.suffix.size());
      return unit;
    }
  }
  throw std::invalid_argument(
      "Invalid duration flag value: " + std::string(raw));
}

} // namespace

bool parse_bool(std::string_view raw) {
  const std::string lowered = ascii_lower(raw);
  if (lowered == "true" || lowered == "1" || lowered == "yes" ||
      lowered == "on") {
    return true;
  }
  if (lowered == "false" || lowered == "0" || lowered == "no" ||
      lowered == "off") {
    return false;
  }
  throw std::invalid_argument(
      "Invalid boolean flag value: " + std::string(raw));
}

double parse_double(std::string_view raw) {
  if (raw.empty()) {
    throw std::invalid_argument("Empty floating-point flag value.");
  }
  double parsed = 0.0;
  const char* begin = raw.data();
  const char* end = raw.data() + raw.size();
  const std::from_chars_result result = std::from_chars(begin, end, parsed);
  if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(parsed)) {
    throw std::invalid_argument(
        "Invalid floating-point flag value: " + std::string(raw));
  }
  return parsed;
}

std::vector<parsed_duration_component>
parse_duration_parts(std::string_view raw) {
  if (raw.empty()) {
    throw std::invalid_argument("Empty duration flag value.");
  }

  std::string_view remaining = raw;
  bool is_negative = false;
  if (remaining.front() == '-') {
    is_negative = true;
    remaining.remove_prefix(1);
  } else if (remaining.front() == '+') {
    remaining.remove_prefix(1);
  }
  if (remaining.empty()) {
    throw std::invalid_argument(
        "Invalid duration flag value: " + std::string(raw));
  }

  std::vector<parsed_duration_component> components;
  while (!remaining.empty()) {
    const std::string_view number_token =
        consume_duration_number_token(remaining, raw);
    const std::variant<std::int64_t, double> value =
        parse_duration_number(number_token, is_negative, raw);
    const duration_unit unit = match_duration_unit(remaining, raw);
    components.push_back(
        parsed_duration_component{
            .value = value,
            .unit_numerator = unit.numerator,
            .unit_denominator = unit.denominator,
        });
  }
  return components;
}

std::string format_duration_parts(
    std::int64_t count, std::int64_t numerator, std::int64_t denominator) {
  for (const duration_unit& unit : DURATION_UNITS) {
    if (unit.numerator == numerator && unit.denominator == denominator) {
      return std::format("{}{}", count, unit.suffix);
    }
  }
  const double seconds = static_cast<double>(count) *
      static_cast<double>(numerator) / static_cast<double>(denominator);
  return std::format("{}s", seconds);
}

std::uint64_t register_flag(flag_descriptor descriptor) {
  if (descriptor.name.empty()) {
    throw std::invalid_argument("Flag name must not be empty.");
  }
  auto [lock, state] = get_registry_state();
  const std::uint64_t registration_id = state.next_registration_id++;
  descriptor.registration_id = registration_id;
  const std::source_location location = descriptor.defined_at;
  const auto [iterator, inserted] =
      state.descriptors.emplace(descriptor.name, std::move(descriptor));
  if (!inserted) {
    const std::source_location& existing = iterator->second.defined_at;
    throw std::runtime_error(
        std::format(
            "Duplicate flag registration '{}' at {}:{} "
            "(previously registered at {}:{}).",
            iterator->second.name,
            location.file_name(),
            location.line(),
            existing.file_name(),
            existing.line()));
  }
  return registration_id;
}

void unregister_flag(
    std::string_view name, std::uint64_t registration_id) noexcept {
  auto [lock, state] = get_registry_state();
  auto iterator = state.descriptors.find(name);
  if (iterator != state.descriptors.end() &&
      iterator->second.registration_id == registration_id) {
    state.descriptors.erase(iterator);
  }
}

std::vector<flag_info> list_flag_descriptors() {
  auto [lock, state] = get_registry_state();
  std::vector<flag_info> result;
  result.reserve(state.descriptors.size());
  for (const auto& [name, descriptor] : state.descriptors) {
    result.push_back(
        flag_info{
            .name = descriptor.name,
            .type_name = descriptor.type_name,
            .help = descriptor.help,
            .default_value = descriptor.default_value,
            .current_value = descriptor.format(descriptor.storage),
            .defined_at = descriptor.defined_at,
            .is_bool = descriptor.is_bool,
            .source = descriptor.source,
        });
  }
  std::sort(
      result.begin(),
      result.end(),
      [](const flag_info& left, const flag_info& right) {
        return left.name < right.name;
      });
  return result;
}

bool has_flag(std::string_view name) {
  auto [lock, state] = get_registry_state();
  return state.descriptors.contains(name);
}

bool is_bool_flag(std::string_view name) {
  auto [lock, state] = get_registry_state();
  return find_descriptor_unsafe(state, name).is_bool;
}

void reset_all_flags() {
  auto [lock, state] = get_registry_state();
  for (auto& [name, descriptor] : state.descriptors) {
    descriptor.reset(descriptor.storage);
    descriptor.source = flag_value_source::DEFAULT;
  }
}

void set_flag_from_string(
    std::string_view name, std::string_view raw, flag_value_source source) {
  auto [lock, state] = get_registry_state();
  flag_descriptor& descriptor = find_descriptor_unsafe(state, name);
  descriptor.parse_and_set(descriptor.storage, raw);
  descriptor.source = source;
}

void apply_flag_if_higher_priority_source(
    std::string_view name, std::string_view raw, flag_value_source source) {
  auto [lock, state] = get_registry_state();
  flag_descriptor& descriptor = find_descriptor_unsafe(state, name);
  if (static_cast<int>(descriptor.source) >= static_cast<int>(source)) return;
  descriptor.parse_and_set(descriptor.storage, raw);
  descriptor.source = source;
}

override_snapshot
set_flag_override_typed(std::string_view name, std::any value) {
  auto [lock, state] = get_registry_state();
  flag_descriptor& descriptor = find_descriptor_unsafe(state, name);
  override_snapshot snapshot{
      .name = descriptor.name,
      .previous_value = descriptor.snapshot(descriptor.storage),
      .previous_source = descriptor.source,
  };
  descriptor.set_typed(descriptor.storage, std::move(value));
  descriptor.source = flag_value_source::OVERRIDE;
  return snapshot;
}

override_snapshot
set_flag_override_string(std::string_view name, std::string_view raw) {
  auto [lock, state] = get_registry_state();
  flag_descriptor& descriptor = find_descriptor_unsafe(state, name);
  override_snapshot snapshot{
      .name = descriptor.name,
      .previous_value = descriptor.snapshot(descriptor.storage),
      .previous_source = descriptor.source,
  };
  descriptor.parse_and_set(descriptor.storage, raw);
  descriptor.source = flag_value_source::OVERRIDE;
  return snapshot;
}

void restore_flag_override(override_snapshot&& snapshot) noexcept {
  if (snapshot.name.empty()) return;
  auto [lock, state] = get_registry_state();
  auto iterator = state.descriptors.find(snapshot.name);
  if (iterator == state.descriptors.end()) return;
  iterator->second.restore(
      iterator->second.storage, std::move(snapshot.previous_value));
  iterator->second.source = snapshot.previous_source;
}

} // namespace woof::flags_internal
