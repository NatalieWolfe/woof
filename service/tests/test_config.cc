#include "woof/service/config.h"

namespace woof::service::tests {
namespace {

class test_config : public woof::config {
public:
  woof::config::flags_type flags() override {
    return {{"test_prefix", "test:"}};
  }
};

woof::config_registry<test_config> registration;

} // namespace
} // namespace woof::service::tests
