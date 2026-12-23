#include "gmock/gmock.h"
#include "gtest/gtest.h"

#include "examples/echo/proto/example_service.pb.h"
#include "examples/echo/proto/example_service.woof.h"
#include "woof/errors/status.h"
#include "woof/flags/flags.h"
#include "woof/testing/test_server.h"

namespace woof::example {
namespace {

using ::testing::Property;

class EchoHandlerTest : public ::testing::Test {
protected:
  void SetUp() override { _server.attach_service<example_service>(); }

  EchoResponse call(const EchoRequest& request) {
    return _server.call<example_service::echo>(request);
  }

  woof::testing::test_server _server;
};

TEST_F(EchoHandlerTest, EchoesWithConfigPrefix) {
  woof::apply_config_flags();

  EchoRequest request;
  request.set_in("hello");

  EXPECT_THAT(call(request), Property(&EchoResponse::out, "Echo: hello"));
}

TEST_F(EchoHandlerTest, EchoesWithScopedFlagOverride) {
  const woof::scoped_flag_override prefix_override("out_prefix", "Test: ");

  EchoRequest request;
  request.set_in("world");

  EXPECT_THAT(call(request), Property(&EchoResponse::out, "Test: world"));
}

TEST_F(EchoHandlerTest, ThrowsInvalidArgumentOnEmptyInput) {
  EchoRequest request;
  EXPECT_THROW((void)call(request), woof::invalid_argument);
}

} // namespace
} // namespace woof::example
