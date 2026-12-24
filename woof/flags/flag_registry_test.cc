#include "woof/flags/flag_registry.h"

#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "gtest/gtest.h"

namespace woof {

// Custom flag type specialization for comma-separated integer lists.
template <>
struct flag_traits<std::vector<int>> {
  [[nodiscard]] static std::string type_name() { return "csv<int>"; }

  [[nodiscard]] static std::vector<int> parse(std::string_view raw) {
    std::vector<int> values;
    if (raw.empty()) return values;
    std::size_t start = 0;
    while (start <= raw.size()) {
      const std::size_t comma = raw.find(',', start);
      const std::string_view token = comma == std::string_view::npos
          ? raw.substr(start)
          : raw.substr(start, comma - start);
      values.push_back(flag_traits<int>::parse(token));
      if (comma == std::string_view::npos) break;
      start = comma + 1;
    }
    return values;
  }

  [[nodiscard]] static std::string format(const std::vector<int>& values) {
    std::string output;
    for (std::size_t index = 0; index < values.size(); ++index) {
      if (index > 0) output.push_back(',');
      output += std::to_string(values[index]);
    }
    return output;
  }
};

namespace {

using namespace std::chrono_literals;

flag_registry<std::string, "test_str", "hello", "String test flag.">
    string_flag;
flag_registry<bool, "test_bool", true, "Bool test flag."> boolean_flag;
flag_registry<int, "test_int", -42, "Int test flag."> integer_flag;
flag_registry<std::int64_t, "test_int64", 1234567890123LL, "Int64 test flag.">
    int64_flag;
flag_registry<std::uint16_t, "test_uint16", 50051, "Port test flag.">
    uint16_flag;
flag_registry<double, "test_double", 3.5, "Double test flag."> double_flag;
flag_registry<
    std::chrono::milliseconds,
    "test_ms",
    250ms,
    "Milliseconds test flag.">
    milliseconds_flag;
flag_registry<std::chrono::seconds, "test_sec", 5s, "Seconds test flag.">
    seconds_flag;
flag_registry<std::string, "test_empty_str", "", "Empty string test flag.">
    empty_string_flag;
flag_registry<std::vector<int>, "test_csv_ints", "1,2,3", "CSV int list flag.">
    csv_ints_flag;

TEST(FlagRegistryTest, SupportedTypesAndDefaultValues) {
  EXPECT_EQ(string_flag(), "hello");
  EXPECT_EQ(string_flag.get(), "hello");
  EXPECT_EQ(empty_string_flag(), "");
  EXPECT_TRUE(boolean_flag());
  EXPECT_EQ(integer_flag(), -42);
  EXPECT_EQ(int64_flag(), 1234567890123LL);
  EXPECT_EQ(uint16_flag(), 50051U);
  EXPECT_DOUBLE_EQ(double_flag(), 3.5);
  EXPECT_EQ(milliseconds_flag(), 250ms);
  EXPECT_EQ(seconds_flag(), 5s);
  EXPECT_EQ(csv_ints_flag(), (std::vector<int>{1, 2, 3}));
}

TEST(FlagRegistryTest, DescriptorListingContainsAllRegisteredFlags) {
  const std::vector<flags_internal::flag_info> descriptors =
      flags_internal::list_flag_descriptors();
  ASSERT_GE(descriptors.size(), 10U);

  auto find_flag = [&descriptors](const std::string& name) {
    for (const flags_internal::flag_info& info : descriptors) {
      if (info.name == name) return info;
    }
    ADD_FAILURE() << "Missing flag descriptor: " << name;
    return flags_internal::flag_info{};
  };

  const flags_internal::flag_info string_info = find_flag("test_str");
  EXPECT_EQ(string_info.type_name, "string");
  EXPECT_EQ(string_info.help, "String test flag.");
  EXPECT_EQ(string_info.default_value, "hello");
  EXPECT_FALSE(string_info.is_bool);
  EXPECT_NE(
      std::string_view(string_info.defined_at.file_name())
          .find("flag_registry_test.cc"),
      std::string_view::npos);
  EXPECT_GT(string_info.defined_at.line(), 0U);

  const flags_internal::flag_info bool_info = find_flag("test_bool");
  EXPECT_EQ(bool_info.type_name, "bool");
  EXPECT_EQ(bool_info.default_value, "true");
  EXPECT_TRUE(bool_info.is_bool);

  const flags_internal::flag_info milliseconds_info = find_flag("test_ms");
  EXPECT_EQ(milliseconds_info.type_name, "duration");
  EXPECT_EQ(milliseconds_info.default_value, "250ms");

  const flags_internal::flag_info seconds_info = find_flag("test_sec");
  EXPECT_EQ(seconds_info.type_name, "duration");
  EXPECT_EQ(seconds_info.default_value, "5s");

  const flags_internal::flag_info csv_info = find_flag("test_csv_ints");
  EXPECT_EQ(csv_info.type_name, "csv<int>");
  EXPECT_EQ(csv_info.default_value, "1,2,3");
}

TEST(FlagRegistryTest, DuplicateRegistrationThrowsRuntimeError) {
  flag_registry<int, "local_unique_flag", 1, "First."> first;
  EXPECT_EQ(first(), 1);
  EXPECT_THROW(
      (flag_registry<int, "local_unique_flag", 2, "Duplicate.">{}),
      std::runtime_error);
  EXPECT_THROW(
      (flag_registry<std::string, "test_str", "other", "Duplicate global.">{}),
      std::runtime_error);
}

TEST(FlagRegistryTest, InternalSetAndResetApis) {
  flags_internal::set_flag_from_string(
      "test_int", "99", flags_internal::flag_value_source::CONFIG);
  EXPECT_EQ(integer_flag(), 99);

  flags_internal::apply_flag_if_higher_priority_source(
      "test_int", "100", flags_internal::flag_value_source::CONFIG);
  EXPECT_EQ(integer_flag(), 99);

  flags_internal::set_flag_from_string(
      "test_ms", "1.5s", flags_internal::flag_value_source::CLI);
  EXPECT_EQ(milliseconds_flag(), 1500ms);

  flags_internal::set_flag_from_string(
      "test_csv_ints", "10,20,30", flags_internal::flag_value_source::CLI);
  EXPECT_EQ(csv_ints_flag(), (std::vector<int>{10, 20, 30}));

  flags_internal::reset_all_flags();
  EXPECT_EQ(integer_flag(), -42);
  EXPECT_EQ(milliseconds_flag(), 250ms);
  EXPECT_EQ(csv_ints_flag(), (std::vector<int>{1, 2, 3}));
}

TEST(FlagRegistryTest, ChainedDurationParsing) {
  flags_internal::set_flag_from_string(
      "test_sec", "4h3m2s", flags_internal::flag_value_source::CLI);
  EXPECT_EQ(seconds_flag(), 4h + 3min + 2s);

  flags_internal::set_flag_from_string(
      "test_sec", "-1m30s", flags_internal::flag_value_source::CLI);
  EXPECT_EQ(seconds_flag(), -90s);

  flags_internal::set_flag_from_string(
      "test_ms", "1h30m15.5s", flags_internal::flag_value_source::CLI);
  EXPECT_EQ(milliseconds_flag(), 1h + 30min + 15500ms);

  flags_internal::set_flag_from_string(
      "test_ms", "+1s500ms", flags_internal::flag_value_source::CLI);
  EXPECT_EQ(milliseconds_flag(), 1500ms);

  flags_internal::set_flag_from_string(
      "test_sec", "500ms500ms", flags_internal::flag_value_source::CLI);
  EXPECT_EQ(seconds_flag(), 1s);

  EXPECT_THROW(
      flags_internal::set_flag_from_string(
          "test_sec", "", flags_internal::flag_value_source::CLI),
      std::invalid_argument);
  EXPECT_THROW(
      flags_internal::set_flag_from_string(
          "test_sec", "4h3", flags_internal::flag_value_source::CLI),
      std::invalid_argument);
  EXPECT_THROW(
      flags_internal::set_flag_from_string(
          "test_sec", "4h-3m", flags_internal::flag_value_source::CLI),
      std::invalid_argument);
  EXPECT_THROW(
      flags_internal::set_flag_from_string(
          "test_sec", "4x", flags_internal::flag_value_source::CLI),
      std::invalid_argument);

  flags_internal::reset_all_flags();
}

} // namespace
} // namespace woof
