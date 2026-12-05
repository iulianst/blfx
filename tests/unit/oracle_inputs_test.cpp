// The differential test's inputs (tests/support/oracle_inputs.hpp), checked
// in the default build, where the differential test itself is not built.
//
// 1. Every object that test hands to the other library's read calls passes
//    blfx's object check for the C interface's sized read
//    (docs/format-notes.md §18): read from a file holding it, after a peek,
//    with its structure's size + 64, it returns 1. An object that fails the
//    check is one the reference library reads past, and its type-118 cases
//    corrupt that library's heap: such an object must never reach it.
// 2. Every header time case compared with the Linux library lies where its
//    arithmetic and the Windows library's agree (docs/format-notes.md §3):
//    the predicate below is written here from that rule, by hand, and shares
//    nothing with the list or with blfx's own computation. A case closed
//    with no object is never compared.
// 3. The pointer members of every listed object (the slots that test skips
//    when it compares two reads, and follows to the parts) are those of the
//    structure binlog_compat.h declares for its type: offsets, length
//    widths and units taken from the structures here with offsetof.
// 4. Every type-118 object that test hands to the libraries holds its text
//    at this platform's wchar_t width, the only width the platform's library
//    reads (docs/format-notes.md §14).
// 5. Every memory form that test hands to the other library's write carries
//    the size field that writer takes (docs/format-notes.md §18): the
//    object's size on disk for types 71, 78, 83, 92, 102, 120 to 123 and
//    128, else the structure's size plus its parts' bytes in memory, both
//    computed here from the structures' sizeof and offsetof and the
//    object's length members.
// 6. The alignment gaps that test skips when it compares two reads are
//    exactly the bytes of the structure that belong to no member: every
//    member (pointers included) taken here with offsetof and sizeof.
#include "oracle_inputs.hpp"

#include "../cabi/cabi_files.hpp"
#include "blf_builder.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace oracle = blfx::test::oracle;

constexpr std::uint32_t read_mode = 0x80000000u;  // GENERIC_READ

std::uint64_t le(const std::vector<std::byte>& b, std::size_t at, std::size_t width) {
  std::uint64_t v = 0;
  for (std::size_t i = 0; i < width; ++i) {
    v |= std::uint64_t{std::to_integer<std::uint8_t>(b.at(at + i))} << (8 * i);
  }
  return v;
}

// ---------------------------------------------------------------------------
// The pointer members of binlog_compat.h's structures, by type: each
// pointer's offset, its length member's offset and width, and the size of
// the unit it points to.

// The pointer member `ptr` of `S`, counted by its member `len`.
#define BLFX_SLOT(S, ptr, len)                                                                   \
  oracle::pointer_slot {                                                                         \
    offsetof(S, ptr), offsetof(S, len), sizeof(std::declval<S&>().len), sizeof(*std::declval<S&>().ptr) \
  }
#define BLFX_LAYOUT(T, ...) \
  expected_layout { sizeof(T), { __VA_ARGS__ } }

struct expected_layout {
  std::size_t memory_size;
  std::vector<oracle::pointer_slot> pointers;
};

