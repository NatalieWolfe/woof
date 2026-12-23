#pragma once

#include <exception>

#include <grpcpp/support/status.h>

#include "woof/errors/status.h"

namespace woof {

/**
 * @brief Converts a woof::status_error into an equivalent grpc::Status.
 */
[[nodiscard]] grpc::Status to_grpc_status(const status_error& err);

/**
 * @brief Maps an arbitrary exception_ptr into a grpc::Status.
 *
 * woof::status_error exceptions map to their corresponding gRPC status code.
 * Any other std::exception or unknown exception is logged via LOG(ERROR) and
 * mapped to grpc::StatusCode::INTERNAL.
 */
[[nodiscard]] grpc::Status exception_to_grpc_status(std::exception_ptr err);

/**
 * @brief Maps a grpc::StatusCode to the canonical woof::status_code.
 */
[[nodiscard]] status_code from_grpc_status_code(grpc::StatusCode code) noexcept;

/**
 * @brief Converts a non-OK grpc::Status into a woof::status_error
 * exception_ptr.
 *
 * @return nullptr if status.ok(), otherwise an exception_ptr holding the
 *   matching status_error subclass.
 */
[[nodiscard]] std::exception_ptr from_grpc_status(const grpc::Status& status);

} // namespace woof
