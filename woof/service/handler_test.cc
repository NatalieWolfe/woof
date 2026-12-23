#include "woof/service/handler.h"

#include <array>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "woof/co/future.h"
#include "woof/co/inline_scheduler.h"
#include "woof/co/sync_wait.h"
#include "woof/context/context.h"
#include "woof/context/context_container.h"
#include "woof/context/context_registry.h"
#include "woof/service/call_options.h"
#include "woof/service/cancellation.h"
#include "woof/service/rpc_metadata.h"

namespace woof {
namespace {

struct _fake_request {
  std::string message;
};

struct _fake_response {
  std::string reply;
};

struct _fake_service {
  static constexpr std::string_view service_name = "woof.test.FakeService";
  static constexpr std::array<std::string_view, 1> method_names = {"Ping"};

  struct ping {
    using service_type = _fake_service;
    using request_type = _fake_request;
    using response_type = _fake_response;
    static constexpr std::string_view method_name = "Ping";
    static constexpr std::string_view full_method_name =
        "/woof.test.FakeService/Ping";
  };
};

struct _invalid_tag {
  static constexpr std::string_view service_name = "missing_methods";
};

class _prefix_server_context : public server_context<> {
public:
  std::string prefix = "srv:";
};

class _audit_request_context :
    public request_context<dependencies<_prefix_server_context, rpc_metadata>> {
public:
  std::string tag() const {
    return get<_prefix_server_context>().prefix +
        get<rpc_metadata>().get_incoming("x-caller").value_or("anon");
  }
};

const context_registry<_prefix_server_context> _prefix_ctx_reg;
const context_registry<_audit_request_context> _audit_ctx_reg;

class _ping_handler final :
    public handler<
        _fake_service::ping,
        dependencies<_audit_request_context, cancellation, rpc_metadata>> {
protected:
  future<void> run() override {
    EXPECT_FALSE(get<cancellation>().is_cancelled());
    get<rpc_metadata>().add_initial_metadata("x-handled", "yes");
    response().reply =
        get<_audit_request_context>().tag() + ":" + request().message;
    co_return;
  }
};

class _duplicate_ping_handler final : public handler<_fake_service::ping> {
protected:
  future<void> run() override { co_return; }
};

class HandlerTest : public ::testing::Test {};

TEST_F(HandlerTest, TagConceptsMatchValidAndRejectInvalid) {
  static_assert(is_service_tag<_fake_service>);
  static_assert(is_endpoint_tag<_fake_service::ping>);
  static_assert(!is_service_tag<_invalid_tag>);
  static_assert(!is_endpoint_tag<_fake_service>);
  static_assert(!is_endpoint_tag<_invalid_tag>);

  call_options opts;
  EXPECT_TRUE(opts.propagate_deadline);
  EXPECT_TRUE(opts.propagate_cancellation);
}

TEST_F(HandlerTest, RegistersAndExecutesHandlerWithContextDependencies) {
  service_registry<_fake_service> svc_reg;
  handler_registry<_ping_handler> handler_reg;

  const std::optional<service_internal::service_descriptor> svc_desc =
      service_internal::find_service_descriptor(_fake_service::service_name);
  ASSERT_TRUE(svc_desc.has_value());
  ASSERT_EQ(svc_desc->method_names.size(), 1U);
  EXPECT_EQ(svc_desc->method_names[0], "Ping");

  const std::optional<service_internal::handler_descriptor> handler_desc =
      service_internal::find_handler_descriptor(
          _fake_service::service_name, _fake_service::ping::method_name);
  ASSERT_TRUE(handler_desc.has_value());
  EXPECT_EQ(
      handler_desc->full_method_name, _fake_service::ping::full_method_name);

  co::inline_scheduler sched;
  context_container root;
  co::sync_wait(
      root.init_server_contexts(handler_desc->dependencies, sched), sched);

  std::unique_ptr<context_container> child = root.create_child();
  auto meta = std::make_unique<rpc_metadata>();
  meta->add_incoming_metadata("x-caller", "wolf");
  child->override_instance<rpc_metadata>(std::move(meta));
  co::sync_wait(
      child->init_request_contexts(handler_desc->dependencies, sched), sched);

  _fake_request req{.message = "hello"};
  _fake_response resp;
  std::unique_ptr<service_internal::handler_instance_base> instance =
      handler_desc->factory(*child, &req, &resp);
  co::sync_wait(instance->invoke(), sched);

  EXPECT_EQ(resp.reply, "srv:wolf:hello");
  ASSERT_EQ(child->get<rpc_metadata>().outgoing_initial().size(), 1U);
  EXPECT_EQ(child->get<rpc_metadata>().outgoing_initial()[0].second, "yes");
}

TEST_F(HandlerTest, DuplicateHandlerRegistrationThrows) {
  handler_registry<_ping_handler> first;
  EXPECT_THROW(
      (handler_registry<_duplicate_ping_handler>()), std::runtime_error);
}

TEST_F(HandlerTest, ListServiceHandlersFiltersByServiceName) {
  handler_registry<_ping_handler> reg;
  const std::vector<service_internal::handler_descriptor> handlers =
      service_internal::list_service_handlers(_fake_service::service_name);
  ASSERT_EQ(handlers.size(), 1U);
  EXPECT_EQ(handlers[0].method_name, "Ping");
  EXPECT_TRUE(
      service_internal::list_service_handlers("unknown.Service").empty());
}

} // namespace
} // namespace woof
