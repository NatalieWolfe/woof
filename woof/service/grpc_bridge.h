#pragma once

#include <coroutine>
#include <functional>
#include <memory>
#include <string_view>
#include <type_traits>
#include <utility>

#include <grpcpp/grpcpp.h>

#include "woof/co/future.h"
#include "woof/co/scheduler.h"
#include "woof/context/context_container.h"
#include "woof/service/call_options.h"
#include "woof/service/cancellation.h"
#include "woof/service/credentials_provider.h"
#include "woof/service/rpc_observer.h"

namespace woof::service_internal {

/**
 * @brief Converts server_credentials_config into gRPC ServerCredentials.
 *
 * @throws std::invalid_argument If TLS or MTLS material is incomplete.
 */
[[nodiscard]] std::shared_ptr<grpc::ServerCredentials>
make_grpc_server_credentials(const server_credentials_config& config);

/**
 * @brief Converts client_credentials_config into gRPC ChannelCredentials.
 *
 * @throws std::invalid_argument If TLS or MTLS material is incomplete.
 */
[[nodiscard]] std::shared_ptr<grpc::ChannelCredentials>
make_grpc_channel_credentials(const client_credentials_config& config);

/**
 * @brief Applies client credentials channel arguments (such as SNI override).
 */
void apply_channel_arguments(
    grpc::ChannelArguments& args, const client_credentials_config& config);

/**
 * @brief Dispatches an incoming unary gRPC call onto a registered woof handler.
 *
 * Manages the ServerUnaryReactor lifecycle: links thread-safe cancellation,
 * extracts incoming metadata/peer/auth, executes request_context DAG + handler
 * coroutine on sched, transfers outgoing metadata, notifies rpc_observer,
 * destroys handler and child context_container BEFORE calling Finish(status),
 * and deletes the reactor strictly inside OnDone().
 */
[[nodiscard]] grpc::ServerUnaryReactor* handle_unary_rpc(
    grpc::CallbackServerContext* grpc_context,
    std::string_view service_name,
    std::string_view method_name,
    const void* request,
    void* response,
    const context_container& server_contexts,
    co::scheduler& sched,
    rpc_observer* observer = nullptr);

using start_unary_call_fn = std::move_only_function<void(
    grpc::ClientContext* context, std::function<void(grpc::Status)> on_done)>;

struct unary_client_call_state;

[[nodiscard]] std::shared_ptr<unary_client_call_state>
create_unary_client_call_state();

void start_unary_client_call(
    std::shared_ptr<unary_client_call_state> state,
    const call_options& options,
    cancellation* caller_cancellation,
    co::scheduler* sched,
    std::coroutine_handle<> continuation,
    start_unary_call_fn start_call);

void finish_unary_client_call(const unary_client_call_state& state);

class unary_client_awaiter {
public:
  unary_client_awaiter(
      const call_options& options,
      cancellation* caller_cancellation,
      start_unary_call_fn start_call)
      : _state(create_unary_client_call_state()), _options(options),
        _caller_cancellation(caller_cancellation),
        _start_call(std::move(start_call)) {}

  [[nodiscard]] bool await_ready() const noexcept { return false; }

  template <typename ParentPromise>
  void await_suspend(std::coroutine_handle<ParentPromise> awaiting) {
    co::scheduler* sched = nullptr;
    if constexpr (requires { awaiting.promise().current_scheduler; }) {
      sched = awaiting.promise().current_scheduler;
    }
    if (sched == nullptr) { sched = &co::default_scheduler(); }
    start_unary_client_call(
        _state,
        _options,
        _caller_cancellation,
        sched,
        awaiting,
        std::move(_start_call));
  }

  void await_resume() { finish_unary_client_call(*_state); }

private:
  std::shared_ptr<unary_client_call_state> _state;
  call_options _options;
  cancellation* _caller_cancellation = nullptr;
  start_unary_call_fn _start_call;
};

template <typename Response, typename StartFn>
[[nodiscard]] future<Response> _invoke_unary_rpc_coro(
    call_options options, cancellation* caller_cancellation, StartFn start_fn) {
  Response response;
  co_await unary_client_awaiter(
      options,
      caller_cancellation,
      [&response, fn = std::move(start_fn)](
          grpc::ClientContext* ctx,
          std::function<void(grpc::Status)> on_done) mutable {
        fn(ctx, &response, std::move(on_done));
      });
  co_return response;
}

/**
 * @brief Executes an outbound unary RPC coroutine with deadline/cancel
 * propagation.
 *
 * Copies/moves options and start_fn synchronously into the coroutine frame so
 * temporary arguments remain valid even when execution is deferred (e.g. with
 * woof::co::when_all).
 *
 * @tparam Response Protobuf or test response type.
 * @tparam StartFn  Callable invoked as
 *   start_fn(grpc::ClientContext*, Response*,
 *   std::function<void(grpc::Status)>).
 */
template <typename Response, typename StartFn>
[[nodiscard]] future<Response> invoke_unary_rpc(
    call_options options,
    cancellation* caller_cancellation,
    StartFn&& start_fn) {
  return _invoke_unary_rpc_coro<Response, std::decay_t<StartFn>>(
      std::move(options), caller_cancellation, std::forward<StartFn>(start_fn));
}

} // namespace woof::service_internal
