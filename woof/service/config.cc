#include "woof/service/config.h"

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <utility>

#include "woof/flags/parser.h"

namespace woof {

config::~config() = default;

namespace service_internal {

std::uint64_t register_config_instance(std::shared_ptr<config> instance) {
  if (!instance) {
    throw std::invalid_argument("Config instance must not be null.");
  }
  return flags_internal::register_config_source(
      [instance = std::move(instance)]() { return instance->flags(); });
}

void unregister_config_instance(std::uint64_t source_id) noexcept {
  flags_internal::unregister_config_source(source_id);
}

} // namespace service_internal

} // namespace woof
