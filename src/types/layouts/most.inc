// Layout rows of the MOST document's objects (internal; included by the
// codecs only). One row per member of the measured C structure, in
// declaration order, named as the document names it: disk offset, size,
// kind, 64-bit offset, 32-bit Windows offset (docs/format-notes.md §11,
// §12.5). The fixed-size structures hold no pointers, so each is its 64-bit
// structure on disk and the 32-bit structures have the same offsets.
//
// The variable-length structures (types 33, 69, 76 to 81, 83 to 85; type 32
// has no typed form) hold one pointer, their last member. On disk the fixed
// part is the whole 32-bit structure, its 4-byte pointer slot zero and its
// tail padding included, so a row's disk offset is its 32-bit offset; the
// pointer row is that slot (kind pointer, 4 bytes) with the 64-bit
// pointer's offset, and the part row pairs it with its length member
// (format-notes §11). Every member lies before the pointer, so its three
// offsets are equal.
//
// Several structures hold members the document does not list, between or
// after the documented ones (format-notes §12.5). They are real members, not
// alignment, and some of them move documented members away from a natural
// reading of the document's tables; each is a row named reserved_<offset>,
// of kind reserved, read as found and written back. In a fixed-size
// structure the bytes no row covers are tail padding, part of the object's
// trailing bytes; in a variable-length one they are alignment gaps or tail
// padding of the fixed part, written as zero (format-notes §11).
//
// Types 22 to 25 carry the 32-byte version-1 header, the others the 40-byte
// version-2 header (format-notes §6, §9): row 0 is that header, as wide as the
// type table's header for the type.
//
// Each table is written from the measured layouts. The shared codec
// (codec_fixed.hpp) checks the rows against the structs' members at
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

// ---------------------------------------------------------------------------
// Type 32, VBLMOSTPkt (MOST §3.6, which prints no member table): the
// members by position, as measured (format-notes §12.7), under the
// version-1 header. The C++ interface offers these objects as raw bytes;
// the rows serve the C interface, which moves its structure's members to
// their disk offsets. Fixed part 64 bytes, the 32-bit structure: 47 and
// 53..55 alignment gaps, 60..63 the pointer slot; the packet data follows.
inline constexpr member_row most_pkt[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mDir", 34, 1, mk::u8, 34, 34},
    {"reserved_35", 35, 1, mk::reserved, 35, 35},
    {"mSourceAdr", 36, 4, mk::u32, 36, 36},
    {"mDestAdr", 40, 4, mk::u32, 40, 40},
    {"mArbitration", 44, 1, mk::u8, 44, 44},
    {"mTimeRes", 45, 1, mk::u8, 45, 45},
    {"mQuadsToFollow", 46, 1, mk::u8, 46, 46},
    {"mCRC", 48, 2, mk::u16, 48, 48},
    {"mPriority", 50, 1, mk::u8, 50, 50},
    {"mTransferType", 51, 1, mk::u8, 51, 51},
    {"mState", 52, 1, mk::u8, 52, 52},
    {"mPktDataLength", 56, 4, mk::u32, 56, 56},
    {"mPktData", 60, 4, mk::pointer, 64, 60},
};
inline constexpr variable_part_row most_pkt_parts[] = {
    {"mPktData", 56, 4, 1, 64, 60},
};

// ---------------------------------------------------------------------------
// The variable-length objects (version-2 header).

// Type 33, VBLMOSTPkt2 (MOST §3.7): fixed part 72 bytes; an unlisted byte at
// 43; 55 and 61..63 alignment gaps, 68..71 the pointer slot.
inline constexpr member_row most_pkt2[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"mDir", 42, 1, mk::u8, 42, 42},
    {"reserved_43", 43, 1, mk::reserved, 43, 43},
    {"mSourceAdr", 44, 4, mk::u32, 44, 44},
    {"mDestAdr", 48, 4, mk::u32, 48, 48},
    {"mArbitration", 52, 1, mk::u8, 52, 52},
    {"mTimeRes", 53, 1, mk::u8, 53, 53},
    {"mQuadsToFollow", 54, 1, mk::u8, 54, 54},
    {"mCRC", 56, 2, mk::u16, 56, 56},
    {"mPriority", 58, 1, mk::u8, 58, 58},
    {"mTransferType", 59, 1, mk::u8, 59, 59},
    {"mState", 60, 1, mk::u8, 60, 60},
    {"mPktDataLength", 64, 4, mk::u32, 64, 64},
    {"mPktData", 68, 4, mk::pointer, 72, 68},
};
inline constexpr variable_part_row most_pkt2_parts[] = {
    {"mPktData", 64, 4, 1, 72, 68},
};

