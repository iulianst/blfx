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
// times are 8 bytes wide as measured and as the 2026 edition prints them;
// the 2021 edition printed 4 bytes (format-notes §12.1).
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
// The CAN FD 64 objects (docs/format-notes.md §13). The rows are the measured
// C structure (the same on 64-bit targets and 32-bit Windows: no pointers):
// the header, the members of the fixed part, then the 64-byte data array and
// the extension block as the structure holds them. On disk the fixed part
// is the same; the data is only as long as the valid data bytes say, and the
// extension block lies where the extension data offset points, measured
// from the object's start (format-notes §13), so the codec uses the last two
// rows only for the full form it writes.

// Type 101, VBLCANFDMessage64 (CAN_and_General §3.4): fixed part 72 bytes,
// structure 144 bytes, no gap.
inline constexpr member_row can_fd_message64[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 1, mk::u8, 32, 32},
    {"mDLC", 33, 1, mk::u8, 33, 33},
    {"mValidDataBytes", 34, 1, mk::u8, 34, 34},
    {"mTxCount", 35, 1, mk::u8, 35, 35},
    {"mID", 36, 4, mk::u32, 36, 36},
    {"mFrameLength", 40, 4, mk::u32, 40, 40},
    {"mFlags", 44, 4, mk::u32, 44, 44},
    {"mBtrCfgArb", 48, 4, mk::u32, 48, 48},
    {"mBtrCfgData", 52, 4, mk::u32, 52, 52},
    {"mTimeOffsetBrsNs", 56, 4, mk::u32, 56, 56},
    {"mTimeOffsetCRCDelNs", 60, 4, mk::u32, 60, 60},
    {"mBitCount", 64, 2, mk::u16, 64, 64},
    {"mDir", 66, 1, mk::u8, 66, 66},
    {"mExtDataOffset", 67, 1, mk::u8, 67, 67},
    {"mCRC", 68, 4, mk::u32, 68, 68},
    {"mData", 72, 64, mk::bytes, 72, 72},
    {"mExtFrameData", 136, 8, mk::bytes, 136, 136},  // can_fd_ext_frame_data
};
inline constexpr std::uint32_t can_fd_message64_size = 144;

// Type 104, VBLCANFDErrorFrame64 (CAN_and_General §3.7): fixed part 76 bytes,
// structure 152 bytes, no gap, 148..151 tail padding. mFlags is 2 bytes
// wide here (the low 16 bits of type 73's flags, §3.6).
inline constexpr member_row can_fd_error_frame64[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 1, mk::u8, 32, 32},
    {"mDLC", 33, 1, mk::u8, 33, 33},
    {"mValidDataBytes", 34, 1, mk::u8, 34, 34},
    {"mECC", 35, 1, mk::u8, 35, 35},
    {"mFlags", 36, 2, mk::u16, 36, 36},
    {"mErrorCodeExt", 38, 2, mk::u16, 38, 38},
    {"mExtFlags", 40, 2, mk::u16, 40, 40},
    {"mExtDataOffset", 42, 1, mk::u8, 42, 42},
    {"reserved1", 43, 1, mk::u8, 43, 43},
    {"mID", 44, 4, mk::u32, 44, 44},
    {"mFrameLength", 48, 4, mk::u32, 48, 48},
    {"mBtrCfgArb", 52, 4, mk::u32, 52, 52},
    {"mBtrCfgData", 56, 4, mk::u32, 56, 56},
    {"mTimeOffsetBrsNs", 60, 4, mk::u32, 60, 60},
    {"mTimeOffsetCRCDelNs", 64, 4, mk::u32, 64, 64},
    {"mCRC", 68, 4, mk::u32, 68, 68},
    {"mErrorPosition", 72, 2, mk::u16, 72, 72},
    {"mReserved2", 74, 2, mk::u16, 74, 74},
    {"mData", 76, 64, mk::bytes, 76, 76},
    {"mExtFrameData", 140, 8, mk::bytes, 140, 140},  // can_fd_ext_frame_data
};
inline constexpr std::uint32_t can_fd_error_frame64_size = 152;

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
// object's time stamp is 8 bytes wide at 40, as the 2026 edition prints it;
// the 2021 edition printed 4 bytes (format-notes §12.1); 36..39 an alignment
// gap, 52..55 tail padding.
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

