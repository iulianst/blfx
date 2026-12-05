// The layout rows of the MOST objects (src/types/layouts/most.inc) against a
// table written here by hand from the measured C structure layouts
// (docs/format-notes.md §11, §12.5): every row's name (the document's member
// name, reserved_<offset> for a member the document does not list), disk
// offset, size, kind, and its 64-bit and 32-bit Windows offsets, which for
// the fixed-size objects equal the disk offset (the structures hold no
// pointers); for the variable-length objects the pointer row is the 32-bit
// slot with the 64-bit pointer's offset, and each part row pairs it with its
// length member. Then each table's
// header row against the type table's header for its type (32 bytes, or 40
// for the version-2 header) and its end against the type's size. The
// hand-image tests (objects_most_test.cpp) cover the disk offsets through
// the codec; the names, kinds and memory offsets, which the C interface will
// use, are checked only here.
#include "types/layouts/most.inc"
#include "types/type_table.hpp"

#include <gtest/gtest.h>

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
constexpr member_kind i16 = member_kind::i16;
constexpr member_kind i32 = member_kind::i32;
constexpr member_kind bytes = member_kind::bytes;
constexpr member_kind reserved = member_kind::reserved;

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

TEST(MostLayoutRows, MatchMeasuredLayouts) {
  expect_rows(L::most_spy,
              {{"mHeader", 0, 32, bytes},
               {"mChannel", 32, 2, u16},
               {"mDir", 34, 1, u8},
               {"reserved_35", 35, 1, reserved},
               {"mSourceAdr", 36, 4, u32},
               {"mDestAdr", 40, 4, u32},
               {"mMsg", 44, 17, bytes},
               {"reserved_61", 61, 1, reserved},
               {"mRTyp", 62, 2, u16},
               {"mRTypAdr", 64, 1, u8},
               {"mState", 65, 1, u8},
               {"reserved_66", 66, 1, reserved},
               {"mAckNack", 67, 1, u8},
               {"mCRC", 68, 4, u32}},
              "type 22");
  expect_rows(L::most_ctrl,
              {{"mHeader", 0, 32, bytes},
               {"mChannel", 32, 2, u16},
               {"mDir", 34, 1, u8},
               {"reserved_35", 35, 1, reserved},
               {"mSourceAdr", 36, 4, u32},
               {"mDestAdr", 40, 4, u32},
               {"mMsg", 44, 17, bytes},
               {"reserved_61", 61, 1, reserved},
               {"mRTyp", 62, 2, u16},
               {"mRTypAdr", 64, 1, u8},
               {"mState", 65, 1, u8},
               {"reserved_66", 66, 1, reserved},
               {"mAckNack", 67, 1, u8}},
              "type 23");
  expect_rows(L::most_light_lock, {{"mHeader", 0, 32, bytes}, {"mChannel", 32, 2, u16}, {"mState", 34, 2, i16}},
              "type 24");
  expect_rows(L::most_statistic,
              {{"mHeader", 0, 32, bytes},
               {"mChannel", 32, 2, u16},
               {"mPktCnt", 34, 2, u16},
               {"mFrmCnt", 36, 4, i32},
               {"mLightCnt", 40, 4, i32},
               {"mBufferLevel", 44, 4, i32}},
              "type 25");
  expect_rows(L::most_hw_mode,
              {{"mHeader", 0, 40, bytes},
               {"mChannel", 40, 2, u16},
               {"reserved_42", 42, 2, reserved},
               {"mHWMode", 44, 2, u16},
               {"mHWModeMask", 46, 2, u16}},
              "type 34");
  expect_rows(L::most_reg,
              {{"mHeader", 0, 40, bytes},
               {"mChannel", 40, 2, u16},
               {"mSubType", 42, 1, u8},
               {"reserved_43", 43, 1, reserved},
               {"mHandle", 44, 4, u32},
               {"mOffset", 48, 4, u32},
               {"mChip", 52, 2, u16},
               {"mRegDataLen", 54, 2, u16},
               {"mRegData", 56, 16, bytes}},
              "type 35");
  expect_rows(L::most_gen_reg,
              {{"mHeader", 0, 40, bytes},
               {"mChannel", 40, 2, u16},
               {"mSubType", 42, 1, u8},
               {"reserved_43", 43, 1, reserved},
               {"mHandle", 44, 4, u32},
               {"mRegId", 48, 2, u16},
               {"reserved_50", 50, 2, reserved},
               {"reserved_52", 52, 4, reserved},
               {"mRegValue", 56, 8, u64}},
              "type 36");
  expect_rows(L::most_net_state,
              {{"mHeader", 0, 40, bytes},
               {"mChannel", 40, 2, u16},
               {"mStateNew", 42, 2, u16},
               {"mStateOld", 44, 2, u16},
               {"reserved_46", 46, 2, reserved}},
              "type 37");
  expect_rows(L::most_data_lost,
              {{"mHeader", 0, 40, bytes},
               {"mChannel", 40, 2, u16},
               {"reserved_42", 42, 2, reserved},
               {"mInfo", 44, 4, u32},
               {"mLostMsgsCtrl", 48, 4, u32},
               {"mLostMsgsAsync", 52, 4, u32},
               {"mLastGoodTimeStampNS", 56, 8, u64},
               {"mNextGoodTimeStampNS", 64, 8, u64}},
              "type 38");
  expect_rows(L::most_trigger,
              {{"mHeader", 0, 40, bytes},
               {"mChannel", 40, 2, u16},
               {"reserved_42", 42, 2, reserved},
               {"mMode", 44, 2, u16},
               {"mHW", 46, 2, u16},
               {"mPreviousTriggerValue", 48, 4, u32},
               {"mCurrentTriggerValue", 52, 4, u32}},
              "type 39");
  expect_rows(L::most_statistic_ex,
              {{"mHeader", 0, 40, bytes},
               {"mChannel", 40, 2, u16},
               {"reserved_42", 42, 2, reserved},
               {"mCodingErrors", 44, 4, u32},
               {"mFrameCounter", 48, 4, u32}},
              "type 67");
  expect_rows(L::most_tx_light, {{"mHeader", 0, 40, bytes}, {"mChannel", 40, 2, u16}, {"mState", 42, 2, u16}},
              "type 68");
  expect_rows(L::most_stress,
              {{"mHeader", 0, 40, bytes},
               {"mChannel", 40, 2, u16},
               {"mState", 42, 2, u16},
               {"mMode", 44, 2, u16},
               {"reserved_46", 46, 2, reserved}},
              "type 70");
  expect_rows(L::most_system_event,
              {{"mHeader", 0, 40, bytes},
               {"mChannel", 40, 2, u16},
               {"mId", 42, 2, u16},
               {"mValue", 44, 4, u32},
               {"mValueOld", 48, 4, u32}},
              "type 82");
  expect_rows(L::most_ecl,
              {{"mHeader", 0, 40, bytes},
               {"mChannel", 40, 2, u16},
               {"mMode", 42, 2, u16},
               {"mEclState", 44, 2, u16},
               {"reserved_46", 46, 2, reserved}},
              "type 95");
}

