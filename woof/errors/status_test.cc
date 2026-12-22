#include "woof/errors/status.h"

#include <exception>
#include <stdexcept>
#include <string>
#include <string_view>

#include "gtest/gtest.h"

namespace woof {
namespace {

TEST(StatusTest, AllStatusCodeValuesAndNames) {
  EXPECT_EQ(static_cast<int>(status_code::OK), 0);
  EXPECT_EQ(static_cast<int>(status_code::CANCELLED), 1);
  EXPECT_EQ(static_cast<int>(status_code::UNKNOWN), 2);
  EXPECT_EQ(static_cast<int>(status_code::INVALID_ARGUMENT), 3);
  EXPECT_EQ(static_cast<int>(status_code::DEADLINE_EXCEEDED), 4);
  EXPECT_EQ(static_cast<int>(status_code::NOT_FOUND), 5);
  EXPECT_EQ(static_cast<int>(status_code::ALREADY_EXISTS), 6);
  EXPECT_EQ(static_cast<int>(status_code::PERMISSION_DENIED), 7);
  EXPECT_EQ(static_cast<int>(status_code::RESOURCE_EXHAUSTED), 8);
  EXPECT_EQ(static_cast<int>(status_code::FAILED_PRECONDITION), 9);
  EXPECT_EQ(static_cast<int>(status_code::ABORTED), 10);
  EXPECT_EQ(static_cast<int>(status_code::OUT_OF_RANGE), 11);
  EXPECT_EQ(static_cast<int>(status_code::UNIMPLEMENTED), 12);
  EXPECT_EQ(static_cast<int>(status_code::INTERNAL), 13);
  EXPECT_EQ(static_cast<int>(status_code::UNAVAILABLE), 14);
  EXPECT_EQ(static_cast<int>(status_code::DATA_LOSS), 15);
  EXPECT_EQ(static_cast<int>(status_code::UNAUTHENTICATED), 16);

  EXPECT_EQ(status_code_name(status_code::OK), "OK");
  EXPECT_EQ(status_code_name(status_code::CANCELLED), "CANCELLED");
  EXPECT_EQ(status_code_name(status_code::UNKNOWN), "UNKNOWN");
  EXPECT_EQ(
      status_code_name(status_code::INVALID_ARGUMENT), "INVALID_ARGUMENT");
  EXPECT_EQ(
      status_code_name(status_code::DEADLINE_EXCEEDED), "DEADLINE_EXCEEDED");
  EXPECT_EQ(status_code_name(status_code::NOT_FOUND), "NOT_FOUND");
  EXPECT_EQ(status_code_name(status_code::ALREADY_EXISTS), "ALREADY_EXISTS");
  EXPECT_EQ(
      status_code_name(status_code::PERMISSION_DENIED), "PERMISSION_DENIED");
  EXPECT_EQ(
      status_code_name(status_code::RESOURCE_EXHAUSTED), "RESOURCE_EXHAUSTED");
  EXPECT_EQ(
      status_code_name(status_code::FAILED_PRECONDITION),
      "FAILED_PRECONDITION");
  EXPECT_EQ(status_code_name(status_code::ABORTED), "ABORTED");
  EXPECT_EQ(status_code_name(status_code::OUT_OF_RANGE), "OUT_OF_RANGE");
  EXPECT_EQ(status_code_name(status_code::UNIMPLEMENTED), "UNIMPLEMENTED");
  EXPECT_EQ(status_code_name(status_code::INTERNAL), "INTERNAL");
  EXPECT_EQ(status_code_name(status_code::UNAVAILABLE), "UNAVAILABLE");
  EXPECT_EQ(status_code_name(status_code::DATA_LOSS), "DATA_LOSS");
  EXPECT_EQ(status_code_name(status_code::UNAUTHENTICATED), "UNAUTHENTICATED");
  EXPECT_EQ(status_code_name(static_cast<status_code>(99)), "UNKNOWN_CODE");
}

template <typename ExceptionT>
void verify_subclass_polymorphism(
    status_code expected_code, std::string_view expected_message) {
  const std::string message(expected_message);
  try {
    throw ExceptionT(message);
  } catch (const status_error& err) {
    EXPECT_EQ(err.code(), expected_code);
    EXPECT_STREQ(err.what(), message.c_str());
    const std::runtime_error& runtime_err = err;
    EXPECT_STREQ(runtime_err.what(), message.c_str());
  }

  try {
    throw_status_error(expected_code, message);
  } catch (const ExceptionT& err) {
    EXPECT_EQ(err.code(), expected_code);
    EXPECT_STREQ(err.what(), message.c_str());
  }

  std::exception_ptr ptr = make_status_exception_ptr(expected_code, message);
  ASSERT_NE(ptr, nullptr);
  try {
    std::rethrow_exception(ptr);
  } catch (const ExceptionT& err) {
    EXPECT_EQ(err.code(), expected_code);
    EXPECT_STREQ(err.what(), message.c_str());
  }
}

TEST(StatusTest, SubclassPolymorphismAndHelpers) {
  verify_subclass_polymorphism<cancelled>(status_code::CANCELLED, "cancelled");
  verify_subclass_polymorphism<unknown>(status_code::UNKNOWN, "unknown");
  verify_subclass_polymorphism<invalid_argument>(
      status_code::INVALID_ARGUMENT, "invalid argument");
  verify_subclass_polymorphism<deadline_exceeded>(
      status_code::DEADLINE_EXCEEDED, "deadline exceeded");
  verify_subclass_polymorphism<not_found>(status_code::NOT_FOUND, "not found");
  verify_subclass_polymorphism<already_exists>(
      status_code::ALREADY_EXISTS, "already exists");
  verify_subclass_polymorphism<permission_denied>(
      status_code::PERMISSION_DENIED, "permission denied");
  verify_subclass_polymorphism<resource_exhausted>(
      status_code::RESOURCE_EXHAUSTED, "resource exhausted");
  verify_subclass_polymorphism<failed_precondition>(
      status_code::FAILED_PRECONDITION, "failed precondition");
  verify_subclass_polymorphism<aborted>(status_code::ABORTED, "aborted");
  verify_subclass_polymorphism<out_of_range>(
      status_code::OUT_OF_RANGE, "out of range");
  verify_subclass_polymorphism<unimplemented>(
      status_code::UNIMPLEMENTED, "unimplemented");
  verify_subclass_polymorphism<internal_error>(
      status_code::INTERNAL, "internal");
  verify_subclass_polymorphism<unavailable>(
      status_code::UNAVAILABLE, "unavailable");
  verify_subclass_polymorphism<data_loss>(status_code::DATA_LOSS, "data loss");
  verify_subclass_polymorphism<unauthenticated>(
      status_code::UNAUTHENTICATED, "unauthenticated");
}

TEST(StatusTest, ThrowAndMakeRejectOkAndOutOfRange) {
  EXPECT_THROW(throw_status_error(status_code::OK, "ok"), internal_error);
  EXPECT_THROW(
      throw_status_error(static_cast<status_code>(-1), "neg"), internal_error);
  EXPECT_THROW(
      throw_status_error(static_cast<status_code>(17), "high"), internal_error);

  EXPECT_THROW(
      (void)make_status_exception_ptr(status_code::OK, "ok"), internal_error);
  EXPECT_THROW(
      (void)make_status_exception_ptr(static_cast<status_code>(-1), "neg"),
      internal_error);
  EXPECT_THROW(
      (void)make_status_exception_ptr(static_cast<status_code>(42), "high"),
      internal_error);
}

} // namespace
} // namespace woof
