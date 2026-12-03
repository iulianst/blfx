// Layout rows of the CAN_and_General document's objects (internal; included
// by the codecs only). One row per member of the measured C structure, in
// declaration order, named as the document names it: disk offset, size,
// kind, 64-bit offset, 32-bit Windows offset (docs/format-notes.md §11,
// §12.1). For the fixed-size objects here the disk form is the 64-bit
// structure, and the 32-bit structure has the same offsets (no pointers).
// Bytes no row covers are alignment gaps or tail padding: a gap between two
// present members is written as zero, while tail padding and anything after
// the last present member are the object's trailing bytes, kept
// (format-notes §11).
//
// Each table is written from the measured layouts. The shared fixed-size
// codec (codec_fixed.hpp) checks the rows against the structs' members at
// compile time (widths, order, no overlap, inside the structure, equal 64-
// and 32-bit offsets); the tests
// check the codecs against byte images written by hand, and the rows' names
// and offsets against a hand table, independently of these rows.
#ifndef BLFX_SRC_TYPES_LAYOUTS_CAN_GENERAL_INC
#define BLFX_SRC_TYPES_LAYOUTS_CAN_GENERAL_INC

#include "../layout.hpp"

namespace blfx::detail::layouts {

using mk = member_kind;

// The CAN FD extended bit timing block (CAN_and_General §3.4, the text after
// the member table), nested in type 129 at 36 and in the CAN FD 64 objects.
// Offsets relative to the block.
inline constexpr member_row can_fd_ext_frame_data[] = {
    {"mBTRExtArb", 0, 4, mk::u32, 0, 0},
    {"mBTRExtData", 4, 4, mk::u32, 4, 4},
};

// Type 1, VBLCANMessage (CAN_and_General §3.2.1): 48 bytes.
inline constexpr member_row can_message[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mFlags", 34, 1, mk::u8, 34, 34},
    {"mDLC", 35, 1, mk::u8, 35, 35},
    {"mID", 36, 4, mk::u32, 36, 36},
    {"mData", 40, 8, mk::bytes, 40, 40},
};

// Type 2, VBLCANErrorFrame (CAN_and_General §3.5): 40 bytes, 36..39 tail
// padding.
inline constexpr member_row can_error_frame[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mLength", 34, 2, mk::u16, 34, 34},
};

// Type 3, VBLCANOverloadFrame (CAN_and_General §3.8): 40 bytes, 36..39 tail
// padding.
inline constexpr member_row can_overload_frame[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mDummy", 34, 2, mk::u16, 34, 34},
};

// Type 4, VBLCANDriverStatistic (CAN_and_General §3.9): 64 bytes, 60..63
// tail padding.
inline constexpr member_row can_driver_statistic[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mBusLoad", 34, 2, mk::u16, 34, 34},
    {"mStandardDataFrames", 36, 4, mk::u32, 36, 36},
    {"mExtendedDataFrames", 40, 4, mk::u32, 40, 40},
    {"mStandardRemoteFrames", 44, 4, mk::u32, 44, 44},
    {"mExtendedRemoteFrames", 48, 4, mk::u32, 48, 48},
    {"mErrorFrames", 52, 4, mk::u32, 52, 52},
    {"mOverloadFrames", 56, 4, mk::u32, 56, 56},
};

// Type 5, VBLAppTrigger (CAN_and_General §3.20): 56 bytes. The two trigger
// times are 8 bytes wide as measured, not the 4 bytes the document prints
// (format-notes §12.1).
inline constexpr member_row app_trigger[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mPreTriggerTime", 32, 8, mk::u64, 32, 32},
    {"mPostTriggerTime", 40, 8, mk::u64, 40, 40},
    {"mChannel", 48, 2, mk::u16, 48, 48},
    {"mFlags", 50, 2, mk::u16, 50, 50},
    {"mAppSecific2", 52, 4, mk::u32, 52, 52},
};

// Type 31, VBLCANDriverError (CAN_and_General §3.10): 40 bytes.
inline constexpr member_row can_driver_error[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mTXErrors", 34, 1, mk::u8, 34, 34},
    {"mRXErrors", 35, 1, mk::u8, 35, 35},
    {"mErrorCode", 36, 4, mk::u32, 36, 36},
};

// Type 44, VBLCANDriverHwSync (CAN_and_General §3.12): 40 bytes, 36..39 tail
// padding.
inline constexpr member_row can_driver_hw_sync[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mFlags", 34, 1, mk::u8, 34, 34},
    {"mDummy", 35, 1, mk::u8, 35, 35},
};

// Type 73, VBLCANErrorFrameExt (CAN_and_General §3.6): 64 bytes.
inline constexpr member_row can_error_frame_ext[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mLength", 34, 2, mk::u16, 34, 34},
    {"mFlags", 36, 4, mk::u32, 36, 36},
    {"mECC", 40, 1, mk::u8, 40, 40},
    {"mPosition", 41, 1, mk::u8, 41, 41},
    {"mDLC", 42, 1, mk::u8, 42, 42},
    {"mReserved1", 43, 1, mk::u8, 43, 43},
    {"mFrameLengthInNS", 44, 4, mk::u32, 44, 44},
    {"mID", 48, 4, mk::u32, 48, 48},
    {"mFlagsExt", 52, 2, mk::u16, 52, 52},
    {"mReserved2", 54, 2, mk::u16, 54, 54},
    {"mData", 56, 8, mk::bytes, 56, 56},
};

// Type 74, VBLCANDriverErrorExt (CAN_and_General §3.11): 64 bytes.
inline constexpr member_row can_driver_error_ext[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mTXErrors", 34, 1, mk::u8, 34, 34},
    {"mRXErrors", 35, 1, mk::u8, 35, 35},
    {"mErrorCode", 36, 4, mk::u32, 36, 36},
    {"mFlags", 40, 4, mk::u32, 40, 40},
    {"mState", 44, 1, mk::u8, 44, 44},
    {"mReserved1", 45, 1, mk::u8, 45, 45},
    {"mReserved2", 46, 2, mk::u16, 46, 46},
    {"mReserved3", 48, 16, mk::bytes, 48, 48},  // four u32
};

// Type 86, VBLCANMessage2 (CAN_and_General §3.3): 56 bytes.
inline constexpr member_row can_message2[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mFlags", 34, 1, mk::u8, 34, 34},
    {"mDLC", 35, 1, mk::u8, 35, 35},
    {"mID", 36, 4, mk::u32, 36, 36},
    {"mData", 40, 8, mk::bytes, 40, 40},
    {"mFrameLength", 48, 4, mk::u32, 48, 48},
    {"mBitCount", 52, 1, mk::u8, 52, 52},
    {"mReserved1", 53, 1, mk::u8, 53, 53},
    {"mReserved2", 54, 2, mk::u16, 54, 54},
};

// Type 129, VBLCANSettingsChanged (CAN_and_General §3.13): 48 bytes; 35 is an
// alignment gap, 44..47 tail padding.
inline constexpr member_row can_settings_changed[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mChangeType", 34, 1, mk::u8, 34, 34},
    {"mBitTimings", 36, 8, mk::bytes, 36, 36},  // can_fd_ext_frame_data
};

// ---------------------------------------------------------------------------
// The fixed-size general, AFDX and A429 objects (docs/format-notes.md
// §12.1). Unlisted members are named reserved_<offset>.

// Type 46, VBLGPSEvent (CAN_and_General §3.16): 80 bytes, no gap.
inline constexpr member_row gps_event[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mFlags", 32, 4, mk::u32, 32, 32},
    {"mChannel", 36, 2, mk::u16, 36, 36},
    {"mReserved", 38, 2, mk::u16, 38, 38},
    {"mLatitude", 40, 8, mk::f64, 40, 40},
    {"mLongitude", 48, 8, mk::f64, 48, 48},
    {"mAltitude", 56, 8, mk::f64, 56, 56},
    {"mSpeed", 64, 8, mk::f64, 64, 64},
    {"mCourse", 72, 8, mk::f64, 72, 72},
};

// Type 94, VBLWlanStatistic (CAN_and_General §3.18): 64 bytes, 60..63 tail
// padding.
inline constexpr member_row wlan_statistic[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mFlags", 34, 2, mk::u16, 34, 34},
    {"mRxPacketCount", 36, 4, mk::u32, 36, 36},
    {"mRxByteCount", 40, 4, mk::u32, 40, 40},
    {"mTxPacketCount", 44, 4, mk::u32, 44, 44},
    {"mTxByteCount", 48, 4, mk::u32, 48, 48},
    {"mCollisionCount", 52, 4, mk::u32, 52, 52},
    {"mErrorCount", 56, 4, mk::u32, 56, 56},
};

// Type 98, VBLAfdxStatistic (CAN_and_General §3.25): 88 bytes, no gap.
inline constexpr member_row afdx_statistic[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mFlags", 34, 2, mk::u16, 34, 34},
    {"mRxPacketCount", 36, 4, mk::u32, 36, 36},
    {"mRxByteCount", 40, 4, mk::u32, 40, 40},
    {"mTxPacketCount", 44, 4, mk::u32, 44, 44},
    {"mTxByteCount", 48, 4, mk::u32, 48, 48},
    {"mCollisionCount", 52, 4, mk::u32, 52, 52},
    {"mErrorCount", 56, 4, mk::u32, 56, 56},
    {"mStatDroppedRedundantPacketCount", 60, 4, mk::u32, 60, 60},
    {"mStatDroppedRedundantErrorCount", 64, 4, mk::u32, 64, 64},
    {"mStatDroppedIntegrityErrorCount", 68, 4, mk::u32, 68, 68},
    {"mStatAvrgPeriodMsec", 72, 4, mk::u32, 72, 72},
    {"mStatAvrgJitterMysec", 76, 4, mk::u32, 76, 76},
    {"mVLId", 80, 4, mk::u32, 80, 80},
    {"mStatDuration", 84, 4, mk::u32, 84, 84},
};

// VBLAfdxLineStatus (CAN_and_General §3.27), nested twice in type 106: 16
// bytes, 10..11 an alignment gap. Offsets relative to the structure.
inline constexpr member_row afdx_line_status[] = {
    {"mFlags", 0, 2, mk::u16, 0, 0},
    {"mLinkStatus", 2, 1, mk::u8, 2, 2},
    {"mEthernetPhy", 3, 1, mk::u8, 3, 3},
    {"mDuplex", 4, 1, mk::u8, 4, 4},
    {"mMdi", 5, 1, mk::u8, 5, 5},
    {"mConnector", 6, 1, mk::u8, 6, 6},
    {"mClockMode", 7, 1, mk::u8, 7, 7},
    {"mPairs", 8, 1, mk::u8, 8, 8},
    {"mReserved", 9, 1, mk::u8, 9, 9},
    {"mBitrate", 12, 4, mk::u32, 12, 12},
};

// Type 106, VBLAfdxStatus (CAN_and_General §3.28): 72 bytes; 34..35 an
// alignment gap, 68..71 tail padding.
inline constexpr member_row afdx_status[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mStatusA", 36, 16, mk::bytes, 36, 36},  // afdx_line_status
    {"mStatusB", 52, 16, mk::bytes, 52, 52},  // afdx_line_status
};

// Type 107, VBLAfdxBusStatistic (CAN_and_General §3.26): 96 bytes, 90..95
// tail padding.
inline constexpr member_row afdx_bus_statistic[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mFlags", 34, 2, mk::u16, 34, 34},
    {"mStatDuration", 36, 4, mk::u32, 36, 36},
    {"mStatRxPacketCountHW", 40, 4, mk::u32, 40, 40},
    {"mStatTxPacketCountHW", 44, 4, mk::u32, 44, 44},
    {"mStatRxErrorCountHW", 48, 4, mk::u32, 48, 48},
    {"mStatTxErrorCountHW", 52, 4, mk::u32, 52, 52},
    {"mStatRxBytesHW", 56, 4, mk::u32, 56, 56},
    {"mStatTxBytesHW", 60, 4, mk::u32, 60, 60},
    {"mStatRxPacketCount", 64, 4, mk::u32, 64, 64},
    {"mStatTxPacketCount", 68, 4, mk::u32, 68, 68},
    {"mStatDroppedPacketCount", 72, 4, mk::u32, 72, 72},
    {"mStatInvalidPacketCount", 76, 4, mk::u32, 76, 76},
    {"mStatLostPacketCount", 80, 4, mk::u32, 80, 80},
    {"mLine", 84, 1, mk::u8, 84, 84},
    {"mLinkStatus", 85, 1, mk::u8, 85, 85},
    {"mLinkSpeed", 86, 2, mk::u16, 86, 86},
    {"mLinkLost", 88, 2, mk::u16, 88, 88},
};

// Type 109, VBLAfdxErrorEvent (CAN_and_General §3.29): 1064 bytes, no gap.
inline constexpr member_row afdx_error_event[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mErrorLevel", 34, 2, mk::u16, 34, 34},
    {"mSourceIdentifier", 36, 4, mk::u32, 36, 36},
    {"mErrorText", 40, 512, mk::bytes, 40, 40},         // char[512]
    {"mErrorAttributes", 552, 512, mk::bytes, 552, 552},  // char[512]
};

// Type 110, VBLA429ErrorEvent (CAN_and_General §3.31): 1072 bytes,
// 1068..1071 tail padding.
inline constexpr member_row a429_error_event[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mErrorType", 34, 2, mk::u16, 34, 34},
    {"mSourceIdentifier", 36, 4, mk::u32, 36, 36},
    {"mErrReason", 40, 4, mk::u32, 40, 40},
    {"mErrorText", 44, 512, mk::bytes, 44, 44},         // char[512]
    {"mErrorAttributes", 556, 512, mk::bytes, 556, 556},  // char[512]
};

// Type 111, VBLA429Status (CAN_and_General §3.32): 56 bytes; 35 and 38..39
// alignment gaps.
inline constexpr member_row a429_status[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mDir", 34, 1, mk::u8, 34, 34},
    {"mParity", 36, 2, mk::u16, 36, 36},
    {"mMinGap", 40, 4, mk::u32, 40, 40},
    {"mBitrate", 44, 4, mk::u32, 44, 44},
    {"mMinBitrate", 48, 4, mk::u32, 48, 48},
    {"mMaxBitrate", 52, 4, mk::u32, 52, 52},
};

// Type 112, VBLA429BusStatistic (CAN_and_General §3.33): 584 bytes; 35 an
// alignment gap.
inline constexpr member_row a429_bus_statistic[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mDir", 34, 1, mk::u8, 34, 34},
    {"mBusload", 36, 4, mk::u32, 36, 36},
    {"mDataTotal", 40, 4, mk::u32, 40, 40},
    {"mErrorTotal", 44, 4, mk::u32, 44, 44},
    {"mBitrate", 48, 4, mk::u32, 48, 48},
    {"mParityErrors", 52, 2, mk::u16, 52, 52},
    {"mBitrateErrors", 54, 2, mk::u16, 54, 54},
    {"mGapErrors", 56, 2, mk::u16, 56, 56},
    {"mLineErrors", 58, 2, mk::u16, 58, 58},
    {"mFormatErrors", 60, 2, mk::u16, 60, 60},
    {"mDutyFactorErrors", 62, 2, mk::u16, 62, 62},
    {"mWordLenErrors", 64, 2, mk::u16, 64, 64},
    {"mCodingErrors", 66, 2, mk::u16, 66, 66},
    {"mIdleErrors", 68, 2, mk::u16, 68, 68},
    {"mLevelErrors", 70, 2, mk::u16, 70, 70},
    {"mLabelCount", 72, 512, mk::bytes, 72, 72},  // 256 u16
};

// Type 113, VBLA429Message (CAN_and_General §3.30): 88 bytes, measured
// against the document's table (format-notes §12.1): an unlisted byte at 39,
// the error reason signed, the frame gap 8 bytes wide at 56; 50..55 and
// 70..71 alignment gaps, 84..87 tail padding.
inline constexpr member_row a429_message[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mA429Data", 32, 4, mk::bytes, 32, 32},
    {"mChannel", 36, 2, mk::u16, 36, 36},
    {"mDir", 38, 1, mk::u8, 38, 38},
    {"reserved_39", 39, 1, mk::reserved, 39, 39},
    {"mBitrate", 40, 4, mk::u32, 40, 40},
    {"mErrReason", 44, 4, mk::i32, 44, 44},
    {"mErrPosition", 48, 2, mk::u16, 48, 48},
    {"mFrameGap", 56, 8, mk::u64, 56, 56},
    {"mFrameLength", 64, 4, mk::u32, 64, 64},
    {"mMsgCtrl", 68, 2, mk::u16, 68, 68},
    {"mCycleTime", 72, 4, mk::u32, 72, 72},
    {"mError", 76, 4, mk::u32, 76, 76},
    {"mBitLenOfLastBit", 80, 4, mk::u32, 80, 80},
};

// Type 125, VBLDataLostBegin (CAN_and_General §3.35): 40 bytes, 36..39 tail
// padding.
inline constexpr member_row data_lost_begin[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mQueueIdentifier", 32, 4, mk::u32, 32, 32},
};

// Type 126, VBLDataLostEnd (CAN_and_General §3.36): 56 bytes; the first lost
// object's time stamp is 8 bytes wide at 40, not the 4 bytes the document
// prints (format-notes §12.1); 36..39 an alignment gap, 52..55 tail padding.
inline constexpr member_row data_lost_end[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mQueueIdentifier", 32, 4, mk::u32, 32, 32},
    {"mFirstObjectLostTimeStamp", 40, 8, mk::u64, 40, 40},
    {"mNumberOfLostEvents", 48, 4, mk::u32, 48, 48},
};

// Type 127, VBLWaterMarkEvent (CAN_and_General §3.37): 40 bytes, 36..39 tail
// padding.
inline constexpr member_row water_mark_event[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mQueueState", 32, 4, mk::u32, 32, 32},
};

}  // namespace blfx::detail::layouts

#endif
