#include "service/protoc/header_generator.h"

#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "google/protobuf/descriptor.h"

#include "service/protoc/naming.h"

namespace woof::protoc {
namespace {

// Validates that every method on every service in file is unary.
bool _validate_unary_services(
    const google::protobuf::FileDescriptor* file, std::string* error) {
  for (int i = 0; i < file->service_count(); ++i) {
    const google::protobuf::ServiceDescriptor* service = file->service(i);
    for (int j = 0; j < service->method_count(); ++j) {
      const google::protobuf::MethodDescriptor* method = service->method(j);
      if (method->client_streaming() || method->server_streaming()) {
        *error = "protoc-gen-woof does not support streaming RPCs: " +
            std::string(service->full_name()) + "." +
            std::string(method->name());
        return false;
      }
    }
  }
  return true;
}

// Emits the service tag struct and nested endpoint tags for one proto service.
void _emit_service_tag(
    std::ostringstream& code, const google::protobuf::ServiceDescriptor* svc) {
  const std::string service_snake = to_snake_case(svc->name());
  code << "/**\n"
       << " * @brief Service tag and RPC endpoint definitions for "
       << svc->name() << ".\n"
       << " */\n"
       << "struct " << service_snake << " {\n"
       << "  static constexpr std::string_view service_name =\n"
       << "      \"" << svc->full_name() << "\";\n"
       << "  static constexpr std::array<std::string_view, "
       << svc->method_count() << "> method_names = {\n";
  for (int j = 0; j < svc->method_count(); ++j) {
    code << "      \"" << svc->method(j)->name() << "\",\n";
  }
  code << "  };\n\n";

  for (int j = 0; j < svc->method_count(); ++j) {
    const google::protobuf::MethodDescriptor* method = svc->method(j);
    const std::string method_snake = to_snake_case(method->name());
    const std::string req_type = proto_qualified_name_to_cpp_type(
        method->input_type()->file()->package(),
        method->input_type()->full_name());
    const std::string resp_type = proto_qualified_name_to_cpp_type(
        method->output_type()->file()->package(),
        method->output_type()->full_name());

    code << "  /**\n"
         << "   * @brief Endpoint tag for " << svc->name() << "."
         << method->name() << ".\n"
         << "   */\n"
         << "  struct " << method_snake << " {\n"
         << "    using service_type = " << service_snake << ";\n"
         << "    using request_type = " << req_type << ";\n"
         << "    using response_type = " << resp_type << ";\n"
         << "    static constexpr std::string_view method_name = \""
         << method->name() << "\";\n"
         << "    static constexpr std::string_view full_method_name =\n"
         << "        \"/" << svc->full_name() << "/" << method->name()
         << "\";\n"
         << "  };\n\n";
  }

  code << "  /**\n"
       << "   * @brief Returns the registered service descriptor for "
       << svc->name() << ".\n"
       << "   */\n"
       << "  [[nodiscard]] static const "
       << "::woof::service_internal::service_descriptor&\n"
       << "  descriptor();\n"
       << "};\n\n";
}

// Emits the request-scoped client interface and registration declaration.
void _emit_client_interface(
    std::ostringstream& code, const google::protobuf::ServiceDescriptor* svc) {
  const std::string client_snake = service_to_client_name(svc->name());
  code << "/**\n"
       << " * @brief Request-scoped coroutine client interface for "
       << svc->name() << ".\n"
       << " */\n"
       << "class " << client_snake << " : public ::woof::request_context<> {\n"
       << " public:\n"
       << "  ~" << client_snake << "() override = default;\n";

  for (int j = 0; j < svc->method_count(); ++j) {
    const google::protobuf::MethodDescriptor* method = svc->method(j);
    const std::string method_snake = to_snake_case(method->name());
    const std::string req_type = proto_qualified_name_to_cpp_type(
        method->input_type()->file()->package(),
        method->input_type()->full_name());
    const std::string resp_type = proto_qualified_name_to_cpp_type(
        method->output_type()->file()->package(),
        method->output_type()->full_name());

    code << "\n"
         << "  /**\n"
         << "   * @brief Invokes unary RPC " << svc->name() << "."
         << method->name() << ".\n"
         << "   */\n"
         << "  [[nodiscard]] virtual ::woof::future<" << resp_type << ">\n"
         << "  " << method_snake << "(\n"
         << "      const " << req_type << "& request,\n"
         << "      const ::woof::call_options& options = {}) = 0;\n";
  }

  code << "};\n\n"
       << "/**\n"
       << " * @brief Registers " << client_snake
       << " and its channel context in context_registry.\n"
       << " *\n"
       << " * @param target_fn Callback returning the target gRPC endpoint "
       << "address.\n"
       << " */\n"
       << "void register_" << client_snake
       << "(std::function<std::string()> target_fn);\n\n";
}

} // namespace

bool generate_header(
    const google::protobuf::FileDescriptor* file,
    std::string* out,
    std::string* error) {
  if (out == nullptr || error == nullptr) {
    throw std::invalid_argument(
        "generate_header output and error pointers must not be null.");
  }
  if (file == nullptr) {
    *error = "FileDescriptor must not be null.";
    return false;
  }
  if (!_validate_unary_services(file, error)) { return false; }

  const std::string base = strip_proto_extension(file->name());
  std::ostringstream code;
  code << "// Generated by protoc-gen-woof. DO NOT EDIT.\n"
       << "#pragma once\n\n"
       << "#include <array>\n"
       << "#include <functional>\n"
       << "#include <string>\n"
       << "#include <string_view>\n\n"
       << "#include \"" << base << ".pb.h\"\n";

  if (file->service_count() > 0) {
    code << "#include \"woof/co/future.h\"\n"
         << "#include \"woof/context/context.h\"\n"
         << "#include \"woof/service/call_options.h\"\n"
         << "#include \"woof/service/handler.h\"\n";
  }
  code << "\n";

  const std::string cpp_ns = proto_package_to_cpp_namespace(file->package());
  if (!cpp_ns.empty()) { code << "namespace " << cpp_ns << " {\n\n"; }

  for (int i = 0; i < file->service_count(); ++i) {
    const google::protobuf::ServiceDescriptor* svc = file->service(i);
    _emit_service_tag(code, svc);
    _emit_client_interface(code, svc);
  }

  if (!cpp_ns.empty()) { code << "} // namespace " << cpp_ns << "\n"; }

  *out = code.str();
  return true;
}

} // namespace woof::protoc
