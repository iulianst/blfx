// The function-like macros of the binlog-compatible C header against the
// results the reference library's macros were measured to give, written out
// here by hand (docs/format-notes.md §17): bit positions, argument order,
// single-bit masking of one-bit arguments, the width of each result whose
// width was measured, and that the composers and extractors are constant
// expressions.
#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstdint>
#include <type_traits>

namespace {

// The two structures the extension-block macros serve: CAN FD 64 message
// (type 101) and CAN FD 64 error frame (type 104), with the offset and the
// object size field set.
template <typename T>
T holder(std::uint8_t offset, std::uint32_t object_size) {
  T h{};
  h.mHeader.mBase.mObjectSize = object_size;
  h.mExtDataOffset = offset;
  return h;
}

template <typename T>
void expect_has_ext(std::uint8_t offset, std::uint32_t object_size, bool expected) {
  T h = holder<T>(offset, object_size);
  const T c = holder<T>(offset, object_size);
  EXPECT_EQ(BLHasExtFrameData(&h), expected) << int{offset} << " " << object_size;
  EXPECT_EQ(BLHasExtFrameData(&c), expected) << int{offset} << " " << object_size;
}

template <typename T>
void expect_has_ext_vectors() {
  expect_has_ext<T>(76, 80, false);
  expect_has_ext<T>(76, 84, true);
  expect_has_ext<T>(136, 144, true);
  expect_has_ext<T>(136, 88, false);
  expect_has_ext<T>(144, 152, true);
  expect_has_ext<T>(0, 0, false);
  expect_has_ext<T>(0, 144, false);
  expect_has_ext<T>(0, 0xFFFFFFFFu, false);
  // The largest offset against the largest size: computed without overflow.
  expect_has_ext<T>(255, 0xFFFFFFFFu, true);
  expect_has_ext<T>(255, 262, false);
  expect_has_ext<T>(255, 263, true);
}

template <typename T>
void expect_ext_ptr() {
  for (const std::uint8_t offset : {std::uint8_t{0}, std::uint8_t{76}, std::uint8_t{136},
                                    std::uint8_t{255}}) {
    T h = holder<T>(offset, 0);
    VBLCANFDExtFrameData* p = BLExtFrameDataPtr(&h);
    EXPECT_EQ(reinterpret_cast<std::uintptr_t>(p), reinterpret_cast<std::uintptr_t>(&h) + offset)
        << int{offset};
    const T c = holder<T>(offset, 0);
    EXPECT_EQ(reinterpret_cast<std::uintptr_t>(BLExtFrameDataPtr(&c)),
              reinterpret_cast<std::uintptr_t>(&c) + offset)
        << int{offset};
  }
}

}  // namespace

// Each composer and extractor is a constant expression: a constexpr
// variable takes it.
TEST(CabiMacros, ConstantExpressions) {
  constexpr std::uint8_t dir = CAN_MSG_DIR(0x88);
  constexpr std::uint8_t bits = CAN_MSG_RTR(0x80) | CAN_MSG_WU(0x40) | CAN_MSG_NERR(0x20);
  constexpr std::uint8_t can = CAN_MSG_FLAGS(1, 1);
  constexpr std::uint8_t can_ext = CAN_MSG_FLAGS_EXT(1, 1, 1, 1);
  constexpr std::uint8_t fd_bits = CAN_FD_MSG_EDL(1) | CAN_FD_MSG_BRS(2) | CAN_FD_MSG_ESI(4);
  constexpr std::uint8_t fd = CAN_FD_MSG_FLAGS(1, 1, 1);
  constexpr int db_parts = APPTEXT_DBCHANNELINFO_VERSION(0x01020304u) +
                           APPTEXT_DBCHANNELINFO_CHANNEL(0x01020304u) +
                           APPTEXT_DBCHANNELINFO_BUSTYPE(0x01020304u) +
                           APPTEXT_DBCHANNELINFO_CANFD(0x01020304u);
  constexpr std::uint32_t db = APPTEXT_DBCHANNELINFO_FLAGS(2, 0x0B, 3, 1);
  constexpr int trace_parts = APPTEXT_TRACELINE_SOURCE(0x3Fu) +
                              APPTEXT_TRACELINE_SHOWINTRACE(0x3Fu) +
                              APPTEXT_TRACELINE_TEXTONLY(0x3Fu);
  constexpr std::uint32_t trace = APPTEXT_TRACELINE_FLAGS(1, 1, 1);
  EXPECT_EQ(dir, 8);
  EXPECT_EQ(bits, 1);
  EXPECT_EQ(can, 0x81);
  EXPECT_EQ(can_ext, 0xE1);
  EXPECT_EQ(fd_bits, 1);
  EXPECT_EQ(fd, 7);
  EXPECT_EQ(db_parts, 4 + 3 + 2 + 1);
  EXPECT_EQ(db, 0x010B0302u);
  EXPECT_EQ(trace_parts, 0xF + 1 + 1);
  EXPECT_EQ(trace, 0x31u);
}

