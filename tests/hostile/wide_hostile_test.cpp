// Hostile length members and sizes of the test structure (type 118;
// CAN_and_General §3.34; docs/format-notes.md §11, §14), through the public
// API. The three lengths are file fields counting wide characters of a
// width the object's size decides: they are used only when the object holds
// its whole 60-byte fixed part, and the object must then be exactly 60 plus
// 2 or 4 times their sum, products and sum computed in 64 bits; anything
// else is corrupt_object and visit() passes the object on opaque. Nothing is
// allocated from a length (the texts are views into the object).
#include <blfx/object.hpp>
#include <blfx/objects/general.hpp>
#include <blfx/visit.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using blfx::errc;
using blfx::object_flags;

void put(std::vector<std::byte>& v, std::size_t at, std::uint64_t value, std::size_t width) {
  for (std::size_t i = 0; i < width; ++i) {
    v.at(at + i) = static_cast<std::byte>((value >> (8 * i)) & 0xFF);
  }
}

// A type-118 object of `osz` bytes: its header, every byte after it 0x5C,
// then the three lengths at 48, 52, 56 (those that fit in osz).
std::vector<std::byte> object(std::size_t osz, std::uint64_t l1, std::uint64_t l2, std::uint64_t l3) {
  std::vector<std::byte> v(osz, std::byte{0x5C});
  put(v, 0, 0x4A424F4C, 4);
  put(v, 4, 32, 2);
  put(v, 6, 1, 2);
  put(v, 8, osz, 4);
  put(v, 12, 118, 4);
  put(v, 16, 2, 4);
  put(v, 20, 0, 2);
  put(v, 22, 0, 2);
  put(v, 24, 1000, 8);
  const std::uint64_t lengths[] = {l1, l2, l3};
  for (std::size_t j = 0; j < 3; ++j) {
    if (48 + 4 * j + 4 <= osz) {
      put(v, 48 + 4 * j, lengths[j], 4);
    }
  }
  return v;
}

blfx::object_view view_of(const std::vector<std::byte>& bytes) {
  auto v = blfx::object_view::from_bytes(bytes);
  if (!v) {
    throw std::runtime_error(v.error().message);
  }
  return v.value();
}

void expect_refused(const std::vector<std::byte>& bytes, const char* what) {
  auto d = blfx::decode<blfx::test_structure>(view_of(bytes));
  ASSERT_FALSE(d.has_value()) << what << " osz " << bytes.size();
  EXPECT_EQ(d.error().code, errc::corrupt_object) << what;
  const auto flags = blfx::visit(view_of(bytes), [](const auto& x) -> std::optional<object_flags> {
    if constexpr (std::is_same_v<std::decay_t<decltype(x)>, blfx::object_view>) {
      return x.anomalies();
    } else {
      return std::nullopt;
    }
  });
  ASSERT_TRUE(flags.has_value()) << what;
  EXPECT_TRUE(blfx::has(*flags, object_flags::typed_decode_failed)) << what;
  EXPECT_FALSE(blfx::has(*flags, object_flags::typed_unavailable)) << what;
}

// Every size from the header's end to one byte short of the fixed part:
// the members held whole are present, no text, fixed_part_short, whatever
// the lengths say (all ones here); osz - 60 is never formed.
TEST(WideHostile, Osz32to59FixedPartShort) {
  for (std::size_t osz = 32; osz < 60; ++osz) {
    const auto bytes = object(osz, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu);
    auto d = blfx::decode<blfx::test_structure>(view_of(bytes));
    ASSERT_TRUE(d.has_value()) << osz << ": " << d.error().message;
    const auto& s = d.value();
    EXPECT_TRUE(blfx::has(s.anomalies, object_flags::fixed_part_short)) << osz;
    EXPECT_FALSE(s.executing_object_name.has_value()) << osz;
    EXPECT_FALSE(s.name.has_value()) << osz;
    EXPECT_FALSE(s.text.has_value()) << osz;
    EXPECT_EQ(s.text_length.has_value(), osz >= 60) << osz;
    EXPECT_EQ(s.executing_object_name_length.has_value(), osz >= 52) << osz;
  }
}

