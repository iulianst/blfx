// The wide-character converter and the comment-attribute width test
// (internal; docs/format-notes.md §14): counts before conversion, the
// conversion's output bytes, the writer's validity count, and which width
// an attribute's `name NUL value NUL` text is read in, and the key that
// orders attributes by name. Expected values are written by hand from the
// rules.
#include "types/codec_common.hpp"
#include "types/wide.hpp"

#include <gtest/gtest.h>

#include <array>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace {

using blfx::detail::convert_into;
using blfx::detail::count_converted;
using blfx::detail::count_valid;
using blfx::detail::detect_attribute_width;
using blfx::detail::wide_units;

// `values` as little-endian units of `width` bytes.
std::vector<std::byte> le(std::initializer_list<std::uint32_t> values, int width) {
  std::vector<std::byte> v;
  for (const std::uint32_t x : values) {
    for (int i = 0; i < width; ++i) {
      v.push_back(static_cast<std::byte>((x >> (8 * i)) & 0xFF));
    }
  }
  return v;
}
std::vector<std::byte> le(const std::vector<std::uint32_t>& values, int width) {
  std::vector<std::byte> v;
  for (const std::uint32_t x : values) {
    for (int i = 0; i < width; ++i) {
      v.push_back(static_cast<std::byte>((x >> (8 * i)) & 0xFF));
    }
  }
  return v;
}

TEST(WideConverter, PairingRuleCounts) {
  // D800 D800 DC00 -> U+FFFD U+10000: 2 UTF-32 units, 3 UTF-16 units.
  const auto a = le({0xD800, 0xD800, 0xDC00}, 2);
  EXPECT_EQ(count_converted(wide_units{a, 2}, 4), 2u);
  EXPECT_EQ(count_converted(wide_units{a, 2}, 2), 3u);
  EXPECT_FALSE(count_valid(wide_units{a, 2}, 4).has_value());
  // UTF-32 0x110000, 0xDC00, 0x1F600 -> FFFD FFFD D83D DE00: 4 units.
  const auto b = le({0x110000, 0xDC00, 0x1F600}, 4);
  EXPECT_EQ(count_converted(wide_units{b, 4}, 2), 4u);
  EXPECT_EQ(count_converted(wide_units{b, 4}, 4), 3u);
  EXPECT_FALSE(count_valid(wide_units{b, 4}, 2).has_value());
  // Valid text: the counts, and count_valid agrees.
  const auto c = le({0x41, 0x1F600, 0x10FFFF}, 4);
  EXPECT_EQ(count_valid(wide_units{c, 4}, 2), std::optional<std::uint64_t>{5});
  const auto d = le({0x41, 0xD83D, 0xDE00}, 2);
  EXPECT_EQ(count_valid(wide_units{d, 2}, 4), std::optional<std::uint64_t>{2});
  // Empty.
  EXPECT_EQ(count_converted(wide_units{{}, 2}, 4), 0u);
  EXPECT_EQ(count_valid(wide_units{{}, 4}, 2), std::optional<std::uint64_t>{0});
}

TEST(WideConverter, ConvertIntoBytes) {
  const auto a = le({0xD800, 0xD800, 0xDC00, 0x41}, 2);
  std::vector<std::byte> out(12, std::byte{0xEE});
  EXPECT_EQ(convert_into(wide_units{a, 2}, 4, out), 3u);
  EXPECT_EQ(out, le({0xFFFD, 0x10000, 0x41}, 4));
  const auto b = le({0x1F600, 0x110000}, 4);
  std::vector<std::byte> out2(6, std::byte{0xEE});
  EXPECT_EQ(convert_into(wide_units{b, 4}, 2, out2), 3u);
  EXPECT_EQ(out2, le({0xD83D, 0xDE00, 0xFFFD}, 2));
  // An output too small: only whole characters that fit, nothing past it
  // (a pair is never split).
  std::vector<std::byte> small(2, std::byte{0xEE});
  const auto c = le({0x1F600}, 4);
  EXPECT_EQ(convert_into(wide_units{c, 4}, 2, small), 0u);
  EXPECT_EQ(small, std::vector<std::byte>(2, std::byte{0xEE}));
}

