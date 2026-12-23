#pragma once

#include <concepts>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <typeindex>
#include <unordered_map>
#include <utility>

#include "woof/context/dependencies.h"

namespace woof {

class server_context_base;
class request_context_base;

namespace context_internal {

using dependency_map = std::unordered_map<std::type_index, void*>;

// Returns the thread-local active dependency map used during construction.
inline const dependency_map*& active_thread_bindings() noexcept {
  thread_local const dependency_map* bindings = nullptr;
  return bindings;
}

/**
 * @brief RAII guard installing thread-local dependency bindings for a ctor.
 */
class scoped_thread_bindings {
public:
  explicit scoped_thread_bindings(const dependency_map& bindings) noexcept
      : _previous(active_thread_bindings()) {
    active_thread_bindings() = &bindings;
  }

  ~scoped_thread_bindings() noexcept { active_thread_bindings() = _previous; }

  scoped_thread_bindings(const scoped_thread_bindings&) = delete;
  scoped_thread_bindings& operator=(const scoped_thread_bindings&) = delete;
  scoped_thread_bindings(scoped_thread_bindings&&) = delete;
  scoped_thread_bindings& operator=(scoped_thread_bindings&&) = delete;

private:
  const dependency_map* _previous = nullptr;
};

struct context_access;

} // namespace context_internal

/**
 * @brief Non-template base class for all server-scoped contexts.
 *
 * Server contexts are initialized once at server startup and outlive individual
 * requests.
 */
class server_context_base {
public:
  server_context_base() = default;
  virtual ~server_context_base() = default;

  server_context_base(const server_context_base&) = delete;
  server_context_base& operator=(const server_context_base&) = delete;

protected:
  // Looks up a bound dependency pointer on the instance or active ctor scope.
  [[nodiscard]] void* _lookup_dependency(std::type_index type) const {
    auto itr = _dependencies.find(type);
    if (itr != _dependencies.end()) { return itr->second; }

    const context_internal::dependency_map* thread_bindings =
        context_internal::active_thread_bindings();
    if (thread_bindings != nullptr) {
      auto thread_itr = thread_bindings->find(type);
      if (thread_itr != thread_bindings->end()) { return thread_itr->second; }
    }

    throw std::runtime_error(
        std::string("Dependency not bound in server_context: ") + type.name());
  }

private:
  friend struct context_internal::context_access;

  context_internal::dependency_map _dependencies;
};

/**
 * @brief Non-template base class for all per-request contexts.
 *
 * Request contexts are created for each RPC invocation and destroyed before the
 * RPC response finishes.
 */
class request_context_base {
public:
  request_context_base() = default;
  virtual ~request_context_base() = default;

  request_context_base(const request_context_base&) = delete;
  request_context_base& operator=(const request_context_base&) = delete;

protected:
  // Looks up a bound dependency pointer on the instance or active ctor scope.
  [[nodiscard]] void* _lookup_dependency(std::type_index type) const {
    auto itr = _dependencies.find(type);
    if (itr != _dependencies.end()) { return itr->second; }

    const context_internal::dependency_map* thread_bindings =
        context_internal::active_thread_bindings();
    if (thread_bindings != nullptr) {
      auto thread_itr = thread_bindings->find(type);
      if (thread_itr != thread_bindings->end()) { return thread_itr->second; }
    }

    throw std::runtime_error(
        std::string("Dependency not bound in request_context: ") + type.name());
  }

private:
  friend struct context_internal::context_access;

  context_internal::dependency_map _dependencies;
};

namespace context_internal {

struct context_access {
  static void
  set_dependencies(server_context_base& ctx, dependency_map deps) noexcept {
    ctx._dependencies = std::move(deps);
  }

  static void
  set_dependencies(request_context_base& ctx, dependency_map deps) noexcept {
    ctx._dependencies = std::move(deps);
  }
};

} // namespace context_internal

/**
 * @brief Concept satisfied by valid server-scoped context types.
 *
 * Rejects cv-qualified types, raw base classes, and dual-inheritance types that
 * also derive from request_context_base.
 */
template <typename T>
concept is_server_context = std::same_as<T, std::remove_cv_t<T>> &&
    !std::same_as<T, server_context_base> &&
    std::derived_from<T, server_context_base> &&
    !std::derived_from<T, request_context_base>;

/**
 * @brief Concept satisfied by valid request-scoped context types.
 *
 * Rejects cv-qualified types, raw base classes, and dual-inheritance types that
 * also derive from server_context_base.
 */
template <typename T>
concept is_request_context = std::same_as<T, std::remove_cv_t<T>> &&
    !std::same_as<T, request_context_base> &&
    std::derived_from<T, request_context_base> &&
    !std::derived_from<T, server_context_base>;

/**
 * @brief Concept satisfied by any valid server or request context type.
 */
template <typename T>
concept is_context = is_server_context<T> || is_request_context<T>;

namespace context_internal {

template <typename Deps>
struct is_valid_server_dependencies : std::false_type {};

template <typename... Ts>
  requires(is_server_context<Ts> && ...)
struct is_valid_server_dependencies<dependencies<Ts...>> : std::true_type {};

template <typename Deps>
inline constexpr bool is_valid_server_dependencies_v =
    is_valid_server_dependencies<Deps>::value;

template <typename Deps>
struct is_valid_request_dependencies : std::false_type {};

template <typename... Ts>
  requires(is_context<Ts> && ...)
struct is_valid_request_dependencies<dependencies<Ts...>> : std::true_type {};

template <typename Deps>
inline constexpr bool is_valid_request_dependencies_v =
    is_valid_request_dependencies<Deps>::value;

} // namespace context_internal

/**
 * @brief Base class template for server-scoped contexts with typed deps.
 *
 * Enforces at compile time that all declared dependencies are server contexts.
 *
 * @tparam Deps woof::dependencies<...> listing required server_context types.
 */
template <typename Deps = dependencies<>>
  requires context_internal::is_valid_server_dependencies_v<Deps>
class server_context : public server_context_base {
public:
  using dependencies_type = Deps;

protected:
  /**
   * @brief Retrieves a reference to a declared server_context dependency.
   *
   * Works both inside the subclass constructor (via thread-local binding) and
   * after initialization by context_container.
   *
   * @tparam T Dependency type present in Deps.
   */
  template <typename T>
    requires contains_type_v<T, Deps>
  [[nodiscard]] T& get() const {
    return *static_cast<T*>(_lookup_dependency(std::type_index(typeid(T))));
  }
};

/**
 * @brief Base class template for request-scoped contexts with typed deps.
 *
 * Enforces at compile time that all declared dependencies are valid contexts
 * (either server_context or request_context).
 *
 * @tparam Deps woof::dependencies<...> listing required context types.
 */
template <typename Deps = dependencies<>>
  requires context_internal::is_valid_request_dependencies_v<Deps>
class request_context : public request_context_base {
public:
  using dependencies_type = Deps;

protected:
  /**
   * @brief Retrieves a reference to a declared context dependency.
   *
   * Works both inside the subclass constructor (via thread-local binding) and
   * after initialization by context_container.
   *
   * @tparam T Dependency type present in Deps.
   */
  template <typename T>
    requires contains_type_v<T, Deps>
  [[nodiscard]] T& get() const {
    return *static_cast<T*>(_lookup_dependency(std::type_index(typeid(T))));
  }
};

} // namespace woof
