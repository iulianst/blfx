// Layout rows of the LIN document's objects (internal; included by the
// codecs only). One row per member of the measured C structure, in
// declaration order, named as the document names it: disk offset, size,
// kind, 64-bit offset, 32-bit Windows offset (docs/format-notes.md §11,
// §12.4). The structures hold no pointers, so each is its 64-bit structure on
// disk and the 32-bit structures have the same offsets. None of them has a
// member the document does not list. Bytes no row covers are alignment gaps
// or tail padding: a gap between two present members is written as zero,
// while tail padding and anything after the last present member are the
// object's trailing bytes, kept (format-notes §11).
//
// The four common LIN event structures (LIN §3.1.4 to §3.1.7) come first,
// with offsets relative to the structure; each nests the one before it at
// its start, and the objects hold them as one member. They have no
// alignment gap.
//
// Each table is written from the measured layouts. The shared fixed-size
// codec (codec_fixed.hpp) checks the rows against the structs' members at
// compile time; the tests check the codecs against byte images written by
// hand, and the rows' names and offsets against a hand table, independently
// of these rows.
#ifndef BLFX_SRC_TYPES_LAYOUTS_LIN_INC
#define BLFX_SRC_TYPES_LAYOUTS_LIN_INC

#include "../layout.hpp"

