#pragma once

#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <typeindex>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "woof/co/inline_scheduler.h"
#include "woof/co/scheduler.h"
#include "woof/context/context.h"
#include "woof/context/context_container.h"
#include "woof/context/context_registry.h"
#include "woof/flags/flags.h"
#include "woof/service/call_options.h"
#include "woof/service/handler.h"
#include "woof/service/rpc_metadata.h"
#include "woof/service/rpc_observer.h"

namespace woof::testing {

/**
 * @brief In-process unit test harness for woof services and handlers.
 *
 * Executes handlers directly against a local context_container and
 * co::scheduler (defaulting to an owned co::inline_scheduler) without opening
 * sockets or dragging gRPC headers into user tests. Supports local
 * server/request context overrides, factory overrides, scoped flag overrides,
 * cancellation, metadata, and rpc_observer lifecycle hooks.
 */
class test_server {
public:
  /**
   * @brief Constructs a test_server backed by an owned inline_scheduler.
   */
  test_server();

  /**
   * @brief Constructs a test_server executing handlers on scheduler.
   *
   * @param scheduler Caller-owned scheduler outliving this test_server.
   */
  explicit test_server(co::scheduler& scheduler);

  /**
   * @brief Destroys initialized contexts and restores flag overrides.
   */
  ~test_server();

  test_server(const test_server&) = delete;
  test_server& operator=(const test_server&) = delete;
  test_server(test_server&&) = delete;
  test_server& operator=(test_server&&) = delete;

  /**
   * @brief Attaches a service identified by ServiceTag.
   *
   * @throws std::logic_error If called after start().
   */
  template <is_service_tag ServiceTag>
  void attach_service() {
    std::vector<std::string> methods;
    for (const auto& method : ServiceTag::method_names) {
      methods.emplace_back(std::string_view(method));
    }
    _attach_service_methods(ServiceTag::service_name, std::move(methods));
  }

  /**
   * @brief Attaches a registered service by proto full name.
   *
   * @throws std::invalid_argument If service_name is empty.
   * @throws std::logic_error      If called after start().
   * @throws std::runtime_error    If service_name is not registered.
   */
  void attach_service_by_name(std::string_view service_name);

  /**
   * @brief Injects a pre-built server_context instance before start().
   *
   * @throws std::logic_error If called after start().
   */
  template <is_server_context T>
  void override_server_context(std::unique_ptr<T> instance) {
    _ensure_not_started("override_server_context");
    if (std::type_index(typeid(T)) == std::type_index(typeid(rpc_observer))) {
      _has_observer_override = true;
    }
    _server_contexts.override_instance<T>(std::move(instance));
  }

  /**
   * @brief Queues a pre-built request_context instance for the next call().
   *
   * @throws std::invalid_argument If instance is null.
   */
  template <is_request_context T>
  void override_request_context(std::unique_ptr<T> instance) {
    if (!instance) {
      throw std::invalid_argument(
          "override_request_context requires a non-null instance.");
    }
    const std::type_index type(typeid(T));
    if (!context_internal::has_context_descriptor(type) &&
        !_factory_overridden_types.contains(type)) {
      _server_contexts.override_factory<T>([]() -> std::unique_ptr<T> {
        throw std::runtime_error(
            "One-shot override_request_context instance was already consumed "
            "and no fallback factory is registered.");
      });
    }
    _pending_request_overrides[type] =
        [inst = std::move(instance)](context_container& child) mutable {
          child.override_instance<T>(std::move(inst));
        };
  }

  /**
   * @brief Overrides the factory for context type T using a default factory.
   *
   * @throws std::logic_error If called after start().
   */
  template <is_context T, typename ImplT>
    requires std::derived_from<ImplT, T> && std::default_initializable<ImplT> &&
      context_internal::_has_valid_default_deps<T, ImplT>
  void override_factory(default_context_factory<T, ImplT> factory) {
    _ensure_not_started("override_factory");
    const std::type_index type(typeid(T));
    if (type == std::type_index(typeid(rpc_observer))) {
      _has_observer_override = true;
    }
    _factory_overridden_types.insert(type);
    _server_contexts.override_factory<T, ImplT>(factory);
  }

