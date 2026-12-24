#include "woof/service/config.h"

#include <chrono>
#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "gtest/gtest.h"

#include "woof/flags/flags.h"
#include "woof/flags/parser.h"

namespace woof {
namespace {

using namespace std::chrono_literals;

flag_registry<std::string, "svc_cfg_host", "localhost", "Host flag."> host_flag;
flag_registry<std::uint16_t, "svc_cfg_port", 8080, "Port flag."> port_flag;
flag_registry<std::chrono::milliseconds, "svc_cfg_timeout", 250ms, "Timeout.">
    timeout_flag;
flag_registry<bool, "svc_cfg_tls", false, "TLS flag."> tls_flag;

class _host_and_port_config : public config {
public:
  flags_type flags() override {
    return {
        {"svc_cfg_host", "10.0.0.1"},
        {"svc_cfg_port", "9090"},
    };
  }
};

class _disjoint_timeout_config : public config {
public:
  flags_type flags() override {
    return {
        {"svc_cfg_timeout", "1500ms"},
    };
  }
};

class _conflicting_host_config : public config {
public:
  flags_type flags() override {
    return {
        {"svc_cfg_host", "10.0.0.2"},
    };
  }
};

class _matching_host_config : public config {
public:
  flags_type flags() override {
    return {
        {"svc_cfg_host", "10.0.0.1"},
    };
  }
};

class _unknown_flag_config : public config {
public:
  flags_type flags() override {
    return {
        {"svc_cfg_missing", "value"},
    };
  }
};

parse_flags_result
run_parse(std::vector<std::string>& storage, std::ostream& help_out) {
  std::vector<char*> argv;
  argv.reserve(storage.size());
  for (std::string& item : storage) argv.push_back(item.data());
  int argc = static_cast<int>(argv.size());
  return try_parse_flags(argc, argv.data(), help_out);
}

class ConfigTest : public ::testing::Test {};

TEST_F(ConfigTest, ConfigOverridesDefaultsAndMergesDisjointConfigs) {
  config_registry<_host_and_port_config> primary_reg;
  config_registry<_disjoint_timeout_config> timeout_reg;

  std::vector<std::string> args = {"prog"};
  std::ostringstream help_out;
  const parse_flags_result result = run_parse(args, help_out);

  EXPECT_FALSE(result.help_requested);
  EXPECT_EQ(host_flag(), "10.0.0.1");
  EXPECT_EQ(port_flag(), 9090U);
  EXPECT_EQ(timeout_flag(), 1500ms);
  EXPECT_FALSE(tls_flag());
}

TEST_F(ConfigTest, IdenticalValuesAcrossConfigsDoNotConflict) {
  config_registry<_host_and_port_config> primary_reg;
  config_registry<_matching_host_config> matching_reg;

  std::vector<std::string> args = {"prog"};
  std::ostringstream help_out;
  EXPECT_NO_THROW((void)run_parse(args, help_out));
  EXPECT_EQ(host_flag(), "10.0.0.1");
}

TEST_F(ConfigTest, ConflictingConfigsThrowUnlessResolvedByCli) {
  config_registry<_host_and_port_config> primary_reg;
  config_registry<_conflicting_host_config> conflict_reg;

  {
    std::vector<std::string> args = {"prog"};
    std::ostringstream help_out;
    EXPECT_THROW((void)run_parse(args, help_out), std::runtime_error);
  }

  {
    std::vector<std::string> args = {"prog", "--svc_cfg_host=cli.example"};
    std::ostringstream help_out;
    EXPECT_NO_THROW((void)run_parse(args, help_out));
    EXPECT_EQ(host_flag(), "cli.example");
    EXPECT_EQ(port_flag(), 9090U);
  }
}

TEST_F(ConfigTest, ThreeTierPrecedenceDefaultConfigCli) {
  config_registry<_host_and_port_config> primary_reg;

  std::vector<std::string> args = {"prog", "--svc_cfg_port=7070"};
  std::ostringstream help_out;
  (void)run_parse(args, help_out);

  // DEFAULT < CONFIG < CLI
  EXPECT_FALSE(tls_flag());           // DEFAULT
  EXPECT_EQ(host_flag(), "10.0.0.1"); // CONFIG
  EXPECT_EQ(port_flag(), 7070U);      // CLI
}

TEST_F(ConfigTest, ApplyConfigFlagsPreservesCliAndRejectsUnknownFlags) {
  config_registry<_host_and_port_config> primary_reg;

  std::vector<std::string> args = {"prog", "--svc_cfg_port=7071"};
  std::ostringstream help_out;
  (void)run_parse(args, help_out);

  {
    config_registry<_disjoint_timeout_config> late_reg;
    apply_config_flags();
    EXPECT_EQ(port_flag(), 7071U);
    EXPECT_EQ(timeout_flag(), 1500ms);
  }

  config_registry<_unknown_flag_config> unknown_reg;
  EXPECT_THROW(apply_config_flags(), std::invalid_argument);
}

} // namespace
} // namespace woof
