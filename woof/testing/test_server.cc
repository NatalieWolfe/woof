#include "woof/testing/test_server.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <typeindex>
#include <unordered_set>
#include <utility>
#include <vector>

#include "woof/co/future.h"
#include "woof/co/sync_wait.h"
#include "woof/context/context_container.h"
#include "woof/context/context_registry.h"
#include "woof/errors/status.h"
#include "woof/flags/parser.h"
#include "woof/service/cancellation.h"
#include "woof/service/handler.h"
#include "woof/service/rpc_metadata.h"
#include "woof/service/rpc_observer.h"

namespace woof::testing {
namespace {

// Executes the request_context DAG and handler inside child, tearing down
// handler and child before returning or rethrowing status_error.
future<void> _run_test_call(
    std::unique_ptr<context_container> child,
    service_internal::handler_descriptor descriptor,
    const void* request,
    void* response,
    co::scheduler& sched,
    rpc_observer* observer,
    std::string peer,
    std::string auth_identity,
    std::chrono::steady_clock::time_point start_time,
    rpc_metadata::metadata_list& out_initial,
    rpc_metadata::metadata_list& out_trailing) {
  status_code final_code = status_code::OK;
  std::string final_message;
  std::exception_ptr captured_error = nullptr;
  std::unique_ptr<service_internal::handler_instance_base> handler_inst;

  try {
    co_await child->init_request_contexts(descriptor.dependencies, sched);
    handler_inst = descriptor.factory(*child, request, response);
    co_await handler_inst->invoke();
  } catch (const status_error& err) {
    final_code = err.code();
    final_message = err.what();
    captured_error = std::current_exception();
  } catch (const std::exception& err) {
    final_code = status_code::INTERNAL;
    final_message = err.what();
    captured_error =
        make_status_exception_ptr(status_code::INTERNAL, err.what());
  } catch (...) {
    final_code = status_code::INTERNAL;
    final_message = "Internal server error.";
    captured_error = make_status_exception_ptr(
        status_code::INTERNAL, "Internal server error.");
  }

  try {
    const rpc_metadata& meta_ref = child->get<rpc_metadata>();
    out_initial = meta_ref.outgoing_initial();
    out_trailing = meta_ref.outgoing_trailing();
  } catch (...) {}

  if (observer != nullptr) {
    observer->on_finish(
        rpc_finish_info{
            .service_name = descriptor.service_name,
            .method_name = descriptor.method_name,
            .full_method_name = descriptor.full_method_name,
            .peer = std::move(peer),
            .auth_identity = std::move(auth_identity),
            .status = final_code,
            .status_message = final_message,
            .duration = std::chrono::steady_clock::now() - start_time,
        });
  }

  // Destroy handler and child context_container before returning or rethrowing.
  handler_inst.reset();
  child.reset();

  if (captured_error != nullptr) { std::rethrow_exception(captured_error); }
}

} // namespace

test_server::test_server() : _scheduler(&_owned_scheduler) {}

test_server::test_server(co::scheduler& scheduler) : _scheduler(&scheduler) {}

test_server::~test_server() = default;

void test_server::attach_service_by_name(std::string_view service_name) {
  if (service_name.empty()) {
    throw std::invalid_argument("Service name must not be empty.");
  }
  const std::optional<service_internal::service_descriptor> svc_desc =
      service_internal::find_service_descriptor(service_name);
  if (!svc_desc.has_value()) {
    throw std::runtime_error(
        "Service is not registered: " + std::string(service_name));
  }
  _attach_service_methods(svc_desc->service_name, svc_desc->method_names);
}

void test_server::start() {
  if (_started) { return; }

  apply_config_flags();

  std::vector<context_dependency> root_deps;
  std::unordered_set<std::type_index> seen_deps;
  auto add_root_dep = [&](const context_dependency& dep) {
    if (seen_deps.insert(dep.type).second) { root_deps.push_back(dep); }
  };

  std::vector<service_internal::handler_descriptor> active_handlers;
  if (_attached_services.empty()) {
    active_handlers = service_internal::list_all_handlers();
  } else {
    for (const _attached_service& svc : _attached_services) {
      std::vector<service_internal::handler_descriptor> svc_handlers =
          service_internal::list_service_handlers(svc.service_name);
      for (service_internal::handler_descriptor& handler_desc : svc_handlers) {
        active_handlers.push_back(std::move(handler_desc));
      }
    }
  }

  for (const service_internal::handler_descriptor& handler_desc :
       active_handlers) {
    for (const context_dependency& dep : handler_desc.dependencies) {
      add_root_dep(dep);
    }
  }

  const bool has_observer = _has_observer_override ||
      context_internal::has_context_descriptor(
                                std::type_index(typeid(rpc_observer)));
  if (has_observer) { add_root_dep(make_context_dependency<rpc_observer>()); }

  _server_contexts.validate(root_deps);
  co::sync_wait(
      _server_contexts.init_server_contexts(root_deps, *_scheduler),
      *_scheduler);
  _started = true;
}

const context_container& test_server::server_contexts() const noexcept {
  return _server_contexts;
}

co::scheduler& test_server::scheduler() noexcept {
  return *_scheduler;
}

const rpc_metadata::metadata_list&
test_server::last_initial_metadata() const noexcept {
  return _last_initial_metadata;
}

const rpc_metadata::metadata_list&
test_server::last_trailing_metadata() const noexcept {
  return _last_trailing_metadata;
}

void test_server::_ensure_not_started(std::string_view operation) const {
  if (_started) {
    throw std::logic_error(
        "Cannot call " + std::string(operation) +
        " after test_server::start().");
  }
}

void test_server::_attach_service_methods(
    std::string_view service_name, std::vector<std::string> method_names) {
  _ensure_not_started("attach_service");
  if (service_name.empty()) {
    throw std::invalid_argument("Service name must not be empty.");
  }
  const std::string key(service_name);
  if (_attached_service_names.insert(key).second) {
    _attached_services.push_back(
        _attached_service{
            .service_name = key,
            .method_names = std::move(method_names),
        });
  }
}

void test_server::_execute_call(
    std::string_view service_name,
    std::string_view method_name,
    const void* request,
    void* response,
    const call_options& options) {
  start();

  if (!_attached_service_names.empty() &&
      !_attached_service_names.contains(std::string(service_name))) {
    throw std::logic_error(
        "Service is not attached to test_server: " + std::string(service_name));
  }

  const std::optional<service_internal::handler_descriptor> handler_desc =
      service_internal::find_handler_descriptor(service_name, method_name);
  if (!handler_desc.has_value()) {
    throw unimplemented(
        "No registered woof::handler for RPC method: " +
        std::string(service_name) + "/" + std::string(method_name));
  }

  _last_initial_metadata.clear();
  _last_trailing_metadata.clear();

  std::unique_ptr<context_container> child = _server_contexts.create_child();

  const std::type_index cancel_type(typeid(cancellation));
  const std::type_index meta_type(typeid(rpc_metadata));
  const bool has_cancel_override =
      _pending_request_overrides.contains(cancel_type);
  const bool has_meta_override = _pending_request_overrides.contains(meta_type);

  for (auto& [type, installer] : _pending_request_overrides) {
    installer(*child);
  }
  _pending_request_overrides.clear();

  if (!has_cancel_override) {
    auto cancel_ctx = std::make_unique<cancellation>();
    std::optional<cancellation::time_point> deadline = options.deadline;
    if (options.timeout.has_value()) {
      const cancellation::time_point timeout_dl = cancellation::clock::now() +
          std::chrono::duration_cast<cancellation::clock::duration>(
                                                      *options.timeout);
      if (!deadline.has_value() || timeout_dl < *deadline) {
        deadline = timeout_dl;
      }
    }
    if (deadline.has_value()) { cancel_ctx->set_deadline(*deadline); }
    child->override_instance<cancellation>(std::move(cancel_ctx));
  }

  std::string peer = "in-process";
  std::string auth_identity;
  if (!has_meta_override) {
    auto meta_ctx = std::make_unique<rpc_metadata>();
    meta_ctx->set_peer(peer);
    for (const auto& [key, value] : options.metadata) {
      meta_ctx->add_incoming_metadata(key, value);
    }
    child->override_instance<rpc_metadata>(std::move(meta_ctx));
  } else {
    const rpc_metadata& meta_ref = child->get<rpc_metadata>();
    peer = meta_ref.peer();
    auth_identity = meta_ref.auth_identity();
  }

  const bool has_observer = _has_observer_override ||
      context_internal::has_context_descriptor(
                                std::type_index(typeid(rpc_observer)));
  rpc_observer* observer =
      has_observer ? &_server_contexts.get<rpc_observer>() : nullptr;

  const std::chrono::steady_clock::time_point start_time =
      std::chrono::steady_clock::now();
  if (observer != nullptr) {
    observer->on_start(
        rpc_start_info{
            .service_name = handler_desc->service_name,
            .method_name = handler_desc->method_name,
            .full_method_name = handler_desc->full_method_name,
            .peer = peer,
            .auth_identity = auth_identity,
            .start_time = start_time,
        });
  }

  co::sync_wait(
      _run_test_call(
          std::move(child),
          *handler_desc,
          request,
          response,
          *_scheduler,
          observer,
          std::move(peer),
          std::move(auth_identity),
          start_time,
          _last_initial_metadata,
          _last_trailing_metadata),
      *_scheduler);
}

} // namespace woof::testing
