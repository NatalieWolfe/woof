#include "woof/service/rpc_observer.h"

namespace woof {

rpc_observer::~rpc_observer() = default;

void rpc_observer::on_start(const rpc_start_info&) {}

void rpc_observer::on_finish(const rpc_finish_info&) {}

} // namespace woof
