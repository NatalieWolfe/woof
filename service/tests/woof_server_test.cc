#include <atomic>
#include <csignal>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "service/tests/test_service.pb.h"
#include "service/tests/test_service.woof.h"
#include "woof/co/event_engine_scheduler.h"
#include "woof/co/future.h"
#include "woof/co/sync_wait.h"
#include "woof/context/context_container.h"
#include "woof/context/context_registry.h"
#include "woof/errors/status.h"
#include "woof/testing/child_process.h"
#include "gtest/gtest.h"

namespace woof::service::tests {
namespace {

std::string server_binary_path;

TEST(WoofServerTest, HelpFlagPrintsRegisteredFlagsAndExitsZero) {
  ASSERT_FALSE(server_binary_path.empty());
  woof::testing::child_process proc({server_binary_path, "--help"});
  const std::string output = proc.drain_output();
  EXPECT_EQ(proc.wait_exit(), 0);
  EXPECT_NE(output.find("--listen_address"), std::string::npos);
  EXPECT_NE(output.find("--port"), std::string::npos);
  EXPECT_NE(output.find("--test_prefix"), std::string::npos);
}

TEST(WoofServerTest, StartsServesLiveRpcAndShutsDownOnSigterm) {
  ASSERT_FALSE(server_binary_path.empty());
  woof::testing::child_process proc({
      server_binary_path,
      "--listen_address=127.0.0.1",
      "--port=0",
      "--stderrthreshold=0",
  });

  std::string logs;
  const std::uint16_t port = proc.wait_for_listening_port("127.0.0.1", &logs);
  ASSERT_NE(port, 0) << "Server failed to bind port. Logs:\n" << logs;

  static std::atomic<std::uint16_t> target_port{0};
  target_port.store(port);
  register_test_client(
      []() { return "127.0.0.1:" + std::to_string(target_port.load()); });

  woof::context_container server_contexts;
  const std::vector<woof::context_dependency> root_deps = {
      woof::make_context_dependency<test_client>(),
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

  test_client& client = request_contexts->get<test_client>();
  PingRequest req;
  req.set_payload("hello");
  const PingResponse resp =
      woof::co::sync_wait(client.ping(req), woof::co::default_scheduler());
  EXPECT_EQ(resp.reply(), "test:hello");

  PingRequest empty_req;
  EXPECT_THROW(
      (void)woof::co::sync_wait(
          client.ping(empty_req), woof::co::default_scheduler()),
      woof::invalid_argument);

  proc.send_signal(SIGTERM);
  (void)proc.drain_output();
  EXPECT_EQ(proc.wait_exit(), 0);
}

} // namespace
} // namespace woof::service::tests

int main(int argc, char* argv[]) {
  ::testing::InitGoogleTest(&argc, argv);
  if (argc > 1) { woof::service::tests::server_binary_path = argv[1]; }
  return RUN_ALL_TESTS();
}
