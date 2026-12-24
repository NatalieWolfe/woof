#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace woof::protoc {

/**
 * @brief Converts a CamelCase or mixed-case identifier to snake_case.
 *
 * Handles acronyms cleanly (e.g., "HTTPServer" -> "http_server",
 * "GetUserID" -> "get_user_id", "ExampleService" -> "example_service").
 */
[[nodiscard]] std::string to_snake_case(std::string_view input);

/**
 * @brief Splits a dot-separated proto package into namespace segments.
 */
[[nodiscard]] std::vector<std::string>
split_proto_package(std::string_view proto_package);

/**
 * @brief Converts a proto package name into a C++ namespace path.
 *
 * Returns an empty string when proto_package is empty.
 */
[[nodiscard]] std::string
proto_package_to_cpp_namespace(std::string_view proto_package);

/**
 * @brief Derives the generated client class name from a proto service name.
 *
 * Converts service_name to snake_case, strips a trailing "_service" suffix if
 * non-empty prefix remains, and appends "_client".
 */
[[nodiscard]] std::string service_to_client_name(std::string_view service_name);

/**
 * @brief Strips a trailing ".proto" extension from a proto file path.
 */
[[nodiscard]] std::string
strip_proto_extension(std::string_view proto_filename);

/**
 * @brief Converts a proto message full name and package to a C++ type name.
 *
 * Qualifies with a leading "::" and converts nested message dots to "_".
 */
[[nodiscard]] std::string proto_qualified_name_to_cpp_type(
    std::string_view proto_package, std::string_view full_name);

} // namespace woof::protoc