  /**
   * @brief Overrides the factory for context type T using a sync/async fn.
   *
   * @throws std::logic_error If called after start().
   */
  template <is_context T, typename Fn>
    requires(!context_internal::_is_default_context_factory_v<
                std::decay_t<Fn>>) &&
      context_internal::is_context_factory_for<T, Fn>
  void override_factory(Fn&& fn) {
    _ensure_not_started("override_factory");
    const std::type_index type(typeid(T));
    if (type == std::type_index(typeid(rpc_observer))) {
      _has_observer_override = true;
    }
    _factory_overridden_types.insert(type);
    _server_contexts.override_factory<T>(std::forward<Fn>(fn));
  }

  /**
   * @brief Temporarily overrides a typed flag for the lifetime of test_server.
   */
  template <
      typename T,
      fixed_string Name,
      flags_internal::flag_default<T> Default,
      fixed_string Help>
  void
  override_flag(const flag_registry<T, Name, Default, Help>& flag, T value) {
    _flag_overrides.emplace_back(flag, std::move(value));
  }

  /**
   * @brief Temporarily overrides a flag by name for the lifetime of
   * test_server.
   */
  void override_flag(std::string_view name, std::string_view value);

  /**
   * @brief Validates attached services/DAG and initializes server_contexts.
   *
   * Idempotent: subsequent calls after the first start() are no-ops.
   */
  void start();

  /**
   * @brief Dispatches an in-process unary RPC against the attached handler.
   *
   * Automatically calls start() if not yet started. Executes the full
   * request_context DAG, cancellation, rpc_metadata, and rpc_observer
   * lifecycle, destroying the handler and child container before returning or
   * rethrowing status_error / internal_error.
   *
   * @tparam EndpointTag Endpoint tag satisfying woof::is_endpoint_tag.
   *
   * @param request Incoming request message.
   * @param options Per-call deadline, timeout, and metadata options.
   *
   * @throws status_error On handler failure.
   *
   * @return Populated response message.
   */
  template <is_endpoint_tag EndpointTag>
  [[nodiscard]] typename EndpointTag::response_type call(
      const typename EndpointTag::request_type& request,
      const call_options& options = {}) {
    typename EndpointTag::response_type response{};
    _execute_call(
        EndpointTag::service_type::service_name,
        EndpointTag::method_name,
        &request,
        &response,
        options);
    return response;
  }

  /**
   * @brief Returns the test_server's root context_container.
   */
  [[nodiscard]] const context_container& server_contexts() const noexcept;

  /**
   * @brief Returns the scheduler used by this test_server.
   */
  [[nodiscard]] co::scheduler& scheduler() noexcept;

  /**
   * @brief Returns outgoing initial metadata captured from the last call().
   */
  [[nodiscard]] const rpc_metadata::metadata_list&
  last_initial_metadata() const noexcept;

  /**
   * @brief Returns outgoing trailing metadata captured from the last call().
   */
  [[nodiscard]] const rpc_metadata::metadata_list&
  last_trailing_metadata() const noexcept;

private:
  struct _attached_service {
    std::string service_name;
    std::vector<std::string> method_names;
  };

  void _ensure_not_started(std::string_view operation) const;
  void _attach_service_methods(
      std::string_view service_name, std::vector<std::string> method_names);
  void _execute_call(
      std::string_view service_name,
      std::string_view method_name,
      const void* request,
      void* response,
      const call_options& options);

  co::inline_scheduler _owned_scheduler;
  co::scheduler* _scheduler = nullptr;
  context_container _server_contexts;
  std::vector<scoped_flag_override> _flag_overrides;
  std::vector<_attached_service> _attached_services;
  std::unordered_set<std::string> _attached_service_names;
  std::unordered_map<
      std::type_index,
      std::move_only_function<void(context_container&)>>
      _pending_request_overrides;
  std::unordered_set<std::type_index> _factory_overridden_types;
  bool _has_observer_override = false;
  bool _started = false;
  rpc_metadata::metadata_list _last_initial_metadata;
  rpc_metadata::metadata_list _last_trailing_metadata;
};

} // namespace woof::testing
