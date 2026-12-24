#include <csignal>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "examples/echo/proto/example_service.pb.h"
#include "examples/echo/proto/example_service.woof.h"
#include "woof/co/event_engine_scheduler.h"
#include "woof/co/future.h"
#include "woof/co/sync_wait.h"
#include "woof/co/when_all.h"
#include "woof/context/context_container.h"
#include "woof/context/context_registry.h"
#include "woof/errors/status.h"
#include "woof/flags/scoped_override.h"
#include "woof/testing/child_process.h"
#include "gtest/gtest.h"

#if __has_include("grpcpp/grpcpp.h")
constexpr bool HAS_GRPCPP_HEADER = true;
#else
constexpr bool HAS_GRPCPP_HEADER = false;
#endif
static_assert(
    !HAS_GRPCPP_HEADER,
    "Client integration code must not transitively see grpcpp/grpcpp.h.");

namespace woof::example {
namespace {

std::string server_binary_path;

TEST(EchoIntegrationTest, ClientInvokesLiveServerOverTcp) {
  ASSERT_FALSE(server_binary_path.empty());

  woof::testing::child_process server_proc({
      server_binary_path,
      "--listen_address=127.0.0.1",
      "--port=0",
  });

  std::string logs;
  const std::uint16_t port =
      server_proc.wait_for_listening_port("127.0.0.1", &logs);
  ASSERT_NE(port, 0) << "Echo server failed to bind port. Logs:\n" << logs;

  const woof::scoped_flag_override host_override(
      "example_service_host", "127.0.0.1:" + std::to_string(port));

  woof::context_container server_contexts;
  const std::vector<woof::context_dependency> root_deps = {
      woof::make_context_dependency<example_client>(),
  };
  server_contexts.validate(root_deps);
  woof::co::sync_wait(
      server_contexts.init_server_contexts(
          root_deps, woof::co::default_scheduler()),
      woof::co::default_scheduler());

  std::unique_ptr<woof::context_container> request_contexts =
      server_contexts.create_child();
  woof::co::sync_wait(
      request_contexts->init_request_contexts(
          root_deps, woof::co::default_scheduler()),
      woof::co::default_scheduler());

  example_client& client = request_contexts->get<example_client>();

  EchoRequest request;
  request.set_in("hello");
  const EchoResponse response =
      woof::co::sync_wait(client.echo(request), woof::co::default_scheduler());
  EXPECT_EQ(response.out(), "Echo: hello");

  EchoRequest empty_request;
  EXPECT_THROW(
      (void)woof::co::sync_wait(
          client.echo(empty_request), woof::co::default_scheduler()),
      woof::invalid_argument);

  server_proc.send_signal(SIGTERM);
  (void)server_proc.drain_output();
  EXPECT_EQ(server_proc.wait_exit(), 0);
}

TEST(EchoIntegrationTest, BatchDeferredWhenAllWithTemporaryRequests) {
  ASSERT_FALSE(server_binary_path.empty());

  woof::testing::child_process server_proc({
      server_binary_path,
      "--listen_address=127.0.0.1",
      "--port=0",
  });

  std::string logs;
  const std::uint16_t port =
      server_proc.wait_for_listening_port("127.0.0.1", &logs);
  ASSERT_NE(port, 0) << "Echo server failed to bind port. Logs:\n" << logs;

  const woof::scoped_flag_override host_override(
      "example_service_host", "127.0.0.1:" + std::to_string(port));

  woof::context_container server_contexts;
  const std::vector<woof::context_dependency> root_deps = {
      woof::make_context_dependency<example_client>(),
  };
  server_contexts.validate(root_deps);
  woof::co::sync_wait(
      server_contexts.init_server_contexts(
          root_deps, woof::co::default_scheduler()),
      woof::co::default_scheduler());

  std::unique_ptr<woof::context_container> request_contexts =
      server_contexts.create_child();
  woof::co::sync_wait(
      request_contexts->init_request_contexts(
          root_deps, woof::co::default_scheduler()),
      woof::co::default_scheduler());

  example_client& client = request_contexts->get<example_client>();

  constexpr std::size_t BATCH_SIZE = 8;
  std::vector<woof::future<EchoResponse>> calls;
  calls.reserve(BATCH_SIZE);
  for (std::size_t i = 0; i < BATCH_SIZE; ++i) {
    EchoRequest req;
    req.set_in("item-" + std::to_string(i));
    calls.push_back(client.echo(req));
  }

  const std::vector<EchoResponse> responses = woof::co::sync_wait(
      woof::co::when_all(std::move(calls)), woof::co::default_scheduler());
  ASSERT_EQ(responses.size(), BATCH_SIZE);
  for (std::size_t i = 0; i < BATCH_SIZE; ++i) {
    EXPECT_EQ(responses[i].out(), "Echo: item-" + std::to_string(i));
  }

  server_proc.send_signal(SIGTERM);
  (void)server_proc.drain_output();
  EXPECT_EQ(server_proc.wait_exit(), 0);
}

} // namespace
} // namespace woof::example

int main(int argc, char* argv[]) {
  ::testing::InitGoogleTest(&argc, argv);
  if (argc > 1) { woof::example::server_binary_path = argv[1]; }
  return RUN_ALL_TESTS();
}