// Type 69, VBLMOSTAllocTab (MOST §3.16): fixed part 48 bytes, 44..47 the
// pointer slot; the length is 2 bytes wide.
inline constexpr member_row most_alloc_tab[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"mLength", 42, 2, mk::u16, 42, 42},
    {"mTableData", 44, 4, mk::pointer, 48, 44},
};
inline constexpr variable_part_row most_alloc_tab_parts[] = {
    {"mTableData", 42, 2, 1, 48, 44},
};

// Type 76, VBLMOST150Message (MOST §3.18): fixed part 72 bytes; unlisted
// bytes at 43 and 55; 68..71 the pointer slot.
inline constexpr member_row most150_message[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"mDir", 42, 1, mk::u8, 42, 42},
    {"reserved_43", 43, 1, mk::reserved, 43, 43},
    {"mSourceAdr", 44, 4, mk::u32, 44, 44},
    {"mDestAdr", 48, 4, mk::u32, 48, 48},
    {"mTransferType", 52, 1, mk::u8, 52, 52},
    {"mState", 53, 1, mk::u8, 53, 53},
    {"mAckNack", 54, 1, mk::u8, 54, 54},
    {"reserved_55", 55, 1, mk::reserved, 55, 55},
    {"mCRC", 56, 4, mk::u32, 56, 56},
    {"mPAck", 60, 1, mk::u8, 60, 60},
    {"mCAck", 61, 1, mk::u8, 61, 61},
    {"mPriority", 62, 1, mk::u8, 62, 62},
    {"mPIndex", 63, 1, mk::u8, 63, 63},
    {"mMsgLen", 64, 4, mk::u32, 64, 64},
    {"mMsg", 68, 4, mk::pointer, 72, 68},
};
inline constexpr variable_part_row most150_message_parts[] = {
    {"mMsg", 64, 4, 1, 72, 68},
};

// Type 77, VBLMOST150Pkt (MOST §3.19): as type 76, the packet data in place
// of the message.
inline constexpr member_row most150_pkt[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"mDir", 42, 1, mk::u8, 42, 42},
    {"reserved_43", 43, 1, mk::reserved, 43, 43},
    {"mSourceAdr", 44, 4, mk::u32, 44, 44},
    {"mDestAdr", 48, 4, mk::u32, 48, 48},
    {"mTransferType", 52, 1, mk::u8, 52, 52},
    {"mState", 53, 1, mk::u8, 53, 53},
    {"mAckNack", 54, 1, mk::u8, 54, 54},
    {"reserved_55", 55, 1, mk::reserved, 55, 55},
    {"mCRC", 56, 4, mk::u32, 56, 56},
    {"mPAck", 60, 1, mk::u8, 60, 60},
    {"mCAck", 61, 1, mk::u8, 61, 61},
    {"mPriority", 62, 1, mk::u8, 62, 62},
    {"mPIndex", 63, 1, mk::u8, 63, 63},
    {"mPktDataLength", 64, 4, mk::u32, 64, 64},
    {"mPktData", 68, 4, mk::pointer, 72, 68},
};
inline constexpr variable_part_row most150_pkt_parts[] = {
    {"mPktData", 64, 4, 1, 72, 68},
};

