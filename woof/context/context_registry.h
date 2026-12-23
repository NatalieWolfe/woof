#pragma once

#include <concepts>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <typeindex>
#include <unordered_set>
#include <utility>
#include <vector>

#include "woof/co/future.h"
#include "woof/context/context.h"
#include "woof/context/dependencies.h"

namespace woof {

/**
 * @brief Lifetime scope of a context in the dependency graph.
 */
enum class context_scope {
  SERVER = 0,
  REQUEST = 1,
};

/**
 * @brief Returns the compile-time context_scope for context type T.
 */
template <is_context T>
[[nodiscard]] consteval context_scope context_scope_of() noexcept {
  return is_server_context<T> ? context_scope::SERVER : context_scope::REQUEST;
}

/**
 * @brief Type-erased descriptor for a context dependency edge.
 */
struct context_dependency {
  std::type_index type = std::type_index(typeid(void));
  context_scope scope = context_scope::SERVER;
  std::string_view type_name;
};

/**
 * @brief Constructs a context_dependency descriptor for context type T.
 */
template <is_context T>
[[nodiscard]] context_dependency make_context_dependency() noexcept {
  return context_dependency{
      .type = std::type_index(typeid(T)),
      .scope = context_scope_of<T>(),
      .type_name = typeid(T).name(),
  };
}

namespace context_internal {

using erased_context_ptr = std::unique_ptr<void, void (*)(void*)>;
using context_factory_fn =
    std::function<future<erased_context_ptr>(dependency_map)>;

template <is_context T>
[[nodiscard]] erased_context_ptr make_erased_context_ptr(T* ptr) noexcept {
  return erased_context_ptr(
      static_cast<void*>(ptr), +[](void* raw) { delete static_cast<T*>(raw); });
}

/**
 * @brief Immutable factory and dependency metadata for a registered context.
 */
struct context_descriptor {
  std::type_index type = std::type_index(typeid(void));
  std::string_view type_name;
  context_scope scope = context_scope::SERVER;
  std::vector<context_dependency> dependencies;
  context_factory_fn factory;
  void (*bind_dependencies_fn)(void* instance, dependency_map deps) = nullptr;
  bool is_default = false;
};

// Registers a context descriptor; throws std::runtime_error on non-default
// duplicates while allowing non-default registrations to override defaults.
void register_context_descriptor(
    context_descriptor descriptor, bool is_default = false);

// Looks up a registered descriptor by type_index.
[[nodiscard]] std::optional<context_descriptor>
find_context_descriptor(std::type_index type);

// Returns true if a descriptor is registered for type.
[[nodiscard]] bool has_context_descriptor(std::type_index type);

// Returns a human-readable (demangled when supported) type name.
[[nodiscard]] std::string readable_type_name(std::type_index type);

template <is_context T>
void bind_context_dependencies(void* instance, dependency_map deps) {
  T* typed = static_cast<T*>(instance);
  if constexpr (is_server_context<T>) {
    context_access::set_dependencies(
        static_cast<server_context_base&>(*typed), std::move(deps));
  } else {
    context_access::set_dependencies(
        static_cast<request_context_base&>(*typed), std::move(deps));
  }
}

template <typename Deps>
struct _dependency_collector;

template <typename... Ts>
struct _dependency_collector<dependencies<Ts...>> {
  static std::vector<context_dependency> collect() {
    std::vector<context_dependency> result;
    if constexpr (sizeof...(Ts) > 0) {
      result.reserve(sizeof...(Ts));
      std::unordered_set<std::type_index> seen;
      auto add_dep = [&]<typename Dep>() {
        std::type_index idx(typeid(Dep));
        if (seen.insert(idx).second) {
          result.push_back(make_context_dependency<Dep>());
        }
      };
      (add_dep.template operator()<Ts>(), ...);
    }
    return result;
  }
};

template <typename T, typename ImplT>
concept _has_valid_default_deps =
    requires { typename ImplT::dependencies_type; } &&
    ((is_server_context<T> &&
      is_valid_server_dependencies_v<typename ImplT::dependencies_type>) ||
     (is_request_context<T> &&
      is_valid_request_dependencies_v<typename ImplT::dependencies_type>));

template <typename Fn>
struct _callable_traits {
  static constexpr bool IS_VALID = false;
};

template <typename R, typename... Args>
struct _callable_traits<R (*)(Args...)> {
  static constexpr bool IS_VALID = true;
  using return_type = R;
  using args_tuple = std::tuple<Args...>;
};

template <typename R, typename... Args>
struct _callable_traits<R (*)(Args...) noexcept> {
  static constexpr bool IS_VALID = true;
  using return_type = R;
  using args_tuple = std::tuple<Args...>;
};

template <typename R, typename... Args>
struct _callable_traits<R(Args...)> {
  static constexpr bool IS_VALID = true;
  using return_type = R;
  using args_tuple = std::tuple<Args...>;
};

template <typename R, typename... Args>
struct _callable_traits<R(Args...) noexcept> {
  static constexpr bool IS_VALID = true;
  using return_type = R;
  using args_tuple = std::tuple<Args...>;
};

template <typename C, typename R, typename... Args>
struct _callable_traits<R (C::*)(Args...) const> {
  static constexpr bool IS_VALID = true;
  using return_type = R;
  using args_tuple = std::tuple<Args...>;
};

template <typename C, typename R, typename... Args>
struct _callable_traits<R (C::*)(Args...) const noexcept> {
  static constexpr bool IS_VALID = true;
  using return_type = R;
  using args_tuple = std::tuple<Args...>;
};

template <typename C, typename R, typename... Args>
struct _callable_traits<R (C::*)(Args...)> {
  static constexpr bool IS_VALID = true;
  using return_type = R;
  using args_tuple = std::tuple<Args...>;
};

template <typename C, typename R, typename... Args>
struct _callable_traits<R (C::*)(Args...) noexcept> {
  static constexpr bool IS_VALID = true;
  using return_type = R;
  using args_tuple = std::tuple<Args...>;
};

template <typename Fn>
  requires requires { &Fn::operator(); }
struct _callable_traits<Fn> : _callable_traits<decltype(&Fn::operator())> {};

template <typename Arg>
struct _is_valid_factory_param : std::false_type {};

template <typename Arg>
  requires std::is_lvalue_reference_v<Arg> &&
    is_context<std::remove_const_t<std::remove_reference_t<Arg>>>
struct _is_valid_factory_param<Arg> : std::true_type {};

template <typename T, typename Tuple>
struct _are_valid_factory_params : std::false_type {};

template <typename T, typename... Args>
  requires(_is_valid_factory_param<Args>::value && ...) &&
    (is_request_context<T> ||
     (is_server_context<T> &&
      (is_server_context<std::remove_const_t<std::remove_reference_t<Args>>> &&
       ...)))
struct _are_valid_factory_params<T, std::tuple<Args...>> : std::true_type {};

template <typename T, typename R>
struct _is_sync_factory_return :
    std::bool_constant<std::convertible_to<R, std::unique_ptr<T>>> {};

template <typename T, typename R>
struct _is_async_factory_return : std::false_type {};

template <typename T, typename U>
  requires std::convertible_to<std::unique_ptr<U>, std::unique_ptr<T>>
struct _is_async_factory_return<T, future<std::unique_ptr<U>>> :
    std::true_type {};

template <typename T, typename Fn>
concept is_context_factory_for =
    _callable_traits<std::decay_t<Fn>>::IS_VALID &&
    _are_valid_factory_params<
        T,
        typename _callable_traits<std::decay_t<Fn>>::args_tuple>::value &&
    (_is_sync_factory_return<
         T,
         typename _callable_traits<std::decay_t<Fn>>::return_type>::value ||
     _is_async_factory_return<
         T,
         typename _callable_traits<std::decay_t<Fn>>::return_type>::value);

template <typename Arg>
decltype(auto) _extract_dependency_ref(const dependency_map& deps) {
  using dep_t = std::remove_const_t<std::remove_reference_t<Arg>>;
  auto itr = deps.find(std::type_index(typeid(dep_t)));
  if (itr == deps.end() || itr->second == nullptr) {
    throw std::runtime_error(
        "Missing dependency during factory invocation: " +
        readable_type_name(std::type_index(typeid(dep_t))));
  }
  return *static_cast<dep_t*>(itr->second);
}

template <typename... Args>
std::vector<context_dependency>
_collect_factory_dependencies(std::tuple<Args...>*) {
  std::vector<context_dependency> result;
  if constexpr (sizeof...(Args) > 0) {
    result.reserve(sizeof...(Args));
    std::unordered_set<std::type_index> seen;
    auto add_arg = [&]<typename Arg>() {
      using dep_t = std::remove_const_t<std::remove_reference_t<Arg>>;
      std::type_index idx(typeid(dep_t));
      if (seen.insert(idx).second) {
        result.push_back(make_context_dependency<dep_t>());
      }
    };
    (add_arg.template operator()<Args>(), ...);
  }
  return result;
}

template <typename T, typename Fn, typename... Args>
context_factory_fn _wrap_factory_impl(
    std::shared_ptr<std::decay_t<Fn>> shared_fn, std::tuple<Args...>*) {
  using return_t = typename _callable_traits<std::decay_t<Fn>>::return_type;
  constexpr bool IS_ASYNC = _is_async_factory_return<T, return_t>::value;

  return [shared_fn = std::move(shared_fn)](
             dependency_map deps) -> future<erased_context_ptr> {
    std::unique_ptr<T> created;
    if constexpr (IS_ASYNC) {
      created = co_await (*shared_fn)(_extract_dependency_ref<Args>(deps)...);
    } else {
      created = (*shared_fn)(_extract_dependency_ref<Args>(deps)...);
    }
    if (!created) {
      throw std::runtime_error(
          "Context factory returned nullptr for: " +
          readable_type_name(std::type_index(typeid(T))));
    }
    co_return make_erased_context_ptr<T>(created.release());
  };
}

template <is_context T, typename Fn>
  requires is_context_factory_for<T, Fn>
[[nodiscard]] context_descriptor make_descriptor_from_factory(Fn&& fn) {
  using decay_fn = std::decay_t<Fn>;
  using args_tuple = typename _callable_traits<decay_fn>::args_tuple;
  auto shared_fn = std::make_shared<decay_fn>(std::forward<Fn>(fn));

  context_descriptor descriptor;
  descriptor.type = std::type_index(typeid(T));
  descriptor.type_name = typeid(T).name();
  descriptor.scope = context_scope_of<T>();
  descriptor.dependencies =
      _collect_factory_dependencies(static_cast<args_tuple*>(nullptr));
  descriptor.factory = _wrap_factory_impl<T, Fn>(
      std::move(shared_fn), static_cast<args_tuple*>(nullptr));
  descriptor.bind_dependencies_fn = &bind_context_dependencies<T>;
  return descriptor;
}

} // namespace context_internal

/**
 * @brief Default factory instantiating ImplT for registered context type T.
 *
 * Installs RAII thread-local dependency bindings during ImplT construction so
 * protected get<Dep>() calls succeed inside ImplT's constructor.
 *
 * @tparam T     Registered context interface or concrete type.
 * @tparam ImplT Concrete default-initializable subtype of T.
 */
template <typename T, typename ImplT = T>
  requires is_context<T> && std::derived_from<ImplT, T> &&
    std::default_initializable<ImplT> &&
    context_internal::_has_valid_default_deps<T, ImplT>
struct default_context_factory {
  using context_type = T;
  using impl_type = ImplT;
  using dependencies_type = typename ImplT::dependencies_type;