std::map<std::uint32_t, expected_layout> expected_layouts() {
  using trigger_static = decltype(VBLTriggerCondition::mStatic);
  using trigger_dynamic = decltype(VBLTriggerCondition::mDynamic);
  constexpr std::size_t static_at = offsetof(VBLTriggerCondition, mStatic);
  constexpr std::size_t dynamic_at = offsetof(VBLTriggerCondition, mDynamic);
  std::map<std::uint32_t, expected_layout> m;
  for (const std::uint32_t t : {6u, 7u, 8u, 9u}) {
    m[t] = BLFX_LAYOUT(VBLEnvironmentVariable, BLFX_SLOT(VBLEnvironmentVariable, mName, mNameLength),
                       BLFX_SLOT(VBLEnvironmentVariable, mData, mDataLength));
  }
  m[32] = BLFX_LAYOUT(VBLMOSTPkt, BLFX_SLOT(VBLMOSTPkt, mPktData, mPktDataLength));
  m[33] = BLFX_LAYOUT(VBLMOSTPkt2, BLFX_SLOT(VBLMOSTPkt2, mPktData, mPktDataLength));
  m[65] = BLFX_LAYOUT(VBLAppText, BLFX_SLOT(VBLAppText, mText, mTextLength));
  m[69] = BLFX_LAYOUT(VBLMOSTAllocTab, BLFX_SLOT(VBLMOSTAllocTab, mTableData, mLength));
  m[71] = BLFX_LAYOUT(VBLEthernetFrame, BLFX_SLOT(VBLEthernetFrame, mPayLoad, mPayLoadLength));
  m[72] = BLFX_LAYOUT(VBLSystemVariable, BLFX_SLOT(VBLSystemVariable, mName, mNameLength),
                      BLFX_SLOT(VBLSystemVariable, mData, mDataLength));
  m[76] = BLFX_LAYOUT(VBLMOST150Message, BLFX_SLOT(VBLMOST150Message, mMsg, mMsgLen));
  m[77] = BLFX_LAYOUT(VBLMOST150Pkt, BLFX_SLOT(VBLMOST150Pkt, mPktData, mPktDataLength));
  m[78] = BLFX_LAYOUT(VBLMOSTEthernetPkt, BLFX_SLOT(VBLMOSTEthernetPkt, mPktData, mPktDataLength));
  m[79] = BLFX_LAYOUT(VBLMOST150MessageFragment, BLFX_SLOT(VBLMOST150MessageFragment, mFirstData, mFirstDataLen));
  m[80] = BLFX_LAYOUT(VBLMOST150PktFragment, BLFX_SLOT(VBLMOST150PktFragment, mFirstData, mFirstDataLen));
  m[81] = BLFX_LAYOUT(VBLMOSTEthernetPktFragment,
                      BLFX_SLOT(VBLMOSTEthernetPktFragment, mFirstData, mFirstDataLen));
  m[83] = BLFX_LAYOUT(VBLMOST150AllocTab, BLFX_SLOT(VBLMOST150AllocTab, mTableData, mLength));
  m[84] = BLFX_LAYOUT(VBLMOST50Message, BLFX_SLOT(VBLMOST50Message, mMsg, mMsgLen));
  m[85] = BLFX_LAYOUT(VBLMOST50Pkt, BLFX_SLOT(VBLMOST50Pkt, mPktData, mPktDataLength));
  m[92] = BLFX_LAYOUT(VBLEventComment, BLFX_SLOT(VBLEventComment, mText, mTextLength));
  m[93] = BLFX_LAYOUT(VBLWlanFrame, BLFX_SLOT(VBLWlanFrame, mFrameData, mFrameLength));
  m[96] = BLFX_LAYOUT(VBLGlobalMarker, BLFX_SLOT(VBLGlobalMarker, mGroupName, mGroupNameLength),
                      BLFX_SLOT(VBLGlobalMarker, mMarkerName, mMarkerNameLength),
                      BLFX_SLOT(VBLGlobalMarker, mDescription, mDescriptionLength));
  m[97] = BLFX_LAYOUT(VBLAfdxFrame, BLFX_SLOT(VBLAfdxFrame, mPayLoad, mPayLoadLength));
  m[102] = BLFX_LAYOUT(VBLEthernetRxError, BLFX_SLOT(VBLEthernetRxError, mFrameData, mFrameDataLength));
  m[118] = BLFX_LAYOUT(VBLTestStructure,
                       BLFX_SLOT(VBLTestStructure, mExecutingObjectName, mExecutingObjectNameLength),
                       BLFX_SLOT(VBLTestStructure, mName, mNameLength),
                       BLFX_SLOT(VBLTestStructure, mText, mTextLength));
  m[119] = BLFX_LAYOUT(VBLDiagRequestInterpretation,
                       BLFX_SLOT(VBLDiagRequestInterpretation, mEcuQualifier, mEcuQualifierLength),
                       BLFX_SLOT(VBLDiagRequestInterpretation, mVariantQualifier, mVariantQualifierLength),
                       BLFX_SLOT(VBLDiagRequestInterpretation, mServiceQualifier, mServiceQualifierLength));
  for (const std::uint32_t t : {120u, 121u}) {
    m[t] = BLFX_LAYOUT(VBLEthernetFrameEx, BLFX_SLOT(VBLEthernetFrameEx, mFrameData, mFrameLength));
  }
  for (const std::uint32_t t : {122u, 123u}) {
    m[t] = BLFX_LAYOUT(VBLEthernetErrorEx, BLFX_SLOT(VBLEthernetErrorEx, mFrameData, mFrameLength));
  }
  // Type 128's lengths and pointers sit in two nested structures: each
  // slot's offset is the nested structure's plus the member's.
  const auto trigger = [&](std::size_t ptr, std::size_t len, std::size_t width, std::size_t unit) {
    return oracle::pointer_slot{dynamic_at + ptr, static_at + len, width, unit};
  };
  m[128] = BLFX_LAYOUT(
      VBLTriggerCondition,
      trigger(offsetof(trigger_dynamic, mTriggerBlockName), offsetof(trigger_static, mTriggerBlockNameLength),
              sizeof(std::declval<trigger_static&>().mTriggerBlockNameLength),
              sizeof(*std::declval<trigger_dynamic&>().mTriggerBlockName)),
      trigger(offsetof(trigger_dynamic, mTriggerCondition), offsetof(trigger_static, mTriggerConditionLength),
              sizeof(std::declval<trigger_static&>().mTriggerConditionLength),
              sizeof(*std::declval<trigger_dynamic&>().mTriggerCondition)));
  return m;
}

