#include "woof/flags/scoped_override.h"

#include <chrono>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "woof/flags/flags.h"
#include "woof/flags/parser.h"
#include "gtest/gtest.h"

namespace woof {
namespace {

using namespace std::chrono_literals;

flag_registry<std::string, "override_str", "initial", "String flag.">
    override_string_flag;
flag_registry<int, "override_int", 10, "Int flag."> override_int_flag;
flag_registry<std::chrono::milliseconds, "override_ms", 100ms, "Duration flag.">
    override_ms_flag;
flag_registry<bool, "override_bool", false, "Bool flag."> override_bool_flag;

class scoped_config_source {
public:
  explicit scoped_config_source(
      std::unordered_map<std::string, std::string> values)
      : _id(flags_internal::register_config_source(
            [values = std::move(values)]() { return values; })) {}

  ~scoped_config_source() { flags_internal::unregister_config_source(_id); }

private:
  std::uint64_t _id;
};

TEST(ScopedOverrideTest, TypedAndStringOverridesRestoreOnDestruction) {
  EXPECT_EQ(override_string_flag(), "initial");
  EXPECT_EQ(override_int_flag(), 10);
  EXPECT_EQ(override_ms_flag(), 100ms);
  EXPECT_FALSE(override_bool_flag());

  {
    scoped_flag_override guard_str(override_string_flag, std::string("temp"));
    scoped_flag_override guard_int("override_int", "42");
    scoped_flag_override guard_ms("override_ms", "2s");
    scoped_flag_override guard_bool(override_bool_flag, true);

    EXPECT_EQ(override_string_flag(), "temp");
    EXPECT_EQ(override_int_flag(), 42);
    EXPECT_EQ(override_ms_flag(), 2000ms);
    EXPECT_TRUE(override_bool_flag());
  }

  EXPECT_EQ(override_string_flag(), "initial");
  EXPECT_EQ(override_int_flag(), 10);
  EXPECT_EQ(override_ms_flag(), 100ms);
  EXPECT_FALSE(override_bool_flag());
}

TEST(ScopedOverrideTest, MoveSemanticsTransferAndRestoreProperly) {
  std::optional<scoped_flag_override> outer;
  {
    scoped_flag_override first(override_int_flag, 111);
    EXPECT_EQ(override_int_flag(), 111);

    scoped_flag_override second(std::move(first));
    EXPECT_EQ(override_int_flag(), 111);

    outer.emplace(override_int_flag, 222);
    EXPECT_EQ(override_int_flag(), 222);

    *outer = std::move(second);
    // Moving second into outer restores outer's prior snapshot (111) and now
    // outer holds the original snapshot (10).
    EXPECT_EQ(override_int_flag(), 111);
  }
  EXPECT_EQ(override_int_flag(), 111);

  outer.reset();
  EXPECT_EQ(override_int_flag(), 10);
}

TEST(ScopedOverrideTest, NestedOverridesRestoreInLifoOrder) {
  EXPECT_EQ(override_string_flag(), "initial");
  {
    scoped_flag_override first(override_string_flag, std::string("level_one"));
    EXPECT_EQ(override_string_flag(), "level_one");
    {
      scoped_flag_override second("override_str", "level_two");
      EXPECT_EQ(override_string_flag(), "level_two");
      {
        scoped_flag_override third(
            override_string_flag, std::string("level_three"));
        EXPECT_EQ(override_string_flag(), "level_three");
      }
      EXPECT_EQ(override_string_flag(), "level_two");
    }
    EXPECT_EQ(override_string_flag(), "level_one");
  }
  EXPECT_EQ(override_string_flag(), "initial");
}

TEST(ScopedOverrideTest, UnknownOrInvalidOverrideThrows) {
  EXPECT_THROW(
      scoped_flag_override("unknown_flag_name", "value"),
      std::invalid_argument);
  EXPECT_THROW(
      scoped_flag_override("override_int", "not_a_number"),
      std::invalid_argument);
  EXPECT_EQ(override_int_flag(), 10);
}

TEST(ScopedOverrideTest, ApplyConfigFlagsRespectsActiveOverrides) {
  scoped_config_source config({
      {"override_str", "from_config"},
      {"override_int", "77"},
  });

  {
    scoped_flag_override guard_str(
        override_string_flag, std::string("test_override"));
    apply_config_flags();
    EXPECT_EQ(override_string_flag(), "test_override");
    EXPECT_EQ(override_int_flag(), 77);
  }

  EXPECT_EQ(override_string_flag(), "initial");
  apply_config_flags();
  EXPECT_EQ(override_string_flag(), "from_config");

  {
    scoped_flag_override guard_str(
        override_string_flag, std::string("over_config"));
    EXPECT_EQ(override_string_flag(), "over_config");
    apply_config_flags();
    EXPECT_EQ(override_string_flag(), "over_config");
  }
  EXPECT_EQ(override_string_flag(), "from_config");

  flags_internal::reset_all_flags();
}

} // namespace
} // namespace woof
