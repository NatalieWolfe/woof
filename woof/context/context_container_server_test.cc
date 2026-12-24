#include "woof/context/context_container.h"

#include <array>
#include <atomic>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <string>
#include <typeindex>
#include <vector>

#include "woof/co/event_engine_scheduler.h"
#include "woof/co/future.h"
#include "woof/co/inline_scheduler.h"
#include "woof/co/sleep.h"
#include "woof/co/sync_wait.h"
#include "woof/co/yield.h"
#include "woof/context/context.h"
#include "woof/context/context_registry.h"
#include "woof/context/dependencies.h"
#include "gtest/gtest.h"

namespace woof {
namespace {

struct cycle_b;
struct cycle_c;

struct cycle_a : server_context<> {};
struct cycle_b : server_context<> {};
struct cycle_c : server_context<> {};

TEST(ContextContainerServerTest, MissingFactoryThrowsReadableError) {
  struct unregistered_dep : server_context<> {};
  struct dependent_ctx : server_context<dependencies<unregistered_dep>> {};

  context_container container;
  container.override_factory<dependent_ctx>(
      default_context_factory<dependent_ctx>{});

  std::array<context_dependency, 1> roots = {
      make_context_dependency<dependent_ctx>()};

  try {
    container.validate(roots);
    FAIL() << "Expected std::runtime_error for missing dependency.";
  } catch (const std::runtime_error& err) {
    std::string message(err.what());
    EXPECT_NE(message.find("Missing context factory"), std::string::npos);
    EXPECT_NE(message.find("unregistered_dep"), std::string::npos);
  }
}

TEST(ContextContainerServerTest, CycleDetectionThrowsWithCyclePath) {
  context_container container;
  container.override_factory<cycle_a>(
      [](cycle_b&) { return std::make_unique<cycle_a>(); });
  container.override_factory<cycle_b>(
      [](cycle_c&) { return std::make_unique<cycle_b>(); });
  container.override_factory<cycle_c>(
      [](cycle_a&) { return std::make_unique<cycle_c>(); });

  std::array<context_dependency, 1> roots = {
      make_context_dependency<cycle_a>()};
  try {
    container.validate(roots);
    FAIL() << "Expected std::runtime_error for dependency cycle.";
  } catch (const std::runtime_error& err) {
    std::string message(err.what());
    EXPECT_NE(message.find("cycle"), std::string::npos);
    EXPECT_NE(message.find("->"), std::string::npos);
    EXPECT_NE(message.find("cycle_a"), std::string::npos);
    EXPECT_NE(message.find("cycle_b"), std::string::npos);
    EXPECT_NE(message.find("cycle_c"), std::string::npos);
  }
}

TEST(ContextContainerServerTest, ScopeMismatchThrowsOnValidate) {
  struct req_ctx : request_context<> {};

  context_container container;
  container.override_factory<req_ctx>(default_context_factory<req_ctx>{});

  context_dependency forged_server_dep{
      .type = std::type_index(typeid(req_ctx)),
      .scope = context_scope::SERVER,
      .type_name = typeid(req_ctx).name(),
  };
  std::array<context_dependency, 1> roots = {forged_server_dep};
  EXPECT_THROW(container.validate(roots), std::runtime_error);
}

TEST(
    ContextContainerServerTest, DiamondDagRunsIndependentBranchesConcurrently) {
  struct leaf_ctx : server_context<> {
    explicit leaf_ctx(int v) : value(v) {}
    int value = 0;
  };
  struct left_ctx : server_context<dependencies<leaf_ctx>> {
    explicit left_ctx(int v) : value(v) {}
    int value = 0;
  };
  struct right_ctx : server_context<dependencies<leaf_ctx>> {
    explicit right_ctx(int v) : value(v) {}
    int value = 0;
  };
  struct top_ctx : server_context<dependencies<left_ctx, right_ctx>> {
    explicit top_ctx(int v) : value(v) {}
    int value = 0;
  };

  int branch_in_flight = 0;
  int max_concurrent_branches = 0;
  bool top_started_after_both = false;
  int branches_finished = 0;

  context_container container;
  container.override_factory<leaf_ctx>(
      []() -> future<std::unique_ptr<leaf_ctx>> {
        co_await co::yield();
        co_return std::make_unique<leaf_ctx>(10);
      });
  container.override_factory<left_ctx>(
      [&](leaf_ctx& leaf) -> future<std::unique_ptr<left_ctx>> {
        ++branch_in_flight;
        if (branch_in_flight > max_concurrent_branches) {
          max_concurrent_branches = branch_in_flight;
        }
        co_await co::yield();
        --branch_in_flight;
        ++branches_finished;
        co_return std::make_unique<left_ctx>(leaf.value + 1);
      });
  container.override_factory<right_ctx>(
      [&](leaf_ctx& leaf) -> future<std::unique_ptr<right_ctx>> {
        ++branch_in_flight;
        if (branch_in_flight > max_concurrent_branches) {
          max_concurrent_branches = branch_in_flight;
        }
        co_await co::yield();
        --branch_in_flight;
        ++branches_finished;
        co_return std::make_unique<right_ctx>(leaf.value + 2);
      });
  container.override_factory<top_ctx>(
      [&](left_ctx& left,
          right_ctx& right) -> future<std::unique_ptr<top_ctx>> {
        top_started_after_both = (branches_finished == 2);
        co_await co::yield();
        co_return std::make_unique<top_ctx>(left.value + right.value);
      });

  co::inline_scheduler sched;
  std::array<context_dependency, 1> roots = {
      make_context_dependency<top_ctx>()};
  co::sync_wait(container.init_server_contexts(roots, sched), sched);

  EXPECT_EQ(max_concurrent_branches, 2);
  EXPECT_TRUE(top_started_after_both);
  EXPECT_EQ(container.get<top_ctx>().value, 23);
}

TEST(ContextContainerServerTest, PartialFailureAwaitsInFlightAndRollsBack) {
  static std::vector<std::string>* destruction_log = nullptr;
  std::vector<std::string> log;
  destruction_log = &log;

  struct base_ctx : server_context<> {
    ~base_ctx() override { destruction_log->push_back("base"); }
  };
  struct fast_branch : server_context<dependencies<base_ctx>> {
    ~fast_branch() override { destruction_log->push_back("fast_branch"); }
  };
  struct failing_branch : server_context<dependencies<base_ctx>> {
    ~failing_branch() override { destruction_log->push_back("failing_branch"); }
  };
  struct slow_branch : server_context<dependencies<base_ctx>> {
    ~slow_branch() override { destruction_log->push_back("slow_branch"); }
  };
  struct join_ctx :
      server_context<dependencies<fast_branch, failing_branch, slow_branch>> {
    ~join_ctx() override { destruction_log->push_back("join"); }
  };

  bool slow_finished = false;

  context_container container;
  container.override_factory<base_ctx>(default_context_factory<base_ctx>{});
  container.override_factory<fast_branch>(
      [](base_ctx&) -> std::unique_ptr<fast_branch> {
        return std::make_unique<fast_branch>();
      });
  container.override_factory<failing_branch>(
      [](base_ctx&) -> future<std::unique_ptr<failing_branch>> {
        co_await co::yield();
        throw std::runtime_error("boom in failing_branch");
      });
  container.override_factory<slow_branch>(
      [&](base_ctx&) -> future<std::unique_ptr<slow_branch>> {
        co_await co::yield();
        co_await co::yield();
        slow_finished = true;
        co_return std::make_unique<slow_branch>();
      });
  container.override_factory<join_ctx>(
      [](fast_branch&, failing_branch&, slow_branch&) {
        return std::make_unique<join_ctx>();
      });

  co::inline_scheduler sched;
  std::array<context_dependency, 1> roots = {
      make_context_dependency<join_ctx>()};

  try {
    co::sync_wait(container.init_server_contexts(roots, sched), sched);
    FAIL() << "Expected exception from failing_branch.";
  } catch (const std::runtime_error& err) {
    EXPECT_STREQ(err.what(), "boom in failing_branch");
  }

  EXPECT_TRUE(slow_finished);
  // Both slow_branch and fast_branch finished after base_ctx, so base_ctx
  // must be destroyed last.
  ASSERT_EQ(log.size(), 3U);
  EXPECT_EQ(log.back(), "base");
  EXPECT_THROW((void)container.get<base_ctx>(), std::runtime_error);
}

TEST(ContextContainerServerTest, DestructorDestroysInReverseDependencyOrder) {
  static std::vector<std::string>* destruction_log = nullptr;
  std::vector<std::string> log;
  destruction_log = &log;

  struct layer_one : server_context<> {
    ~layer_one() override { destruction_log->push_back("layer_one"); }
  };
  struct layer_two : server_context<dependencies<layer_one>> {
    ~layer_two() override { destruction_log->push_back("layer_two"); }
  };
  struct layer_three : server_context<dependencies<layer_two>> {
    ~layer_three() override { destruction_log->push_back("layer_three"); }
  };

  {
    context_container container;
    container.override_factory<layer_one>(default_context_factory<layer_one>{});
    container.override_factory<layer_two>(default_context_factory<layer_two>{});
    container.override_factory<layer_three>(
        default_context_factory<layer_three>{});

    co::inline_scheduler sched;
    std::array<context_dependency, 1> roots = {
        make_context_dependency<layer_three>()};
    co::sync_wait(container.init_server_contexts(roots, sched), sched);
    EXPECT_TRUE(log.empty());
  }

  const std::vector<std::string> expected = {
      "layer_three", "layer_two", "layer_one"};
  EXPECT_EQ(log, expected);
}

TEST(ContextContainerServerTest, LocalOverridesShadowGlobalRegistry) {
  struct global_dep : server_context<> {
    explicit global_dep(int v) : value(v) {}
    int value = 0;
  };
  struct global_consumer : server_context<dependencies<global_dep>> {
    int read() const { return get<global_dep>().value; }
  };

  context_registry<global_dep> dep_reg(
      []() { return std::make_unique<global_dep>(1); });
  context_registry<global_consumer> consumer_reg;

  context_container default_container;
  context_container override_container;
  override_container.override_instance<global_dep>(
      std::make_unique<global_dep>(999));

  co::inline_scheduler sched;
  std::array<context_dependency, 1> roots = {
      make_context_dependency<global_consumer>()};
  co::sync_wait(default_container.init_server_contexts(roots, sched), sched);
  co::sync_wait(override_container.init_server_contexts(roots, sched), sched);

  EXPECT_EQ(default_container.get<global_consumer>().read(), 1);
  EXPECT_EQ(override_container.get<global_consumer>().read(), 999);
}

TEST(ContextContainerServerTest, EventEngineSchedulerConcurrentExecution) {
  struct srv_a : server_context<> {
    int v = 10;
  };
  struct srv_b : server_context<> {
    int v = 20;
  };
  struct srv_sum : server_context<dependencies<srv_a, srv_b>> {
    explicit srv_sum(int total) : sum(total) {}
    int sum = 0;
  };

  context_container container;
  container.override_factory<srv_a>([]() -> future<std::unique_ptr<srv_a>> {
    co_await co::sleep_for(std::chrono::milliseconds(5));
    co_return std::make_unique<srv_a>();
  });
  container.override_factory<srv_b>([]() -> future<std::unique_ptr<srv_b>> {
    co_await co::sleep_for(std::chrono::milliseconds(5));
    co_return std::make_unique<srv_b>();
  });
  container.override_factory<srv_sum>(
      [](srv_a& a, srv_b& b) { return std::make_unique<srv_sum>(a.v + b.v); });

  std::array<context_dependency, 1> roots = {
      make_context_dependency<srv_sum>()};
  co::sync_wait(
      container.init_server_contexts(roots, co::event_engine_scheduler()),
      co::event_engine_scheduler());

  EXPECT_EQ(container.get<srv_sum>().sum, 30);
}

} // namespace
} // namespace woof
