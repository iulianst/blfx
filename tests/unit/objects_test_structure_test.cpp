// The test structure (type 118; CAN_and_General §3.34) through the public
// API, with the shared checks of variable_object_checks.hpp at 2 bytes per
// character: typed encode against byte images written by hand
// (expected_images.hpp) from the measured 32-bit offsets and the 60-byte fixed part
// (docs/format-notes.md §12.1), decode of those images, short objects cut
// at every member boundary, byte identity around the fixed part's end,
// visit() dispatch and round trips. Then the wide-character rules
// (format-notes §14): the width read from the size (2 or 4 bytes per
// character), lengths counted in units of the width written, and the
// writer's refusal of invalid units when it converts between widths.
#include "expected_images.hpp"
#include "variable_object_checks.hpp"

#include <blfx/objects/general.hpp>
#include <blfx/wide_text.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace {

using namespace blfx_variable_checks;

std::span<const std::byte> span_of(const std::vector<std::byte>& v) { return {v.data(), v.size()}; }

blfx::wide_text wide_of(const std::vector<std::byte>& v, int width) {
  auto t = blfx::wide_text::from_bytes(span_of(v), width);
  if (!t) {
    throw std::runtime_error(t.error().message);
  }
  return t.value();
}

// Members by hand (format-notes §12.1): identity 32/4, type 36/2, unique
// number 40/4, action 44/2, result 46/2, the three lengths 48, 52, 56 (4
// bytes each, in characters); 38..39 an alignment gap; fixed part 60.
struct test_structure_case : blfx_expected_images::test_structure_image {
  using type = blfx::test_structure;
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<test_structure_case>();
    s.executing_object_identity = blfx_fixed_checks::pat<std::uint32_t>(1);
    s.element_type = blfx_fixed_checks::pat<std::uint16_t>(2);
    s.unique_no = blfx_fixed_checks::pat<std::uint32_t>(3);
    s.action = blfx_fixed_checks::pat<std::uint16_t>(4);
    s.verdict = blfx_fixed_checks::pat<std::uint16_t>(5);
    s.executing_object_name_length = static_cast<std::uint32_t>(p[0].size() / 2);
    s.name_length = static_cast<std::uint32_t>(p[1].size() / 2);
    s.text_length = static_cast<std::uint32_t>(p[2].size() / 2);
    s.executing_object_name = wide_of(p[0], 2);
    s.name = wide_of(p[1], 2);
    s.text = wide_of(p[2], 2);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.executing_object_identity, s.element_type, s.unique_no, s.action, s.verdict,
                    s.executing_object_name_length, s.name_length, s.text_length);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.executing_object_name_length, s.name_length, s.text_length);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.executing_object_name, s.name, s.text);
  }
};

BLFX_VARIABLE_TESTS(TestStructure, test_structure_case)
BLFX_VARIABLE_GAP_TEST(TestStructure, test_structure_case)

using blfx::errc;
using blfx::object_flags;
using blfx::test_structure;
using blfx::wide_text;
using blfx_fixed_checks::put;

// The 15 characters of the observed example (format-notes §14): three
// texts of 3, 5 and 7 characters.
const std::u16string exec16 = u"Mod";
const std::u16string name16 = u"Case1";
const std::u16string text16 = u"Passed!";
const std::u32string exec32 = U"Mod";
const std::u32string name32 = U"Case1";
const std::u32string text32 = U"Passed!";

// A type-118 object by hand: header (flags 2, client 7, object version 0,
// timestamp 1000), identity 0x11223344, type 3, unique number 0x55667788,
// action 2, result 4, gap 38..39 zero, the three lengths in characters,
// then the characters, each `width` bytes little-endian, back to back.
std::vector<std::byte> image(int width, const std::vector<std::vector<std::uint32_t>>& texts) {
  std::size_t chars = 0;
  for (const auto& t : texts) {
    chars += t.size();
  }
  const std::size_t osz = 60 + chars * static_cast<std::size_t>(width);
  std::vector<std::byte> v(osz, std::byte{0});
  put(v, 0, 0x4A424F4C, 4);
  put(v, 4, 32, 2);
  put(v, 6, 1, 2);
  put(v, 8, osz, 4);
  put(v, 12, 118, 4);
  put(v, 16, 2, 4);
  put(v, 20, 7, 2);
  put(v, 24, 1000, 8);
  put(v, 32, 0x11223344, 4);
  put(v, 36, 3, 2);
  put(v, 40, 0x55667788, 4);
  put(v, 44, 2, 2);
  put(v, 46, 4, 2);
  put(v, 48, texts[0].size(), 4);
  put(v, 52, texts[1].size(), 4);
  put(v, 56, texts[2].size(), 4);
  std::size_t at = 60;
  for (const auto& t : texts) {
    for (const std::uint32_t c : t) {
      put(v, at, c, static_cast<std::size_t>(width));
      at += static_cast<std::size_t>(width);
    }
  }
  return v;
}