  /**
   * @brief Constructs an ImplT instance with constructor-time dep bindings.
   *
   * @param deps Map of exact dependency pointers keyed by std::type_index.
   *
   * @return Owning unique_ptr<T> to the newly constructed ImplT.
   */
  [[nodiscard]] std::unique_ptr<T>
  operator()(const context_internal::dependency_map& deps = {}) const {
    context_internal::scoped_thread_bindings guard(deps);
    return std::make_unique<ImplT>();
  }

  /**
   * @brief Constructs an ImplT instance returning type-erased exact T*.
   *
   * @param deps Map of exact dependency pointers keyed by std::type_index.
   *
   * @return Type-erased pointer whose deleter deletes via static_cast<T*>.
   */
  [[nodiscard]] context_internal::erased_context_ptr
  create_erased(const context_internal::dependency_map& deps = {}) const {
    std::unique_ptr<T> instance = (*this)(deps);
    return context_internal::make_erased_context_ptr<T>(instance.release());
  }
};

namespace context_internal {

template <typename T>
struct _is_default_context_factory : std::false_type {};

template <typename T, typename ImplT>
struct _is_default_context_factory<default_context_factory<T, ImplT>> :
    std::true_type {};

template <typename T>
inline constexpr bool _is_default_context_factory_v =
    _is_default_context_factory<T>::value;

template <is_context T, typename ImplT>
[[nodiscard]] context_descriptor
make_descriptor_from_default(default_context_factory<T, ImplT> factory) {
  using deps_t = typename ImplT::dependencies_type;
  context_descriptor descriptor;
  descriptor.type = std::type_index(typeid(T));
  descriptor.type_name = typeid(T).name();
  descriptor.scope = context_scope_of<T>();
  descriptor.dependencies = _dependency_collector<deps_t>::collect();
  descriptor.factory =
      [factory](dependency_map deps) -> future<erased_context_ptr> {
    co_return factory.create_erased(deps);
  };
  descriptor.bind_dependencies_fn = &bind_context_dependencies<T>;
  return descriptor;
}

/**
 * @brief Registers a replaceable fallback descriptor for framework contexts.
 *
 * Any non-default woof::context_registry<T> overrides this descriptor
 * regardless of static initialization order.
 */
template <is_context T>
class default_context_registry {
public:
  default_context_registry()
    requires std::default_initializable<T> && _has_valid_default_deps<T, T>
      : default_context_registry(default_context_factory<T, T>{}) {}

