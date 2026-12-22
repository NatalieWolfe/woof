#include "woof/errors/status.h"

#include <exception>
#include <stdexcept>
#include <string>
#include <string_view>

namespace woof {

std::string_view status_code_name(status_code code) noexcept {
  switch (code) {
    case status_code::OK:
      return "OK";
    case status_code::CANCELLED:
      return "CANCELLED";
    case status_code::UNKNOWN:
      return "UNKNOWN";
    case status_code::INVALID_ARGUMENT:
      return "INVALID_ARGUMENT";
    case status_code::DEADLINE_EXCEEDED:
      return "DEADLINE_EXCEEDED";
    case status_code::NOT_FOUND:
      return "NOT_FOUND";
    case status_code::ALREADY_EXISTS:
      return "ALREADY_EXISTS";
    case status_code::PERMISSION_DENIED:
      return "PERMISSION_DENIED";
    case status_code::RESOURCE_EXHAUSTED:
      return "RESOURCE_EXHAUSTED";
    case status_code::FAILED_PRECONDITION:
      return "FAILED_PRECONDITION";
    case status_code::ABORTED:
      return "ABORTED";
    case status_code::OUT_OF_RANGE:
      return "OUT_OF_RANGE";
    case status_code::UNIMPLEMENTED:
      return "UNIMPLEMENTED";
    case status_code::INTERNAL:
      return "INTERNAL";
    case status_code::UNAVAILABLE:
      return "UNAVAILABLE";
    case status_code::DATA_LOSS:
      return "DATA_LOSS";
    case status_code::UNAUTHENTICATED:
      return "UNAUTHENTICATED";
  }
  return "UNKNOWN_CODE";
}

status_error::status_error(status_code code, const std::string& message)
    : std::runtime_error(message), _code(code) {}

status_code status_error::code() const noexcept {
  return _code;
}

void throw_status_error(status_code code, const std::string& message) {
  switch (code) {
    case status_code::CANCELLED:
      throw cancelled(message);
    case status_code::UNKNOWN:
      throw unknown(message);
    case status_code::INVALID_ARGUMENT:
      throw invalid_argument(message);
    case status_code::DEADLINE_EXCEEDED:
      throw deadline_exceeded(message);
    case status_code::NOT_FOUND:
      throw not_found(message);
    case status_code::ALREADY_EXISTS:
      throw already_exists(message);
    case status_code::PERMISSION_DENIED:
      throw permission_denied(message);
    case status_code::RESOURCE_EXHAUSTED:
      throw resource_exhausted(message);
    case status_code::FAILED_PRECONDITION:
      throw failed_precondition(message);
    case status_code::ABORTED:
      throw aborted(message);
    case status_code::OUT_OF_RANGE:
      throw out_of_range(message);
    case status_code::UNIMPLEMENTED:
      throw unimplemented(message);
    case status_code::INTERNAL:
      throw internal_error(message);
    case status_code::UNAVAILABLE:
      throw unavailable(message);
    case status_code::DATA_LOSS:
      throw data_loss(message);
    case status_code::UNAUTHENTICATED:
      throw unauthenticated(message);
    case status_code::OK:
      throw internal_error("Cannot construct status error for OK: " + message);
  }
  throw internal_error("Out-of-range status_code: " + message);
}

std::exception_ptr
make_status_exception_ptr(status_code code, const std::string& message) {
  switch (code) {
    case status_code::CANCELLED:
      return std::make_exception_ptr(cancelled(message));
    case status_code::UNKNOWN:
      return std::make_exception_ptr(unknown(message));
    case status_code::INVALID_ARGUMENT:
      return std::make_exception_ptr(invalid_argument(message));
    case status_code::DEADLINE_EXCEEDED:
      return std::make_exception_ptr(deadline_exceeded(message));
    case status_code::NOT_FOUND:
      return std::make_exception_ptr(not_found(message));
    case status_code::ALREADY_EXISTS:
      return std::make_exception_ptr(already_exists(message));
    case status_code::PERMISSION_DENIED:
      return std::make_exception_ptr(permission_denied(message));
    case status_code::RESOURCE_EXHAUSTED:
      return std::make_exception_ptr(resource_exhausted(message));
    case status_code::FAILED_PRECONDITION:
      return std::make_exception_ptr(failed_precondition(message));
    case status_code::ABORTED:
      return std::make_exception_ptr(aborted(message));
    case status_code::OUT_OF_RANGE:
      return std::make_exception_ptr(out_of_range(message));
    case status_code::UNIMPLEMENTED:
      return std::make_exception_ptr(unimplemented(message));
    case status_code::INTERNAL:
      return std::make_exception_ptr(internal_error(message));
    case status_code::UNAVAILABLE:
      return std::make_exception_ptr(unavailable(message));
    case status_code::DATA_LOSS:
      return std::make_exception_ptr(data_loss(message));
    case status_code::UNAUTHENTICATED:
      return std::make_exception_ptr(unauthenticated(message));
    case status_code::OK:
      throw internal_error("Cannot construct status error for OK: " + message);
  }
  throw internal_error("Out-of-range status_code: " + message);
}

} // namespace woof