TEST(CabiMacros, CanMessageExtractors) {
  EXPECT_EQ(CAN_MSG_DIR(0x00), 0);
  EXPECT_EQ(CAN_MSG_DIR(0x88), 8);
  EXPECT_EQ(CAN_MSG_DIR(0xFF), 15);
  EXPECT_EQ(CAN_MSG_DIR(0x12345678u), 8);
  EXPECT_EQ(CAN_MSG_RTR(0x80), 1);
  EXPECT_EQ(CAN_MSG_RTR(0x7F), 0);
  EXPECT_EQ(CAN_MSG_WU(0x40), 1);
  EXPECT_EQ(CAN_MSG_WU(0xBF), 0);
  EXPECT_EQ(CAN_MSG_NERR(0x20), 1);
  EXPECT_EQ(CAN_MSG_NERR(0xDF), 0);
  EXPECT_EQ(CAN_MSG_RTR(0xFFFFFFFFu), 1);
  EXPECT_EQ(CAN_MSG_WU(0x5A), 1);
  EXPECT_EQ(CAN_MSG_NERR(0xA5), 1);
  EXPECT_EQ(CAN_MSG_NERR(0x5A), 0);
}

TEST(CabiMacros, CanMessageComposers) {
  EXPECT_EQ(CAN_MSG_FLAGS(0, 0), 0x00);
  EXPECT_EQ(CAN_MSG_FLAGS(1, 1), 0x81);
  EXPECT_EQ(CAN_MSG_FLAGS(0xF, 0), 0x0F);
  EXPECT_EQ(CAN_MSG_FLAGS(0x10, 0), 0x00);
  EXPECT_EQ(CAN_MSG_FLAGS(0x100, 0), 0x00);
  EXPECT_EQ(CAN_MSG_FLAGS(0, 2), 0x00);
  EXPECT_EQ(CAN_MSG_FLAGS(0, 3), 0x80);
  EXPECT_EQ(CAN_MSG_FLAGS(0, 0x10), 0x00);
  EXPECT_EQ(CAN_MSG_FLAGS(0, 0x100), 0x00);
  EXPECT_EQ(CAN_MSG_FLAGS_EXT(1, 1, 1, 1), 0xE1);
  EXPECT_EQ(CAN_MSG_FLAGS_EXT(0xFF, 0xFF, 0xFF, 0xFF), 0xEF);
  EXPECT_EQ(CAN_MSG_FLAGS_EXT(0, 0, 1, 0), 0x40);
  EXPECT_EQ(CAN_MSG_FLAGS_EXT(0, 0, 0, 1), 0x20);
  // Only bit 0 of a one-bit argument counts: 2 gives 0, 3 gives the bit.
  EXPECT_EQ(CAN_MSG_FLAGS_EXT(0, 2, 0, 0), 0x00);
  EXPECT_EQ(CAN_MSG_FLAGS_EXT(0, 3, 0, 0), 0x80);
  EXPECT_EQ(CAN_MSG_FLAGS_EXT(0, 0, 2, 0), 0x00);
  EXPECT_EQ(CAN_MSG_FLAGS_EXT(0, 0, 3, 0), 0x40);
  EXPECT_EQ(CAN_MSG_FLAGS_EXT(0, 0, 0, 2), 0x00);
  EXPECT_EQ(CAN_MSG_FLAGS_EXT(0, 0, 0, 3), 0x20);
}

