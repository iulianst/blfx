// The layout rows of the fixed-size CAN objects (src/types/layouts/
// can_general.inc) against a table written here by hand from the measured C
// structure layouts (docs/format-notes.md §11, §12.1): every row's name (the
// document's member name), disk offset, size, kind, 64-bit offset and 32-bit
// Windows offset. The hand-image tests (objects_can_test.cpp) cover the disk
// offsets through the codecs; the names and the memory offsets, which the C
// interface will use, are checked only here.
#include "types/layouts/can_general.inc"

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
  std::uint32_t disk, size;
  member_kind kind;
  std::uint32_t m64, m32;
};

constexpr member_kind u8 = member_kind::u8;
constexpr member_kind u16 = member_kind::u16;
constexpr member_kind u32 = member_kind::u32;
constexpr member_kind u64 = member_kind::u64;
constexpr member_kind bytes = member_kind::bytes;

void expect_rows(std::span<const member_row> rows, const std::vector<hand_row>& hand, std::string_view what) {
  ASSERT_EQ(rows.size(), hand.size()) << what;
  for (std::size_t i = 0; i < hand.size(); ++i) {
    EXPECT_EQ(rows[i].name, hand[i].name) << what << " row " << i;
    EXPECT_EQ(rows[i].disk_offset, hand[i].disk) << what << " row " << i;
    EXPECT_EQ(rows[i].size, hand[i].size) << what << " row " << i;
    EXPECT_EQ(rows[i].kind, hand[i].kind) << what << " row " << i;
    EXPECT_EQ(rows[i].mem64_offset, hand[i].m64) << what << " row " << i;
    EXPECT_EQ(rows[i].mem32_offset, hand[i].m32) << what << " row " << i;
  }
}

namespace L = blfx::detail::layouts;

TEST(CanLayoutRows, MatchMeasuredLayouts) {
  expect_rows(L::can_fd_ext_frame_data, {{"mBTRExtArb", 0, 4, u32, 0, 0}, {"mBTRExtData", 4, 4, u32, 4, 4}},
              "CAN FD extended bit timing");
  expect_rows(L::can_message,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mFlags", 34, 1, u8, 34, 34},
               {"mDLC", 35, 1, u8, 35, 35},
               {"mID", 36, 4, u32, 36, 36},
               {"mData", 40, 8, bytes, 40, 40}},
              "type 1");
  expect_rows(L::can_error_frame,
              {{"mHeader", 0, 32, bytes, 0, 0}, {"mChannel", 32, 2, u16, 32, 32}, {"mLength", 34, 2, u16, 34, 34}},
              "type 2");
  expect_rows(L::can_overload_frame,
              {{"mHeader", 0, 32, bytes, 0, 0}, {"mChannel", 32, 2, u16, 32, 32}, {"mDummy", 34, 2, u16, 34, 34}},
              "type 3");
  expect_rows(L::can_driver_statistic,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mBusLoad", 34, 2, u16, 34, 34},
               {"mStandardDataFrames", 36, 4, u32, 36, 36},
               {"mExtendedDataFrames", 40, 4, u32, 40, 40},
               {"mStandardRemoteFrames", 44, 4, u32, 44, 44},
               {"mExtendedRemoteFrames", 48, 4, u32, 48, 48},
               {"mErrorFrames", 52, 4, u32, 52, 52},
               {"mOverloadFrames", 56, 4, u32, 56, 56}},
              "type 4");
  expect_rows(L::app_trigger,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mPreTriggerTime", 32, 8, u64, 32, 32},
               {"mPostTriggerTime", 40, 8, u64, 40, 40},
               {"mChannel", 48, 2, u16, 48, 48},
               {"mFlags", 50, 2, u16, 50, 50},
               {"mAppSecific2", 52, 4, u32, 52, 52}},
              "type 5");
  expect_rows(L::can_driver_error,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mTXErrors", 34, 1, u8, 34, 34},
               {"mRXErrors", 35, 1, u8, 35, 35},
               {"mErrorCode", 36, 4, u32, 36, 36}},
              "type 31");
  expect_rows(L::can_driver_hw_sync,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mFlags", 34, 1, u8, 34, 34},
               {"mDummy", 35, 1, u8, 35, 35}},
              "type 44");
  expect_rows(L::can_error_frame_ext,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mLength", 34, 2, u16, 34, 34},
               {"mFlags", 36, 4, u32, 36, 36},
               {"mECC", 40, 1, u8, 40, 40},
               {"mPosition", 41, 1, u8, 41, 41},
               {"mDLC", 42, 1, u8, 42, 42},
               {"mReserved1", 43, 1, u8, 43, 43},
               {"mFrameLengthInNS", 44, 4, u32, 44, 44},
               {"mID", 48, 4, u32, 48, 48},
               {"mFlagsExt", 52, 2, u16, 52, 52},
               {"mReserved2", 54, 2, u16, 54, 54},
               {"mData", 56, 8, bytes, 56, 56}},
              "type 73");
  expect_rows(L::can_driver_error_ext,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mTXErrors", 34, 1, u8, 34, 34},
               {"mRXErrors", 35, 1, u8, 35, 35},
               {"mErrorCode", 36, 4, u32, 36, 36},
               {"mFlags", 40, 4, u32, 40, 40},
               {"mState", 44, 1, u8, 44, 44},
               {"mReserved1", 45, 1, u8, 45, 45},
               {"mReserved2", 46, 2, u16, 46, 46},
               {"mReserved3", 48, 16, bytes, 48, 48}},
              "type 74");
  expect_rows(L::can_message2,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mFlags", 34, 1, u8, 34, 34},
               {"mDLC", 35, 1, u8, 35, 35},
               {"mID", 36, 4, u32, 36, 36},
               {"mData", 40, 8, bytes, 40, 40},
               {"mFrameLength", 48, 4, u32, 48, 48},
               {"mBitCount", 52, 1, u8, 52, 52},
               {"mReserved1", 53, 1, u8, 53, 53},
               {"mReserved2", 54, 2, u16, 54, 54}},
              "type 86");
  expect_rows(L::can_settings_changed,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mChangeType", 34, 1, u8, 34, 34},
               {"mBitTimings", 36, 8, bytes, 36, 36}},
              "type 129");
}

