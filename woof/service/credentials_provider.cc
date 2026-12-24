#include "woof/service/credentials_provider.h"

#include "woof/context/context_registry.h"

namespace woof {
namespace {

const context_internal::default_context_registry<credentials_provider>
    _default_credentials_registration(
        default_context_factory<
            credentials_provider,
            insecure_credentials_provider>{});

} // namespace

credentials_provider::~credentials_provider() = default;

server_credentials_config
insecure_credentials_provider::server_credentials() const {
  return server_credentials_config{
      .mode = credentials_mode::INSECURE,
  };
}

client_credentials_config
insecure_credentials_provider::client_credentials() const {
  return client_credentials_config{
      .mode = credentials_mode::INSECURE,
  };
}

} // namespace woof
