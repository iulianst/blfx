// The layout rows of the general, AFDX and A429 objects, fixed-size and
// variable-length (src/types/layouts/can_general.inc) against a table written here by hand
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
  // The 2026 edition's objects (CAN_and_General §3.41, §3.42), as measured.
  expect_rows(L::tunnel_protocol_decoder_event,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mDecoderType", 32, 4, u32, 32, 32},
               {"mEventType", 36, 4, u32, 36, 36},
               {"mDeviceId", 40, 4, u32, 40, 40},
               {"mStreamId", 44, 4, u32, 44, 44},
               {"mInterfaceId", 48, 4, u32, 48, 48}},
              "type 138");
  expect_rows(L::video_sync, {{"mHeader", 0, 32, bytes, 0, 0}, {"mFrameNumber", 32, 8, u64, 32, 32}}, "type 108");
}


struct hand_part {
  std::string_view name;
  std::uint32_t length_disk;
  std::uint8_t width;
  std::uint32_t p64, p32;
};

void expect_parts(std::span<const blfx::detail::variable_part_row> parts, const std::vector<hand_part>& hand,
                  std::string_view what) {
  ASSERT_EQ(parts.size(), hand.size()) << what;
  for (std::size_t i = 0; i < hand.size(); ++i) {
    EXPECT_EQ(parts[i].name, hand[i].name) << what << " part " << i;
    EXPECT_EQ(parts[i].length_disk_offset, hand[i].length_disk) << what << " part " << i;
    EXPECT_EQ(parts[i].length_width, hand[i].width) << what << " part " << i;
    EXPECT_EQ(parts[i].unit, 1u) << what << " part " << i;
    EXPECT_EQ(parts[i].pointer_mem64_offset, hand[i].p64) << what << " part " << i;
    EXPECT_EQ(parts[i].pointer_mem32_offset, hand[i].p32) << what << " part " << i;
  }
}

constexpr member_kind i16 = member_kind::i16;
constexpr member_kind pointer = member_kind::pointer;