std::vector<std::uint32_t> units(std::u16string_view s) { return {s.begin(), s.end()}; }
std::vector<std::uint32_t> units(std::u32string_view s) { return {s.begin(), s.end()}; }

test_structure base_struct() {
  test_structure s;
  s.header.flags = 2;
  s.header.client_index_or_static_size = 7;
  s.header.timestamp = 1000;
  s.executing_object_identity = 0x11223344;
  s.element_type = 3;
  s.unique_no = 0x55667788;
  s.action = 2;
  s.verdict = 4;
  return s;
}

std::vector<std::byte> encode_at(const test_structure& s, int width) {
  blfx::encode_options o;
  o.wide_char_width = width;
  auto size = s.encoded_size(o);
  if (!size) {
    throw std::runtime_error(size.error().message);
  }
  std::vector<std::byte> out(static_cast<std::size_t>(size.value()), std::byte{0xFF});
  auto e = s.encode_to(out, o);
  if (!e) {
    throw std::runtime_error(e.error().message);
  }
  return out;
}

errc refusal_at(const test_structure& s, int width) {
  blfx::encode_options o;
  o.wide_char_width = width;
  auto size = s.encoded_size(o);
  EXPECT_FALSE(size.has_value());
  std::vector<std::byte> out(256, std::byte{0xFF});
  auto e = s.encode_to(out, o);
  EXPECT_FALSE(e.has_value());
  // Nothing written.
  EXPECT_EQ(out, std::vector<std::byte>(256, std::byte{0xFF}));
  return size.has_value() ? errc{} : size.error().code;
}

// 15 characters at 2 bytes each: osz 90 (format-notes §14, the Windows
// library's form).
TEST(TestStructure, Width2Osz90) {
  const auto want = image(2, {units(exec16), units(name16), units(text16)});
  ASSERT_EQ(want.size(), 90u);
  auto s = base_struct();
  s.executing_object_name = wide_text(exec16);
  s.name = wide_text(name16);
  s.text = wide_text(text16);
  EXPECT_EQ(encode_at(s, 2), want);
  const auto d = decode_ok<test_structure>(want);
  ASSERT_TRUE(d.executing_object_name && d.name && d.text);
  EXPECT_EQ(d.text->width(), 2);
  EXPECT_EQ(d.executing_object_name->to_utf16(), exec16);
  EXPECT_EQ(d.name->to_utf16(), name16);
  EXPECT_EQ(d.text->to_utf16(), text16);
  EXPECT_EQ(d.text->to_utf8(), "Passed!");
  EXPECT_EQ(d.executing_object_name_length, 3u);
  EXPECT_EQ(d.name_length, 5u);
  EXPECT_EQ(d.text_length, 7u);
  EXPECT_EQ(d.element_type, 3u);
  EXPECT_EQ(d.verdict, 4u);
  EXPECT_TRUE(d.trailing.empty());
  EXPECT_EQ(d.anomalies, object_flags::none);
}

