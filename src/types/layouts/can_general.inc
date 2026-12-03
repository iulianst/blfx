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
// Each table is written from the measured layouts. codec_can.cpp checks the
// rows against the structs' members at compile time (widths, order, no
// overlap, inside the structure, equal 64- and 32-bit offsets); the tests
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

}  // namespace blfx::detail::layouts

#endif