// ---------------------------------------------------------------------------
// The variable-length general objects (docs/format-notes.md §11, §12.1). The
// disk offset of each row is the 32-bit Windows structure's: the fixed part
// on disk is that structure (types 6 to 9, 65, 72, 92, 93, 96, 97), or its
// prefix up to the first pointer member (types 128, 139, 140). A pointer row is the
// 4-byte slot of the 32-bit structure (zero on disk, or past the fixed
// part); its 64-bit offset is the 8-byte pointer's. Each type's parts table
// pairs a part with its length member and its pointer slots, in the order
// the parts follow the fixed part.

// Types 6 to 9, VBLEnvironmentVariable (CAN_and_General §3.14): fixed part
// 48 bytes, 40..47 the two pointer slots.
inline constexpr member_row environment_variable[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mNameLength", 32, 4, mk::u32, 32, 32},
    {"mDataLength", 36, 4, mk::u32, 36, 36},
    {"mName", 40, 4, mk::pointer, 40, 40},
    {"mData", 44, 4, mk::pointer, 48, 44},
};
inline constexpr variable_part_row environment_variable_parts[] = {
    {"mName", 32, 4, 1, 40, 40},
    {"mData", 36, 4, 1, 48, 44},
};

// Type 65, VBLAppText (CAN_and_General §3.21): fixed part 48 bytes, 44..47
// the pointer slot.
inline constexpr member_row app_text[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mSource", 32, 4, mk::u32, 32, 32},
    {"mReserved", 36, 4, mk::u32, 36, 36},
    {"mTextLength", 40, 4, mk::u32, 40, 40},
    {"mText", 44, 4, mk::pointer, 48, 44},
};
inline constexpr variable_part_row app_text_parts[] = {
    {"mText", 40, 4, 1, 48, 44},
};

// Type 72, VBLSystemVariable (CAN_and_General §3.15): fixed part 64 bytes,
// 56..63 the two pointer slots.
inline constexpr member_row system_variable[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mType", 32, 4, mk::u32, 32, 32},
    {"mRepresentation", 36, 4, mk::u32, 36, 36},
    {"mReserved", 40, 8, mk::bytes, 40, 40},  // two u32
    {"mNameLength", 48, 4, mk::u32, 48, 48},
    {"mDataLength", 52, 4, mk::u32, 52, 52},
    {"mName", 56, 4, mk::pointer, 56, 56},
    {"mData", 60, 4, mk::pointer, 64, 60},
};
inline constexpr variable_part_row system_variable_parts[] = {
    {"mName", 48, 4, 1, 56, 56},
    {"mData", 52, 4, 1, 64, 60},
};

// Type 92, VBLEventComment (CAN_and_General §3.22): fixed part 48 bytes,
// 40..43 the pointer slot, 44..47 tail padding of the 32-bit structure.
inline constexpr member_row event_comment[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mCommentedEventType", 32, 4, mk::u32, 32, 32},
    {"mTextLength", 36, 4, mk::u32, 36, 36},
    {"mText", 40, 4, mk::pointer, 40, 40},
};
inline constexpr variable_part_row event_comment_parts[] = {
    {"mText", 36, 4, 1, 40, 40},
};

