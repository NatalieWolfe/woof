#include "woof/testing/test_server.h"

#include <array>
#include <atomic>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "gtest/gtest.h"

#include "woof/co/event_engine_scheduler.h"
#include "woof/co/future.h"
#include "woof/co/inline_scheduler.h"
#include "woof/co/sleep.h"
#include "woof/context/context.h"
#include "woof/context/context_registry.h"
#include "woof/errors/status.h"
#include "woof/flags/flags.h"
#include "woof/flags/scoped_override.h"
#include "woof/service/call_options.h"
#include "woof/service/cancellation.h"
#include "woof/service/config.h"
#include "woof/service/handler.h"
#include "woof/service/rpc_metadata.h"
#include "woof/service/rpc_observer.h"

namespace woof::testing {
namespace {

using namespace std::chrono_literals;

flag_registry<std::string, "test_srv_greeting", "hello", "Greeting flag.">
    _greeting_flag;

struct _echo_req {
  std::string text;
};

struct _echo_resp {
  std::string text;
};

struct _echo_service {
  static constexpr std::string_view service_name = "woof.test.UnitEcho";
  static constexpr std::array<std::string_view, 2> method_names = {
      "Echo", "Delayed"};

  struct echo {
    using service_type = _echo_service;
    using request_type = _echo_req;
    using response_type = _echo_resp;
    static constexpr std::string_view method_name = "Echo";
    static constexpr std::string_view full_method_name =
        "/woof.test.UnitEcho/Echo";
  };

  struct delayed {
    using service_type = _echo_service;
    using request_type = _echo_req;
    using response_type = _echo_resp;
    static constexpr std::string_view method_name = "Delayed";
    static constexpr std::string_view full_method_name =
        "/woof.test.UnitEcho/Delayed";
  };
};

class _db_context : public server_context<> {
public:
  virtual ~_db_context() override = default;
  virtual std::string prefix() const { return "prod"; }
};

class _fake_db_context final : public _db_context {
public:
  std::string prefix() const override { return "fake"; }
};

class _auth_request_context :
    public request_context<dependencies<_db_context, rpc_metadata>> {
public:
  virtual ~_auth_request_context() override = default;

  virtual std::string summary() const {
    return get<_db_context>().prefix() + ":" +
        get<rpc_metadata>().get_incoming("x-user").value_or("anon");
  }
};

class _fake_auth_request_context final : public _auth_request_context {
public:
  std::string summary() const override { return "override-user"; }
};

const context_registry<_db_context> _db_reg;
const context_registry<_auth_request_context> _auth_reg;

class _unit_echo_handler final :
    public handler<
        _echo_service::echo,
        dependencies<_auth_request_context, cancellation, rpc_metadata>> {
protected:
  future<void> run() override {
    if (request().text == "bad") { throw invalid_argument("invalid text"); }
    if (request().text == "crash") { throw std::runtime_error("unexpected"); }
    if (get<cancellation>().is_cancelled()) {
      throw cancelled("request cancelled");
    }

    get<rpc_metadata>().add_initial_metadata("x-init", "1");
    get<rpc_metadata>().add_trailing_metadata("x-trail", "2");
    response().text = _greeting_flag() + "|" +
        get<_auth_request_context>().summary() + "|" + request().text;
    co_return;
  }
};

class _unit_delayed_handler final :
    public handler<_echo_service::delayed, dependencies<cancellation>> {
protected:
  future<void> run() override {
    co_await co::sleep_for(50ms);
    if (get<cancellation>().is_cancelled()) {
      throw cancelled("delayed cancelled");
    }
    const std::optional<std::chrono::nanoseconds> rem =
        get<cancellation>().remaining_time();
    response().text = rem.has_value() ? "with-deadline" : "no-deadline";
    co_return;
  }
};

class _recording_observer final : public rpc_observer {
public:
  void on_start(const rpc_start_info& info) override { starts.push_back(info); }

  void on_finish(const rpc_finish_info& info) override {
    finishes.push_back(info);
  }

  std::vector<rpc_start_info> starts;
  std::vector<rpc_finish_info> finishes;
};

// Abstract request_context with NO global context_registry (like a generated
// client interface in unit tests without woof_service_client).
class _unregistered_client_interface : public request_context<> {
public:
  virtual ~_unregistered_client_interface() override = default;
  virtual std::string fetch(std::string_view input) = 0;
};

class _mock_client_impl final : public _unregistered_client_interface {
public:
  std::string fetch(std::string_view input) override {
    return "mocked:" + std::string(input);
  }
};

struct _client_caller_service {
  static constexpr std::string_view service_name = "woof.test.ClientCaller";
  static constexpr std::array<std::string_view, 1> method_names = {"Call"};

