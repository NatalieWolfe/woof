#pragma once

#include "woof/co/scheduler.h"

namespace woof::co {

/**
 * @brief Returns the singleton scheduler backed by gRPC's EventEngine.
 *
 * @return Reference to the EventEngine-backed scheduler.
 */
[[nodiscard]] scheduler& event_engine_scheduler();

} // namespace woof::co