// The variable-length objects: disk offsets are the 32-bit structure's; a
// pointer row is the 32-bit 4-byte slot with the 64-bit pointer's offset.
TEST(GeneralVarLayoutRows, MatchMeasuredLayouts) {
  expect_rows(L::environment_variable,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mNameLength", 32, 4, u32, 32, 32},
               {"mDataLength", 36, 4, u32, 36, 36},
               {"mName", 40, 4, pointer, 40, 40},
               {"mData", 44, 4, pointer, 48, 44}},
              "types 6-9");
  expect_parts(L::environment_variable_parts, {{"mName", 32, 4, 40, 40}, {"mData", 36, 4, 48, 44}}, "types 6-9");
  expect_rows(L::app_text,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mSource", 32, 4, u32, 32, 32},
               {"mReserved", 36, 4, u32, 36, 36},
               {"mTextLength", 40, 4, u32, 40, 40},
               {"mText", 44, 4, pointer, 48, 44}},
              "type 65");
  expect_parts(L::app_text_parts, {{"mText", 40, 4, 48, 44}}, "type 65");
  expect_rows(L::system_variable,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mType", 32, 4, u32, 32, 32},
               {"mRepresentation", 36, 4, u32, 36, 36},
               {"mReserved", 40, 8, bytes, 40, 40},
               {"mNameLength", 48, 4, u32, 48, 48},
               {"mDataLength", 52, 4, u32, 52, 52},
               {"mName", 56, 4, pointer, 56, 56},
               {"mData", 60, 4, pointer, 64, 60}},
              "type 72");
  expect_parts(L::system_variable_parts, {{"mName", 48, 4, 56, 56}, {"mData", 52, 4, 64, 60}}, "type 72");
  expect_rows(L::event_comment,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mCommentedEventType", 32, 4, u32, 32, 32},
               {"mTextLength", 36, 4, u32, 36, 36},
               {"mText", 40, 4, pointer, 40, 40}},
              "type 92");
  expect_parts(L::event_comment_parts, {{"mText", 36, 4, 40, 40}}, "type 92");
  expect_rows(L::wlan_frame,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mFlags", 34, 2, u16, 34, 34},
               {"mDir", 36, 1, u8, 36, 36},
               {"mRadioChannel", 37, 1, u8, 37, 37},
               {"mSignalStrength", 38, 2, i16, 38, 38},
               {"mSignalQuality", 40, 2, u16, 40, 40},
               {"mFrameLength", 42, 2, u16, 42, 42},
               {"mFrameData", 44, 4, pointer, 48, 44}},
              "type 93");
  expect_parts(L::wlan_frame_parts, {{"mFrameData", 42, 2, 48, 44}}, "type 93");
  expect_rows(L::global_marker,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mCommentedEventType", 32, 4, u32, 32, 32},
               {"mForegroundColor", 36, 4, u32, 36, 36},
               {"mBackgroundColor", 40, 4, u32, 40, 40},
               {"mIsRelocatable", 44, 1, u8, 44, 44},
               {"mGroupNameLength", 48, 4, u32, 48, 48},
               {"mMarkerNameLength", 52, 4, u32, 52, 52},
               {"mDescriptionLength", 56, 4, u32, 56, 56},
               {"mGroupName", 60, 4, pointer, 64, 60},
               {"mMarkerName", 64, 4, pointer, 72, 64},
               {"mDescription", 68, 4, pointer, 80, 68}},
              "type 96");
  expect_parts(L::global_marker_parts,
               {{"mGroupName", 48, 4, 64, 60}, {"mMarkerName", 52, 4, 72, 64}, {"mDescription", 56, 4, 80, 68}},
               "type 96");
  expect_rows(L::afdx_frame,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mSourceAddress", 32, 6, bytes, 32, 32},
               {"mChannel", 38, 2, u16, 38, 38},
               {"mDestinationAddress", 40, 6, bytes, 40, 40},
               {"mDir", 46, 2, u16, 46, 46},
               {"mType", 48, 2, u16, 48, 48},
               {"mTPID", 50, 2, u16, 50, 50},
               {"mTCI", 52, 2, u16, 52, 52},
               {"mEthChannel", 54, 1, u8, 54, 54},
               {"mAfdxFlags", 56, 2, u16, 56, 56},
               {"mBAGusec", 60, 4, u32, 60, 60},
               {"mPayLoadLength", 64, 2, u16, 64, 64},
               {"mPayLoad", 68, 4, pointer, 72, 68}},
              "type 97");
  expect_parts(L::afdx_frame_parts, {{"mPayLoad", 64, 2, 72, 68}}, "type 97");
  expect_rows(L::trigger_condition,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mState", 32, 4, u32, 32, 32},
               {"mTriggerBlockNameLength", 36, 4, u32, 36, 36},
               {"mTriggerConditionLength", 40, 4, u32, 40, 40},
               {"mTriggerBlockName", 44, 4, pointer, 48, 44},
               {"mTriggerCondition", 48, 4, pointer, 56, 48}},
              "type 128");
  expect_parts(L::trigger_condition_parts,
               {{"mTriggerBlockName", 36, 4, 48, 44}, {"mTriggerCondition", 40, 4, 56, 48}}, "type 128");
}

