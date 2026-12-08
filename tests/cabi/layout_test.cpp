// The sizes, alignments, member offsets, member sizes and member types of the
// binlog-compatible C header's object structures, checked in C++ against the
// measured layouts written out by hand in layout_expected_*.h
// (docs/format-notes.md §17): one CabiLayout.<structure> test each. Like a
// program written for the reference library, it does not define NOMINMAX or
// WIN32_LEAN_AND_MEAN, and it spells every member of every structure in the
// tables, and each structure's tag. Each member's type must be the measured
// type itself (std::is_same), which pins what the sizes cannot see:
// signedness, unsigned int against unsigned long, char against unsigned
// char, and the three pointer kinds (char* for 8-bit text, unsigned char*
// for bytes, wchar_t* for wide text). CabiLayoutMembers.<structure> binds
// each structure, and each nested part, with exactly its measured number of
// direct members (docs/format-notes.md section 17): a structured binding
// needs one name per direct non-static data member, so a member added or
// dropped anywhere, a padding-sized one included, stops the build.
#if defined(NOMINMAX) || defined(WIN32_LEAN_AND_MEAN)
#error "the layout test must compile as a binlog user does"
#endif

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>

// A number the tables give per target: the 64-bit one (Windows x64 and
// Linux x86-64) or the 32-bit Windows one (docs/format-notes.md §20).
#if defined(_WIN32) && !defined(_WIN64)
#define BLFX_LAYOUT_W32(n64, n32) (n32)
#else
#define BLFX_LAYOUT_W32(n64, n32) (n64)
#endif

