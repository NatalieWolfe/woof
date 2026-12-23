#include "woof/service/rpc_observer.h"

#include <chrono>
#include <typeindex>
#include <vector>

#include <gtest/gtest.h>

#include "woof/co/inline_scheduler.h"
#include "woof/co/sync_wait.h"
#include "woof/context/context.h"
#include "woof/context/context_container.h"
#include "woof/context/context_registry.h"
#include "woof/errors/status.h"

namespace woof {
namespace {

using namespace std::chrono_literals;

class _recording_observer final : public rpc_observer {
public:
  void on_start(const rpc_start_info& info) override { starts.push_back(info); }

  void on_finish(const rpc_finish_info& info) override {
    finishes.push_back(info);
  }

  std::vector<rpc_start_info> starts;
  std::vector<rpc_finish_info> finishes;
};

class RpcObserverTest : public ::testing::Test {};

TEST_F(RpcObserverTest, IsOptionalServerContextWithDefaultNoOpHooks) {
  static_assert(is_server_context<rpc_observer>);
  static_assert(!is_request_context<rpc_observer>);
  EXPECT_FALSE(
      context_internal::has_context_descriptor(
          std::type_index(typeid(rpc_observer))));

  rpc_observer base_observer;
  base_observer.on_start(rpc_start_info{});
  base_observer.on_finish(rpc_finish_info{});
}

TEST_F(RpcObserverTest, ResolvesCustomObserverInContextContainer) {
  co::inline_scheduler sched;
  context_container root;
  root.override_factory<rpc_observer>(
      default_context_factory<rpc_observer, _recording_observer>{});

  const std::vector<context_dependency> deps = {
      make_context_dependency<rpc_observer>()};
  co::sync_wait(root.init_server_contexts(deps, sched), sched);

  rpc_observer& observer = root.get<rpc_observer>();
  observer.on_start(
      rpc_start_info{
          .service_name = "woof.example.ExampleService",
          .method_name = "Echo",
          .full_method_name = "/woof.example.ExampleService/Echo",
          .peer = "ipv4:127.0.0.1:1234",
          .auth_identity = "wolf",
          .start_time = std::chrono::steady_clock::now(),
      });
  observer.on_finish(
      rpc_finish_info{
          .service_name = "woof.example.ExampleService",
          .method_name = "Echo",
          .full_method_name = "/woof.example.ExampleService/Echo",
          .peer = "ipv4:127.0.0.1:1234",
          .auth_identity = "wolf",
          .status = status_code::INVALID_ARGUMENT,
          .status_message = "empty input",
          .duration = 250us,
      });

  const auto& recorded = static_cast<const _recording_observer&>(observer);
  ASSERT_EQ(recorded.starts.size(), 1U);
  EXPECT_EQ(recorded.starts[0].method_name, "Echo");
  EXPECT_EQ(recorded.starts[0].auth_identity, "wolf");

  ASSERT_EQ(recorded.finishes.size(), 1U);
  EXPECT_EQ(recorded.finishes[0].status, status_code::INVALID_ARGUMENT);
  EXPECT_EQ(recorded.finishes[0].status_message, "empty input");
  EXPECT_EQ(recorded.finishes[0].duration, 250us);
}

} // namespace
} // namespace woof