  template <typename ImplT>
    requires std::derived_from<ImplT, T> && std::default_initializable<ImplT> &&
      _has_valid_default_deps<T, ImplT>
  explicit default_context_registry(default_context_factory<T, ImplT> factory) {
    register_context_descriptor(
        make_descriptor_from_default(factory), /*is_default=*/true);
  }

  template <typename Fn>
    requires(!_is_default_context_factory_v<std::decay_t<Fn>>) &&
      is_context_factory_for<T, Fn>
  explicit default_context_registry(Fn&& fn) {
    register_context_descriptor(
        make_descriptor_from_factory<T>(std::forward<Fn>(fn)),
        /*is_default=*/true);
  }

  default_context_registry(const default_context_registry&) = delete;
  default_context_registry& operator=(const default_context_registry&) = delete;
  default_context_registry(default_context_registry&&) = delete;
  default_context_registry& operator=(default_context_registry&&) = delete;
};

} // namespace context_internal

/**
 * @brief Static registration helper for context factory descriptors.
 *
 * Typically instantiated as a static or namespace-scope object in an
 * alwayslink cc_library. Registers an immutable factory descriptor into the
 * global descriptor table and fails fast on duplicate registrations for T.
 *
 * Thread safety: Global descriptor registration and lookup are internally
 * synchronized.
 *
 * @tparam T Context type (must satisfy woof::is_context).
 */
template <is_context T>
class context_registry {
public:
  /**
   * @brief Registers T using default_context_factory<T, T>.
   *
   * @throws std::runtime_error If T is already registered.
   */
  context_registry()
    requires std::default_initializable<T> &&
      context_internal::_has_valid_default_deps<T, T>
      : context_registry(default_context_factory<T, T>{}) {}

