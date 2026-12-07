// Hostile length members in a typed decode (docs/format-notes.md §11): the
// lengths of the variable parts come from the file, are summed in 64 bits
// and checked against the object's size before any part is taken. The
// object itself is still delivered by the reader, and reading goes on.
#include "blf_builder.hpp"

#include "types/codec_common.hpp"

#include <blfx/io.hpp>
#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

namespace d = blfx::detail;
using blfx::errc;

// A layout of two variable parts with 32-bit length members at 48 and 52,
// the parts starting at 56 (type 200, version-1 header).
constexpr d::type_row row{200, "", 1, 32, 56, 0, 0, false, d::layout_kind::variable, 2, ""};
constexpr std::array<d::variable_part_row, 2> parts{{
    {"a", 48, 4, 1, 0, 0},
    {"b", 52, 4, 1, 0, 0},
}};

// A type-200 object of `osz` bytes whose length members say `la` and `lb`.
std::vector<std::byte> object_with_lengths(std::uint32_t osz, std::uint32_t la, std::uint32_t lb) {
  std::vector<std::byte> o = blfx::test::make_object(200, osz, 3);
  for (int i = 0; i < 4; ++i) {
    o[48 + static_cast<std::size_t>(i)] = static_cast<std::byte>((la >> (8 * i)) & 0xFF);
    o[52 + static_cast<std::size_t>(i)] = static_cast<std::byte>((lb >> (8 * i)) & 0xFF);
  }
  return o;
}

// Reads a file holding `object` then a CAN message: the first object
// decodes (or not) by the layout above, the CAN message still follows.
blfx::result<d::variable_parts> decode_then_continue(const std::vector<std::byte>& object) {
  std::vector<std::byte> stream;
  blfx::test::append(stream, object);
  blfx::test::append(stream, blfx::test::make_object(86, 56, 9));
  blfx::test::blf_builder b;
  b.container(stream);
  auto r = blfx::reader::open(blfx::make_memory_source(b.bytes()));
  EXPECT_TRUE(r.has_value());
  auto first = r.value().next();
  EXPECT_TRUE(first.has_value() && first.value().has_value());
  EXPECT_EQ(first.value()->bytes().size(), object.size());  // the raw object is delivered
  blfx::object_header header;
  auto t = d::begin_decode(*first.value(), row, header);
  EXPECT_TRUE(t.has_value());
  auto result = d::take_parts(t.value(), 56, std::span<const d::variable_part_row>{parts});
  auto second = r.value().next();
  EXPECT_TRUE(second.has_value() && second.value().has_value());
  EXPECT_EQ(second.value()->type(), 86u);
  return result;
}

}  // namespace

// 0xFFFFFFFF + 0xFFFFFFFF + 56 passes 2^32: summed in 64 bits it is far
// past osz 64 (corrupt_object); a 32-bit sum would wrap to 54 and pass.
TEST(CodecFrameworkHostile, LengthsSumPast2pow32) {
  auto r = decode_then_continue(object_with_lengths(64, 0xFFFFFFFFu, 0xFFFFFFFFu));
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::corrupt_object);
  auto one = decode_then_continue(object_with_lengths(64, 0xFFFFFFFFu, 0));
  ASSERT_FALSE(one.has_value());
  EXPECT_EQ(one.error().code, errc::corrupt_object);
}

// 56 + 5 + 4 = 65 > osz 64: corrupt_object; 56 + 4 + 4 = 64 fits exactly,
// 56 + 3 + 4 leaves one trailing byte.
TEST(CodecFrameworkHostile, LengthsExceedOsz) {
  auto over = decode_then_continue(object_with_lengths(64, 5, 4));
  ASSERT_FALSE(over.has_value());
  EXPECT_EQ(over.error().code, errc::corrupt_object);
  auto exact = decode_then_continue(object_with_lengths(64, 4, 4));
  ASSERT_TRUE(exact.has_value()) << exact.error().message;
  ASSERT_TRUE(exact.value().parts[0] && exact.value().parts[1]);
  EXPECT_EQ(exact.value().parts[0]->size(), 4u);
  EXPECT_EQ(exact.value().parts[1]->size(), 4u);
  EXPECT_TRUE(exact.value().trailing.empty());
  auto rest = decode_then_continue(object_with_lengths(64, 3, 4));
  ASSERT_TRUE(rest.has_value());
  EXPECT_EQ(rest.value().trailing.size(), 1u);
}
