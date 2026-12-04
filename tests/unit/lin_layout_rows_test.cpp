// The layout rows of the LIN objects and of the common LIN event structures
// (src/types/layouts/lin.inc) against a table written here by hand from the
// measured C structure layouts (docs/format-notes.md §11, §12.4): every row's
// name (the document's member name), disk offset, size, kind, and its 64-bit
// and 32-bit Windows offsets, which equal the disk offset (the structures
// hold no pointers). The hand-image tests (objects_lin_test.cpp) cover the
// objects' disk offsets through the codec; the names, kinds and memory
// offsets, which the C interface will use, are checked only here.
//
// The three event structures no object of this change holds (the synch
// field event, message descriptor and databyte timestamp event, LIN §3.1.5
// to §3.1.7) are also read and written here through the shared codec's
// nested-structure path, against a hand image at their measured offsets.
#include "types/codec_lin_helpers.hpp"
#include "types/layouts/lin.inc"

#include <blfx/objects/lin.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace {

using blfx::detail::member_kind;
using blfx::detail::member_row;

struct hand_row {
  std::string_view name;
  std::uint32_t offset, size;
  member_kind kind;
};

constexpr member_kind u8 = member_kind::u8;
constexpr member_kind u16 = member_kind::u16;
constexpr member_kind u32 = member_kind::u32;
constexpr member_kind u64 = member_kind::u64;
constexpr member_kind i32 = member_kind::i32;
constexpr member_kind f64 = member_kind::f64;
constexpr member_kind bytes = member_kind::bytes;

void expect_rows(std::span<const member_row> rows, const std::vector<hand_row>& hand, std::string_view what) {
  ASSERT_EQ(rows.size(), hand.size()) << what;
  for (std::size_t i = 0; i < hand.size(); ++i) {
    EXPECT_EQ(rows[i].name, hand[i].name) << what << " row " << i;
    EXPECT_EQ(rows[i].disk_offset, hand[i].offset) << what << " row " << i;
    EXPECT_EQ(rows[i].size, hand[i].size) << what << " row " << i;
    EXPECT_EQ(rows[i].kind, hand[i].kind) << what << " row " << i;
    EXPECT_EQ(rows[i].mem64_offset, hand[i].offset) << what << " row " << i;
    EXPECT_EQ(rows[i].mem32_offset, hand[i].offset) << what << " row " << i;
  }
}

namespace L = blfx::detail::layouts;

}  // namespace

TEST(LinLayoutRows, EventStructuresMatchMeasuredLayouts) {
  expect_rows(L::lin_bus_event,
              {{"mSOF", 0, 8, u64}, {"mEventBaudrate", 8, 4, u32}, {"mChannel", 12, 2, u16}, {"mReserved", 14, 2, bytes}},
              "bus event");
  expect_rows(L::lin_synch_field_event,
              {{"mLinBusEvent", 0, 16, bytes}, {"mSynchBreakLength", 16, 8, u64}, {"mSynchDelLength", 24, 8, u64}},
              "synch field event");
  expect_rows(L::lin_message_descriptor,
              {{"mLinSynchFieldEvent", 0, 32, bytes},
               {"mSupplierID", 32, 2, u16},
               {"mMessageID", 34, 2, u16},
               {"mNAD", 36, 1, u8},
               {"mID", 37, 1, u8},
               {"mDLC", 38, 1, u8},
               {"mChecksumModel", 39, 1, u8}},
              "message descriptor");
  expect_rows(L::lin_databyte_timestamp_event,
              {{"mLinMsgDescrEvent", 0, 40, bytes}, {"mDatabyteTimestamps", 40, 72, bytes}},
              "databyte timestamp event");
}