TEST(CabiMacros, CanFdFlags) {
  EXPECT_EQ(CAN_FD_MSG_EDL(0x01), 1);
  EXPECT_EQ(CAN_FD_MSG_EDL(0xFE), 0);
  EXPECT_EQ(CAN_FD_MSG_BRS(0x02), 1);
  EXPECT_EQ(CAN_FD_MSG_BRS(0xFD), 0);
  EXPECT_EQ(CAN_FD_MSG_ESI(0x04), 1);
  EXPECT_EQ(CAN_FD_MSG_ESI(0xFB), 0);
  EXPECT_EQ(CAN_FD_MSG_ESI(0x5A), 0);
  EXPECT_EQ(CAN_FD_MSG_BRS(0x5A), 1);
  // The eight combinations of 0 and 1 give 0 to 7.
  EXPECT_EQ(CAN_FD_MSG_FLAGS(0, 0, 0), 0);
  EXPECT_EQ(CAN_FD_MSG_FLAGS(1, 0, 0), 1);
  EXPECT_EQ(CAN_FD_MSG_FLAGS(0, 1, 0), 2);
  EXPECT_EQ(CAN_FD_MSG_FLAGS(1, 1, 0), 3);
  EXPECT_EQ(CAN_FD_MSG_FLAGS(0, 0, 1), 4);
  EXPECT_EQ(CAN_FD_MSG_FLAGS(1, 0, 1), 5);
  EXPECT_EQ(CAN_FD_MSG_FLAGS(0, 1, 1), 6);
  EXPECT_EQ(CAN_FD_MSG_FLAGS(1, 1, 1), 7);
  EXPECT_EQ(CAN_FD_MSG_FLAGS(2, 0, 0), 0);
  EXPECT_EQ(CAN_FD_MSG_FLAGS(3, 0, 0), 1);
  EXPECT_EQ(CAN_FD_MSG_FLAGS(0, 2, 0), 0);
  EXPECT_EQ(CAN_FD_MSG_FLAGS(0, 3, 0), 2);
  EXPECT_EQ(CAN_FD_MSG_FLAGS(0, 0, 2), 0);
  EXPECT_EQ(CAN_FD_MSG_FLAGS(0, 0, 3), 4);
}

TEST(CabiMacros, DbChannelInfo) {
  EXPECT_EQ(APPTEXT_DBCHANNELINFO_VERSION(0x12345678u), 0x78);
  EXPECT_EQ(APPTEXT_DBCHANNELINFO_CHANNEL(0x12345678u), 0x56);
  EXPECT_EQ(APPTEXT_DBCHANNELINFO_BUSTYPE(0x12345678u), 0x34);
  EXPECT_EQ(APPTEXT_DBCHANNELINFO_CANFD(0x12345678u), 0);
  EXPECT_EQ(APPTEXT_DBCHANNELINFO_CANFD(0x01000000u), 1);
  EXPECT_EQ(APPTEXT_DBCHANNELINFO_CANFD(0xFFFFFFFFu), 1);
  EXPECT_EQ(APPTEXT_DBCHANNELINFO_CANFD(0xFEFFFFFFu), 0);
  // The second argument is the bus type (bits 16-23), the third the channel
  // (bits 8-15).
  EXPECT_EQ(APPTEXT_DBCHANNELINFO_FLAGS(2, 0x0B, 3, 1), 0x010B0302u);
  EXPECT_EQ(APPTEXT_DBCHANNELINFO_FLAGS(0, 1, 0, 0), 0x00010000u);
  EXPECT_EQ(APPTEXT_DBCHANNELINFO_FLAGS(0, 0, 1, 0), 0x00000100u);
  EXPECT_EQ(APPTEXT_DBCHANNELINFO_FLAGS(0x100, 0x100, 0x100, 0), 0u);
  EXPECT_EQ(APPTEXT_DBCHANNELINFO_FLAGS(0, 0, 0, 2), 0u);
  EXPECT_EQ(APPTEXT_DBCHANNELINFO_FLAGS(0, 0, 0, 3), 0x01000000u);
  EXPECT_EQ(APPTEXT_DBCHANNELINFO_FLAGS(0xFF, 0xFF, 0xFF, 0xFF), 0x01FFFFFFu);
}

