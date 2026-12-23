#include "woof/service/grpc_bridge.h"

#include <algorithm>
#include <chrono>
#include <coroutine>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "absl/log/log.h"
#include <grpcpp/grpcpp.h>

#include "woof/co/future.h"
#include "woof/co/scheduler.h"
#include "woof/context/context_container.h"
#include "woof/errors/grpc_status.h"
#include "woof/errors/status.h"
#include "woof/service/cancellation.h"
#include "woof/service/handler.h"
#include "woof/service/rpc_metadata.h"
#include "woof/service/rpc_observer.h"

namespace woof::service_internal {
namespace {

// Converts a steady_clock time point to a system_clock time point for gRPC.
std::chrono::system_clock::time_point
_to_system_deadline(std::chrono::steady_clock::time_point steady_deadline) {
  const auto steady_now = std::chrono::steady_clock::now();
  const auto sys_now = std::chrono::system_clock::now();
  const auto delta = steady_deadline - steady_now;
  return sys_now +
      std::chrono::duration_cast<std::chrono::system_clock::duration>(delta);
}

// Converts a gRPC system_clock deadline to steady_clock if finite.
std::optional<cancellation::time_point>
_from_system_deadline(std::chrono::system_clock::time_point grpc_deadline) {
  if (grpc_deadline == std::chrono::system_clock::time_point::max()) {
    return std::nullopt;
  }
  const auto sys_now = std::chrono::system_clock::now();
  const auto steady_now = cancellation::clock::now();
  const auto delta = grpc_deadline - sys_now;
  return steady_now +
      std::chrono::duration_cast<cancellation::clock::duration>(delta);
}

// Extracts peer identity from gRPC AuthContext if authenticated.
std::string _extract_auth_identity(const grpc::CallbackServerContext& ctx) {
  const std::shared_ptr<const grpc::AuthContext> auth = ctx.auth_context();
  if (!auth || !auth->IsPeerAuthenticated()) { return {}; }
  const std::vector<grpc::string_ref> identities = auth->GetPeerIdentity();
  if (identities.empty()) { return {}; }
  return std::string(identities[0].data(), identities[0].size());
}

// ServerUnaryReactor owning a thread-safe cancellation and self-deleting on
// OnDone().
class _unary_server_reactor final : public grpc::ServerUnaryReactor {
public:
  _unary_server_reactor() : _cancellation(std::make_shared<cancellation>()) {}

  [[nodiscard]] const std::shared_ptr<cancellation>&
  shared_cancellation() const noexcept {
    return _cancellation;
  }

  void OnCancel() override {
    if (_cancellation) { _cancellation->cancel(); }
  }