// Type 78, VBLMOSTEthernetPkt (MOST §3.20): fixed part 88 bytes; unlisted
// members at 43, 67 and 74 (2 bytes); 44..47 an alignment gap, 80..83 the
// pointer slot, 84..87 tail padding. The MAC addresses are u64, held raw.
inline constexpr member_row most_ethernet_pkt[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"mDir", 42, 1, mk::u8, 42, 42},
    {"reserved_43", 43, 1, mk::reserved, 43, 43},
    {"mSourceMacAdr", 48, 8, mk::u64, 48, 48},
    {"mDestMacAdr", 56, 8, mk::u64, 56, 56},
    {"mTransferType", 64, 1, mk::u8, 64, 64},
    {"mState", 65, 1, mk::u8, 65, 65},
    {"mAckNack", 66, 1, mk::u8, 66, 66},
    {"reserved_67", 67, 1, mk::reserved, 67, 67},
    {"mCRC", 68, 4, mk::u32, 68, 68},
    {"mPAck", 72, 1, mk::u8, 72, 72},
    {"mCAck", 73, 1, mk::u8, 73, 73},
    {"reserved_74", 74, 2, mk::reserved, 74, 74},
    {"mPktDataLength", 76, 4, mk::u32, 76, 76},
    {"mPktData", 80, 4, mk::pointer, 80, 80},
};
inline constexpr variable_part_row most_ethernet_pkt_parts[] = {
    {"mPktData", 76, 4, 1, 80, 80},
};

// Type 79, VBLMOST150MessageFragment (MOST §3.21): fixed part 80 bytes; an
// unlisted byte at 42, so the acknowledge code is at 43; 76..79 the pointer
// slot.
inline constexpr member_row most150_message_fragment[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"reserved_42", 42, 1, mk::reserved, 42, 42},
    {"mAckNack", 43, 1, mk::u8, 43, 43},
    {"mValidMask", 44, 4, mk::u32, 44, 44},
    {"mSourceAdr", 48, 4, mk::u32, 48, 48},
    {"mDestAdr", 52, 4, mk::u32, 52, 52},
    {"mPAck", 56, 1, mk::u8, 56, 56},
    {"mCAck", 57, 1, mk::u8, 57, 57},
    {"mPriority", 58, 1, mk::u8, 58, 58},
    {"mPIndex", 59, 1, mk::u8, 59, 59},
    {"mCRC", 60, 4, mk::u32, 60, 60},
    {"mDataLen", 64, 4, mk::u32, 64, 64},
    {"mDataLenAnnounced", 68, 4, mk::u32, 68, 68},
    {"mFirstDataLen", 72, 4, mk::u32, 72, 72},
    {"mFirstData", 76, 4, mk::pointer, 80, 76},
};
inline constexpr variable_part_row most150_message_fragment_parts[] = {
    {"mFirstData", 72, 4, 1, 80, 76},
};

// Type 80, VBLMOST150PktFragment (MOST §3.22): the layout of type 79.
inline constexpr member_row most150_pkt_fragment[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"reserved_42", 42, 1, mk::reserved, 42, 42},
    {"mAckNack", 43, 1, mk::u8, 43, 43},
    {"mValidMask", 44, 4, mk::u32, 44, 44},
    {"mSourceAdr", 48, 4, mk::u32, 48, 48},
    {"mDestAdr", 52, 4, mk::u32, 52, 52},
    {"mPAck", 56, 1, mk::u8, 56, 56},
    {"mCAck", 57, 1, mk::u8, 57, 57},
    {"mPriority", 58, 1, mk::u8, 58, 58},
    {"mPIndex", 59, 1, mk::u8, 59, 59},
    {"mCRC", 60, 4, mk::u32, 60, 60},
    {"mDataLen", 64, 4, mk::u32, 64, 64},
    {"mDataLenAnnounced", 68, 4, mk::u32, 68, 68},
    {"mFirstDataLen", 72, 4, mk::u32, 72, 72},
    {"mFirstData", 76, 4, mk::pointer, 80, 76},
};
inline constexpr variable_part_row most150_pkt_fragment_parts[] = {
    {"mFirstData", 72, 4, 1, 80, 76},
};

// Type 81, VBLMOSTEthernetPktFragment (MOST §3.23): fixed part 88 bytes;
// unlisted members at 42 and 66 (2 bytes); 84..87 the pointer slot. The
// MAC addresses are u64, held raw.
inline constexpr member_row most_ethernet_pkt_fragment[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"reserved_42", 42, 1, mk::reserved, 42, 42},
    {"mAckNack", 43, 1, mk::u8, 43, 43},
    {"mValidMask", 44, 4, mk::u32, 44, 44},
    {"mSourceMacAdr", 48, 8, mk::u64, 48, 48},
    {"mDestMacAdr", 56, 8, mk::u64, 56, 56},
    {"mPAck", 64, 1, mk::u8, 64, 64},
    {"mCAck", 65, 1, mk::u8, 65, 65},
    {"reserved_66", 66, 2, mk::reserved, 66, 66},
    {"mCRC", 68, 4, mk::u32, 68, 68},
    {"mDataLen", 72, 4, mk::u32, 72, 72},
    {"mDataLenAnnounced", 76, 4, mk::u32, 76, 76},
    {"mFirstDataLen", 80, 4, mk::u32, 80, 80},
    {"mFirstData", 84, 4, mk::pointer, 88, 84},
};
inline constexpr variable_part_row most_ethernet_pkt_fragment_parts[] = {
    {"mFirstData", 80, 4, 1, 88, 84},
};

