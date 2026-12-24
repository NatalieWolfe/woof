#pragma once

#include <concepts>
#include <cstdint>
#include <memory>
#include <source_location>
#include <string>
#include <unordered_map>

namespace woof {

/**
 * @brief Base class for static service configuration flag providers.
 *
 * Subclasses override flags() to supply Tier 2 flag values that sit above
 * compiled defaults and below explicit CLI arguments.
 */
class config {
public:
  using flags_type = std::unordered_map<std::string, std::string>;

  virtual ~config();

  /**
   * @brief Returns flag-name-to-raw-value overrides for this configuration.
   */
  [[nodiscard]] virtual flags_type flags() = 0;
};

namespace service_internal {

// Registers a config instance with woof::flags Tier 2 config sources.
[[nodiscard]] std::uint64_t register_config_instance(
    std::shared_ptr<config> instance,
    std::source_location location = std::source_location::current());

// Unregisters a previously registered config instance.
void unregister_config_instance(std::uint64_t source_id) noexcept;

} // namespace service_internal

/**
 * @brief Static registration helper binding a woof::config subclass to flags.
 *
 * Typically declared as a static object inside an alwayslink cc_library.
 *
 * @tparam T Default-initializable subclass of woof::config.
 */
template <typename T>
  requires std::derived_from<T, config> && std::default_initializable<T>
class config_registry {
public:
  /**
   * @brief Constructs T and registers it as a Tier 2 config flag source.
   *
   * @param location Source location where the config was registered.
   */
  explicit config_registry(
      std::source_location location = std::source_location::current())
      : _source_id(
            service_internal::register_config_instance(
                std::make_shared<T>(), location)) {}

  /**
   * @brief Unregisters this config source.
   */
  ~config_registry() {
    service_internal::unregister_config_instance(_source_id);
  }

  config_registry(const config_registry&) = delete;
  config_registry& operator=(const config_registry&) = delete;
  config_registry(config_registry&&) = delete;
  config_registry& operator=(config_registry&&) = delete;

private:
  std::uint64_t _source_id = 0;
};

} // namespace woof