// Each table's header row is as wide as the header the type table names for
// its type (the shared codec stops the process otherwise), and its last row
// ends inside the type's size, which the type table and the hand values
// below agree on (format-notes §10, §12.5).
TEST(MostLayoutRows, HeaderRowIsTheTypesHeader) {
  struct table {
    std::uint32_t number;
    std::span<const member_row> rows;
    std::uint16_t header_size;
    std::uint32_t size;
  };
  const std::vector<table> tables = {
      {22, L::most_spy, 32, 72},           {23, L::most_ctrl, 32, 72},          {24, L::most_light_lock, 32, 40},
      {25, L::most_statistic, 32, 48},     {34, L::most_hw_mode, 40, 48},       {35, L::most_reg, 40, 72},
      {36, L::most_gen_reg, 40, 64},       {37, L::most_net_state, 40, 48},     {38, L::most_data_lost, 40, 72},
      {39, L::most_trigger, 40, 56},       {67, L::most_statistic_ex, 40, 56},  {68, L::most_tx_light, 40, 48},
      {70, L::most_stress, 40, 48},        {82, L::most_system_event, 40, 56},  {95, L::most_ecl, 40, 48},
  };
  for (const table& t : tables) {
    const blfx::detail::type_row* row = blfx::detail::find_type(t.number);
    ASSERT_NE(row, nullptr) << t.number;
    EXPECT_EQ(row->header_size, t.header_size) << t.number;
    EXPECT_EQ(row->header_version, t.header_size == 40 ? 2u : 1u) << t.number;
    EXPECT_EQ(row->disk_fixed_size, t.size) << t.number;
    EXPECT_EQ(t.rows[0].size, row->header_size) << t.number;
    const member_row& last = t.rows[t.rows.size() - 1];
    EXPECT_LE(std::uint64_t{last.disk_offset} + last.size, row->disk_fixed_size) << t.number;
  }
}

