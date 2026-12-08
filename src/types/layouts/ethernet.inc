// Layout rows of the Ethernet document's objects (internal; included by the
// codecs only). One row per member of the measured C structure, in
// declaration order, named as the document names it (an unlisted member as
// reserved_<offset>): disk offset, size, kind, 64-bit offset, 32-bit Windows
// offset (docs/format-notes.md §11, §12.2).
//
// The fixed-size objects (types 103, 114, 133, 134, 136, 137, 141) are their
// 64-bit structures on disk, and the 32-bit structures have the same offsets
// (no pointers). For
// the variable-length objects (71, 102, 120 to 123) the disk offset of each
// row is the 32-bit Windows structure's: the fixed part on disk is that
// whole structure (type 71) or its prefix up to the pointer member (102, 120
// to 123). A pointer row is the 4-byte slot of the 32-bit structure (zero on
// disk, or past the fixed part); its 64-bit offset is the 8-byte pointer's.
// Each parts table pairs the part with its length member and its pointer
// slots.
//
// Each table is written from the measured layouts. The shared codec
// (codec_fixed.hpp) checks the rows against the structs' members at compile
// time; the tests check the codecs against byte images written by hand, and
// the rows' names and offsets against a hand table, independently of these
// rows.
#ifndef BLFX_SRC_TYPES_LAYOUTS_ETHERNET_INC
#define BLFX_SRC_TYPES_LAYOUTS_ETHERNET_INC

#include "../layout.hpp"

