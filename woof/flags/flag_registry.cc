#include "woof/flags/flag_registry.h"

#include <algorithm>
#include <any>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <format>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace woof::flags_internal {
namespace {

struct _registry_state {
  std::mutex mutex;
  std::unordered_map<std::string, flag_descriptor> descriptors;
};

// Returns the heap-allocated global flag registry state (never destroyed).
_registry_state& _get_registry_state() {
  static _registry_state* state = new _registry_state();
  return *state;
}

// Lowercases an ASCII string view for case-insensitive keyword matching.
std::string _ascii_lower(std::string_view input) {
  std::string lowered;
  lowered.reserve(input.size());
  for (unsigned char ch : input) {
    lowered.push_back(static_cast<char>(std::tolower(ch)));
  }
  return lowered;
}

// Looks up a flag descriptor by name while holding _registry_state::mutex.
flag_descriptor&
_find_descriptor_locked(_registry_state& state, std::string_view name) {
  auto itr = state.descriptors.find(std::string(name));
  if (itr == state.descriptors.end()) {
    throw std::invalid_argument("Unknown flag: " + std::string(name));
  }
  return itr->second;
}

} // namespace

bool parse_bool(std::string_view raw) {
  const std::string lowered = _ascii_lower(raw);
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

parsed_duration parse_duration_parts(std::string_view raw) {
  if (raw.empty()) {
    throw std::invalid_argument("Empty duration flag value.");
  }

  struct _unit_suffix {
    std::string_view suffix;
    std::int64_t num;
    std::int64_t den;
  };
  static constexpr _unit_suffix UNITS[] = {
      {"ns", 1, 1000000000LL},
      {"us", 1, 1000000LL},
      {"ms", 1, 1000LL},
      {"s", 1, 1},
      {"m", 60, 1},
      {"h", 3600, 1},
  };

  std::int64_t unit_num = 0;
  std::int64_t unit_den = 0;
  std::string_view number_part;
  for (const _unit_suffix& unit : UNITS) {
    if (raw.ends_with(unit.suffix)) {
      unit_num = unit.num;
      unit_den = unit.den;
      number_part = raw.substr(0, raw.size() - unit.suffix.size());
      break;
    }
  }
  if (unit_den == 0 || number_part.empty()) {
    throw std::invalid_argument(
        "Invalid duration flag value: " + std::string(raw));
  }

  parsed_duration parsed;
  parsed.unit_num = unit_num;
  parsed.unit_den = unit_den;

  const bool looks_decimal = number_part.find('.') != std::string_view::npos ||
      number_part.find('e') != std::string_view::npos ||
      number_part.find('E') != std::string_view::npos;
  const char* begin = number_part.data();
  const char* end = number_part.data() + number_part.size();
  if (looks_decimal) {
    double double_val = 0.0;
    const std::from_chars_result result =
        std::from_chars(begin, end, double_val);
    if (result.ec != std::errc{} || result.ptr != end ||
        !std::isfinite(double_val)) {
      throw std::invalid_argument(
          "Invalid duration flag value: " + std::string(raw));
    }
    parsed.is_double = true;
    parsed.double_value = double_val;
    return parsed;
  }

  std::int64_t int_val = 0;
  const std::from_chars_result result = std::from_chars(begin, end, int_val);
  if (result.ec != std::errc{} || result.ptr != end) {
    throw std::invalid_argument(
        "Invalid duration flag value: " + std::string(raw));
  }
  parsed.is_double = false;
  parsed.int_value = int_val;
  return parsed;
}

std::string
format_duration_parts(std::int64_t count, std::int64_t num, std::int64_t den) {
  if (num == 1 && den == 1000000000LL) return std::format("{}ns", count);
  if (num == 1 && den == 1000000LL) return std::format("{}us", count);
  if (num == 1 && den == 1000LL) return std::format("{}ms", count);
  if (num == 1 && den == 1) return std::format("{}s", count);
  if (num == 60 && den == 1) return std::format("{}m", count);
  if (num == 3600 && den == 1) return std::format("{}h", count);
  const double seconds = static_cast<double>(count) * static_cast<double>(num) /
      static_cast<double>(den);
  return std::format("{}s", seconds);
}

void register_flag(flag_descriptor descriptor) {
  if (descriptor.name.empty()) {
    throw std::invalid_argument("Flag name must not be empty.");
  }
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  const auto [itr, inserted] =
      state.descriptors.emplace(descriptor.name, std::move(descriptor));
  if (!inserted) {
    throw std::runtime_error(
        "Duplicate flag registration: " + itr->second.name);
  }
}

void unregister_flag(std::string_view name, const void* storage) noexcept {
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  auto itr = state.descriptors.find(std::string(name));
  if (itr != state.descriptors.end() && itr->second.storage == storage) {
    state.descriptors.erase(itr);
  }
}

std::vector<flag_info> list_flag_descriptors() {
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  std::vector<flag_info> result;
  result.reserve(state.descriptors.size());
  for (const auto& [name, desc] : state.descriptors) {
    flag_info info;
    info.name = desc.name;
    info.type_name = desc.type_name;
    info.help = desc.help;
    info.default_value_str = desc.default_value_str;
    info.current_value_str = desc.format_fn(desc.storage);
    info.is_bool = desc.is_bool;
    info.tier = desc.tier;
    result.push_back(std::move(info));
  }
  std::sort(
      result.begin(),
      result.end(),
      [](const flag_info& lhs, const flag_info& rhs) {
        return lhs.name < rhs.name;
      });
  return result;
}

bool has_flag(std::string_view name) {
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  return state.descriptors.contains(std::string(name));
}

bool is_bool_flag(std::string_view name) {
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  return _find_descriptor_locked(state, name).is_bool;
}

void reset_all_flags() {
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  for (auto& [name, desc] : state.descriptors) {
    desc.reset_fn(desc.storage);
    desc.tier = flag_tier::DEFAULT;
  }
}

void set_flag_from_string(
    std::string_view name, std::string_view raw, flag_tier tier) {
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  flag_descriptor& desc = _find_descriptor_locked(state, name);
  desc.parse_and_set_fn(desc.storage, raw);
  desc.tier = tier;
}

void apply_flag_if_lower_tier(
    std::string_view name, std::string_view raw, flag_tier tier) {
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  flag_descriptor& desc = _find_descriptor_locked(state, name);
  if (static_cast<int>(desc.tier) >= static_cast<int>(tier)) { return; }
  desc.parse_and_set_fn(desc.storage, raw);
  desc.tier = tier;
}

override_snapshot
set_flag_override_typed(std::string_view name, std::any value) {
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  flag_descriptor& desc = _find_descriptor_locked(state, name);
  override_snapshot snapshot;
  snapshot.name = desc.name;
  snapshot.previous_value = desc.snapshot_fn(desc.storage);
  snapshot.previous_tier = desc.tier;
  desc.set_typed_fn(desc.storage, std::move(value));
  desc.tier = flag_tier::OVERRIDE;
  return snapshot;
}

override_snapshot
set_flag_override_string(std::string_view name, std::string_view raw) {
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  flag_descriptor& desc = _find_descriptor_locked(state, name);
  override_snapshot snapshot;
  snapshot.name = desc.name;
  snapshot.previous_value = desc.snapshot_fn(desc.storage);
  snapshot.previous_tier = desc.tier;
  desc.parse_and_set_fn(desc.storage, raw);
  desc.tier = flag_tier::OVERRIDE;
  return snapshot;
}

void restore_flag_override(override_snapshot&& snapshot) noexcept {
  if (snapshot.name.empty()) return;
  _registry_state& state = _get_registry_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  auto itr = state.descriptors.find(snapshot.name);
  if (itr == state.descriptors.end()) return;
  itr->second.restore_fn(
      itr->second.storage, std::move(snapshot.previous_value));
  itr->second.tier = snapshot.previous_tier;
}

} // namespace woof::flags_internal
