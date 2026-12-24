#include "woof/co/event_engine_scheduler.h"

#include <atomic>
#include <chrono>
#include <coroutine>
#include <semaphore>
#include <stdexcept>
#include <thread>

#include "gtest/gtest.h"

#include "woof/co/scheduler.h"

namespace woof::co {
namespace {

using namespace std::chrono_literals;

struct _signal_task {
  struct promise_type {
    struct _final_awaiter {
      std::binary_semaphore* done = nullptr;

      bool await_ready() const noexcept { return false; }
      void await_suspend(std::coroutine_handle<>) const noexcept {
        if (done != nullptr) { done->release(); }
      }
      void await_resume() const noexcept {}
    };

    std::binary_semaphore* done = nullptr;

    _signal_task get_return_object() {
      return _signal_task{
          std::coroutine_handle<promise_type>::from_promise(*this)};
    }
    std::suspend_always initial_suspend() noexcept { return {}; }
    _final_awaiter final_suspend() noexcept { return _final_awaiter{done}; }
    void return_void() noexcept {}
    void unhandled_exception() { std::terminate(); }
  };

  explicit _signal_task(std::coroutine_handle<promise_type> handle)
      : _handle(handle) {}

  ~_signal_task() {
    if (_handle) { _handle.destroy(); }
  }

  _signal_task(_signal_task&& other) noexcept : _handle(other._handle) {
    other._handle = nullptr;
  }
  _signal_task& operator=(_signal_task&&) = delete;

  void set_done(std::binary_semaphore* done) noexcept {
    _handle.promise().done = done;
  }

  std::coroutine_handle<> handle() const noexcept { return _handle; }

private:
  std::coroutine_handle<promise_type> _handle;
};

_signal_task make_signaling_task(std::thread::id& worker_thread_id) {
  worker_thread_id = std::this_thread::get_id();
  co_return;
}

class EventEngineSchedulerTest : public ::testing::Test {};

TEST_F(EventEngineSchedulerTest, DefaultSchedulerReturnsEventEngineScheduler) {
  EXPECT_EQ(&default_scheduler(), &event_engine_scheduler());
}

TEST_F(EventEngineSchedulerTest, RejectsNullHandleAndEmptyCallback) {
  scheduler& sched = event_engine_scheduler();
  EXPECT_THROW(sched.schedule(nullptr), std::invalid_argument);
  EXPECT_THROW(sched.schedule_after(10ms, nullptr), std::invalid_argument);
}

TEST_F(EventEngineSchedulerTest, SchedulesCoroutineAsynchronously) {
  scheduler& sched = event_engine_scheduler();
  std::binary_semaphore done{0};
  std::thread::id worker_thread_id;

  _signal_task task = make_signaling_task(worker_thread_id);
  task.set_done(&done);
  sched.schedule(task.handle());

  ASSERT_TRUE(done.try_acquire_for(5s));
  EXPECT_NE(worker_thread_id, std::thread::id{});
}

TEST_F(EventEngineSchedulerTest, ScheduleAfterZeroNanosecondsExecutes) {
  scheduler& sched = event_engine_scheduler();
  std::binary_semaphore done{0};
  std::atomic<int> count{0};

  const timer_handle handle = sched.schedule_after(0ns, [&] {
    count.fetch_add(1, std::memory_order_relaxed);
    done.release();
  });

  EXPECT_NE(handle, INVALID_TIMER_HANDLE);
  ASSERT_TRUE(done.try_acquire_for(5s));
  EXPECT_EQ(count.load(std::memory_order_relaxed), 1);

  // Cancelling an already-fired timer safely returns false.
  EXPECT_FALSE(sched.cancel(handle));
}

TEST_F(EventEngineSchedulerTest, ScheduleAfterPositiveDelayExecutes) {
  scheduler& sched = event_engine_scheduler();
  std::binary_semaphore done{0};

  const std::chrono::steady_clock::time_point start =
      std::chrono::steady_clock::now();
  std::chrono::steady_clock::time_point fired_at;

  sched.schedule_after(15ms, [&] {
    fired_at = std::chrono::steady_clock::now();
    done.release();
  });

  ASSERT_TRUE(done.try_acquire_for(5s));
  EXPECT_GE(fired_at - start, 10ms);
}

TEST_F(EventEngineSchedulerTest, CancelPreventsPendingTimerFromFiring) {
  scheduler& sched = event_engine_scheduler();
  std::atomic<bool> fired{false};

  const timer_handle handle = sched.schedule_after(
      10s, [&] { fired.store(true, std::memory_order_release); });

  EXPECT_TRUE(sched.cancel(handle));
  EXPECT_FALSE(sched.cancel(handle));
  EXPECT_FALSE(sched.cancel(INVALID_TIMER_HANDLE));

  std::this_thread::sleep_for(20ms);
  EXPECT_FALSE(fired.load(std::memory_order_acquire));
}

} // namespace
} // namespace woof::co