namespace {

// The declared type of a member (a class member access in decltype names it),
// without needing an object.
#define BLFX_LAYOUT_MEMBER_TYPE(type, member) decltype(std::declval<type&>().member)

// The typedef names the structure of tag <type>_t (a misspelled tag would
// declare another, incomplete structure).
#define BLFX_LAYOUT_STRUCT(type, size, alignment, rows)            \
  TEST(CabiLayout, type) {                                         \
    EXPECT_TRUE((std::is_same_v<type, struct type##_t>)) << "tag"; \
    EXPECT_EQ(sizeof(type), std::size_t{size});                    \
    EXPECT_EQ(alignof(type), std::size_t{alignment});              \
    rows                                                           \
  }
#define BLFX_LAYOUT_NESTED(type, member, offset, size)                                      \
  EXPECT_EQ(offsetof(type, member), std::size_t{offset}) << #member;                       \
  EXPECT_EQ(sizeof(BLFX_LAYOUT_MEMBER_TYPE(type, member)), std::size_t{size}) << #member;
#define BLFX_LAYOUT_MEMBER(type, member, offset, size, member_type) \
  BLFX_LAYOUT_NESTED(type, member, offset, size)                    \
  EXPECT_TRUE((std::is_same_v<BLFX_LAYOUT_MEMBER_TYPE(type, member), member_type>)) << #member;

// A typedef name that names another structure's type itself. Types 120 and
// 122 have the same size and offsets, so only the type identity tells a
// forwarded name that names the wrong one.
#define BLFX_LAYOUT_SAME_TYPE(name, type)               \
  TEST(CabiLayout, name) {                              \
    EXPECT_TRUE((std::is_same_v<name, type>)) << #type; \
    EXPECT_EQ(sizeof(name), sizeof(type));              \
  }

#include "layout_expected_can_general.h"
#include "layout_expected_eth_fr.h"
#include "layout_expected_lin.h"
#include "layout_expected_most_tpdiag.h"

// One name per direct member: BLFX_BIND_<n> is m0, ..., m<n-1>.
#define BLFX_BIND_1 m0
#define BLFX_BIND_2 BLFX_BIND_1, m1
#define BLFX_BIND_3 BLFX_BIND_2, m2
#define BLFX_BIND_4 BLFX_BIND_3, m3
#define BLFX_BIND_5 BLFX_BIND_4, m4
#define BLFX_BIND_6 BLFX_BIND_5, m5
#define BLFX_BIND_7 BLFX_BIND_6, m6
#define BLFX_BIND_8 BLFX_BIND_7, m7
#define BLFX_BIND_9 BLFX_BIND_8, m8
#define BLFX_BIND_10 BLFX_BIND_9, m9
#define BLFX_BIND_11 BLFX_BIND_10, m10
#define BLFX_BIND_12 BLFX_BIND_11, m11
#define BLFX_BIND_13 BLFX_BIND_12, m12
#define BLFX_BIND_14 BLFX_BIND_13, m13
#define BLFX_BIND_15 BLFX_BIND_14, m14
#define BLFX_BIND_16 BLFX_BIND_15, m15
#define BLFX_BIND_17 BLFX_BIND_16, m16
#define BLFX_BIND_18 BLFX_BIND_17, m17
#define BLFX_BIND_19 BLFX_BIND_18, m18
#define BLFX_BIND_20 BLFX_BIND_19, m19
#define BLFX_BIND_21 BLFX_BIND_20, m20
#define BLFX_BIND_22 BLFX_BIND_21, m21
#define BLFX_BIND_23 BLFX_BIND_22, m22
#define BLFX_BIND_24 BLFX_BIND_23, m23
#define BLFX_BIND_25 BLFX_BIND_24, m24
#define BLFX_BIND_(n) BLFX_BIND_##n

// The structure bound with exactly <n> names; a nested part is bound
// through the member, as a value of its own type.
#define BLFX_LAYOUT_ARITY(type, n)                  \
  TEST(CabiLayoutMembers, type) {                   \
    type value{};                                   \
    [[maybe_unused]] auto& [BLFX_BIND_(n)] = value; \
    SUCCEED();                                      \
  }
#define BLFX_LAYOUT_PART_ARITY(name, type, part, n)       \
  TEST(CabiLayoutMembers, name) {                         \
    type value{};                                         \
    [[maybe_unused]] auto& [BLFX_BIND_(n)] = value.part;  \
    SUCCEED();                                            \
  }

// The measured number of direct members of each structure, in the order of
// layout_expected_can_general.h, layout_expected_eth_fr.h,
// layout_expected_lin.h and layout_expected_most_tpdiag.h.
BLFX_LAYOUT_ARITY(VBLCANFDExtFrameData, 2)
BLFX_LAYOUT_ARITY(VBLCANMessage, 6)
BLFX_LAYOUT_ARITY(VBLCANMessage2, 10)
BLFX_LAYOUT_ARITY(VBLCANFDMessage, 12)
BLFX_LAYOUT_ARITY(VBLCANFDMessage64, 18)
BLFX_LAYOUT_ARITY(VBLCANErrorFrame, 3)
BLFX_LAYOUT_ARITY(VBLCANErrorFrameExt, 13)
BLFX_LAYOUT_ARITY(VBLCANFDErrorFrame64, 21)
BLFX_LAYOUT_ARITY(VBLCANOverloadFrame, 3)
BLFX_LAYOUT_ARITY(VBLCANDriverStatistic, 9)
BLFX_LAYOUT_ARITY(VBLCANDriverError, 5)
BLFX_LAYOUT_ARITY(VBLCANDriverErrorExt, 10)
BLFX_LAYOUT_ARITY(VBLCANDriverHwSync, 4)
BLFX_LAYOUT_ARITY(VBLCANSettingsChanged, 4)
BLFX_LAYOUT_ARITY(VBLEnvironmentVariable, 5)
BLFX_LAYOUT_ARITY(VBLSystemVariable, 8)
BLFX_LAYOUT_ARITY(VBLGPSEvent, 9)
BLFX_LAYOUT_ARITY(VBLWlanFrame, 9)
BLFX_LAYOUT_ARITY(VBLWlanStatistic, 9)
BLFX_LAYOUT_ARITY(VBLTriggerCondition, 3)
BLFX_LAYOUT_ARITY(VBLAppTrigger, 6)
BLFX_LAYOUT_ARITY(VBLAppText, 5)
BLFX_LAYOUT_ARITY(VBLEventComment, 4)
BLFX_LAYOUT_ARITY(VBLGlobalMarker, 11)
BLFX_LAYOUT_ARITY(VBLAfdxFrame, 13)
BLFX_LAYOUT_ARITY(VBLAfdxStatistic, 16)
BLFX_LAYOUT_ARITY(VBLAfdxBusStatistic, 19)
BLFX_LAYOUT_ARITY(VBLAfdxLineStatus, 10)
BLFX_LAYOUT_ARITY(VBLAfdxStatus, 4)
BLFX_LAYOUT_ARITY(VBLAfdxErrorEvent, 6)
BLFX_LAYOUT_ARITY(VBLA429Message, 14)
BLFX_LAYOUT_ARITY(VBLA429Error, 7)
BLFX_LAYOUT_ARITY(VBLA429Status, 8)
BLFX_LAYOUT_ARITY(VBLA429BusStatistic, 18)
BLFX_LAYOUT_ARITY(VBLTestStructure, 12)
BLFX_LAYOUT_ARITY(VBLDataLostBegin, 2)
BLFX_LAYOUT_ARITY(VBLDataLostEnd, 4)
BLFX_LAYOUT_ARITY(VBLWaterMarkEvent, 2)
BLFX_LAYOUT_ARITY(VBLTunnelProtocolDecoderEvent, 6)
BLFX_LAYOUT_ARITY(VBLVideoSync, 2)
BLFX_LAYOUT_ARITY(VBLCANXLBitTimingData, 2)
BLFX_LAYOUT_ARITY(VBLCANXLChannelFrame, 3)
BLFX_LAYOUT_ARITY(VBLCANXLChannelErrorFrame, 3)
BLFX_LAYOUT_PART_ARITY(VBLTriggerConditionStatic, VBLTriggerCondition, mStatic, 3)
BLFX_LAYOUT_PART_ARITY(VBLTriggerConditionDynamic, VBLTriggerCondition, mDynamic, 2)
BLFX_LAYOUT_PART_ARITY(VBLCANXLChannelFrameStatic, VBLCANXLChannelFrame, mStatic, 22)
BLFX_LAYOUT_PART_ARITY(VBLCANXLChannelFrameDynamic, VBLCANXLChannelFrame, mDynamic, 1)
BLFX_LAYOUT_PART_ARITY(VBLCANXLChannelErrorFrameStatic, VBLCANXLChannelErrorFrame, mStatic, 24)
BLFX_LAYOUT_PART_ARITY(VBLCANXLChannelErrorFrameDynamic, VBLCANXLChannelErrorFrame, mDynamic, 1)
BLFX_LAYOUT_ARITY(VBLEthernetFrame, 10)
BLFX_LAYOUT_ARITY(VBLEthernetStatus, 13)
BLFX_LAYOUT_ARITY(VBLEthernetPhyState, 6)
BLFX_LAYOUT_ARITY(VBLEthernetStatistic, 11)
BLFX_LAYOUT_ARITY(VBLMacsecStatus, 8)
BLFX_LAYOUT_ARITY(VBL10BaseT1SStatus, 4)
BLFX_LAYOUT_ARITY(VBL10BaseT1SStatistic, 5)
BLFX_LAYOUT_ARITY(VBL10BaseT1SCycleStatistic, 9)
BLFX_LAYOUT_ARITY(VBLEthernetRxError, 10)
BLFX_LAYOUT_ARITY(VBLEthernetFrameEx, 12)
BLFX_LAYOUT_ARITY(VBLEthernetErrorEx, 12)
BLFX_LAYOUT_ARITY(VBLFLEXRAYData, 10)
BLFX_LAYOUT_ARITY(VBLFLEXRAYSync, 11)
BLFX_LAYOUT_ARITY(VBLFLEXRAYStatusEvent, 8)
BLFX_LAYOUT_ARITY(VBLFLEXRAYV6StartCycleEvent, 10)
BLFX_LAYOUT_ARITY(VBLFLEXRAYV6Message, 17)
BLFX_LAYOUT_ARITY(VBLFLEXRAYVFrReceiveMsg, 18)
BLFX_LAYOUT_ARITY(VBLFLEXRAYVFrReceiveMsgEx, 25)
BLFX_LAYOUT_ARITY(VBLFLEXRAYVFrStartCycle, 13)
BLFX_LAYOUT_ARITY(VBLFLEXRAYVFrStatus, 12)
BLFX_LAYOUT_ARITY(VBLFLEXRAYVFrError, 10)
BLFX_LAYOUT_ARITY(VBLLINBusEvent, 4)
BLFX_LAYOUT_ARITY(VBLLINSynchFieldEvent, 3)
BLFX_LAYOUT_ARITY(VBLLINMessageDescriptor, 7)
BLFX_LAYOUT_ARITY(VBLLINDatabyteTimestampEvent, 2)
BLFX_LAYOUT_ARITY(VBLLINMessage, 12)
BLFX_LAYOUT_ARITY(VBLLINCRCError, 12)
BLFX_LAYOUT_ARITY(VBLLINReceiveError, 12)
BLFX_LAYOUT_ARITY(VBLLINSendError, 8)
BLFX_LAYOUT_ARITY(VBLLINSyncError, 4)
BLFX_LAYOUT_ARITY(VBLLINWakeupEvent, 4)
BLFX_LAYOUT_ARITY(VBLLINSpikeEvent, 3)
BLFX_LAYOUT_ARITY(VBLLINLongDomSignalEvent, 4)
BLFX_LAYOUT_ARITY(VBLLINStatisticEvent, 8)
BLFX_LAYOUT_ARITY(VBLLINMessage2, 16)
BLFX_LAYOUT_ARITY(VBLLINCRCError2, 14)
BLFX_LAYOUT_ARITY(VBLLINReceiveError2, 16)
BLFX_LAYOUT_ARITY(VBLLINSendError2, 10)
BLFX_LAYOUT_ARITY(VBLLINSyncError2, 3)
BLFX_LAYOUT_ARITY(VBLLINWakeupEvent2, 6)
BLFX_LAYOUT_ARITY(VBLLINSpikeEvent2, 5)
BLFX_LAYOUT_ARITY(VBLLINLongDomSignalEvent2, 5)
BLFX_LAYOUT_ARITY(VBLLINDLCInfo, 4)
BLFX_LAYOUT_ARITY(VBLLINChecksumInfo, 4)
BLFX_LAYOUT_ARITY(VBLLINSlaveTimeout, 5)
BLFX_LAYOUT_ARITY(VBLLINSchedulerModeChange, 7)
BLFX_LAYOUT_ARITY(VBLLINBaudrateEvent, 4)
BLFX_LAYOUT_ARITY(VBLLINSleepModeEvent, 4)
BLFX_LAYOUT_ARITY(VBLLINUnexpectedWakeup, 5)
BLFX_LAYOUT_ARITY(VBLLINShortOrSlowResponse, 7)
BLFX_LAYOUT_ARITY(VBLLINDisturbanceEvent, 9)
BLFX_LAYOUT_ARITY(VBLLINShortOrSlowResponse2, 9)
BLFX_LAYOUT_ARITY(VBLMOSTSpy, 14)
BLFX_LAYOUT_ARITY(VBLMOSTCtrl, 13)
BLFX_LAYOUT_ARITY(VBLMOSTLightLock, 3)
BLFX_LAYOUT_ARITY(VBLMOSTStatistic, 6)
BLFX_LAYOUT_ARITY(VBLMOSTPkt, 15)
BLFX_LAYOUT_ARITY(VBLMOSTPkt2, 15)
BLFX_LAYOUT_ARITY(VBLMOSTHWMode, 5)
BLFX_LAYOUT_ARITY(VBLMOSTReg, 9)
BLFX_LAYOUT_ARITY(VBLMOSTGenReg, 9)
BLFX_LAYOUT_ARITY(VBLMOSTNetState, 5)
BLFX_LAYOUT_ARITY(VBLMOSTDataLost, 8)
BLFX_LAYOUT_ARITY(VBLMOSTTrigger, 7)
BLFX_LAYOUT_ARITY(VBLMOSTStatisticEx, 5)
BLFX_LAYOUT_ARITY(VBLMOSTTxLight, 3)
BLFX_LAYOUT_ARITY(VBLMOSTAllocTab, 4)
BLFX_LAYOUT_ARITY(VBLMOSTStress, 5)
BLFX_LAYOUT_ARITY(VBLMOST150Message, 17)
BLFX_LAYOUT_ARITY(VBLMOST150Pkt, 17)
BLFX_LAYOUT_ARITY(VBLMOSTEthernetPkt, 16)
BLFX_LAYOUT_ARITY(VBLMOST150MessageFragment, 16)
BLFX_LAYOUT_ARITY(VBLMOST150PktFragment, 16)
BLFX_LAYOUT_ARITY(VBLMOSTEthernetPktFragment, 15)
BLFX_LAYOUT_ARITY(VBLMOSTSystemEvent, 5)
BLFX_LAYOUT_ARITY(VBLMOST150AllocTab, 6)
BLFX_LAYOUT_ARITY(VBLMOST50Message, 17)
BLFX_LAYOUT_ARITY(VBLMOST50Pkt, 17)
BLFX_LAYOUT_ARITY(VBLMOSTEcl, 5)
BLFX_LAYOUT_ARITY(VBLDiagRequestInterpretation, 10)

}  // namespace
