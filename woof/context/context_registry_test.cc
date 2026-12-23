#include "woof/context/context_registry.h"

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <typeindex>
#include <utility>

#include "woof/co/future.h"
#include "woof/co/inline_scheduler.h"
#include "woof/co/sync_wait.h"
#include "woof/co/yield.h"
#include "woof/context/context.h"
#include "woof/context/dependencies.h"
#include "gtest/gtest.h"

namespace woof {
namespace {

struct scope_srv : server_context<> {};
struct scope_req : request_context<> {};
struct unrelated_type {};

template <typename T, typename Arg>
concept can_construct_registry =
    requires(Arg&& arg) { context_registry<T>(std::forward<Arg>(arg)); };

// Compile-time scope and signature checks for factory callables.
static_assert(
    can_construct_registry<scope_srv, std::unique_ptr<scope_srv> (*)()>);
static_assert(!can_construct_registry<
              scope_srv,
              std::unique_ptr<scope_srv> (*)(scope_req&)>);
static_assert(!can_construct_registry<
              scope_srv,
              future<std::unique_ptr<scope_srv>> (*)(scope_req&)>);
static_assert(
    !can_construct_registry<scope_srv, std::unique_ptr<scope_srv> (*)(int&)>);
static_assert(!can_construct_registry<
              scope_srv,
              std::unique_ptr<scope_srv> (*)(scope_srv)>);
static_assert(!can_construct_registry<scope_srv, int (*)()>);
static_assert(can_construct_registry<
              scope_req,
              std::unique_ptr<scope_req> (*)(scope_srv&, scope_req&)>);
static_assert(can_construct_registry<
              scope_req,
              future<std::unique_ptr<scope_req>> (*)(scope_srv&)>);

TEST(ContextRegistryTest, DefaultConstructibleRegistrationAndCtorBinding) {
  struct dep_ctx : server_context<> {
    int number = 88;
  };

  struct target_ctx : server_context<dependencies<dep_ctx>> {
    target_ctx() : seen_in_ctor(get<dep_ctx>().number) {}
    int read_after_bind() const { return get<dep_ctx>().number; }
    int seen_in_ctor = 0;
  };

  context_registry<dep_ctx> dep_reg;
  context_registry<target_ctx> target_reg;

  std::optional<context_internal::context_descriptor> desc =
      context_internal::find_context_descriptor(
          std::type_index(typeid(target_ctx)));
  ASSERT_TRUE(desc.has_value());
  EXPECT_EQ(desc->scope, context_scope::SERVER);
  ASSERT_EQ(desc->dependencies.size(), 1U);
  EXPECT_EQ(desc->dependencies[0].type, std::type_index(typeid(dep_ctx)));

  dep_ctx dep;
  context_internal::dependency_map deps;
  deps.emplace(std::type_index(typeid(dep_ctx)), &dep);

  co::inline_scheduler sched;
  context_internal::erased_context_ptr raw =
      co::sync_wait(desc->factory(deps), sched);
  ASSERT_NE(raw.get(), nullptr);

  desc->bind_dependencies_fn(raw.get(), deps);
  target_ctx* typed = static_cast<target_ctx*>(raw.get());
  EXPECT_EQ(typed->seen_in_ctor, 88);
  dep.number = 99;
  EXPECT_EQ(typed->read_after_bind(), 99);
}

TEST(ContextRegistryTest, DefaultContextFactoryWithInterfaceAndImpl) {
  struct dep_srv : server_context<> {
    std::string label = "iface_dep";
  };

  struct iface_ctx : server_context<dependencies<dep_srv>> {
    virtual std::string describe() const = 0;
  };

  struct impl_ctx : iface_ctx {
    impl_ctx() : ctor_label(get<dep_srv>().label) {}
    std::string describe() const override {
      return ctor_label + ":" + get<dep_srv>().label;
    }
    std::string ctor_label;
  };

  context_registry<iface_ctx> reg(
      default_context_factory<iface_ctx, impl_ctx>{});

  std::optional<context_internal::context_descriptor> desc =
      context_internal::find_context_descriptor(
          std::type_index(typeid(iface_ctx)));
  ASSERT_TRUE(desc.has_value());
  ASSERT_EQ(desc->dependencies.size(), 1U);
  EXPECT_EQ(desc->dependencies[0].type, std::type_index(typeid(dep_srv)));

  dep_srv dep;
  context_internal::dependency_map deps;
  deps.emplace(std::type_index(typeid(dep_srv)), &dep);

  co::inline_scheduler sched;
  context_internal::erased_context_ptr raw =
      co::sync_wait(desc->factory(deps), sched);
  desc->bind_dependencies_fn(raw.get(), deps);

  iface_ctx* iface = static_cast<iface_ctx*>(raw.get());
  dep.label = "updated";
  EXPECT_EQ(iface->describe(), "iface_dep:updated");
}

struct fn_ptr_dep : server_context<> {
  int factor = 3;
};

struct fn_ptr_target : server_context<dependencies<fn_ptr_dep>> {
  explicit fn_ptr_target(int v) : product(v) {}
  int product = 0;
};

std::unique_ptr<fn_ptr_target> make_fn_ptr_target(fn_ptr_dep& dep) {
  return std::make_unique<fn_ptr_target>(dep.factor * 7);
}

TEST(ContextRegistryTest, SyncFactoryLambdaFunctionPointerAndFunctor) {
  // 1. Function pointer form.
  context_registry<fn_ptr_target> fn_ptr_reg(&make_fn_ptr_target);
  std::optional<context_internal::context_descriptor> fn_desc =
      context_internal::find_context_descriptor(
          std::type_index(typeid(fn_ptr_target)));
  ASSERT_TRUE(fn_desc.has_value());
  ASSERT_EQ(fn_desc->dependencies.size(), 1U);
  EXPECT_EQ(fn_desc->dependencies[0].type, std::type_index(typeid(fn_ptr_dep)));

  fn_ptr_dep dep;
  context_internal::dependency_map deps;
  deps.emplace(std::type_index(typeid(fn_ptr_dep)), &dep);

  co::inline_scheduler sched;
  context_internal::erased_context_ptr fn_raw =
      co::sync_wait(fn_desc->factory(deps), sched);
  EXPECT_EQ(static_cast<fn_ptr_target*>(fn_raw.get())->product, 21);

  // 2. Lambda form.
  struct lambda_target : request_context<> {
    explicit lambda_target(int x) : value(x) {}
    int value = 0;
  };

  context_registry<lambda_target> lambda_reg(
      [](fn_ptr_dep& d) -> std::unique_ptr<lambda_target> {
        return std::make_unique<lambda_target>(d.factor + 10);
      });
  std::optional<context_internal::context_descriptor> lambda_desc =
      context_internal::find_context_descriptor(
          std::type_index(typeid(lambda_target)));
  ASSERT_TRUE(lambda_desc.has_value());
  EXPECT_EQ(lambda_desc->scope, context_scope::REQUEST);
  context_internal::erased_context_ptr lambda_raw =
      co::sync_wait(lambda_desc->factory(deps), sched);
  EXPECT_EQ(static_cast<lambda_target*>(lambda_raw.get())->value, 13);

  // 3. Functor form.
  struct functor_target : server_context<> {
    explicit functor_target(int x) : value(x) {}
    int value = 0;
  };
  struct target_functor {
    int offset = 100;
    std::unique_ptr<functor_target> operator()(fn_ptr_dep& d) const {
      return std::make_unique<functor_target>(offset + d.factor);
    }
  };

  context_registry<functor_target> functor_reg(target_functor{});
  std::optional<context_internal::context_descriptor> functor_desc =
      context_internal::find_context_descriptor(
          std::type_index(typeid(functor_target)));
  ASSERT_TRUE(functor_desc.has_value());
  context_internal::erased_context_ptr functor_raw =
      co::sync_wait(functor_desc->factory(deps), sched);
  EXPECT_EQ(static_cast<functor_target*>(functor_raw.get())->value, 103);
}

TEST(ContextRegistryTest, AsyncFactoryRegistration) {
  struct async_dep : server_context<> {
    int seed = 50;
  };

  struct async_target : request_context<> {
    explicit async_target(int v) : value(v) {}
    int value = 0;
  };

  context_registry<async_target> reg(
      [](async_dep& dep) -> future<std::unique_ptr<async_target>> {
        co_await co::yield();
        co_return std::make_unique<async_target>(dep.seed + 5);
      });

  std::optional<context_internal::context_descriptor> desc =
      context_internal::find_context_descriptor(
          std::type_index(typeid(async_target)));
  ASSERT_TRUE(desc.has_value());
  EXPECT_EQ(desc->scope, context_scope::REQUEST);
  ASSERT_EQ(desc->dependencies.size(), 1U);
  EXPECT_EQ(desc->dependencies[0].type, std::type_index(typeid(async_dep)));

  async_dep dep;
  context_internal::dependency_map deps;
  deps.emplace(std::type_index(typeid(async_dep)), &dep);

  co::inline_scheduler sched;
  context_internal::erased_context_ptr raw =
      co::sync_wait(desc->factory(deps), sched);
  EXPECT_EQ(static_cast<async_target*>(raw.get())->value, 55);
}

TEST(ContextRegistryTest, MultipleInheritancePointerSafety) {
  static int destroyed_count = 0;
  destroyed_count = 0;

  struct dep_ctx : server_context<> {
    int val = 314;
  };

  struct non_context_base {
    virtual ~non_context_base() = default;
    int first_field = 111;
    virtual int first_val() const { return first_field; }
  };

  struct multi_iface : non_context_base, server_context<dependencies<dep_ctx>> {
    virtual int read_dep() const = 0;
  };

  struct second_base {
    virtual ~second_base() = default;
    int second_field = 222;
  };

  struct multi_impl : second_base, multi_iface {
    multi_impl() : ctor_dep(get<dep_ctx>().val) {}
    ~multi_impl() override { ++destroyed_count; }
    int read_dep() const override { return get<dep_ctx>().val + ctor_dep; }
    int ctor_dep = 0;
  };

  context_registry<multi_iface> reg(
      default_context_factory<multi_iface, multi_impl>{});
  std::optional<context_internal::context_descriptor> desc =
      context_internal::find_context_descriptor(
          std::type_index(typeid(multi_iface)));
  ASSERT_TRUE(desc.has_value());

  dep_ctx dep;
  context_internal::dependency_map deps;
  deps.emplace(std::type_index(typeid(dep_ctx)), &dep);

  co::inline_scheduler sched;
  {
    context_internal::erased_context_ptr raw =
        co::sync_wait(desc->factory(deps), sched);
    desc->bind_dependencies_fn(raw.get(), deps);

    multi_iface* iface = static_cast<multi_iface*>(raw.get());
    EXPECT_EQ(iface->first_val(), 111);
    EXPECT_EQ(iface->read_dep(), 628);
  }
  EXPECT_EQ(destroyed_count, 1);
}

TEST(ContextRegistryTest, DuplicateRegistrationThrows) {
  struct dup_ctx : server_context<> {};

  context_registry<dup_ctx> first;
  EXPECT_THROW((context_registry<dup_ctx>()), std::runtime_error);
}

TEST(ContextRegistryTest, DefaultRegistryUsedWhenNoUserOverrideExists) {
  struct opt_ctx : server_context<> {
    virtual int tag() const = 0;
  };
  struct fallback_impl : opt_ctx {
    int tag() const override { return 1; }
  };

  context_internal::default_context_registry<opt_ctx> fallback_reg(
      default_context_factory<opt_ctx, fallback_impl>{});

  std::optional<context_internal::context_descriptor> desc =
      context_internal::find_context_descriptor(
          std::type_index(typeid(opt_ctx)));
  ASSERT_TRUE(desc.has_value());
  EXPECT_TRUE(desc->is_default);

  co::inline_scheduler sched;
  context_internal::erased_context_ptr raw =
      co::sync_wait(desc->factory({}), sched);
  EXPECT_EQ(static_cast<opt_ctx*>(raw.get())->tag(), 1);
}

TEST(ContextRegistryTest, NonDefaultOverridesPriorDefaultRegistration) {
  struct opt_ctx : server_context<> {
    virtual int tag() const = 0;
  };
  struct fallback_impl : opt_ctx {
    int tag() const override { return 1; }
  };
  struct custom_impl : opt_ctx {
    int tag() const override { return 2; }
  };

  context_internal::default_context_registry<opt_ctx> fallback_reg(
      default_context_factory<opt_ctx, fallback_impl>{});
  context_registry<opt_ctx> custom_reg(
      default_context_factory<opt_ctx, custom_impl>{});

  std::optional<context_internal::context_descriptor> desc =
      context_internal::find_context_descriptor(
          std::type_index(typeid(opt_ctx)));
  ASSERT_TRUE(desc.has_value());
  EXPECT_FALSE(desc->is_default);

  co::inline_scheduler sched;
  context_internal::erased_context_ptr raw =
      co::sync_wait(desc->factory({}), sched);
  EXPECT_EQ(static_cast<opt_ctx*>(raw.get())->tag(), 2);

  EXPECT_THROW(
      (context_registry<opt_ctx>(
          default_context_factory<opt_ctx, custom_impl>{})),
      std::runtime_error);
}

TEST(ContextRegistryTest, DefaultAfterNonDefaultPreservesNonDefault) {
  struct opt_ctx : server_context<> {
    virtual int tag() const = 0;
  };
  struct custom_impl : opt_ctx {
    int tag() const override { return 42; }
  };
  struct fallback_impl : opt_ctx {
    int tag() const override { return 99; }
  };

  context_registry<opt_ctx> custom_reg(
      default_context_factory<opt_ctx, custom_impl>{});
  context_internal::default_context_registry<opt_ctx> fallback_reg(
      default_context_factory<opt_ctx, fallback_impl>{});

  std::optional<context_internal::context_descriptor> desc =
      context_internal::find_context_descriptor(
          std::type_index(typeid(opt_ctx)));
  ASSERT_TRUE(desc.has_value());
  EXPECT_FALSE(desc->is_default);

  co::inline_scheduler sched;
  context_internal::erased_context_ptr raw =
      co::sync_wait(desc->factory({}), sched);
  EXPECT_EQ(static_cast<opt_ctx*>(raw.get())->tag(), 42);
}

} // namespace
} // namespace woof
