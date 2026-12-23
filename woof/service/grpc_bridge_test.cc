#include "woof/service/grpc_bridge.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <grpcpp/generic/generic_stub.h>
#include <grpcpp/grpcpp.h>
#include <grpcpp/impl/rpc_service_method.h>
#include <grpcpp/impl/server_callback_handlers.h>
#include <gtest/gtest.h>

#include "woof/co/event_engine_scheduler.h"
#include "woof/co/future.h"
#include "woof/co/inline_scheduler.h"
#include "woof/co/sleep.h"
#include "woof/co/sync_wait.h"
#include "woof/co/when_all.h"
#include "woof/context/context.h"
#include "woof/context/context_container.h"
#include "woof/context/context_registry.h"
#include "woof/errors/grpc_status.h"
#include "woof/errors/status.h"
#include "woof/service/call_options.h"
#include "woof/service/cancellation.h"
#include "woof/service/credentials_provider.h"
#include "woof/service/handler.h"
#include "woof/service/rpc_metadata.h"
#include "woof/service/rpc_observer.h"

namespace woof {
namespace {

using namespace std::chrono_literals;

// Encodes a UTF-8 string into a single-slice grpc::ByteBuffer.
grpc::ByteBuffer _encode_buffer(std::string_view text) {
  grpc::Slice slice(text.data(), text.size());
  return grpc::ByteBuffer(&slice, 1);
}

// Decodes all slices of a grpc::ByteBuffer into a std::string.
std::string _decode_buffer(const grpc::ByteBuffer& buffer) {
  std::vector<grpc::Slice> slices;
  (void)buffer.Dump(&slices);
  std::string out;
  for (const grpc::Slice& slice : slices) {
    out.append(reinterpret_cast<const char*>(slice.begin()), slice.size());
  }
  return out;
}

struct _bridge_service {
  static constexpr std::string_view service_name = "woof.test.BridgeService";
  static constexpr std::array<std::string_view, 2> method_names = {
      "Echo", "Slow"};

  struct echo {
    using service_type = _bridge_service;
    using request_type = grpc::ByteBuffer;
    using response_type = grpc::ByteBuffer;
    static constexpr std::string_view method_name = "Echo";
    static constexpr std::string_view full_method_name =
        "/woof.test.BridgeService/Echo";
  };

  struct slow {
    using service_type = _bridge_service;
    using request_type = grpc::ByteBuffer;
    using response_type = grpc::ByteBuffer;
    static constexpr std::string_view method_name = "Slow";
    static constexpr std::string_view full_method_name =
        "/woof.test.BridgeService/Slow";
  };
};

struct _lifetime_tracker {
  std::atomic<bool> destroyed_before_finish{false};
  std::atomic<int> destroy_count{0};
};

class _tracked_request_context : public request_context<> {
public:
  _lifetime_tracker* tracker = nullptr;

  ~_tracked_request_context() override {
    if (tracker != nullptr) {
      tracker->destroy_count.fetch_add(1, std::memory_order_release);
    }
  }
};

class _bridge_echo_handler final :
    public handler<
        _bridge_service::echo,
        dependencies<cancellation, rpc_metadata, _tracked_request_context>> {
protected:
  future<void> run() override {
    const std::string payload = _decode_buffer(request());
    if (payload == "fail-invalid") { throw invalid_argument("bad payload"); }
    if (payload == "fail-std") { throw std::runtime_error("boom"); }

    const std::string caller =
        get<rpc_metadata>().get_incoming("x-client-id").value_or("unknown");
    get<rpc_metadata>().add_initial_metadata("x-reply-init", "init-val");
    get<rpc_metadata>().add_trailing_metadata("x-reply-trail", "trail-val");

    const std::string reply = caller + ":" + payload;
    response() = _encode_buffer(reply);
    co_return;
  }
};

class _bridge_slow_handler final :
    public handler<_bridge_service::slow, dependencies<cancellation>> {
protected:
  future<void> run() override {
    for (int i = 0; i < 40; ++i) {
      if (get<cancellation>().is_cancelled()) {
        throw cancelled("observed cancel");
      }
      co_await co::sleep_for(5ms);
    }
    response() = _encode_buffer("completed");
    co_return;
  }
};

class _test_observer final : public rpc_observer {
public:
  void on_start(const rpc_start_info& info) override {
    std::lock_guard<std::mutex> lock(mutex);
    starts.push_back(info);
  }

  void on_finish(const rpc_finish_info& info) override {
    std::lock_guard<std::mutex> lock(mutex);
    finishes.push_back(info);
  }