TEST(LinLayoutRows, ObjectsMatchMeasuredLayouts) {
  const std::vector<hand_row> message = {{"mHeader", 0, 32, bytes},  {"mChannel", 32, 2, u16},
                                         {"mID", 34, 1, u8},         {"mDLC", 35, 1, u8},
                                         {"mData", 36, 8, bytes},    {"mFSMId", 44, 1, u8},
                                         {"mFSMState", 45, 1, u8},   {"mHeaderTime", 46, 1, u8},
                                         {"mFullTime", 47, 1, u8},   {"mCRC", 48, 2, u16},
                                         {"mDir", 50, 1, u8},        {"mReserved", 51, 1, u8}};
  expect_rows(L::lin_message, message, "type 11");
  expect_rows(L::lin_crc_error, message, "type 12");
  expect_rows(L::lin_receive_error,
              {{"mHeader", 0, 32, bytes},
               {"mChannel", 32, 2, u16},
               {"mID", 34, 1, u8},
               {"mDLC", 35, 1, u8},
               {"mFSMId", 36, 1, u8},
               {"mFSMState", 37, 1, u8},
               {"mHeaderTime", 38, 1, u8},
               {"mFullTime", 39, 1, u8},
               {"mStateReason", 40, 1, u8},
               {"mOffendingByte", 41, 1, u8},
               {"mShortError", 42, 1, u8},
               {"mTimeoutDuringDlcDetection", 43, 1, u8}},
              "type 14");
  expect_rows(L::lin_send_error,
              {{"mHeader", 0, 32, bytes},
               {"mChannel", 32, 2, u16},
               {"mID", 34, 1, u8},
               {"mDLC", 35, 1, u8},
               {"mFSMId", 36, 1, u8},
               {"mFSMState", 37, 1, u8},
               {"mHeaderTime", 38, 1, u8},
               {"mFullTime", 39, 1, u8}},
              "type 15");
  expect_rows(L::lin_sync_error,
              {{"mHeader", 0, 32, bytes}, {"mChannel", 32, 2, u16}, {"mDummy", 34, 2, u16}, {"mTimeDiff", 36, 8, bytes}},
              "type 18");
  expect_rows(L::lin_wakeup_event,
              {{"mHeader", 0, 32, bytes}, {"mChannel", 32, 2, u16}, {"mSignal", 34, 1, u8}, {"mExternal", 35, 1, u8}},
              "type 21");
  expect_rows(L::lin_spike_event, {{"mHeader", 0, 32, bytes}, {"mChannel", 32, 2, u16}, {"mWidth", 36, 4, u32}},
              "type 43");
  expect_rows(L::lin_long_dom_signal_event,
              {{"mHeader", 0, 32, bytes},
               {"mLinBusEvent", 32, 16, bytes},
               {"mType", 48, 1, u8},
               {"mReserved", 49, 3, bytes}},
              "type 64");
  expect_rows(L::lin_statistic_event,
              {{"mHeader", 0, 32, bytes},
               {"mChannel", 32, 2, u16},
               {"mBusLoad", 40, 8, f64},
               {"mBurstsTotal", 48, 4, u32},
               {"mBurstsOverrun", 52, 4, u32},
               {"mFramesSent", 56, 4, u32},
               {"mFramesReceived", 60, 4, u32},
               {"mFramesUnanswered", 64, 4, u32}},
              "type 54");
  expect_rows(L::lin_wakeup_event2,
              {{"mHeader", 0, 32, bytes},
               {"mLinBusEvent", 32, 16, bytes},
               {"mLengthInfo", 48, 1, u8},
               {"mSignal", 49, 1, u8},
               {"mExternal", 50, 1, u8},
               {"mReserved", 51, 1, u8}},
              "type 62");
  expect_rows(L::lin_spike_event2,
              {{"mHeader", 0, 32, bytes},
               {"mLinBusEvent", 32, 16, bytes},
               {"mWidth", 48, 4, u32},
               {"mInternal", 52, 1, u8},
               {"mReserved", 53, 3, bytes}},
              "type 63");
  expect_rows(L::lin_long_dom_signal_event2,
              {{"mHeader", 0, 32, bytes},
               {"mLinBusEvent", 32, 16, bytes},
               {"mType", 48, 1, u8},
               {"mReserved", 49, 7, bytes},
               {"mLength", 56, 8, u64}},
              "type 75");
  expect_rows(L::lin_dlc_info,
              {{"mHeader", 0, 32, bytes}, {"mChannel", 32, 2, u16}, {"mID", 34, 1, u8}, {"mDLC", 35, 1, u8}},
              "type 13");
  expect_rows(L::lin_checksum_info,
              {{"mHeader", 0, 32, bytes}, {"mChannel", 32, 2, u16}, {"mID", 34, 1, u8}, {"mChecksumModel", 35, 1, u8}},
              "type 42");
  expect_rows(L::lin_slave_timeout,
              {{"mHeader", 0, 32, bytes},
               {"mChannel", 32, 2, u16},
               {"mSlaveID", 34, 1, u8},
               {"mStateID", 35, 1, u8},
               {"mFollowStateID", 36, 4, u32}},
              "type 16");
  expect_rows(L::lin_baudrate_event,
              {{"mHeader", 0, 32, bytes}, {"mChannel", 32, 2, u16}, {"mDummy", 34, 2, u16}, {"mBaudrate", 36, 4, i32}},
              "type 19");
  expect_rows(L::lin_sleep_mode_event,
              {{"mHeader", 0, 32, bytes}, {"mChannel", 32, 2, u16}, {"mReason", 34, 1, u8}, {"mFlags", 35, 1, u8}},
              "type 20");
  expect_rows(L::lin_unexpected_wakeup,
              {{"mHeader", 0, 32, bytes},
               {"mLinBusEvent", 32, 16, bytes},
               {"mWidth", 48, 8, u64},
               {"mSignal", 56, 1, u8},
               {"mReserved", 57, 7, bytes}},
              "type 87");
  expect_rows(L::lin_disturbance_event,
              {{"mHeader", 0, 32, bytes},
               {"mChannel", 32, 2, u16},
               {"mID", 34, 1, u8},
               {"mDisturbingFrameID", 35, 1, u8},
               {"mDisturbanceType", 36, 4, u32},
               {"mByteIndex", 40, 4, u32},
               {"mBitIndex", 44, 4, u32},
               {"mBitOffsetInSixteenthBits", 48, 4, u32},
               {"mDisturbanceLengthInSixteenthBits", 52, 4, u32}},
              "type 89");
}

