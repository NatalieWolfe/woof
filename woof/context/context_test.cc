#include "woof/context/context.h"

#include <memory>
#include <stdexcept>
#include <string>
#include <typeindex>
#include <utility>

#include "woof/context/dependencies.h"
#include "gtest/gtest.h"

namespace woof {
namespace {

struct plain_type {};

class sample_server_a : public server_context<> {
public:
  int value = 10;
};

class sample_server_b : public server_context<dependencies<sample_server_a>> {
public:
  sample_server_b() : ctor_seen_value(get<sample_server_a>().value) {}

  int read_a() const { return get<sample_server_a>().value; }

  template <typename T>
  auto access() const -> decltype(this->template get<T>()) {
    return get<T>();
  }

  int ctor_seen_value = 0;
};

class sample_request_a : public request_context<> {
public:
  std::string tag = "req_a";
};

class sample_request_b :
    public request_context<dependencies<sample_server_a, sample_request_a>> {
public:
  sample_request_b()
      : ctor_server_value(get<sample_server_a>().value),
        ctor_request_tag(get<sample_request_a>().tag) {}

  int read_server() const { return get<sample_server_a>().value; }
  const std::string& read_request() const {
    return get<sample_request_a>().tag;
  }

  template <typename T>
  auto access() const -> decltype(this->template get<T>()) {
    return get<T>();
  }

  int ctor_server_value = 0;
  std::string ctor_request_tag;
};

class dual_context : public server_context<>, public request_context<> {};

class private_server_context : server_context<> {};

struct other_base {
  virtual ~other_base() = default;
  int padding = 99;
};

class multi_inherit_server :
    public other_base,
    public server_context<dependencies<sample_server_a>> {
public:
  int read_a() const { return get<sample_server_a>().value; }
};

template <typename Deps>
concept can_instantiate_server_context =
    requires { typename server_context<Deps>; };

template <typename Deps>
concept can_instantiate_request_context =
    requires { typename request_context<Deps>; };

template <typename Ctx, typename Dep>
concept can_call_get = requires(const Ctx& ctx) { ctx.template access<Dep>(); };

// Dependency trait checks.
static_assert(is_dependencies_v<dependencies<>>);
static_assert(is_dependencies_v<dependencies<sample_server_a>>);
static_assert(!is_dependencies_v<plain_type>);
static_assert(!is_dependencies_v<type_list<sample_server_a>>);

static_assert(contains_type_v<
              sample_server_a,
              dependencies<sample_server_a, sample_server_b>>);
static_assert(
    !contains_type_v<sample_request_a, dependencies<sample_server_a>>);
static_assert(contains_type_v<int, type_list<int, double>>);
static_assert(!contains_type_v<char, type_list<int, double>>);

// Context concept checks.
static_assert(is_server_context<sample_server_a>);
static_assert(is_server_context<sample_server_b>);
static_assert(!is_server_context<sample_request_a>);
static_assert(!is_server_context<server_context_base>);
static_assert(!is_server_context<const sample_server_a>);
static_assert(!is_server_context<dual_context>);
static_assert(!is_server_context<private_server_context>);
static_assert(!is_server_context<plain_type>);

static_assert(is_request_context<sample_request_a>);
static_assert(is_request_context<sample_request_b>);
static_assert(!is_request_context<sample_server_a>);
static_assert(!is_request_context<request_context_base>);
static_assert(!is_request_context<const sample_request_a>);
static_assert(!is_request_context<dual_context>);
static_assert(!is_request_context<plain_type>);

static_assert(is_context<sample_server_a>);
static_assert(is_context<sample_request_a>);
static_assert(!is_context<dual_context>);
static_assert(!is_context<plain_type>);

// Scope validation via requires-expression SFINAE.
static_assert(can_instantiate_server_context<dependencies<>>);
static_assert(can_instantiate_server_context<dependencies<sample_server_a>>);
static_assert(!can_instantiate_server_context<dependencies<sample_request_a>>);
static_assert(!can_instantiate_server_context<
              dependencies<sample_server_a, sample_request_a>>);
static_assert(!can_instantiate_server_context<dependencies<plain_type>>);
static_assert(!can_instantiate_server_context<plain_type>);

static_assert(can_instantiate_request_context<dependencies<>>);
static_assert(can_instantiate_request_context<
              dependencies<sample_server_a, sample_request_a>>);
static_assert(!can_instantiate_request_context<dependencies<plain_type>>);
static_assert(!can_instantiate_request_context<dependencies<dual_context>>);
static_assert(!can_instantiate_request_context<plain_type>);

// Scope-checked get<T>() access checks.
static_assert(can_call_get<sample_server_b, sample_server_a>);
static_assert(!can_call_get<sample_server_b, sample_request_a>);
static_assert(!can_call_get<sample_server_b, plain_type>);
static_assert(can_call_get<sample_request_b, sample_server_a>);
static_assert(can_call_get<sample_request_b, sample_request_a>);
static_assert(!can_call_get<sample_request_b, sample_server_b>);

TEST(ContextBaseTest, ServerContextResolvesConstructorAndInstanceBindings) {
  sample_server_a dep_a;
  dep_a.value = 42;

  context_internal::dependency_map deps;
  deps.emplace(std::type_index(typeid(sample_server_a)), &dep_a);

  std::unique_ptr<sample_server_b> ctx_b;
  {
    context_internal::scoped_thread_bindings guard(deps);
    ctx_b = std::make_unique<sample_server_b>();
  }

  EXPECT_EQ(ctx_b->ctor_seen_value, 42);

  // After construction, thread-local binding is cleared; without instance
  // binding, get<Dep>() fails fast.
  EXPECT_THROW((void)ctx_b->read_a(), std::runtime_error);

  context_internal::context_access::set_dependencies(*ctx_b, deps);
  EXPECT_EQ(ctx_b->read_a(), 42);
  dep_a.value = 77;
  EXPECT_EQ(ctx_b->read_a(), 77);
}

TEST(ContextBaseTest, RequestContextResolvesServerAndRequestBindings) {
  sample_server_a srv_a;
  srv_a.value = 123;
  sample_request_a req_a;
  req_a.tag = "hello";

  context_internal::dependency_map deps;
  deps.emplace(std::type_index(typeid(sample_server_a)), &srv_a);
  deps.emplace(std::type_index(typeid(sample_request_a)), &req_a);

  std::unique_ptr<sample_request_b> req_b;
  {
    context_internal::scoped_thread_bindings guard(deps);
    req_b = std::make_unique<sample_request_b>();
  }

  EXPECT_EQ(req_b->ctor_server_value, 123);
  EXPECT_EQ(req_b->ctor_request_tag, "hello");

  EXPECT_THROW((void)req_b->read_server(), std::runtime_error);

  context_internal::context_access::set_dependencies(*req_b, std::move(deps));
  EXPECT_EQ(req_b->read_server(), 123);
  EXPECT_EQ(req_b->read_request(), "hello");
}

TEST(ContextBaseTest, NestedThreadBindingsRestorePreviousScope) {
  sample_server_a first;
  first.value = 1;
  sample_server_a second;
  second.value = 2;

  context_internal::dependency_map outer_deps;
  outer_deps.emplace(std::type_index(typeid(sample_server_a)), &first);
  context_internal::dependency_map inner_deps;
  inner_deps.emplace(std::type_index(typeid(sample_server_a)), &second);

  {
    context_internal::scoped_thread_bindings outer(outer_deps);
    {
      context_internal::scoped_thread_bindings inner(inner_deps);
      sample_server_b inner_ctx;
      EXPECT_EQ(inner_ctx.ctor_seen_value, 2);
    }
    sample_server_b outer_ctx;
    EXPECT_EQ(outer_ctx.ctor_seen_value, 1);
  }
  EXPECT_EQ(context_internal::active_thread_bindings(), nullptr);
}

TEST(ContextBaseTest, MultipleInheritanceResolvesExactBindings) {
  sample_server_a dep_a;
  dep_a.value = 55;

  context_internal::dependency_map deps;
  deps.emplace(std::type_index(typeid(sample_server_a)), &dep_a);

  multi_inherit_server multi;
  context_internal::context_access::set_dependencies(multi, deps);
  EXPECT_EQ(multi.padding, 99);
  EXPECT_EQ(multi.read_a(), 55);
}

} // namespace
} // namespace woof
