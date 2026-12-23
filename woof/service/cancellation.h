#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

#include "woof/context/context.h"

namespace woof {

/**
 * @brief Thread-safe per-request cancellation and deadline context.
 *
 * Tracks whether the active RPC has been cancelled, invokes registered
 * cancellation callbacks, and exposes the request deadline and remaining time.
 *
 * Thread safety: Internally synchronized; all public methods are safe to call
 * concurrently from multiple threads (including gRPC OnCancel callbacks).
 */
class cancellation : public request_context<> {
public:
  using callback_id = std::uint64_t;
  using clock = std::chrono::steady_clock;
  using time_point = clock::time_point;

  static constexpr callback_id INVALID_CALLBACK_ID = 0;

  /**
   * @brief Constructs a new uncancelled cancellation context with no deadline.
   */
  cancellation();

  ~cancellation() override;

  /**
   * @brief Creates a linked instance sharing this cancellation's internal
   * state.
   *
   * Used by runtime bridges so cancellation state outlives a per-request
   * context_container while sharing live cancel() and deadline() updates.
   */
  [[nodiscard]] std::unique_ptr<cancellation> create_linked() const;

  /**
   * @brief Returns true if cancel() has been called.
   */
  [[nodiscard]] bool is_cancelled() const noexcept;

  /**
   * @brief Marks this context as cancelled and invokes pending callbacks.
   *
   * Idempotent: subsequent calls after the first cancellation are no-ops.
   */
  void cancel();

  /**
   * @brief Registers a callback to invoke upon cancellation.
   *
   * If already cancelled, invokes callback immediately on the calling thread
   * and returns INVALID_CALLBACK_ID.
   *
   * @param callback Non-empty callable invoked on cancellation.
   *
   * @throws std::invalid_argument If callback is empty.
   *
   * @return Handle that can be passed to remove_callback, or
   *   INVALID_CALLBACK_ID if invoked immediately.
   */
  callback_id on_cancel(std::move_only_function<void()> callback);

  /**
   * @brief Removes a previously registered pending callback.
   *
   * @param id Identifier returned by on_cancel().
   *
   * @return True if the callback was still pending and removed.
   */
  bool remove_callback(callback_id id) noexcept;

  /**
   * @brief Sets or updates the request deadline.
   *
   * @param deadline Steady-clock expiration time point.
   */
  void set_deadline(time_point deadline) noexcept;

  /**
   * @brief Returns the configured deadline, or std::nullopt if unset.
   */
  [[nodiscard]] std::optional<time_point> deadline() const noexcept;

  /**
   * @brief Returns the non-negative time remaining until deadline().
   *
   * @return Remaining duration clamped at zero, or std::nullopt if no deadline
   *   is set.
   */
  [[nodiscard]] std::optional<std::chrono::nanoseconds>
  remaining_time() const noexcept;

private:
  struct _state;

  explicit cancellation(std::shared_ptr<_state> state) noexcept;

  std::shared_ptr<_state> _state_ptr;
};

} // namespace woof