#undef BLFX_SLOT
#undef BLFX_LAYOUT

// ---------------------------------------------------------------------------
// Every member of binlog_compat.h's structures that hold pointers, by type:
// its offset and size (a header or a nested structure as one member).

struct member_span {
  std::size_t at;
  std::size_t size;
};

#define BLFX_M(S, m) \
  member_span { offsetof(S, m), sizeof(std::declval<S&>().m) }

struct expected_members {
  std::size_t memory_size;
  std::vector<member_span> members;
};

std::map<std::uint32_t, expected_members> expected_member_lists() {
  std::map<std::uint32_t, expected_members> m;
  using EV = VBLEnvironmentVariable;
  for (const std::uint32_t t : {6u, 7u, 8u, 9u}) {
    m[t] = {sizeof(EV), {BLFX_M(EV, mHeader), BLFX_M(EV, mNameLength), BLFX_M(EV, mDataLength), BLFX_M(EV, mName),
                         BLFX_M(EV, mData)}};
  }
  using P1 = VBLMOSTPkt;
  m[32] = {sizeof(P1),
           {BLFX_M(P1, mHeader), BLFX_M(P1, mChannel), BLFX_M(P1, mDir), BLFX_M(P1, mDummy1),
            BLFX_M(P1, mSourceAdr), BLFX_M(P1, mDestAdr), BLFX_M(P1, mArbitration), BLFX_M(P1, mTimeRes),
            BLFX_M(P1, mQuadsToFollow), BLFX_M(P1, mCRC), BLFX_M(P1, mPriority), BLFX_M(P1, mTransferType),
            BLFX_M(P1, mState), BLFX_M(P1, mPktDataLength), BLFX_M(P1, mPktData)}};
  using P2 = VBLMOSTPkt2;
  m[33] = {sizeof(P2),
           {BLFX_M(P2, mHeader), BLFX_M(P2, mChannel), BLFX_M(P2, mDir), BLFX_M(P2, mDummy1),
            BLFX_M(P2, mSourceAdr), BLFX_M(P2, mDestAdr), BLFX_M(P2, mArbitration), BLFX_M(P2, mTimeRes),
            BLFX_M(P2, mQuadsToFollow), BLFX_M(P2, mCRC), BLFX_M(P2, mPriority), BLFX_M(P2, mTransferType),
            BLFX_M(P2, mState), BLFX_M(P2, mPktDataLength), BLFX_M(P2, mPktData)}};
  using AT = VBLAppText;
  m[65] = {sizeof(AT), {BLFX_M(AT, mHeader), BLFX_M(AT, mSource), BLFX_M(AT, mReserved), BLFX_M(AT, mTextLength),
                        BLFX_M(AT, mText)}};
  using MA = VBLMOSTAllocTab;
  m[69] = {sizeof(MA), {BLFX_M(MA, mHeader), BLFX_M(MA, mChannel), BLFX_M(MA, mLength), BLFX_M(MA, mTableData)}};
  using EF = VBLEthernetFrame;
  m[71] = {sizeof(EF),
           {BLFX_M(EF, mHeader), BLFX_M(EF, mSourceAddress), BLFX_M(EF, mChannel), BLFX_M(EF, mDestinationAddress),
            BLFX_M(EF, mDir), BLFX_M(EF, mType), BLFX_M(EF, mTPID), BLFX_M(EF, mTCI), BLFX_M(EF, mPayLoadLength),
            BLFX_M(EF, mPayLoad)}};
  using SV = VBLSystemVariable;
  m[72] = {sizeof(SV),
           {BLFX_M(SV, mHeader), BLFX_M(SV, mType), BLFX_M(SV, mRepresentation), BLFX_M(SV, mReserved),
            BLFX_M(SV, mNameLength), BLFX_M(SV, mDataLength), BLFX_M(SV, mName), BLFX_M(SV, mData)}};
  // 76, 77, 84 and 85: the same shape, the last two members named apart.
#define BLFX_MOST_MESSAGE(S, len, ptr, a, b, c, d)                                                          \
  expected_members {                                                                                        \
    sizeof(S), {                                                                                            \
      BLFX_M(S, mHeader), BLFX_M(S, mChannel), BLFX_M(S, mDir), BLFX_M(S, mDummy1), BLFX_M(S, mSourceAdr),  \
          BLFX_M(S, mDestAdr), BLFX_M(S, mTransferType), BLFX_M(S, mState), BLFX_M(S, mAckNack),            \
          BLFX_M(S, mDummy2), BLFX_M(S, mCRC), BLFX_M(S, a), BLFX_M(S, b), BLFX_M(S, c), BLFX_M(S, d),      \
          BLFX_M(S, len), BLFX_M(S, ptr)                                                                    \
    }                                                                                                       \
  }
  m[76] = BLFX_MOST_MESSAGE(VBLMOST150Message, mMsgLen, mMsg, mPAck, mCAck, mPriority, mPIndex);
  m[77] = BLFX_MOST_MESSAGE(VBLMOST150Pkt, mPktDataLength, mPktData, mPAck, mCAck, mPriority, mPIndex);
  m[84] = BLFX_MOST_MESSAGE(VBLMOST50Message, mMsgLen, mMsg, mDummy3, mDummy4, mPriority, mDummy5);
  m[85] = BLFX_MOST_MESSAGE(VBLMOST50Pkt, mPktDataLength, mPktData, mDummy3, mDummy4, mPriority, mDummy5);
#undef BLFX_MOST_MESSAGE
  using ME = VBLMOSTEthernetPkt;
  m[78] = {sizeof(ME),
           {BLFX_M(ME, mHeader), BLFX_M(ME, mChannel), BLFX_M(ME, mDir), BLFX_M(ME, mDummy1),
            BLFX_M(ME, mSourceMacAdr), BLFX_M(ME, mDestMacAdr), BLFX_M(ME, mTransferType), BLFX_M(ME, mState),
            BLFX_M(ME, mAckNack), BLFX_M(ME, mDummy2), BLFX_M(ME, mCRC), BLFX_M(ME, mPAck), BLFX_M(ME, mCAck),
            BLFX_M(ME, mDummy3), BLFX_M(ME, mPktDataLength), BLFX_M(ME, mPktData)}};
#define BLFX_MOST_FRAGMENT(S)                                                                                 \
  expected_members {                                                                                          \
    sizeof(S), {                                                                                              \
      BLFX_M(S, mHeader), BLFX_M(S, mChannel), BLFX_M(S, mDummy1), BLFX_M(S, mAckNack), BLFX_M(S, mValidMask), \
          BLFX_M(S, mSourceAdr), BLFX_M(S, mDestAdr), BLFX_M(S, mPAck), BLFX_M(S, mCAck),                     \
          BLFX_M(S, mPriority), BLFX_M(S, mPIndex), BLFX_M(S, mCRC), BLFX_M(S, mDataLen),                     \
          BLFX_M(S, mDataLenAnnounced), BLFX_M(S, mFirstDataLen), BLFX_M(S, mFirstData)                       \
    }                                                                                                         \
  }
  m[79] = BLFX_MOST_FRAGMENT(VBLMOST150MessageFragment);
  m[80] = BLFX_MOST_FRAGMENT(VBLMOST150PktFragment);
#undef BLFX_MOST_FRAGMENT
  using MF = VBLMOSTEthernetPktFragment;
  m[81] = {sizeof(MF),
           {BLFX_M(MF, mHeader), BLFX_M(MF, mChannel), BLFX_M(MF, mDummy1), BLFX_M(MF, mAckNack),
            BLFX_M(MF, mValidMask), BLFX_M(MF, mSourceMacAdr), BLFX_M(MF, mDestMacAdr), BLFX_M(MF, mPAck),
            BLFX_M(MF, mCAck), BLFX_M(MF, mDummy2), BLFX_M(MF, mCRC), BLFX_M(MF, mDataLen),
            BLFX_M(MF, mDataLenAnnounced), BLFX_M(MF, mFirstDataLen), BLFX_M(MF, mFirstData)}};
  using M3 = VBLMOST150AllocTab;
  m[83] = {sizeof(M3), {BLFX_M(M3, mHeader), BLFX_M(M3, mChannel), BLFX_M(M3, mEventModeFlags),
                        BLFX_M(M3, mFreeBytes), BLFX_M(M3, mLength), BLFX_M(M3, mTableData)}};
  using EC = VBLEventComment;
  m[92] = {sizeof(EC),
           {BLFX_M(EC, mHeader), BLFX_M(EC, mCommentedEventType), BLFX_M(EC, mTextLength), BLFX_M(EC, mText)}};
  using WF = VBLWlanFrame;
  m[93] = {sizeof(WF),
           {BLFX_M(WF, mHeader), BLFX_M(WF, mChannel), BLFX_M(WF, mFlags), BLFX_M(WF, mDir),
            BLFX_M(WF, mRadioChannel), BLFX_M(WF, mSignalStrength), BLFX_M(WF, mSignalQuality),
            BLFX_M(WF, mFrameLength), BLFX_M(WF, mFrameData)}};
  using GM = VBLGlobalMarker;
  m[96] = {sizeof(GM),
           {BLFX_M(GM, mHeader), BLFX_M(GM, mCommentedEventType), BLFX_M(GM, mForegroundColor),
            BLFX_M(GM, mBackgroundColor), BLFX_M(GM, mIsRelocatable), BLFX_M(GM, mGroupNameLength),
            BLFX_M(GM, mMarkerNameLength), BLFX_M(GM, mDescriptionLength), BLFX_M(GM, mGroupName),
            BLFX_M(GM, mMarkerName), BLFX_M(GM, mDescription)}};
  using AF = VBLAfdxFrame;
  m[97] = {sizeof(AF),
           {BLFX_M(AF, mHeader), BLFX_M(AF, mSourceAddress), BLFX_M(AF, mChannel), BLFX_M(AF, mDestinationAddress),
            BLFX_M(AF, mDir), BLFX_M(AF, mType), BLFX_M(AF, mTPID), BLFX_M(AF, mTCI), BLFX_M(AF, mEthChannel),
            BLFX_M(AF, mAfdxFlags), BLFX_M(AF, mBAGusec), BLFX_M(AF, mPayLoadLength), BLFX_M(AF, mPayLoad)}};
  using RX = VBLEthernetRxError;
  m[102] = {sizeof(RX),
            {BLFX_M(RX, mHeader), BLFX_M(RX, mStructLength), BLFX_M(RX, mChannel), BLFX_M(RX, mDir),
             BLFX_M(RX, mHardwareChannel), BLFX_M(RX, mFcs), BLFX_M(RX, mFrameDataLength), BLFX_M(RX, mReserved2),
             BLFX_M(RX, mError), BLFX_M(RX, mFrameData)}};
  using TS = VBLTestStructure;
  m[118] = {sizeof(TS),
            {BLFX_M(TS, mHeader), BLFX_M(TS, mExecutingObjectIdentity), BLFX_M(TS, mType), BLFX_M(TS, mUniqueNo),
             BLFX_M(TS, mAction), BLFX_M(TS, mResult), BLFX_M(TS, mExecutingObjectNameLength),
             BLFX_M(TS, mNameLength), BLFX_M(TS, mTextLength), BLFX_M(TS, mExecutingObjectName), BLFX_M(TS, mName),
             BLFX_M(TS, mText)}};
  using DR = VBLDiagRequestInterpretation;
  m[119] = {sizeof(DR),
            {BLFX_M(DR, mHeader), BLFX_M(DR, mDiagDescriptionHandle), BLFX_M(DR, mDiagVariantHandle),
             BLFX_M(DR, mDiagServiceHandle), BLFX_M(DR, mEcuQualifierLength), BLFX_M(DR, mVariantQualifierLength),
             BLFX_M(DR, mServiceQualifierLength), BLFX_M(DR, mEcuQualifier), BLFX_M(DR, mVariantQualifier),
             BLFX_M(DR, mServiceQualifier)}};
#define BLFX_FRAME_EX(S, last)                                                                                \
  expected_members {                                                                                          \
    sizeof(S), {                                                                                              \
      BLFX_M(S, mHeader), BLFX_M(S, mStructLength), BLFX_M(S, mFlags), BLFX_M(S, mChannel),                   \
          BLFX_M(S, mHardwareChannel), BLFX_M(S, mFrameDuration), BLFX_M(S, mFrameChecksum), BLFX_M(S, mDir), \
          BLFX_M(S, mFrameLength), BLFX_M(S, mFrameHandle), BLFX_M(S, last), BLFX_M(S, mFrameData)            \
    }                                                                                                         \
  }
  m[120] = m[121] = BLFX_FRAME_EX(VBLEthernetFrameEx, mReserved);
  m[122] = m[123] = BLFX_FRAME_EX(VBLEthernetErrorEx, mError);
#undef BLFX_FRAME_EX
  using TC = VBLTriggerCondition;
  m[128] = {sizeof(TC), {BLFX_M(TC, mHeader), BLFX_M(TC, mStatic), BLFX_M(TC, mDynamic)}};
  return m;
}