// Type 83, VBLMOST150AllocTab (MOST §3.25): fixed part 56 bytes, 48..51 the
// pointer slot, 52..55 tail padding; the length is 2 bytes wide.
inline constexpr member_row most150_alloc_tab[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"mEventModeFlags", 42, 2, mk::u16, 42, 42},
    {"mFreeBytes", 44, 2, mk::u16, 44, 44},
    {"mLength", 46, 2, mk::u16, 46, 46},
    {"mTableData", 48, 4, mk::pointer, 48, 48},
};
inline constexpr variable_part_row most150_alloc_tab_parts[] = {
    {"mTableData", 46, 2, 1, 48, 48},
};

// Type 84, VBLMOST50Message (MOST §3.26): fixed part 72 bytes; unlisted
// bytes at 43, 55, 60, 61 and 63, so the priority is at 62; 68..71 the
// pointer slot.
inline constexpr member_row most50_message[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"mDir", 42, 1, mk::u8, 42, 42},
    {"reserved_43", 43, 1, mk::reserved, 43, 43},
    {"mSourceAdr", 44, 4, mk::u32, 44, 44},
    {"mDestAdr", 48, 4, mk::u32, 48, 48},
    {"mTransferType", 52, 1, mk::u8, 52, 52},
    {"mState", 53, 1, mk::u8, 53, 53},
    {"mAckNack", 54, 1, mk::u8, 54, 54},
    {"reserved_55", 55, 1, mk::reserved, 55, 55},
    {"mCRC", 56, 4, mk::u32, 56, 56},
    {"reserved_60", 60, 1, mk::reserved, 60, 60},
    {"reserved_61", 61, 1, mk::reserved, 61, 61},
    {"mPriority", 62, 1, mk::u8, 62, 62},
    {"reserved_63", 63, 1, mk::reserved, 63, 63},
    {"mMsgLen", 64, 4, mk::u32, 64, 64},
    {"mMsg", 68, 4, mk::pointer, 72, 68},
};
inline constexpr variable_part_row most50_message_parts[] = {
    {"mMsg", 64, 4, 1, 72, 68},
};

// Type 85, VBLMOST50Pkt (MOST §3.27): as type 84, the packet data in place
// of the message.
inline constexpr member_row most50_pkt[] = {
    {"mHeader", 0, 40, mk::bytes, 0, 0},
    {"mChannel", 40, 2, mk::u16, 40, 40},
    {"mDir", 42, 1, mk::u8, 42, 42},
    {"reserved_43", 43, 1, mk::reserved, 43, 43},
    {"mSourceAdr", 44, 4, mk::u32, 44, 44},
    {"mDestAdr", 48, 4, mk::u32, 48, 48},
    {"mTransferType", 52, 1, mk::u8, 52, 52},
    {"mState", 53, 1, mk::u8, 53, 53},
    {"mAckNack", 54, 1, mk::u8, 54, 54},
    {"reserved_55", 55, 1, mk::reserved, 55, 55},
    {"mCRC", 56, 4, mk::u32, 56, 56},
    {"reserved_60", 60, 1, mk::reserved, 60, 60},
    {"reserved_61", 61, 1, mk::reserved, 61, 61},
    {"mPriority", 62, 1, mk::u8, 62, 62},
    {"reserved_63", 63, 1, mk::reserved, 63, 63},
    {"mPktDataLength", 64, 4, mk::u32, 64, 64},
    {"mPktData", 68, 4, mk::pointer, 72, 68},
};
inline constexpr variable_part_row most50_pkt_parts[] = {
    {"mPktData", 64, 4, 1, 72, 68},
};

}  // namespace blfx::detail::layouts

#endif
