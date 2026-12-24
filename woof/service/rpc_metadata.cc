#include "woof/service/rpc_metadata.h"

#include <cctype>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "woof/context/context_registry.h"

namespace woof {
namespace {

const context_registry<rpc_metadata> _rpc_metadata_registry;

// Normalizes an ASCII metadata key to lowercase for case-insensitive lookup.
std::string _normalize_key(std::string_view key) {
  std::string result(key);
  for (char& ch : result) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return result;
}

} // namespace

rpc_metadata::metadata_list rpc_metadata::incoming() const {
  std::lock_guard<std::mutex> lock(_mutex);
  return _incoming;
}

std::optional<std::string>
rpc_metadata::get_incoming(std::string_view key) const {
  const std::string normalized = _normalize_key(key);
  std::lock_guard<std::mutex> lock(_mutex);
  for (const metadata_entry& entry : _incoming) {
    if (entry.first == normalized) { return entry.second; }
  }
  return std::nullopt;
}

std::vector<std::string>
rpc_metadata::get_all_incoming(std::string_view key) const {
  const std::string normalized = _normalize_key(key);
  std::vector<std::string> values;
  std::lock_guard<std::mutex> lock(_mutex);
  for (const metadata_entry& entry : _incoming) {
    if (entry.first == normalized) { values.push_back(entry.second); }
  }
  return values;
}

void rpc_metadata::add_initial_metadata(std::string key, std::string value) {
  if (key.empty()) {
    throw std::invalid_argument("Metadata key must not be empty.");
  }
  std::lock_guard<std::mutex> lock(_mutex);
  _outgoing_initial.emplace_back(std::move(key), std::move(value));
}

void rpc_metadata::add_trailing_metadata(std::string key, std::string value) {
  if (key.empty()) {
    throw std::invalid_argument("Metadata key must not be empty.");
  }
  std::lock_guard<std::mutex> lock(_mutex);
  _outgoing_trailing.emplace_back(std::move(key), std::move(value));
}

rpc_metadata::metadata_list rpc_metadata::outgoing_initial() const {
  std::lock_guard<std::mutex> lock(_mutex);
  return _outgoing_initial;
}

rpc_metadata::metadata_list rpc_metadata::outgoing_trailing() const {
  std::lock_guard<std::mutex> lock(_mutex);
  return _outgoing_trailing;
}

std::string rpc_metadata::peer() const {
  std::lock_guard<std::mutex> lock(_mutex);
  return _peer;
}

std::string rpc_metadata::auth_identity() const {
  std::lock_guard<std::mutex> lock(_mutex);
  return _auth_identity;
}

void rpc_metadata::set_incoming_metadata(metadata_list entries) {
  metadata_list normalized;
  normalized.reserve(entries.size());
  for (metadata_entry& entry : entries) {
    if (entry.first.empty()) {
      throw std::invalid_argument("Metadata key must not be empty.");
    }
    normalized.emplace_back(
        _normalize_key(entry.first), std::move(entry.second));
  }
  std::lock_guard<std::mutex> lock(_mutex);
  _incoming = std::move(normalized);
}

void rpc_metadata::add_incoming_metadata(std::string key, std::string value) {
  if (key.empty()) {
    throw std::invalid_argument("Metadata key must not be empty.");
  }
  std::string normalized = _normalize_key(key);
  std::lock_guard<std::mutex> lock(_mutex);
  _incoming.emplace_back(std::move(normalized), std::move(value));
}

void rpc_metadata::set_peer(std::string peer) {
  std::lock_guard<std::mutex> lock(_mutex);
  _peer = std::move(peer);
}

void rpc_metadata::set_auth_identity(std::string auth_identity) {
  std::lock_guard<std::mutex> lock(_mutex);
  _auth_identity = std::move(auth_identity);
}

} // namespace woof
