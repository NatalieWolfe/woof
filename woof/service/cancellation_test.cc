#include "woof/service/cancellation.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "woof/co/inline_scheduler.h"
#include "woof/co/sync_wait.h"
#include "woof/context/context_container.h"

namespace woof {
namespace {

using namespace std::chrono_literals;

class CancellationTest : public ::testing::Test {};

TEST_F(CancellationTest, InitialStateAndIdempotentCancel) {
  cancellation ctx;
  EXPECT_FALSE(ctx.is_cancelled());
  EXPECT_FALSE(ctx.deadline().has_value());
  EXPECT_FALSE(ctx.remaining_time().has_value());

  int count = 0;
  const cancellation::callback_id id = ctx.on_cancel([&] { ++count; });
  EXPECT_NE(id, cancellation::INVALID_CALLBACK_ID);

  ctx.cancel();
  EXPECT_TRUE(ctx.is_cancelled());
  EXPECT_EQ(count, 1);

  ctx.cancel();
  EXPECT_EQ(count, 1);
}

TEST_F(CancellationTest, OnCancelInvokesImmediatelyWhenAlreadyCancelled) {
  cancellation ctx;
  ctx.cancel();

  bool invoked = false;
  const cancellation::callback_id id = ctx.on_cancel([&] { invoked = true; });

  EXPECT_TRUE(invoked);
  EXPECT_EQ(id, cancellation::INVALID_CALLBACK_ID);
  EXPECT_FALSE(ctx.remove_callback(id));
}

TEST_F(CancellationTest, RejectsEmptyCallback) {
  cancellation ctx;
  EXPECT_THROW(ctx.on_cancel(nullptr), std::invalid_argument);
}

TEST_F(CancellationTest, RemoveCallbackPreventsInvocation) {
  cancellation ctx;
  int first_count = 0;
  int second_count = 0;

  const cancellation::callback_id first_id =
      ctx.on_cancel([&] { ++first_count; });
  const cancellation::callback_id second_id =
      ctx.on_cancel([&] { ++second_count; });

  EXPECT_TRUE(ctx.remove_callback(first_id));
  EXPECT_FALSE(ctx.remove_callback(first_id));

  ctx.cancel();
  EXPECT_EQ(first_count, 0);
  EXPECT_EQ(second_count, 1);
  EXPECT_FALSE(ctx.remove_callback(second_id));
}

TEST_F(CancellationTest, CallbackCanQueryAndMutateCancellationWithoutDeadlock) {
  cancellation ctx;
  cancellation::callback_id second_id = cancellation::INVALID_CALLBACK_ID;
  bool saw_cancelled = false;
  bool removed_second = false;

  (void)ctx.on_cancel([&] {
    saw_cancelled = ctx.is_cancelled();
    removed_second = ctx.remove_callback(second_id);
  });
  second_id = ctx.on_cancel([&] {});

  ctx.cancel();
  EXPECT_TRUE(saw_cancelled);
  EXPECT_FALSE(removed_second);
}

TEST_F(CancellationTest, DeadlineAndRemainingTime) {
  cancellation ctx;
  const cancellation::time_point future_deadline =
      cancellation::clock::now() + 5s;
  ctx.set_deadline(future_deadline);

  ASSERT_TRUE(ctx.deadline().has_value());
  EXPECT_EQ(*ctx.deadline(), future_deadline);

  const std::optional<std::chrono::nanoseconds> remaining =
      ctx.remaining_time();
  ASSERT_TRUE(remaining.has_value());
  EXPECT_GT(*remaining, 0ns);
  EXPECT_LE(*remaining, 5s);

  ctx.set_deadline(cancellation::clock::now() - 10ms);
  const std::optional<std::chrono::nanoseconds> expired_remaining =
      ctx.remaining_time();
  ASSERT_TRUE(expired_remaining.has_value());
  EXPECT_EQ(*expired_remaining, 0ns);
}

TEST_F(CancellationTest, LinkedInstancesShareCancellationAndOutliveContainer) {
  auto shared_root = std::make_shared<cancellation>();
  std::unique_ptr<cancellation> linked = shared_root->create_linked();
  linked->set_deadline(cancellation::clock::now() + 2s);

  ASSERT_TRUE(shared_root->deadline().has_value());
  EXPECT_FALSE(linked->is_cancelled());

  shared_root->cancel();
  EXPECT_TRUE(linked->is_cancelled());

  linked.reset();
  EXPECT_TRUE(shared_root->is_cancelled());
}

TEST_F(CancellationTest, ConcurrentCancelAndCallbackRegistration) {
  cancellation ctx;
  std::atomic<int> invoked_count{0};

  std::vector<std::thread> threads;
  for (int i = 0; i < 4; ++i) {
    threads.emplace_back([&] {
      for (int j = 0; j < 25; ++j) {
        (void)ctx.on_cancel(
            [&] { invoked_count.fetch_add(1, std::memory_order_relaxed); });
      }
    });
  }
  std::thread canceller([&] { ctx.cancel(); });

  for (std::thread& thread : threads) { thread.join(); }
  canceller.join();

  EXPECT_TRUE(ctx.is_cancelled());
  EXPECT_EQ(invoked_count.load(std::memory_order_relaxed), 100);
}

TEST_F(CancellationTest, RegistersAsRequestContextInContainer) {
  co::inline_scheduler sched;
  context_container root;
  std::unique_ptr<context_container> child = root.create_child();
  const std::vector<context_dependency> deps = {
      make_context_dependency<cancellation>()};

  co::sync_wait(child->init_request_contexts(deps, sched), sched);
  EXPECT_FALSE(child->get<cancellation>().is_cancelled());
  child->get<cancellation>().cancel();
  EXPECT_TRUE(child->get<cancellation>().is_cancelled());
}

} // namespace
} // namespace woof
