#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "woof/co/scheduler.h"
#include "woof/context/context_container.h"
#include "woof/service/handler.h"

namespace woof {

/**
 * @brief Configuration options controlling woof::server binding and shutdown.
 */
struct server_options {
  std::string listen_address;
  std::optional<std::uint16_t> port;
  bool install_signal_handlers = true;
  std::chrono::nanoseconds shutdown_grace_period = std::chrono::seconds(5);
  co::scheduler* scheduler = nullptr;
};

/**
 * @brief Coroutine-native gRPC server runtime.
 *
 * Validates attached service handlers and context DAGs, eagerly initializes
 * server_context dependencies concurrently before binding the listening port,
 * serves incoming RPCs via registered gRPC CallbackService implementations,
 * handles SIGINT/SIGTERM via an async-signal-safe self-pipe, and destroys
 * server_contexts in strict reverse dependency order on shutdown.
 *
 * Thread safety: shutdown() is thread-safe and idempotent.
 */
class server {
public:
  /**
   * @brief Constructs a server with the given options.
   */
  explicit server(server_options options = {});

  /**
   * @brief Unconditionally shuts down the server if running.
   */
  ~server();

  server(const server&) = delete;
  server& operator=(const server&) = delete;
  server(server&&) = delete;
  server& operator=(server&&) = delete;

  /**
   * @brief Attaches a service identified by ServiceTag before start().
   */
  template <is_service_tag ServiceTag>
  void attach_service() {
    attach_service_by_name(ServiceTag::service_name);
  }

  /**
   * @brief Attaches a registered service by proto full name before start().
   *
   * @throws std::invalid_argument If service_name is empty.
   * @throws std::logic_error      If called after start().
   */
  void attach_service_by_name(std::string_view service_name);

  /**
   * @brief Validates services/DAG, initializes server_contexts, and binds port.
   *
   * @throws std::runtime_error On missing handlers, DAG validation failure, or
   *   gRPC server bind failure.
   */
  void start();

  /**
   * @brief Blocks until shutdown() is called or SIGINT/SIGTERM is received.
   */
  void run();

  /**
   * @brief Gracefully shuts down the gRPC server and destroys server_contexts.
   *
   * Idempotent and thread-safe.
   */
  void shutdown();

  /**
   * @brief Returns the actual TCP port bound after start(), or 0 if unbound.
   */
  [[nodiscard]] std::uint16_t bound_port() const noexcept;

  /**
   * @brief Returns the initialized server_context container.
   *
   * @throws std::logic_error If the server is not currently started.
   */
  [[nodiscard]] const context_container& server_contexts() const;

private:
  struct _impl;
  std::unique_ptr<_impl> _impl_ptr;
};

} // namespace woof
