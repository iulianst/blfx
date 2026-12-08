// The layout rows of the Ethernet objects (src/types/layouts/ethernet.inc)
// against a table written here by hand from the measured C structure layouts
// (docs/format-notes.md §11, §12.2): every row's name (the document's member
// name, reserved_<offset> for an unlisted member), disk offset, size, kind,
// 64-bit offset and 32-bit Windows offset, and each part row's length member
// and pointer offsets. The hand-image tests (objects_ethernet_test.cpp)
// cover the disk offsets through the codecs; the names, kinds and memory
// offsets, which the C interface will use, are checked only here.
#include "types/layouts/ethernet.inc"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace {

using blfx::detail::member_kind;
using blfx::detail::member_row;
using blfx::detail::variable_part_row;

struct hand_row {
  std::string_view name;
  std::uint32_t disk, size;
  member_kind kind;
  std::uint32_t m64, m32;
};

struct hand_part {
  std::string_view name;
  std::uint32_t length_disk;
  std::uint8_t width;
  std::uint32_t p64, p32;
};

constexpr member_kind u8 = member_kind::u8;
constexpr member_kind u16 = member_kind::u16;
constexpr member_kind u32 = member_kind::u32;
constexpr member_kind u64 = member_kind::u64;
constexpr member_kind i16 = member_kind::i16;
constexpr member_kind bytes = member_kind::bytes;
constexpr member_kind reserved = member_kind::reserved;
constexpr member_kind pointer = member_kind::pointer;

void expect_rows(std::span<const member_row> rows, const std::vector<hand_row>& hand, std::string_view what) {
  ASSERT_EQ(rows.size(), hand.size()) << what;
  for (std::size_t i = 0; i < hand.size(); ++i) {
    EXPECT_EQ(rows[i].name, hand[i].name) << what << " row " << i;
    EXPECT_EQ(rows[i].disk_offset, hand[i].disk) << what << " row " << i;
    EXPECT_EQ(rows[i].size, hand[i].size) << what << " row " << i;
    EXPECT_EQ(rows[i].kind, hand[i].kind) << what << " row " << i;
    EXPECT_EQ(rows[i].mem64_offset, hand[i].m64) << what << " row " << i;
    EXPECT_EQ(rows[i].mem32_offset, hand[i].m32) << what << " row " << i;
  }
}

void expect_parts(std::span<const variable_part_row> parts, const std::vector<hand_part>& hand, std::string_view what) {
  ASSERT_EQ(parts.size(), hand.size()) << what;
  for (std::size_t i = 0; i < hand.size(); ++i) {
    EXPECT_EQ(parts[i].name, hand[i].name) << what << " part " << i;
    EXPECT_EQ(parts[i].length_disk_offset, hand[i].length_disk) << what << " part " << i;
    EXPECT_EQ(parts[i].length_width, hand[i].width) << what << " part " << i;
    EXPECT_EQ(parts[i].unit, 1u) << what << " part " << i;
    EXPECT_EQ(parts[i].pointer_mem64_offset, hand[i].p64) << what << " part " << i;
    EXPECT_EQ(parts[i].pointer_mem32_offset, hand[i].p32) << what << " part " << i;
  }
}

namespace L = blfx::detail::layouts;

}  // namespace

