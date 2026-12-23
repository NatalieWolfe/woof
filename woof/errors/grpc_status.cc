#include "woof/errors/grpc_status.h"

#include <exception>
#include <stdexcept>
#include <string>

#include "absl/log/log.h"
#include <grpcpp/support/status.h>

#include "woof/errors/status.h"

namespace woof {
namespace {

// Converts woof::status_code to grpc::StatusCode.
grpc::StatusCode _to_grpc_status_code(status_code code) noexcept {
  switch (code) {
    case status_code::OK:
      return grpc::StatusCode::OK;
    case status_code::CANCELLED:
      return grpc::StatusCode::CANCELLED;
    case status_code::UNKNOWN:
      return grpc::StatusCode::UNKNOWN;
    case status_code::INVALID_ARGUMENT:
      return grpc::StatusCode::INVALID_ARGUMENT;
    case status_code::DEADLINE_EXCEEDED:
      return grpc::StatusCode::DEADLINE_EXCEEDED;
    case status_code::NOT_FOUND:
      return grpc::StatusCode::NOT_FOUND;
    case status_code::ALREADY_EXISTS:
      return grpc::StatusCode::ALREADY_EXISTS;
    case status_code::PERMISSION_DENIED:
      return grpc::StatusCode::PERMISSION_DENIED;
    case status_code::RESOURCE_EXHAUSTED:
      return grpc::StatusCode::RESOURCE_EXHAUSTED;
    case status_code::FAILED_PRECONDITION:
      return grpc::StatusCode::FAILED_PRECONDITION;
    case status_code::ABORTED:
      return grpc::StatusCode::ABORTED;
    case status_code::OUT_OF_RANGE:
      return grpc::StatusCode::OUT_OF_RANGE;
    case status_code::UNIMPLEMENTED:
      return grpc::StatusCode::UNIMPLEMENTED;
    case status_code::INTERNAL:
      return grpc::StatusCode::INTERNAL;
    case status_code::UNAVAILABLE:
      return grpc::StatusCode::UNAVAILABLE;
    case status_code::DATA_LOSS:
      return grpc::StatusCode::DATA_LOSS;
    case status_code::UNAUTHENTICATED:
      return grpc::StatusCode::UNAUTHENTICATED;
  }
  return grpc::StatusCode::UNKNOWN;
}

} // namespace

grpc::Status to_grpc_status(const status_error& err) {
  return grpc::Status(_to_grpc_status_code(err.code()), err.what());
}

grpc::Status exception_to_grpc_status(std::exception_ptr err) {
  if (!err) { return grpc::Status::OK; }
  try {
    std::rethrow_exception(err);
  } catch (const status_error& status_err) {
    return to_grpc_status(status_err);
  } catch (const std::exception& std_err) {
    LOG(ERROR) << "Unhandled exception in RPC handler: " << std_err.what();
    return grpc::Status(grpc::StatusCode::INTERNAL, std_err.what());
  } catch (...) {
    LOG(ERROR) << "Unhandled non-standard exception in RPC handler.";
    return grpc::Status(grpc::StatusCode::INTERNAL, "Internal server error.");
  }
}

status_code from_grpc_status_code(grpc::StatusCode code) noexcept {
  switch (code) {
    case grpc::StatusCode::OK:
      return status_code::OK;
    case grpc::StatusCode::CANCELLED:
      return status_code::CANCELLED;
    case grpc::StatusCode::UNKNOWN:
      return status_code::UNKNOWN;
    case grpc::StatusCode::INVALID_ARGUMENT:
      return status_code::INVALID_ARGUMENT;
    case grpc::StatusCode::DEADLINE_EXCEEDED:
      return status_code::DEADLINE_EXCEEDED;
    case grpc::StatusCode::NOT_FOUND:
      return status_code::NOT_FOUND;
    case grpc::StatusCode::ALREADY_EXISTS:
      return status_code::ALREADY_EXISTS;
    case grpc::StatusCode::PERMISSION_DENIED:
      return status_code::PERMISSION_DENIED;
    case grpc::StatusCode::RESOURCE_EXHAUSTED:
      return status_code::RESOURCE_EXHAUSTED;
    case grpc::StatusCode::FAILED_PRECONDITION:
      return status_code::FAILED_PRECONDITION;
    case grpc::StatusCode::ABORTED:
      return status_code::ABORTED;
    case grpc::StatusCode::OUT_OF_RANGE:
      return status_code::OUT_OF_RANGE;
    case grpc::StatusCode::UNIMPLEMENTED:
      return status_code::UNIMPLEMENTED;
    case grpc::StatusCode::INTERNAL:
      return status_code::INTERNAL;
    case grpc::StatusCode::UNAVAILABLE:
      return status_code::UNAVAILABLE;
    case grpc::StatusCode::DATA_LOSS:
      return status_code::DATA_LOSS;
    case grpc::StatusCode::UNAUTHENTICATED:
      return status_code::UNAUTHENTICATED;
    default:
      return status_code::UNKNOWN;
  }
}

std::exception_ptr from_grpc_status(const grpc::Status& status) {
  if (status.ok()) { return nullptr; }
  status_code code = from_grpc_status_code(status.error_code());
  if (code == status_code::OK) { code = status_code::UNKNOWN; }
  return make_status_exception_ptr(code, status.error_message());
}

} // namespace woof