#undef BLFX_M

// The file of `objects` in one stored container, each followed by its pad.
std::vector<std::byte> file_of(const std::vector<oracle::object_entry>& objects) {
  std::vector<std::byte> stream;
  for (const auto& o : objects) {
    blfx::test::append(stream, o.bytes, o.pad);
  }
  blfx::test::blf_builder b;
  b.container(stream);
  return b.bytes();
}

// ---------------------------------------------------------------------------
// The agreement range of the two libraries' header time arithmetic: the
// start passes the start check and falls on a day after 1601-01-01; the
// offset in nanoseconds is the raw value x 10000 (flags bit 0; no product
// past 2^64 - 1), else the raw value (bit 1), else 0, and 0 for a last
// object shorter than 32 bytes (the other library is given zeros past it);
// the offset is below 2^63 (not negative taken as signed), and the offset
// plus the start's nanoseconds since 1970-01-01 lies in [0, 2^63).

bool leap(unsigned y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

unsigned month_days(unsigned y, unsigned m) {
  static const unsigned days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return m == 2 && leap(y) ? 29u : days[m - 1];
}

bool start_passes(const oracle::start_time& s) {
  return s.year >= 1601 && s.year <= 30827 && s.month >= 1 && s.month <= 12 && s.day >= 1 &&
         s.day <= month_days(s.year, s.month) && s.hour <= 23 && s.minute <= 59 && s.second <= 59 &&
         s.millisecond <= 999;
}

// Days from 1970-01-01 to the date, counted year by year and month by month.
std::int64_t days_since_1970(unsigned y, unsigned m, unsigned d) {
  std::int64_t days = 0;
  for (unsigned year = 1970; year < y; ++year) {
    days += leap(year) ? 366 : 365;
  }
  for (unsigned year = y; year < 1970; ++year) {
    days -= leap(year) ? 366 : 365;
  }
  for (unsigned month = 1; month < m; ++month) {
    days += month_days(y, month);
  }
  return days + static_cast<std::int64_t>(d) - 1;
}

bool linux_agrees(const oracle::header_time_case& c) {
  if (!c.has_object || !start_passes(c.start)) {
    return false;
  }
  if (c.start.year == 1601 && c.start.month == 1 && c.start.day == 1) {
    return false;
  }
  constexpr std::uint64_t max64 = std::numeric_limits<std::uint64_t>::max();
  std::uint64_t offset = 0;
  if (c.last_size >= 32) {
    if ((c.flags & 1u) != 0) {
      if (c.raw > max64 / 10000) {
        return false;  // the x 10000 product passes 64 bits
      }
      offset = c.raw * 10000;
    } else if ((c.flags & 2u) != 0) {
      offset = c.raw;
    }
  }
  constexpr std::uint64_t two_63 = std::uint64_t{1} << 63;
  if (offset >= two_63) {
    return false;  // negative taken as signed
  }
  const std::int64_t start_ms = days_since_1970(c.start.year, c.start.month, c.start.day) * 86400000 +
                                std::int64_t{c.start.hour} * 3600000 + std::int64_t{c.start.minute} * 60000 +
                                std::int64_t{c.start.second} * 1000 + std::int64_t{c.start.millisecond};
  constexpr std::uint64_t ns_per_ms = 1000000;
  if (start_ms >= 0) {
    const auto m = static_cast<std::uint64_t>(start_ms);
    if (m > max64 / ns_per_ms || m * ns_per_ms >= two_63) {
      return false;
    }
    return offset < two_63 - m * ns_per_ms;
  }
  const auto m = static_cast<std::uint64_t>(-start_ms);
  if (m > max64 / ns_per_ms) {
    return false;
  }
  const std::uint64_t before = m * ns_per_ms;
  return offset >= before && offset - before < two_63;  // on or after 1970-01-01, below 2^63
}

}  // namespace

