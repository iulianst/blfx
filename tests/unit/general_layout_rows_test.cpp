// The layout rows of the fixed-size general, AFDX and A429 objects
// (src/types/layouts/can_general.inc) against a table written here by hand
// from the measured C structure layouts (docs/format-notes.md §11, §12.1):
// every row's name (the document's member name, reserved_<offset> for an
// unlisted member), disk offset, size, kind, 64-bit offset and 32-bit
// Windows offset. The hand-image tests (objects_general_test.cpp) cover the
// disk offsets through the codecs; the names, kinds and memory offsets,
// which the C interface will use, are checked only here.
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
constexpr member_kind i32 = member_kind::i32;
constexpr member_kind f64 = member_kind::f64;
constexpr member_kind bytes = member_kind::bytes;
constexpr member_kind reserved = member_kind::reserved;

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

TEST(GeneralLayoutRows, MatchMeasuredLayouts) {
  expect_rows(L::gps_event,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mFlags", 32, 4, u32, 32, 32},
               {"mChannel", 36, 2, u16, 36, 36},
               {"mReserved", 38, 2, u16, 38, 38},
               {"mLatitude", 40, 8, f64, 40, 40},
               {"mLongitude", 48, 8, f64, 48, 48},
               {"mAltitude", 56, 8, f64, 56, 56},
               {"mSpeed", 64, 8, f64, 64, 64},
               {"mCourse", 72, 8, f64, 72, 72}},
              "type 46");
  expect_rows(L::wlan_statistic,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mFlags", 34, 2, u16, 34, 34},
               {"mRxPacketCount", 36, 4, u32, 36, 36},
               {"mRxByteCount", 40, 4, u32, 40, 40},
               {"mTxPacketCount", 44, 4, u32, 44, 44},
               {"mTxByteCount", 48, 4, u32, 48, 48},
               {"mCollisionCount", 52, 4, u32, 52, 52},
               {"mErrorCount", 56, 4, u32, 56, 56}},
              "type 94");
  expect_rows(L::afdx_statistic,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mFlags", 34, 2, u16, 34, 34},
               {"mRxPacketCount", 36, 4, u32, 36, 36},
               {"mRxByteCount", 40, 4, u32, 40, 40},
               {"mTxPacketCount", 44, 4, u32, 44, 44},
               {"mTxByteCount", 48, 4, u32, 48, 48},
               {"mCollisionCount", 52, 4, u32, 52, 52},
               {"mErrorCount", 56, 4, u32, 56, 56},
               {"mStatDroppedRedundantPacketCount", 60, 4, u32, 60, 60},
               {"mStatDroppedRedundantErrorCount", 64, 4, u32, 64, 64},
               {"mStatDroppedIntegrityErrorCount", 68, 4, u32, 68, 68},
               {"mStatAvrgPeriodMsec", 72, 4, u32, 72, 72},
               {"mStatAvrgJitterMysec", 76, 4, u32, 76, 76},
               {"mVLId", 80, 4, u32, 80, 80},
               {"mStatDuration", 84, 4, u32, 84, 84}},
              "type 98");
  expect_rows(L::afdx_line_status,
              {{"mFlags", 0, 2, u16, 0, 0},
               {"mLinkStatus", 2, 1, u8, 2, 2},
               {"mEthernetPhy", 3, 1, u8, 3, 3},
               {"mDuplex", 4, 1, u8, 4, 4},
               {"mMdi", 5, 1, u8, 5, 5},
               {"mConnector", 6, 1, u8, 6, 6},
               {"mClockMode", 7, 1, u8, 7, 7},
               {"mPairs", 8, 1, u8, 8, 8},
               {"mReserved", 9, 1, u8, 9, 9},
               {"mBitrate", 12, 4, u32, 12, 12}},
              "AFDX line status");
  expect_rows(L::afdx_status,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mStatusA", 36, 16, bytes, 36, 36},
               {"mStatusB", 52, 16, bytes, 52, 52}},
              "type 106");
  expect_rows(L::afdx_bus_statistic,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mFlags", 34, 2, u16, 34, 34},
               {"mStatDuration", 36, 4, u32, 36, 36},
               {"mStatRxPacketCountHW", 40, 4, u32, 40, 40},
               {"mStatTxPacketCountHW", 44, 4, u32, 44, 44},
               {"mStatRxErrorCountHW", 48, 4, u32, 48, 48},
               {"mStatTxErrorCountHW", 52, 4, u32, 52, 52},
               {"mStatRxBytesHW", 56, 4, u32, 56, 56},
               {"mStatTxBytesHW", 60, 4, u32, 60, 60},
               {"mStatRxPacketCount", 64, 4, u32, 64, 64},
               {"mStatTxPacketCount", 68, 4, u32, 68, 68},
               {"mStatDroppedPacketCount", 72, 4, u32, 72, 72},
               {"mStatInvalidPacketCount", 76, 4, u32, 76, 76},
               {"mStatLostPacketCount", 80, 4, u32, 80, 80},
               {"mLine", 84, 1, u8, 84, 84},
               {"mLinkStatus", 85, 1, u8, 85, 85},
               {"mLinkSpeed", 86, 2, u16, 86, 86},
               {"mLinkLost", 88, 2, u16, 88, 88}},
              "type 107");
  expect_rows(L::afdx_error_event,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mErrorLevel", 34, 2, u16, 34, 34},
               {"mSourceIdentifier", 36, 4, u32, 36, 36},
               {"mErrorText", 40, 512, bytes, 40, 40},
               {"mErrorAttributes", 552, 512, bytes, 552, 552}},
              "type 109");
  expect_rows(L::a429_error_event,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mErrorType", 34, 2, u16, 34, 34},
               {"mSourceIdentifier", 36, 4, u32, 36, 36},
               {"mErrReason", 40, 4, u32, 40, 40},
               {"mErrorText", 44, 512, bytes, 44, 44},
               {"mErrorAttributes", 556, 512, bytes, 556, 556}},
              "type 110");
  expect_rows(L::a429_status,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mDir", 34, 1, u8, 34, 34},
               {"mParity", 36, 2, u16, 36, 36},
               {"mMinGap", 40, 4, u32, 40, 40},
               {"mBitrate", 44, 4, u32, 44, 44},
               {"mMinBitrate", 48, 4, u32, 48, 48},
               {"mMaxBitrate", 52, 4, u32, 52, 52}},
              "type 111");
  expect_rows(L::a429_bus_statistic,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mDir", 34, 1, u8, 34, 34},
               {"mBusload", 36, 4, u32, 36, 36},
               {"mDataTotal", 40, 4, u32, 40, 40},
               {"mErrorTotal", 44, 4, u32, 44, 44},
               {"mBitrate", 48, 4, u32, 48, 48},
               {"mParityErrors", 52, 2, u16, 52, 52},
               {"mBitrateErrors", 54, 2, u16, 54, 54},
               {"mGapErrors", 56, 2, u16, 56, 56},
               {"mLineErrors", 58, 2, u16, 58, 58},
               {"mFormatErrors", 60, 2, u16, 60, 60},
               {"mDutyFactorErrors", 62, 2, u16, 62, 62},
               {"mWordLenErrors", 64, 2, u16, 64, 64},
               {"mCodingErrors", 66, 2, u16, 66, 66},
               {"mIdleErrors", 68, 2, u16, 68, 68},
               {"mLevelErrors", 70, 2, u16, 70, 70},
               {"mLabelCount", 72, 512, bytes, 72, 72}},
              "type 112");
  expect_rows(L::a429_message,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mA429Data", 32, 4, bytes, 32, 32},
               {"mChannel", 36, 2, u16, 36, 36},
               {"mDir", 38, 1, u8, 38, 38},
               {"reserved_39", 39, 1, reserved, 39, 39},
               {"mBitrate", 40, 4, u32, 40, 40},
               {"mErrReason", 44, 4, i32, 44, 44},
               {"mErrPosition", 48, 2, u16, 48, 48},
               {"mFrameGap", 56, 8, u64, 56, 56},
               {"mFrameLength", 64, 4, u32, 64, 64},
               {"mMsgCtrl", 68, 2, u16, 68, 68},
               {"mCycleTime", 72, 4, u32, 72, 72},
               {"mError", 76, 4, u32, 76, 76},
               {"mBitLenOfLastBit", 80, 4, u32, 80, 80}},
              "type 113");
  expect_rows(L::data_lost_begin, {{"mHeader", 0, 32, bytes, 0, 0}, {"mQueueIdentifier", 32, 4, u32, 32, 32}},
              "type 125");
  expect_rows(L::data_lost_end,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mQueueIdentifier", 32, 4, u32, 32, 32},
               {"mFirstObjectLostTimeStamp", 40, 8, u64, 40, 40},
               {"mNumberOfLostEvents", 48, 4, u32, 48, 48}},
              "type 126");
  expect_rows(L::water_mark_event, {{"mHeader", 0, 32, bytes, 0, 0}, {"mQueueState", 32, 4, u32, 32, 32}},
              "type 127");
}

}  // namespace
