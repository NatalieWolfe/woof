#include "woof/co/when_all.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <semaphore>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#include "gtest/gtest.h"

#include "woof/co/future.h"
#include "woof/co/inline_scheduler.h"
#include "woof/co/sync_wait.h"

namespace woof::co {
namespace {

using namespace std::chrono_literals;

future<int> return_int(int value) {
  co_return value;
}

future<std::string> return_string(std::string text) {
  co_return text;
}

future<std::unique_ptr<int>> return_unique(int value) {
  co_return std::make_unique<int>(value);
}

future<void> increment_counter(std::atomic<int>& counter) {
  counter.fetch_add(1, std::memory_order_relaxed);
  co_return;
}

future<int> barrier_sync_value(
    int value, std::atomic<int>& arrived, std::binary_semaphore& release_gate) {
  if (arrived.fetch_add(1, std::memory_order_acq_rel) == 1) {
    release_gate.release();
    release_gate.release();
  }
  EXPECT_TRUE(release_gate.try_acquire_for(5s));
  co_return value;
}

future<int> fail_with_runtime(std::string message) {
  throw std::runtime_error(std::move(message));
  co_return 0;
}

future<void> delayed_settle_after_failure(
    std::atomic<bool>& settled, std::binary_semaphore& allow_finish) {
  EXPECT_TRUE(allow_finish.try_acquire_for(5s));
  settled.store(true, std::memory_order_release);
  co_return;
}

class WhenAllTest : public ::testing::Test {
protected:
  inline_scheduler _inline_sched;
};

TEST_F(WhenAllTest, RejectsEmptyFuturesEagerly) {
  future<int> empty;
  EXPECT_THROW((void)when_all(std::move(empty)), std::invalid_argument);

  std::vector<future<int>> vec;
  vec.push_back(return_int(1));
  vec.push_back(future<int>{});
  EXPECT_THROW((void)when_all(std::move(vec)), std::invalid_argument);

  std::vector<future<void>> void_vec;
  void_vec.push_back(future<void>{});
  EXPECT_THROW((void)when_all(std::move(void_vec)), std::invalid_argument);
}

TEST_F(WhenAllTest, HandlesZeroAndEmptyVectorInputs) {
  sync_wait(when_all(), _inline_sched);

  std::vector<future<int>> empty_ints;
  std::vector<int> int_results =
      sync_wait(when_all(std::move(empty_ints)), _inline_sched);
  EXPECT_TRUE(int_results.empty());

  std::vector<future<void>> empty_voids;
  sync_wait(when_all(std::move(empty_voids)), _inline_sched);
}

TEST_F(WhenAllTest, CombinesMixedTypesAndVoidIntoTuple) {
  std::atomic<int> side_effect{0};
  std::tuple<int, std::monostate, std::string, std::unique_ptr<int>> result =
      sync_wait(
          when_all(
              return_int(7),
              increment_counter(side_effect),
              return_string("woof"),
              return_unique(99)),
          _inline_sched);

  EXPECT_EQ(std::get<0>(result), 7);
  EXPECT_EQ(side_effect.load(std::memory_order_relaxed), 1);
  EXPECT_EQ(std::get<2>(result), "woof");
  ASSERT_NE(std::get<3>(result), nullptr);
  EXPECT_EQ(*std::get<3>(result), 99);
}

TEST_F(WhenAllTest, AllVoidVariadicReturnsFutureVoid) {
  std::atomic<int> count{0};
  sync_wait(
      when_all(increment_counter(count), increment_counter(count)),
      _inline_sched);
  EXPECT_EQ(count.load(std::memory_order_relaxed), 2);
}

TEST_F(WhenAllTest, VectorOverloadsPreserveOrder) {
  std::vector<future<int>> tasks;
  for (int i = 0; i < 5; ++i) { tasks.push_back(return_int(i * 10)); }
  const std::vector<int> results =
      sync_wait(when_all(std::move(tasks)), _inline_sched);
  EXPECT_EQ(results, (std::vector<int>{0, 10, 20, 30, 40}));

  std::atomic<int> count{0};
  std::vector<future<void>> void_tasks;
  void_tasks.reserve(4);
  for (int i = 0; i < 4; ++i) {
    void_tasks.push_back(increment_counter(count));
  }
  sync_wait(when_all(std::move(void_tasks)));
  EXPECT_EQ(count.load(std::memory_order_relaxed), 4);
}

TEST_F(WhenAllTest, ExecutesChildrenConcurrentlyOnEventEngine) {
  std::atomic<int> arrived{0};
  std::binary_semaphore release_gate{0};

  // Both children must run concurrently to both reach the barrier and release.
  const std::tuple<int, int> results = sync_wait(when_all(
      barrier_sync_value(1, arrived, release_gate),
      barrier_sync_value(2, arrived, release_gate)));
  EXPECT_EQ(std::get<0>(results), 1);
  EXPECT_EQ(std::get<1>(results), 2);
}

TEST_F(WhenAllTest, WaitsForAllChildrenToSettleBeforeRethrowingFirstError) {
  std::atomic<bool> second_settled{false};
  std::binary_semaphore allow_second{0};

  std::thread releaser([&] {
    std::this_thread::sleep_for(20ms);
    EXPECT_FALSE(second_settled.load(std::memory_order_acquire));
    allow_second.release();
  });

  EXPECT_THROW(
      (void)sync_wait(when_all(
          fail_with_runtime("first failure"),
          delayed_settle_after_failure(second_settled, allow_second))),
      std::runtime_error);

  releaser.join();
  EXPECT_TRUE(second_settled.load(std::memory_order_acquire));
}

} // namespace
} // namespace woof::co
