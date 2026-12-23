#include "woof/co/sleep.h"

#include <atomic>
#include <chrono>
#include <coroutine>
#include <thread>
#include <utility>

#include <gtest/gtest.h>

#include "woof/co/future.h"
#include "woof/co/inline_scheduler.h"
#include "woof/co/sync_wait.h"

namespace woof::co {
namespace {

using namespace std::chrono_literals;

future<void> sleep_and_mark(std::chrono::nanoseconds delay, bool& completed) {
  co_await sleep_for(delay);
  completed = true;
}

future<void> sleep_on_explicit_scheduler(
    std::chrono::nanoseconds delay, scheduler& sched, bool& completed) {
  co_await sleep_for(delay, sched);
  completed = true;
}

future<void> sleep_with_atomic_mark(
    std::chrono::nanoseconds delay, std::atomic<bool>& completed) {
  co_await sleep_for(delay);
  completed.store(true, std::memory_order_release);
}

class SleepTest : public ::testing::Test {
protected:
  inline_scheduler _inline_sched;
};

TEST_F(SleepTest, NonPositiveDelayCompletesWithoutSuspending) {
  bool zero_done = false;
  bool negative_done = false;

  sync_wait(sleep_and_mark(0ns, zero_done), _inline_sched);
  sync_wait(sleep_and_mark(-10ms, negative_done), _inline_sched);

  EXPECT_TRUE(zero_done);
  EXPECT_TRUE(negative_done);
  EXPECT_EQ(_inline_sched.pending_timer_count(), 0U);
}

TEST_F(SleepTest, SleepsDeterministicallyOnInlineScheduler) {
  bool completed = false;
  spawn(sleep_and_mark(50ms, completed), _inline_sched);

  EXPECT_FALSE(completed);
  EXPECT_EQ(_inline_sched.pending_timer_count(), 1U);

  _inline_sched.advance_by(49ms);
  EXPECT_FALSE(completed);
  EXPECT_EQ(_inline_sched.pending_timer_count(), 1U);

  _inline_sched.advance_by(1ms);
  EXPECT_TRUE(completed);
  EXPECT_EQ(_inline_sched.pending_timer_count(), 0U);
}

TEST_F(SleepTest, ExplicitSchedulerOverloadUsesSpecifiedScheduler) {
  inline_scheduler timer_sched;
  bool completed = false;

  spawn(
      sleep_on_explicit_scheduler(25ms, timer_sched, completed), _inline_sched);

  EXPECT_FALSE(completed);
  EXPECT_EQ(_inline_sched.pending_timer_count(), 0U);
  EXPECT_EQ(timer_sched.pending_timer_count(), 1U);

  timer_sched.advance_by(25ms);
  EXPECT_TRUE(completed);
  EXPECT_EQ(timer_sched.pending_timer_count(), 0U);
}

TEST_F(SleepTest, SleepsOnDefaultEventEngineScheduler) {
  const std::chrono::steady_clock::time_point start =
      std::chrono::steady_clock::now();

  sync_wait(sleep_for(20ms));

  const std::chrono::steady_clock::duration elapsed =
      std::chrono::steady_clock::now() - start;
  EXPECT_GE(elapsed, 15ms);
}

TEST_F(SleepTest, PrematureDestructionCancelsInlineTimerCleanly) {
  bool completed = false;
  {
    future<void> sleeping = sleep_and_mark(100ms, completed);
    std::coroutine_handle<future<void>::promise_type> raw_handle =
        co_internal::future_access::handle(sleeping);
    raw_handle.promise().current_scheduler = &_inline_sched;
    // Start the coroutine so it suspends inside sleep_for's _sleep_awaiter.
    raw_handle.resume();
    EXPECT_EQ(_inline_sched.pending_timer_count(), 1U);
    EXPECT_FALSE(completed);
    // Exiting scope destroys `sleeping` and its active _sleep_awaiter.
  }

  EXPECT_EQ(_inline_sched.pending_timer_count(), 0U);
  _inline_sched.advance_by(200ms);
  EXPECT_FALSE(completed);
}

TEST_F(SleepTest, PrematureDestructionCancelsEventEngineTimerWithoutUaf) {
  std::atomic<bool> completed{false};
  {
    future<void> sleeping = sleep_with_atomic_mark(30ms, completed);
    std::coroutine_handle<future<void>::promise_type> raw_handle =
        co_internal::future_access::handle(sleeping);
    raw_handle.resume();
    // Exiting scope destroys the suspended coroutine while timer is armed.
  }

  std::this_thread::sleep_for(60ms);
  EXPECT_FALSE(completed.load(std::memory_order_acquire));
}

} // namespace
} // namespace woof::co
