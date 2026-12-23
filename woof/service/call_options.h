#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace woof {

/**
 * @brief Per-call options for outbound RPC client invocations.
 */
struct call_options {
  std::optional<std::chrono::steady_clock::time_point> deadline;
  std::optional<std::chrono::nanoseconds> timeout;
  std::vector<std::pair<std::string, std::string>> metadata;
  bool propagate_deadline = true;
  bool propagate_cancellation = true;
};

} // namespace woof
