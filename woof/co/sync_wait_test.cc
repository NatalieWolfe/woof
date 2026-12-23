#include "woof/co/sync_wait.h"

#include <coroutine>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

#include <gtest/gtest.h>

#include "woof/co/future.h"
#include "woof/co/inline_scheduler.h"
#include "woof/co/scheduler.h"

namespace woof::co {
namespace {

struct _read_scheduler_awaiter {
  scheduler* observed = nullptr;

  bool await_ready() const noexcept { return false; }

  template <typename Promise>
  bool await_suspend(std::coroutine_handle<Promise> awaiting) noexcept {
    if constexpr (requires { awaiting.promise().current_scheduler; }) {
      observed = awaiting.promise().current_scheduler;
    }
    return false;
  }

  scheduler* await_resume() const noexcept { return observed; }
};

future<int> compute_sum(int lhs, int rhs) {
  co_return lhs + rhs;
}

future<std::unique_ptr<std::string>> make_message(std::string text) {
  co_return std::make_unique<std::string>(std::move(text));
}

future<void> set_flag(bool& flag) {
  flag = true;
  co_return;
}

future<int> throw_int_error() {
  throw std::runtime_error("sync_wait value failure");
  co_return 0;
}

future<void> throw_void_error() {
  throw std::logic_error("sync_wait void failure");
  co_return;
}

future<scheduler*> observe_scheduler() {
  co_return co_await _read_scheduler_awaiter{};
}

class SyncWaitTest : public ::testing::Test {
protected:
  inline_scheduler _inline_sched;
};

TEST_F(SyncWaitTest, RejectsEmptyFuture) {
  future<int> empty;
  EXPECT_THROW(
      (void)sync_wait(std::move(empty), _inline_sched), std::invalid_argument);
}

TEST_F(SyncWaitTest, ReturnsValueAndMoveOnlyTypesOnInlineScheduler) {
  EXPECT_EQ(sync_wait(compute_sum(17, 25), _inline_sched), 42);

  std::unique_ptr<std::string> msg =
      sync_wait(make_message("hello woof"), _inline_sched);
  ASSERT_NE(msg, nullptr);
  EXPECT_EQ(*msg, "hello woof");
}

TEST_F(SyncWaitTest, SupportsVoidReturnOnInlineAndDefaultSchedulers) {
  bool inline_done = false;
  sync_wait(set_flag(inline_done), _inline_sched);
  EXPECT_TRUE(inline_done);

  bool default_done = false;
  sync_wait(set_flag(default_done));
  EXPECT_TRUE(default_done);
}

TEST_F(SyncWaitTest, RethrowsExceptionsFromValueAndVoidCoroutines) {
  EXPECT_THROW(
      (void)sync_wait(throw_int_error(), _inline_sched), std::runtime_error);
  EXPECT_THROW(sync_wait(throw_void_error()), std::logic_error);
}

TEST_F(SyncWaitTest, PropagatesSchedulerToAwaitedCoroutine) {
  EXPECT_EQ(sync_wait(observe_scheduler(), _inline_sched), &_inline_sched);
  EXPECT_EQ(sync_wait(observe_scheduler()), &default_scheduler());
}

} // namespace
} // namespace woof::co
