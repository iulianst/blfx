// Layout rows of the MOST document's objects (internal; included by the
// codecs only). One row per member of the measured C structure, in
// declaration order, named as the document names it: disk offset, size,
// kind, 64-bit offset, 32-bit Windows offset (docs/format-notes.md §11,
// §12.5). The fixed-size structures hold no pointers, so each is its 64-bit
// structure on disk and the 32-bit structures have the same offsets.
//
// Several structures hold members the document does not list, between or
// after the documented ones (format-notes §12.5). They are real members, not
// alignment, and some of them move documented members away from a natural
// reading of the document's tables; each is a row named reserved_<offset>,
// of kind reserved, read as found and written back. Bytes no row covers are
// tail padding, part of the object's trailing bytes (format-notes §11).
//
// Types 22 to 25 carry the 32-byte version-1 header, the others the 40-byte
// version-2 header (format-notes §6, §9): row 0 is that header, as wide as the
// type table's header for the type.
//
// Each table is written from the measured layouts. The shared fixed-size
// codec (codec_fixed.hpp) checks the rows against the structs' members at
// compile time; the tests check the codecs against byte images written by
// hand, and the rows' names and offsets against a hand table, independently
// of these rows.
#ifndef BLFX_SRC_TYPES_LAYOUTS_MOST_INC
#define BLFX_SRC_TYPES_LAYOUTS_MOST_INC

#include "../layout.hpp"

namespace blfx::detail::layouts {

using mk = member_kind;

// Type 22, VBLMOSTSpy (MOST §3.2): 72 bytes; unlisted bytes at 35, 61 and
// 66, so the acknowledge code is at 67; no gap.
inline constexpr member_row most_spy[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mDir", 34, 1, mk::u8, 34, 34},
    {"reserved_35", 35, 1, mk::reserved, 35, 35},
    {"mSourceAdr", 36, 4, mk::u32, 36, 36},
    {"mDestAdr", 40, 4, mk::u32, 40, 40},
    {"mMsg", 44, 17, mk::bytes, 44, 44},
    {"reserved_61", 61, 1, mk::reserved, 61, 61},
    {"mRTyp", 62, 2, mk::u16, 62, 62},
    {"mRTypAdr", 64, 1, mk::u8, 64, 64},
    {"mState", 65, 1, mk::u8, 65, 65},
    {"reserved_66", 66, 1, mk::reserved, 66, 66},
    {"mAckNack", 67, 1, mk::u8, 67, 67},
    {"mCRC", 68, 4, mk::u32, 68, 68},
};

// Type 23, VBLMOSTCtrl (MOST §3.3): 72 bytes; as type 22 without the CRC,
// 68..71 tail padding.
inline constexpr member_row most_ctrl[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mDir", 34, 1, mk::u8, 34, 34},
    {"reserved_35", 35, 1, mk::reserved, 35, 35},
    {"mSourceAdr", 36, 4, mk::u32, 36, 36},
    {"mDestAdr", 40, 4, mk::u32, 40, 40},
    {"mMsg", 44, 17, mk::bytes, 44, 44},
    {"reserved_61", 61, 1, mk::reserved, 61, 61},
    {"mRTyp", 62, 2, mk::u16, 62, 62},
    {"mRTypAdr", 64, 1, mk::u8, 64, 64},
    {"mState", 65, 1, mk::u8, 65, 65},
    {"reserved_66", 66, 1, mk::reserved, 66, 66},
    {"mAckNack", 67, 1, mk::u8, 67, 67},
};

// Type 24, VBLMOSTLightLock (MOST §3.4): 40 bytes; 36..39 tail padding.
inline constexpr member_row most_light_lock[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mState", 34, 2, mk::i16, 34, 34},
};

// Type 25, VBLMOSTStatistic (MOST §3.5): 48 bytes, no gap.
inline constexpr member_row most_statistic[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mPktCnt", 34, 2, mk::u16, 34, 34},
    {"mFrmCnt", 36, 4, mk::i32, 36, 36},
    {"mLightCnt", 40, 4, mk::i32, 40, 40},
    {"mBufferLevel", 44, 4, mk::i32, 44, 44},
};

// Type 34, VBLMOSTHWMode (MOST §3.8): 48 bytes; an unlisted 2-byte member at
// 42 moves the mode and its mask to 44 and 46; no gap.
inline constexpr member_row most_hw_mode[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"reserved_42", 42, 2, mk::reserved, 42, 42},
    {"mHWMode", 44, 2, mk::u16, 44, 44},
    {"mHWModeMask", 46, 2, mk::u16, 46, 46},
};

