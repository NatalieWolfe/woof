#include "woof/flags/fixed_string.h"

#include <string_view>

#include "gtest/gtest.h"

namespace woof {
namespace {

template <fixed_string Name>
struct nttp_holder {
  static constexpr std::string_view get_view() noexcept { return Name.view(); }
  static constexpr std::string_view get_implicit() noexcept { return Name; }
};

TEST(FixedStringTest, NttpUsageAndViews) {
  constexpr fixed_string literal("out_prefix");
  EXPECT_EQ(literal.view(), "out_prefix");

  std::string_view implicit = literal;
  EXPECT_EQ(implicit, "out_prefix");

  EXPECT_EQ(nttp_holder<"listen_address">::get_view(), "listen_address");
  EXPECT_EQ(nttp_holder<"listen_address">::get_implicit(), "listen_address");
}

TEST(FixedStringTest, EqualityComparison) {
  constexpr fixed_string first("port");
  constexpr fixed_string second("port");
  constexpr fixed_string third("host");

  EXPECT_EQ(first, second);
  EXPECT_NE(first, third);
}

TEST(FixedStringTest, EmptyStringLiteral) {
  constexpr fixed_string empty("");
  EXPECT_TRUE(empty.view().empty());
  EXPECT_EQ(empty.view().size(), 0U);

  std::string_view implicit = empty;
  EXPECT_EQ(implicit, "");
  EXPECT_TRUE(nttp_holder<"">::get_view().empty());
}

} // namespace
} // namespace woof
