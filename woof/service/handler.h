#pragma once

#include <concepts>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeindex>
#include <unordered_set>
#include <utility>
#include <vector>

#include "woof/co/future.h"
#include "woof/co/scheduler.h"
#include "woof/context/context.h"
#include "woof/context/context_container.h"
#include "woof/context/context_registry.h"
#include "woof/context/dependencies.h"

namespace woof {

class rpc_observer;

/**
 * @brief Concept satisfied by generated or user-defined RPC service tag types.
 */
template <typename S>
concept is_service_tag =
    requires {
      { S::service_name } -> std::convertible_to<std::string_view>;
      { S::method_names };
    } && std::ranges::input_range<decltype(S::method_names)> &&
    std::convertible_to<
        std::ranges::range_value_t<decltype(S::method_names)>,
        std::string_view>;

/**
 * @brief Concept satisfied by generated or user-defined RPC endpoint tag types.
 */
template <typename E>
concept is_endpoint_tag = requires {
  typename E::service_type;
  typename E::request_type;
  typename E::response_type;
  { E::method_name } -> std::convertible_to<std::string_view>;
  { E::full_method_name } -> std::convertible_to<std::string_view>;
} && is_service_tag<typename E::service_type>;

namespace service_internal {

template <typename Deps>
struct _is_valid_handler_dependencies : std::false_type {};

template <typename... Ts>
  requires(is_context<Ts> && ...)
struct _is_valid_handler_dependencies<dependencies<Ts...>> : std::true_type {};

template <typename Deps>
inline constexpr bool IS_VALID_HANDLER_DEPENDENCIES_V =
    _is_valid_handler_dependencies<Deps>::value;

template <typename Deps>
struct _handler_dependency_collector;

template <typename... Ts>
struct _handler_dependency_collector<dependencies<Ts...>> {
  static std::vector<context_dependency> collect() {
    std::vector<context_dependency> result;
    if constexpr (sizeof...(Ts) > 0) {
      result.reserve(sizeof...(Ts));
      std::unordered_set<std::type_index> seen;
      auto add_dep = [&]<typename Dep>() {
        const std::type_index idx(typeid(Dep));
        if (seen.insert(idx).second) {
          result.push_back(make_context_dependency<Dep>());
        }
      };
      (add_dep.template operator()<Ts>(), ...);
    }
    return result;
  }
};

struct _handler_bindings {
  const context_container* container = nullptr;
  const void* request = nullptr;
  void* response = nullptr;
};

// Returns the thread-local active handler bindings used during construction.
inline const _handler_bindings*& _active_handler_bindings() noexcept {
  thread_local const _handler_bindings* bindings = nullptr;
  return bindings;
}

// RAII guard installing handler bindings for the duration of construction.
class _scoped_handler_bindings {
public:
  explicit _scoped_handler_bindings(const _handler_bindings& bindings) noexcept
      : _previous(_active_handler_bindings()) {
    _active_handler_bindings() = &bindings;
  }

  ~_scoped_handler_bindings() noexcept {
    _active_handler_bindings() = _previous;
  }

  _scoped_handler_bindings(const _scoped_handler_bindings&) = delete;
  _scoped_handler_bindings& operator=(const _scoped_handler_bindings&) = delete;
  _scoped_handler_bindings(_scoped_handler_bindings&&) = delete;
  _scoped_handler_bindings& operator=(_scoped_handler_bindings&&) = delete;

private:
  const _handler_bindings* _previous = nullptr;
};

/**
 * @brief Type-erased runtime execution wrapper for a bound handler instance.
 */
class handler_instance_base {
public:
  virtual ~handler_instance_base() = default;

