#include "woof/service/server.h"

#include <array>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <unistd.h>
#include <vector>

#include <grpcpp/generic/generic_stub.h>
#include <grpcpp/grpcpp.h>
#include <grpcpp/impl/rpc_service_method.h>
#include <grpcpp/impl/server_callback_handlers.h>
#include <gtest/gtest.h>

#include "woof/co/future.h"
#include "woof/co/inline_scheduler.h"
#include "woof/co/sleep.h"
#include "woof/co/sync_wait.h"
#include "woof/context/context.h"
#include "woof/context/context_registry.h"
#include "woof/flags/flags.h"
#include "woof/service/call_options.h"
#include "woof/service/grpc_bridge.h"
#include "woof/service/handler.h"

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

std::vector<std::string> _g_lifecycle_events;
std::mutex _g_lifecycle_mutex;
std::atomic<int> _g_concurrent_inits{0};
std::atomic<int> _g_max_concurrent_inits{0};

void _record_event(std::string event) {
  std::lock_guard<std::mutex> lock(_g_lifecycle_mutex);
  _g_lifecycle_events.push_back(std::move(event));
}

class _leaf_a_context : public server_context<> {
public:
  ~_leaf_a_context() override { _record_event("destroy:leaf_a"); }
  std::string value = "A";
};

class _leaf_b_context : public server_context<> {
public:
  ~_leaf_b_context() override { _record_event("destroy:leaf_b"); }
  std::string value = "B";
};

class _joined_context :
    public server_context<dependencies<_leaf_a_context, _leaf_b_context>> {
public:
  ~_joined_context() override { _record_event("destroy:joined"); }
  std::string combined() const {
    return get<_leaf_a_context>().value + "+" + get<_leaf_b_context>().value;
  }
};

const context_registry<_leaf_a_context>
    _leaf_a_reg([]() -> future<std::unique_ptr<_leaf_a_context>> {
      const int active =
          _g_concurrent_inits.fetch_add(1, std::memory_order_acq_rel) + 1;
      int prev = _g_max_concurrent_inits.load(std::memory_order_relaxed);
      while (active > prev &&
             !_g_max_concurrent_inits.compare_exchange_weak(prev, active)) {}
      co_await co::sleep_for(20ms);
      _g_concurrent_inits.fetch_sub(1, std::memory_order_acq_rel);
      _record_event("init:leaf_a");
      co_return std::make_unique<_leaf_a_context>();
    });

const context_registry<_leaf_b_context>
    _leaf_b_reg([]() -> future<std::unique_ptr<_leaf_b_context>> {
      const int active =
          _g_concurrent_inits.fetch_add(1, std::memory_order_acq_rel) + 1;
      int prev = _g_max_concurrent_inits.load(std::memory_order_relaxed);
      while (active > prev &&
             !_g_max_concurrent_inits.compare_exchange_weak(prev, active)) {}
      co_await co::sleep_for(20ms);
      _g_concurrent_inits.fetch_sub(1, std::memory_order_acq_rel);
      _record_event("init:leaf_b");
      co_return std::make_unique<_leaf_b_context>();
    });

const context_registry<_joined_context> _joined_reg([](_leaf_a_context&,
                                                       _leaf_b_context&) {
  _record_event("init:joined");
  return std::make_unique<_joined_context>();
});

// Cycle contexts for fail-fast validation test.
class _cycle_b;
class _cycle_a : public server_context<> {};
class _cycle_b : public server_context<dependencies<_cycle_a>> {};

const context_registry<_cycle_a> _cycle_a_reg([](_cycle_b&) {
  return std::make_unique<_cycle_a>();
});
const context_registry<_cycle_b> _cycle_b_reg;

class _unregistered_dep : public server_context<> {};

struct _incomplete_service {
  static constexpr std::string_view service_name =
      "woof.test.IncompleteService";
  static constexpr std::array<std::string_view, 2> method_names = {
      "First", "Second"};

  struct first {
    using service_type = _incomplete_service;
    using request_type = grpc::ByteBuffer;
    using response_type = grpc::ByteBuffer;
    static constexpr std::string_view method_name = "First";
    static constexpr std::string_view full_method_name =
        "/woof.test.IncompleteService/First";
  };
};

class _first_only_handler final : public handler<_incomplete_service::first> {
protected:
  future<void> run() override { co_return; }
};

