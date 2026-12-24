#include "service/protoc/cc_generator.h"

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

// Emits the hidden CallbackService subclass and static service_registry.
void _emit_grpc_service_bridge(
    std::ostringstream& code,
    const google::protobuf::ServiceDescriptor* svc,
    const std::string& service_snake,
    const std::string& proto_service_cpp) {
  const std::string impl_class = "_" + service_snake + "_grpc_impl";

  code << "class " << impl_class << " final\n"
       << "    : public " << proto_service_cpp << "::CallbackService {\n"
       << " public:\n"
       << "  explicit " << impl_class << "(\n"
       << "      const ::woof::service_internal::service_runtime_context& "
       << "runtime)\n"
       << "      : _runtime(runtime) {}\n";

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
         << "  ::grpc::ServerUnaryReactor* " << method->name() << "(\n"
         << "      ::grpc::CallbackServerContext* context,\n"
         << "      const " << req_type << "* request,\n"
         << "      " << resp_type << "* response) override {\n"
         << "    return ::woof::service_internal::handle_unary_rpc(\n"
         << "        context,\n"
         << "        " << service_snake << "::service_name,\n"
         << "        " << service_snake << "::" << method_snake
         << "::method_name,\n"
         << "        request,\n"
         << "        response,\n"
         << "        *_runtime.server_contexts,\n"
         << "        *_runtime.scheduler,\n"
         << "        _runtime.observer);\n"
         << "  }\n";
  }

  code << "\n"
       << " private:\n"
       << "  ::woof::service_internal::service_runtime_context _runtime;\n"
       << "};\n\n"
       << "const ::woof::service_registry<" << service_snake << "> _"
       << service_snake << "_registry(\n"
       << "    " << service_snake
       << "::descriptor().grpc_service_factory);\n\n";
}

// Emits the hidden client channel server_context and client implementation.
void _emit_client_bridge(
    std::ostringstream& code,
    const google::protobuf::ServiceDescriptor* svc,
    const std::string& client_snake,
    const std::string& proto_service_cpp) {
  const std::string channel_class = "_" + client_snake + "_channel";
  const std::string impl_class = "_" + client_snake + "_impl";

  code << "class " << channel_class << " final\n"
       << "    : public ::woof::server_context<\n"
       << "          ::woof::dependencies<::woof::credentials_provider>> {\n"
       << " public:\n"
       << "  " << channel_class << "(\n"
       << "      const std::string& target,\n"
       << "      const ::woof::credentials_provider& creds_provider) {\n"
       << "    if (target.empty()) {\n"
       << "      throw std::invalid_argument(\n"
       << "          \"Client target address must not be empty.\");\n"
       << "    }\n"
       << "    const ::woof::client_credentials_config creds_config =\n"
       << "        creds_provider.client_credentials();\n"
       << "    ::grpc::ChannelArguments args;\n"
       << "    ::woof::service_internal::apply_channel_arguments(args, "
       << "creds_config);\n"
       << "    std::shared_ptr<::grpc::ChannelCredentials> channel_creds =\n"
       << "        ::woof::service_internal::make_grpc_channel_credentials(\n"
       << "            creds_config);\n"
       << "    std::shared_ptr<::grpc::Channel> channel = "
       << "::grpc::CreateCustomChannel(\n"
       << "        target, std::move(channel_creds), args);\n"
       << "    _stub = " << proto_service_cpp
       << "::NewStub(std::move(channel));\n"
       << "  }\n\n"
       << "  [[nodiscard]] std::shared_ptr<" << proto_service_cpp << "::Stub>\n"
       << "  stub() const noexcept {\n"
       << "    return _stub;\n"
       << "  }\n\n"
       << " private:\n"
       << "  std::shared_ptr<" << proto_service_cpp << "::Stub> _stub;\n"
       << "};\n\n"
       << "class " << impl_class << " final : public " << client_snake << " {\n"
       << " public:\n"
       << "  " << impl_class << "(\n"
       << "      const " << channel_class << "& channel,\n"
       << "      ::woof::cancellation& cancel) noexcept\n"
       << "      : _channel(channel), _cancellation(cancel) {}\n";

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
         << "  ::woof::future<" << resp_type << "> " << method_snake << "(\n"
         << "      const " << req_type << "& request,\n"
         << "      const ::woof::call_options& options) override {\n"
         << "    return ::woof::service_internal::invoke_unary_rpc<\n"
         << "        " << resp_type << ">(\n"
         << "        options,\n"
         << "        &_cancellation,\n"
         << "        [stub = _channel.stub(), request_copy = request](\n"
         << "            ::grpc::ClientContext* ctx,\n"
         << "            " << resp_type << "* resp,\n"
         << "            std::function<void(::grpc::Status)> on_done) {\n"
         << "          stub->async()->" << method->name() << "(\n"
         << "              ctx, &request_copy, resp, std::move(on_done));\n"
         << "        });\n"
         << "  }\n";
  }

  code << "\n"
       << " private:\n"
       << "  const " << channel_class << "& _channel;\n"
       << "  ::woof::cancellation& _cancellation;\n"
       << "};\n\n";
}

