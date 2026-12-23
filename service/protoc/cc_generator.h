#pragma once

#include <string>

#include "google/protobuf/descriptor.h"

namespace woof::protoc {

/**
 * @brief Generates the `<base>.woof.cc` gRPC bridge implementation for a proto.
 *
 * Emits a hidden CallbackService bridge dispatching unary RPCs via
 * woof::service_internal::handle_unary_rpc, static service_registry
 * registration, a hidden client channel server_context, a hidden client
 * implementation bridging unary calls via
 * woof::service_internal::invoke_unary_rpc, and register_<client_snake>.
 * Rejects client-streaming and server-streaming RPCs.
 *
 * @param file  Compiled protobuf FileDescriptor.
 * @param out   Non-null output string populated with generated C++23 code.
 * @param error Non-null error string populated when generation fails.
 *
 * @return True on success, false on validation or streaming RPC error.
 */
[[nodiscard]] bool generate_cc(
    const google::protobuf::FileDescriptor* file,
    std::string* out,
    std::string* error);

} // namespace woof::protoc
