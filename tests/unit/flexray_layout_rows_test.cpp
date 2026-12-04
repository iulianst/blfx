// The layout rows of the FlexRay objects (src/types/layouts/flexray.inc)
// against a table written here by hand from the measured C structure layouts
// (docs/format-notes.md §11, §12.3): every row's name (the document's member
// name), disk offset, size, kind, and its 64-bit and 32-bit Windows offsets,
// which equal the disk offset (the structures hold no pointers). The
// hand-image tests (objects_flexray_test.cpp) cover the disk offsets through
// the codec; the names, kinds and memory offsets, which the C interface will
// use, are checked only here.
#include "types/layouts/flexray.inc"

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
constexpr member_kind bytes = member_kind::bytes;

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

TEST(FlexrayLayoutRows, MatchMeasuredLayouts) {
  expect_rows(L::flexray_v6_start_cycle_event,
              {{"mHeader", 0, 32, bytes},
               {"mChannel", 32, 2, u16},
               {"mDir", 34, 1, u8},
               {"mLowTime", 35, 1, u8},
               {"mFPGATick", 36, 4, u32},
               {"mFPGATickOverflow", 40, 4, u32},
               {"mClientIndex", 44, 4, u32},
               {"mClusterTime", 48, 4, u32},
               {"mDataBytes", 52, 2, bytes},
               {"mReserved", 54, 2, u16}},
              "type 40");
  expect_rows(L::flexray_v6_message,
              {{"mHeader", 0, 32, bytes},
               {"mChannel", 32, 2, u16},
               {"mDir", 34, 1, u8},
               {"mLowTime", 35, 1, u8},
               {"mFPGATick", 36, 4, u32},
               {"mFPGATickOverflow", 40, 4, u32},
               {"mClientIndex", 44, 4, u32},
               {"mClusterTime", 48, 4, u32},
               {"mFrameId", 52, 2, u16},
               {"mHeaderCRC", 54, 2, u16},
               {"mFrameState", 56, 2, u16},
               {"mLength", 58, 1, u8},
               {"mCycle", 59, 1, u8},
               {"mHeaderBitMask", 60, 1, u8},
               {"mReserved1", 61, 1, u8},
               {"mReserved2", 62, 2, u16},
               {"mDataBytes", 64, 64, bytes}},
              "type 41");
  expect_rows(L::flexray_vfr_receive_msg,
              {{"mHeader", 0, 32, bytes},
               {"mChannel", 32, 2, u16},
               {"mVersion", 34, 2, u16},
               {"mChannelMask", 36, 2, u16},
               {"mDir", 38, 1, u8},
               {"mClientIndex", 40, 4, u32},
               {"mClusterNo", 44, 4, u32},
               {"mFrameId", 48, 2, u16},
               {"mHeaderCRC1", 50, 2, u16},
               {"mHeaderCRC2", 52, 2, u16},
               {"mByteCount", 54, 2, u16},
               {"mDataCount", 56, 2, u16},
               {"mCycle", 58, 1, u8},
               {"mTag", 60, 4, u32},
               {"mData", 64, 4, u32},
               {"mFrameFlags", 68, 4, u32},
               {"mAppParameter", 72, 4, u32},
               {"mDataBytes", 76, 254, bytes}},
              "type 50");
  expect_rows(L::flexray_vfr_receive_msg_ex,
              {{"mHeader", 0, 32, bytes},
               {"mChannel", 32, 2, u16},
               {"mVersion", 34, 2, u16},
               {"mChannelMask", 36, 2, u16},
               {"mDir", 38, 2, u16},
               {"mClientIndex", 40, 4, u32},
               {"mClusterNo", 44, 4, u32},
               {"mFrameId", 48, 2, u16},
               {"mHeaderCRC1", 50, 2, u16},
               {"mHeaderCRC2", 52, 2, u16},
               {"mByteCount", 54, 2, u16},
               {"mDataCount", 56, 2, u16},
               {"mCycle", 58, 2, u16},
               {"mTag", 60, 4, u32},
               {"mData", 64, 4, u32},
               {"mFrameFlags", 68, 4, u32},
               {"mAppParameter", 72, 4, u32},
               {"mFrameCRC", 76, 4, u32},
               {"mFrameLengthNS", 80, 4, u32},
               {"mFrameId1", 84, 2, u16},
               {"mPDUOffset", 86, 2, u16},
               {"mBlfLogMask", 88, 2, u16},
               {"mReservedW", 90, 2, u16},
               {"mReserved", 92, 24, bytes},
               {"mDataBytes", 116, 254, bytes}},
              "type 66");
  expect_rows(L::flexray_vfr_start_cycle,
              {{"mHeader", 0, 32, bytes},
               {"mChannel", 32, 2, u16},
               {"mVersion", 34, 2, u16},
               {"mChannelMask", 36, 2, u16},
               {"mDir", 38, 1, u8},
               {"mCycle", 39, 1, u8},
               {"mClientIndex", 40, 4, u32},
               {"mClusterNo", 44, 4, u32},
               {"mNmSize", 48, 2, u16},
               {"mDataBytes", 50, 12, bytes},
               {"mTag", 64, 4, u32},
               {"mData", 68, 20, bytes},
               {"mReserved", 88, 2, u16}},
              "type 49");
  expect_rows(L::flexray_vfr_status,
              {{"mHeader", 0, 32, bytes},
               {"mChannel", 32, 2, u16},
               {"mVersion", 34, 2, u16},
               {"mChannelMask", 36, 2, u16},
               {"mCycle", 38, 1, u8},
               {"mClientIndex", 40, 4, u32},
               {"mClusterNo", 44, 4, u32},
               {"mWus", 48, 4, u32},
               {"mCcSyncState", 52, 4, u32},
               {"mTag", 56, 4, u32},
               {"mData", 60, 8, bytes},
               {"mReserved", 68, 32, bytes}},
              "type 48");
  expect_rows(L::flexray_vfr_error,
              {{"mHeader", 0, 32, bytes},
               {"mChannel", 32, 2, u16},
               {"mVersion", 34, 2, u16},
               {"mChannelMask", 36, 2, u16},
               {"mCycle", 38, 1, u8},
               {"mClientIndex", 40, 4, u32},
               {"mClusterNo", 44, 4, u32},
               {"mTag", 48, 4, u32},
               {"mData", 52, 16, bytes},
               {"mReserved", 68, 2, u16}},
              "type 47");
}