// Type 93, VBLWlanFrame (CAN_and_General §3.17): fixed part 48 bytes, 44..47
// the pointer slot; the frame length is 2 bytes wide.
inline constexpr member_row wlan_frame[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mFlags", 34, 2, mk::u16, 34, 34},
    {"mDir", 36, 1, mk::u8, 36, 36},
    {"mRadioChannel", 37, 1, mk::u8, 37, 37},
    {"mSignalStrength", 38, 2, mk::i16, 38, 38},
    {"mSignalQuality", 40, 2, mk::u16, 40, 40},
    {"mFrameLength", 42, 2, mk::u16, 42, 42},
    {"mFrameData", 44, 4, mk::pointer, 48, 44},
};
inline constexpr variable_part_row wlan_frame_parts[] = {
    {"mFrameData", 42, 2, 1, 48, 44},
};

// Type 96, VBLGlobalMarker (CAN_and_General §3.23): fixed part 72 bytes; 45..47
// an alignment gap, 60..71 the three pointer slots.
inline constexpr member_row global_marker[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mCommentedEventType", 32, 4, mk::u32, 32, 32},
    {"mForegroundColor", 36, 4, mk::u32, 36, 36},
    {"mBackgroundColor", 40, 4, mk::u32, 40, 40},
    {"mIsRelocatable", 44, 1, mk::u8, 44, 44},
    {"mGroupNameLength", 48, 4, mk::u32, 48, 48},
    {"mMarkerNameLength", 52, 4, mk::u32, 52, 52},
    {"mDescriptionLength", 56, 4, mk::u32, 56, 56},
    {"mGroupName", 60, 4, mk::pointer, 64, 60},
    {"mMarkerName", 64, 4, mk::pointer, 72, 64},
    {"mDescription", 68, 4, mk::pointer, 80, 68},
};
inline constexpr variable_part_row global_marker_parts[] = {
    {"mGroupName", 48, 4, 1, 64, 60},
    {"mMarkerName", 52, 4, 1, 72, 64},
    {"mDescription", 56, 4, 1, 80, 68},
};

// Type 97, VBLAfdxFrame (CAN_and_General §3.24): fixed part 72 bytes; 55 and
// 58..59 alignment gaps, 66..67 an alignment gap, 68..71 the pointer slot;
// the payload length is 2 bytes wide.
inline constexpr member_row afdx_frame[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mSourceAddress", 32, 6, mk::bytes, 32, 32},
    {"mChannel", 38, 2, mk::u16, 38, 38},
    {"mDestinationAddress", 40, 6, mk::bytes, 40, 40},
    {"mDir", 46, 2, mk::u16, 46, 46},
    {"mType", 48, 2, mk::u16, 48, 48},
    {"mTPID", 50, 2, mk::u16, 50, 50},
    {"mTCI", 52, 2, mk::u16, 52, 52},
    {"mEthChannel", 54, 1, mk::u8, 54, 54},
    {"mAfdxFlags", 56, 2, mk::u16, 56, 56},
    {"mBAGusec", 60, 4, mk::u32, 60, 60},
    {"mPayLoadLength", 64, 2, mk::u16, 64, 64},
    {"mPayLoad", 68, 4, mk::pointer, 72, 68},
};
inline constexpr variable_part_row afdx_frame_parts[] = {
    {"mPayLoad", 64, 2, 1, 72, 68},
};

// Type 128, VBLTriggerCondition (CAN_and_General §3.19): header version 3;
// the static part (state and the two lengths) at 32..43 is the whole fixed
// part on disk (44 bytes); the two pointers of the dynamic part lie past it.
inline constexpr member_row trigger_condition[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mState", 32, 4, mk::u32, 32, 32},
    {"mTriggerBlockNameLength", 36, 4, mk::u32, 36, 36},
    {"mTriggerConditionLength", 40, 4, mk::u32, 40, 40},
    {"mTriggerBlockName", 44, 4, mk::pointer, 48, 44},
    {"mTriggerCondition", 48, 4, mk::pointer, 56, 48},
};
inline constexpr variable_part_row trigger_condition_parts[] = {
    {"mTriggerBlockName", 36, 4, 1, 48, 44},
    {"mTriggerCondition", 40, 4, 1, 56, 48},
};