namespace {

struct hand_var_row {
  std::string_view name;
  std::uint32_t offset, size;
  member_kind kind;
  std::uint32_t mem64, mem32;
};

struct hand_part {
  std::string_view name;
  std::uint32_t length_disk;
  std::uint8_t width;
  std::uint32_t p64, p32;
};

void expect_var_rows(std::span<const member_row> rows, const std::vector<hand_var_row>& hand, std::string_view what) {
  ASSERT_EQ(rows.size(), hand.size()) << what;
  for (std::size_t i = 0; i < hand.size(); ++i) {
    EXPECT_EQ(rows[i].name, hand[i].name) << what << " row " << i;
    EXPECT_EQ(rows[i].disk_offset, hand[i].offset) << what << " row " << i;
    EXPECT_EQ(rows[i].size, hand[i].size) << what << " row " << i;
    EXPECT_EQ(rows[i].kind, hand[i].kind) << what << " row " << i;
    EXPECT_EQ(rows[i].mem64_offset, hand[i].mem64) << what << " row " << i;
    EXPECT_EQ(rows[i].mem32_offset, hand[i].mem32) << what << " row " << i;
  }
}

void expect_parts(std::span<const blfx::detail::variable_part_row> parts, const std::vector<hand_part>& hand,
                  std::string_view what) {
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

constexpr member_kind pointer = member_kind::pointer;

// The 150 message and packet (types 76, 77) share every row but the last
// two; so do the 50 message and packet (84, 85).
std::vector<hand_var_row> most150_rows(std::string_view length, std::string_view data) {
  return {{"mHeader", 0, 40, bytes, 0, 0},         {"mChannel", 40, 2, u16, 40, 40},
          {"mDir", 42, 1, u8, 42, 42},             {"reserved_43", 43, 1, reserved, 43, 43},
          {"mSourceAdr", 44, 4, u32, 44, 44},      {"mDestAdr", 48, 4, u32, 48, 48},
          {"mTransferType", 52, 1, u8, 52, 52},    {"mState", 53, 1, u8, 53, 53},
          {"mAckNack", 54, 1, u8, 54, 54},         {"reserved_55", 55, 1, reserved, 55, 55},
          {"mCRC", 56, 4, u32, 56, 56},            {"mPAck", 60, 1, u8, 60, 60},
          {"mCAck", 61, 1, u8, 61, 61},            {"mPriority", 62, 1, u8, 62, 62},
          {"mPIndex", 63, 1, u8, 63, 63},          {length, 64, 4, u32, 64, 64},
          {data, 68, 4, pointer, 72, 68}};
}

std::vector<hand_var_row> most50_rows(std::string_view length, std::string_view data) {
  return {{"mHeader", 0, 40, bytes, 0, 0},         {"mChannel", 40, 2, u16, 40, 40},
          {"mDir", 42, 1, u8, 42, 42},             {"reserved_43", 43, 1, reserved, 43, 43},
          {"mSourceAdr", 44, 4, u32, 44, 44},      {"mDestAdr", 48, 4, u32, 48, 48},
          {"mTransferType", 52, 1, u8, 52, 52},    {"mState", 53, 1, u8, 53, 53},
          {"mAckNack", 54, 1, u8, 54, 54},         {"reserved_55", 55, 1, reserved, 55, 55},
          {"mCRC", 56, 4, u32, 56, 56},            {"reserved_60", 60, 1, reserved, 60, 60},
          {"reserved_61", 61, 1, reserved, 61, 61}, {"mPriority", 62, 1, u8, 62, 62},
          {"reserved_63", 63, 1, reserved, 63, 63}, {length, 64, 4, u32, 64, 64},
          {data, 68, 4, pointer, 72, 68}};
}

std::vector<hand_var_row> fragment150_rows() {
  return {{"mHeader", 0, 40, bytes, 0, 0},
          {"mChannel", 40, 2, u16, 40, 40},
          {"reserved_42", 42, 1, reserved, 42, 42},
          {"mAckNack", 43, 1, u8, 43, 43},
          {"mValidMask", 44, 4, u32, 44, 44},
          {"mSourceAdr", 48, 4, u32, 48, 48},
          {"mDestAdr", 52, 4, u32, 52, 52},
          {"mPAck", 56, 1, u8, 56, 56},
          {"mCAck", 57, 1, u8, 57, 57},
          {"mPriority", 58, 1, u8, 58, 58},
          {"mPIndex", 59, 1, u8, 59, 59},
          {"mCRC", 60, 4, u32, 60, 60},
          {"mDataLen", 64, 4, u32, 64, 64},
          {"mDataLenAnnounced", 68, 4, u32, 68, 68},
          {"mFirstDataLen", 72, 4, u32, 72, 72},
          {"mFirstData", 76, 4, pointer, 80, 76}};
}

}  // namespace

// The variable-length MOST objects: disk offsets are the 32-bit structure's;
// a pointer row is the 32-bit 4-byte slot with the 64-bit pointer's offset.
TEST(MostVarLayoutRows, MatchMeasuredLayouts) {
  // Type 32 (no member table in MOST §3.6; by position, format-notes
  // §12.7): version-1 header, fixed part 64, the pointer slot at 60.
  expect_var_rows(L::most_pkt,
                  {{"mHeader", 0, 32, bytes, 0, 0},
                   {"mChannel", 32, 2, u16, 32, 32},
                   {"mDir", 34, 1, u8, 34, 34},
                   {"reserved_35", 35, 1, reserved, 35, 35},
                   {"mSourceAdr", 36, 4, u32, 36, 36},
                   {"mDestAdr", 40, 4, u32, 40, 40},
                   {"mArbitration", 44, 1, u8, 44, 44},
                   {"mTimeRes", 45, 1, u8, 45, 45},
                   {"mQuadsToFollow", 46, 1, u8, 46, 46},
                   {"mCRC", 48, 2, u16, 48, 48},
                   {"mPriority", 50, 1, u8, 50, 50},
                   {"mTransferType", 51, 1, u8, 51, 51},
                   {"mState", 52, 1, u8, 52, 52},
                   {"mPktDataLength", 56, 4, u32, 56, 56},
                   {"mPktData", 60, 4, pointer, 64, 60}},
                  "type 32");
  expect_parts(L::most_pkt_parts, {{"mPktData", 56, 4, 64, 60}}, "type 32");
  expect_var_rows(L::most_pkt2,
                  {{"mHeader", 0, 40, bytes, 0, 0},
                   {"mChannel", 40, 2, u16, 40, 40},
                   {"mDir", 42, 1, u8, 42, 42},
                   {"reserved_43", 43, 1, reserved, 43, 43},
                   {"mSourceAdr", 44, 4, u32, 44, 44},
                   {"mDestAdr", 48, 4, u32, 48, 48},
                   {"mArbitration", 52, 1, u8, 52, 52},
                   {"mTimeRes", 53, 1, u8, 53, 53},
                   {"mQuadsToFollow", 54, 1, u8, 54, 54},
                   {"mCRC", 56, 2, u16, 56, 56},
                   {"mPriority", 58, 1, u8, 58, 58},
                   {"mTransferType", 59, 1, u8, 59, 59},
                   {"mState", 60, 1, u8, 60, 60},
                   {"mPktDataLength", 64, 4, u32, 64, 64},
                   {"mPktData", 68, 4, pointer, 72, 68}},
                  "type 33");
  expect_parts(L::most_pkt2_parts, {{"mPktData", 64, 4, 72, 68}}, "type 33");
  expect_var_rows(L::most_alloc_tab,
                  {{"mHeader", 0, 40, bytes, 0, 0},
                   {"mChannel", 40, 2, u16, 40, 40},
                   {"mLength", 42, 2, u16, 42, 42},
                   {"mTableData", 44, 4, pointer, 48, 44}},
                  "type 69");
  expect_parts(L::most_alloc_tab_parts, {{"mTableData", 42, 2, 48, 44}}, "type 69");
  expect_var_rows(L::most150_message, most150_rows("mMsgLen", "mMsg"), "type 76");
  expect_parts(L::most150_message_parts, {{"mMsg", 64, 4, 72, 68}}, "type 76");
  expect_var_rows(L::most150_pkt, most150_rows("mPktDataLength", "mPktData"), "type 77");
  expect_parts(L::most150_pkt_parts, {{"mPktData", 64, 4, 72, 68}}, "type 77");
  expect_var_rows(L::most_ethernet_pkt,
                  {{"mHeader", 0, 40, bytes, 0, 0},
                   {"mChannel", 40, 2, u16, 40, 40},
                   {"mDir", 42, 1, u8, 42, 42},
                   {"reserved_43", 43, 1, reserved, 43, 43},
                   {"mSourceMacAdr", 48, 8, u64, 48, 48},
                   {"mDestMacAdr", 56, 8, u64, 56, 56},
                   {"mTransferType", 64, 1, u8, 64, 64},
                   {"mState", 65, 1, u8, 65, 65},
                   {"mAckNack", 66, 1, u8, 66, 66},
                   {"reserved_67", 67, 1, reserved, 67, 67},
                   {"mCRC", 68, 4, u32, 68, 68},
                   {"mPAck", 72, 1, u8, 72, 72},
                   {"mCAck", 73, 1, u8, 73, 73},
                   {"reserved_74", 74, 2, reserved, 74, 74},
                   {"mPktDataLength", 76, 4, u32, 76, 76},
                   {"mPktData", 80, 4, pointer, 80, 80}},
                  "type 78");
  expect_parts(L::most_ethernet_pkt_parts, {{"mPktData", 76, 4, 80, 80}}, "type 78");
  expect_var_rows(L::most150_message_fragment, fragment150_rows(), "type 79");
  expect_parts(L::most150_message_fragment_parts, {{"mFirstData", 72, 4, 80, 76}}, "type 79");
  expect_var_rows(L::most150_pkt_fragment, fragment150_rows(), "type 80");
  expect_parts(L::most150_pkt_fragment_parts, {{"mFirstData", 72, 4, 80, 76}}, "type 80");
  expect_var_rows(L::most_ethernet_pkt_fragment,
                  {{"mHeader", 0, 40, bytes, 0, 0},
                   {"mChannel", 40, 2, u16, 40, 40},
                   {"reserved_42", 42, 1, reserved, 42, 42},
                   {"mAckNack", 43, 1, u8, 43, 43},
                   {"mValidMask", 44, 4, u32, 44, 44},
                   {"mSourceMacAdr", 48, 8, u64, 48, 48},
                   {"mDestMacAdr", 56, 8, u64, 56, 56},
                   {"mPAck", 64, 1, u8, 64, 64},
                   {"mCAck", 65, 1, u8, 65, 65},
                   {"reserved_66", 66, 2, reserved, 66, 66},
                   {"mCRC", 68, 4, u32, 68, 68},
                   {"mDataLen", 72, 4, u32, 72, 72},
                   {"mDataLenAnnounced", 76, 4, u32, 76, 76},
                   {"mFirstDataLen", 80, 4, u32, 80, 80},
                   {"mFirstData", 84, 4, pointer, 88, 84}},
                  "type 81");
  expect_parts(L::most_ethernet_pkt_fragment_parts, {{"mFirstData", 80, 4, 88, 84}}, "type 81");
  expect_var_rows(L::most150_alloc_tab,
                  {{"mHeader", 0, 40, bytes, 0, 0},
                   {"mChannel", 40, 2, u16, 40, 40},
                   {"mEventModeFlags", 42, 2, u16, 42, 42},
                   {"mFreeBytes", 44, 2, u16, 44, 44},
                   {"mLength", 46, 2, u16, 46, 46},
                   {"mTableData", 48, 4, pointer, 48, 48}},
                  "type 83");
  expect_parts(L::most150_alloc_tab_parts, {{"mTableData", 46, 2, 48, 48}}, "type 83");
  expect_var_rows(L::most50_message, most50_rows("mMsgLen", "mMsg"), "type 84");
  expect_parts(L::most50_message_parts, {{"mMsg", 64, 4, 72, 68}}, "type 84");
  expect_var_rows(L::most50_pkt, most50_rows("mPktDataLength", "mPktData"), "type 85");
  expect_parts(L::most50_pkt_parts, {{"mPktData", 64, 4, 72, 68}}, "type 85");
}

// Each variable-length table's header row is the type table's 40-byte
// version-2 header, the table's fixed part (where the type table says the
// parts start) is the hand value below, and the pointer slot, its last row,
// ends exactly there or 4 bytes before it (types 78 and 83 have 4 bytes of
// tail padding after the slot) (format-notes §11, §12.5).
TEST(MostVarLayoutRows, HeaderRowAndFixedPart) {
  struct table {
    std::uint32_t number;
    std::span<const member_row> rows;
    std::uint32_t start;
    std::uint32_t tail;
  };
  const std::vector<table> tables = {
      {33, L::most_pkt2, 72, 0},
      {69, L::most_alloc_tab, 48, 0},
      {76, L::most150_message, 72, 0},
      {77, L::most150_pkt, 72, 0},
      {78, L::most_ethernet_pkt, 88, 4},
      {79, L::most150_message_fragment, 80, 0},
      {80, L::most150_pkt_fragment, 80, 0},
      {81, L::most_ethernet_pkt_fragment, 88, 0},
      {83, L::most150_alloc_tab, 56, 4},
      {84, L::most50_message, 72, 0},
      {85, L::most50_pkt, 72, 0},
  };
  for (const table& t : tables) {
    const blfx::detail::type_row* row = blfx::detail::find_type(t.number);
    ASSERT_NE(row, nullptr) << t.number;
    EXPECT_EQ(row->header_size, 40u) << t.number;
    EXPECT_EQ(row->header_version, 2u) << t.number;
    EXPECT_EQ(row->disk_fixed_size, t.start) << t.number;
    EXPECT_EQ(row->kind, blfx::detail::layout_kind::variable) << t.number;
    EXPECT_EQ(row->variable_parts, 1u) << t.number;
    EXPECT_EQ(t.rows[0].size, row->header_size) << t.number;
    const member_row& last = t.rows[t.rows.size() - 1];
    EXPECT_EQ(last.kind, member_kind::pointer) << t.number;
    EXPECT_EQ(std::uint64_t{last.disk_offset} + last.size + t.tail, row->disk_fixed_size) << t.number;
  }
}