// The fixed-size objects: identical on every target (no pointers).
TEST(EthernetLayoutRows, FixedMatchMeasuredLayouts) {
  expect_rows(L::ethernet_status,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mFlags", 34, 2, u16, 34, 34},
               {"mLinkStatus", 36, 1, u8, 36, 36},
               {"mEthernetPhy", 37, 1, u8, 37, 37},
               {"mDuplex", 38, 1, u8, 38, 38},
               {"mMdi", 39, 1, u8, 39, 39},
               {"mConnector", 40, 1, u8, 40, 40},
               {"mClockMode", 41, 1, u8, 41, 41},
               {"mPairs", 42, 1, u8, 42, 42},
               {"mHardwareChannel", 43, 1, u8, 43, 43},
               {"mBitrate", 44, 4, u32, 44, 44},
               {"mLinkUpDuration", 48, 8, u64, 48, 48}},
              "type 103");
  expect_rows(L::ethernet_phy_state,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mFlags", 34, 2, u16, 34, 34},
               {"mPhyState", 36, 1, u8, 36, 36},
               {"mPhyEvent", 37, 1, u8, 37, 37},
               {"mHardwareChannel", 38, 1, u8, 38, 38}},
              "type 133");
  expect_rows(L::ethernet_statistic,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mRcvOk_HW", 40, 8, u64, 40, 40},
               {"mXmitOk_HW", 48, 8, u64, 48, 48},
               {"mRcvError_HW", 56, 8, u64, 56, 56},
               {"mXmitError_HW", 64, 8, u64, 64, 64},
               {"mRcvBytes_HW", 72, 8, u64, 72, 72},
               {"mtXmitBytes_HW", 80, 8, u64, 80, 80},
               {"mRcvNoBuffer_HW", 88, 8, u64, 88, 88},
               {"mSQI", 96, 2, i16, 96, 96},
               {"mHardwareChannel", 98, 2, u16, 98, 98}},
              "type 114");
  // The 2026 edition's objects (Ethernet §3.10 to §3.13), as measured.
  expect_rows(L::macsec_status,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mFlags", 34, 2, u16, 34, 34},
               {"mLinkStatus", 36, 1, u8, 36, 36},
               {"mAddr", 37, 6, bytes, 37, 37},
               {"mPort", 44, 2, u16, 44, 44},
               {"mAN", 46, 1, u8, 46, 46},
               {"mHardwareChannel", 47, 1, u8, 47, 47}},
              "type 134");
  expect_rows(L::ten_base_t1s_status,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mStatusField", 34, 2, u16, 34, 34},
               {"mHardwareChannel", 36, 1, u8, 36, 36}},
              "type 136");
  expect_rows(L::ten_base_t1s_statistic,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mRemoteJabberCount", 36, 4, u32, 36, 36},
               {"mCorruptedTransmitCount", 40, 4, u32, 40, 40},
               {"mHardwareChannel", 44, 2, u16, 44, 44}},
              "type 137");
  expect_rows(L::ten_base_t1s_cycle_statistic,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mChannel", 32, 2, u16, 32, 32},
               {"mCycleCounter", 40, 8, u64, 40, 40},
               {"mObservedEmptyCycles", 48, 2, u16, 48, 48},
               {"mObservedCycles", 50, 2, u16, 50, 50},
               {"mCurrShortestCycleTime", 52, 4, u32, 52, 52},
               {"mCurrLongestCycleTime", 56, 4, u32, 56, 56},
               {"mFlags", 60, 4, u32, 60, 60},
               {"mHardwareChannel", 64, 2, u16, 64, 64}},
              "type 141");
}

// The variable-length objects: disk offsets are the 32-bit structure's; a
// pointer row is the 32-bit 4-byte slot with the 64-bit pointer's offset.
TEST(EthernetLayoutRows, VariableMatchMeasuredLayouts) {
  expect_rows(L::ethernet_frame,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mSourceAddress", 32, 6, bytes, 32, 32},
               {"mChannel", 38, 2, u16, 38, 38},
               {"mDestinationAddress", 40, 6, bytes, 40, 40},
               {"mDir", 46, 2, u16, 46, 46},
               {"mType", 48, 2, u16, 48, 48},
               {"mTPID", 50, 2, u16, 50, 50},
               {"mTCI", 52, 2, u16, 52, 52},
               {"mPayLoadLength", 54, 2, u16, 54, 54},
               {"mPayLoad", 56, 4, pointer, 56, 56}},
              "type 71");
  expect_parts(L::ethernet_frame_parts, {{"mPayLoad", 54, 2, 56, 56}}, "type 71");
  expect_rows(L::ethernet_rx_error,
              {{"mHeader", 0, 32, bytes, 0, 0},
               {"mStructLength", 32, 2, u16, 32, 32},
               {"mChannel", 34, 2, u16, 34, 34},
               {"mDir", 36, 2, u16, 36, 36},
               {"mHardwareChannel", 38, 2, u16, 38, 38},
               {"mFcs", 40, 4, u32, 40, 40},
               {"mFrameDataLength", 44, 2, u16, 44, 44},
               {"reserved_46", 46, 2, reserved, 46, 46},
               {"mError", 48, 4, u32, 48, 48},
               {"mFrameData", 52, 4, pointer, 56, 52}},
              "type 102");
  expect_parts(L::ethernet_rx_error_parts, {{"mFrameData", 44, 2, 56, 52}}, "type 102");
  for (const bool error : {false, true}) {
    expect_rows(error ? std::span<const member_row>{L::ethernet_error_ex}
                      : std::span<const member_row>{L::ethernet_frame_ex},
                {{"mHeader", 0, 32, bytes, 0, 0},
                 {"mStructLength", 32, 2, u16, 32, 32},
                 {"mFlags", 34, 2, u16, 34, 34},
                 {"mChannel", 36, 2, u16, 36, 36},
                 {"mHardwareChannel", 38, 2, u16, 38, 38},
                 {"mFrameDuration", 40, 8, u64, 40, 40},
                 {"mFrameChecksum", 48, 4, u32, 48, 48},
                 {"mDir", 52, 2, u16, 52, 52},
                 {"mFrameLength", 54, 2, u16, 54, 54},
                 {"mFrameHandle", 56, 4, u32, 56, 56},
                 {error ? "mError" : "mReserved", 60, 4, u32, 60, 60},
                 {"mFrameData", 64, 4, pointer, 64, 64}},
                error ? "types 122, 123" : "types 120, 121");
    expect_parts(error ? std::span<const variable_part_row>{L::ethernet_error_ex_parts}
                       : std::span<const variable_part_row>{L::ethernet_frame_ex_parts},
                 {{"mFrameData", 54, 2, 64, 64}}, error ? "types 122, 123" : "types 120, 121");
  }
}
