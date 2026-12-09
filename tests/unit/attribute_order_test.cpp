// The order of the comment attributes (internal; docs/format-notes.md §15):
// listed in ascending order of the name's UTF-16 code units, at either
// width, one per name (the later object of a name wins), malformed ones and
// width-4 names with no UTF-16 form after them in file order, never merged.
// Files come from the hand assembler (tests/support/tail_file.hpp); the
// rows on many attributes and on names no file can hold call the ordering
// directly. Every expected order is worked by hand from the code units.
#include "format/tail.hpp"
#include "tail_file.hpp"

#include <blfx/file_info.hpp>
#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using blfx::comment_attribute;
using blfx::reader;
using blfx::tail_status;
using blfx::detail::order_attributes;
using blfx::test::attribute_object;
using blfx::test::tail_file;
using blfx::test::tail_file_options;
using blfx::test::utf16_bytes;
using blfx::test::utf32_bytes;

// The UTF-16 text `name NUL value NUL`.
std::vector<std::byte> text16(std::u16string_view name, std::u16string_view value) {
  std::u16string t(name);
  t.push_back(u'\0');
  t += value;
  t.push_back(u'\0');
  return utf16_bytes(t);
}

// The UTF-32 text `name NUL value NUL`.
std::vector<std::byte> text32(std::u32string_view name, std::u32string_view value) {
  std::u32string t(name);
  t.push_back(U'\0');
  t += value;
  t.push_back(U'\0');
  return utf32_bytes(t);
}

// A valid closed file whose final container holds an attribute object for
// each text, in that order (each followed by its pad, osz mod 4 bytes).
std::vector<std::byte> file_with(const std::vector<std::vector<std::byte>>& texts) {
  std::vector<std::byte> payload;
  for (const auto& t : texts) {
    blfx::test::append(payload, attribute_object(t), (48 + t.size()) % 4);
  }
  tail_file_options o;
  o.final_payload = payload;
  return tail_file(o).bytes();
}

// The attributes blfx lists for `file`, whose tail must be valid.
std::vector<comment_attribute> listed(const std::vector<std::byte>& file) {
  auto r = reader::open(blfx::make_memory_source(file));
  EXPECT_TRUE(r.has_value());
  if (!r.has_value()) {
    return {};
  }
  EXPECT_EQ(r.value().info().tail, tail_status::valid);
  const auto a = r.value().tail().comment_attributes();
  return {a.begin(), a.end()};
}

// "name=value" in UTF-16, for comparing whole lists.
std::u16string pair_of(const comment_attribute& a) { return a.name_utf16() + u"=" + a.value_utf16(); }

std::vector<std::u16string> pairs(const std::vector<comment_attribute>& list) {
  std::vector<std::u16string> out;
  for (const comment_attribute& a : list) {
    out.push_back(pair_of(a));
  }
  return out;
}

// An attribute built in memory: `name` and `value` as raw bytes.
comment_attribute made(std::vector<std::byte> name, std::vector<std::byte> value, int width, bool malformed) {
  comment_attribute a;
  a.name = std::move(name);
  a.value = std::move(value);
  a.width = width;
  a.malformed = malformed;
  return a;
}

}  // namespace

// Four attributes held in the file in descending name order (Zeta, Mid,
// Beta, Alpha) are listed ascending: Alpha, Beta, Mid, Zeta (A 0x41,
// B 0x42, M 0x4D, Z 0x5A).
TEST(AttributeOrder, Sorted) {
  const auto got = listed(file_with(
      {text16(u"Zeta", u"4"), text16(u"Mid", u"3"), text16(u"Beta", u"2"), text16(u"Alpha", u"1")}));
  for (const comment_attribute& a : got) {
    EXPECT_EQ(a.width, 2);
  }
  EXPECT_EQ(pairs(got), (std::vector<std::u16string>{u"Alpha=1", u"Beta=2", u"Mid=3", u"Zeta=4"}));
}

