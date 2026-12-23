#include "woof/service/config.h"

namespace woof::example {
namespace {

class config : public woof::config {
public:
  woof::config::flags_type flags() override {
    return {{"out_prefix", "Echo: "}};
  }
};

woof::config_registry<config> registration;

} // namespace
} // namespace woof::example
