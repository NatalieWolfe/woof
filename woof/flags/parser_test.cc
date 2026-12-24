#include "woof/flags/parser.h"

#include <chrono>
#include <cstdint>
#include <source_location>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "woof/flags/flag_registry.h"
#include "gtest/gtest.h"

namespace woof {
namespace {

using namespace std::chrono_literals;

flag_registry<std::string, "parser_str", "default_val", "String flag.">
    parser_string_flag;
flag_registry<bool, "parser_bool", false, "Bool flag."> parser_bool_flag;
flag_registry<int, "parser_int", 10, "Int flag."> parser_int_flag;
flag_registry<std::int64_t, "parser_int64", 100LL, "Int64 flag.">
    parser_int64_flag;
flag_registry<std::uint16_t, "parser_uint16", 50051, "Uint16 flag.">
    parser_uint16_flag;
flag_registry<double, "parser_double", 1.25, "Double flag."> parser_double_flag;
flag_registry<std::chrono::nanoseconds, "parser_ns", 10ns, "Nanoseconds flag.">
    parser_ns_flag;
flag_registry<
    std::chrono::microseconds,
    "parser_us",
    20us,
    "Microseconds flag.">
    parser_us_flag;
flag_registry<
    std::chrono::milliseconds,
    "parser_ms",
    200ms,
    "Milliseconds flag.">
    parser_ms_flag;
flag_registry<std::chrono::seconds, "parser_s", 5s, "Seconds flag.">
    parser_s_flag;
flag_registry<std::chrono::minutes, "parser_m", 2min, "Minutes flag.">
    parser_m_flag;
flag_registry<std::chrono::hours, "parser_h", 1h, "Hours flag."> parser_h_flag;

class scoped_config_source {
public:
  explicit scoped_config_source(
      std::unordered_map<std::string, std::string> values,
      std::source_location location = std::source_location::current())
      : _id(flags_internal::register_config_source(
            [values = std::move(values)]() { return values; }, location)) {}