// The same 15 characters at 4 bytes each: osz 120 (the Linux library's
// form). Decoded at width 4, re-encoded at 4 as it was and at 2 converted.
TEST(TestStructure, Width4Osz120) {
  const auto want4 = image(4, {units(exec32), units(name32), units(text32)});
  const auto want2 = image(2, {units(exec16), units(name16), units(text16)});
  ASSERT_EQ(want4.size(), 120u);
  auto s = base_struct();
  s.executing_object_name = wide_text(exec32);
  s.name = wide_text(name32);
  s.text = wide_text(text32);
  EXPECT_EQ(encode_at(s, 4), want4);
  EXPECT_EQ(encode_at(s, 2), want2);
  const auto d = decode_ok<test_structure>(want4);
  ASSERT_TRUE(d.executing_object_name && d.name && d.text);
  EXPECT_EQ(d.text->width(), 4);
  EXPECT_EQ(d.text->size(), 7u);
  EXPECT_EQ(d.name->to_utf32(), name32);
  EXPECT_EQ(d.text->to_utf16(), text16);
  EXPECT_EQ(encode_at(d, 4), want4);
  EXPECT_EQ(encode_at(d, 2), want2);
  // And the width-2 object converted to 4.
  EXPECT_EQ(encode_at(decode_ok<test_structure>(want2), 4), want4);
}

// The hand images of the 15 characters at 2 and at 4 bytes each (and of the
// one non-BMP character, two units at width 2) decode and re-encode at
// their own width byte for byte into a span of exactly their size; one byte
// less is refused with invalid_argument and nothing is written.
TEST(TestStructure, ExactSpanReEncodeAtWidths2And4) {
  const std::vector<std::vector<std::uint32_t>> texts2{units(exec16), units(name16), units(text16)};
  const std::vector<std::vector<std::uint32_t>> texts4{units(exec32), units(name32), units(text32)};
  for (const int width : {2, 4}) {
    SCOPED_TRACE(width);
    blfx::encode_options o;
    o.wide_char_width = width;
    blfx_fixed_checks::expect_exact_reencode<test_structure>(image(width, width == 2 ? texts2 : texts4), o);
  }
  blfx::encode_options o2;
  blfx_fixed_checks::expect_exact_reencode<test_structure>(image(2, {{}, {}, {0xD83D, 0xDE00}}), o2);
  blfx::encode_options o4;
  o4.wide_char_width = 4;
  blfx_fixed_checks::expect_exact_reencode<test_structure>(image(4, {{}, {}, {0x1F600}}), o4);
}

// U+1F600 is two UTF-16 units and one UTF-32 unit: its length is 2 written
// at width 2 and 1 at width 4, whatever form the caller gave it in.
TEST(TestStructure, NonBmpLengths) {
  const std::u32string smile32 = U"\U0001F600";
  const std::u16string smile16 = u"\U0001F600";
  ASSERT_EQ(smile16.size(), 2u);
  auto from32 = base_struct();
  from32.text = wide_text(smile32);
  auto from16 = base_struct();
  from16.text = wide_text(smile16);
  const auto w2 = image(2, {{}, {}, {0xD83D, 0xDE00}});
  const auto w4 = image(4, {{}, {}, {0x1F600}});
  ASSERT_EQ(w2.size(), 64u);
  ASSERT_EQ(w4.size(), 64u);
  EXPECT_EQ(encode_at(from32, 2), w2);
  EXPECT_EQ(encode_at(from16, 4), w4);
  EXPECT_EQ(encode_at(from16, 2), w2);
  EXPECT_EQ(encode_at(from32, 4), w4);
  const auto d2 = decode_ok<test_structure>(w2);
  EXPECT_EQ(d2.text_length, 2u);
  EXPECT_EQ(d2.text->to_utf32(), smile32);
  const auto d4 = decode_ok<test_structure>(w4);
  EXPECT_EQ(d4.text_length, 1u);
  EXPECT_EQ(d4.text->to_utf16(), smile16);
}

// A width other than 2 or 4 is an argument error, before anything else, a
// struct flagged fixed_part_short (written without texts) included.
TEST(TestStructure, WidthOtherThan2Or4Refused) {
  auto s = base_struct();
  s.text = wide_text(text16);
  auto short_s = base_struct();
  short_s.anomalies = object_flags::fixed_part_short;
  for (const int width : {0, 1, 3, 8}) {
    EXPECT_EQ(refusal_at(s, width), errc::invalid_argument) << width;
    EXPECT_EQ(refusal_at(short_s, width), errc::invalid_argument) << width;
  }
  // A literal is wrapped explicitly (two conversions are not implicit).
  s.name = wide_text(u"Hi");
  EXPECT_EQ(s.name->size(), 2u);
}