// The type-118 byte lengths: each product and their sum in 64 bits, where
// 32-bit arithmetic would wrap (0xFFFFFFFF + 0xFFFFFFFF + 2 = 2^33 characters,
// 2^34 bytes at width 2 and 2^35 at 4, all 0 in 32 bits), and empty past 2^64.
TEST(WidePartBytes, SixtyFourBitProductsAndSum) {
  using blfx::detail::wide_part_bytes;
  const std::array<std::uint64_t, 3> wrap32{0xFFFFFFFFu, 0xFFFFFFFFu, 2};
  const auto two = wide_part_bytes(wrap32, 2);
  ASSERT_TRUE(two.has_value());
  EXPECT_EQ((*two)[0], 0x1FFFFFFFEu);
  EXPECT_EQ((*two)[2], 4u);
  EXPECT_EQ((*two)[3], std::uint64_t{1} << 34);
  const auto four = wide_part_bytes(wrap32, 4);
  ASSERT_TRUE(four.has_value());
  EXPECT_EQ((*four)[0], 0x3FFFFFFFCu);
  EXPECT_EQ((*four)[3], std::uint64_t{1} << 35);
  // A product past 2^64 (2^63 x 2; 2^62 x 4).
  const std::array<std::uint64_t, 1> big{std::uint64_t{1} << 63};
  EXPECT_FALSE(wide_part_bytes(big, 2).has_value());
  const std::array<std::uint64_t, 1> quarter{std::uint64_t{1} << 62};
  EXPECT_FALSE(wide_part_bytes(quarter, 4).has_value());
  // Products that fit (2^63 each), their sum 2^64 does not.
  const std::array<std::uint64_t, 2> halves{std::uint64_t{1} << 62, std::uint64_t{1} << 62};
  EXPECT_FALSE(wide_part_bytes(halves, 2).has_value());
  // 2^62 + 2^62 = 2^63 fits.
  const std::array<std::uint64_t, 2> fits{std::uint64_t{1} << 61, std::uint64_t{1} << 61};
  EXPECT_EQ(wide_part_bytes(fits, 2).value()[2], std::uint64_t{1} << 63);
  // More parts than the framework holds.
  const std::array<std::uint64_t, 5> five{};
  EXPECT_FALSE(wide_part_bytes(five, 2).has_value());
}

// The attribute text "N2<NUL>V2<NUL>" in 4-byte characters is width 4.
TEST(AttributeWidth, Utf32Accepted) {
  EXPECT_EQ(detect_attribute_width(le({'N', '2', 0, 'V', '2', 0}, 4)), 4);
  // Empty name and value.
  EXPECT_EQ(detect_attribute_width(le({0, 0}, 4)), 4);
  // A character above 0xFFFF.
  EXPECT_EQ(detect_attribute_width(le({0x1F600, 0, 0x10FFFF, 0}, 4)), 4);
}

// The same text in 2-byte characters is width 2: two ASCII characters read
// as one 4-byte unit are above 0x10FFFF, so the UTF-32 test fails.
TEST(AttributeWidth, AsciiInUtf16NeverUtf32) {
  EXPECT_EQ(detect_attribute_width(le({'N', '2', 0, 'V', '2', 0}, 2)), 2);
  EXPECT_EQ(detect_attribute_width(le({'A', 'B', 0, 'C', 'D', 0}, 2)), 2);
  // 4 bytes of zeros in 2-byte units: two zero units (as a 4-byte unit only
  // one): width 2.
  EXPECT_EQ(detect_attribute_width(le({0, 0}, 2)), 2);
  // A surrogate pair in UTF-16 (as a 4-byte unit, DC00D83D is above
  // 0x10FFFF).
  EXPECT_EQ(detect_attribute_width(le({0xD83D, 0xDE00, 0, 'x', 0}, 2)), 2);
}

// Missing, extra or misplaced terminators, odd sizes and empty text are
// malformed (0).
TEST(AttributeWidth, MissingTerminatorsMalformed) {
  EXPECT_EQ(detect_attribute_width({}), 0);
  EXPECT_EQ(detect_attribute_width(le({'N', 'V'}, 2)), 0);
  EXPECT_EQ(detect_attribute_width(le({'N', 0, 'V'}, 2)), 0);
  EXPECT_EQ(detect_attribute_width(le({'N', 'V', 0}, 2)), 0);
  EXPECT_EQ(detect_attribute_width(le({0, 0, 0}, 2)), 0);
  EXPECT_EQ(detect_attribute_width(le({'N', 0, 'V', 0, 0}, 2)), 0);
  EXPECT_EQ(detect_attribute_width(le({'N', 0, 'V', 0}, 4)), 4);
  EXPECT_EQ(detect_attribute_width(le({'N', 0, 'V'}, 4)), 0);
  std::vector<std::byte> odd = le({'N', 0, 'V', 0}, 2);
  odd.push_back(std::byte{0});
  EXPECT_EQ(detect_attribute_width(odd), 0);
  EXPECT_EQ(detect_attribute_width(std::vector<std::byte>(1, std::byte{0})), 0);
  // A UTF-32 text with a surrogate value: not width 4; as UTF-16 its units
  // are 0x0041, 0, 0xD800, 0, 0, 0, 0x0042, 0, 0, 0 (seven zeros): malformed.
  EXPECT_EQ(detect_attribute_width(le({'A', 0xD800, 0, 'B', 0}, 4)), 0);
  // Two zero units, but the last unit is not one of them (empty name, then
  // "N", an empty value, then "V"): malformed at either width. Width 2: as
  // 4-byte units 0x004E0000 and 0x00560000 are above 0x10FFFF; width 4: as
  // 2-byte units six of the eight are zero.
  EXPECT_EQ(detect_attribute_width(le({0, 'N', 0, 'V'}, 2)), 0);
  EXPECT_EQ(detect_attribute_width(le({0, 'N', 0, 'V'}, 4)), 0);
}

}  // namespace

