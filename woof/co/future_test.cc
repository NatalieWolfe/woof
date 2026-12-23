#include "woof/co/future.h"

#include <coroutine>
#include <exception>
#include <memory>
#include <semaphore>
#include <stdexcept>
#include <string>
#include <utility>

#include <gtest/gtest.h>

#include "woof/co/inline_scheduler.h"

namespace woof {
namespace {

using namespace std::chrono_literals;

struct _non_default_value {
  explicit _non_default_value(int v) : value(v) {}
  int value;
};

// Custom awaitable exposing the awaiting coroutine's propagated scheduler.
struct _read_scheduler_awaiter {
  co::scheduler* observed = nullptr;

  bool await_ready() const noexcept { return false; }

  template <typename Promise>
  bool await_suspend(std::coroutine_handle<Promise> awaiting) noexcept {
    if constexpr (requires { awaiting.promise().current_scheduler; }) {
      observed = awaiting.promise().current_scheduler;
    }
    return false;
  }

  co::scheduler* await_resume() const noexcept { return observed; }
};

future<int> lazy_increment(bool& started, int value) {
  started = true;
  co_return value + 1;
}

future<void> await_into(future<int> inner, int& out) {
  out = co_await std::move(inner);
}

future<std::unique_ptr<int>> make_unique_value(int value) {
  co_return std::make_unique<int>(value);
}

future<_non_default_value> make_non_default(int value) {
  co_return _non_default_value{value};
}

future<void> run_move_only_and_non_default(
    std::unique_ptr<int>& ptr_out, int& non_default_out) {
  ptr_out = co_await make_unique_value(99);
  _non_default_value val = co_await make_non_default(77);
  non_default_out = val.value;
}

future<void> set_flag(bool& flag) {
  flag = true;
  co_return;
}

future<void> run_void_child(bool& flag) {
  co_await set_flag(flag);
}

future<int> throwing_value_coro() {
  throw std::runtime_error("boom value");
  co_return 0;
}

future<void> throwing_void_coro() {
  throw std::runtime_error("boom void");
  co_return;
}

future<void> catch_value_error(std::string& message_out) {
  try {
    (void)co_await throwing_value_coro();
  } catch (const std::runtime_error& err) { message_out = err.what(); }
}

future<int> deep_chain(int depth) {
  if (depth == 0) { co_return 12345; }
  co_return co_await deep_chain(depth - 1);
}

future<co::scheduler*> nested_scheduler_probe(int depth) {
  if (depth == 0) { co_return co_await _read_scheduler_awaiter{}; }
  co_return co_await nested_scheduler_probe(depth - 1);
}

future<void> capture_scheduler(co::scheduler*& observed_out) {
  observed_out = co_await nested_scheduler_probe(10);
}

future<void> signal_done(bool& ran, std::binary_semaphore& done) {
  ran = true;
  done.release();
  co_return;
}

class FutureTest : public ::testing::Test {
protected:
  co::inline_scheduler _sched;
};

TEST_F(FutureTest, StartsLazilyUntilAwaitedOrSpawned) {
  bool started = false;
  future<int> fut = lazy_increment(started, 41);
  EXPECT_TRUE(fut.valid());
  EXPECT_FALSE(started);

  int result = 0;
  future<void> wrapper = await_into(std::move(fut), result);
  EXPECT_FALSE(started);

  co::spawn(std::move(wrapper), _sched);
  EXPECT_TRUE(started);
  EXPECT_EQ(result, 42);
}

TEST_F(FutureTest, RejectsEmptyFutureOnSpawnAndAwait) {
  future<int> empty;
  EXPECT_FALSE(empty.valid());
  EXPECT_THROW(co::spawn(std::move(empty), _sched), std::invalid_argument);
  EXPECT_THROW((void)empty.operator co_await(), std::logic_error);
}

TEST_F(FutureTest, SupportsMoveOnlyAndNonDefaultConstructibleTypes) {
  std::unique_ptr<int> ptr_result;
  int non_default_result = 0;

  co::spawn(
      run_move_only_and_non_default(ptr_result, non_default_result), _sched);
  ASSERT_NE(ptr_result, nullptr);
  EXPECT_EQ(*ptr_result, 99);
  EXPECT_EQ(non_default_result, 77);
}

TEST_F(FutureTest, SupportsVoidSpecialization) {
  bool executed = false;
  co::spawn(run_void_child(executed), _sched);
  EXPECT_TRUE(executed);
}

TEST_F(FutureTest, PropagatesExceptionsAcrossValueAndVoidCoroutines) {
  std::string value_error;
  std::string void_error;

  co::spawn(catch_value_error(value_error), _sched);
  EXPECT_EQ(value_error, "boom value");

  co::spawn(throwing_void_coro(), _sched, [&](std::exception_ptr ex) {
    try {
      std::rethrow_exception(ex);
    } catch (const std::runtime_error& err) { void_error = err.what(); }
  });
  EXPECT_EQ(void_error, "boom void");
}

TEST_F(FutureTest, DeepSymmetricTransferDoesNotOverflowStack) {
#ifdef __OPTIMIZE__
  constexpr int DEPTH = 100000;
#else
  // GCC does not apply sibling-call optimization to symmetric transfer at -O0.
  constexpr int DEPTH = 10000;
#endif
  int result = 0;

  co::spawn(await_into(deep_chain(DEPTH), result), _sched);
  EXPECT_EQ(result, 12345);
}

TEST_F(FutureTest, PropagatesCurrentSchedulerAcrossNestedAwaits) {
  co::scheduler* observed = nullptr;
  co::spawn(capture_scheduler(observed), _sched);
  EXPECT_EQ(observed, &_sched);
}

TEST_F(FutureTest, SpawnWorksWithDefaultEventEngineScheduler) {
  std::binary_semaphore done{0};
  bool ran = false;

  co::spawn(signal_done(ran, done));

  ASSERT_TRUE(done.try_acquire_for(5s));
  EXPECT_TRUE(ran);
}

} // namespace
} // namespace woof
