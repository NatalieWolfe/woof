#pragma once

#include <cstdint>
#include <functional>
#include <iostream>
#include <ostream>
#include <string>
#include <unordered_map>
#include <vector>

namespace woof {

namespace flags_internal {

/**
 * @brief Callback returning flag-name-to-raw-value overrides from a config.
 */
using config_source_fn =
    std::move_only_function<std::unordered_map<std::string, std::string>()>;

/**
 * @brief Registers a configuration flag source for Tier 2 resolution.
 *
 * @param source Callable returning flag overrides when invoked.
 *
 * @return Identifier that can be passed to unregister_config_source.
 */
std::uint64_t register_config_source(config_source_fn source);

/**
 * @brief Unregisters a previously registered configuration flag source.
 *
 * @param source_id Identifier returned by register_config_source.
 */
void unregister_config_source(std::uint64_t source_id) noexcept;

} // namespace flags_internal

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
 * @brief Resolves flags across default, config, and CLI tiers without exiting.
 *
 * @param argc     Argument count from main.
 * @param argv     Argument vector from main.
 * @param help_out Output stream receiving help text on --help or -h.
 *
 * @throws std::invalid_argument On unknown config flag or invalid flag value.
 * @throws std::runtime_error    On unresolved config flag conflicts.
 *
 * @return Remaining positional arguments and whether help was requested.
 */
parse_flags_result
try_parse_flags(int argc, char* argv[], std::ostream& help_out = std::cout);

/**
 * @brief Resolves flags and exits with status 0 if --help or -h was passed.
 *
 * @param argc Argument count from main.
 * @param argv Argument vector from main.
 *
 * @return Remaining positional arguments after flag parsing.
 */
std::vector<char*> parse_flags(int argc, char* argv[]);

} // namespace woof
