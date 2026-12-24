#include "woof/service/credentials_provider.h"

#include <memory>
#include <typeindex>
#include <vector>

#include "gtest/gtest.h"

#include "woof/co/inline_scheduler.h"
#include "woof/co/sync_wait.h"
#include "woof/context/context.h"
#include "woof/context/context_container.h"
#include "woof/context/context_registry.h"

namespace woof {
namespace {

class _mtls_credentials_provider final : public credentials_provider {
public:
  server_credentials_config server_credentials() const override {
    return server_credentials_config{
        .mode = credentials_mode::MTLS,
        .tls =
            {
                .certificate_chain = "server-cert",
                .private_key = "server-key",
                .root_certificates = "ca-cert",
            },
        .require_client_certificate = true,
    };
  }

  client_credentials_config client_credentials() const override {
    return client_credentials_config{
        .mode = credentials_mode::MTLS,
        .tls =
            {
                .certificate_chain = "client-cert",
                .private_key = "client-key",
                .root_certificates = "ca-cert",
            },
        .target_name_override = "woof.internal",
    };
  }
};

class CredentialsProviderTest : public ::testing::Test {};

TEST_F(CredentialsProviderTest, IsServerContextAndDefaultsToInsecure) {
  static_assert(is_server_context<credentials_provider>);
  static_assert(!is_request_context<credentials_provider>);
  EXPECT_TRUE(
      context_internal::has_context_descriptor(
          std::type_index(typeid(credentials_provider))));

  co::inline_scheduler sched;
  context_container root;
  const std::vector<context_dependency> deps = {
      make_context_dependency<credentials_provider>()};
  co::sync_wait(root.init_server_contexts(deps, sched), sched);

  const credentials_provider& provider = root.get<credentials_provider>();
  EXPECT_EQ(provider.server_credentials().mode, credentials_mode::INSECURE);
  EXPECT_FALSE(provider.server_credentials().require_client_certificate);
  EXPECT_EQ(provider.client_credentials().mode, credentials_mode::INSECURE);
}

TEST_F(CredentialsProviderTest, ResolvesCustomProviderInContextContainer) {
  co::inline_scheduler sched;
  context_container root;
  root.override_factory<credentials_provider>(default_context_factory<
                                              credentials_provider,
                                              _mtls_credentials_provider>{});

  const std::vector<context_dependency> deps = {
      make_context_dependency<credentials_provider>()};
  co::sync_wait(root.init_server_contexts(deps, sched), sched);

  const credentials_provider& provider = root.get<credentials_provider>();
  const server_credentials_config srv_cfg = provider.server_credentials();
  EXPECT_EQ(srv_cfg.mode, credentials_mode::MTLS);
  EXPECT_TRUE(srv_cfg.require_client_certificate);
  EXPECT_EQ(srv_cfg.tls.certificate_chain, "server-cert");

  const client_credentials_config cli_cfg = provider.client_credentials();
  EXPECT_EQ(cli_cfg.mode, credentials_mode::MTLS);
  EXPECT_EQ(cli_cfg.target_name_override, "woof.internal");
}

} // namespace
} // namespace woof