// The attribute key (docs/format-notes.md §15): UTF-16 code units. Width 2:
// the units as stored, an unpaired surrogate included. Width 4: each unit
// up to U+FFFF as itself, U+1F600 as the pair D83D DE00 (0x1F600 - 0x10000
// = 0xF600; 0xD800 + (0xF600 >> 10) = 0xD83D; 0xDC00 + (0xF600 & 0x3FF) =
// 0xDE00), U+10000 as D800 DC00 and U+10FFFF as DBFF DFFF. No key: a
// width-4 surrogate value or a unit above U+10FFFF, a width other than 2
// or 4, a byte count that is not whole units. The empty name has the empty
// key.
TEST(AttributeWidth, Key) {
  using blfx::detail::attribute_key;
  EXPECT_EQ(attribute_key(le({'N', 0xD800, 0xFFFF}, 2), 2), (std::u16string{u'N', 0xD800, 0xFFFF}));
  EXPECT_EQ(attribute_key(le({0x1F600}, 4), 4), (std::u16string{0xD83D, 0xDE00}));
  EXPECT_EQ(attribute_key(le({'A', 0xE000, 0x10000, 0x10FFFF, 0xFFFF}, 4), 4),
            (std::u16string{u'A', 0xE000, 0xD800, 0xDC00, 0xDBFF, 0xDFFF, 0xFFFF}));
  // One name, one key at either width.
  EXPECT_EQ(attribute_key(le({'x', 0x1F600}, 4), 4), attribute_key(le({'x', 0xD83D, 0xDE00}, 2), 2));
  EXPECT_EQ(attribute_key({}, 2), std::u16string());
  EXPECT_EQ(attribute_key({}, 4), std::u16string());
  for (const std::uint32_t bad : {0xD800u, 0xDBFFu, 0xDC00u, 0xDFFFu, 0x110000u, 0xFFFFFFFFu}) {
    SCOPED_TRACE(bad);
    EXPECT_FALSE(attribute_key(le({'A', bad, 'B'}, 4), 4).has_value());
  }
  EXPECT_FALSE(attribute_key(le({'A', 'B'}, 2), 0).has_value());
  EXPECT_FALSE(attribute_key(le({'A', 'B'}, 2), 3).has_value());
  std::vector<std::byte> odd = le({'A', 'B'}, 2);
  odd.push_back(std::byte{0});
  EXPECT_FALSE(attribute_key(odd, 2).has_value());
  EXPECT_FALSE(attribute_key(le({'A', 'B', 'C'}, 2), 4).has_value());  // 6 bytes: not whole 4-byte units
  // Compared as unsigned units: the pair (D83D) sorts before U+E000.
  EXPECT_LT(*attribute_key(le({0x1F600}, 4), 4), *attribute_key(le({0xE000}, 4), 4));
}

// The in-place comparison agrees with comparing the keys attribute_key()
// makes: for names at both widths against keys around them (equal, a
// prefix either way, a unit above or below, the pair against U+E000), its
// sign is the keys' order; no key: empty, wherever the invalid unit is.
TEST(AttributeWidth, CompareKey) {
  using blfx::detail::attribute_key;
  using blfx::detail::compare_attribute_key;
  const std::vector<std::vector<std::uint32_t>> names = {
      {}, {'A'}, {'A', 'B'}, {'B'}, {'a'}, {0xE000}, {0x1F600}, {'x', 0x1F600}, {0xD7FF}, {0xFFFF}};
  const std::vector<std::u16string> keys = {u"",       u"A",           u"AB",  u"ABC", u"B",
                                            u"a",      u"\uE000",      u"\U0001F600", u"x\U0001F600",
                                            u"x\xD83D", u"\xD83D\xDE01", u"\uFFFF"};
  const auto sign = [](int v) { return (v > 0) - (v < 0); };
  for (const auto& name : names) {
    for (const int width : {2, 4}) {
      if (width == 2 && std::any_of(name.begin(), name.end(), [](std::uint32_t u) { return u > 0xFFFF; })) {
        continue;
      }
      const auto units = le(name, width);
      const std::optional<std::u16string> made = attribute_key(units, width);
      ASSERT_TRUE(made.has_value());
      for (const std::u16string& key : keys) {
        SCOPED_TRACE(std::to_string(width) + " " + std::to_string(name.size()) + " " + std::to_string(key.size()));
        const std::optional<int> got = compare_attribute_key(units, width, key);
        ASSERT_TRUE(got.has_value());
        EXPECT_EQ(sign(*got), sign(made->compare(key)));
      }
    }
  }
  for (const std::uint32_t bad : {0xD800u, 0xDFFFu, 0x110000u}) {
    SCOPED_TRACE(bad);
    EXPECT_FALSE(compare_attribute_key(le({'A', bad}, 4), 4, u"B").has_value());
    EXPECT_FALSE(compare_attribute_key(le({'C', bad}, 4), 4, u"B").has_value());
  }
  EXPECT_FALSE(compare_attribute_key(le({'A'}, 2), 3, u"A").has_value());
  std::vector<std::byte> odd = le({'A'}, 2);
  odd.push_back(std::byte{0});
  EXPECT_FALSE(compare_attribute_key(odd, 2, u"A").has_value());
}