  /**
   * @brief Invokes the handler coroutine.
   */
  [[nodiscard]] virtual future<void> invoke() = 0;
};

/**
 * @brief Runtime pointers passed when instantiating gRPC CallbackService impls.
 */
struct service_runtime_context {
  const context_container* server_contexts = nullptr;
  co::scheduler* scheduler = nullptr;
  rpc_observer* observer = nullptr;
};

using grpc_service_factory_fn =
    std::function<std::shared_ptr<void>(const service_runtime_context&)>;

/**
 * @brief Registered metadata and gRPC factory for an attached service.
 */
struct service_descriptor {
  std::string service_name;
  std::vector<std::string> method_names;
  grpc_service_factory_fn grpc_service_factory;
};

/**
 * @brief Type-erased factory function constructing a bound handler instance.
 */
using handler_factory_fn = std::function<std::unique_ptr<handler_instance_base>(
    const context_container&, const void*, void*)>;

/**
 * @brief Registered metadata and factory for a coroutine RPC handler.
 */
struct handler_descriptor {
  std::string service_name;
  std::string method_name;
  std::string full_method_name;
  std::vector<context_dependency> dependencies;
  std::type_index request_type = std::type_index(typeid(void));
  std::type_index response_type = std::type_index(typeid(void));
  handler_factory_fn factory;
};

// Registers a service descriptor; throws std::runtime_error on duplicates.
std::uint64_t register_service_descriptor(service_descriptor descriptor);

// Unregisters a service descriptor by registration identifier.
void unregister_service_descriptor(std::uint64_t registration_id) noexcept;

// Looks up a registered service descriptor by proto service full name.
[[nodiscard]] std::optional<service_descriptor>
find_service_descriptor(std::string_view service_name);

// Registers a handler descriptor; throws std::runtime_error on duplicates.
std::uint64_t register_handler_descriptor(handler_descriptor descriptor);

// Unregisters a handler descriptor by registration identifier.
void unregister_handler_descriptor(std::uint64_t registration_id) noexcept;

// Looks up a registered handler descriptor by service name and method name.
[[nodiscard]] std::optional<handler_descriptor> find_handler_descriptor(
    std::string_view service_name, std::string_view method_name);

// Lists all registered handler descriptors belonging to service_name.
[[nodiscard]] std::vector<handler_descriptor>
list_service_handlers(std::string_view service_name);

// Lists all registered handler descriptors across all services.
[[nodiscard]] std::vector<handler_descriptor> list_all_handlers();

struct handler_access;

} // namespace service_internal

/**
 * @brief Base class template for coroutine RPC handlers.
 *
 * Subclasses implement protected run() returning woof::future<void>, inspect
 * request(), populate response(), and resolve declared context dependencies via
 * get<Dep>().
 *
 * @tparam EndpointTag Endpoint tag identifying service, method, and messages.
 * @tparam Deps        woof::dependencies<...> listing required context types.
 */
template <is_endpoint_tag EndpointTag, typename Deps = dependencies<>>
  requires service_internal::IS_VALID_HANDLER_DEPENDENCIES_V<Deps>
class handler {
public:
  using endpoint_tag = EndpointTag;
  using service_type = typename EndpointTag::service_type;
  using request_type = typename EndpointTag::request_type;
  using response_type = typename EndpointTag::response_type;
  using dependencies_type = Deps;

  handler() noexcept {
    const service_internal::_handler_bindings* active =
        service_internal::_active_handler_bindings();
    if (active != nullptr) {
      _container = active->container;
      _request = static_cast<const request_type*>(active->request);
      _response = static_cast<response_type*>(active->response);
    }
  }

  virtual ~handler() = default;

  handler(const handler&) = delete;
  handler& operator=(const handler&) = delete;
  handler(handler&&) = delete;
  handler& operator=(handler&&) = delete;

protected:
  /**
   * @brief Executes the RPC handler coroutine body.
   */
  [[nodiscard]] virtual future<void> run() = 0;

  /**
   * @brief Returns a const reference to the incoming RPC request message.
   */
  [[nodiscard]] const request_type& request() const {
    if (_request == nullptr) {
      throw std::logic_error("Handler request is not bound.");
    }
    return *_request;
  }

  /**
   * @brief Returns a mutable reference to the outgoing RPC response message.
   */
  [[nodiscard]] response_type& response() {
    if (_response == nullptr) {
      throw std::logic_error("Handler response is not bound.");
    }
    return *_response;
  }

  /**
   * @brief Retrieves a declared context dependency for this handler.
   *
   * @tparam T Context type listed in Deps.
   */
  template <typename T>
    requires contains_type_v<T, Deps>
  [[nodiscard]] T& get() const {
    if (_container == nullptr) {
      throw std::logic_error("Handler context_container is not bound.");
    }
    return _container->template get<T>();
  }

private:
  friend struct service_internal::handler_access;

  const context_container* _container = nullptr;
  const request_type* _request = nullptr;
  response_type* _response = nullptr;
};

namespace service_internal {

struct handler_access {
  template <typename H>
  static void bind(
      H& instance,
      const context_container* container,
      const typename H::request_type* req,
      typename H::response_type* resp) noexcept {
    instance._container = container;
    instance._request = req;
    instance._response = resp;
  }

