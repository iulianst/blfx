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
//    at the width of the library it is handed to, the only width that
//    library reads (docs/format-notes.md §14).
// 5. Every memory form that test hands to the other library's write carries
//    the size field that writer takes (docs/format-notes.md §18): the
//    object's size on disk for types 71, 78, 83, 92, 102, 120 to 123, 128,
//    139 and 140, else the structure's size plus its parts' bytes in memory, both
//    computed here from the structures' sizeof and offsetof and the
//    object's length members.
// 6. The alignment gaps that test skips when it compares two reads are
//    exactly the bytes of the structure that belong to no member: every
//    member (pointers included) taken here with offsetof and sizeof.
// 7. What that test expects of each version of the other library (the
//    version it writes at header 0x08, on each platform), the filter of the
//    object types added in 2026, the unit-wise text compare, the bytes
//    compared after a timestamp peek, and that no compared header time case
//    reaches an exact offset of 2^63 ns.
// 8. The seek index entry editor of the end-of-container seek rows and the
//    entries it makes (followed or not by blfx's seek as the list says).
// 9. The count of a closed file's tail and final regions' containers and
//    objects.
#include "oracle_inputs.hpp"

#include "../cabi/cabi_files.hpp"
#include "blf_builder.hpp"
#include "seek_file.hpp"
#include "tail_file.hpp"

#include <blfx/binlog_compat.h>
#include <blfx/file_info.hpp>
#include <blfx/io.hpp>
#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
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
  // Types 139 and 140 likewise: the data pointer in the dynamic part, its
  // length in the static part.
  m[139] = BLFX_LAYOUT(VBLCANXLChannelFrame,
                       oracle::pointer_slot{offsetof(VBLCANXLChannelFrame, mDynamic.mData),
                                            offsetof(VBLCANXLChannelFrame, mStatic.mDataLength),
                                            sizeof(std::declval<VBLCANXLChannelFrame&>().mStatic.mDataLength),
                                            sizeof(*std::declval<VBLCANXLChannelFrame&>().mDynamic.mData)});
  m[140] = BLFX_LAYOUT(VBLCANXLChannelErrorFrame,
                       oracle::pointer_slot{offsetof(VBLCANXLChannelErrorFrame, mDynamic.mData),
                                            offsetof(VBLCANXLChannelErrorFrame, mStatic.mDataLength),
                                            sizeof(std::declval<VBLCANXLChannelErrorFrame&>().mStatic.mDataLength),
                                            sizeof(*std::declval<VBLCANXLChannelErrorFrame&>().mDynamic.mData)});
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
  // Types 139 and 140: their static parts hold gaps, so each of their
  // members counts on its own.
  using XF = VBLCANXLChannelFrame;
  m[139] = {sizeof(XF),
            {BLFX_M(XF, mHeader), BLFX_M(XF, mStatic.mChannel), BLFX_M(XF, mStatic.mTxCount),
             BLFX_M(XF, mStatic.mDir), BLFX_M(XF, mStatic.mFrameLength), BLFX_M(XF, mStatic.mBitCount),
             BLFX_M(XF, mStatic.mID), BLFX_M(XF, mStatic.mSDT), BLFX_M(XF, mStatic.mDLC),
             BLFX_M(XF, mStatic.mDataLength), BLFX_M(XF, mStatic.mSBC), BLFX_M(XF, mStatic.mPCRC),
             BLFX_M(XF, mStatic.mVCID), BLFX_M(XF, mStatic.mAF), BLFX_M(XF, mStatic.mStuffCount),
             BLFX_M(XF, mStatic.mFCRC), BLFX_M(XF, mStatic.mTimeOffsetBrsNs), BLFX_M(XF, mStatic.mTimeOffsetCrcDelNs),
             BLFX_M(XF, mStatic.mFlags), BLFX_M(XF, mStatic.mReserved), BLFX_M(XF, mStatic.mArbitrationData),
             BLFX_M(XF, mStatic.mFDPhaseData), BLFX_M(XF, mStatic.mXLPhaseData), BLFX_M(XF, mDynamic)}};
  using XE = VBLCANXLChannelErrorFrame;
  m[140] = {sizeof(XE),
            {BLFX_M(XE, mHeader), BLFX_M(XE, mStatic.mChannel), BLFX_M(XE, mStatic.mValidityFlags),
             BLFX_M(XE, mStatic.mErrorCode), BLFX_M(XE, mStatic.mErrorPosition), BLFX_M(XE, mStatic.mMessageFlags),
             BLFX_M(XE, mStatic.mFrameLength), BLFX_M(XE, mStatic.mID), BLFX_M(XE, mStatic.mADS),
             BLFX_M(XE, mStatic.mSDT), BLFX_M(XE, mStatic.mDLC), BLFX_M(XE, mStatic.mDataLength),
             BLFX_M(XE, mStatic.mSBC), BLFX_M(XE, mStatic.mPCRC), BLFX_M(XE, mStatic.mVCID),
             BLFX_M(XE, mStatic.mAF), BLFX_M(XE, mStatic.mFCRC), BLFX_M(XE, mStatic.mFCP), BLFX_M(XE, mStatic.mDAS),
             BLFX_M(XE, mStatic.mTimeOffsetArb2DataNs), BLFX_M(XE, mStatic.mTimeOffsetData2ArbNs),
             BLFX_M(XE, mStatic.mReserved), BLFX_M(XE, mStatic.mArbitrationData), BLFX_M(XE, mStatic.mFDPhaseData),
             BLFX_M(XE, mStatic.mXLPhaseData), BLFX_M(XE, mDynamic)}};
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

