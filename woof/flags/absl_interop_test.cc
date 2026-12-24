#include <sstream>
#include <string>
#include <vector>

#include "absl/flags/flag.h"
#include "absl/flags/parse.h"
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

TEST(AbslInteropTest, CompactsArgvInPlaceForDownstreamAbslParsing) {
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
  for (std::string& item : storage) argv.push_back(item.data());

  int argc = static_cast<int>(argv.size());
  std::ostringstream help_out;
  const parse_flags_result result =
      try_parse_flags(argc, argv.data(), help_out);

  EXPECT_FALSE(result.help_requested);
  EXPECT_TRUE(help_out.str().empty());
  EXPECT_EQ(woof_target_flag(), "127.0.0.1:9000");
  EXPECT_TRUE(woof_verbose_flag());

  ASSERT_EQ(argc, 6);
  EXPECT_STREQ(argv[0], "test_binary");
  EXPECT_STREQ(argv[1], "pos_one");
  EXPECT_STREQ(argv[2], "--absl_greeting=hello_absl");
  EXPECT_STREQ(argv[3], "--absl_count");
  EXPECT_STREQ(argv[4], "42");
  EXPECT_STREQ(argv[5], "pos_two");
  EXPECT_EQ(argv[6], nullptr);

  const std::vector<char*> positional =
      absl::ParseCommandLine(argc, argv.data());
  EXPECT_EQ(absl::GetFlag(FLAGS_absl_greeting), "hello_absl");
  EXPECT_EQ(absl::GetFlag(FLAGS_absl_count), 42);

  ASSERT_EQ(positional.size(), 3U);
  EXPECT_STREQ(positional[0], "test_binary");
  EXPECT_STREQ(positional[1], "pos_one");
  EXPECT_STREQ(positional[2], "pos_two");
}

TEST(AbslInteropTest, PreservesDoubleDashForDownstreamParser) {
  std::vector<std::string> storage = {
      "test_binary",
      "--woof_verbose",
      "--",
      "--woof_target=ignored",
      "--absl_count=99",
  };
  std::vector<char*> argv;
  argv.reserve(storage.size());
  for (std::string& item : storage) argv.push_back(item.data());

  int argc = static_cast<int>(argv.size());
  std::ostringstream help_out;
  (void)try_parse_flags(argc, argv.data(), help_out);

  EXPECT_TRUE(woof_verbose_flag());
  EXPECT_EQ(woof_target_flag(), "localhost");
  ASSERT_EQ(argc, 4);
  EXPECT_STREQ(argv[0], "test_binary");
  EXPECT_STREQ(argv[1], "--");
  EXPECT_STREQ(argv[2], "--woof_target=ignored");
  EXPECT_STREQ(argv[3], "--absl_count=99");

  const std::vector<char*> positional =
      absl::ParseCommandLine(argc, argv.data());
  ASSERT_EQ(positional.size(), 3U);
  EXPECT_STREQ(positional[0], "test_binary");
  EXPECT_STREQ(positional[1], "--woof_target=ignored");
  EXPECT_STREQ(positional[2], "--absl_count=99");
}

TEST(AbslInteropTest, PreservesHelpFlagsInCompactedArgv) {
  {
    std::vector<std::string> storage = {
        "test_binary", "--woof_target=1.2.3.4", "--help", "pos"};
    std::vector<char*> argv;
    argv.reserve(storage.size());
    for (std::string& item : storage) argv.push_back(item.data());

    int argc = static_cast<int>(argv.size());
    std::ostringstream help_out;
    const parse_flags_result result =
        try_parse_flags(argc, argv.data(), help_out);

    EXPECT_TRUE(result.help_requested);
    EXPECT_NE(help_out.str().find("--woof_target"), std::string::npos);
    ASSERT_EQ(argc, 3);
    EXPECT_STREQ(argv[0], "test_binary");
    EXPECT_STREQ(argv[1], "--help");
    EXPECT_STREQ(argv[2], "pos");
  }
  {
    std::vector<std::string> storage = {"test_binary", "-h"};
    std::vector<char*> argv;
    argv.reserve(storage.size());
    for (std::string& item : storage) argv.push_back(item.data());

    int argc = static_cast<int>(argv.size());
    const std::vector<char*> remaining =
        parse_flags(argc, argv.data(), {.exit_on_help = false});

    ASSERT_EQ(argc, 2);
    ASSERT_EQ(remaining.size(), 2U);
    EXPECT_STREQ(argv[0], "test_binary");
    EXPECT_STREQ(argv[1], "-h");
  }
}

} // namespace
} // namespace woof
