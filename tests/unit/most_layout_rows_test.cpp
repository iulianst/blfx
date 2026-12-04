// The layout rows of the fixed-size MOST objects (src/types/layouts/most.inc)
// against a table written here by hand from the measured C structure layouts
// (docs/format-notes.md §11, §12.5): every row's name (the document's member
// name, reserved_<offset> for a member the document does not list), disk
// offset, size, kind, and its 64-bit and 32-bit Windows offsets, which equal
// the disk offset (the structures hold no pointers). Then each table's
// header row against the type table's header for its type (32 bytes, or 40
// for the version-2 header) and its end against the type's size. The
// hand-image tests (objects_most_test.cpp) cover the disk offsets through
// the codec; the names, kinds and memory offsets, which the C interface will
// use, are checked only here.
#include "types/layouts/most.inc"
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
};

constexpr member_kind u8 = member_kind::u8;
constexpr member_kind u16 = member_kind::u16;
constexpr member_kind u32 = member_kind::u32;
constexpr member_kind u64 = member_kind::u64;
constexpr member_kind i16 = member_kind::i16;
constexpr member_kind i32 = member_kind::i32;
constexpr member_kind bytes = member_kind::bytes;
constexpr member_kind reserved = member_kind::reserved;

void expect_rows(std::span<const member_row> rows, const std::vector<hand_row>& hand, std::string_view what) {
  ASSERT_EQ(rows.size(), hand.size()) << what;
  for (std::size_t i = 0; i < hand.size(); ++i) {
    EXPECT_EQ(rows[i].name, hand[i].name) << what << " row " << i;
    EXPECT_EQ(rows[i].disk_offset, hand[i].offset) << what << " row " << i;
    EXPECT_EQ(rows[i].size, hand[i].size) << what << " row " << i;
    EXPECT_EQ(rows[i].kind, hand[i].kind) << what << " row " << i;
    EXPECT_EQ(rows[i].mem64_offset, hand[i].offset) << what << " row " << i;
    EXPECT_EQ(rows[i].mem32_offset, hand[i].offset) << what << " row " << i;
  }
}

namespace L = blfx::detail::layouts;

}  // namespace