namespace blfx::detail::layouts {

using mk = member_kind;

// Type 103, VBLEthernetStatus (Ethernet §3.2): 56 bytes, no gap. The
// link-up duration (at 48) arrived with revision 1.5 of the document; an
// older 48-byte object ends before it.
inline constexpr member_row ethernet_status[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mFlags", 34, 2, mk::u16, 34, 34},
    {"mLinkStatus", 36, 1, mk::u8, 36, 36},
    {"mEthernetPhy", 37, 1, mk::u8, 37, 37},
    {"mDuplex", 38, 1, mk::u8, 38, 38},
    {"mMdi", 39, 1, mk::u8, 39, 39},
    {"mConnector", 40, 1, mk::u8, 40, 40},
    {"mClockMode", 41, 1, mk::u8, 41, 41},
    {"mPairs", 42, 1, mk::u8, 42, 42},
    {"mHardwareChannel", 43, 1, mk::u8, 43, 43},
    {"mBitrate", 44, 4, mk::u32, 44, 44},
    {"mLinkUpDuration", 48, 8, mk::u64, 48, 48},
};

// Type 133, VBLEthernetPhyState (Ethernet §3.3): 40 bytes, 39 tail padding.
inline constexpr member_row ethernet_phy_state[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mFlags", 34, 2, mk::u16, 34, 34},
    {"mPhyState", 36, 1, mk::u8, 36, 36},
    {"mPhyEvent", 37, 1, mk::u8, 37, 37},
    {"mHardwareChannel", 38, 1, mk::u8, 38, 38},
};

// Type 134, VBLMacsecStatus (Ethernet §3.10, 2026 edition): 48 bytes; 43 an
// alignment gap.
inline constexpr member_row macsec_status[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mFlags", 34, 2, mk::u16, 34, 34},
    {"mLinkStatus", 36, 1, mk::u8, 36, 36},
    {"mAddr", 37, 6, mk::bytes, 37, 37},
    {"mPort", 44, 2, mk::u16, 44, 44},
    {"mAN", 46, 1, mk::u8, 46, 46},
    {"mHardwareChannel", 47, 1, mk::u8, 47, 47},
};

// Type 136, VBL10BaseT1SStatus (Ethernet §3.11, 2026 edition): 40 bytes,
// 37..39 tail padding.
inline constexpr member_row ten_base_t1s_status[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mStatusField", 34, 2, mk::u16, 34, 34},
    {"mHardwareChannel", 36, 1, mk::u8, 36, 36},
};

// Type 137, VBL10BaseT1SStatistic (Ethernet §3.12, 2026 edition): 48 bytes;
// 34..35 an alignment gap, 46..47 tail padding. The hardware channel is 2
// bytes wide as measured (the document says uint8_t; format-notes §12.2).
inline constexpr member_row ten_base_t1s_statistic[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mRemoteJabberCount", 36, 4, mk::u32, 36, 36},
    {"mCorruptedTransmitCount", 40, 4, mk::u32, 40, 40},
    {"mHardwareChannel", 44, 2, mk::u16, 44, 44},
};

// Type 141, VBL10BaseT1SCycleStatistic (Ethernet §3.13, 2026 edition): 72
// bytes; 34..39 an alignment gap, 66..71 tail padding.
inline constexpr member_row ten_base_t1s_cycle_statistic[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mCycleCounter", 40, 8, mk::u64, 40, 40},
    {"mObservedEmptyCycles", 48, 2, mk::u16, 48, 48},
    {"mObservedCycles", 50, 2, mk::u16, 50, 50},
    {"mCurrShortestCycleTime", 52, 4, mk::u32, 52, 52},
    {"mCurrLongestCycleTime", 56, 4, mk::u32, 56, 56},
    {"mFlags", 60, 4, mk::u32, 60, 60},
    {"mHardwareChannel", 64, 2, mk::u16, 64, 64},
};

// Type 114, VBLEthernetStatistic (Ethernet §3.4): 104 bytes; 34..39 an
// alignment gap, 100..103 tail padding. The document spells the Tx byte
// counter mtXmitBytes_HW.
inline constexpr member_row ethernet_statistic[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mChannel", 32, 2, mk::u16, 32, 32},
    {"mRcvOk_HW", 40, 8, mk::u64, 40, 40},
    {"mXmitOk_HW", 48, 8, mk::u64, 48, 48},
    {"mRcvError_HW", 56, 8, mk::u64, 56, 56},
    {"mXmitError_HW", 64, 8, mk::u64, 64, 64},
    {"mRcvBytes_HW", 72, 8, mk::u64, 72, 72},
    {"mtXmitBytes_HW", 80, 8, mk::u64, 80, 80},
    {"mRcvNoBuffer_HW", 88, 8, mk::u64, 88, 88},
    {"mSQI", 96, 2, mk::i16, 96, 96},
    {"mHardwareChannel", 98, 2, mk::u16, 98, 98},
};

// Type 71, VBLEthernetFrame (Ethernet §3.1): fixed part 64 bytes, the whole
// 32-bit structure: 56..59 the pointer slot, 60..63 its tail padding. The
// payload length is 2 bytes wide.
inline constexpr member_row ethernet_frame[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mSourceAddress", 32, 6, mk::bytes, 32, 32},
    {"mChannel", 38, 2, mk::u16, 38, 38},
    {"mDestinationAddress", 40, 6, mk::bytes, 40, 40},
    {"mDir", 46, 2, mk::u16, 46, 46},
    {"mType", 48, 2, mk::u16, 48, 48},
    {"mTPID", 50, 2, mk::u16, 50, 50},
    {"mTCI", 52, 2, mk::u16, 52, 52},
    {"mPayLoadLength", 54, 2, mk::u16, 54, 54},
    {"mPayLoad", 56, 4, mk::pointer, 56, 56},
};
inline constexpr variable_part_row ethernet_frame_parts[] = {
    {"mPayLoad", 54, 2, 1, 56, 56},
};

// Type 102, VBLEthernetRxError (Ethernet §3.5): fixed part 52 bytes, the
// 32-bit structure up to its pointer, no gap. The 2-byte member at 46 is not
// in the document (format-notes §12.2); the frame data length is 2 bytes
// wide.
inline constexpr member_row ethernet_rx_error[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mStructLength", 32, 2, mk::u16, 32, 32},
    {"mChannel", 34, 2, mk::u16, 34, 34},
    {"mDir", 36, 2, mk::u16, 36, 36},
    {"mHardwareChannel", 38, 2, mk::u16, 38, 38},
    {"mFcs", 40, 4, mk::u32, 40, 40},
    {"mFrameDataLength", 44, 2, mk::u16, 44, 44},
    {"reserved_46", 46, 2, mk::reserved, 46, 46},
    {"mError", 48, 4, mk::u32, 48, 48},
    {"mFrameData", 52, 4, mk::pointer, 56, 52},
};
inline constexpr variable_part_row ethernet_rx_error_parts[] = {
    {"mFrameData", 44, 2, 1, 56, 52},
};

// Types 120 and 121, VBLEthernetFrameEx and VBLEthernetFrameForwarded
// (Ethernet §3.6, §3.7; one structure): fixed part 64 bytes, the 32-bit
// structure up to its pointer, no gap; the frame length is 2 bytes wide.
inline constexpr member_row ethernet_frame_ex[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mStructLength", 32, 2, mk::u16, 32, 32},
    {"mFlags", 34, 2, mk::u16, 34, 34},
    {"mChannel", 36, 2, mk::u16, 36, 36},
    {"mHardwareChannel", 38, 2, mk::u16, 38, 38},
    {"mFrameDuration", 40, 8, mk::u64, 40, 40},
    {"mFrameChecksum", 48, 4, mk::u32, 48, 48},
    {"mDir", 52, 2, mk::u16, 52, 52},
    {"mFrameLength", 54, 2, mk::u16, 54, 54},
    {"mFrameHandle", 56, 4, mk::u32, 56, 56},
    {"mReserved", 60, 4, mk::u32, 60, 60},
    {"mFrameData", 64, 4, mk::pointer, 64, 64},
};
inline constexpr variable_part_row ethernet_frame_ex_parts[] = {
    {"mFrameData", 54, 2, 1, 64, 64},
};

// Types 122 and 123, VBLEthernetErrorEx and VBLEthernetErrorForwarded
// (Ethernet §3.8, §3.9; one structure): as 120, the error code at 60 in
// place of the reserved member.
inline constexpr member_row ethernet_error_ex[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mStructLength", 32, 2, mk::u16, 32, 32},
    {"mFlags", 34, 2, mk::u16, 34, 34},
    {"mChannel", 36, 2, mk::u16, 36, 36},
    {"mHardwareChannel", 38, 2, mk::u16, 38, 38},
    {"mFrameDuration", 40, 8, mk::u64, 40, 40},
    {"mFrameChecksum", 48, 4, mk::u32, 48, 48},
    {"mDir", 52, 2, mk::u16, 52, 52},
    {"mFrameLength", 54, 2, mk::u16, 54, 54},
    {"mFrameHandle", 56, 4, mk::u32, 56, 56},
    {"mError", 60, 4, mk::u32, 60, 60},
    {"mFrameData", 64, 4, mk::pointer, 64, 64},
};
inline constexpr variable_part_row ethernet_error_ex_parts[] = {
    {"mFrameData", 54, 2, 1, 64, 64},
};

}  // namespace blfx::detail::layouts

#endif
