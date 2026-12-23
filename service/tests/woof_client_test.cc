#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "service/tests/test_service.woof.h"
#include "woof/co/inline_scheduler.h"
#include "woof/co/sync_wait.h"
#include "woof/context/context_container.h"
#include "woof/context/context_registry.h"
#include "woof/flags/flags.h"
#include "woof/service/handler.h"

#if __has_include(<grpcpp/grpcpp.h>)
constexpr bool HAS_GRPCPP_HEADER = true;
#else
constexpr bool HAS_GRPCPP_HEADER = false;
#endif
static_assert(
    !HAS_GRPCPP_HEADER,
    "woof_service_client dependents must not transitively see "
    "<grpcpp/grpcpp.h>.");

namespace woof::service::tests {
namespace {

TEST(WoofClientTest, RegistersHostFlagWithServerDefault) {
  const std::vector<woof::flags_internal::flag_info> descriptors =
      woof::flags_internal::list_flag_descriptors();
  std::optional<woof::flags_internal::flag_info> host_flag;
  for (const woof::flags_internal::flag_info& info : descriptors) {
    if (info.name == "test_service_host") {
      host_flag = info;
      break;
    }
  }
  ASSERT_TRUE(host_flag.has_value());
  EXPECT_EQ(host_flag->type_name, "string");
  EXPECT_EQ(host_flag->default_value_str, "service-tests:50051");
}

TEST(WoofClientTest, DoesNotLinkServerHandlersOrConfig) {
  EXPECT_FALSE(woof::flags_internal::has_flag("test_prefix"));
  const std::optional<woof::service_internal::handler_descriptor> handler =
      woof::service_internal::find_handler_descriptor(
          "woof.service.tests.TestService", "Ping");
  EXPECT_FALSE(handler.has_value());
}

TEST(WoofClientTest, ResolvesClientInContextContainer) {
  woof::co::inline_scheduler scheduler;
  woof::context_container server_contexts;
  const std::vector<woof::context_dependency> root_deps = {
      woof::make_context_dependency<test_client>(),
  };

  server_contexts.validate(root_deps);
  woof::co::sync_wait(
      server_contexts.init_server_contexts(root_deps, scheduler), scheduler);

  std::unique_ptr<woof::context_container> request_contexts =
      server_contexts.create_child();
  woof::co::sync_wait(
      request_contexts->init_request_contexts(root_deps, scheduler), scheduler);

  test_client& client = request_contexts->get<test_client>();
  EXPECT_NE(&client, nullptr);
}

} // namespace
} // namespace woof::service::tests
