#include <concepts>
#include <optional>

#include "gtest/gtest.h"

#include "service/tests/test_service.pb.h"
#include "service/tests/test_service.woof.h"
#include "woof/context/context.h"
#include "woof/service/handler.h"

#if __has_include(<grpcpp/grpcpp.h>)
constexpr bool HAS_GRPCPP_HEADER = true;
#else
constexpr bool HAS_GRPCPP_HEADER = false;
#endif
static_assert(
    !HAS_GRPCPP_HEADER,
    "Generated .woof.h dependents must not transitively see "
    "<grpcpp/grpcpp.h>.");

#if __has_include(<grpc/grpc.h>)
constexpr bool HAS_GRPC_HEADER = true;
#else
constexpr bool HAS_GRPC_HEADER = false;
#endif
static_assert(
    !HAS_GRPC_HEADER,
    "Generated .woof.h dependents must not transitively see <grpc/grpc.h>.");

#if __has_include("service/tests/test_service.grpc.pb.h")
constexpr bool HAS_RAW_GRPC_PB_HEADER = true;
#else
constexpr bool HAS_RAW_GRPC_PB_HEADER = false;
#endif
static_assert(
    !HAS_RAW_GRPC_PB_HEADER,
    "Generated .woof.h dependents must not see raw .grpc.pb.h headers.");

namespace woof::service::tests {
namespace {

static_assert(woof::is_service_tag<test_service>);
static_assert(woof::is_endpoint_tag<test_service::ping>);
static_assert(std::derived_from<test_client, woof::request_context<>>);

TEST(WoofGrpcTest, GeneratedServiceTagAndEndpointMetadata) {
  EXPECT_EQ(test_service::service_name, "woof.service.tests.TestService");
  ASSERT_EQ(test_service::method_names.size(), 1U);
  EXPECT_EQ(test_service::method_names[0], "Ping");
  EXPECT_EQ(test_service::ping::method_name, "Ping");
  EXPECT_EQ(
      test_service::ping::full_method_name,
      "/woof.service.tests.TestService/Ping");
  EXPECT_TRUE((std::same_as<test_service::ping::request_type, PingRequest>));
  EXPECT_TRUE((std::same_as<test_service::ping::response_type, PingResponse>));
}

TEST(WoofGrpcTest, AlwayslinkRegistersServiceDescriptor) {
  const woof::service_internal::service_descriptor& desc =
      test_service::descriptor();
  EXPECT_EQ(desc.service_name, "woof.service.tests.TestService");
  ASSERT_EQ(desc.method_names.size(), 1U);
  EXPECT_EQ(desc.method_names[0], "Ping");
  EXPECT_TRUE(static_cast<bool>(desc.grpc_service_factory));

  const std::optional<woof::service_internal::service_descriptor> found =
      woof::service_internal::find_service_descriptor(
          "woof.service.tests.TestService");
  ASSERT_TRUE(found.has_value());
  EXPECT_EQ(found->service_name, "woof.service.tests.TestService");
}

} // namespace
} // namespace woof::service::tests