// A struct with trailing bytes after its parts: refused, since a reader
// takes the width from the object's size.
TEST(TestStructure, TrailingAfterPartsRefused) {
  auto s = base_struct();
  s.text = wide_text(text16);
  const std::vector<std::byte> extra(4, std::byte{0x41});
  s.trailing = span_of(extra);
  EXPECT_EQ(refusal_at(s, 2), errc::invalid_object);
  // Flagged short (no parts), trailing bytes are written as decoded.
  auto short_s = base_struct();
  short_s.anomalies = object_flags::fixed_part_short;
  short_s.trailing = span_of(extra);
  blfx::encode_options o;
  EXPECT_TRUE(short_s.encoded_size(o).has_value());
}

// A struct flagged fixed_part_short is written short, so its last present
// member's end plus its trailing bytes must stay below the 60-byte fixed
// part (format-notes §11): every member present (lengths 7, 0, 0) with 10
// trailing bytes would be a 70-byte object whose first length runs past
// its end, and every member present with none ends at 60; both are refused
// at either width and nothing is written. Members to 56 (the first two
// lengths 7 and 9, the text length absent) with 3 trailing bytes (59) are
// written and read back short with the same members and trailing bytes;
// with 4 (60), refused.
TEST(TestStructure, ShortStructEveryMemberAndBoundary) {
  const std::vector<std::byte> ten(10, std::byte{0x41});
  auto all = base_struct();
  all.executing_object_name_length = 7;
  all.name_length = 0;
  all.text_length = 0;
  all.anomalies = object_flags::fixed_part_short;
  all.trailing = span_of(ten);
  auto none_trailing = all;
  none_trailing.trailing = {};
  for (const int width : {2, 4}) {
    EXPECT_EQ(refusal_at(all, width), errc::invalid_object) << width;
    EXPECT_EQ(refusal_at(none_trailing, width), errc::invalid_object) << width;
  }
  const std::vector<std::byte> three(3, std::byte{0x42});
  auto below = base_struct();
  below.executing_object_name_length = 7;
  below.name_length = 9;
  below.anomalies = object_flags::fixed_part_short;
  below.trailing = span_of(three);
  for (const int width : {2, 4}) {
    const auto bytes = encode_at(below, width);
    ASSERT_EQ(bytes.size(), 59u) << width;
    const auto back = blfx_fixed_checks::decode_ok<test_structure>(bytes);
    EXPECT_TRUE(blfx::has(back.anomalies, object_flags::fixed_part_short)) << width;
    EXPECT_EQ(back.executing_object_name_length, std::optional<std::uint32_t>{7u}) << width;
    EXPECT_EQ(back.name_length, std::optional<std::uint32_t>{9u}) << width;
    EXPECT_FALSE(back.text_length.has_value()) << width;
    EXPECT_EQ(bytes_of(back.trailing), three) << width;
  }
  const std::vector<std::byte> four(4, std::byte{0x42});
  auto at = below;
  at.trailing = span_of(four);
  for (const int width : {2, 4}) {
    EXPECT_EQ(refusal_at(at, width), errc::invalid_object) << width;
  }
}

// The writer's rule when it converts (format-notes §14): a UTF-16 text
// holding an unpaired surrogate written at width 4, and a UTF-32 text
// holding 0x110000 written at width 2, are refused and nothing is written.
TEST(TestStructure, WriterRefusesWhenConverting) {
  const std::array<char16_t, 2> bad16{0xD800, u'A'};
  const std::array<char32_t, 1> bad32{0x110000};
  struct attempt {
    blfx::wide_text text;
    int width;
  };
  for (const attempt& a : {attempt{std::u16string_view(bad16.data(), bad16.size()), 4},
                           attempt{std::u32string_view(bad32.data(), bad32.size()), 2}}) {
    auto s = base_struct();
    s.text = a.text;
    EXPECT_EQ(refusal_at(s, a.width), errc::invalid_object) << a.width;
    blfx::writer_options o;
    o.wide_char_width = a.width;
    auto sw = blfx::test::make_sink_writer(o);
    auto w = sw->write(s);
    ASSERT_FALSE(w.has_value());
    EXPECT_EQ(w.error().code, errc::invalid_object);
    EXPECT_EQ(sw->statistics().object_count, 0u);
    ASSERT_TRUE(sw->close().has_value());
    auto r = blfx::reader::open(blfx::make_memory_source(sw.bytes()));
    ASSERT_TRUE(r.has_value());
    auto n = r.value().next();
    ASSERT_TRUE(n.has_value());
    EXPECT_FALSE(n.value().has_value());
  }
}