TEST(OracleInputs, NoRefusedCaseReachesBinlog) {
  const auto files = oracle::oracle_files();
  ASSERT_FALSE(files.empty());
  blfx::test::scratch_dir dir;
  std::size_t checked = 0;
  for (const auto& f : files) {
    SCOPED_TRACE(f.name);
    ASSERT_FALSE(f.objects.empty());
    const auto path = dir / (f.name + ".blf").c_str();
    blfx::test::write_file(path, file_of(f.objects));
    BLHANDLE h = BLCreateFile(blfx::test::narrow(path).c_str(), read_mode);
    ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
    for (const auto& o : f.objects) {
      SCOPED_TRACE(o.name);
      ASSERT_GE(o.bytes.size(), 16u);
      ASSERT_GT(o.memory_size, 0u);
      VBLObjectHeaderBase base;
      std::memset(&base, 0xCC, sizeof base);
      ASSERT_EQ(BLPeekObject(h, &base), 1);
      ASSERT_EQ(base.mObjectSize, o.bytes.size());
      const std::size_t size = o.memory_size + 64;
      std::vector<std::uint64_t> buffer((size + 7) / 8, 0xCCCCCCCCCCCCCCCCull);
      auto* object = reinterpret_cast<VBLObjectHeaderBase*>(buffer.data());
      std::memcpy(object, &base, sizeof base);
      EXPECT_EQ(BLReadObjectSecure(h, object, size), 1) << "the object check refuses it";
      if (!o.pointers.empty()) {
        EXPECT_EQ(BLFreeObject(h, object), 1);
      }
      ++checked;
    }
    VBLObjectHeaderBase end;
    EXPECT_EQ(BLPeekObject(h, &end), 0);
    EXPECT_EQ(BLCloseHandle(h), 1);
  }
  EXPECT_GT(checked, 0u);

  const auto cases = oracle::header_time_cases();
  ASSERT_FALSE(cases.empty());
  std::size_t linux_compared = 0;
  for (const auto& c : cases) {
    SCOPED_TRACE(c.name);
    if (!c.has_object) {
      EXPECT_FALSE(c.compare_windows) << "a file closed with no object is compared";
      EXPECT_FALSE(c.compare_linux) << "a file closed with no object is compared";
    }
    if (c.compare_linux) {
      EXPECT_TRUE(linux_agrees(c)) << "compared with the Linux library outside the agreement range";
      ++linux_compared;
    }
  }
  EXPECT_GT(linux_compared, 0u);
}

