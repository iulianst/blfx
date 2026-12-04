// The layout rows of the TPDiag object (src/types/layouts/tpdiag.inc) against
// a table written here by hand from the measured C structure layout
// (docs/format-notes.md §11, §12.6): every row's name, disk offset, size,
// kind, 64-bit and 32-bit Windows offsets, and each part row's length member
// and pointer offsets. The fixed part on disk is the 32-bit structure up to
// its first pointer, so the pointer rows lie past it. The hand-image tests
// (objects_tpdiag_test.cpp) cover the disk offsets through the codec; the
// names, kinds and memory offsets, which the C interface will use, are
// checked only here.
#include "types/layouts/tpdiag.inc"
#include "types/type_table.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace {

using blfx::detail::member_kind;
using blfx::detail::member_row;

struct hand_row {
  std::string_view name;
  std::uint32_t offset, size;
  member_kind kind;
  std::uint32_t mem64, mem32;
};

struct hand_part {
  std::string_view name;
  std::uint32_t length_disk;
  std::uint8_t width;
  std::uint32_t p64, p32;
};

constexpr member_kind u32 = member_kind::u32;
constexpr member_kind bytes = member_kind::bytes;
constexpr member_kind pointer = member_kind::pointer;

namespace L = blfx::detail::layouts;

}  // namespace

TEST(TpdiagLayoutRows, MatchMeasuredLayout) {
  const std::vector<hand_row> hand = {
      {"mHeader", 0, 32, bytes, 0, 0},
      {"mDiagDescriptionHandle", 32, 4, u32, 32, 32},
      {"mDiagVariantHandle", 36, 4, u32, 36, 36},
      {"mDiagServiceHandle", 40, 4, u32, 40, 40},
      {"mEcuQualifierLength", 44, 4, u32, 44, 44},
      {"mVariantQualifierLength", 48, 4, u32, 48, 48},
      {"mServiceQualifierLength", 52, 4, u32, 52, 52},
      {"mEcuQualifier", 56, 4, pointer, 56, 56},
      {"mVariantQualifier", 60, 4, pointer, 64, 60},
      {"mServiceQualifier", 64, 4, pointer, 72, 64},
  };
  const std::span<const member_row> rows = L::diag_request_interpretation;
  ASSERT_EQ(rows.size(), hand.size());
  for (std::size_t i = 0; i < hand.size(); ++i) {
    EXPECT_EQ(rows[i].name, hand[i].name) << "row " << i;
    EXPECT_EQ(rows[i].disk_offset, hand[i].offset) << "row " << i;
    EXPECT_EQ(rows[i].size, hand[i].size) << "row " << i;
    EXPECT_EQ(rows[i].kind, hand[i].kind) << "row " << i;
    EXPECT_EQ(rows[i].mem64_offset, hand[i].mem64) << "row " << i;
    EXPECT_EQ(rows[i].mem32_offset, hand[i].mem32) << "row " << i;
  }
  const std::vector<hand_part> hand_parts = {
      {"mEcuQualifier", 44, 4, 56, 56},
      {"mVariantQualifier", 48, 4, 64, 60},
      {"mServiceQualifier", 52, 4, 72, 64},
  };
  const std::span<const blfx::detail::variable_part_row> parts = L::diag_request_interpretation_parts;
  ASSERT_EQ(parts.size(), hand_parts.size());
  for (std::size_t i = 0; i < hand_parts.size(); ++i) {
    EXPECT_EQ(parts[i].name, hand_parts[i].name) << "part " << i;
    EXPECT_EQ(parts[i].length_disk_offset, hand_parts[i].length_disk) << "part " << i;
    EXPECT_EQ(parts[i].length_width, hand_parts[i].width) << "part " << i;
    EXPECT_EQ(parts[i].unit, 1u) << "part " << i;
    EXPECT_EQ(parts[i].pointer_mem64_offset, hand_parts[i].p64) << "part " << i;
    EXPECT_EQ(parts[i].pointer_mem32_offset, hand_parts[i].p32) << "part " << i;
  }
  const blfx::detail::type_row* row = blfx::detail::find_type(119);
  ASSERT_NE(row, nullptr);
  EXPECT_EQ(row->header_size, 32u);
  EXPECT_EQ(row->disk_fixed_size, 56u);
  EXPECT_EQ(row->variable_parts, 3u);
  EXPECT_FALSE(row->padded);
}
