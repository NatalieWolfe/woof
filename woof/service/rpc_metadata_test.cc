#include "woof/service/rpc_metadata.h"

#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "woof/co/inline_scheduler.h"
#include "woof/co/sync_wait.h"
#include "woof/context/context_container.h"

namespace woof {
namespace {

class RpcMetadataTest : public ::testing::Test {};

TEST_F(RpcMetadataTest, IncomingMetadataLookupIsCaseInsensitiveAndMultiValued) {
  rpc_metadata meta;
  meta.add_incoming_metadata("X-Request-Id", "req-1");
  meta.add_incoming_metadata("x-tag", "alpha");
  meta.add_incoming_metadata("X-TAG", "beta");

  EXPECT_EQ(meta.get_incoming("x-request-id"), "req-1");
  EXPECT_EQ(meta.get_incoming("X-REQUEST-ID"), "req-1");
  EXPECT_FALSE(meta.get_incoming("missing-key").has_value());

  const std::vector<std::string> tags = meta.get_all_incoming("X-Tag");
  ASSERT_EQ(tags.size(), 2U);
  EXPECT_EQ(tags[0], "alpha");
  EXPECT_EQ(tags[1], "beta");

  const rpc_metadata::metadata_list all = meta.incoming();
  EXPECT_EQ(all.size(), 3U);

  meta.set_incoming_metadata({{"Authorization", "Bearer tok"}});
  EXPECT_EQ(meta.incoming().size(), 1U);
  EXPECT_EQ(meta.get_incoming("authorization"), "Bearer tok");
}

TEST_F(RpcMetadataTest, OutgoingMetadataPeerAndAuthIdentity) {
  rpc_metadata meta;
  meta.add_initial_metadata("x-server", "woof");
  meta.add_trailing_metadata("x-trace", "42");
  meta.set_peer("ipv4:127.0.0.1:50051");
  meta.set_auth_identity("spiffe://woof/client");

  ASSERT_EQ(meta.outgoing_initial().size(), 1U);
  EXPECT_EQ(meta.outgoing_initial()[0].first, "x-server");
  EXPECT_EQ(meta.outgoing_initial()[0].second, "woof");

  ASSERT_EQ(meta.outgoing_trailing().size(), 1U);
  EXPECT_EQ(meta.outgoing_trailing()[0].first, "x-trace");
  EXPECT_EQ(meta.outgoing_trailing()[0].second, "42");

  EXPECT_EQ(meta.peer(), "ipv4:127.0.0.1:50051");
  EXPECT_EQ(meta.auth_identity(), "spiffe://woof/client");
}

TEST_F(RpcMetadataTest, RejectsEmptyMetadataKeys) {
  rpc_metadata meta;
  EXPECT_THROW(meta.add_incoming_metadata("", "v"), std::invalid_argument);
  EXPECT_THROW(meta.add_initial_metadata("", "v"), std::invalid_argument);
  EXPECT_THROW(meta.add_trailing_metadata("", "v"), std::invalid_argument);
  EXPECT_THROW(meta.set_incoming_metadata({{"", "v"}}), std::invalid_argument);
}

TEST_F(RpcMetadataTest, ThreadSafeConcurrentWritesAndReads) {
  rpc_metadata meta;
  std::vector<std::thread> threads;
  for (int i = 0; i < 4; ++i) {
    threads.emplace_back([&meta, i] {
      for (int j = 0; j < 25; ++j) {
        meta.add_initial_metadata("x-init", std::to_string(i * 25 + j));
        meta.add_trailing_metadata("x-trail", std::to_string(i * 25 + j));
        (void)meta.outgoing_initial();
        (void)meta.outgoing_trailing();
      }
    });
  }
  for (std::thread& thread : threads) { thread.join(); }

  EXPECT_EQ(meta.outgoing_initial().size(), 100U);
  EXPECT_EQ(meta.outgoing_trailing().size(), 100U);
}

TEST_F(RpcMetadataTest, RegistersAsRequestContextInContainer) {
  co::inline_scheduler sched;
  context_container root;
  std::unique_ptr<context_container> child = root.create_child();
  const std::vector<context_dependency> deps = {
      make_context_dependency<rpc_metadata>()};

  co::sync_wait(child->init_request_contexts(deps, sched), sched);
  child->get<rpc_metadata>().add_initial_metadata("x-test", "ok");
  EXPECT_EQ(child->get<rpc_metadata>().outgoing_initial().size(), 1U);
}

} // namespace
} // namespace woof