struct _cycle_service {
  static constexpr std::string_view service_name = "woof.test.CycleService";
  static constexpr std::array<std::string_view, 1> method_names = {"Call"};

  struct call {
    using service_type = _cycle_service;
    using request_type = grpc::ByteBuffer;
    using response_type = grpc::ByteBuffer;
    static constexpr std::string_view method_name = "Call";
    static constexpr std::string_view full_method_name =
        "/woof.test.CycleService/Call";
  };
};

class _cycle_handler final :
    public handler<_cycle_service::call, dependencies<_cycle_a>> {
protected:
  future<void> run() override { co_return; }
};

struct _missing_dep_service {
  static constexpr std::string_view service_name =
      "woof.test.MissingDepService";
  static constexpr std::array<std::string_view, 1> method_names = {"Call"};

  struct call {
    using service_type = _missing_dep_service;
    using request_type = grpc::ByteBuffer;
    using response_type = grpc::ByteBuffer;
    static constexpr std::string_view method_name = "Call";
    static constexpr std::string_view full_method_name =
        "/woof.test.MissingDepService/Call";
  };
};

class _missing_dep_handler final :
    public handler<
        _missing_dep_service::call,
        dependencies<_unregistered_dep>> {
protected:
  future<void> run() override { co_return; }
};

struct _echo_service {
  static constexpr std::string_view service_name = "woof.test.ServerEcho";
  static constexpr std::array<std::string_view, 1> method_names = {"Echo"};

  struct echo {
    using service_type = _echo_service;
    using request_type = grpc::ByteBuffer;
    using response_type = grpc::ByteBuffer;
    static constexpr std::string_view method_name = "Echo";
    static constexpr std::string_view full_method_name =
        "/woof.test.ServerEcho/Echo";
  };
};

class _server_echo_handler final :
    public handler<_echo_service::echo, dependencies<_joined_context>> {
protected:
  future<void> run() override {
    const std::string reply =
        get<_joined_context>().combined() + ":" + _decode_buffer(request());
    response() = _encode_buffer(reply);
    co_return;
  }
};

class _dummy_grpc_service final : public grpc::Service {
public:
  explicit _dummy_grpc_service(
      const service_internal::service_runtime_context& rt) {
    AddMethod(new grpc::internal::RpcServiceMethod(
        "/woof.test.ServerEcho/Echo",
        grpc::internal::RpcMethod::NORMAL_RPC,
        nullptr));
    MarkMethodCallback(
        0,
        new grpc::internal::
            CallbackUnaryHandler<grpc::ByteBuffer, grpc::ByteBuffer>(
                [rt](
                    grpc::CallbackServerContext* ctx,
                    const grpc::ByteBuffer* req,
                    grpc::ByteBuffer* resp) {
                  return service_internal::handle_unary_rpc(
                      ctx,
                      _echo_service::service_name,
                      _echo_service::echo::method_name,
                      req,
                      resp,
                      *rt.server_contexts,
                      *rt.scheduler,
                      rt.observer);
                }));
  }
};

service_internal::grpc_service_factory_fn _make_dummy_factory() {
  return [](const service_internal::service_runtime_context& rt)
             -> std::shared_ptr<void> {
    return std::make_shared<_dummy_grpc_service>(rt);
  };
}

class ServerTest : public ::testing::Test {};

TEST_F(ServerTest, MissingHandlerFailsFastBeforeBindingPort) {
  service_registry<_incomplete_service> svc_reg(_make_dummy_factory());
  handler_registry<_first_only_handler> partial_handler;

  server srv(
      server_options{
          .listen_address = "127.0.0.1",
          .port = 0,
          .install_signal_handlers = false,
      });
  srv.attach_service<_incomplete_service>();
  EXPECT_THROW(srv.start(), std::runtime_error);
  EXPECT_EQ(srv.bound_port(), 0U);
}

TEST_F(ServerTest, CycleAndMissingDependencyFailFastBeforePortBind) {
  {
    service_registry<_cycle_service> svc_reg(_make_dummy_factory());
    handler_registry<_cycle_handler> cycle_handler;

    server srv(
        server_options{
            .listen_address = "127.0.0.1",
            .port = 0,
            .install_signal_handlers = false,
        });
    srv.attach_service<_cycle_service>();
    EXPECT_THROW(srv.start(), std::runtime_error);
    EXPECT_EQ(srv.bound_port(), 0U);
  }
  {
    service_registry<_missing_dep_service> svc_reg(_make_dummy_factory());
    handler_registry<_missing_dep_handler> missing_handler;

    server srv(
        server_options{
            .listen_address = "127.0.0.1",
            .port = 0,
            .install_signal_handlers = false,
        });
    srv.attach_service<_missing_dep_service>();
    EXPECT_THROW(srv.start(), std::runtime_error);
    EXPECT_EQ(srv.bound_port(), 0U);
  }
}