TEST(CabiMacros, TraceLine) {
  EXPECT_EQ(APPTEXT_TRACELINE_SOURCE(0x5A), 0xA);
  EXPECT_EQ(APPTEXT_TRACELINE_SHOWINTRACE(0x10), 1);
  EXPECT_EQ(APPTEXT_TRACELINE_SHOWINTRACE(0xEF), 0);
  EXPECT_EQ(APPTEXT_TRACELINE_TEXTONLY(0x20), 1);
  EXPECT_EQ(APPTEXT_TRACELINE_TEXTONLY(0xDF), 0);
  EXPECT_EQ(APPTEXT_TRACELINE_FLAGS(1, 1, 1), 0x31u);
  EXPECT_EQ(APPTEXT_TRACELINE_FLAGS(3, 1, 0), 0x13u);
  EXPECT_EQ(APPTEXT_TRACELINE_FLAGS(0x10, 0, 0), 0u);
  EXPECT_EQ(APPTEXT_TRACELINE_FLAGS(0, 2, 0), 0u);
  EXPECT_EQ(APPTEXT_TRACELINE_FLAGS(0, 3, 0), 0x10u);
  EXPECT_EQ(APPTEXT_TRACELINE_FLAGS(0, 0, 2), 0u);
  EXPECT_EQ(APPTEXT_TRACELINE_FLAGS(0, 0, 3), 0x20u);
}

TEST(CabiMacros, HasExtFrameData) {
  expect_has_ext_vectors<VBLCANFDMessage64>();
  expect_has_ext_vectors<VBLCANFDErrorFrame64>();
}

// The object's address plus the offset, whatever the offset; at the
// structure's own extension block (136 in type 101, 140 in type 104) it is
// that block.
TEST(CabiMacros, ExtFrameDataPtr) {
  expect_ext_ptr<VBLCANFDMessage64>();
  expect_ext_ptr<VBLCANFDErrorFrame64>();
  VBLCANFDMessage64 m = holder<VBLCANFDMessage64>(136, 144);
  m.mExtFrameData.mBTRExtArb = 0x11223344u;
  EXPECT_EQ(BLExtFrameDataPtr(&m), &m.mExtFrameData);
  EXPECT_EQ(BLExtFrameDataPtr(&m)->mBTRExtArb, 0x11223344u);
  VBLCANFDErrorFrame64 e = holder<VBLCANFDErrorFrame64>(140, 152);
  e.mExtFrameData.mBTRExtData = 0x55667788u;
  EXPECT_EQ(BLExtFrameDataPtr(&e), &e.mExtFrameData);
  EXPECT_EQ(BLExtFrameDataPtr(&e)->mBTRExtData, 0x55667788u);
}

// The measured result types: unsigned char for the CAN, CAN FD and app text
// extractors and the CAN composers, unsigned int for the two app text
// composers, bool for BLHasExtFrameData (an int in C, checked by
// source_compat.c), VBLCANFDExtFrameData* for BLExtFrameDataPtr. The
// argument's type does not change them.
TEST(CabiMacros, ResultTypes) {
  using std::is_same_v;
  const auto c = holder<VBLCANFDErrorFrame64>(76, 84);
  auto h = holder<VBLCANFDMessage64>(76, 84);
  static_assert(is_same_v<decltype(CAN_MSG_DIR(0)), unsigned char>);
  static_assert(is_same_v<decltype(CAN_MSG_RTR(0ull)), unsigned char>);
  static_assert(is_same_v<decltype(CAN_MSG_WU(std::uint8_t{0})), unsigned char>);
  static_assert(is_same_v<decltype(CAN_MSG_NERR(0u)), unsigned char>);
  static_assert(is_same_v<decltype(CAN_MSG_FLAGS(0, 0)), unsigned char>);
  static_assert(is_same_v<decltype(CAN_MSG_FLAGS_EXT(0ull, 0ull, 0ull, 0ull)), unsigned char>);
  static_assert(is_same_v<decltype(CAN_FD_MSG_EDL(0)), unsigned char>);
  static_assert(is_same_v<decltype(CAN_FD_MSG_BRS(0)), unsigned char>);
  static_assert(is_same_v<decltype(CAN_FD_MSG_ESI(0)), unsigned char>);
  static_assert(is_same_v<decltype(CAN_FD_MSG_FLAGS(0, 0, 0)), unsigned char>);
  static_assert(is_same_v<decltype(APPTEXT_DBCHANNELINFO_VERSION(0u)), unsigned char>);
  static_assert(is_same_v<decltype(APPTEXT_DBCHANNELINFO_CHANNEL(0)), unsigned char>);
  static_assert(is_same_v<decltype(APPTEXT_DBCHANNELINFO_BUSTYPE(0ull)), unsigned char>);
  static_assert(is_same_v<decltype(APPTEXT_DBCHANNELINFO_CANFD(0)), unsigned char>);
  static_assert(is_same_v<decltype(APPTEXT_DBCHANNELINFO_FLAGS(0, 0, 0, 0)), unsigned int>);
  static_assert(is_same_v<decltype(APPTEXT_DBCHANNELINFO_FLAGS(0ull, 0ull, 0ull, 0ull)), unsigned int>);
  static_assert(is_same_v<decltype(APPTEXT_TRACELINE_SOURCE(0)), unsigned char>);
  static_assert(is_same_v<decltype(APPTEXT_TRACELINE_SHOWINTRACE(0u)), unsigned char>);
  static_assert(is_same_v<decltype(APPTEXT_TRACELINE_TEXTONLY(0)), unsigned char>);
  static_assert(is_same_v<decltype(APPTEXT_TRACELINE_FLAGS(0, 0, 0)), unsigned int>);
  static_assert(is_same_v<decltype(APPTEXT_TRACELINE_FLAGS(std::uint8_t{0}, 0ull, 0)), unsigned int>);
  static_assert(is_same_v<decltype(BLHasExtFrameData(&h)), bool>);
  static_assert(is_same_v<decltype(BLHasExtFrameData(&c)), bool>);
  static_assert(is_same_v<decltype(BLExtFrameDataPtr(&h)), VBLCANFDExtFrameData*>);
  // A const object gives the same non-const pointer in C++ and in C (where
  // a macro cannot carry the const through).
  static_assert(is_same_v<decltype(BLExtFrameDataPtr(&c)), VBLCANFDExtFrameData*>);
  EXPECT_TRUE(BLHasExtFrameData(&h));
  EXPECT_TRUE(BLHasExtFrameData(&c));
}

