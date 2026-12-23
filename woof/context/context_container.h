#pragma once

#include <memory>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

#include "woof/co/future.h"
#include "woof/co/scheduler.h"
#include "woof/context/context.h"
#include "woof/context/context_registry.h"

namespace woof {

/**
 * @brief Dependency-injected container owning initialized context instances.
 *
 * Validates context dependency graphs, initializes independent DAG branches
 * concurrently on a woof::co::scheduler, resolves type-safe get<T>() lookups,
 * and destroys all owned contexts in strict reverse initialization order.
 *
 * Thread safety: Not internally synchronized across concurrent mutations on the
 * same container instance. Initialization coordinates internal task completion
 * safely across scheduler threads.
 */
class context_container {
public:
  context_container() = default;

  struct _child_tag {};
  context_container(_child_tag, const context_container* parent) noexcept
      : _parent(parent) {}

  /**
   * @brief Destroys all owned context instances in strict reverse init order.
   */
  ~context_container();

  context_container(const context_container&) = delete;
  context_container& operator=(const context_container&) = delete;
  context_container(context_container&&) = delete;
  context_container& operator=(context_container&&) = delete;

  /**
   * @brief Creates a per-request child container linked to this parent.
   *
   * The child reads server_contexts from the parent without mutating it, and
   * child-local overrides and request_contexts remain isolated to the child.
   *
   * Thread safety: Safe to call concurrently from multiple threads once parent
   * initialization has completed.
   */
  [[nodiscard]] std::unique_ptr<context_container> create_child() const;

  /**
   * @brief Injects a pre-built instance for T, shadowing any registered
   * factory.
   *
   * @throws std::invalid_argument If instance is null.
   */
  template <is_context T>
  void override_instance(std::unique_ptr<T> instance) {
    if (!instance) {
      throw std::invalid_argument(
          "override_instance requires a non-null context instance.");
    }
    _store_override_instance(
        std::type_index(typeid(T)),
        context_scope_of<T>(),
        context_internal::make_erased_context_ptr<T>(instance.release()));
  }

  /**
   * @brief Overrides the factory for T using a default_context_factory.
   */
  template <is_context T, typename ImplT>
    requires std::derived_from<ImplT, T> && std::default_initializable<ImplT> &&
      context_internal::_has_valid_default_deps<T, ImplT>
  void override_factory(default_context_factory<T, ImplT> factory) {
    _store_override_factory(
        context_internal::make_descriptor_from_default(factory));
  }

  /**
   * @brief Overrides the factory for T using a sync or async callable.
   */
  template <is_context T, typename Fn>
    requires(!context_internal::_is_default_context_factory_v<
                std::decay_t<Fn>>) &&
      context_internal::is_context_factory_for<T, Fn>
  void override_factory(Fn&& fn) {
    _store_override_factory(
        context_internal::make_descriptor_from_factory<T>(
            std::forward<Fn>(fn)));
  }

  /**
   * @brief Validates the transitive dependency DAG reachable from roots.
   *
   * Verifies every required dependency has an override or context_registry
   * descriptor, enforces server/request scope rules, and detects cycles via
   * DFS.
   *
   * @param roots Root context dependencies to validate.
   *
   * @throws std::runtime_error On missing factory, scope violation, or cycle.
   */
  void validate(std::span<const context_dependency> roots) const;

  /**
   * @brief Validates roots and initializes all reachable server_contexts.
   *
   * Independent DAG branches execute concurrently on sched as soon as their
   * dependencies complete. On any factory exception, waits for all in-flight
   * tasks to settle, destroys partially initialized contexts in reverse order,
   * and rethrows the first exception.
   *
   * @param roots Root context dependencies to satisfy.
   * @param sched Scheduler on which async factories run.
   */
  [[nodiscard]] future<void> init_server_contexts(
      std::span<const context_dependency> roots,
      co::scheduler& sched = co::default_scheduler());

  /**
   * @brief Initializes reachable request_contexts on this child container.
   *
   * Resolves required server_contexts from the parent container (or local
   * overrides) and executes ready request_context factories concurrently on
   * sched. Rolls back partially created request_contexts on failure.
   *
   * @param roots Root context dependencies to satisfy for the request.
   * @param sched Scheduler on which async factories run.
   *
   * @throws std::runtime_error If a required server_context is uninitialized
   *   or a factory fails.
   */
  [[nodiscard]] future<void> init_request_contexts(
      std::span<const context_dependency> roots,
      co::scheduler& sched = co::default_scheduler());

  /**
   * @brief Retrieves a reference to an initialized context of type T.
   *
   * @throws std::runtime_error If T has not been initialized in this container.
   */
  template <typename T>
  [[nodiscard]] T& get() const {
    return *static_cast<T*>(_require_instance(std::type_index(typeid(T))));
  }

private:
  struct _instance_entry {
    context_scope scope = context_scope::SERVER;
    context_internal::erased_context_ptr instance{nullptr, +[](void*) {}};
  };

  // Stores an overridden pre-built instance, maintaining destruction order.
  void _store_override_instance(
      std::type_index type,
      context_scope scope,
      context_internal::erased_context_ptr instance);

  // Stores a container-local factory override descriptor.
  void _store_override_factory(context_internal::context_descriptor desc);

  // Looks up a descriptor in local overrides first, then global registry.
  [[nodiscard]] std::optional<context_internal::context_descriptor>
  _find_descriptor(std::type_index type) const;

  // Looks up an initialized instance entry in this container.
  [[nodiscard]] const _instance_entry*
  _find_instance_entry(std::type_index type) const noexcept;

  // Returns the raw pointer for type or throws std::runtime_error.
  [[nodiscard]] void* _require_instance(std::type_index type) const;

  // Coroutine implementation owning a copied root list across suspension.
  [[nodiscard]] future<void> _init_server_contexts_impl(
      std::vector<context_dependency> roots, co::scheduler& sched);

  // Coroutine implementation initializing request_contexts on a child.
  [[nodiscard]] future<void> _init_request_contexts_impl(
      std::vector<context_dependency> roots, co::scheduler& sched);

  // Shared concurrent DAG runner for a prepared set of nodes.
  [[nodiscard]] future<void> _execute_dag(
      std::vector<context_dependency> roots,
      context_scope target_scope,
      co::scheduler& sched);

  // Destroys owned instances from _destruction_order[start_index..end) in
  // reverse order.
  void _destroy_instances_from(std::size_t start_index) noexcept;

  const context_container* _parent = nullptr;
  std::unordered_map<std::type_index, _instance_entry> _instances;
  std::vector<std::type_index> _destruction_order;
  std::unordered_map<std::type_index, context_internal::context_descriptor>
      _factory_overrides;
};

} // namespace woof
