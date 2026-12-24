#include <string>

#include "examples/echo/proto/example_service.pb.h"
#include "examples/echo/proto/example_service.woof.h"
#include "woof/co/future.h"
#include "woof/context/dependencies.h"
#include "woof/errors/status.h"
#include "woof/flags/flags.h"
#include "woof/service/handler.h"

namespace woof::example {
namespace {

woof::flag_registry<
    std::string,
    "out_prefix",
    "",
    "Prefix for the output in echo responses.">
    out_prefix;

class echo_handler :
    public woof::
        handler<woof::example::example_service::echo, woof::dependencies<>> {
protected:
  woof::future<void> run() override {
    if (request().in().empty()) {
      throw woof::invalid_argument("Request input must not be empty.");
    }
    response().set_out(out_prefix() + std::string(request().in()));
    co_return;
  }
};

woof::handler_registry<echo_handler> registration;

} // namespace
} // namespace woof::example
