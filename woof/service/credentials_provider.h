#pragma once

#include <string>

#include "woof/context/context.h"

namespace woof {

/**
 * @brief Transport security mode for gRPC servers and clients.
 */
enum class credentials_mode {
  INSECURE = 0,
  TLS = 1,
  MTLS = 2,
};

/**
 * @brief PEM-encoded TLS/mTLS key and certificate material.
 */
struct tls_credentials {
  std::string certificate_chain;
  std::string private_key;
  std::string root_certificates;
};

/**
 * @brief Server-side transport credentials configuration.
 */
struct server_credentials_config {
  credentials_mode mode = credentials_mode::INSECURE;
  tls_credentials tls;
  bool require_client_certificate = false;
};

/**
 * @brief Client-side transport credentials configuration.
 */
struct client_credentials_config {
  credentials_mode mode = credentials_mode::INSECURE;
  tls_credentials tls;
  std::string target_name_override;
};

/**
 * @brief Server-scoped context providing gRPC transport credentials.
 *
 * Applications may register a custom implementation via
 * woof::context_registry<woof::credentials_provider> to configure TLS or mTLS.
 * When unregistered, servers and clients default to INSECURE credentials.
 */
class credentials_provider : public server_context<> {
public:
  ~credentials_provider() override;

  /**
   * @brief Returns credentials configuration used by woof::server.
   */
  [[nodiscard]] virtual server_credentials_config
  server_credentials() const = 0;

  /**
   * @brief Returns credentials configuration used by generated RPC clients.
   */
  [[nodiscard]] virtual client_credentials_config
  client_credentials() const = 0;
};

/**
 * @brief Default credentials_provider returning INSECURE configurations.
 */
class insecure_credentials_provider final : public credentials_provider {
public:
  /**
   * @brief Returns an INSECURE server_credentials_config.
   */
  [[nodiscard]] server_credentials_config server_credentials() const override;

  /**
   * @brief Returns an INSECURE client_credentials_config.
   */
  [[nodiscard]] client_credentials_config client_credentials() const override;
};

} // namespace woof
