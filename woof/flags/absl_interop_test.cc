#include <sstream>
#include <string>
#include <vector>

#include "absl/flags/flag.h"
#include "woof/flags/flag_registry.h"
#include "woof/flags/parser.h"
#include "gtest/gtest.h"

ABSL_FLAG(
    std::string, absl_greeting, "default_absl", "Test Abseil string flag.");
ABSL_FLAG(int, absl_count, 0, "Test Abseil integer flag.");

namespace woof {
namespace {

flag_registry<std::string, "woof_target", "localhost", "Test woof string flag.">
    woof_target_flag;
flag_registry<bool, "woof_verbose", false, "Test woof bool flag.">
    woof_verbose_flag;

TEST(AbslInteropTest, ParsesBothWoofAndAbslFlagsPreservingPositionalArgs) {
  std::vector<std::string> storage = {
      "test_binary",
      "--woof_target=127.0.0.1:9000",
      "--woof_verbose",
      "pos_one",
      "--absl_greeting=hello_absl",
      "--absl_count",
      "42",
      "pos_two",
  };
  std::vector<char*> argv;
  argv.reserve(storage.size());
  for (std::string& item : storage) { argv.push_back(item.data()); }

  std::ostringstream help_out;
  const parse_flags_result result =
      try_parse_flags(static_cast<int>(argv.size()), argv.data(), help_out);

  EXPECT_FALSE(result.help_requested);
  EXPECT_TRUE(help_out.str().empty());
  EXPECT_EQ(woof_target_flag(), "127.0.0.1:9000");
  EXPECT_TRUE(woof_verbose_flag());
  EXPECT_EQ(absl::GetFlag(FLAGS_absl_greeting), "hello_absl");
  EXPECT_EQ(absl::GetFlag(FLAGS_absl_count), 42);

  ASSERT_EQ(result.remaining_args.size(), 3U);
  EXPECT_STREQ(result.remaining_args[0], "test_binary");
  EXPECT_STREQ(result.remaining_args[1], "pos_one");
  EXPECT_STREQ(result.remaining_args[2], "pos_two");
}

TEST(AbslInteropTest, HelpOutputIncludesBothWoofAndAbslFlags) {
  std::vector<std::string> storage = {"test_binary", "--help"};
  std::vector<char*> argv;
  argv.reserve(storage.size());
  for (std::string& item : storage) { argv.push_back(item.data()); }

  std::ostringstream help_out;
  const parse_flags_result result =
      try_parse_flags(static_cast<int>(argv.size()), argv.data(), help_out);

  EXPECT_TRUE(result.help_requested);
  EXPECT_NE(help_out.str().find("--woof_target"), std::string::npos);
  EXPECT_NE(help_out.str().find("--absl_greeting"), std::string::npos);
  EXPECT_NE(help_out.str().find("--absl_count"), std::string::npos);
}

} // namespace
} // namespace woof