// Emits descriptor() and register_<client_snake>() definitions for one service.
void _emit_public_definitions(
    std::ostringstream& code,
    const std::string& service_snake,
    const std::string& client_snake) {
  const std::string impl_class = "_" + service_snake + "_grpc_impl";
  const std::string channel_class = "_" + client_snake + "_channel";
  const std::string client_impl_class = "_" + client_snake + "_impl";

  code << "const ::woof::service_internal::service_descriptor&\n"
       << service_snake << "::descriptor() {\n"
       << "  static const ::woof::service_internal::service_descriptor desc{\n"
       << "      std::string(service_name),\n"
       << "      {method_names.begin(), method_names.end()},\n"
       << "      [](const ::woof::service_internal::service_runtime_context& "
       << "runtime)\n"
       << "          -> std::shared_ptr<void> {\n"
       << "        std::shared_ptr<::grpc::Service> service =\n"
       << "            std::make_shared<" << impl_class << ">(runtime);\n"
       << "        return service;\n"
       << "      },\n"
       << "  };\n"
       << "  return desc;\n"
       << "}\n\n"
       << "void register_" << client_snake
       << "(std::function<std::string()> target_fn) {\n"
       << "  if (!target_fn) {\n"
       << "    throw std::invalid_argument(\n"
       << "        \"Target resolver function must not be empty.\");\n"
       << "  }\n"
       << "  ::woof::context_registry<" << channel_class << ">(\n"
       << "      [target_fn = std::move(target_fn)](\n"
       << "          ::woof::credentials_provider& creds_provider) {\n"
       << "        return std::make_unique<" << channel_class << ">(\n"
       << "            target_fn(), creds_provider);\n"
       << "      });\n"
       << "  ::woof::context_registry<" << client_snake << ">(\n"
       << "      [](" << channel_class << "& channel,\n"
       << "         ::woof::cancellation& cancel)\n"
       << "          -> std::unique_ptr<" << client_snake << "> {\n"
       << "        return std::make_unique<" << client_impl_class
       << ">(channel, cancel);\n"
       << "      });\n"
       << "}\n\n";
}

} // namespace

bool generate_cc(
    const google::protobuf::FileDescriptor* file,
    std::string* out,
    std::string* error) {
  if (out == nullptr || error == nullptr) {
    throw std::invalid_argument(
        "generate_cc output and error pointers must not be null.");
  }
  if (file == nullptr) {
    *error = "FileDescriptor must not be null.";
    return false;
  }
  if (!_validate_unary_services(file, error)) { return false; }

  const std::string base = strip_proto_extension(file->name());
  std::ostringstream code;
  code << "// Generated by protoc-gen-woof. DO NOT EDIT.\n"
       << "#include \"" << base << ".woof.h\"\n";

  if (file->service_count() == 0) {
    *out = code.str();
    return true;
  }

  code << "\n"
       << "#include <functional>\n"
       << "#include <memory>\n"
       << "#include <stdexcept>\n"
       << "#include <string>\n"
       << "#include <utility>\n\n"
       << "#include \"grpcpp/grpcpp.h\"\n\n"
       << "#include \"" << base << ".grpc.pb.h\"\n"
       << "#include \"woof/co/future.h\"\n"
       << "#include \"woof/context/context.h\"\n"
       << "#include \"woof/context/context_registry.h\"\n"
       << "#include \"woof/context/dependencies.h\"\n"
       << "#include \"woof/service/call_options.h\"\n"
       << "#include \"woof/service/cancellation.h\"\n"
       << "#include \"woof/service/credentials_provider.h\"\n"
       << "#include \"woof/service/grpc_bridge.h\"\n"
       << "#include \"woof/service/handler.h\"\n\n";

  const std::string cpp_ns = proto_package_to_cpp_namespace(file->package());
  if (!cpp_ns.empty()) { code << "namespace " << cpp_ns << " {\n\n"; }

  for (int i = 0; i < file->service_count(); ++i) {
    const google::protobuf::ServiceDescriptor* svc = file->service(i);
    const std::string service_snake = to_snake_case(svc->name());
    const std::string client_snake = service_to_client_name(svc->name());
    const std::string proto_service_cpp =
        proto_qualified_name_to_cpp_type(file->package(), svc->full_name());

    code << "namespace {\n\n";
    _emit_grpc_service_bridge(code, svc, service_snake, proto_service_cpp);
    _emit_client_bridge(code, svc, client_snake, proto_service_cpp);
    code << "} // namespace\n\n";

    _emit_public_definitions(code, service_snake, client_snake);
  }

  if (!cpp_ns.empty()) { code << "} // namespace " << cpp_ns << "\n"; }

  *out = code.str();
  return true;
}

} // namespace woof::protoc