// Types 139 and 140 (CAN_and_General §3.39, §3.40): the static part at 32
// as the fixed part on disk (136 / 144 bytes), each bit timing block one
// 16-byte row, the data pointer past the fixed part at the same offset in
// every structure; the block's own rows two u64.
TEST(GeneralVarLayoutRows, CanXlMatchesMeasuredLayout) {
  expect_rows(L::can_xl_bit_timing_data,
              {{"mBitTimingConfiguration", 0, 8, u64, 0, 0}, {"mHardwareChannelSettings", 8, 8, u64, 8, 8}},
              "bit timing");
  expect_rows(L::can_xl_channel_frame,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 1, u8, 32, 32},
               {"mTxCount", 33, 1, u8, 33, 33},
               {"mDir", 34, 1, u8, 34, 34},
               {"mFrameLength", 36, 4, u32, 36, 36},
               {"mBitCount", 40, 2, u16, 40, 40},
               {"mID", 44, 4, u32, 44, 44},
               {"mSDT", 48, 1, u8, 48, 48},
               {"mDLC", 50, 2, u16, 50, 50},
               {"mDataLength", 52, 2, u16, 52, 52},
               {"mSBC", 54, 2, u16, 54, 54},
               {"mPCRC", 56, 2, u16, 56, 56},
               {"mVCID", 58, 1, u8, 58, 58},
               {"mAF", 60, 4, u32, 60, 60},
               {"mStuffCount", 64, 1, u8, 64, 64},
               {"mFCRC", 68, 4, u32, 68, 68},
               {"mTimeOffsetBrsNs", 72, 4, u32, 72, 72},
               {"mTimeOffsetCrcDelNs", 76, 4, u32, 76, 76},
               {"mFlags", 80, 4, u32, 80, 80},
               {"mReserved", 84, 4, u32, 84, 84},
               {"mArbitrationData", 88, 16, bytes, 88, 88},
               {"mFDPhaseData", 104, 16, bytes, 104, 104},
               {"mXLPhaseData", 120, 16, bytes, 120, 120},
               {"mData", 136, 4, pointer, 136, 136}},
              "type 139");
  expect_parts(L::can_xl_channel_frame_parts, {{"mData", 52, 2, 136, 136}}, "type 139");
  expect_rows(L::can_xl_channel_error_frame,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 1, u8, 32, 32},
               {"mValidityFlags", 36, 4, u32, 36, 36},
               {"mErrorCode", 40, 2, u16, 40, 40},
               {"mErrorPosition", 42, 2, u16, 42, 42},
               {"mMessageFlags", 44, 4, u32, 44, 44},
               {"mFrameLength", 48, 4, u32, 48, 48},
               {"mID", 52, 4, u32, 52, 52},
               {"mADS", 56, 1, u8, 56, 56},
               {"mSDT", 57, 1, u8, 57, 57},
               {"mDLC", 58, 2, u16, 58, 58},
               {"mDataLength", 60, 2, u16, 60, 60},
               {"mSBC", 62, 2, u16, 62, 62},
               {"mPCRC", 64, 2, u16, 64, 64},
               {"mVCID", 66, 1, u8, 66, 66},
               {"mAF", 68, 4, u32, 68, 68},
               {"mFCRC", 72, 4, u32, 72, 72},
               {"mFCP", 76, 1, u8, 76, 76},
               {"mDAS", 77, 1, u8, 77, 77},
               {"mTimeOffsetArb2DataNs", 80, 4, u32, 80, 80},
               {"mTimeOffsetData2ArbNs", 84, 4, u32, 84, 84},
               {"mReserved", 88, 4, u32, 88, 88},
               {"mArbitrationData", 96, 16, bytes, 96, 96},
               {"mFDPhaseData", 112, 16, bytes, 112, 112},
               {"mXLPhaseData", 128, 16, bytes, 128, 128},
               {"mData", 144, 4, pointer, 144, 144}},
              "type 140");
  expect_parts(L::can_xl_channel_error_frame_parts, {{"mData", 60, 2, 144, 144}}, "type 140");
}

// Type 118: the 32-bit structure up to its first pointer (60 bytes) on disk;
// its lengths count wide characters, and the part rows' unit is still 1.
TEST(GeneralVarLayoutRows, TestStructureMatchesMeasuredLayout) {
  expect_rows(L::test_structure,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mExecutingObjectIdentity", 32, 4, u32, 32, 32},
               {"mType", 36, 2, u16, 36, 36},
               {"mUniqueNo", 40, 4, u32, 40, 40},
               {"mAction", 44, 2, u16, 44, 44},
               {"mResult", 46, 2, u16, 46, 46},
               {"mExecutingObjectNameLength", 48, 4, u32, 48, 48},
               {"mNameLength", 52, 4, u32, 52, 52},
               {"mTextLength", 56, 4, u32, 56, 56},
               {"mExecutingObjectName", 60, 4, pointer, 64, 60},
               {"mName", 64, 4, pointer, 72, 64},
               {"mText", 68, 4, pointer, 80, 68}},
              "type 118");
  expect_parts(L::test_structure_parts,
               {{"mExecutingObjectName", 48, 4, 64, 60}, {"mName", 52, 4, 72, 64}, {"mText", 56, 4, 80, 68}},
               "type 118");
}

}  // namespace