// The CAN XL bit timing block (CAN_and_General §3.39 and §3.40, struct
// VBLCANXLBitTimingData): 16 bytes, no gap; nested three times in the
// static part of types 139 and 140. Offsets relative to the block.
inline constexpr member_row can_xl_bit_timing_data[] = {
    {"mBitTimingConfiguration", 0, 8, mk::u64, 0, 0},
    {"mHardwareChannelSettings", 8, 8, mk::u64, 8, 8},
};

// Type 139, VBLCANXLChannelFrame (CAN_and_General §3.39, 2026 edition):
// header version 3; the static part (104 bytes) at 32..135 is the whole
// fixed part on disk (136 bytes); the data pointer of the dynamic part lies
// past it, at 136 in every structure (144 bytes on 64-bit targets, and on
// 32-bit Windows by natural alignment: a 4-byte pointer, then 4 bytes of
// tail padding). Alignment gaps: 35, 42..43, 49, 59, 65..67.
inline constexpr member_row can_xl_channel_frame[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 1, mk::u8, 32, 32},
    {"mTxCount", 33, 1, mk::u8, 33, 33},
    {"mDir", 34, 1, mk::u8, 34, 34},
    {"mFrameLength", 36, 4, mk::u32, 36, 36},
    {"mBitCount", 40, 2, mk::u16, 40, 40},
    {"mID", 44, 4, mk::u32, 44, 44},
    {"mSDT", 48, 1, mk::u8, 48, 48},
    {"mDLC", 50, 2, mk::u16, 50, 50},
    {"mDataLength", 52, 2, mk::u16, 52, 52},
    {"mSBC", 54, 2, mk::u16, 54, 54},
    {"mPCRC", 56, 2, mk::u16, 56, 56},
    {"mVCID", 58, 1, mk::u8, 58, 58},
    {"mAF", 60, 4, mk::u32, 60, 60},
    {"mStuffCount", 64, 1, mk::u8, 64, 64},
    {"mFCRC", 68, 4, mk::u32, 68, 68},
    {"mTimeOffsetBrsNs", 72, 4, mk::u32, 72, 72},
    {"mTimeOffsetCrcDelNs", 76, 4, mk::u32, 76, 76},
    {"mFlags", 80, 4, mk::u32, 80, 80},
    {"mReserved", 84, 4, mk::u32, 84, 84},
    {"mArbitrationData", 88, 16, mk::bytes, 88, 88},  // can_xl_bit_timing_data
    {"mFDPhaseData", 104, 16, mk::bytes, 104, 104},    // can_xl_bit_timing_data
    {"mXLPhaseData", 120, 16, mk::bytes, 120, 120},    // can_xl_bit_timing_data
    {"mData", 136, 4, mk::pointer, 136, 136},
};
inline constexpr variable_part_row can_xl_channel_frame_parts[] = {
    {"mData", 52, 2, 1, 136, 136},
};

