#pragma once

#include <exception>
#include <stdexcept>
#include <string>
#include <string_view>

namespace woof {

/**
 * @brief Canonical RPC status codes mirroring standard gRPC status values.
 */
enum class status_code {
  OK = 0,
  CANCELLED = 1,
  UNKNOWN = 2,
  INVALID_ARGUMENT = 3,
  DEADLINE_EXCEEDED = 4,
  NOT_FOUND = 5,
  ALREADY_EXISTS = 6,
  PERMISSION_DENIED = 7,
  RESOURCE_EXHAUSTED = 8,
  FAILED_PRECONDITION = 9,
  ABORTED = 10,
  OUT_OF_RANGE = 11,
  UNIMPLEMENTED = 12,
  INTERNAL = 13,
  UNAVAILABLE = 14,
  DATA_LOSS = 15,
  UNAUTHENTICATED = 16,
};

/**
 * @brief Returns the canonical uppercase name for a status_code.
 *
 * @param code Status code to format.
 *
 * @return Name view such as "OK" or "INTERNAL", or "UNKNOWN_CODE" if invalid.
 */
[[nodiscard]] std::string_view status_code_name(status_code code) noexcept;

/**
 * @brief Base exception carrying a canonical woof::status_code and message.
 */
class status_error : public std::runtime_error {
public:
  /**
   * @brief Constructs a status_error with the given code and message.
   *
   * @param code    Canonical status code for this error.
   * @param message Human-readable error detail.
   */
  status_error(status_code code, std::string_view message)
      : std::runtime_error(std::string(message)), _code(code) {}