  std::mutex mutex;
  std::vector<rpc_start_info> starts;
  std::vector<rpc_finish_info> finishes;
};

class _callback_test_service final : public grpc::Service {
public:
  _callback_test_service(
      const context_container& server_contexts,
      co::scheduler& sched,
      rpc_observer* observer) {
    AddMethod(new grpc::internal::RpcServiceMethod(
        "/woof.test.BridgeService/Echo",
        grpc::internal::RpcMethod::NORMAL_RPC,
        nullptr));
    MarkMethodCallback(
        0,
        new grpc::internal::
            CallbackUnaryHandler<grpc::ByteBuffer, grpc::ByteBuffer>(
                [&server_contexts, &sched, observer](
                    grpc::CallbackServerContext* ctx,
                    const grpc::ByteBuffer* req,
                    grpc::ByteBuffer* resp) {
                  return service_internal::handle_unary_rpc(
                      ctx,
                      _bridge_service::service_name,
                      _bridge_service::echo::method_name,
                      req,
                      resp,
                      server_contexts,
                      sched,
                      observer);
                }));
    AddMethod(new grpc::internal::RpcServiceMethod(
        "/woof.test.BridgeService/Slow",
        grpc::internal::RpcMethod::NORMAL_RPC,
        nullptr));
    MarkMethodCallback(
        1,
        new grpc::internal::
            CallbackUnaryHandler<grpc::ByteBuffer, grpc::ByteBuffer>(
                [&server_contexts, &sched, observer](
                    grpc::CallbackServerContext* ctx,
                    const grpc::ByteBuffer* req,
                    grpc::ByteBuffer* resp) {
                  return service_internal::handle_unary_rpc(
                      ctx,
                      _bridge_service::service_name,
                      _bridge_service::slow::method_name,
                      req,
                      resp,
                      server_contexts,
                      sched,
                      observer);
                }));
  }
};

class GrpcBridgeTest : public ::testing::Test {};

TEST_F(GrpcBridgeTest, MapsAllCanonicalStatusCodesAndUnhandledExceptions) {
  const std::vector<status_code> codes = {
      status_code::CANCELLED,
      status_code::UNKNOWN,
      status_code::INVALID_ARGUMENT,
      status_code::DEADLINE_EXCEEDED,
      status_code::NOT_FOUND,
      status_code::ALREADY_EXISTS,
      status_code::PERMISSION_DENIED,
      status_code::RESOURCE_EXHAUSTED,
      status_code::FAILED_PRECONDITION,
      status_code::ABORTED,
      status_code::OUT_OF_RANGE,
      status_code::UNIMPLEMENTED,
      status_code::INTERNAL,
      status_code::UNAVAILABLE,
      status_code::DATA_LOSS,
      status_code::UNAUTHENTICATED,
  };

  for (status_code code : codes) {
    const std::exception_ptr ptr = make_status_exception_ptr(code, "detail");
    const grpc::Status grpc_st = exception_to_grpc_status(ptr);
    EXPECT_FALSE(grpc_st.ok());
    EXPECT_EQ(grpc_st.error_message(), "detail");
    EXPECT_EQ(from_grpc_status_code(grpc_st.error_code()), code);

    const std::exception_ptr roundtrip = from_grpc_status(grpc_st);
    ASSERT_NE(roundtrip, nullptr);
    try {
      std::rethrow_exception(roundtrip);
    } catch (const status_error& err) {
      EXPECT_EQ(err.code(), code);
      EXPECT_STREQ(err.what(), "detail");
    }
  }

  EXPECT_EQ(from_grpc_status(grpc::Status::OK), nullptr);

  const grpc::Status runtime_err_status = exception_to_grpc_status(
      std::make_exception_ptr(std::runtime_error("unexpected")));
  EXPECT_EQ(runtime_err_status.error_code(), grpc::StatusCode::INTERNAL);
  EXPECT_EQ(runtime_err_status.error_message(), "unexpected");
}

TEST_F(GrpcBridgeTest, CredentialsConversionValidatesTlsAndMtls) {
  EXPECT_NE(
      service_internal::make_grpc_server_credentials(
          server_credentials_config{.mode = credentials_mode::INSECURE}),
      nullptr);
  EXPECT_NE(
      service_internal::make_grpc_channel_credentials(
          client_credentials_config{.mode = credentials_mode::INSECURE}),
      nullptr);

  EXPECT_THROW(
      (void)service_internal::make_grpc_server_credentials(
          server_credentials_config{.mode = credentials_mode::TLS}),
      std::invalid_argument);
  EXPECT_THROW(
      (void)service_internal::make_grpc_channel_credentials(
          client_credentials_config{.mode = credentials_mode::MTLS}),
      std::invalid_argument);
}

TEST_F(GrpcBridgeTest, UnaryRoundtripMetadataErrorsAndDestructionOrder) {
  _lifetime_tracker tracker;
  context_container server_contexts;
  server_contexts.override_factory<_tracked_request_context>([&tracker]() {
    auto ctx = std::make_unique<_tracked_request_context>();
    ctx->tracker = &tracker;
    return ctx;
  });

  _test_observer observer;
  handler_registry<_bridge_echo_handler> echo_reg;

  _callback_test_service service(
      server_contexts, co::event_engine_scheduler(), &observer);

  grpc::ServerBuilder builder;
  int port = 0;
  builder.AddListeningPort(
      "127.0.0.1:0", grpc::InsecureServerCredentials(), &port);
  builder.RegisterService(&service);
  std::unique_ptr<grpc::Server> server = builder.BuildAndStart();
  ASSERT_NE(server, nullptr);
  ASSERT_GT(port, 0);

  std::shared_ptr<grpc::Channel> channel = grpc::CreateChannel(
      "127.0.0.1:" + std::to_string(port), grpc::InsecureChannelCredentials());
  grpc::GenericStub stub(channel);

  // Successful roundtrip via invoke_unary_rpc with metadata.
  {
    call_options opts;
    opts.timeout = 5s;
    opts.metadata.emplace_back("x-client-id", "wolf");

    const grpc::ByteBuffer req = _encode_buffer("hello");
    const grpc::ByteBuffer resp = co::sync_wait(
        service_internal::invoke_unary_rpc<grpc::ByteBuffer>(
            opts,
            nullptr,
            [&stub, &req](
                grpc::ClientContext* ctx,
                grpc::ByteBuffer* resp_ptr,
                std::function<void(grpc::Status)> on_done) {
              stub.UnaryCall(
                  ctx,
                  "/woof.test.BridgeService/Echo",
                  grpc::StubOptions{},
                  &req,
                  resp_ptr,
                  std::move(on_done));
            }));

    EXPECT_EQ(_decode_buffer(resp), "wolf:hello");
    EXPECT_EQ(tracker.destroy_count.load(std::memory_order_acquire), 1);
  }

  // Mapped woof::status_error roundtrip.
  {
    const grpc::ByteBuffer req = _encode_buffer("fail-invalid");
    EXPECT_THROW(
        (void)co::sync_wait(
            service_internal::invoke_unary_rpc<grpc::ByteBuffer>(
                call_options{},
                nullptr,
                [&stub, &req](
                    grpc::ClientContext* ctx,
                    grpc::ByteBuffer* resp_ptr,
                    std::function<void(grpc::Status)> on_done) {
                  stub.UnaryCall(
                      ctx,
                      "/woof.test.BridgeService/Echo",
                      grpc::StubOptions{},
                      &req,
                      resp_ptr,
                      std::move(on_done));
                })),
        invalid_argument);
    EXPECT_EQ(tracker.destroy_count.load(std::memory_order_acquire), 2);
  }

  // Unhandled std::runtime_error maps to internal_error.
  {
    const grpc::ByteBuffer req = _encode_buffer("fail-std");
    EXPECT_THROW(
        (void)co::sync_wait(
            service_internal::invoke_unary_rpc<grpc::ByteBuffer>(
                call_options{},
                nullptr,
                [&stub, &req](
                    grpc::ClientContext* ctx,
                    grpc::ByteBuffer* resp_ptr,
                    std::function<void(grpc::Status)> on_done) {
                  stub.UnaryCall(
                      ctx,
                      "/woof.test.BridgeService/Echo",
                      grpc::StubOptions{},
                      &req,
                      resp_ptr,
                      std::move(on_done));
                })),
        internal_error);
  }

  {
    std::lock_guard<std::mutex> lock(observer.mutex);
    ASSERT_EQ(observer.starts.size(), 3U);
    ASSERT_EQ(observer.finishes.size(), 3U);
    EXPECT_EQ(observer.finishes[0].status, status_code::OK);
    EXPECT_EQ(observer.finishes[1].status, status_code::INVALID_ARGUMENT);
    EXPECT_EQ(observer.finishes[2].status, status_code::INTERNAL);
  }

  server->Shutdown();
  server->Wait();
}

TEST_F(GrpcBridgeTest, PropagatesClientCancellationAndDeadline) {
  context_container server_contexts;
  handler_registry<_bridge_slow_handler> slow_reg;

  _callback_test_service service(
      server_contexts, co::event_engine_scheduler(), nullptr);

  grpc::ServerBuilder builder;
  int port = 0;
  builder.AddListeningPort(
      "127.0.0.1:0", grpc::InsecureServerCredentials(), &port);
  builder.RegisterService(&service);
  std::unique_ptr<grpc::Server> server = builder.BuildAndStart();
  ASSERT_NE(server, nullptr);

  std::shared_ptr<grpc::Channel> channel = grpc::CreateChannel(
      "127.0.0.1:" + std::to_string(port), grpc::InsecureChannelCredentials());
  grpc::GenericStub stub(channel);

  // Cancellation propagation from caller cancellation context.
  {
    cancellation caller_cancel;
    call_options opts;
    opts.timeout = 5s;

    const grpc::ByteBuffer req = _encode_buffer("wait");
    std::thread canceller([&caller_cancel] {
      std::this_thread::sleep_for(25ms);
      caller_cancel.cancel();
    });

    bool caught_cancelled = false;
    try {
      (void)co::sync_wait(
          service_internal::invoke_unary_rpc<grpc::ByteBuffer>(
              opts,
              &caller_cancel,
              [&stub, &req](
                  grpc::ClientContext* ctx,
                  grpc::ByteBuffer* resp_ptr,
                  std::function<void(grpc::Status)> on_done) {
                stub.UnaryCall(
                    ctx,
                    "/woof.test.BridgeService/Slow",
                    grpc::StubOptions{},
                    &req,
                    resp_ptr,
                    std::move(on_done));
              }));
    } catch (const cancelled&) { caught_cancelled = true; }

    canceller.join();
    EXPECT_TRUE(caught_cancelled);
  }

  // Deadline propagation from caller cancellation context.
  {
    cancellation caller_cancel;
    caller_cancel.set_deadline(cancellation::clock::now() + 25ms);

    const grpc::ByteBuffer req = _encode_buffer("wait");
    bool caught_deadline_or_cancel = false;
    try {
      (void)co::sync_wait(
          service_internal::invoke_unary_rpc<grpc::ByteBuffer>(
              call_options{},
              &caller_cancel,
              [&stub, &req](
                  grpc::ClientContext* ctx,
                  grpc::ByteBuffer* resp_ptr,
                  std::function<void(grpc::Status)> on_done) {
                stub.UnaryCall(
                    ctx,
                    "/woof.test.BridgeService/Slow",
                    grpc::StubOptions{},
                    &req,
                    resp_ptr,
                    std::move(on_done));
              }));
    } catch (const deadline_exceeded&) {
      caught_deadline_or_cancel = true;
    } catch (const cancelled&) { caught_deadline_or_cancel = true; }

    EXPECT_TRUE(caught_deadline_or_cancel);
  }

  server->Shutdown();
  server->Wait();
}

TEST_F(GrpcBridgeTest, DeferredWhenAllWithTemporaryOptionsAndLambda) {
  context_container server_contexts;
  server_contexts.override_factory<_tracked_request_context>(
      []() { return std::make_unique<_tracked_request_context>(); });
  handler_registry<_bridge_echo_handler> echo_reg;

  _callback_test_service service(
      server_contexts, co::event_engine_scheduler(), nullptr);

  grpc::ServerBuilder builder;
  int port = 0;
  builder.AddListeningPort(
      "127.0.0.1:0", grpc::InsecureServerCredentials(), &port);
  builder.RegisterService(&service);
  std::unique_ptr<grpc::Server> server = builder.BuildAndStart();
  ASSERT_NE(server, nullptr);
  ASSERT_GT(port, 0);

  std::shared_ptr<grpc::Channel> channel = grpc::CreateChannel(
      "127.0.0.1:" + std::to_string(port), grpc::InsecureChannelCredentials());
  grpc::GenericStub stub(channel);

  std::vector<future<grpc::ByteBuffer>> calls;
  for (int i = 0; i < 4; ++i) {
    call_options temp_opts;
    temp_opts.timeout = 5s;
    temp_opts.metadata.emplace_back(
        "x-client-id", "batch-" + std::to_string(i));
    grpc::ByteBuffer req = _encode_buffer("msg-" + std::to_string(i));
    calls.push_back(
        service_internal::invoke_unary_rpc<grpc::ByteBuffer>(
            std::move(temp_opts),
            nullptr,
            [&stub, req = std::move(req)](
                grpc::ClientContext* ctx,
                grpc::ByteBuffer* resp_ptr,
                std::function<void(grpc::Status)> on_done) {
              stub.UnaryCall(
                  ctx,
                  "/woof.test.BridgeService/Echo",
                  grpc::StubOptions{},
                  &req,
                  resp_ptr,
                  std::move(on_done));
            }));
  }

  const std::vector<grpc::ByteBuffer> results =
      co::sync_wait(co::when_all(std::move(calls)));
  ASSERT_EQ(results.size(), 4U);
  for (int i = 0; i < 4; ++i) {
    EXPECT_EQ(
        _decode_buffer(results[i]),
        "batch-" + std::to_string(i) + ":msg-" + std::to_string(i));
  }

  server->Shutdown();
  server->Wait();
}

} // namespace
} // namespace woof