  ~scoped_config_source() { flags_internal::unregister_config_source(_id); }

private:
  std::uint64_t _id;
};

parse_flags_result
run_parse(std::vector<std::string>& storage, std::ostream& help_out) {
  std::vector<char*> argv;
  argv.reserve(storage.size());
  for (std::string& item : storage) argv.push_back(item.data());
  int argc = static_cast<int>(argv.size());
  return try_parse_flags(argc, argv.data(), help_out);
}

TEST(ParserTest, ParsesAllSupportedTypesAndDurationSuffixes) {
  std::vector<std::string> args = {
      "prog",
      "--parser_str=custom text",
      "--parser_bool=YeS",
      "--parser_int",
      "-77",
      "--parser_int64=9876543210",
      "--parser_uint16=8080",
      "--parser_double=2.75",
      "--parser_ns=500ns",
      "--parser_us=300us",
      "--parser_ms=1.5s",
      "--parser_s=2m",
      "--parser_m=3h",
      "--parser_h=4h",
  };
  std::ostringstream help_out;
  const parse_flags_result result = run_parse(args, help_out);

  EXPECT_FALSE(result.help_requested);
  ASSERT_EQ(result.remaining_args.size(), 1U);
  EXPECT_EQ(parser_string_flag(), "custom text");
  EXPECT_TRUE(parser_bool_flag());
  EXPECT_EQ(parser_int_flag(), -77);
  EXPECT_EQ(parser_int64_flag(), 9876543210LL);
  EXPECT_EQ(parser_uint16_flag(), 8080U);
  EXPECT_DOUBLE_EQ(parser_double_flag(), 2.75);
  EXPECT_EQ(parser_ns_flag(), 500ns);
  EXPECT_EQ(parser_us_flag(), 300us);
  EXPECT_EQ(parser_ms_flag(), 1500ms);
  EXPECT_EQ(parser_s_flag(), 120s);
  EXPECT_EQ(parser_m_flag(), 180min);
  EXPECT_EQ(parser_h_flag(), 4h);
}

TEST(ParserTest, RejectsInvalidInputs) {
  {
    std::vector<std::string> args = {"prog", "--parser_bool=maybe"};
    std::ostringstream help_out;
    EXPECT_THROW(run_parse(args, help_out), std::invalid_argument);
  }
  {
    std::vector<std::string> args = {"prog", "--parser_int=12abc"};
    std::ostringstream help_out;
    EXPECT_THROW(run_parse(args, help_out), std::invalid_argument);
  }
  {
    std::vector<std::string> args = {"prog", "--parser_uint16=70000"};
    std::ostringstream help_out;
    EXPECT_THROW(run_parse(args, help_out), std::invalid_argument);
  }
  {
    std::vector<std::string> args = {"prog", "--parser_uint16=-1"};
    std::ostringstream help_out;
    EXPECT_THROW(run_parse(args, help_out), std::invalid_argument);
  }
  {
    std::vector<std::string> args = {"prog", "--parser_double=1.2x"};
    std::ostringstream help_out;
    EXPECT_THROW(run_parse(args, help_out), std::invalid_argument);
  }
  {
    std::vector<std::string> args = {"prog", "--parser_ms=250days"};
    std::ostringstream help_out;
    EXPECT_THROW(run_parse(args, help_out), std::invalid_argument);
  }
  {
    std::vector<std::string> args = {"prog", "--parser_int"};
    std::ostringstream help_out;
    EXPECT_THROW(run_parse(args, help_out), std::invalid_argument);
  }
  {
    std::vector<std::string> args = {"prog", "--parser_str", "--parser_bool"};
    std::ostringstream help_out;
    EXPECT_THROW(run_parse(args, help_out), std::invalid_argument);
  }
  {
    std::vector<std::string> args = {"prog", "--parser_str", "-h"};
    std::ostringstream help_out;
    EXPECT_THROW(run_parse(args, help_out), std::invalid_argument);
  }
}

TEST(ParserTest, BoolFlagDoesNotConsumePositionalArg) {
  {
    std::vector<std::string> args = {"prog", "--parser_bool", "positional_one"};
    std::ostringstream help_out;
    const parse_flags_result result = run_parse(args, help_out);

    EXPECT_TRUE(parser_bool_flag());
    ASSERT_EQ(result.remaining_args.size(), 2U);
    EXPECT_STREQ(result.remaining_args[1], "positional_one");
  }
  {
    std::vector<std::string> args = {
        "prog", "--noparser_bool", "positional_two"};
    std::ostringstream help_out;
    const parse_flags_result result = run_parse(args, help_out);

    EXPECT_FALSE(parser_bool_flag());
    ASSERT_EQ(result.remaining_args.size(), 2U);
    EXPECT_STREQ(result.remaining_args[1], "positional_two");
  }
  {
    std::vector<std::string> args = {
        "prog", "--parser_bool", "--no-parser_bool"};
    std::ostringstream help_out;
    (void)run_parse(args, help_out);
    EXPECT_FALSE(parser_bool_flag());
  }
  {
    std::vector<std::string> args = {
        "prog", "--parser_bool", "--no_parser_bool"};
    std::ostringstream help_out;
    (void)run_parse(args, help_out);
    EXPECT_FALSE(parser_bool_flag());
  }
}

TEST(ParserTest, DoubleDashStopsFlagParsing) {
  std::vector<std::string> args = {
      "prog", "--parser_int=55", "--", "--parser_int=99", "extra"};
  std::ostringstream help_out;
  const parse_flags_result result = run_parse(args, help_out);

  EXPECT_EQ(parser_int_flag(), 55);
  ASSERT_EQ(result.remaining_args.size(), 4U);
  EXPECT_STREQ(result.remaining_args[1], "--");
  EXPECT_STREQ(result.remaining_args[2], "--parser_int=99");
  EXPECT_STREQ(result.remaining_args[3], "extra");
}

TEST(ParserTest, HelpOutputsWithoutExiting) {
  {
    std::vector<std::string> args = {"prog", "--help", "pos"};
    std::ostringstream help_out;
    const parse_flags_result result = run_parse(args, help_out);

    EXPECT_TRUE(result.help_requested);
    EXPECT_NE(help_out.str().find("--parser_str"), std::string::npos);
    EXPECT_NE(help_out.str().find("--parser_uint16"), std::string::npos);
    ASSERT_EQ(result.remaining_args.size(), 3U);
    EXPECT_STREQ(result.remaining_args[1], "--help");
    EXPECT_STREQ(result.remaining_args[2], "pos");
  }
  {
    std::vector<std::string> args = {"prog", "-h"};
    std::ostringstream help_out;
    const parse_flags_result result = run_parse(args, help_out);

    EXPECT_TRUE(result.help_requested);
    EXPECT_NE(help_out.str().find("--parser_str"), std::string::npos);
    ASSERT_EQ(result.remaining_args.size(), 2U);
    EXPECT_STREQ(result.remaining_args[1], "-h");
  }
}

TEST(ParserTest, ThreeTierPrecedenceAndConfigConflicts) {
  scoped_config_source source_one({
      {"parser_str", "from_config"},
      {"parser_int", "42"},
  });

  {
    std::vector<std::string> args = {"prog", "--parser_int=99"};
    std::ostringstream help_out;
    (void)run_parse(args, help_out);

    EXPECT_EQ(parser_string_flag(), "from_config");
    EXPECT_EQ(parser_int_flag(), 99);
    EXPECT_DOUBLE_EQ(parser_double_flag(), 1.25);
  }

  scoped_config_source source_two({
      {"parser_str", "conflicting_value"},
  });

  {
    std::vector<std::string> args = {"prog"};
    std::ostringstream help_out;
    EXPECT_THROW(run_parse(args, help_out), std::runtime_error);
  }

  {
    std::vector<std::string> args = {"prog", "--parser_str=from_cli"};
    std::ostringstream help_out;
    (void)run_parse(args, help_out);
    EXPECT_EQ(parser_string_flag(), "from_cli");
  }
}

TEST(ParserTest, ApplyConfigFlagsRespectsCliTierAndDetectsConflicts) {
  scoped_config_source source({{"parser_int", "123"}, {"parser_str", "cfg"}});
  std::vector<std::string> args = {"prog", "--parser_int=777"};
  std::ostringstream help_out;
  (void)run_parse(args, help_out);

  apply_config_flags();
  EXPECT_EQ(parser_int_flag(), 777);
  EXPECT_EQ(parser_string_flag(), "cfg");

  {
    scoped_config_source conflict_source({{"parser_str", "other_cfg"}});
    EXPECT_THROW(apply_config_flags(), std::runtime_error);
  }

  scoped_config_source unknown_source({{"nonexistent_flag", "1"}});
  try {
    apply_config_flags();
    FAIL() << "Expected std::invalid_argument for unknown config flag.";
  } catch (const std::invalid_argument& error) {
    EXPECT_NE(
        std::string_view(error.what()).find("parser_test.cc"),
        std::string_view::npos);
  }
}

} // namespace
} // namespace woof