// Two objects named N (values x, then A): one attribute, N = A, the later
// object. With another name between them ("N" = "x", "M" = "m", "N" =
// "A"): M = m, then N = A.
TEST(AttributeOrder, LaterDuplicateWins) {
  EXPECT_EQ(pairs(listed(file_with({text16(u"N", u"x"), text16(u"N", u"A")}))),
            (std::vector<std::u16string>{u"N=A"}));
  EXPECT_EQ(pairs(listed(file_with({text16(u"N", u"x"), text16(u"M", u"m"), text16(u"N", u"A")}))),
            (std::vector<std::u16string>{u"M=m", u"N=A"}));
}

// 50,000 attributes of one name: one is kept, the last (its value the
// little-endian bytes of 49,999), and the key comparisons stay within
// 50,000 x 17 x 4 (17 > log2 50,000). 50,000 distinct names given in
// descending order, within the same bound, come back ascending.
TEST(AttributeOrder, ManyDuplicatesLinearithmic) {
  constexpr std::uint32_t n = 50000;
  constexpr std::uint64_t limit = std::uint64_t{n} * 17 * 4;
  const auto value_of = [](std::uint32_t i) {
    std::vector<std::byte> v(4);
    for (int k = 0; k < 4; ++k) {
      v[static_cast<std::size_t>(k)] = static_cast<std::byte>((i >> (8 * k)) & 0xFF);
    }
    return v;
  };
  std::vector<comment_attribute> same;
  for (std::uint32_t i = 0; i < n; ++i) {
    same.push_back(made(utf16_bytes(u"N"), value_of(i), 2, false));
  }
  std::uint64_t compares = 0;
  order_attributes(same, &compares);
  ASSERT_EQ(same.size(), 1u);
  EXPECT_EQ(same[0].value, value_of(n - 1));
  EXPECT_LE(compares, limit);
  EXPECT_GT(compares, 0u);

  // Names of two units, n-1-i as (high, low) 16-bit units: descending.
  std::vector<comment_attribute> distinct;
  for (std::uint32_t i = 0; i < n; ++i) {
    const std::uint32_t k = n - 1 - i;
    const std::u16string name = {static_cast<char16_t>(u'a' + (k >> 8)), static_cast<char16_t>(0x100 + (k & 0xFF))};
    distinct.push_back(made(utf16_bytes(name), value_of(k), 2, false));
  }
  compares = 0;
  order_attributes(distinct, &compares);
  ASSERT_EQ(distinct.size(), std::size_t{n});
  for (std::uint32_t k = 0; k < n; ++k) {
    ASSERT_EQ(distinct[k].value, value_of(k)) << k;
  }
  EXPECT_LE(compares, limit);
}

// One key across widths: a width-4 name U+1F600 keys as its UTF-16 pair
// D83D DE00, so it comes before U+E000 and U+FF01 held at width 2 (0xD83D <
// 0xE000 < 0xFF01), though its code point is the largest. A width-4 name
// "x" U+1F600 and a later width-2 name "x" D83D DE00 are one name: the
// later is kept, first in the list ('x' 0x78). File order: FF01, E000,
// 1F600 (w4), x 1F600 (w4) = "1", x D83D DE00 (w2) = "2"; listed: x D83D
// DE00 = "2" (w2), 1F600 (w4), E000, FF01.
TEST(AttributeOrder, OneKeyAcrossWidths) {
  const std::u16string pair = {static_cast<char16_t>(0xD83D), static_cast<char16_t>(0xDE00)};
  const auto got = listed(file_with({text16(std::u16string(1, static_cast<char16_t>(0xFF01)), u"c"),
                                     text16(std::u16string(1, static_cast<char16_t>(0xE000)), u"b"),
                                     text32(U"\U0001F600", U"a"), text32(U"x\U0001F600", U"1"),
                                     text16(u"x" + pair, u"2")}));
  ASSERT_EQ(got.size(), 4u);
  EXPECT_EQ(got[0].width, 2);
  EXPECT_EQ(got[0].name_utf16(), u"x" + pair);
  EXPECT_EQ(got[0].value_utf16(), u"2");
  EXPECT_EQ(got[1].width, 4);
  EXPECT_EQ(got[1].name_utf16(), pair);
  EXPECT_EQ(got[1].value_utf16(), u"a");
  EXPECT_EQ(got[2].width, 2);
  EXPECT_EQ(got[2].value_utf16(), u"b");
  EXPECT_EQ(got[3].width, 2);
  EXPECT_EQ(got[3].value_utf16(), u"c");
}