TEST_F(ServerTest, EagerConcurrentInitEphemeralPortAndReverseShutdown) {
  {
    std::lock_guard<std::mutex> lock(_g_lifecycle_mutex);
    _g_lifecycle_events.clear();
  }
  _g_concurrent_inits.store(0);
  _g_max_concurrent_inits.store(0);

  service_registry<_echo_service> svc_reg(_make_dummy_factory());
  handler_registry<_server_echo_handler> echo_handler;

  scoped_flag_override addr_override("listen_address", "127.0.0.1");
  scoped_flag_override port_override("port", "0");

  {
    server srv(
        server_options{
            .install_signal_handlers = false,
        });
    srv.attach_service<_echo_service>();
    srv.start();

    ASSERT_GT(srv.bound_port(), 0U);
    EXPECT_EQ(_g_max_concurrent_inits.load(), 2);

    // Server contexts are already initialized immediately after start().
    EXPECT_EQ(srv.server_contexts().get<_joined_context>().combined(), "A+B");

    std::shared_ptr<grpc::Channel> channel = grpc::CreateChannel(
        "127.0.0.1:" + std::to_string(srv.bound_port()),
        grpc::InsecureChannelCredentials());
    grpc::GenericStub stub(channel);

    const grpc::ByteBuffer req = _encode_buffer("hi");
    const grpc::ByteBuffer resp = co::sync_wait(
        service_internal::invoke_unary_rpc<grpc::ByteBuffer>(
            call_options{},
            nullptr,
            [&stub, &req](
                grpc::ClientContext* ctx,
                grpc::ByteBuffer* resp_ptr,
                std::function<void(grpc::Status)> on_done) {
              stub.UnaryCall(
                  ctx,
                  "/woof.test.ServerEcho/Echo",
                  grpc::StubOptions{},
                  &req,
                  resp_ptr,
                  std::move(on_done));
            }));
    EXPECT_EQ(_decode_buffer(resp), "A+B:hi");

    srv.shutdown();
    srv.shutdown();
  }

  std::lock_guard<std::mutex> lock(_g_lifecycle_mutex);
  ASSERT_EQ(_g_lifecycle_events.size(), 6U);
  EXPECT_EQ(_g_lifecycle_events[2], "init:joined");
  EXPECT_EQ(_g_lifecycle_events[3], "destroy:joined");
}

TEST_F(ServerTest, GracefulShutdownOnSigterm) {
  service_registry<_echo_service> svc_reg(_make_dummy_factory());
  handler_registry<_server_echo_handler> echo_handler;

  server srv(
      server_options{
          .listen_address = "127.0.0.1",
          .port = 0,
          .install_signal_handlers = true,
      });
  srv.attach_service<_echo_service>();
  srv.start();
  ASSERT_GT(srv.bound_port(), 0U);

  std::thread runner([&srv] { srv.run(); });
  std::this_thread::sleep_for(20ms);
  ASSERT_EQ(::kill(::getpid(), SIGTERM), 0);
  runner.join();

  EXPECT_EQ(srv.bound_port(), 0U);
}

TEST_F(ServerTest, ConcurrentRunAndImmediateShutdownStressTest) {
  service_registry<_echo_service> svc_reg(_make_dummy_factory());
  handler_registry<_server_echo_handler> echo_handler;

  {
    server unstarted(server_options{.install_signal_handlers = false});
    EXPECT_THROW(unstarted.run(), std::logic_error);
  }

  for (int i = 0; i < 20; ++i) {
    server srv(
        server_options{
            .listen_address = "127.0.0.1",
            .port = 0,
            .install_signal_handlers = (i % 2 == 0),
        });
    srv.attach_service<_echo_service>();
    srv.start();
    ASSERT_GT(srv.bound_port(), 0U);

    std::thread runner([&srv] { srv.run(); });
    srv.shutdown();
    runner.join();
    srv.run();
    EXPECT_EQ(srv.bound_port(), 0U);
  }
}

} // namespace
} // namespace woof
