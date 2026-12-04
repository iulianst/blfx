// Layout rows of the FlexRay document's objects (internal; included by the
// codecs only). One row per member of the measured C structure, in
// declaration order, named as the document names it: disk offset, size,
// kind, 64-bit offset, 32-bit Windows offset (docs/format-notes.md §11,
// §12.3). The seven structures hold no pointers, so each is its 64-bit
// structure on disk and the 32-bit structures have the same offsets. None of
// them has a member the document does not list. Bytes no row covers are
// alignment gaps or tail padding: a gap between two present members is
// written as zero, while tail padding and anything after the last present
// member are the object's trailing bytes, kept (format-notes §11).
//
// Each table is written from the measured layouts. The shared fixed-size
// codec (codec_fixed.hpp) checks the rows against the structs' members at
// compile time; the tests check the codecs against byte images written by
// hand, and the rows' names and offsets against a hand table, independently
// of these rows.
#ifndef BLFX_SRC_TYPES_LAYOUTS_FLEXRAY_INC
#define BLFX_SRC_TYPES_LAYOUTS_FLEXRAY_INC

#include "../layout.hpp"

namespace blfx::detail::layouts {

using mk = member_kind;

// Type 40, VBLFLEXRAYV6StartCycleEvent (FlexRay §3.5): 56 bytes, no gap.
inline constexpr member_row flexray_v6_start_cycle_event[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mDir", 34, 1, mk::u8, 34, 34},
    {"mLowTime", 35, 1, mk::u8, 35, 35},
    {"mFPGATick", 36, 4, mk::u32, 36, 36},
    {"mFPGATickOverflow", 40, 4, mk::u32, 40, 40},
    {"mClientIndex", 44, 4, mk::u32, 44, 44},
    {"mClusterTime", 48, 4, mk::u32, 48, 48},
    {"mDataBytes", 52, 2, mk::bytes, 52, 52},
    {"mReserved", 54, 2, mk::u16, 54, 54},
};

// Type 41, VBLFLEXRAYV6Message (FlexRay §3.6): 128 bytes, no gap.
inline constexpr member_row flexray_v6_message[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mDir", 34, 1, mk::u8, 34, 34},
    {"mLowTime", 35, 1, mk::u8, 35, 35},
    {"mFPGATick", 36, 4, mk::u32, 36, 36},
    {"mFPGATickOverflow", 40, 4, mk::u32, 40, 40},
    {"mClientIndex", 44, 4, mk::u32, 44, 44},
    {"mClusterTime", 48, 4, mk::u32, 48, 48},
    {"mFrameId", 52, 2, mk::u16, 52, 52},
    {"mHeaderCRC", 54, 2, mk::u16, 54, 54},
    {"mFrameState", 56, 2, mk::u16, 56, 56},
    {"mLength", 58, 1, mk::u8, 58, 58},
    {"mCycle", 59, 1, mk::u8, 59, 59},
    {"mHeaderBitMask", 60, 1, mk::u8, 60, 60},
    {"mReserved1", 61, 1, mk::u8, 61, 61},
    {"mReserved2", 62, 2, mk::u16, 62, 62},
    {"mDataBytes", 64, 64, mk::bytes, 64, 64},
};

// Type 50, VBLFLEXRAYVFrReceiveMsg (FlexRay §3.7): 336 bytes; 39 and 59
// alignment gaps, 330..335 tail padding. Direction and cycle are one byte
// wide here (two in type 66).
inline constexpr member_row flexray_vfr_receive_msg[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mVersion", 34, 2, mk::u16, 34, 34},
    {"mChannelMask", 36, 2, mk::u16, 36, 36},
    {"mDir", 38, 1, mk::u8, 38, 38},
    {"mClientIndex", 40, 4, mk::u32, 40, 40},
    {"mClusterNo", 44, 4, mk::u32, 44, 44},
    {"mFrameId", 48, 2, mk::u16, 48, 48},
    {"mHeaderCRC1", 50, 2, mk::u16, 50, 50},
    {"mHeaderCRC2", 52, 2, mk::u16, 52, 52},
    {"mByteCount", 54, 2, mk::u16, 54, 54},
    {"mDataCount", 56, 2, mk::u16, 56, 56},
    {"mCycle", 58, 1, mk::u8, 58, 58},
    {"mTag", 60, 4, mk::u32, 60, 60},
    {"mData", 64, 4, mk::u32, 64, 64},
    {"mFrameFlags", 68, 4, mk::u32, 68, 68},
    {"mAppParameter", 72, 4, mk::u32, 72, 72},
    {"mDataBytes", 76, 254, mk::bytes, 76, 76},
};

// Type 66, VBLFLEXRAYVFrReceiveMsgEx (FlexRay §3.8): 376 bytes; no
// interior gap, 370..375 tail padding.
inline constexpr member_row flexray_vfr_receive_msg_ex[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mVersion", 34, 2, mk::u16, 34, 34},
    {"mChannelMask", 36, 2, mk::u16, 36, 36},
    {"mDir", 38, 2, mk::u16, 38, 38},
    {"mClientIndex", 40, 4, mk::u32, 40, 40},
    {"mClusterNo", 44, 4, mk::u32, 44, 44},
    {"mFrameId", 48, 2, mk::u16, 48, 48},
    {"mHeaderCRC1", 50, 2, mk::u16, 50, 50},
    {"mHeaderCRC2", 52, 2, mk::u16, 52, 52},
    {"mByteCount", 54, 2, mk::u16, 54, 54},
    {"mDataCount", 56, 2, mk::u16, 56, 56},
    {"mCycle", 58, 2, mk::u16, 58, 58},
    {"mTag", 60, 4, mk::u32, 60, 60},
    {"mData", 64, 4, mk::u32, 64, 64},
    {"mFrameFlags", 68, 4, mk::u32, 68, 68},
    {"mAppParameter", 72, 4, mk::u32, 72, 72},
    {"mFrameCRC", 76, 4, mk::u32, 76, 76},
    {"mFrameLengthNS", 80, 4, mk::u32, 80, 80},
    {"mFrameId1", 84, 2, mk::u16, 84, 84},
    {"mPDUOffset", 86, 2, mk::u16, 86, 86},
    {"mBlfLogMask", 88, 2, mk::u16, 88, 88},
    {"mReservedW", 90, 2, mk::u16, 90, 90},
    {"mReserved", 92, 24, mk::bytes, 92, 92},  // six u32
    {"mDataBytes", 116, 254, mk::bytes, 116, 116},
};

// Type 49, VBLFLEXRAYVFrStartCycle (FlexRay §3.9): 96 bytes; 62..63 an
// alignment gap, 90..95 tail padding.
inline constexpr member_row flexray_vfr_start_cycle[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mVersion", 34, 2, mk::u16, 34, 34},
    {"mChannelMask", 36, 2, mk::u16, 36, 36},
    {"mDir", 38, 1, mk::u8, 38, 38},
    {"mCycle", 39, 1, mk::u8, 39, 39},
    {"mClientIndex", 40, 4, mk::u32, 40, 40},
    {"mClusterNo", 44, 4, mk::u32, 44, 44},
    {"mNmSize", 48, 2, mk::u16, 48, 48},
    {"mDataBytes", 50, 12, mk::bytes, 50, 50},
    {"mTag", 64, 4, mk::u32, 64, 64},
    {"mData", 68, 20, mk::bytes, 68, 68},  // five u32
    {"mReserved", 88, 2, mk::u16, 88, 88},
};

// Type 48, VBLFLEXRAYVFrStatus (FlexRay §3.10): 104 bytes; 39 an alignment
// gap, 100..103 tail padding. The document prints two rows, mReserved[0]
// (the symbol type) and mReserved[15]; the structure holds one array of
// sixteen u16, 32 bytes at 68 (format-notes §12.3).
inline constexpr member_row flexray_vfr_status[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mVersion", 34, 2, mk::u16, 34, 34},
    {"mChannelMask", 36, 2, mk::u16, 36, 36},
    {"mCycle", 38, 1, mk::u8, 38, 38},
    {"mClientIndex", 40, 4, mk::u32, 40, 40},
    {"mClusterNo", 44, 4, mk::u32, 44, 44},
    {"mWus", 48, 4, mk::u32, 48, 48},
    {"mCcSyncState", 52, 4, mk::u32, 52, 52},
    {"mTag", 56, 4, mk::u32, 56, 56},
    {"mData", 60, 8, mk::bytes, 60, 60},       // two u32
    {"mReserved", 68, 32, mk::bytes, 68, 68},  // sixteen u16
};

// Type 47, VBLFLEXRAYVFrError (FlexRay §3.11): 72 bytes; 39 an alignment
// gap, 70..71 tail padding.
inline constexpr member_row flexray_vfr_error[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mVersion", 34, 2, mk::u16, 34, 34},
    {"mChannelMask", 36, 2, mk::u16, 36, 36},
    {"mCycle", 38, 1, mk::u8, 38, 38},
    {"mClientIndex", 40, 4, mk::u32, 40, 40},
    {"mClusterNo", 44, 4, mk::u32, 44, 44},
    {"mTag", 48, 4, mk::u32, 48, 48},
    {"mData", 52, 16, mk::bytes, 52, 52},  // four u32
    {"mReserved", 68, 2, mk::u16, 68, 68},
};

}  // namespace blfx::detail::layouts

#endif