// The measured widths: one byte for the CAN, CAN FD and app text extractors,
// the CAN composers and BLHasExtFrameData (in C++), four bytes for the two
// app text composers.
TEST(CabiMacros, ResultWidths) {
  const auto h = holder<VBLCANFDMessage64>(76, 84);
  EXPECT_EQ(sizeof(CAN_MSG_DIR(0)), 1u);
  EXPECT_EQ(sizeof(CAN_MSG_RTR(0)), 1u);
  EXPECT_EQ(sizeof(CAN_MSG_WU(0)), 1u);
  EXPECT_EQ(sizeof(CAN_MSG_NERR(0)), 1u);
  EXPECT_EQ(sizeof(CAN_MSG_FLAGS(0, 0)), 1u);
  EXPECT_EQ(sizeof(CAN_MSG_FLAGS_EXT(0, 0, 0, 0)), 1u);
  EXPECT_EQ(sizeof(CAN_FD_MSG_EDL(0)), 1u);
  EXPECT_EQ(sizeof(CAN_FD_MSG_BRS(0)), 1u);
  EXPECT_EQ(sizeof(CAN_FD_MSG_ESI(0)), 1u);
  EXPECT_EQ(sizeof(CAN_FD_MSG_FLAGS(0, 0, 0)), 1u);
  EXPECT_EQ(sizeof(APPTEXT_DBCHANNELINFO_VERSION(0)), 1u);
  EXPECT_EQ(sizeof(APPTEXT_DBCHANNELINFO_CHANNEL(0)), 1u);
  EXPECT_EQ(sizeof(APPTEXT_DBCHANNELINFO_BUSTYPE(0)), 1u);
  EXPECT_EQ(sizeof(APPTEXT_DBCHANNELINFO_CANFD(0)), 1u);
  EXPECT_EQ(sizeof(APPTEXT_TRACELINE_SOURCE(0)), 1u);
  EXPECT_EQ(sizeof(APPTEXT_TRACELINE_SHOWINTRACE(0)), 1u);
  EXPECT_EQ(sizeof(APPTEXT_TRACELINE_TEXTONLY(0)), 1u);
  EXPECT_EQ(sizeof(BLHasExtFrameData(&h)), 1u);
  EXPECT_EQ(sizeof(APPTEXT_DBCHANNELINFO_FLAGS(0, 0, 0, 0)), 4u);
  EXPECT_EQ(sizeof(APPTEXT_TRACELINE_FLAGS(0, 0, 0)), 4u);
}