  /**
   * @brief Registers T using default_context_factory<T, ImplT>.
   *
   * @throws std::runtime_error If T is already registered.
   */
  template <typename ImplT>
    requires std::derived_from<ImplT, T> && std::default_initializable<ImplT> &&
      context_internal::_has_valid_default_deps<T, ImplT>
  explicit context_registry(default_context_factory<T, ImplT> factory) {
    context_internal::register_context_descriptor(
        context_internal::make_descriptor_from_default(factory));
  }

  /**
   * @brief Registers T using a sync or async factory callable.
   *
   * The callable must return std::unique_ptr<T> or
   * woof::future<std::unique_ptr<T>> and accept context dependency lvalue
   * references compatible with T's scope.
   *
   * @throws std::runtime_error If T is already registered.
   */
  template <typename Fn>
    requires(!context_internal::_is_default_context_factory_v<
                std::decay_t<Fn>>) &&
      context_internal::is_context_factory_for<T, Fn>
  explicit context_registry(Fn&& fn) {
    context_internal::register_context_descriptor(
        context_internal::make_descriptor_from_factory<T>(
            std::forward<Fn>(fn)));
  }

  context_registry(const context_registry&) = delete;
  context_registry& operator=(const context_registry&) = delete;
  context_registry(context_registry&&) = delete;
  context_registry& operator=(context_registry&&) = delete;
};

} // namespace woof
