#include "woof/flags/parser.h"

#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <ostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "woof/flags/flag_registry.h"

namespace woof {

namespace flags_internal {
namespace {

struct _config_entry {
  std::uint64_t id = 0;
  config_source_fn source;
};

struct _config_state {
  std::mutex mutex;
  std::uint64_t next_id = 1;
  std::vector<_config_entry> entries;
};

// Returns the heap-allocated config source registry (never destroyed).
_config_state& _get_config_state() {
  static _config_state* state = new _config_state();
  return *state;
}

} // namespace

std::uint64_t register_config_source(config_source_fn source) {
  if (!source) {
    throw std::invalid_argument("Config source callback must not be empty.");
  }
  _config_state& state = _get_config_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  const std::uint64_t id = state.next_id++;
  state.entries.push_back(_config_entry{id, std::move(source)});
  return id;
}

void unregister_config_source(std::uint64_t source_id) noexcept {
  _config_state& state = _get_config_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  for (auto itr = state.entries.begin(); itr != state.entries.end(); ++itr) {
    if (itr->id == source_id) {
      state.entries.erase(itr);
      return;
    }
  }
}

} // namespace flags_internal

namespace {

// Collects all key-value overrides across registered config sources.
std::vector<std::unordered_map<std::string, std::string>>
_collect_config_maps() {
  flags_internal::_config_state& state = flags_internal::_get_config_state();
  std::lock_guard<std::mutex> lock(state.mutex);
  std::vector<std::unordered_map<std::string, std::string>> maps;
  maps.reserve(state.entries.size());
  for (flags_internal::_config_entry& entry : state.entries) {
    maps.push_back(entry.source());
  }
  return maps;
}

// Throws std::runtime_error describing any unresolved config conflicts.
void _throw_on_conflicts(const std::set<std::string>& conflicts) {
  if (conflicts.empty()) return;
  std::ostringstream stream;
  stream << "Conflicting woof::config values for flag(s): ";
  bool first = true;
  for (const std::string& name : conflicts) {
    if (!first) stream << ", ";
    stream << name;
    first = false;
  }
  throw std::runtime_error(stream.str());
}

// Applies config maps at Tier 2; records conflicting flag names into conflicts.
void _apply_config_maps(
    const std::vector<std::unordered_map<std::string, std::string>>& maps,
    bool overwrite_existing_config,
    std::set<std::string>& conflicts) {
  std::unordered_map<std::string, std::string> seen_values;
  for (const auto& flag_map : maps) {
    for (const auto& [flag_name, raw_value] : flag_map) {
      if (!flags_internal::has_flag(flag_name)) {
        throw std::invalid_argument(
            "Unknown flag in woof::config: " + flag_name);
      }
      auto [itr, inserted] = seen_values.emplace(flag_name, raw_value);
      if (!inserted && itr->second != raw_value) {
        conflicts.insert(flag_name);
      }
      if (overwrite_existing_config) {
        flags_internal::set_flag_from_string(
            flag_name, raw_value, flags_internal::flag_tier::CONFIG);
      } else {
        flags_internal::apply_flag_if_lower_tier(
            flag_name, raw_value, flags_internal::flag_tier::CONFIG);
      }
    }
  }
}

// Parses CLI tokens, updating flags at CLI tier and clearing resolved
// conflicts.
void _parse_cli_tokens(
    int argc,
    char* argv[],
    std::ostream& help_out,
    std::set<std::string>& conflicts,
    parse_flags_result& result) {
  if (argc <= 0 || argv == nullptr) return;
  result.remaining_args.push_back(argv[0]);

  bool stop_parsing = false;
  bool help_written = false;
  for (int i = 1; i < argc; ++i) {
    const std::string_view token(argv[i]);
    if (stop_parsing) {
      result.remaining_args.push_back(argv[i]);
      continue;
    }
    if (token == "--") {
      stop_parsing = true;
      continue;
    }
    if (token == "--help" || token == "-h") {
      result.help_requested = true;
      if (!help_written) {
        help_out << format_flags_help();
        help_written = true;
      }
      continue;
    }
    if (!token.starts_with("--") || token.size() <= 2) {
      result.remaining_args.push_back(argv[i]);
      continue;
    }

    const std::string_view body = token.substr(2);
    const std::size_t eq_pos = body.find('=');
    if (eq_pos != std::string_view::npos) {
      const std::string_view name = body.substr(0, eq_pos);
      const std::string_view value = body.substr(eq_pos + 1);
      if (flags_internal::has_flag(name)) {
        flags_internal::set_flag_from_string(
            name, value, flags_internal::flag_tier::CLI);
        conflicts.erase(std::string(name));
      } else {
        result.remaining_args.push_back(argv[i]);
      }
      continue;
    }

    if (flags_internal::has_flag(body)) {
      if (flags_internal::is_bool_flag(body)) {
        flags_internal::set_flag_from_string(
            body, "true", flags_internal::flag_tier::CLI);
        conflicts.erase(std::string(body));
      } else {
        if (i + 1 >= argc) {
          throw std::invalid_argument(
              "Missing value for flag --" + std::string(body));
        }
        const std::string_view next_value(argv[++i]);
        flags_internal::set_flag_from_string(
            body, next_value, flags_internal::flag_tier::CLI);
        conflicts.erase(std::string(body));
      }
      continue;
    }

    if (body.starts_with("no") && body.size() > 2) {
      const std::string_view positive_name = body.substr(2);
      if (flags_internal::has_flag(positive_name) &&
          flags_internal::is_bool_flag(positive_name)) {
        flags_internal::set_flag_from_string(
            positive_name, "false", flags_internal::flag_tier::CLI);
        conflicts.erase(std::string(positive_name));
        continue;
      }
    }

    result.remaining_args.push_back(argv[i]);
  }
}

} // namespace

std::string format_flags_help() {
  const std::vector<flags_internal::flag_info> descriptors =
      flags_internal::list_flag_descriptors();
  std::ostringstream stream;
  stream << "woof flags:\n";
  if (descriptors.empty()) {
    stream << "  (none)\n";
    return stream.str();
  }
  for (const flags_internal::flag_info& info : descriptors) {
    stream << "  --" << info.name << " (" << info.type_name
           << ", default=" << info.default_value_str << ")";
    if (!info.help.empty()) { stream << ": " << info.help; }
    stream << "\n";
  }
  return stream.str();
}

void apply_config_flags() {
  const std::vector<std::unordered_map<std::string, std::string>> maps =
      _collect_config_maps();
  std::set<std::string> conflicts;
  _apply_config_maps(maps, false, conflicts);

  if (!conflicts.empty()) {
    const std::vector<flags_internal::flag_info> descriptors =
        flags_internal::list_flag_descriptors();
    for (const flags_internal::flag_info& info : descriptors) {
      if (info.tier == flags_internal::flag_tier::CLI ||
          info.tier == flags_internal::flag_tier::OVERRIDE) {
        conflicts.erase(info.name);
      }
    }
    _throw_on_conflicts(conflicts);
  }
}

parse_flags_result
try_parse_flags(int argc, char* argv[], std::ostream& help_out) {
  flags_internal::reset_all_flags();

  const std::vector<std::unordered_map<std::string, std::string>> maps =
      _collect_config_maps();
  std::set<std::string> conflicts;
  _apply_config_maps(maps, true, conflicts);

  parse_flags_result result;
  _parse_cli_tokens(argc, argv, help_out, conflicts, result);
  if (!result.help_requested) { _throw_on_conflicts(conflicts); }
  return result;
}

std::vector<char*> parse_flags(int argc, char* argv[]) {
  parse_flags_result result = try_parse_flags(argc, argv, std::cout);
  if (result.help_requested) { std::exit(0); }
  return result.remaining_args;
}

} // namespace woof