TEST(MostLayoutRows, MatchMeasuredLayouts) {
  expect_rows(L::most_spy,
              {{"mHeader", 0, 32, bytes},
               {"mChannel", 32, 2, u16},
               {"mDir", 34, 1, u8},
               {"reserved_35", 35, 1, reserved},
               {"mSourceAdr", 36, 4, u32},
               {"mDestAdr", 40, 4, u32},
               {"mMsg", 44, 17, bytes},
               {"reserved_61", 61, 1, reserved},
               {"mRTyp", 62, 2, u16},
               {"mRTypAdr", 64, 1, u8},
               {"mState", 65, 1, u8},
               {"reserved_66", 66, 1, reserved},
               {"mAckNack", 67, 1, u8},
               {"mCRC", 68, 4, u32}},
              "type 22");
  expect_rows(L::most_ctrl,
              {{"mHeader", 0, 32, bytes},
               {"mChannel", 32, 2, u16},
               {"mDir", 34, 1, u8},
               {"reserved_35", 35, 1, reserved},
               {"mSourceAdr", 36, 4, u32},
               {"mDestAdr", 40, 4, u32},
               {"mMsg", 44, 17, bytes},
               {"reserved_61", 61, 1, reserved},
               {"mRTyp", 62, 2, u16},
               {"mRTypAdr", 64, 1, u8},
               {"mState", 65, 1, u8},
               {"reserved_66", 66, 1, reserved},
               {"mAckNack", 67, 1, u8}},
              "type 23");
  expect_rows(L::most_light_lock, {{"mHeader", 0, 32, bytes}, {"mChannel", 32, 2, u16}, {"mState", 34, 2, i16}},
              "type 24");
  expect_rows(L::most_statistic,
              {{"mHeader", 0, 32, bytes},
               {"mChannel", 32, 2, u16},
               {"mPktCnt", 34, 2, u16},
               {"mFrmCnt", 36, 4, i32},
               {"mLightCnt", 40, 4, i32},
               {"mBufferLevel", 44, 4, i32}},
              "type 25");
  expect_rows(L::most_hw_mode,
              {{"mHeader", 0, 40, bytes},
               {"mChannel", 40, 2, u16},
               {"reserved_42", 42, 2, reserved},
               {"mHWMode", 44, 2, u16},
               {"mHWModeMask", 46, 2, u16}},
              "type 34");
  expect_rows(L::most_reg,
              {{"mHeader", 0, 40, bytes},
               {"mChannel", 40, 2, u16},
               {"mSubType", 42, 1, u8},
               {"reserved_43", 43, 1, reserved},
               {"mHandle", 44, 4, u32},
               {"mOffset", 48, 4, u32},
               {"mChip", 52, 2, u16},
               {"mRegDataLen", 54, 2, u16},
               {"mRegData", 56, 16, bytes}},
              "type 35");
  expect_rows(L::most_gen_reg,
              {{"mHeader", 0, 40, bytes},
               {"mChannel", 40, 2, u16},
               {"mSubType", 42, 1, u8},
               {"reserved_43", 43, 1, reserved},
               {"mHandle", 44, 4, u32},
               {"mRegId", 48, 2, u16},
               {"reserved_50", 50, 2, reserved},
               {"reserved_52", 52, 4, reserved},
               {"mRegValue", 56, 8, u64}},
              "type 36");
  expect_rows(L::most_net_state,
              {{"mHeader", 0, 40, bytes},
               {"mChannel", 40, 2, u16},
               {"mStateNew", 42, 2, u16},
               {"mStateOld", 44, 2, u16},
               {"reserved_46", 46, 2, reserved}},
              "type 37");
  expect_rows(L::most_data_lost,
              {{"mHeader", 0, 40, bytes},
               {"mChannel", 40, 2, u16},
               {"reserved_42", 42, 2, reserved},
               {"mInfo", 44, 4, u32},
               {"mLostMsgsCtrl", 48, 4, u32},
               {"mLostMsgsAsync", 52, 4, u32},
               {"mLastGoodTimeStampNS", 56, 8, u64},
               {"mNextGoodTimeStampNS", 64, 8, u64}},
              "type 38");
  expect_rows(L::most_trigger,
              {{"mHeader", 0, 40, bytes},
               {"mChannel", 40, 2, u16},
               {"reserved_42", 42, 2, reserved},
               {"mMode", 44, 2, u16},
               {"mHW", 46, 2, u16},
               {"mPreviousTriggerValue", 48, 4, u32},
               {"mCurrentTriggerValue", 52, 4, u32}},
              "type 39");
  expect_rows(L::most_statistic_ex,
              {{"mHeader", 0, 40, bytes},
               {"mChannel", 40, 2, u16},
               {"reserved_42", 42, 2, reserved},
               {"mCodingErrors", 44, 4, u32},
               {"mFrameCounter", 48, 4, u32}},
              "type 67");
  expect_rows(L::most_tx_light, {{"mHeader", 0, 40, bytes}, {"mChannel", 40, 2, u16}, {"mState", 42, 2, u16}},
              "type 68");
  expect_rows(L::most_stress,
              {{"mHeader", 0, 40, bytes},
               {"mChannel", 40, 2, u16},
               {"mState", 42, 2, u16},
               {"mMode", 44, 2, u16},
               {"reserved_46", 46, 2, reserved}},
              "type 70");
  expect_rows(L::most_system_event,
              {{"mHeader", 0, 40, bytes},
               {"mChannel", 40, 2, u16},
               {"mId", 42, 2, u16},
               {"mValue", 44, 4, u32},
               {"mValueOld", 48, 4, u32}},
              "type 82");
  expect_rows(L::most_ecl,
              {{"mHeader", 0, 40, bytes},
               {"mChannel", 40, 2, u16},
               {"mMode", 42, 2, u16},
               {"mEclState", 44, 2, u16},
               {"reserved_46", 46, 2, reserved}},
              "type 95");
}

// Each table's header row is as wide as the header the type table names for
// its type (the shared codec stops the process otherwise), and its last row
// ends inside the type's size, which the type table and the hand values
// below agree on (format-notes §10, §12.5).
TEST(MostLayoutRows, HeaderRowIsTheTypesHeader) {
  struct table {
    std::uint32_t number;
    std::span<const member_row> rows;
    std::uint16_t header_size;
    std::uint32_t size;
  };
  const std::vector<table> tables = {
      {22, L::most_spy, 32, 72},           {23, L::most_ctrl, 32, 72},          {24, L::most_light_lock, 32, 40},
      {25, L::most_statistic, 32, 48},     {34, L::most_hw_mode, 40, 48},       {35, L::most_reg, 40, 72},
      {36, L::most_gen_reg, 40, 64},       {37, L::most_net_state, 40, 48},     {38, L::most_data_lost, 40, 72},
      {39, L::most_trigger, 40, 56},       {67, L::most_statistic_ex, 40, 56},  {68, L::most_tx_light, 40, 48},
      {70, L::most_stress, 40, 48},        {82, L::most_system_event, 40, 56},  {95, L::most_ecl, 40, 48},
  };
  for (const table& t : tables) {
    const blfx::detail::type_row* row = blfx::detail::find_type(t.number);
    ASSERT_NE(row, nullptr) << t.number;
    EXPECT_EQ(row->header_size, t.header_size) << t.number;
    EXPECT_EQ(row->header_version, t.header_size == 40 ? 2u : 1u) << t.number;
    EXPECT_EQ(row->disk_fixed_size, t.size) << t.number;
    EXPECT_EQ(t.rows[0].size, row->header_size) << t.number;
    const member_row& last = t.rows[t.rows.size() - 1];
    EXPECT_LE(std::uint64_t{last.disk_offset} + last.size, row->disk_fixed_size) << t.number;
  }
}
