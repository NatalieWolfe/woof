#include <gtest/gtest.h>

#include "examples/echo/proto/example_service.pb.h"
#include "examples/echo/proto/example_service.woof.h"
#include "woof/errors/status.h"
#include "woof/flags/flags.h"
#include "woof/testing/test_server.h"

namespace woof::example {
namespace {

TEST(EchoHandlerTest, EchoesWithConfigPrefix) {
  woof::apply_config_flags();
  woof::testing::test_server server;
  server.attach_service<example_service>();

  EchoRequest request;
  request.set_in("hello");

  const EchoResponse response = server.call<example_service::echo>(request);
  EXPECT_EQ(response.out(), "Echo: hello");
}

TEST(EchoHandlerTest, EchoesWithScopedFlagOverride) {
  woof::testing::test_server server;
  server.attach_service<example_service>();
  server.override_flag("out_prefix", "Test: ");

  EchoRequest request;
  request.set_in("world");

  const EchoResponse response = server.call<example_service::echo>(request);
  EXPECT_EQ(response.out(), "Test: world");
}

TEST(EchoHandlerTest, ThrowsInvalidArgumentOnEmptyInput) {
  woof::testing::test_server server;
  server.attach_service<example_service>();

  EchoRequest request;
  EXPECT_THROW(
      (void)server.call<example_service::echo>(request),
      woof::invalid_argument);
}

} // namespace
} // namespace woof::example