// Type 35, VBLMOSTReg (MOST §3.9): 72 bytes; an unlisted byte at 43; no gap.
inline constexpr member_row most_reg[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"mSubType", 42, 1, mk::u8, 42, 42},
    {"reserved_43", 43, 1, mk::reserved, 43, 43},
    {"mHandle", 44, 4, mk::u32, 44, 44},
    {"mOffset", 48, 4, mk::u32, 48, 48},
    {"mChip", 52, 2, mk::u16, 52, 52},
    {"mRegDataLen", 54, 2, mk::u16, 54, 54},
    {"mRegData", 56, 16, mk::bytes, 56, 56},
};

// Type 36, VBLMOSTGenReg (MOST §3.10): 64 bytes; an unlisted byte at 43 and
// unlisted members at 50 (2 bytes) and 52 (4 bytes); no gap.
inline constexpr member_row most_gen_reg[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"mSubType", 42, 1, mk::u8, 42, 42},
    {"reserved_43", 43, 1, mk::reserved, 43, 43},
    {"mHandle", 44, 4, mk::u32, 44, 44},
    {"mRegId", 48, 2, mk::u16, 48, 48},
    {"reserved_50", 50, 2, mk::reserved, 50, 50},
    {"reserved_52", 52, 4, mk::reserved, 52, 52},
    {"mRegValue", 56, 8, mk::u64, 56, 56},
};

// Type 37, VBLMOSTNetState (MOST §3.11): 48 bytes; an unlisted 2-byte member
// at 46; no gap.
inline constexpr member_row most_net_state[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"mStateNew", 42, 2, mk::u16, 42, 42},
    {"mStateOld", 44, 2, mk::u16, 44, 44},
    {"reserved_46", 46, 2, mk::reserved, 46, 46},
};

// Type 38, VBLMOSTDataLost (MOST §3.12): 72 bytes; an unlisted 2-byte member
// at 42; no gap.
inline constexpr member_row most_data_lost[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"reserved_42", 42, 2, mk::reserved, 42, 42},
    {"mInfo", 44, 4, mk::u32, 44, 44},
    {"mLostMsgsCtrl", 48, 4, mk::u32, 48, 48},
    {"mLostMsgsAsync", 52, 4, mk::u32, 52, 52},
    {"mLastGoodTimeStampNS", 56, 8, mk::u64, 56, 56},
    {"mNextGoodTimeStampNS", 64, 8, mk::u64, 64, 64},
};

// Type 39, VBLMOSTTrigger (MOST §3.13): 56 bytes; an unlisted 2-byte member
// at 42 moves the mode and the hardware to 44 and 46; no gap.
inline constexpr member_row most_trigger[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"reserved_42", 42, 2, mk::reserved, 42, 42},
    {"mMode", 44, 2, mk::u16, 44, 44},
    {"mHW", 46, 2, mk::u16, 46, 46},
    {"mPreviousTriggerValue", 48, 4, mk::u32, 48, 48},
    {"mCurrentTriggerValue", 52, 4, mk::u32, 52, 52},
};

// Type 67, VBLMOSTStatisticEx (MOST §3.14): 56 bytes; an unlisted 2-byte
// member at 42; 52..55 tail padding.
inline constexpr member_row most_statistic_ex[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"reserved_42", 42, 2, mk::reserved, 42, 42},
    {"mCodingErrors", 44, 4, mk::u32, 44, 44},
    {"mFrameCounter", 48, 4, mk::u32, 48, 48},
};

// Type 68, VBLMOSTTxLight (MOST §3.15): 48 bytes; 44..47 tail padding.
inline constexpr member_row most_tx_light[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"mState", 42, 2, mk::u16, 42, 42},
};

// Type 70, VBLMOSTStress (MOST §3.17): 48 bytes; an unlisted 2-byte member at
// 46; no gap.
inline constexpr member_row most_stress[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"mState", 42, 2, mk::u16, 42, 42},
    {"mMode", 44, 2, mk::u16, 44, 44},
    {"reserved_46", 46, 2, mk::reserved, 46, 46},
};

// Type 82, VBLMOSTSystemEvent (MOST §3.24): 56 bytes; the identifier is 2
// bytes wide (the document prints 1); 52..55 tail padding.
inline constexpr member_row most_system_event[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"mId", 42, 2, mk::u16, 42, 42},
    {"mValue", 44, 4, mk::u32, 44, 44},
    {"mValueOld", 48, 4, mk::u32, 48, 48},
};

// Type 95, VBLMOSTEcl (MOST §3.28): 48 bytes; an unlisted 2-byte member at
// 46; no gap.
inline constexpr member_row most_ecl[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"mMode", 42, 2, mk::u16, 42, 42},
    {"mEclState", 44, 2, mk::u16, 44, 44},
    {"reserved_46", 46, 2, mk::reserved, 46, 46},
};

}  // namespace blfx::detail::layouts

#endif
