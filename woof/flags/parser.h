#pragma once

#include <cstdint>
#include <functional>
#include <iostream>
#include <ostream>
#include <source_location>
#include <string>
#include <unordered_map>
#include <vector>

namespace woof {
namespace flags_internal {

// Callback returning flag-name-to-raw-value overrides from a config.
using config_source_fn =
    std::move_only_function<std::unordered_map<std::string, std::string>()>;

// Registers a configuration flag source for config-tier resolution.
std::uint64_t register_config_source(
    config_source_fn source,
    std::source_location location = std::source_location::current());

// Unregisters a previously registered configuration flag source.
void unregister_config_source(std::uint64_t source_id) noexcept;

} // namespace flags_internal

/**
 * @brief Options controlling woof::parse_flags behavior.
 */
struct parse_flags_options {
  bool exit_on_help = true;
};

/**
 * @brief Result returned by woof::try_parse_flags.
 */
struct parse_flags_result {
  std::vector<char*> remaining_args;
  bool help_requested = false;
};

/**
 * @brief Formats help documentation for all registered woof flags.
 *
 * @return Multi-line help text listing flag names, types, defaults, and help.
 */
[[nodiscard]] std::string format_flags_help();

/**
 * @brief Applies registered config flag sources without clobbering
 * CLI/overrides.
 *
 * @throws std::invalid_argument If a config references an unknown or invalid
 * flag.
 * @throws std::runtime_error    If multiple configs specify conflicting values.
 */
void apply_config_flags();

/**
 * @brief Resolves woof flags across default, config, and CLI sources without
 *        exiting, compacting argc and argv in place to the unused arguments.
 *
 * Recognized woof flags are consumed and removed from argv. Unrecognized flags,
 * positional arguments, "--", and "--help"/"-h" are preserved in
 * argv[0..argc-1] so callers can pass the remaining arguments to another flag
 * parser (such as absl::ParseCommandLine).
 *
 * @param argc
 *   Argument count from main; updated in place to the remaining argument count.
 * @param argv
 *   Argument vector from main; compacted in place with unused arguments.
 * @param help_out
 *   Output stream receiving woof flag help text on --help or -h.
 *
 * @throws std::invalid_argument On unknown config flag or invalid flag value.
 * @throws std::runtime_error    On unresolved config flag conflicts.
 *
 * @return Remaining arguments and whether help was requested.
 */
parse_flags_result
try_parse_flags(int& argc, char* argv[], std::ostream& help_out = std::cout);

/**
 * @brief Resolves woof flags, compacting argc and argv in place to the unused
 *        arguments, and optionally exits with status 0 on --help or -h.
 *
 * Set options.exit_on_help = false when chaining another flag parser (such as
 * absl::ParseCommandLine) after woof::parse_flags so the downstream parser also
 * receives --help/-h.
 *
 * @param argc
 *   Argument count from main; updated in place to the remaining argument count.
 * @param argv
 *   Argument vector from main; compacted in place with unused arguments.
 * @param options
 *   Options controlling whether --help or -h exits immediately.
 *
 * @return Remaining arguments after woof flag parsing (matching
 *         argv[0..argc-1]).
 */
std::vector<char*>
parse_flags(int& argc, char* argv[], const parse_flags_options& options = {});

} // namespace woof
