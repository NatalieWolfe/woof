#include <string>

#include "service/tests/test_service.pb.h"
#include "service/tests/test_service.woof.h"
#include "woof/co/future.h"
#include "woof/context/dependencies.h"
#include "woof/errors/status.h"
#include "woof/flags/flags.h"
#include "woof/service/handler.h"

namespace woof::service::tests {
namespace {

woof::flag_registry<
    std::string,
    "test_prefix",
    "",
    "Prefix applied by test_handler.">
    test_prefix;

class test_handler :
    public woof::handler<test_service::ping, woof::dependencies<>> {
protected:
  woof::future<void> run() override {
    if (request().payload().empty()) {
      throw woof::invalid_argument("Payload must not be empty.");
    }
    response().set_reply(test_prefix() + std::string(request().payload()));
    co_return;
  }
};

woof::handler_registry<test_handler> registration;

} // namespace
} // namespace woof::service::tests
