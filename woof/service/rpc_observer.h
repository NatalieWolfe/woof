#pragma once

#include <chrono>
#include <string>

#include "woof/context/context.h"
#include "woof/errors/status.h"

namespace woof {

/**
 * @brief Metadata snapshot passed to rpc_observer::on_start().
 */
struct rpc_start_info {
  std::string service_name;
  std::string method_name;
  std::string full_method_name;
  std::string peer;
  std::string auth_identity;
  std::chrono::steady_clock::time_point start_time;
};

/**
 * @brief Completion summary passed to rpc_observer::on_finish().
 */
struct rpc_finish_info {
  std::string service_name;
  std::string method_name;
  std::string full_method_name;
  std::string peer;
  std::string auth_identity;
  status_code status = status_code::OK;
  std::string status_message;
  std::chrono::nanoseconds duration{0};
};

/**
 * @brief Optional server-scoped lifecycle observer for incoming RPCs.
 *
 * Applications may register a custom implementation via
 * woof::context_registry<woof::rpc_observer> to record metrics, traces, or
 * audit logs. When unregistered, observation hooks are skipped.
 */
class rpc_observer : public server_context<> {
public:
  ~rpc_observer() override;

  /**
   * @brief Invoked when an incoming RPC dispatch begins.
   *
   * @param info Initial RPC identity and timestamp snapshot.
   */
  virtual void on_start(const rpc_start_info& info);

  /**
   * @brief Invoked when an incoming RPC completes, before response Finish().
   *
   * @param info Final RPC status and duration summary.
   */
  virtual void on_finish(const rpc_finish_info& info);
};

} // namespace woof