// Type 140, VBLCANXLChannelErrorFrame (CAN_and_General §3.40, 2026
// edition): header version 3; the static part (112 bytes) at 32..143 is the
// whole fixed part on disk (144 bytes); the data pointer lies past it, at
// 144 in every structure (152 bytes; on 32-bit Windows by natural
// alignment). Alignment gaps: 33..35, 67, 78..79, 92..95.
inline constexpr member_row can_xl_channel_error_frame[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 1, mk::u8, 32, 32},
    {"mValidityFlags", 36, 4, mk::u32, 36, 36},
    {"mErrorCode", 40, 2, mk::u16, 40, 40},
    {"mErrorPosition", 42, 2, mk::u16, 42, 42},
    {"mMessageFlags", 44, 4, mk::u32, 44, 44},
    {"mFrameLength", 48, 4, mk::u32, 48, 48},
    {"mID", 52, 4, mk::u32, 52, 52},
    {"mADS", 56, 1, mk::u8, 56, 56},
    {"mSDT", 57, 1, mk::u8, 57, 57},
    {"mDLC", 58, 2, mk::u16, 58, 58},
    {"mDataLength", 60, 2, mk::u16, 60, 60},
    {"mSBC", 62, 2, mk::u16, 62, 62},
    {"mPCRC", 64, 2, mk::u16, 64, 64},
    {"mVCID", 66, 1, mk::u8, 66, 66},
    {"mAF", 68, 4, mk::u32, 68, 68},
    {"mFCRC", 72, 4, mk::u32, 72, 72},
    {"mFCP", 76, 1, mk::u8, 76, 76},
    {"mDAS", 77, 1, mk::u8, 77, 77},
    {"mTimeOffsetArb2DataNs", 80, 4, mk::u32, 80, 80},
    {"mTimeOffsetData2ArbNs", 84, 4, mk::u32, 84, 84},
    {"mReserved", 88, 4, mk::u32, 88, 88},
    {"mArbitrationData", 96, 16, mk::bytes, 96, 96},  // can_xl_bit_timing_data
    {"mFDPhaseData", 112, 16, mk::bytes, 112, 112},    // can_xl_bit_timing_data
    {"mXLPhaseData", 128, 16, mk::bytes, 128, 128},    // can_xl_bit_timing_data
    {"mData", 144, 4, mk::pointer, 144, 144},
};
inline constexpr variable_part_row can_xl_channel_error_frame_parts[] = {
    {"mData", 60, 2, 1, 144, 144},
};

// Type 118, VBLTestStructure (CAN_and_General §3.34): fixed part 60 bytes,
// the 32-bit structure up to its first pointer; 38..39 an alignment gap. The
// three lengths count wide characters, whose width the object's size
// decides (format-notes §14); the part rows' unit stays 1.
inline constexpr member_row test_structure[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mExecutingObjectIdentity", 32, 4, mk::u32, 32, 32},
    {"mType", 36, 2, mk::u16, 36, 36},
    {"mUniqueNo", 40, 4, mk::u32, 40, 40},
    {"mAction", 44, 2, mk::u16, 44, 44},
    {"mResult", 46, 2, mk::u16, 46, 46},
    {"mExecutingObjectNameLength", 48, 4, mk::u32, 48, 48},
    {"mNameLength", 52, 4, mk::u32, 52, 52},
    {"mTextLength", 56, 4, mk::u32, 56, 56},
    {"mExecutingObjectName", 60, 4, mk::pointer, 64, 60},
    {"mName", 64, 4, mk::pointer, 72, 64},
    {"mText", 68, 4, mk::pointer, 80, 68},
};
inline constexpr variable_part_row test_structure_parts[] = {
    {"mExecutingObjectName", 48, 4, 1, 64, 60},
    {"mName", 52, 4, 1, 72, 64},
    {"mText", 56, 4, 1, 80, 68},
};

// Type 138, VBLTunnelProtocolDecoderEvent (CAN_and_General §3.41, 2026
// edition): 56 bytes, 52..55 tail padding.
inline constexpr member_row tunnel_protocol_decoder_event[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mDecoderType", 32, 4, mk::u32, 32, 32},
    {"mEventType", 36, 4, mk::u32, 36, 36},
    {"mDeviceId", 40, 4, mk::u32, 40, 40},
    {"mStreamId", 44, 4, mk::u32, 44, 44},
    {"mInterfaceId", 48, 4, mk::u32, 48, 48},
};

// Type 108, VBLVideoSync (CAN_and_General §3.42, 2026 edition): 40 bytes, no
// gap.
inline constexpr member_row video_sync[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mFrameNumber", 32, 8, mk::u64, 32, 32},
};

}  // namespace blfx::detail::layouts

#endif