// At its own width the same text is written unit for unit, invalid units
// included, and a decode then encode at that width gives the input bytes.
TEST(TestStructure, WriterVerbatimAtEqualWidth) {
  const std::array<char16_t, 2> bad16{0xD800, u'A'};
  const std::array<char32_t, 1> bad32{0x110000};
  struct attempt {
    blfx::wide_text text;
    int width;
    std::vector<std::uint32_t> units;
  };
  for (const attempt& a : {attempt{std::u16string_view(bad16.data(), bad16.size()), 2, {0xD800, 0x41}},
                           attempt{std::u32string_view(bad32.data(), bad32.size()), 4, {0x110000}}}) {
    auto s = base_struct();
    s.text = a.text;
    const auto want = image(a.width, {{}, {}, a.units});
    EXPECT_EQ(encode_at(s, a.width), want) << a.width;
    blfx::writer_options o;
    o.wide_char_width = a.width;
    auto sw = blfx::test::make_sink_writer(o);
    ASSERT_TRUE(sw->write(s).has_value());
    ASSERT_TRUE(sw->close().has_value());
    auto r = blfx::reader::open(blfx::make_memory_source(sw.bytes()));
    ASSERT_TRUE(r.has_value());
    auto n = r.value().next();
    ASSERT_TRUE(n.has_value() && n.value().has_value());
    EXPECT_EQ(bytes_of(n.value()->bytes()), want) << a.width;
    auto d = blfx::decode<test_structure>(*n.value());
    ASSERT_TRUE(d.has_value()) << d.error().message;
    EXPECT_EQ(d.value().text->width(), a.width);
    EXPECT_EQ(encode_at(d.value(), a.width), want) << a.width;
  }
}

// A writer at width 4 writes the Linux library's form (osz 120 for the 15
// characters), read back with every text.
TEST(RoundTrip, TestStructureWidth4) {
  auto s = base_struct();
  s.executing_object_name = wide_text(exec16);
  s.name = wide_text(name16);
  s.text = wide_text(text16);
  const auto want = image(4, {units(exec32), units(name32), units(text32)});
  for (int level : {0, 6}) {
    blfx::writer_options o;
    o.compression_level = level;
    o.wide_char_width = 4;
    auto sw = blfx::test::make_sink_writer(o);
    ASSERT_TRUE(sw->write(s).has_value());
    ASSERT_TRUE(sw->close().has_value());
    auto r = blfx::reader::open(blfx::make_memory_source(sw.bytes()));
    ASSERT_TRUE(r.has_value());
    auto n = r.value().next();
    ASSERT_TRUE(n.has_value() && n.value().has_value());
    EXPECT_EQ(bytes_of(n.value()->bytes()), want) << level;
    auto d = blfx::decode<test_structure>(*n.value());
    ASSERT_TRUE(d.has_value());
    EXPECT_EQ(d.value().name->to_utf16(), name16);
  }
}

// A text lying in the output buffer is refused before anything is written.
TEST(TestStructure, InPlaceWithPartsRefused) {
  const auto object = image(2, {units(exec16), units(name16), units(text16)});
  for (const int width : {2, 4}) {
    // Room for the object at either width, the object at its start.
    std::vector<std::byte> buffer(200, std::byte{0x33});
    std::copy(object.begin(), object.end(), buffer.begin());
    const auto before = buffer;
    const auto d = blfx_fixed_checks::decode_span<test_structure>(std::span<const std::byte>(buffer).first(90));
    blfx::encode_options o;
    o.wide_char_width = width;
    auto e = d.encode_to(buffer, o);
    ASSERT_FALSE(e.has_value()) << width;
    EXPECT_EQ(e.error().code, errc::invalid_argument) << width;
    EXPECT_EQ(buffer, before) << width;
  }
}

}  // namespace