// Attributes with no key follow every keyed one, in their own order, and
// are never merged: malformed ones (two with the same raw bytes kept
// both) and width-4 names holding a surrogate value or a unit above
// U+10FFFF (built in memory: a file's width test never gives width 4 to
// such text). From a file: "z", malformed "KQ", "a", malformed "KQ" ->
// "a", "z", then both malformed in file order.
TEST(AttributeOrder, UnkeyableLast) {
  const auto bad = utf16_bytes(u"KQ");  // no terminators: malformed
  const auto got = listed(file_with({text16(u"z", u"1"), bad, text16(u"a", u"2"), bad}));
  ASSERT_EQ(got.size(), 4u);
  EXPECT_EQ(pair_of(got[0]), u"a=2");
  EXPECT_EQ(pair_of(got[1]), u"z=1");
  EXPECT_TRUE(got[2].malformed);
  EXPECT_TRUE(got[3].malformed);
  EXPECT_EQ(got[2].name, bad);
  EXPECT_EQ(got[3].name, bad);

  const auto w4 = [](std::u32string_view s) { return utf32_bytes(s); };
  std::vector<comment_attribute> list;
  list.push_back(made(utf16_bytes(u"b"), utf16_bytes(u"1"), 2, false));
  list.push_back(made(utf16_bytes(u"M1"), {}, 0, true));
  list.push_back(made(w4(std::u32string{U'A', static_cast<char32_t>(0xD800)}), w4(U"u1"), 4, false));
  list.push_back(made(utf16_bytes(u"a"), utf16_bytes(u"2"), 2, false));
  list.push_back(made(utf16_bytes(u"M1"), {}, 0, true));
  list.push_back(made(w4(std::u32string{U'A', static_cast<char32_t>(0x110000)}), w4(U"u2"), 4, false));
  list.push_back(made(w4(std::u32string{U'A', static_cast<char32_t>(0xD800)}), w4(U"u3"), 4, false));
  list.push_back(made(utf16_bytes(u"b"), utf16_bytes(u"3"), 2, false));
  order_attributes(list, nullptr);
  ASSERT_EQ(list.size(), 7u);
  EXPECT_EQ(list[0].value, utf16_bytes(u"2"));  // a
  EXPECT_EQ(list[1].value, utf16_bytes(u"3"));  // the later b
  EXPECT_TRUE(list[2].malformed);
  EXPECT_EQ(list[3].value, w4(U"u1"));
  EXPECT_TRUE(list[4].malformed);
  EXPECT_EQ(list[5].value, w4(U"u2"));
  EXPECT_EQ(list[6].value, w4(U"u3"));
}

// Ordinal and case-sensitive: set b, B, a, A, _, 1, ab, Ab in the file ->
// 1 (0x31), A (0x41), Ab, B (0x42), _ (0x5F), a (0x61), ab, b (0x62); a
// proper prefix first (A before Ab, a before ab).
TEST(AttributeOrder, OrdinalCaseSensitive) {
  std::vector<std::vector<std::byte>> texts;
  for (const std::u16string_view name : {u"b", u"B", u"a", u"A", u"_", u"1", u"ab", u"Ab"}) {
    texts.push_back(text16(name, u"v"));
  }
  const auto got = listed(file_with(texts));
  std::vector<std::u16string> names;
  for (const comment_attribute& a : got) {
    EXPECT_EQ(a.width, 2);
    names.push_back(a.name_utf16());
  }
  EXPECT_EQ(names, (std::vector<std::u16string>{u"1", u"A", u"Ab", u"B", u"_", u"a", u"ab", u"b"}));
}
