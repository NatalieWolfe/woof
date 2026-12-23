#include "woof/context/context_container.h"

#include <array>
#include <atomic>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "woof/co/event_engine_scheduler.h"
#include "woof/co/future.h"
#include "woof/co/inline_scheduler.h"
#include "woof/co/sleep.h"
#include "woof/co/sync_wait.h"
#include "woof/co/when_all.h"
#include "woof/co/yield.h"
#include "woof/context/context.h"
#include "woof/context/context_registry.h"
#include "woof/context/dependencies.h"
#include "gtest/gtest.h"

namespace woof {
namespace {

TEST(ContextContainerRequestTest, ParentServerAndChildRequestResolution) {
  struct db_pool : server_context<> {
    std::string dsn = "postgres://woof";
  };

  struct auth_ctx : request_context<dependencies<db_pool>> {
    auth_ctx() : ctor_dsn(get<db_pool>().dsn) {}
    const std::string& dsn_from_method() const { return get<db_pool>().dsn; }
    std::string ctor_dsn;
  };

  struct audit_ctx : request_context<dependencies<db_pool, auth_ctx>> {
    std::string summary() const {
      return get<auth_ctx>().ctor_dsn + "|" + get<db_pool>().dsn;
    }
  };

  context_container parent;
  parent.override_factory<db_pool>(default_context_factory<db_pool>{});
  parent.override_factory<auth_ctx>(default_context_factory<auth_ctx>{});
  parent.override_factory<audit_ctx>(default_context_factory<audit_ctx>{});

  co::inline_scheduler sched;
  std::array<context_dependency, 1> all_roots = {
      make_context_dependency<audit_ctx>()};

  // Validate full DAG on parent and initialize only server_contexts.
  co::sync_wait(parent.init_server_contexts(all_roots, sched), sched);
  EXPECT_EQ(parent.get<db_pool>().dsn, "postgres://woof");
  EXPECT_THROW((void)parent.get<auth_ctx>(), std::runtime_error);

  std::unique_ptr<context_container> child = parent.create_child();
  co::sync_wait(child->init_request_contexts(all_roots, sched), sched);

  EXPECT_EQ(&child->get<db_pool>(), &parent.get<db_pool>());
  EXPECT_EQ(child->get<auth_ctx>().dsn_from_method(), "postgres://woof");
  EXPECT_EQ(
      child->get<audit_ctx>().summary(), "postgres://woof|postgres://woof");
}

TEST(ContextContainerRequestTest, ConcurrentRequestDagExecution) {
  struct cfg_ctx : server_context<> {
    int base = 100;
  };
  struct req_left : request_context<dependencies<cfg_ctx>> {
    explicit req_left(int v) : value(v) {}
    int value = 0;
  };
  struct req_right : request_context<dependencies<cfg_ctx>> {
    explicit req_right(int v) : value(v) {}
    int value = 0;
  };
  struct req_top : request_context<dependencies<req_left, req_right>> {
    explicit req_top(int v) : value(v) {}
    int value = 0;
  };

  int in_flight = 0;
  int max_in_flight = 0;

  context_container parent;
  parent.override_factory<cfg_ctx>(default_context_factory<cfg_ctx>{});
  parent.override_factory<req_left>(
      [&](cfg_ctx& cfg) -> future<std::unique_ptr<req_left>> {
        ++in_flight;
        if (in_flight > max_in_flight) { max_in_flight = in_flight; }
        co_await co::yield();
        --in_flight;
        co_return std::make_unique<req_left>(cfg.base + 1);
      });
  parent.override_factory<req_right>(
      [&](cfg_ctx& cfg) -> future<std::unique_ptr<req_right>> {
        ++in_flight;
        if (in_flight > max_in_flight) { max_in_flight = in_flight; }
        co_await co::yield();
        --in_flight;
        co_return std::make_unique<req_right>(cfg.base + 2);
      });
  parent.override_factory<req_top>([](req_left& l, req_right& r) {
    return std::make_unique<req_top>(l.value + r.value);
  });

  co::inline_scheduler sched;
  std::array<context_dependency, 1> roots = {
      make_context_dependency<req_top>()};
  co::sync_wait(parent.init_server_contexts(roots, sched), sched);

  std::unique_ptr<context_container> child = parent.create_child();
  co::sync_wait(child->init_request_contexts(roots, sched), sched);

  EXPECT_EQ(max_in_flight, 2);
  EXPECT_EQ(child->get<req_top>().value, 203);
}

TEST(ContextContainerRequestTest, ParallelChildContainersShareSingleParent) {
  struct shared_server_ctx : server_context<> {
    std::atomic<int> counter{0};
  };
  struct per_request_ctx : request_context<dependencies<shared_server_ctx>> {
    explicit per_request_ctx(int seq, shared_server_ctx* srv)
        : sequence(seq), server_ptr(srv) {}
    int sequence = 0;
    shared_server_ctx* server_ptr = nullptr;
  };

  context_container parent;
  parent.override_factory<shared_server_ctx>(
      default_context_factory<shared_server_ctx>{});
  parent.override_factory<per_request_ctx>(
      [](shared_server_ctx& srv) -> future<std::unique_ptr<per_request_ctx>> {
        co_await co::sleep_for(std::chrono::milliseconds(2));
        int seq = srv.counter.fetch_add(1, std::memory_order_relaxed);
        co_return std::make_unique<per_request_ctx>(seq, &srv);
      });

  std::array<context_dependency, 1> roots = {
      make_context_dependency<per_request_ctx>()};
  co::sync_wait(
      parent.init_server_contexts(roots, co::event_engine_scheduler()),
      co::event_engine_scheduler());

  constexpr int NUM_CHILDREN = 8;
  std::vector<std::unique_ptr<context_container>> children;
  std::vector<future<void>> init_futures;
  children.reserve(NUM_CHILDREN);
  init_futures.reserve(NUM_CHILDREN);

  for (int i = 0; i < NUM_CHILDREN; ++i) {
    children.push_back(parent.create_child());
    init_futures.push_back(children.back()->init_request_contexts(
        roots, co::event_engine_scheduler()));
  }

  co::sync_wait(
      co::when_all(std::move(init_futures)), co::event_engine_scheduler());

  shared_server_ctx* parent_ptr = &parent.get<shared_server_ctx>();
  EXPECT_EQ(parent_ptr->counter.load(std::memory_order_relaxed), NUM_CHILDREN);
  for (int i = 0; i < NUM_CHILDREN; ++i) {
    EXPECT_EQ(children[i]->get<per_request_ctx>().server_ptr, parent_ptr);
    EXPECT_EQ(&children[i]->get<shared_server_ctx>(), parent_ptr);
    if (i > 0) {
      EXPECT_NE(
          &children[i]->get<per_request_ctx>(),
          &children[i - 1]->get<per_request_ctx>());
    }
  }
}

TEST(ContextContainerRequestTest, ChildLocalOverridesDoNotMutateParent) {
  struct srv_ctx : server_context<> {
    explicit srv_ctx(std::string n) : name(std::move(n)) {}
    std::string name;
  };
  struct req_dep : request_context<dependencies<srv_ctx>> {
    explicit req_dep(std::string v) : val(std::move(v)) {}
    std::string val;
  };
  struct req_consumer : request_context<dependencies<srv_ctx, req_dep>> {
    std::string combined() const {
      return get<srv_ctx>().name + ":" + get<req_dep>().val;
    }
  };

  context_container parent;
  parent.override_instance<srv_ctx>(std::make_unique<srv_ctx>("prod_srv"));
  parent.override_factory<req_dep>(
      [](srv_ctx& s) { return std::make_unique<req_dep>("real_" + s.name); });
  parent.override_factory<req_consumer>(
      default_context_factory<req_consumer>{});

  co::inline_scheduler sched;
  std::array<context_dependency, 1> roots = {
      make_context_dependency<req_consumer>()};
  co::sync_wait(parent.init_server_contexts(roots, sched), sched);

  std::unique_ptr<context_container> child_override = parent.create_child();
  child_override->override_instance<srv_ctx>(
      std::make_unique<srv_ctx>("mock_srv"));
  child_override->override_factory<req_dep>(
      [](srv_ctx& s) { return std::make_unique<req_dep>("fake_" + s.name); });
  co::sync_wait(child_override->init_request_contexts(roots, sched), sched);

  std::unique_ptr<context_container> child_plain = parent.create_child();
  co::sync_wait(child_plain->init_request_contexts(roots, sched), sched);

  EXPECT_EQ(
      child_override->get<req_consumer>().combined(), "mock_srv:fake_mock_srv");
  EXPECT_EQ(
      child_plain->get<req_consumer>().combined(), "prod_srv:real_prod_srv");
  EXPECT_EQ(parent.get<srv_ctx>().name, "prod_srv");
}

TEST(ContextContainerRequestTest, ChildTeardownLeavesParentIntact) {
  static std::vector<std::string>* destruction_log = nullptr;
  std::vector<std::string> log;
  destruction_log = &log;

  struct srv_ctx : server_context<> {
    ~srv_ctx() override { destruction_log->push_back("srv"); }
    int healthy = 1;
  };
  struct req_first : request_context<dependencies<srv_ctx>> {
    ~req_first() override { destruction_log->push_back("req_first"); }
  };
  struct req_second : request_context<dependencies<req_first>> {
    ~req_second() override { destruction_log->push_back("req_second"); }
  };

  co::inline_scheduler sched;
  std::array<context_dependency, 1> roots = {
      make_context_dependency<req_second>()};

  {
    context_container parent;
    parent.override_factory<srv_ctx>(default_context_factory<srv_ctx>{});
    parent.override_factory<req_first>(default_context_factory<req_first>{});
    parent.override_factory<req_second>(default_context_factory<req_second>{});

    co::sync_wait(parent.init_server_contexts(roots, sched), sched);
    {
      std::unique_ptr<context_container> child = parent.create_child();
      co::sync_wait(child->init_request_contexts(roots, sched), sched);
    }

    const std::vector<std::string> after_child = {"req_second", "req_first"};
    EXPECT_EQ(log, after_child);
    EXPECT_EQ(parent.get<srv_ctx>().healthy, 1);
  }

  const std::vector<std::string> after_parent = {
      "req_second", "req_first", "srv"};
  EXPECT_EQ(log, after_parent);
}

TEST(ContextContainerRequestTest, UninitializedServerContextFailsRequestInit) {
  struct uninit_srv : server_context<> {};
  struct req_ctx : request_context<dependencies<uninit_srv>> {};

  context_container parent;
  parent.override_factory<uninit_srv>(default_context_factory<uninit_srv>{});
  parent.override_factory<req_ctx>(default_context_factory<req_ctx>{});

  std::unique_ptr<context_container> child = parent.create_child();
  co::inline_scheduler sched;
  std::array<context_dependency, 1> roots = {
      make_context_dependency<req_ctx>()};

  EXPECT_THROW(
      co::sync_wait(child->init_request_contexts(roots, sched), sched),
      std::runtime_error);
}

} // namespace
} // namespace woof