  void OnDone() override { delete this; }

private:
  std::shared_ptr<cancellation> _cancellation;
};

// Drives the unary RPC coroutine and enforces reactor teardown ordering.
future<void> _drive_unary_rpc(
    _unary_server_reactor* reactor,
    grpc::CallbackServerContext* grpc_context,
    handler_descriptor descriptor,
    const void* request,
    void* response,
    std::unique_ptr<context_container> child,
    co::scheduler& sched,
    rpc_observer* observer,
    std::string peer,
    std::string auth_identity,
    std::chrono::steady_clock::time_point start_time) {
  grpc::Status final_status = grpc::Status::OK;
  std::unique_ptr<handler_instance_base> handler_inst;

  try {
    co_await child->init_request_contexts(descriptor.dependencies, sched);
    handler_inst = descriptor.factory(*child, request, response);
    co_await handler_inst->invoke();
  } catch (...) {
    final_status = exception_to_grpc_status(std::current_exception());
  }

  try {
    const rpc_metadata& meta_ref = child->get<rpc_metadata>();
    for (const auto& [key, value] : meta_ref.outgoing_initial()) {
      grpc_context->AddInitialMetadata(key, value);
    }
    for (const auto& [key, value] : meta_ref.outgoing_trailing()) {
      grpc_context->AddTrailingMetadata(key, value);
    }
  } catch (...) {
    if (final_status.ok()) {
      final_status = exception_to_grpc_status(std::current_exception());
    }
  }

  if (observer != nullptr) {
    try {
      observer->on_finish(
          rpc_finish_info{
              .service_name = descriptor.service_name,
              .method_name = descriptor.method_name,
              .full_method_name = descriptor.full_method_name,
              .peer = std::move(peer),
              .auth_identity = std::move(auth_identity),
              .status = final_status.ok()
                  ? status_code::OK
                  : from_grpc_status_code(final_status.error_code()),
              .status_message = final_status.error_message(),
              .duration = std::chrono::steady_clock::now() - start_time,
          });
    } catch (const std::exception& ex) {
      LOG(ERROR) << "rpc_observer::on_finish threw: " << ex.what();
    } catch (...) {
      LOG(ERROR) << "rpc_observer::on_finish threw an unknown exception.";
    }
  }

  // Destroy handler and child context_container before sending response.
  handler_inst.reset();
  child.reset();
  reactor->Finish(final_status);
}

} // namespace

struct unary_client_call_state {
  std::mutex mutex;
  bool finished = false;
  grpc::ClientContext client_context;
  grpc::Status status;
  cancellation* caller_cancellation = nullptr;
  cancellation::callback_id cancel_cb_id = cancellation::INVALID_CALLBACK_ID;
  co::scheduler* sched = nullptr;
  std::coroutine_handle<> continuation;
};

std::shared_ptr<grpc::ServerCredentials>
make_grpc_server_credentials(const server_credentials_config& config) {
  if (config.mode == credentials_mode::INSECURE) {
    return grpc::InsecureServerCredentials();
  }
  if (config.tls.certificate_chain.empty() || config.tls.private_key.empty()) {
    throw std::invalid_argument(
        "TLS/mTLS server credentials require certificate_chain and "
        "private_key.");
  }
  if (config.mode == credentials_mode::MTLS &&
      config.tls.root_certificates.empty()) {
    throw std::invalid_argument(
        "mTLS server credentials require root_certificates.");
  }

  const grpc_ssl_client_certificate_request_type client_cert_type =
      (config.mode == credentials_mode::MTLS ||
       config.require_client_certificate)
      ? GRPC_SSL_REQUEST_AND_REQUIRE_CLIENT_CERTIFICATE_AND_VERIFY
      : GRPC_SSL_DONT_REQUEST_CLIENT_CERTIFICATE;

  grpc::SslServerCredentialsOptions ssl_opts(client_cert_type);
  ssl_opts.pem_root_certs = config.tls.root_certificates;
  ssl_opts.pem_key_cert_pairs.push_back(
      grpc::SslServerCredentialsOptions::PemKeyCertPair{
          .private_key = config.tls.private_key,
          .cert_chain = config.tls.certificate_chain,
      });
  return grpc::SslServerCredentials(ssl_opts);
}

std::shared_ptr<grpc::ChannelCredentials>
make_grpc_channel_credentials(const client_credentials_config& config) {
  if (config.mode == credentials_mode::INSECURE) {
    return grpc::InsecureChannelCredentials();
  }
  if (config.mode == credentials_mode::MTLS &&
      (config.tls.certificate_chain.empty() || config.tls.private_key.empty() ||
       config.tls.root_certificates.empty())) {
    throw std::invalid_argument(
        "mTLS client credentials require root_certificates, certificate_chain, "
        "and private_key.");
  }

  grpc::SslCredentialsOptions ssl_opts;
  ssl_opts.pem_root_certs = config.tls.root_certificates;
  ssl_opts.pem_private_key = config.tls.private_key;
  ssl_opts.pem_cert_chain = config.tls.certificate_chain;
  return grpc::SslCredentials(ssl_opts);
}

void apply_channel_arguments(
    grpc::ChannelArguments& args, const client_credentials_config& config) {
  if (!config.target_name_override.empty()) {
    args.SetSslTargetNameOverride(config.target_name_override);
  }
}

grpc::ServerUnaryReactor* handle_unary_rpc(
    grpc::CallbackServerContext* grpc_context,
    std::string_view service_name,
    std::string_view method_name,
    const void* request,
    void* response,
    const context_container& server_contexts,
    co::scheduler& sched,
    rpc_observer* observer) {
  auto* reactor = new _unary_server_reactor();

  if (grpc_context == nullptr) {
    reactor->Finish(
        grpc::Status(
            grpc::StatusCode::INTERNAL, "Missing gRPC CallbackServerContext."));
    return reactor;
  }

  const std::chrono::steady_clock::time_point start_time =
      std::chrono::steady_clock::now();
  const std::string peer = grpc_context->peer();
  const std::string auth_identity = _extract_auth_identity(*grpc_context);

  const std::optional<handler_descriptor> descriptor =
      find_handler_descriptor(service_name, method_name);
  if (!descriptor.has_value()) {
    const std::string full_method =
        "/" + std::string(service_name) + "/" + std::string(method_name);
    if (observer != nullptr) {
      observer->on_start(
          rpc_start_info{
              .service_name = std::string(service_name),
              .method_name = std::string(method_name),
              .full_method_name = full_method,
              .peer = peer,
              .auth_identity = auth_identity,
              .start_time = start_time,
          });
      observer->on_finish(
          rpc_finish_info{
              .service_name = std::string(service_name),
              .method_name = std::string(method_name),
              .full_method_name = full_method,
              .peer = peer,
              .auth_identity = auth_identity,
              .status = status_code::UNIMPLEMENTED,
              .status_message = "No handler registered for method.",
              .duration = std::chrono::steady_clock::now() - start_time,
          });
    }
    reactor->Finish(
        grpc::Status(
            grpc::StatusCode::UNIMPLEMENTED,
            "No handler registered for method."));
    return reactor;
  }

  const std::shared_ptr<cancellation>& cancel_ptr =
      reactor->shared_cancellation();
  if (const std::optional<cancellation::time_point> deadline =
          _from_system_deadline(grpc_context->deadline());
      deadline.has_value()) {
    cancel_ptr->set_deadline(*deadline);
  }
  if (grpc_context->IsCancelled()) { cancel_ptr->cancel(); }

  auto meta = std::make_unique<rpc_metadata>();
  for (const auto& [key, value] : grpc_context->client_metadata()) {
    if (!key.empty()) {
      meta->add_incoming_metadata(
          std::string(key.data(), key.size()),
          std::string(value.data(), value.size()));
    }
  }
  meta->set_peer(peer);
  meta->set_auth_identity(auth_identity);

  if (observer != nullptr) {
    try {
      observer->on_start(
          rpc_start_info{
              .service_name = descriptor->service_name,
              .method_name = descriptor->method_name,
              .full_method_name = descriptor->full_method_name,
              .peer = peer,
              .auth_identity = auth_identity,
              .start_time = start_time,
          });
    } catch (const std::exception& ex) {
      LOG(ERROR) << "rpc_observer::on_start threw: " << ex.what();
    } catch (...) {
      LOG(ERROR) << "rpc_observer::on_start threw an unknown exception.";
    }
  }

  std::unique_ptr<context_container> child = server_contexts.create_child();
  child->override_instance<cancellation>(cancel_ptr->create_linked());
  child->override_instance<rpc_metadata>(std::move(meta));

  try {
    future<void> rpc_future = _drive_unary_rpc(
        reactor,
        grpc_context,
        *descriptor,
        request,
        response,
        std::move(child),
        sched,
        observer,
        peer,
        auth_identity,
        start_time);
    co::spawn(std::move(rpc_future), sched, [reactor](std::exception_ptr err) {
      reactor->Finish(exception_to_grpc_status(err));
    });
  } catch (...) {
    child.reset();
    reactor->Finish(exception_to_grpc_status(std::current_exception()));
  }

  return reactor;
}

std::shared_ptr<unary_client_call_state> create_unary_client_call_state() {
  return std::make_shared<unary_client_call_state>();
}

void start_unary_client_call(
    std::shared_ptr<unary_client_call_state> state,
    const call_options& options,
    cancellation* caller_cancellation,
    co::scheduler* sched,
    std::coroutine_handle<> continuation,
    start_unary_call_fn start_call) {
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->sched = sched;
    state->continuation = continuation;
    state->caller_cancellation = caller_cancellation;
  }