// Every known version's expectations, on both platforms.
std::vector<oracle::library_expectations> every_expectation() {
  std::vector<oracle::library_expectations> v;
  for (const std::uint32_t version : {5050600u, 5090200u}) {
    for (const bool linux_library : {true, false}) {
      const auto x = oracle::expectations_for(version, linux_library);
      if (!x) {
        throw std::logic_error("no expectations for a known version");
      }
      v.push_back(*x);
    }
  }
  return v;
}

// Whether a case's exact time offset reaches 2^63 ns: the offset is raw x
// 10000 under flags bit 0, else raw under bit 1, else none, and none for a
// last object under 32 bytes (no timestamp); the product checked before it
// is formed.
bool reaches_two_63(const oracle::header_time_case& c) {
  constexpr std::uint64_t max64 = std::numeric_limits<std::uint64_t>::max();
  constexpr std::uint64_t two_63 = std::uint64_t{1} << 63;
  if (!c.has_object || c.last_size < 32) {
    return false;
  }
  if ((c.flags & 1u) != 0) {
    return c.raw > max64 / 10000 || c.raw * 10000 >= two_63;
  }
  if ((c.flags & 2u) != 0) {
    return c.raw >= two_63;
  }
  return false;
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

TEST(OracleInputs, WideTextAtTheLibraryWidth) {
  const auto files = oracle::oracle_files();
  for (const auto& x : every_expectation()) {
    SCOPED_TRACE(x.library_width);
    std::size_t checked = 0;
    for (const auto& o : oracle::written_objects(files, x)) {
      if (le(o.bytes, 12, 4) != 118) {
        continue;
      }
      SCOPED_TRACE(o.name);
      // The text follows the 60-byte fixed part; the three length members
      // (+48, +52, +56) count its units.
      const std::uint64_t units = le(o.bytes, 48, 4) + le(o.bytes, 52, 4) + le(o.bytes, 56, 4);
      ASSERT_GT(units, 0u);
      ASSERT_GE(o.bytes.size(), 60u);
      EXPECT_EQ(o.bytes.size() - 60, units * static_cast<std::uint64_t>(x.library_width))
          << "the text is not at the library's width";
      // blfx's side of the compare: its C interface's wchar_t.
      for (const auto& p : o.pointers) {
        EXPECT_EQ(p.unit, sizeof(wchar_t));
      }
      // The memory form handed to the library's write: its texts at the
      // library's width, so its size field is the one that library's read
      // returns.
      const oracle::memory_form m = oracle::to_memory(o, x.library_width);
      ASSERT_EQ(m.parts.size(), 3u);
      std::uint64_t part_bytes = 0;
      for (const auto& part : m.parts) {
        part_bytes += part.size();
      }
      EXPECT_EQ(part_bytes, units * static_cast<std::uint64_t>(x.library_width));
      EXPECT_EQ(m.size_field(), x.library_type118_size);
      ++checked;
    }
    EXPECT_EQ(checked, 1u);
  }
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
  const std::set<std::uint32_t> disk_size = {71, 78, 83, 92, 102, 120, 121, 122, 123, 128, 139, 140};
  const std::set<std::uint32_t> sizes_coincide = {71, 78, 83, 92};
  const auto layouts = expected_layouts();
  const auto files = oracle::oracle_files();
  for (const auto& x : every_expectation()) {
    SCOPED_TRACE(x.library_width);
    std::size_t stored = 0;
    std::size_t on_disk = 0;
    std::size_t in_memory = 0;
    bool saw_type_6 = false;
    for (const auto& o : oracle::written_objects(files, x)) {
      SCOPED_TRACE(o.name);
      ASSERT_GE(o.bytes.size(), 16u);
      const auto type = static_cast<std::uint32_t>(le(o.bytes, 12, 4));
      const oracle::memory_form m = oracle::to_memory(o, x.library_width);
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
        // A text's units at the library's width; bytes otherwise.
        const std::uint64_t unit = p.unit == 1 ? 1 : static_cast<std::uint64_t>(x.library_width);
        structure_and_parts += le(o.bytes, p.length_at, p.length_width) * unit;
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
  for (const auto& o : oracle::written_objects(oracle::oracle_files(), every_expectation().front())) {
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

// 7. The expectations by the version the other library writes at header
// 0x08 (5050600, 5090200) and platform. 148 = 88 + 15 x 4 and 118 = 88 +
// 15 x 2: the 64-bit structure plus the test's 3 + 5 + 7 text units.
TEST(OracleInputs, ExpectationsByLibraryVersion) {
  struct row {
    std::uint32_t version;
    bool linux_library;
    oracle::library_expectations want;
  };
  const row rows[] = {
      {5050600, true, {4, 4, 148, 148, true, false, false}},
      {5050600, false, {2, 2, 118, 118, true, false, false}},
      {5090200, true, {2, 4, 118, 148, false, true, true}},
      {5090200, false, {2, 2, 118, 118, false, true, true}},
  };
  for (const auto& r : rows) {
    SCOPED_TRACE(std::to_string(r.version) + (r.linux_library ? " Linux" : " Windows"));
    const auto got = oracle::expectations_for(r.version, r.linux_library);
    ASSERT_TRUE(got.has_value());
    EXPECT_EQ(got->library_width, r.want.library_width);
    EXPECT_EQ(got->blfx_width, r.want.blfx_width);
    EXPECT_EQ(got->library_type118_size, r.want.library_type118_size);
    EXPECT_EQ(got->blfx_type118_size, r.want.blfx_type118_size);
    EXPECT_EQ(got->compare_bytes_after_peek, r.want.compare_bytes_after_peek);
    EXPECT_EQ(got->knows_new_types, r.want.knows_new_types);
    EXPECT_EQ(got->has_start_time_2, r.want.has_start_time_2);
  }
  for (const std::uint32_t version : {0u, 5090201u, 4010600u, 5050601u, 5090199u}) {
    for (const bool linux_library : {true, false}) {
      EXPECT_FALSE(oracle::expectations_for(version, linux_library).has_value()) << version;
    }
  }
}

// An object of a type added in 2026 in the every-type file is written only
// for a library that knows those types; nothing else is dropped.
TEST(OracleInputs, NewTypesOnlyForALibraryThatKnowsThem) {
  for (const std::uint32_t t : {108u, 134u, 136u, 137u, 138u, 139u, 140u, 141u}) {
    EXPECT_TRUE(oracle::added_in_2026(t)) << t;
  }
  for (const std::uint32_t t : {0u, 107u, 109u, 115u, 128u, 133u, 135u, 142u}) {
    EXPECT_FALSE(oracle::added_in_2026(t)) << t;
  }
  auto files = oracle::oracle_files();
  oracle::object_entry added;
  added.name = "added_139";
  added.bytes = blfx::test::make_object(139, 64);
  added.memory_size = 64;
  std::size_t every_type = 0;
  std::size_t new_in_every_type = 0;  // the typed structs of 2026 types
  for (auto& f : files) {
    if (f.name == "every_type") {
      every_type = f.objects.size();
      for (const auto& o : f.objects) {
        const auto type = static_cast<std::uint32_t>(blfx::test::read_le(o.bytes, 12, 4));
        new_in_every_type += oracle::added_in_2026(type) ? 1u : 0u;
      }
      f.objects.push_back(added);
    }
  }
  ASSERT_GT(every_type, 0u);
  // Types 108, 134, 136 to 141 have typed structs.
  EXPECT_EQ(new_in_every_type, 8u);
  for (const auto& x : every_expectation()) {
    SCOPED_TRACE(x.knows_new_types);
    const auto written = oracle::written_objects(files, x);
    std::size_t seen = 0;
    for (const auto& o : written) {
      seen += o.name == "added_139" ? 1u : 0u;
    }
    EXPECT_EQ(seen, x.knows_new_types ? 1u : 0u);
    // The every-type objects (those of 2026 types and the added one only
    // where kept), then the three objects of the type-118 file.
    EXPECT_EQ(written.size(), every_type - (x.knows_new_types ? 0u : new_in_every_type) + seen + 3);
  }
}

// The text compare: a 2-byte and a 4-byte text of the same units are equal
// both ways round, a differing unit is not, and the 2-byte side is read for
// exactly 2 bytes per unit (the buffers here are exactly their texts' size,
// on the heap, so a longer read is a heap overflow).
TEST(OracleInputs, TextComparedUnitByUnit) {
  const std::uint32_t text[] = {0x61, 0x42, 0xE9, 0x20AC, 0xFFFF};
  constexpr std::size_t n = sizeof text / sizeof text[0];
  const std::unique_ptr<unsigned char[]> two(new unsigned char[2 * n]);
  const std::unique_ptr<unsigned char[]> four(new unsigned char[4 * n]);
  for (std::size_t i = 0; i < n; ++i) {
    for (std::size_t k = 0; k < 2; ++k) {
      two[2 * i + k] = static_cast<unsigned char>((text[i] >> (8 * k)) & 0xFF);
    }
    for (std::size_t k = 0; k < 4; ++k) {
      four[4 * i + k] = static_cast<unsigned char>((text[i] >> (8 * k)) & 0xFF);
    }
  }
  EXPECT_TRUE(oracle::same_units(two.get(), 2, four.get(), 4, n));
  EXPECT_TRUE(oracle::same_units(four.get(), 4, two.get(), 2, n));
  EXPECT_TRUE(oracle::same_units(two.get(), 2, two.get(), 2, n));
  EXPECT_TRUE(oracle::same_units(two.get(), 1, two.get(), 1, 2 * n));
  EXPECT_TRUE(oracle::same_units(two.get(), 2, four.get(), 4, 0));
  four[4 * 2] ^= 1;  // the third unit's low byte
  EXPECT_FALSE(oracle::same_units(two.get(), 2, four.get(), 4, n));
  four[4 * 2] ^= 1;
  four[4 * (n - 1) + 2] = 1;  // the last unit, above 0xFFFF at 4 bytes
  EXPECT_FALSE(oracle::same_units(two.get(), 2, four.get(), 4, n));
  EXPECT_FALSE(oracle::same_units(four.get(), 4, two.get(), 2, n));
  EXPECT_TRUE(oracle::same_units(two.get(), 2, four.get(), 4, n - 1));
}

// After a timestamp peek a short object's read is compared over its own
// bytes only where the library leaves the rest undefined; otherwise, and
// for an object as long as its structure, over the whole structure.
TEST(OracleInputs, BytesComparedAfterAPeek) {
  const auto files = oracle::oracle_files();
  std::size_t checked = 0;
  for (const auto& f : files) {
    if (f.kind != oracle::file_kind::timestamp_case) {
      continue;
    }
    SCOPED_TRACE(f.name);
    const auto& c = f.objects.at(f.case_index);
    // Every case object's structure is 56 bytes; two are shorter.
    const std::size_t own = f.name == "timestamp_short_16" ? 16 : f.name == "timestamp_short_24" ? 24 : 56;
    for (const auto& x : every_expectation()) {
      EXPECT_EQ(oracle::bytes_compared_after_peek(x, c), x.compare_bytes_after_peek ? 56u : own);
    }
    if (c.bytes.size() < c.memory_size) {
      ++checked;
    }
  }
  EXPECT_EQ(checked, 2u) << "the 16- and 24-byte case objects";
  oracle::object_entry s;
  s.bytes.resize(16);
  s.memory_size = 56;
  EXPECT_EQ(oracle::bytes_compared_after_peek(*oracle::expectations_for(5050600, true), s), 56u);
  EXPECT_EQ(oracle::bytes_compared_after_peek(*oracle::expectations_for(5090200, false), s), 16u);
}

// No header time case whose exact offset reaches 2^63 ns is compared with
// either library: the two versions of the Windows library can disagree
// there. Every case below it is still compared with the Windows library,
// the two raw values either side of 2^63 / 10000 under flags bit 0
// included. The cases seen to disagree are all in the list and none is
// compared; raw 10^17 under flags bit 0 (10^21 ns, which wraps below 2^63
// in 64 bits) among them.
TEST(OracleInputs, NoComparedHeaderTimeCaseReachesTwoTo63) {
  const auto cases = oracle::header_time_cases();
  std::size_t compared = 0;
  std::size_t excluded = 0;
  for (const auto& c : cases) {
    SCOPED_TRACE(c.name);
    if (c.compare_windows || c.compare_linux) {
      EXPECT_FALSE(reaches_two_63(c)) << "compared at an offset of 2^63 ns or more";
      ++compared;
    } else if (reaches_two_63(c)) {
      ++excluded;
    }
    if (c.has_object && !reaches_two_63(c)) {
      EXPECT_TRUE(c.compare_windows) << "an offset below 2^63 ns not compared with the Windows library";
    }
  }
  const auto windows_compared = [&cases](const char* name) {
    for (const auto& c : cases) {
      if (c.name == name) {
        return c.compare_windows ? 1 : 0;
      }
    }
    return -1;  // not listed
  };
  EXPECT_EQ(windows_compared("ns_2_63_less_1"), 1);
  EXPECT_EQ(windows_compared("ten_us_9e14"), 1);
  EXPECT_EQ(windows_compared("ten_us_2_63_edge_below"), 1);  // raw 922337203685477
  EXPECT_EQ(windows_compared("ten_us_2_63_edge"), 0);        // raw 922337203685478
  EXPECT_GT(compared, 0u);
  EXPECT_GT(excluded, 0u);
  const char* const disagreeing[] = {
      "ten_us_no_overflow_edge", "ten_us_overflow", "ten_us_overflow_plus_1s", "ten_us_overflow_plus_1h",
      "ten_us_1e15", "ns_1e19", "ns_max", "ns_max_less_1ms", "ns_max_less_1_5ms", "ns_max_less_1h",
      "ns_max_less_1d", "ns_max_less_25d", "ns_max_less_365d", "ns_max_less_36500d", "ns_max_less_106751d",
      "ns_2_63", "ten_us_1e17", "ten_us_2_63_less_8_units", "ten_us_9e16", "ten_us_8e16", "ten_us_8_7e16"};
  for (const char* name : disagreeing) {
    SCOPED_TRACE(name);
    bool found = false;
    for (const auto& c : cases) {
      if (c.name == name) {
        found = true;
        EXPECT_TRUE(reaches_two_63(c));
        EXPECT_FALSE(c.compare_windows);
        EXPECT_FALSE(c.compare_linux);
      }
    }
    EXPECT_TRUE(found);
  }
}

// The start-time-2 cases (docs/format-notes.md §2, §3): unique names; none
// whose start nanoseconds plus exact time offset (raw x 10000 under flags
// bit 0, raw under bit 1, compared without overflow) reach 2^63 ns; and
// 0x38 compared with the Linux library for every case but the month-13
// start, which that library normalises.
TEST(OracleInputs, StartTime2Cases) {
  const auto cases = oracle::start_time_2_cases();
  ASSERT_FALSE(cases.empty());
  std::set<std::string> names;
  std::size_t not_on_linux = 0;
  for (const auto& c : cases) {
    SCOPED_TRACE(c.name);
    EXPECT_TRUE(names.insert(c.name).second) << "the name is used twice";
    const std::uint64_t limit = std::uint64_t{1} << 63;
    bool reaches = false;
    if ((c.flags & 1u) != 0) {
      reaches = c.raw >= (limit - c.ns + 9999) / 10000;  // raw x 10000 + ns >= 2^63
    } else if ((c.flags & 2u) != 0) {
      reaches = c.raw >= limit - c.ns;
    }
    EXPECT_FALSE(reaches) << "the start nanoseconds and the offset reach 2^63 ns";
    if (!c.compare_linux) {
      ++not_on_linux;
      EXPECT_EQ(c.start.month, 13u) << "only the month-13 start is left out on Linux";
    }
  }
  EXPECT_EQ(not_on_linux, 1u);
}

// 8. The end-of-container seek edits (docs/format-notes.md §16), applied to
//    the series as both libraries lay it out (a stream flush after 1000
//    objects: container A of 56000 bytes, B of 1120), with the libraries'
//    own entry (B, 0) at 1001 ms, at levels 0 and 6: the editor sets the
//    first entry, the containers and the region's lengths stay readable,
//    and blfx's seek to 500.5 ms follows an entry that names an object
//    (object 1000) and scans for any other (object 500).
TEST(OracleInputs, EndOfContainerEdits) {
  const auto series = oracle::end_of_container_series();
  ASSERT_EQ(series.size(), 1020u);
  constexpr std::uint64_t ms = 1000000;
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    std::vector<std::vector<std::byte>> objects;
    for (const auto& e : series) {
      objects.push_back(e.bytes);
    }
    blfx::test::indexed_file f(objects, 56000, level);
    f.close({blfx::test::index_object({f.point(oracle::end_of_container_flush_after, 1001 * ms)}),
             blfx::test::tail_v1_object()});
    const auto containers = oracle::data_containers(f.bytes());
    ASSERT_EQ(containers.size(), 2u);
    EXPECT_EQ(containers[0].payload, 56000u);
    EXPECT_EQ(containers[1].payload, 1120u);
    EXPECT_FALSE(oracle::with_first_index_entry(blfx::test::one_container_file(objects), 0, 0, 0));
    for (const auto& edit : oracle::end_of_container_edits()) {
      SCOPED_TRACE(edit.name);
      const auto& c = containers[edit.in_first ? 0 : 1];
      const auto offset = static_cast<std::uint32_t>(c.payload + (edit.past_end ? 1 : 0));
      const auto edited = oracle::with_first_index_entry(f.bytes(), 500 * ms, c.offset, offset);
      ASSERT_TRUE(edited);
      const std::uint64_t tail_at = le(*edited, 0x48, 8);
      ASSERT_EQ(tail_at, le(f.bytes(), 0x48, 8));
      EXPECT_EQ(le(*edited, 0x10, 8), edited->size());
      const auto walked = blfx::test::walk_file(*edited);
      ASSERT_TRUE(walked.clean) << walked.problem;
      const auto& tail = walked.containers.at(2);
      ASSERT_EQ(tail.offset, tail_at);
      EXPECT_EQ(le(tail.payload, 56, 8), 500 * ms);
      EXPECT_EQ(le(tail.payload, 64, 8), c.offset);
      EXPECT_EQ(le(tail.payload, 72, 4), offset);
      auto opened = blfx::reader::open(blfx::make_memory_source(*edited));
      ASSERT_TRUE(opened.has_value());
      blfx::reader r = std::move(opened).value();
      ASSERT_EQ(r.info().tail, blfx::tail_status::valid);
      auto s = r.seek_time(500 * ms + ms / 2);
      ASSERT_TRUE(s.has_value() && s.value());
      auto v = r.next();
      ASSERT_TRUE(v.has_value() && v.value().has_value());
      const auto got = v.value()->bytes();
      EXPECT_EQ(std::vector<std::byte>(got.begin(), got.end()), objects[edit.followed ? 1000 : 500]);
    }
  }
}

// 9. The region count of a closed file: the standard tail file with its
//    tail region in three containers (two type-115 objects) and its final
//    region in six (two attributes), stored and compressed; none for a
//    file whose 0x48 is 0.
TEST(OracleInputs, RegionCounts) {
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    blfx::test::tail_file_options o;
    o.tail_region = blfx::test::region_options{{30, 50}, level, {}, std::nullopt, 0};
    o.final_region = blfx::test::region_options{{10, 20, 15, 25, 30}, level, {}, std::nullopt, 0};
    const blfx::test::tail_file f(o);
    const auto counts = oracle::count_regions(f.bytes());
    ASSERT_TRUE(counts);
    EXPECT_EQ(counts->tail_containers, 3u);
    EXPECT_EQ(counts->tail_objects, 2u);
    EXPECT_EQ(counts->final_containers, 6u);
    EXPECT_EQ(counts->final_objects, 2u);
  }
  const blfx::test::tail_file plain;
  blfx::test::blf_builder b = plain.builder;
  b.set_tail_pointers(0, 0, 0);
  EXPECT_FALSE(oracle::count_regions(b.bytes()));
}