  struct call {
    using service_type = _client_caller_service;
    using request_type = _echo_req;
    using response_type = _echo_resp;
    static constexpr std::string_view method_name = "Call";
    static constexpr std::string_view full_method_name =
        "/woof.test.ClientCaller/Call";
  };
};

class _client_caller_handler final :
    public handler<
        _client_caller_service::call,
        dependencies<_unregistered_client_interface>> {
protected:
  future<void> run() override {
    response().text =
        get<_unregistered_client_interface>().fetch(request().text);
    co_return;
  }
};

class TestServerTest : public ::testing::Test {};

TEST_F(TestServerTest, ExecutesFullDagMetadataFlagsAndObserverInProcess) {
  handler_registry<_unit_echo_handler> echo_reg;
  handler_registry<_unit_delayed_handler> delayed_reg;

  auto observer = std::make_unique<_recording_observer>();
  _recording_observer* observer_ptr = observer.get();

  {
    const scoped_flag_override greeting_override(
        _greeting_flag, std::string("howl"));
    test_server srv;
    srv.attach_service<_echo_service>();
    srv.override_server_context<_db_context>(
        std::make_unique<_fake_db_context>());
    srv.override_server_context<rpc_observer>(std::move(observer));

    call_options opts;
    opts.metadata.emplace_back("X-User", "wolf");
    const _echo_resp resp =
        srv.call<_echo_service::echo>(_echo_req{.text = "moon"}, opts);

    EXPECT_EQ(resp.text, "howl|fake:wolf|moon");
    ASSERT_EQ(srv.last_initial_metadata().size(), 1U);
    EXPECT_EQ(srv.last_initial_metadata()[0].first, "x-init");
    ASSERT_EQ(srv.last_trailing_metadata().size(), 1U);
    EXPECT_EQ(srv.last_trailing_metadata()[0].first, "x-trail");

    ASSERT_EQ(observer_ptr->starts.size(), 1U);
    EXPECT_EQ(observer_ptr->starts[0].peer, "in-process");
    ASSERT_EQ(observer_ptr->finishes.size(), 1U);
    EXPECT_EQ(observer_ptr->finishes[0].status, status_code::OK);
  }

  // Flag override is restored when greeting_override goes out of scope.
  EXPECT_EQ(_greeting_flag(), "hello");
}

TEST_F(TestServerTest, RequestContextOverrideAndErrorMapping) {
  handler_registry<_unit_echo_handler> echo_reg;
  handler_registry<_unit_delayed_handler> delayed_reg;

  test_server srv;
  srv.attach_service<_echo_service>();
  srv.override_request_context<_auth_request_context>(
      std::make_unique<_fake_auth_request_context>());

  const _echo_resp overridden =
      srv.call<_echo_service::echo>(_echo_req{.text = "one"});
  EXPECT_EQ(overridden.text, "hello|override-user|one");

  // One-shot request override is consumed; subsequent call uses real DAG.
  const _echo_resp real =
      srv.call<_echo_service::echo>(_echo_req{.text = "two"});
  EXPECT_EQ(real.text, "hello|prod:anon|two");

  EXPECT_THROW(
      (void)srv.call<_echo_service::echo>(_echo_req{.text = "bad"}),
      invalid_argument);
  EXPECT_THROW(
      (void)srv.call<_echo_service::echo>(_echo_req{.text = "crash"}),
      internal_error);
}

TEST_F(TestServerTest, SupportsVirtualTimeInlineSchedulerAndCancellation) {
  handler_registry<_unit_echo_handler> echo_reg;
  handler_registry<_unit_delayed_handler> delayed_reg;

  auto cancel_root = std::make_shared<cancellation>();
  cancel_root->cancel();

  test_server srv(co::event_engine_scheduler());
  srv.attach_service<_echo_service>();
  srv.override_request_context<cancellation>(cancel_root->create_linked());

  EXPECT_THROW(
      (void)srv.call<_echo_service::delayed>(_echo_req{.text = "wait"}),
      cancelled);

  call_options opts;
  opts.timeout = 5s;
  const _echo_resp resp =
      srv.call<_echo_service::delayed>(_echo_req{.text = "ok"}, opts);
  EXPECT_EQ(resp.text, "with-deadline");
}

TEST_F(
    TestServerTest,
    AutoAttachesRegisteredHandlersAndThrowsUnimplementedForUnlinkedMethods) {
  handler_registry<_unit_echo_handler> echo_reg;

  test_server srv;
  const _echo_resp resp =
      srv.call<_echo_service::echo>(_echo_req{.text = "solo"});
  EXPECT_EQ(resp.text, "hello|prod:anon|solo");

  EXPECT_THROW(
      (void)srv.call<_echo_service::delayed>(_echo_req{.text = "missing"}),
      unimplemented);
}

TEST_F(TestServerTest, AutoAppliesConfigFlagsWhileRespectingScopedOverrides) {
  class _greeting_config : public config {
  public:
    flags_type flags() override { return {{"test_srv_greeting", "bark"}}; }
  };

  handler_registry<_unit_echo_handler> echo_reg;
  config_registry<_greeting_config> cfg_reg;

  {
    const scoped_flag_override reset_guard(
        _greeting_flag, std::string("hello"));
    // Active override takes precedence over auto-applied config flags.
    test_server overridden_srv;
    const _echo_resp overridden =
        overridden_srv.call<_echo_service::echo>(_echo_req{.text = "one"});
    EXPECT_EQ(overridden.text, "hello|prod:anon|one");
  }

  // Without an active override, test_server auto-applies config flags.
  const scoped_flag_override restore_default(
      _greeting_flag, std::string("hello"));
  flags_internal::reset_all_flags();
  test_server config_srv;
  const _echo_resp from_config =
      config_srv.call<_echo_service::echo>(_echo_req{.text = "two"});
  EXPECT_EQ(from_config.text, "bark|prod:anon|two");
}

TEST_F(
    TestServerTest,
    OverridesUnregisteredRequestContextInterfaceWithoutGlobalRegistry) {
  handler_registry<_client_caller_handler> caller_reg;

  test_server srv;
  srv.attach_service<_client_caller_service>();
  srv.override_request_context<_unregistered_client_interface>(
      std::make_unique<_mock_client_impl>());

  const _echo_resp resp =
      srv.call<_client_caller_service::call>(_echo_req{.text = "ping"});
  EXPECT_EQ(resp.text, "mocked:ping");
}

} // namespace
} // namespace woof::testing
