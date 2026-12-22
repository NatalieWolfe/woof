#include "woof/flags/flag_registry.h"

#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "gtest/gtest.h"

namespace woof {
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
}

TEST(FlagRegistryTest, DescriptorListingContainsAllRegisteredFlags) {
  const std::vector<flags_internal::flag_info> descriptors =
      flags_internal::list_flag_descriptors();
  ASSERT_GE(descriptors.size(), 9U);

  auto find_flag = [&descriptors](const std::string& name) {
    for (const flags_internal::flag_info& info : descriptors) {
      if (info.name == name) return info;
    }
    ADD_FAILURE() << "Missing flag descriptor: " << name;
    return flags_internal::flag_info{};
  };

  const flags_internal::flag_info str_info = find_flag("test_str");
  EXPECT_EQ(str_info.type_name, "string");
  EXPECT_EQ(str_info.help, "String test flag.");
  EXPECT_EQ(str_info.default_value_str, "hello");
  EXPECT_FALSE(str_info.is_bool);

  const flags_internal::flag_info bool_info = find_flag("test_bool");
  EXPECT_EQ(bool_info.type_name, "bool");
  EXPECT_EQ(bool_info.default_value_str, "true");
  EXPECT_TRUE(bool_info.is_bool);

  const flags_internal::flag_info ms_info = find_flag("test_ms");
  EXPECT_EQ(ms_info.type_name, "duration");
  EXPECT_EQ(ms_info.default_value_str, "250ms");

  const flags_internal::flag_info sec_info = find_flag("test_sec");
  EXPECT_EQ(sec_info.type_name, "duration");
  EXPECT_EQ(sec_info.default_value_str, "5s");
}

TEST(FlagRegistryTest, DuplicateRegistrationThrowsRuntimeError) {
  flag_registry<int, "local_unique_flag", 1, "First."> first;
  EXPECT_EQ(first(), 1);
  EXPECT_THROW(
      (flag_registry<int, "local_unique_flag", 2, "Duplicate.">{}),
      std::runtime_error);
  EXPECT_THROW(
      (flag_registry<std::string, "test_str", "other", "Dup global.">{}),
      std::runtime_error);
}

TEST(FlagRegistryTest, InternalSetAndResetApis) {
  flags_internal::set_flag_from_string(
      "test_int", "99", flags_internal::flag_tier::CONFIG);
  EXPECT_EQ(integer_flag(), 99);

  flags_internal::apply_flag_if_lower_tier(
      "test_int", "100", flags_internal::flag_tier::CONFIG);
  EXPECT_EQ(integer_flag(), 99);

  flags_internal::set_flag_from_string(
      "test_ms", "1.5s", flags_internal::flag_tier::CLI);
  EXPECT_EQ(milliseconds_flag(), 1500ms);

  flags_internal::reset_all_flags();
  EXPECT_EQ(integer_flag(), -42);
  EXPECT_EQ(milliseconds_flag(), 250ms);
}

} // namespace
} // namespace woof