  /**
   * @brief Returns the canonical status code associated with this error.
   */
  [[nodiscard]] status_code code() const noexcept { return _code; }

private:
  status_code _code;
};

/**
 * @brief Exception corresponding to status_code::CANCELLED.
 */
class cancelled : public status_error {
public:
  /**
   * @brief Constructs a cancelled error with the given message.
   *
   * @param message Human-readable error detail.
   */
  explicit cancelled(std::string_view message)
      : status_error(status_code::CANCELLED, message) {}
};

/**
 * @brief Exception corresponding to status_code::UNKNOWN.
 */
class unknown : public status_error {
public:
  /**
   * @brief Constructs an unknown error with the given message.
   *
   * @param message Human-readable error detail.
   */
  explicit unknown(std::string_view message)
      : status_error(status_code::UNKNOWN, message) {}
};

/**
 * @brief Exception corresponding to status_code::INVALID_ARGUMENT.
 */
class invalid_argument : public status_error {
public:
  /**
   * @brief Constructs an invalid_argument error with the given message.
   *
   * @param message Human-readable error detail.
   */
  explicit invalid_argument(std::string_view message)
      : status_error(status_code::INVALID_ARGUMENT, message) {}
};

/**
 * @brief Exception corresponding to status_code::DEADLINE_EXCEEDED.
 */
class deadline_exceeded : public status_error {
public:
  /**
   * @brief Constructs a deadline_exceeded error with the given message.
   *
   * @param message Human-readable error detail.
   */
  explicit deadline_exceeded(std::string_view message)
      : status_error(status_code::DEADLINE_EXCEEDED, message) {}
};

/**
 * @brief Exception corresponding to status_code::NOT_FOUND.
 */
class not_found : public status_error {
public:
  /**
   * @brief Constructs a not_found error with the given message.
   *
   * @param message Human-readable error detail.
   */
  explicit not_found(std::string_view message)
      : status_error(status_code::NOT_FOUND, message) {}
};

/**
 * @brief Exception corresponding to status_code::ALREADY_EXISTS.
 */
class already_exists : public status_error {
public:
  /**
   * @brief Constructs an already_exists error with the given message.
   *
   * @param message Human-readable error detail.
   */
  explicit already_exists(std::string_view message)
      : status_error(status_code::ALREADY_EXISTS, message) {}
};

/**
 * @brief Exception corresponding to status_code::PERMISSION_DENIED.
 */
class permission_denied : public status_error {
public:
  /**
   * @brief Constructs a permission_denied error with the given message.
   *
   * @param message Human-readable error detail.
   */
  explicit permission_denied(std::string_view message)
      : status_error(status_code::PERMISSION_DENIED, message) {}
};

/**
 * @brief Exception corresponding to status_code::RESOURCE_EXHAUSTED.
 */
class resource_exhausted : public status_error {
public:
  /**
   * @brief Constructs a resource_exhausted error with the given message.
   *
   * @param message Human-readable error detail.
   */
  explicit resource_exhausted(std::string_view message)
      : status_error(status_code::RESOURCE_EXHAUSTED, message) {}
};

/**
 * @brief Exception corresponding to status_code::FAILED_PRECONDITION.
 */
class failed_precondition : public status_error {
public:
  /**
   * @brief Constructs a failed_precondition error with the given message.
   *
   * @param message Human-readable error detail.
   */
  explicit failed_precondition(std::string_view message)
      : status_error(status_code::FAILED_PRECONDITION, message) {}
};

/**
 * @brief Exception corresponding to status_code::ABORTED.
 */
class aborted : public status_error {
public:
  /**
   * @brief Constructs an aborted error with the given message.
   *
   * @param message Human-readable error detail.
   */
  explicit aborted(std::string_view message)
      : status_error(status_code::ABORTED, message) {}
};

/**
 * @brief Exception corresponding to status_code::OUT_OF_RANGE.
 */
class out_of_range : public status_error {
public:
  /**
   * @brief Constructs an out_of_range error with the given message.
   *
   * @param message Human-readable error detail.
   */
  explicit out_of_range(std::string_view message)
      : status_error(status_code::OUT_OF_RANGE, message) {}
};

/**
 * @brief Exception corresponding to status_code::UNIMPLEMENTED.
 */
class unimplemented : public status_error {
public:
  /**
   * @brief Constructs an unimplemented error with the given message.
   *
   * @param message Human-readable error detail.
   */
  explicit unimplemented(std::string_view message)
      : status_error(status_code::UNIMPLEMENTED, message) {}
};

/**
 * @brief Exception corresponding to status_code::INTERNAL.
 */
class internal_error : public status_error {
public:
  /**
   * @brief Constructs an internal_error with the given message.
   *
   * @param message Human-readable error detail.
   */
  explicit internal_error(std::string_view message)
      : status_error(status_code::INTERNAL, message) {}
};

/**
 * @brief Exception corresponding to status_code::UNAVAILABLE.
 */
class unavailable : public status_error {
public:
  /**
   * @brief Constructs an unavailable error with the given message.
   *
   * @param message Human-readable error detail.
   */
  explicit unavailable(std::string_view message)
      : status_error(status_code::UNAVAILABLE, message) {}
};

/**
 * @brief Exception corresponding to status_code::DATA_LOSS.
 */
class data_loss : public status_error {
public:
  /**
   * @brief Constructs a data_loss error with the given message.
   *
   * @param message Human-readable error detail.
   */
  explicit data_loss(std::string_view message)
      : status_error(status_code::DATA_LOSS, message) {}
};

/**
 * @brief Exception corresponding to status_code::UNAUTHENTICATED.
 */
class unauthenticated : public status_error {
public:
  /**
   * @brief Constructs an unauthenticated error with the given message.
   *
   * @param message Human-readable error detail.
   */
  explicit unauthenticated(std::string_view message)
      : status_error(status_code::UNAUTHENTICATED, message) {}
};

/**
 * @brief Throws the concrete status_error subclass matching code.
 *
 * @param code    Non-OK canonical status code.
 * @param message Human-readable error detail.
 *
 * @throws status_error
 *   The concrete subclass matching code, or internal_error if code is OK or
 *   unrecognized.
 */
[[noreturn]] void
throw_status_error(status_code code, std::string_view message);

/**
 * @brief Creates an exception_ptr holding the concrete status_error subclass.
 *
 * @param code    Non-OK canonical status code.
 * @param message Human-readable error detail.
 *
 * @throws internal_error If code is OK or unrecognized.
 *
 * @return Exception pointer wrapping the concrete status_error subclass.
 */
[[nodiscard]] std::exception_ptr
make_status_exception_ptr(status_code code, std::string_view message);

} // namespace woof