TEST(OracleInputs, PointerLayoutsAreTheStructures) {
  if (sizeof(void*) != 8) {
    // The inputs list the 64-bit structures: the differential test is
    // configured for 64-bit targets only, so this header's 32-bit Windows
    // structures are not theirs (docs/format-notes.md section 20).
    GTEST_SKIP() << "the differential test's inputs hold the 64-bit structures";
  }
  const auto expected = expected_layouts();
  std::map<std::uint32_t, std::size_t> seen;
  for (const auto& f : oracle::oracle_files()) {
    for (const auto& o : f.objects) {
      SCOPED_TRACE(f.name + "/" + o.name);
      ASSERT_GE(o.bytes.size(), 16u);
      const auto type = static_cast<std::uint32_t>(le(o.bytes, 12, 4));
      const auto it = expected.find(type);
      if (it == expected.end()) {
        EXPECT_TRUE(o.pointers.empty()) << "pointer members listed for type " << type;
        continue;
      }
      ++seen[type];
      EXPECT_EQ(o.memory_size, it->second.memory_size) << "type " << type;
      ASSERT_EQ(o.pointers.size(), it->second.pointers.size()) << "type " << type;
      for (std::size_t i = 0; i < o.pointers.size(); ++i) {
        const auto& got = o.pointers[i];
        const auto& want = it->second.pointers[i];
        EXPECT_EQ(got.slot, want.slot) << "type " << type << ", pointer " << i;
        EXPECT_EQ(got.length_at, want.length_at) << "type " << type << ", pointer " << i;
        EXPECT_EQ(got.length_width, want.length_width) << "type " << type << ", pointer " << i;
        EXPECT_EQ(got.unit, want.unit) << "type " << type << ", pointer " << i;
      }
    }
  }
  for (const auto& [type, layout] : expected) {
    EXPECT_GT(seen[type], 0u) << "no listed object of type " << type;
  }
}

