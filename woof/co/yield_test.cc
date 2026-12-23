#include "woof/co/yield.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "woof/co/future.h"
#include "woof/co/inline_scheduler.h"
#include "woof/co/sync_wait.h"
#include "woof/co/when_all.h"

namespace woof::co {
namespace {

future<void>
append_steps(std::string label, int steps, std::vector<std::string>& log) {
  for (int i = 0; i < steps; ++i) {
    log.push_back(label + std::to_string(i));
    co_await yield();
  }
}

future<int>
yield_and_return_on_explicit_scheduler(scheduler& sched, int value) {
  co_await yield(sched);
  co_return value;
}

future<int> yield_on_default_scheduler(int value) {
  co_await yield();
  co_return value;
}

class YieldTest : public ::testing::Test {
protected:
  inline_scheduler _inline_sched;
};

TEST_F(YieldTest, InterleavesTwoCoroutinesDeterministicallyOnInlineScheduler) {
  std::vector<std::string> log;
  sync_wait(
      when_all(append_steps("A", 3, log), append_steps("B", 3, log)),
      _inline_sched);

  EXPECT_EQ(
      log, (std::vector<std::string>{"A0", "B0", "A1", "B1", "A2", "B2"}));
}

TEST_F(YieldTest, SupportsExplicitSchedulerOverload) {
  inline_scheduler target_sched;
  const int result = sync_wait(
      yield_and_return_on_explicit_scheduler(target_sched, 88), _inline_sched);
  EXPECT_EQ(result, 88);
}

TEST_F(YieldTest, YieldsAndResumesOnEventEngineDefaultScheduler) {
  EXPECT_EQ(sync_wait(yield_on_default_scheduler(123)), 123);
}

} // namespace
} // namespace woof::co