// Lengths whose products or sum wrap in 32 bits to exactly the room the
// object has: computed in 64 bits, they fit no width.
TEST(WideHostile, ProductOverflow) {
  // 2 * 0x80000000 = 2^32 (0 in 32 bits) at osz 60.
  expect_refused(object(60, 0x80000000u, 0, 0), "2 x 2^31");
  // 4 * 0x40000000 = 2^32 at osz 60; 2 * 0x40000000 = 2^31.
  expect_refused(object(60, 0, 0x40000000u, 0), "4 x 2^30");
  // 2 * 0x80000004 = 2^32 + 8 (8 in 32 bits) at osz 68.
  expect_refused(object(68, 0, 0, 0x80000004u), "2 x (2^31 + 4)");
  // 4 * 0x40000002 = 2^32 + 8 at osz 68.
  expect_refused(object(68, 0x40000002u, 0, 0), "4 x (2^30 + 2)");
}

// Lengths whose sum wraps in 32 bits: 0xFFFFFFFF + 0xFFFFFFFF + 2 = 2^33
// (0 in 32 bits); 0xFFFFFFFF + 1 = 2^32.
TEST(WideHostile, SumOverflow) {
  expect_refused(object(60, 0xFFFFFFFFu, 0xFFFFFFFFu, 2), "sum 2^33");
  expect_refused(object(60, 0xFFFFFFFFu, 1, 0), "sum 2^32");
  expect_refused(object(64, 0xFFFFFFFFu, 0, 3), "sum 2^32 + 2, width 2 gives 4 bytes in 32 bits");
}

// All three lengths all ones, and each alone, in an object 16 bytes longer
// than its fixed part.
TEST(WideHostile, LengthMembersAllOnes) {
  expect_refused(object(76, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu), "all ones");
  expect_refused(object(76, 0xFFFFFFFFu, 0, 0), "first all ones");
  expect_refused(object(76, 0, 0xFFFFFFFFu, 0), "second all ones");
  expect_refused(object(76, 0, 0, 0xFFFFFFFFu), "third all ones");
}

// Sizes no width fits exactly: corrupt_object (no trailing bytes are
// allowed, since the size says the width).
TEST(WideHostile, NeitherWidthFits) {
  // 2/2/3 characters: 14 bytes at width 2, 28 at width 4; 16 bytes held.
  expect_refused(object(76, 2, 2, 3), "16 bytes for 7 characters");
  // No characters and 2 bytes left.
  expect_refused(object(62, 0, 0, 0), "2 bytes for 0 characters");
  // An odd room.
  expect_refused(object(61, 0, 0, 0), "1 byte");
  expect_refused(object(75, 2, 2, 3), "15 bytes for 7 characters");
  // One byte short of each width.
  expect_refused(object(73, 2, 2, 3), "13 bytes for 7 characters");
  expect_refused(object(87, 2, 2, 3), "27 bytes for 7 characters");
  // The exact fits decode: 74 at width 2, 88 at width 4, 60 with no text.
  for (const auto& [osz, width] : {std::pair<std::size_t, int>{74, 2}, {88, 4}}) {
    auto d = blfx::decode<blfx::test_structure>(view_of(object(osz, 2, 2, 3)));
    ASSERT_TRUE(d.has_value()) << osz << ": " << d.error().message;
    ASSERT_TRUE(d.value().text.has_value());
    EXPECT_EQ(d.value().text->width(), width);
    EXPECT_EQ(d.value().text->size(), 3u);
    EXPECT_TRUE(d.value().trailing.empty());
  }
  auto empty = blfx::decode<blfx::test_structure>(view_of(object(60, 0, 0, 0)));
  ASSERT_TRUE(empty.has_value());
  ASSERT_TRUE(empty.value().text.has_value());
  EXPECT_EQ(empty.value().text->width(), 2);
  EXPECT_TRUE(empty.value().text->empty());
}

}  // namespace