TEST(OracleInputs, WideTextAtThePlatformWidth) {
  const auto files = oracle::oracle_files();
  std::size_t checked = 0;
  for (const auto& o : oracle::written_objects(files)) {
    if (le(o.bytes, 12, 4) != 118) {
      continue;
    }
    SCOPED_TRACE(o.name);
    // The text follows the 60-byte fixed part; the three length members
    // (+48, +52, +56) count its units.
    const std::uint64_t units = le(o.bytes, 48, 4) + le(o.bytes, 52, 4) + le(o.bytes, 56, 4);
    ASSERT_GT(units, 0u);
    ASSERT_GE(o.bytes.size(), 60u);
    EXPECT_EQ(o.bytes.size() - 60, units * sizeof(wchar_t)) << "the text is not at wchar_t's width";
    for (const auto& p : o.pointers) {
      EXPECT_EQ(p.unit, sizeof(wchar_t));
    }
    ++checked;
  }
  EXPECT_GT(checked, 0u);
}

// 5. The size field of every memory form handed to the other library's
// write: written here from the observed rule, with the structure's size and
// the length members taken from the structures (offsetof, sizeof), not from
// the list's layout table.
TEST(OracleInputs, MemoryFormsCarryTheReferenceWritersSize) {
  if (sizeof(void*) != 8) {
    // Its tables and offsets are the 64-bit structures' (see
    // PointerLayoutsAreTheStructures).
    GTEST_SKIP() << "the differential test's inputs hold the 64-bit structures";
  }
  const std::set<std::uint32_t> disk_size = {71, 78, 83, 92, 102, 120, 121, 122, 123, 128};
  const std::set<std::uint32_t> sizes_coincide = {71, 78, 83, 92};
  const auto layouts = expected_layouts();
  std::size_t stored = 0;
  std::size_t on_disk = 0;
  std::size_t in_memory = 0;
  bool saw_type_6 = false;
  for (const auto& o : oracle::written_objects(oracle::oracle_files())) {
    SCOPED_TRACE(o.name);
    ASSERT_GE(o.bytes.size(), 16u);
    const auto type = static_cast<std::uint32_t>(le(o.bytes, 12, 4));
    const oracle::memory_form m = oracle::to_memory(o);
    ASSERT_GE(m.storage.size() * 8, 16u);
    std::uint32_t field = 0;
    std::memcpy(&field, reinterpret_cast<const unsigned char*>(m.storage.data()) + 8, sizeof field);
    EXPECT_EQ(m.size_field(), field);
    const auto it = layouts.find(type);
    if (it == layouts.end()) {
      EXPECT_EQ(field, o.bytes.size()) << "type " << type << " is handed over as it is stored";
      ++stored;
      continue;
    }
    std::uint64_t structure_and_parts = it->second.memory_size;
    for (const auto& p : it->second.pointers) {
      structure_and_parts += le(o.bytes, p.length_at, p.length_width) * p.unit;
    }
    if (disk_size.count(type) != 0) {
      EXPECT_EQ(field, o.bytes.size()) << "type " << type << ": the size on disk";
      if (sizes_coincide.count(type) != 0) {
        EXPECT_EQ(structure_and_parts, o.bytes.size()) << "type " << type << ": the two sizes coincide";
      }
      ++on_disk;
    } else {
      EXPECT_EQ(field, structure_and_parts) << "type " << type << ": the structure plus the parts in memory";
      ++in_memory;
    }
    if (o.name == "type_6") {
      EXPECT_EQ(field, 64u) << "56 + a 3-byte name + 5 data bytes";  // the observed case
      saw_type_6 = true;
    }
  }
  EXPECT_GT(stored, 0u);
  EXPECT_GT(on_disk, 0u);
  EXPECT_GT(in_memory, 0u);
  EXPECT_TRUE(saw_type_6);
}