namespace blfx::detail::layouts {

using mk = member_kind;

// VBLLINBusEvent (LIN §3.1.4): 16 bytes, no gap.
inline constexpr member_row lin_bus_event[] = {
    {"mSOF", 0, 8, mk::u64, 0, 0},
    {"mEventBaudrate", 8, 4, mk::u32, 8, 8},
    {"mChannel", 12, 2, mk::u16, 12, 12},
    {"mReserved", 14, 2, mk::bytes, 14, 14},
};

// VBLLINSynchFieldEvent (LIN §3.1.5): 32 bytes, no gap.
inline constexpr member_row lin_synch_field_event[] = {
    {"mLinBusEvent", 0, 16, mk::bytes, 0, 0},  // lin_bus_event
    {"mSynchBreakLength", 16, 8, mk::u64, 16, 16},
    {"mSynchDelLength", 24, 8, mk::u64, 24, 24},
};

// VBLLINMessageDescriptor (LIN §3.1.6): 40 bytes, no gap.
inline constexpr member_row lin_message_descriptor[] = {
    {"mLinSynchFieldEvent", 0, 32, mk::bytes, 0, 0},  // lin_synch_field_event
    {"mSupplierID", 32, 2, mk::u16, 32, 32},
    {"mMessageID", 34, 2, mk::u16, 34, 34},
    {"mNAD", 36, 1, mk::u8, 36, 36},
    {"mID", 37, 1, mk::u8, 37, 37},
    {"mDLC", 38, 1, mk::u8, 38, 38},
    {"mChecksumModel", 39, 1, mk::u8, 39, 39},
};

// VBLLINDatabyteTimestampEvent (LIN §3.1.7): 112 bytes, no gap.
inline constexpr member_row lin_databyte_timestamp_event[] = {
    {"mLinMsgDescrEvent", 0, 40, mk::bytes, 0, 0},     // lin_message_descriptor
    {"mDatabyteTimestamps", 40, 72, mk::bytes, 40, 40},  // nine u64
};

// Type 11, VBLLINMessage (LIN §3.2.1): 56 bytes, 52..55 tail padding.
inline constexpr member_row lin_message[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mID", 34, 1, mk::u8, 34, 34},
    {"mDLC", 35, 1, mk::u8, 35, 35},
    {"mData", 36, 8, mk::bytes, 36, 36},
    {"mFSMId", 44, 1, mk::u8, 44, 44},
    {"mFSMState", 45, 1, mk::u8, 45, 45},
    {"mHeaderTime", 46, 1, mk::u8, 46, 46},
    {"mFullTime", 47, 1, mk::u8, 47, 47},
    {"mCRC", 48, 2, mk::u16, 48, 48},
    {"mDir", 50, 1, mk::u8, 50, 50},
    {"mReserved", 51, 1, mk::u8, 51, 51},
};

// Type 12, VBLLINCRCError (LIN §3.2.2): the layout of type 11.
inline constexpr member_row lin_crc_error[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mID", 34, 1, mk::u8, 34, 34},
    {"mDLC", 35, 1, mk::u8, 35, 35},
    {"mData", 36, 8, mk::bytes, 36, 36},
    {"mFSMId", 44, 1, mk::u8, 44, 44},
    {"mFSMState", 45, 1, mk::u8, 45, 45},
    {"mHeaderTime", 46, 1, mk::u8, 46, 46},
    {"mFullTime", 47, 1, mk::u8, 47, 47},
    {"mCRC", 48, 2, mk::u16, 48, 48},
    {"mDir", 50, 1, mk::u8, 50, 50},
    {"mReserved", 51, 1, mk::u8, 51, 51},
};

// Type 14, VBLLINReceiveError (LIN §3.2.3): 48 bytes, 44..47 tail padding.
inline constexpr member_row lin_receive_error[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mID", 34, 1, mk::u8, 34, 34},
    {"mDLC", 35, 1, mk::u8, 35, 35},
    {"mFSMId", 36, 1, mk::u8, 36, 36},
    {"mFSMState", 37, 1, mk::u8, 37, 37},
    {"mHeaderTime", 38, 1, mk::u8, 38, 38},
    {"mFullTime", 39, 1, mk::u8, 39, 39},
    {"mStateReason", 40, 1, mk::u8, 40, 40},
    {"mOffendingByte", 41, 1, mk::u8, 41, 41},
    {"mShortError", 42, 1, mk::u8, 42, 42},
    {"mTimeoutDuringDlcDetection", 43, 1, mk::u8, 43, 43},
};

// Type 15, VBLLINSendError (LIN §3.2.4): 40 bytes, no gap.
inline constexpr member_row lin_send_error[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mID", 34, 1, mk::u8, 34, 34},
    {"mDLC", 35, 1, mk::u8, 35, 35},
    {"mFSMId", 36, 1, mk::u8, 36, 36},
    {"mFSMState", 37, 1, mk::u8, 37, 37},
    {"mHeaderTime", 38, 1, mk::u8, 38, 38},
    {"mFullTime", 39, 1, mk::u8, 39, 39},
};

// Type 18, VBLLINSyncError (LIN §3.2.5): 48 bytes, 44..47 tail padding.
inline constexpr member_row lin_sync_error[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mDummy", 34, 2, mk::u16, 34, 34},
    {"mTimeDiff", 36, 8, mk::bytes, 36, 36},  // four u16
};

// Type 21, VBLLINWakeupEvent (LIN §3.2.6): 40 bytes, 36..39 tail padding.
inline constexpr member_row lin_wakeup_event[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mSignal", 34, 1, mk::u8, 34, 34},
    {"mExternal", 35, 1, mk::u8, 35, 35},
};

// Type 43, VBLLINSpikeEvent (LIN §3.2.7): 40 bytes, 34..35 an alignment gap.
inline constexpr member_row lin_spike_event[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mWidth", 36, 4, mk::u32, 36, 36},
};

// Type 64, VBLLINLongDomSignalEvent (LIN §3.2.8): 56 bytes, 52..55 tail
// padding.
inline constexpr member_row lin_long_dom_signal_event[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mLinBusEvent", 32, 16, mk::bytes, 32, 32},  // lin_bus_event
    {"mType", 48, 1, mk::u8, 48, 48},
    {"mReserved", 49, 3, mk::bytes, 49, 49},
};

// Type 54, VBLLINStatisticEvent (LIN §3.2.9): 72 bytes, 34..39 an alignment
// gap, 68..71 tail padding.
inline constexpr member_row lin_statistic_event[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mBusLoad", 40, 8, mk::f64, 40, 40},
    {"mBurstsTotal", 48, 4, mk::u32, 48, 48},
    {"mBurstsOverrun", 52, 4, mk::u32, 52, 52},
    {"mFramesSent", 56, 4, mk::u32, 56, 56},
    {"mFramesReceived", 60, 4, mk::u32, 60, 60},
    {"mFramesUnanswered", 64, 4, mk::u32, 64, 64},
};

// Type 62, VBLLINWakeupEvent2 (LIN §3.8): 56 bytes, 52..55 tail padding.
inline constexpr member_row lin_wakeup_event2[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mLinBusEvent", 32, 16, mk::bytes, 32, 32},  // lin_bus_event
    {"mLengthInfo", 48, 1, mk::u8, 48, 48},
    {"mSignal", 49, 1, mk::u8, 49, 49},
    {"mExternal", 50, 1, mk::u8, 50, 50},
    {"mReserved", 51, 1, mk::u8, 51, 51},
};

// Type 63, VBLLINSpikeEvent2 (LIN §3.9): 56 bytes, no gap.
inline constexpr member_row lin_spike_event2[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mLinBusEvent", 32, 16, mk::bytes, 32, 32},  // lin_bus_event
    {"mWidth", 48, 4, mk::u32, 48, 48},
    {"mInternal", 52, 1, mk::u8, 52, 52},
    {"mReserved", 53, 3, mk::bytes, 53, 53},
};

// Type 75, VBLLINLongDomSignalEvent2 (LIN §3.10): 64 bytes, no gap.
inline constexpr member_row lin_long_dom_signal_event2[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mLinBusEvent", 32, 16, mk::bytes, 32, 32},  // lin_bus_event
    {"mType", 48, 1, mk::u8, 48, 48},
    {"mReserved", 49, 7, mk::bytes, 49, 49},
    {"mLength", 56, 8, mk::u64, 56, 56},
};

// Type 13, VBLLINDLCInfo (LIN §3.11): 40 bytes, 36..39 tail padding.
inline constexpr member_row lin_dlc_info[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mID", 34, 1, mk::u8, 34, 34},
    {"mDLC", 35, 1, mk::u8, 35, 35},
};

// Type 42, VBLLINChecksumInfo (LIN §3.12): 40 bytes, 36..39 tail padding.
inline constexpr member_row lin_checksum_info[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mID", 34, 1, mk::u8, 34, 34},
    {"mChecksumModel", 35, 1, mk::u8, 35, 35},
};

// Type 16, VBLLINSlaveTimeout (LIN §3.13): 40 bytes, no gap.
inline constexpr member_row lin_slave_timeout[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mSlaveID", 34, 1, mk::u8, 34, 34},
    {"mStateID", 35, 1, mk::u8, 35, 35},
    {"mFollowStateID", 36, 4, mk::u32, 36, 36},
};

// Type 19, VBLLINBaudrateEvent (LIN §3.15): 40 bytes, no gap.
inline constexpr member_row lin_baudrate_event[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mDummy", 34, 2, mk::u16, 34, 34},
    {"mBaudrate", 36, 4, mk::i32, 36, 36},
};

// Type 20, VBLLINSleepModeEvent (LIN §3.16): 40 bytes, 36..39 tail padding.
inline constexpr member_row lin_sleep_mode_event[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mReason", 34, 1, mk::u8, 34, 34},
    {"mFlags", 35, 1, mk::u8, 35, 35},
};

// Type 87, VBLLINUnexpectedWakeup (LIN §3.17): 64 bytes, no gap.
inline constexpr member_row lin_unexpected_wakeup[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mLinBusEvent", 32, 16, mk::bytes, 32, 32},  // lin_bus_event
    {"mWidth", 48, 8, mk::u64, 48, 48},
    {"mSignal", 56, 1, mk::u8, 56, 56},
    {"mReserved", 57, 7, mk::bytes, 57, 57},
};

// Type 89, VBLLINDisturbanceEvent (LIN §3.19): 56 bytes, no gap. The
// document's table wraps the last two names over two lines.
inline constexpr member_row lin_disturbance_event[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mID", 34, 1, mk::u8, 34, 34},
    {"mDisturbingFrameID", 35, 1, mk::u8, 35, 35},
    {"mDisturbanceType", 36, 4, mk::u32, 36, 36},
    {"mByteIndex", 40, 4, mk::u32, 40, 40},
    {"mBitIndex", 44, 4, mk::u32, 44, 44},
    {"mBitOffsetInSixteenthBits", 48, 4, mk::u32, 48, 48},
    {"mDisturbanceLengthInSixteenthBits", 52, 4, mk::u32, 52, 52},
};

}  // namespace blfx::detail::layouts

#endif
