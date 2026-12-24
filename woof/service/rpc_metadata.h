#pragma once

#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "woof/context/context.h"

namespace woof {

/**
 * @brief Thread-safe per-request metadata, peer, and auth identity context.
 *
 * Exposes incoming request metadata (matched case-insensitively on ASCII keys),
 * outgoing initial and trailing response metadata buffers, and caller peer /
 * authenticated identity strings.
 *
 * Thread safety: Internally synchronized; all methods are safe to invoke
 * concurrently.
 */
class rpc_metadata : public request_context<> {
public:
  using metadata_entry = std::pair<std::string, std::string>;
  using metadata_list = std::vector<metadata_entry>;

  rpc_metadata() = default;
  ~rpc_metadata() override = default;

  /**
   * @brief Returns a snapshot of all incoming metadata entries.
   */
  [[nodiscard]] metadata_list incoming() const;

  /**
   * @brief Returns the first incoming metadata value matching key.
   *
   * @param key Metadata key (case-insensitive ASCII lookup).
   */
  [[nodiscard]] std::optional<std::string>
  get_incoming(std::string_view key) const;

  /**
   * @brief Returns all incoming metadata values matching key in order.
   *
   * @param key Metadata key (case-insensitive ASCII lookup).
   */
  [[nodiscard]] std::vector<std::string>
  get_all_incoming(std::string_view key) const;

  /**
   * @brief Appends an outgoing initial response metadata entry.
   *
   * @throws std::invalid_argument If key is empty.
   */
  void add_initial_metadata(std::string key, std::string value);

  /**
   * @brief Appends an outgoing trailing response metadata entry.
   *
   * @throws std::invalid_argument If key is empty.
   */
  void add_trailing_metadata(std::string key, std::string value);

  /**
   * @brief Returns a snapshot of outgoing initial response metadata.
   */
  [[nodiscard]] metadata_list outgoing_initial() const;

  /**
   * @brief Returns a snapshot of outgoing trailing response metadata.
   */
  [[nodiscard]] metadata_list outgoing_trailing() const;

  /**
   * @brief Returns the peer endpoint URI string, or empty if unavailable.
   */
  [[nodiscard]] std::string peer() const;

  /**
   * @brief Returns the authenticated peer identity, or empty if
   * unauthenticated.
   */
  [[nodiscard]] std::string auth_identity() const;

  /**
   * @brief Replaces all incoming metadata entries.
   *
   * @throws std::invalid_argument If any entry key is empty.
   */
  void set_incoming_metadata(metadata_list entries);

  /**
   * @brief Appends a single incoming metadata entry.
   *
   * @throws std::invalid_argument If key is empty.
   */
  void add_incoming_metadata(std::string key, std::string value);

  /**
   * @brief Sets the peer endpoint URI string.
   */
  void set_peer(std::string peer);

  /**
   * @brief Sets the authenticated peer identity string.
   */
  void set_auth_identity(std::string auth_identity);

private:
  mutable std::mutex _mutex;
  metadata_list _incoming;
  metadata_list _outgoing_initial;
  metadata_list _outgoing_trailing;
  std::string _peer;
  std::string _auth_identity;
};

} // namespace woof