// The CAN FD 64 objects (format-notes §13): the fixed part's members, then
// the structure's data array and extension block, and the structure's size.
TEST(CanLayoutRows, CanFd64MatchMeasuredLayouts) {
  expect_rows(L::can_fd_message64,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 1, u8, 32, 32},
               {"mDLC", 33, 1, u8, 33, 33},
               {"mValidDataBytes", 34, 1, u8, 34, 34},
               {"mTxCount", 35, 1, u8, 35, 35},
               {"mID", 36, 4, u32, 36, 36},
               {"mFrameLength", 40, 4, u32, 40, 40},
               {"mFlags", 44, 4, u32, 44, 44},
               {"mBtrCfgArb", 48, 4, u32, 48, 48},
               {"mBtrCfgData", 52, 4, u32, 52, 52},
               {"mTimeOffsetBrsNs", 56, 4, u32, 56, 56},
               {"mTimeOffsetCRCDelNs", 60, 4, u32, 60, 60},
               {"mBitCount", 64, 2, u16, 64, 64},
               {"mDir", 66, 1, u8, 66, 66},
               {"mExtDataOffset", 67, 1, u8, 67, 67},
               {"mCRC", 68, 4, u32, 68, 68},
               {"mData", 72, 64, bytes, 72, 72},
               {"mExtFrameData", 136, 8, bytes, 136, 136}},
              "type 101");
  EXPECT_EQ(L::can_fd_message64_size, 144u);
  expect_rows(L::can_fd_error_frame64,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 1, u8, 32, 32},
               {"mDLC", 33, 1, u8, 33, 33},
               {"mValidDataBytes", 34, 1, u8, 34, 34},
               {"mECC", 35, 1, u8, 35, 35},
               {"mFlags", 36, 2, u16, 36, 36},
               {"mErrorCodeExt", 38, 2, u16, 38, 38},
               {"mExtFlags", 40, 2, u16, 40, 40},
               {"mExtDataOffset", 42, 1, u8, 42, 42},
               {"reserved1", 43, 1, u8, 43, 43},
               {"mID", 44, 4, u32, 44, 44},
               {"mFrameLength", 48, 4, u32, 48, 48},
               {"mBtrCfgArb", 52, 4, u32, 52, 52},
               {"mBtrCfgData", 56, 4, u32, 56, 56},
               {"mTimeOffsetBrsNs", 60, 4, u32, 60, 60},
               {"mTimeOffsetCRCDelNs", 64, 4, u32, 64, 64},
               {"mCRC", 68, 4, u32, 68, 68},
               {"mErrorPosition", 72, 2, u16, 72, 72},
               {"mReserved2", 74, 2, u16, 74, 74},
               {"mData", 76, 64, bytes, 76, 76},
               {"mExtFrameData", 140, 8, bytes, 140, 140}},
              "type 104");
  EXPECT_EQ(L::can_fd_error_frame64_size, 152u);
}

}  // namespace
