#include "woof/co/inline_scheduler.h"

#include <chrono>
#include <coroutine>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include "gtest/gtest.h"

namespace woof::co {
namespace {

using namespace std::chrono_literals;

struct _probe_task {
  struct promise_type {
    _probe_task get_return_object() {
      return _probe_task{
          std::coroutine_handle<promise_type>::from_promise(*this)};
    }
    std::suspend_always initial_suspend() noexcept { return {}; }
    std::suspend_always final_suspend() noexcept { return {}; }
    void return_void() noexcept {}
    void unhandled_exception() { std::terminate(); }
  };

  explicit _probe_task(std::coroutine_handle<promise_type> handle)
      : _handle(handle) {}

  ~_probe_task() {
    if (_handle) { _handle.destroy(); }
  }

  _probe_task(_probe_task&& other) noexcept : _handle(other._handle) {
    other._handle = nullptr;
  }
  _probe_task& operator=(_probe_task&&) = delete;

  std::coroutine_handle<> handle() const noexcept { return _handle; }

private:
  std::coroutine_handle<promise_type> _handle;
};

_probe_task make_recording_task(std::vector<int>& log, int value) {
  log.push_back(value);
  co_return;
}

class InlineSchedulerTest : public ::testing::Test {
protected:
  inline_scheduler _sched;
};

TEST_F(InlineSchedulerTest, RejectsNullHandleAndEmptyCallback) {
  EXPECT_THROW(_sched.schedule(nullptr), std::invalid_argument);
  EXPECT_THROW(_sched.schedule_after(10ms, nullptr), std::invalid_argument);
  EXPECT_THROW(_sched.advance_by(-1ms), std::invalid_argument);
}

TEST_F(InlineSchedulerTest, ExecutesQueuedTasksInFifoOrder) {
  std::vector<int> log;
  _probe_task first = make_recording_task(log, 1);
  _probe_task second = make_recording_task(log, 2);
  _probe_task third = make_recording_task(log, 3);

  _sched.schedule(first.handle());
  _sched.schedule(second.handle());
  _sched.schedule(third.handle());

  EXPECT_EQ(log, (std::vector<int>{1, 2, 3}));
}

[[gnu::noinline]] std::uintptr_t capture_stack_address() {
  volatile int stack_marker = 0;
  return reinterpret_cast<std::uintptr_t>(const_cast<int*>(&stack_marker));
}

TEST_F(InlineSchedulerTest, ReentrantScheduleAvoidsStackRecursion) {
  constexpr int ITERATIONS = 100000;
  std::vector<_probe_task> tasks;
  tasks.reserve(ITERATIONS);

  std::uintptr_t first_stack = 0;
  std::uintptr_t last_stack = 0;
  int step = 0;

  struct recursive_runner {
    inline_scheduler& sched;
    int& step;
    int max_steps;
    std::uintptr_t& first_stack;
    std::uintptr_t& last_stack;
    std::vector<_probe_task>& tasks;

    _probe_task run() {
      const std::uintptr_t addr = capture_stack_address();
      if (step == 0) first_stack = addr;
      last_stack = addr;
      ++step;
      if (step < max_steps) {
        tasks.push_back(run());
        sched.schedule(tasks.back().handle());
      }
      co_return;
    }
  };

  recursive_runner runner{
      _sched, step, ITERATIONS, first_stack, last_stack, tasks};
  _probe_task root = runner.run();
  _sched.schedule(root.handle());

  EXPECT_EQ(step, ITERATIONS);
  // All frames ran at the exact same stack depth inside the iterative drain.
  EXPECT_EQ(first_stack, last_stack);
}

TEST_F(InlineSchedulerTest, FiresVirtualTimersInDeadlineAndSequenceOrder) {
  std::vector<int> order;

  _sched.schedule_after(30ms, [&] {
    EXPECT_EQ(_sched.now(), 30ms);
    order.push_back(4);
  });
  _sched.schedule_after(10ms, [&] {
    EXPECT_EQ(_sched.now(), 10ms);
    order.push_back(1);
    // Nested timer scheduled from inside an expiring timer at virtual t=10ms.
    _sched.schedule_after(5ms, [&] {
      EXPECT_EQ(_sched.now(), 15ms);
      order.push_back(3);
    });
  });
  _sched.schedule_after(10ms, [&] {
    EXPECT_EQ(_sched.now(), 10ms);
    order.push_back(2);
  });

  EXPECT_EQ(_sched.pending_timer_count(), 3U);
  _sched.advance_by(20ms);
  EXPECT_EQ(_sched.now(), 20ms);
  EXPECT_EQ(order, (std::vector<int>{1, 2, 3}));
  EXPECT_EQ(_sched.pending_timer_count(), 1U);

  _sched.advance_by(10ms);
  EXPECT_EQ(_sched.now(), 30ms);
  EXPECT_EQ(order, (std::vector<int>{1, 2, 3, 4}));
  EXPECT_EQ(_sched.pending_timer_count(), 0U);
}

TEST_F(InlineSchedulerTest, CancelPreventsExecutionAndUpdatesPendingCount) {
  bool first_fired = false;
  bool second_fired = false;

  const timer_handle first =
      _sched.schedule_after(10ms, [&] { first_fired = true; });
  const timer_handle second =
      _sched.schedule_after(20ms, [&] { second_fired = true; });

  EXPECT_EQ(_sched.pending_timer_count(), 2U);
  EXPECT_TRUE(_sched.cancel(first));
  EXPECT_FALSE(_sched.cancel(first));
  EXPECT_FALSE(_sched.cancel(INVALID_TIMER_HANDLE));
  EXPECT_EQ(_sched.pending_timer_count(), 1U);

  _sched.advance_by(25ms);
  EXPECT_FALSE(first_fired);
  EXPECT_TRUE(second_fired);
  EXPECT_FALSE(_sched.cancel(second));
  EXPECT_EQ(_sched.pending_timer_count(), 0U);
}

TEST_F(InlineSchedulerTest, RunUntilIdleFiresZeroDelayTimers) {
  bool zero_fired = false;
  bool negative_fired = false;
  bool future_fired = false;

  _sched.schedule_after(0ns, [&] { zero_fired = true; });
  _sched.schedule_after(-5ms, [&] { negative_fired = true; });
  _sched.schedule_after(5ms, [&] { future_fired = true; });

  EXPECT_FALSE(zero_fired);
  EXPECT_FALSE(negative_fired);
  EXPECT_EQ(_sched.pending_timer_count(), 3U);

  _sched.run_until_idle();

  EXPECT_TRUE(zero_fired);
  EXPECT_TRUE(negative_fired);
  EXPECT_FALSE(future_fired);
  EXPECT_EQ(_sched.now(), 0ns);
  EXPECT_EQ(_sched.pending_timer_count(), 1U);
}

} // namespace
} // namespace woof::co