// ---------------------------------------------------------------------------
// The event structures nested in one another (LIN §3.1.4 to §3.1.7), read
// and written through the shared codec's nested path against a 112-byte
// image written here byte by byte from the measured offsets:
//   bus event at 0: start of frame 0..7, baud rate 8..11, channel 12..13,
//     reserved 14..15;
//   synch field event at 0: the bus event, break length 16..23, delimiter
//     length 24..31;
//   message descriptor at 0: the synch field event, supplier ID 32..33,
//     message ID 34..35, NAD 36, ID 37, frame length 38, checksum model 39;
//   databyte timestamp event at 0: the message descriptor, nine 8-byte
//     timestamps at 40 + 8j.
// Every value has distinct bytes, so a member read or written at a wrong
// offset or width shows.

namespace {

std::vector<std::byte> helpers_image() {
  std::vector<std::byte> v(112, std::byte{0});
  const auto put = [&v](std::size_t at, std::uint64_t value, std::size_t width) {
    for (std::size_t i = 0; i < width; ++i) {
      v.at(at + i) = static_cast<std::byte>((value >> (8 * i)) & 0xFF);
    }
  };
  put(0, 0x0807060504030201u, 8);   // start of frame
  put(8, 0x0C0B0A09u, 4);           // baud rate
  put(12, 0x0E0D, 2);               // channel
  put(14, 0x100F, 2);               // reserved
  put(16, 0x1817161514131211u, 8);  // break length
  put(24, 0x201F1E1D1C1B1A19u, 8);  // delimiter length
  put(32, 0x2221, 2);               // supplier ID
  put(34, 0x2423, 2);               // message ID
  put(36, 0x25, 1);                 // NAD
  put(37, 0x26, 1);                 // ID
  put(38, 0x27, 1);                 // frame length
  put(39, 0x28, 1);                 // checksum model
  for (std::size_t j = 0; j < 9; ++j) {
    put(40 + 8 * j, 0x4000000000000000u + 0x0101010101010101u * (j + 1) + 0x0706050403020100u, 8);
  }
  return v;
}

blfx::lin_databyte_timestamp_event helpers_value() {
  blfx::lin_databyte_timestamp_event e;
  auto& d = e.lin_msg_descr_event;
  auto& f = d.lin_synch_field_event;
  f.lin_bus_event.sof = 0x0807060504030201u;
  f.lin_bus_event.event_baudrate = 0x0C0B0A09u;
  f.lin_bus_event.channel = 0x0E0D;
  f.lin_bus_event.reserved = {std::byte{0x0F}, std::byte{0x10}};
  f.synch_break_length = 0x1817161514131211u;
  f.synch_del_length = 0x201F1E1D1C1B1A19u;
  d.supplier_id = 0x2221;
  d.message_id = 0x2423;
  d.nad = 0x25;
  d.id = 0x26;
  d.dlc = 0x27;
  d.checksum_model = 0x28;
  for (std::size_t j = 0; j < 9; ++j) {
    e.databyte_timestamps[j] = 0x4000000000000000u + 0x0101010101010101u * (j + 1) + 0x0706050403020100u;
  }
  return e;
}

}  // namespace

TEST(LinHelpers, NestedHelperOffsets) {
  using namespace blfx::detail;
  const auto image = helpers_image();
  const std::span<const std::byte> in{image};
  const auto want = helpers_value();

  // Read at each level: each structure from its own first bytes.
  EXPECT_EQ(read_value<blfx::lin_bus_event>(in.first(16)), want.lin_msg_descr_event.lin_synch_field_event.lin_bus_event);
  EXPECT_EQ(read_value<blfx::lin_synch_field_event>(in.first(32)), want.lin_msg_descr_event.lin_synch_field_event);
  EXPECT_EQ(read_value<blfx::lin_message_descriptor>(in.first(40)), want.lin_msg_descr_event);
  const auto got = read_value<blfx::lin_databyte_timestamp_event>(in);
  EXPECT_EQ(got, want);
  EXPECT_EQ(got.lin_msg_descr_event.dlc, 0x27u);
  EXPECT_EQ(got.databyte_timestamps[0], 0x4807060504030201u);  // bytes 40..47
  EXPECT_EQ(got.databyte_timestamps[8], 0x500F0E0D0C0B0A09u);  // bytes 104..111

  // Written at an offset inside a larger buffer (as an object holds it, at
  // 32): exactly the image's bytes there, nothing around them.
  std::vector<std::byte> out(32 + 112 + 8, std::byte{0});
  write_value(std::span<std::byte>{out}, 32, want);
  std::vector<std::byte> expected(32, std::byte{0});
  expected.insert(expected.end(), image.begin(), image.end());
  expected.resize(out.size(), std::byte{0});
  EXPECT_EQ(out, expected);
}