  template <typename H>
  static future<void> run(H& instance) {
    using base_t =
        handler<typename H::endpoint_tag, typename H::dependencies_type>;
    return static_cast<base_t&>(instance).run();
  }
};

template <typename H>
class _typed_handler_instance final : public handler_instance_base {
public:
  _typed_handler_instance(
      const context_container& container,
      const typename H::request_type* req,
      typename H::response_type* resp) {
    const _handler_bindings bindings{
        .container = &container,
        .request = req,
        .response = resp,
    };
    const _scoped_handler_bindings guard(bindings);
    _instance = std::make_unique<H>();
    handler_access::bind(*_instance, &container, req, resp);
  }

  future<void> invoke() override { return handler_access::run(*_instance); }

private:
  std::unique_ptr<H> _instance;
};

template <typename H>
concept _is_valid_handler_impl =
    requires {
      typename H::endpoint_tag;
      typename H::dependencies_type;
    } && is_endpoint_tag<typename H::endpoint_tag> &&
    std::derived_from<
        H,
        handler<typename H::endpoint_tag, typename H::dependencies_type>> &&
    std::default_initializable<H>;

} // namespace service_internal

/**
 * @brief Static registration helper for RPC service descriptors.
 *
 * @tparam ServiceTag Service tag satisfying woof::is_service_tag.
 */
template <is_service_tag ServiceTag>
class service_registry {
public:
  /**
   * @brief Registers ServiceTag metadata without a gRPC CallbackService
   * factory.
   */
  service_registry() : service_registry(nullptr) {}

  /**
   * @brief Registers ServiceTag metadata with a gRPC CallbackService factory.
   */
  explicit service_registry(
      service_internal::grpc_service_factory_fn grpc_service_factory) {
    service_internal::service_descriptor desc;
    desc.service_name = std::string(ServiceTag::service_name);
    for (const auto& method : ServiceTag::method_names) {
      desc.method_names.emplace_back(std::string_view(method));
    }
    desc.grpc_service_factory = std::move(grpc_service_factory);
    _registration_id =
        service_internal::register_service_descriptor(std::move(desc));
  }

  ~service_registry() {
    service_internal::unregister_service_descriptor(_registration_id);
  }

  service_registry(const service_registry&) = delete;
  service_registry& operator=(const service_registry&) = delete;
  service_registry(service_registry&&) = delete;
  service_registry& operator=(service_registry&&) = delete;

private:
  std::uint64_t _registration_id = 0;
};

/**
 * @brief Static registration helper for coroutine RPC handler implementations.
 *
 * Typically declared as a static object inside an alwayslink cc_library.
 * Throws std::runtime_error if another handler is already registered for the
 * same (service_name, method_name) pair.
 *
 * @tparam H Handler subclass deriving from woof::handler<EndpointTag, Deps>.
 */
template <typename H>
  requires service_internal::_is_valid_handler_impl<H>
class handler_registry {
public:
  /**
   * @brief Registers handler H into the global handler table.
   *
   * @throws std::runtime_error If the endpoint already has a registered
   *   handler.
   */
  handler_registry() {
    using endpoint_t = typename H::endpoint_tag;
    using service_t = typename endpoint_t::service_type;
    using request_t = typename endpoint_t::request_type;
    using response_t = typename endpoint_t::response_type;
    using deps_t = typename H::dependencies_type;

    service_internal::handler_descriptor desc;
    desc.service_name = std::string(service_t::service_name);
    desc.method_name = std::string(endpoint_t::method_name);
    desc.full_method_name = std::string(endpoint_t::full_method_name);
    desc.dependencies =
        service_internal::_handler_dependency_collector<deps_t>::collect();
    desc.request_type = std::type_index(typeid(request_t));
    desc.response_type = std::type_index(typeid(response_t));
    desc.factory =
        [](const context_container& container, const void* req, void* resp)
        -> std::unique_ptr<service_internal::handler_instance_base> {
      if (req == nullptr || resp == nullptr) {
        throw std::invalid_argument(
            "Handler request and response pointers must not be null.");
      }
      return std::make_unique<service_internal::_typed_handler_instance<H>>(
          container,
          static_cast<const request_t*>(req),
          static_cast<response_t*>(resp));
    };

    _registration_id =
        service_internal::register_handler_descriptor(std::move(desc));
  }

  ~handler_registry() {
    service_internal::unregister_handler_descriptor(_registration_id);
  }

  handler_registry(const handler_registry&) = delete;
  handler_registry& operator=(const handler_registry&) = delete;
  handler_registry(handler_registry&&) = delete;
  handler_registry& operator=(handler_registry&&) = delete;

private:
  std::uint64_t _registration_id = 0;
};

} // namespace woof
