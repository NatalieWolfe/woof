#pragma once

#include <string>

#include "google/protobuf/descriptor.h"

namespace woof::protoc {

/**
 * @brief Generates the `<base>.woof.h` header contents for a proto file.
 *
 * Emits service tags, unary endpoint tags, and request-scoped client
 * interfaces without any gRPC header includes. Rejects client-streaming and
 * server-streaming RPCs.
 *
 * @param file  Compiled protobuf FileDescriptor.
 * @param out   Non-null output string populated with generated C++23 code.
 * @param error Non-null error string populated when generation fails.
 *
 * @return True on success, false on validation or streaming RPC error.
 */
[[nodiscard]] bool generate_header(
    const google::protobuf::FileDescriptor* file,
    std::string* out,
    std::string* error);

} // namespace woof::protoc
