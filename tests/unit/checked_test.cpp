// Checked 64-bit size arithmetic (internal: src/bytes/checked.hpp).
#include "bytes/checked.hpp"

#include <gtest/gtest.h>

#include <cstdint>

namespace {
constexpr std::uint64_t u64_max = ~std::uint64_t{0};
constexpr std::uint64_t two_32 = std::uint64_t{1} << 32;
}  // namespace

TEST(Checked, AddOverflowBoundary) {
  using blfx::detail::checked_add;
  EXPECT_EQ(checked_add(u64_max - 1, 1), u64_max);
  EXPECT_FALSE(checked_add(u64_max - 1, 2).has_value());
  EXPECT_FALSE(checked_add(2, u64_max - 1).has_value());
  EXPECT_FALSE(checked_add(u64_max, u64_max).has_value());
  EXPECT_EQ(checked_add(u64_max, 0), u64_max);
  EXPECT_EQ(checked_add(0, 0), std::uint64_t{0});
  EXPECT_EQ(checked_add(144, 32), std::uint64_t{176});
}

TEST(Checked, MulOverflowBoundary) {
  using blfx::detail::checked_mul;
  EXPECT_FALSE(checked_mul(two_32, two_32).has_value());
  // (2^32 - 1)(2^32 + 1) = 2^64 - 1, the largest product that fits.
  EXPECT_EQ(checked_mul(two_32 - 1, two_32 + 1), u64_max);
  EXPECT_FALSE(checked_mul(two_32 + 1, two_32 + 1).has_value());
  EXPECT_FALSE(checked_mul(u64_max, 2).has_value());
  EXPECT_EQ(checked_mul(0, u64_max), std::uint64_t{0});
  EXPECT_EQ(checked_mul(u64_max, 0), std::uint64_t{0});
  EXPECT_EQ(checked_mul(u64_max, 1), u64_max);
  EXPECT_EQ(checked_mul(10000, 3), std::uint64_t{30000});
}

TEST(Checked, SubBelowZeroEmpty) {
  using blfx::detail::checked_sub;
  EXPECT_FALSE(checked_sub(0, 1).has_value());
  EXPECT_FALSE(checked_sub(31, 32).has_value());
  EXPECT_FALSE(checked_sub(0, u64_max).has_value());
  EXPECT_EQ(checked_sub(32, 32), std::uint64_t{0});
  EXPECT_EQ(checked_sub(u64_max, 1), u64_max - 1);
  EXPECT_EQ(checked_sub(48, 16), std::uint64_t{32});
}