  std::optional<std::chrono::steady_clock::time_point> effective_deadline =
      options.deadline;
  if (options.timeout.has_value()) {
    const auto timeout_deadline =
        std::chrono::steady_clock::now() + *options.timeout;
    if (!effective_deadline.has_value() ||
        timeout_deadline < *effective_deadline) {
      effective_deadline = timeout_deadline;
    }
  }
  if (options.propagate_deadline && caller_cancellation != nullptr) {
    if (const std::optional<cancellation::time_point> parent_deadline =
            caller_cancellation->deadline();
        parent_deadline.has_value()) {
      if (!effective_deadline.has_value() ||
          *parent_deadline < *effective_deadline) {
        effective_deadline = *parent_deadline;
      }
    }
  }
  if (effective_deadline.has_value()) {
    state->client_context.set_deadline(
        _to_system_deadline(*effective_deadline));
  }

  for (const auto& [key, value] : options.metadata) {
    state->client_context.AddMetadata(key, value);
  }

  if (options.propagate_cancellation && caller_cancellation != nullptr) {
    const cancellation::callback_id cb_id = caller_cancellation->on_cancel(
        [weak_state = std::weak_ptr<unary_client_call_state>(state)]() {
          if (std::shared_ptr<unary_client_call_state> locked =
                  weak_state.lock()) {
            std::lock_guard<std::mutex> lock(locked->mutex);
            if (!locked->finished) { locked->client_context.TryCancel(); }
          }
        });
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->finished) {
      state->cancel_cb_id = cb_id;
    } else if (cb_id != cancellation::INVALID_CALLBACK_ID) {
      caller_cancellation->remove_callback(cb_id);
    }
  }

  start_call(&state->client_context, [state](grpc::Status status) {
    cancellation* cancel_ctx = nullptr;
    cancellation::callback_id cb_id = cancellation::INVALID_CALLBACK_ID;
    co::scheduler* target_sched = nullptr;
    std::coroutine_handle<> cont;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->finished = true;
      state->status = std::move(status);
      cancel_ctx = state->caller_cancellation;
      cb_id =
          std::exchange(state->cancel_cb_id, cancellation::INVALID_CALLBACK_ID);
      target_sched = state->sched;
      cont = state->continuation;
    }
    if (cancel_ctx != nullptr && cb_id != cancellation::INVALID_CALLBACK_ID) {
      cancel_ctx->remove_callback(cb_id);
    }
    target_sched->schedule(cont);
  });
}

void finish_unary_client_call(const unary_client_call_state& state) {
  if (!state.status.ok()) {
    std::rethrow_exception(from_grpc_status(state.status));
  }
}

} // namespace woof::service_internal
