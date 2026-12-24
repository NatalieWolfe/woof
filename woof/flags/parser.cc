#include "woof/flags/parser.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <mutex>
#include <ostream>
#include <set>
#include <source_location>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "absl/flags/parse.h"
#include "absl/flags/reflection.h"
#include "woof/flags/flag_registry.h"

namespace woof {
namespace flags_internal {
namespace {

struct config_entry {
  std::uint64_t id = 0;
  config_source_fn source;
  std::source_location registered_at = std::source_location::current();
};

struct config_state {
  std::mutex mutex;
  std::uint64_t next_id = 1;
  std::vector<config_entry> entries;
};

// Acquires the config source registry mutex and returns the lock with state.
std::pair<std::unique_lock<std::mutex>, config_state&> get_config_state() {
  static config_state* state = new config_state();
  return {std::unique_lock<std::mutex>(state->mutex), *state};
}

} // namespace

std::uint64_t
register_config_source(config_source_fn source, std::source_location location) {
  if (!source) {
    throw std::invalid_argument("Config source callback must not be empty.");
  }
  auto [lock, state] = get_config_state();
  const std::uint64_t id = state.next_id++;
  state.entries.push_back({
      .id = id,
      .source = std::move(source),
      .registered_at = location,
  });
  return id;
}

void unregister_config_source(std::uint64_t source_id) noexcept {
  auto [lock, state] = get_config_state();
  std::erase_if(state.entries, [source_id](const config_entry& entry) {
    return entry.id == source_id;
  });
}

} // namespace flags_internal

namespace {

struct collected_config {
  std::unordered_map<std::string, std::string> values;
  std::source_location registered_at = std::source_location::current();
};

// Collects all key-value overrides across registered config sources.
std::vector<collected_config> collect_config_maps() {
  auto [lock, state] = flags_internal::get_config_state();
  std::vector<collected_config> configs;
  configs.reserve(state.entries.size());
  for (flags_internal::config_entry& entry : state.entries) {
    configs.push_back({
        .values = entry.source(),
        .registered_at = entry.registered_at,
    });
  }
  return configs;
}

// Throws std::runtime_error describing any unresolved config conflicts.
void throw_on_conflicts(const std::set<std::string>& conflicts) {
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

// Applies config maps; records conflicting flag names into conflicts.
void apply_config_maps(
    const std::vector<collected_config>& configs,
    bool overwrite_existing_config,
    std::set<std::string>& conflicts) {
  std::unordered_map<std::string, std::string> seen_values;
  for (const collected_config& config : configs) {
    for (const auto& [flag_name, raw_value] : config.values) {
      if (!flags_internal::has_flag(flag_name)) {
        throw std::invalid_argument(
            std::format(
                "Unknown flag '{}' in woof::config registered at {}:{}.",
                flag_name,
                config.registered_at.file_name(),
                config.registered_at.line()));
      }
      auto [iterator, inserted] = seen_values.emplace(flag_name, raw_value);
      if (!inserted && iterator->second != raw_value) {
        conflicts.insert(flag_name);
      }
      if (overwrite_existing_config) {
        flags_internal::set_flag_from_string(
            flag_name, raw_value, flags_internal::flag_value_source::CONFIG);
      } else {
        flags_internal::apply_flag_if_higher_priority_source(
            flag_name, raw_value, flags_internal::flag_value_source::CONFIG);
      }
    }
  }
}

// Parses CLI tokens, updating flags at CLI source and clearing resolved
// conflicts. Populates absl_args (preserving "--" for Abseil) and
// result.remaining_args.
void parse_cli_tokens(
    int argc,
    char* argv[],
    std::ostream& help_out,
    std::set<std::string>& conflicts,
    std::vector<char*>& absl_args,
    parse_flags_result& result) {
  if (argc <= 0 || argv == nullptr) return;
  absl_args.push_back(argv[0]);
  result.remaining_args.push_back(argv[0]);

  bool stop_parsing = false;
  bool help_written = false;
  for (int index = 1; index < argc; ++index) {
    const std::string_view token(argv[index]);
    if (stop_parsing) {
      absl_args.push_back(argv[index]);
      result.remaining_args.push_back(argv[index]);
      continue;
    }
    if (token == "--") {
      stop_parsing = true;
      absl_args.push_back(argv[index]);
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
      absl_args.push_back(argv[index]);
      result.remaining_args.push_back(argv[index]);
      continue;
    }

    // Parse flags with `=` values.
    const std::string_view body = token.substr(2);
    const std::size_t equals_position = body.find('=');
    if (equals_position != std::string_view::npos) {
      const std::string_view name = body.substr(0, equals_position);
      const std::string_view value = body.substr(equals_position + 1);
      if (flags_internal::has_flag(name)) {
        flags_internal::set_flag_from_string(
            name, value, flags_internal::flag_value_source::CLI);
        conflicts.erase(std::string(name));
      } else {
        absl_args.push_back(argv[index]);
        result.remaining_args.push_back(argv[index]);
      }
      continue;
    }

    if (flags_internal::has_flag(body)) {
      // Boolean flags don't need a value specified.
      if (flags_internal::is_bool_flag(body)) {
        flags_internal::set_flag_from_string(
            body, "true", flags_internal::flag_value_source::CLI);
        conflicts.erase(std::string(body));
      } else {
        if (index + 1 >= argc) {
          throw std::invalid_argument(
              "Missing value for flag --" + std::string(body));
        }
        // If the next arg is not a flag, use it as the value.
        const std::string_view next_value(argv[index + 1]);
        if (next_value.starts_with("--") || next_value == "-h") {
          throw std::invalid_argument(
              std::format(
                  "Missing value for flag --{} (next argument '{}' looks like "
                  "a flag; use --{}=... to pass a flag-like value).",
                  body,
                  next_value,
                  body));
        }
        ++index;
        flags_internal::set_flag_from_string(
            body, next_value, flags_internal::flag_value_source::CLI);
        conflicts.erase(std::string(body));
      }
      continue;
    }

    // Boolean flags may be negated by prefixing "no", "no-", or "no_".
    if (body.starts_with("no") && body.size() > 2) {
      static constexpr std::string_view NEGATION_PREFIXES[] = {
          "no-",
          "no_",
          "no",
      };
      bool matched_negation = false;
      for (std::string_view prefix : NEGATION_PREFIXES) {
        if (!body.starts_with(prefix) || body.size() <= prefix.size()) {
          continue;
        }
        const std::string_view positive_name = body.substr(prefix.size());
        if (flags_internal::has_flag(positive_name) &&
            flags_internal::is_bool_flag(positive_name)) {
          flags_internal::set_flag_from_string(
              positive_name, "false", flags_internal::flag_value_source::CLI);
          conflicts.erase(std::string(positive_name));
          matched_negation = true;
          break;
        }
      }
      if (matched_negation) continue;
    }

    absl_args.push_back(argv[index]);
    result.remaining_args.push_back(argv[index]);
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
  } else {
    for (const flags_internal::flag_info& info : descriptors) {
      stream << "  --" << info.name << " (" << info.type_name
             << ", default=" << info.default_value << ")";
      if (!info.help.empty()) stream << ": " << info.help;
      stream << "\n";
    }
  }

  std::vector<const absl::CommandLineFlag*> absl_flags;
  for (const auto& [name, flag] : absl::GetAllFlags()) {
    if (flag != nullptr && !flag->IsRetired()) absl_flags.push_back(flag);
  }
  if (!absl_flags.empty()) {
    std::sort(
        absl_flags.begin(),
        absl_flags.end(),
        [](const absl::CommandLineFlag* left,
           const absl::CommandLineFlag* right) {
          return left->Name() < right->Name();
        });
    stream << "\nabsl flags:\n";
    for (const absl::CommandLineFlag* flag : absl_flags) {
      stream << "  --" << flag->Name() << " (default=" << flag->DefaultValue()
             << ")";
      const std::string help = flag->Help();
      if (!help.empty()) stream << ": " << help;
      stream << "\n";
    }
  }
  return stream.str();
}

void apply_config_flags() {
  const std::vector<collected_config> configs = collect_config_maps();
  std::set<std::string> conflicts;
  apply_config_maps(configs, false, conflicts);

  if (!conflicts.empty()) {
    const std::vector<flags_internal::flag_info> descriptors =
        flags_internal::list_flag_descriptors();
    for (const flags_internal::flag_info& info : descriptors) {
      if (info.source == flags_internal::flag_value_source::CLI ||
          info.source == flags_internal::flag_value_source::OVERRIDE) {
        conflicts.erase(info.name);
      }
    }
    throw_on_conflicts(conflicts);
  }
}

parse_flags_result
try_parse_flags(int argc, char* argv[], std::ostream& help_out) {
  flags_internal::reset_all_flags();

  const std::vector<collected_config> configs = collect_config_maps();
  std::set<std::string> conflicts;
  apply_config_maps(configs, true, conflicts);

  std::vector<char*> absl_args;
  parse_flags_result result;
  parse_cli_tokens(argc, argv, help_out, conflicts, absl_args, result);
  if (!result.help_requested) {
    throw_on_conflicts(conflicts);
    if (!absl_args.empty()) {
      const int remaining_argc = static_cast<int>(absl_args.size());
      result.remaining_args =
          absl::ParseCommandLine(remaining_argc, absl_args.data());
    }
  }
  return result;
}

std::vector<char*> parse_flags(int argc, char* argv[]) {
  parse_flags_result result = try_parse_flags(argc, argv, std::cout);
  if (result.help_requested) std::exit(0);
  return result.remaining_args;
}

} // namespace woof
