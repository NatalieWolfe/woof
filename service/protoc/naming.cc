#include "service/protoc/naming.h"

#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace woof::protoc {

std::string to_snake_case(std::string_view input) {
  std::string result;
  result.reserve(input.size() + 4);

  for (std::size_t i = 0; i < input.size(); ++i) {
    const unsigned char current = static_cast<unsigned char>(input[i]);
    if (current == '_' || current == '-') {
      if (!result.empty() && result.back() != '_') { result.push_back('_'); }
      continue;
    }

    if (std::isupper(current) != 0) {
      const bool has_prev = i > 0;
      const bool prev_lower_or_digit = has_prev &&
          (std::islower(static_cast<unsigned char>(input[i - 1])) != 0 ||
           std::isdigit(static_cast<unsigned char>(input[i - 1])) != 0);
      const bool prev_upper = has_prev &&
          std::isupper(static_cast<unsigned char>(input[i - 1])) != 0;
      const bool next_lower = (i + 1 < input.size()) &&
          std::islower(static_cast<unsigned char>(input[i + 1])) != 0;

      if (!result.empty() && result.back() != '_' &&
          (prev_lower_or_digit || (prev_upper && next_lower))) {
        result.push_back('_');
      }
      result.push_back(static_cast<char>(std::tolower(current)));
    } else {
      result.push_back(static_cast<char>(std::tolower(current)));
    }
  }

  return result;
}

std::vector<std::string> split_proto_package(std::string_view proto_package) {
  std::vector<std::string> parts;
  std::size_t start = 0;
  while (start < proto_package.size()) {
    const std::size_t dot = proto_package.find('.', start);
    if (dot == std::string_view::npos) {
      if (start < proto_package.size()) {
        parts.emplace_back(proto_package.substr(start));
      }
      break;
    }
    if (dot > start) {
      parts.emplace_back(proto_package.substr(start, dot - start));
    }
    start = dot + 1;
  }
  return parts;
}

std::string proto_package_to_cpp_namespace(std::string_view proto_package) {
  const std::vector<std::string> parts = split_proto_package(proto_package);
  std::string result;
  for (std::size_t i = 0; i < parts.size(); ++i) {
    if (i > 0) { result.append("::"); }
    result.append(parts[i]);
  }
  return result;
}

std::string service_to_client_name(std::string_view service_name) {
  std::string snake = to_snake_case(service_name);
  constexpr std::string_view SUFFIX = "_service";
  if (snake.size() > SUFFIX.size() && snake.ends_with(SUFFIX)) {
    snake.resize(snake.size() - SUFFIX.size());
  }
  snake.append("_client");
  return snake;
}

std::string strip_proto_extension(std::string_view proto_filename) {
  constexpr std::string_view EXT = ".proto";
  if (proto_filename.ends_with(EXT)) {
    return std::string(
        proto_filename.substr(0, proto_filename.size() - EXT.size()));
  }
  return std::string(proto_filename);
}

std::string proto_qualified_name_to_cpp_type(
    std::string_view proto_package, std::string_view full_name) {
  std::string_view relative = full_name;
  if (!proto_package.empty() && relative.starts_with(proto_package) &&
      relative.size() > proto_package.size() &&
      relative[proto_package.size()] == '.') {
    relative.remove_prefix(proto_package.size() + 1);
  }

  std::string result = "::";
  const std::string ns = proto_package_to_cpp_namespace(proto_package);
  if (!ns.empty()) {
    result.append(ns);
    result.append("::");
  }
  for (char ch : relative) { result.push_back(ch == '.' ? '_' : ch); }
  return result;
}

} // namespace woof::protoc