// 6. The alignment gaps of every listed object whose structure holds
// pointers: with the members taken from the structures, every byte of the
// structure is a member's or a gap's, never both.
TEST(OracleInputs, GapsAreTheBytesOfNoMember) {
  if (sizeof(void*) != 8) {
    // Its tables and offsets are the 64-bit structures' (see
    // PointerLayoutsAreTheStructures).
    GTEST_SKIP() << "the differential test's inputs hold the 64-bit structures";
  }
  const auto lists = expected_member_lists();
  std::set<std::uint32_t> seen;
  for (const auto& f : oracle::oracle_files()) {
    for (const auto& o : f.objects) {
      SCOPED_TRACE(f.name + "/" + o.name);
      const auto type = static_cast<std::uint32_t>(le(o.bytes, 12, 4));
      const auto it = lists.find(type);
      if (it == lists.end()) {
        EXPECT_TRUE(o.gaps.empty()) << "gaps listed for type " << type << ", read as it is stored";
        continue;
      }
      seen.insert(type);
      const std::size_t size = it->second.memory_size;
      std::vector<int> members(size, 0);
      for (const auto& m : it->second.members) {
        ASSERT_LE(m.at + m.size, size);
        for (std::size_t i = m.at; i < m.at + m.size; ++i) {
          ++members[i];
        }
      }
      std::vector<int> gaps(size, 0);
      for (const auto& g : o.gaps) {
        ASSERT_LE(g.at + g.count, size) << "type " << type << ": a gap past the structure";
        ASSERT_GT(g.count, 0u);
        for (std::size_t i = g.at; i < g.at + g.count; ++i) {
          ++gaps[i];
        }
      }
      for (std::size_t i = 0; i < size; ++i) {
        EXPECT_LE(members[i], 1) << "type " << type << ", byte " << i << ": two members";
        EXPECT_LE(gaps[i], 1) << "type " << type << ", byte " << i << ": listed twice as a gap";
        EXPECT_EQ(members[i] + gaps[i], 1) << "type " << type << ", byte " << i
                                           << (members[i] != 0 ? ": a member's byte listed as a gap"
                                                               : ": a gap not listed");
      }
    }
  }
  for (const auto& [type, list] : lists) {
    EXPECT_EQ(seen.count(type), 1u) << "no listed object of type " << type;
  }
}

// The observed case: type 102's gap is bytes 52..55, between its error
// member (48/4) and its pointer (56/8), and holds no member's byte (the
// header 0..31, the members 32..51).
TEST(OracleInputs, EthernetRxErrorGap) {
  if (sizeof(void*) != 8) {
    // Its tables and offsets are the 64-bit structures' (see
    // PointerLayoutsAreTheStructures).
    GTEST_SKIP() << "the differential test's inputs hold the 64-bit structures";
  }
  bool seen = false;
  for (const auto& o : oracle::written_objects(oracle::oracle_files())) {
    if (le(o.bytes, 12, 4) != 102) {
      continue;
    }
    seen = true;
    std::set<std::size_t> gap;
    for (const auto& g : o.gaps) {
      for (std::size_t i = g.at; i < g.at + g.count; ++i) {
        gap.insert(i);
      }
    }
    EXPECT_EQ(gap, (std::set<std::size_t>{52, 53, 54, 55}));
    for (std::size_t i = 0; i < 64; ++i) {
      const bool member = i < 52 || i >= 56;
      EXPECT_FALSE(member && gap.count(i) != 0) << "member byte " << i << " listed as a gap";
    }
  }
  EXPECT_TRUE(seen);
}
