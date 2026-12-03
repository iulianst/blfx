// blfx::wide_text's helpers (docs/format-notes.md §14) through the public
// API: the pairing rule, one U+FFFD per invalid unit, UTF-8 output, the
// raw bytes and width, and from_bytes(). Expected values are written by
// hand from the rule: a high surrogate immediately followed by a low one is
// one character; any other surrogate, and in UTF-32 a surrogate value or a
// value above 0x10FFFF, is one U+FFFD, and the scan goes on at the next unit.
#include <blfx/objects/general.hpp>
#include <blfx/wide_text.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {

using blfx::errc;
using blfx::wide_text;

template <std::size_t N>
wide_text w16(const std::array<char16_t, N>& a) {
  return wide_text(std::u16string_view(a.data(), a.size()));
}
template <std::size_t N>
wide_text w32(const std::array<char32_t, N>& a) {
  return wide_text(std::u32string_view(a.data(), a.size()));
}

// The pairing rule's cases.
TEST(WideText, PairingRule) {
  // D800 D800 DC00: the first high surrogate has no low one after it, the
  // second pairs: U+FFFD U+10000 (2 characters, 3 UTF-16 units).
  const std::array<char16_t, 3> a{0xD800, 0xD800, 0xDC00};
  EXPECT_EQ(w16(a).to_utf32(), (std::u32string{0xFFFD, 0x10000}));
  EXPECT_EQ(w16(a).to_utf16(), (std::u16string{0xFFFD, 0xD800, 0xDC00}));
  // D800 "A": U+FFFD "A".
  const std::array<char16_t, 2> b{0xD800, u'A'};
  EXPECT_EQ(w16(b).to_utf32(), (std::u32string{0xFFFD, U'A'}));
  // DC00 alone: U+FFFD.
  const std::array<char16_t, 1> c{0xDC00};
  EXPECT_EQ(w16(c).to_utf32(), (std::u32string{0xFFFD}));
  // A high surrogate at the end: U+FFFD.
  const std::array<char16_t, 2> d{u'A', 0xDBFF};
  EXPECT_EQ(w16(d).to_utf32(), (std::u32string{U'A', 0xFFFD}));
  // UTF-32 0x110000, 0xDC00, 0x1F600: U+FFFD, U+FFFD, then the pair D83D
  // DE00 (4 UTF-16 units).
  const std::array<char32_t, 3> e{0x110000, 0xDC00, 0x1F600};
  EXPECT_EQ(w32(e).to_utf16(), (std::u16string{0xFFFD, 0xFFFD, 0xD83D, 0xDE00}));
  EXPECT_EQ(w32(e).to_utf32(), (std::u32string{0xFFFD, 0xFFFD, 0x1F600}));
}

// Valid text of either width converts both ways unchanged, including the
// highest character and characters next to the surrogate range.
TEST(WideText, ValidTextUnchanged) {
  const std::u32string s32 = {U'A', 0xD7FF, 0xE000, 0xFFFF, 0x10000, 0x10FFFF};
  const std::u16string s16 = {u'A', 0xD7FF, 0xE000, 0xFFFF, 0xD800, 0xDC00, 0xDBFF, 0xDFFF};
  EXPECT_EQ(wide_text(s32).to_utf16(), s16);
  EXPECT_EQ(wide_text(s16).to_utf32(), s32);
  EXPECT_EQ(wide_text(s16).to_utf16(), s16);
  EXPECT_EQ(wide_text(s32).to_utf32(), s32);
}

// Every invalid unit becomes one U+FFFD in every helper, UTF-8 included
// (EF BF BD).
TEST(WideText, InvalidSequencesFffd) {
  const std::array<char16_t, 4> a{0xDFFF, 0xDBFF, 0xDBFF, u'z'};
  EXPECT_EQ(w16(a).to_utf16(), (std::u16string{0xFFFD, 0xFFFD, 0xFFFD, u'z'}));
  EXPECT_EQ(w16(a).to_utf8(), "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBDz");
  const std::array<char32_t, 4> b{0xD800, 0xFFFFFFFF, 0x110000, U'z'};
  EXPECT_EQ(w32(b).to_utf32(), (std::u32string{0xFFFD, 0xFFFD, 0xFFFD, U'z'}));
  EXPECT_EQ(w32(b).to_utf16(), (std::u16string{0xFFFD, 0xFFFD, 0xFFFD, u'z'}));
  EXPECT_EQ(w32(b).to_utf8(), "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBDz");
}

// UTF-8 of one character of each length.
TEST(WideText, Utf8) {
  const std::u32string s = {U'A', 0xE9, 0x20AC, 0x1F600};
  const std::string want = "A\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80";
  EXPECT_EQ(wide_text(s).to_utf8(), want);
  const std::u16string s16 = wide_text(s).to_utf16();
  EXPECT_EQ(wide_text(s16).to_utf8(), want);
}

// UTF-8 at each length's boundaries, encoded by hand: up to U+007F one
// byte, up to U+07FF two (110xxxxx 10xxxxxx), up to U+FFFF three, above
// that four; so U+007F is 1 byte, U+0080 and U+07FF 2, U+0800 and U+FFFF
// 3, U+10000 and U+10FFFF 4. From UTF-32 and from UTF-16 (the last two as
// surrogate pairs; format-notes §14).
TEST(WideText, Utf8LengthBoundaries) {
  struct one {
    char32_t c;
    std::string utf8;
  };
  const std::array<one, 7> cases{{{0x7F, "\x7F"},
                                  {0x80, "\xC2\x80"},
                                  {0x7FF, "\xDF\xBF"},
                                  {0x800, "\xE0\xA0\x80"},
                                  {0xFFFF, "\xEF\xBF\xBF"},
                                  {0x10000, "\xF0\x90\x80\x80"},
                                  {0x10FFFF, "\xF4\x8F\xBF\xBF"}}};
  for (const one& k : cases) {
    const std::u32string s32(1, k.c);
    EXPECT_EQ(wide_text(s32).to_utf8(), k.utf8) << static_cast<std::uint32_t>(k.c);
    const std::u16string s16 = wide_text(s32).to_utf16();
    EXPECT_EQ(wide_text(s16).to_utf8(), k.utf8) << static_cast<std::uint32_t>(k.c);
  }
}

// A wide_text never owns its units, so one cannot be made from a temporary
// string (const or not), while a literal, a string the caller keeps and a
// string view still make one.
static_assert(!std::is_constructible_v<wide_text, std::u16string&&>);
static_assert(!std::is_constructible_v<wide_text, std::u32string&&>);
static_assert(!std::is_constructible_v<wide_text, const std::u16string&&>);
static_assert(!std::is_constructible_v<wide_text, const std::u32string&&>);
static_assert(std::is_constructible_v<wide_text, std::u16string&>);
static_assert(std::is_constructible_v<wide_text, const std::u16string&>);
static_assert(std::is_constructible_v<wide_text, std::u32string&>);
static_assert(std::is_constructible_v<wide_text, const std::u32string&>);
static_assert(std::is_constructible_v<wide_text, const char16_t (&)[3]>);
static_assert(std::is_constructible_v<wide_text, const char32_t (&)[3]>);
static_assert(std::is_constructible_v<wide_text, std::u16string_view>);
static_assert(std::is_constructible_v<wide_text, std::u32string_view>);
static_assert(std::is_convertible_v<std::u16string_view, wide_text>);

TEST(WideText, LiteralsAndKeptStringsMakeText) {
  EXPECT_EQ(wide_text(u"Hi").size(), 2u);
  EXPECT_EQ(wide_text(U"Hi").width(), 4);
  const std::u16string kept = u"abc";
  EXPECT_EQ(wide_text(kept).size(), 3u);
}

// The raw units and their width, as given; from_bytes() checks the width
// and that the bytes are whole units.
TEST(WideText, BytesWidthAndFromBytes) {
  const std::u16string s = u"ab";
  const wide_text t(s);
  EXPECT_EQ(t.width(), 2);
  EXPECT_EQ(t.size(), 2u);
  ASSERT_EQ(t.bytes().size(), 4u);
  EXPECT_EQ(t.bytes()[0], std::byte{'a'});
  EXPECT_EQ(t.bytes()[1], std::byte{0});
  EXPECT_TRUE(wide_text().empty());
  EXPECT_EQ(wide_text().width(), 2);
  // Units read at odd addresses (no alignment needed).
  const std::array<std::byte, 9> raw{std::byte{0}, std::byte{0x41}, std::byte{0}, std::byte{0},
                                     std::byte{0}, std::byte{0x42}, std::byte{0}, std::byte{0},
                                     std::byte{0}};
  auto f = wide_text::from_bytes(std::span<const std::byte>(raw).subspan(1, 8), 4);
  ASSERT_TRUE(f.has_value());
  EXPECT_EQ(f.value().to_utf32(), U"AB");
  auto f2 = wide_text::from_bytes(std::span<const std::byte>(raw).subspan(1, 4), 2);
  ASSERT_TRUE(f2.has_value());
  EXPECT_EQ(f2.value().to_utf16(), (std::u16string{u'A', 0}));
  for (const int width : {0, 1, 3, 8}) {
    auto bad = wide_text::from_bytes(std::span<const std::byte>(raw).first(8), width);
    ASSERT_FALSE(bad.has_value()) << width;
    EXPECT_EQ(bad.error().code, errc::invalid_argument) << width;
  }
  auto partial = wide_text::from_bytes(std::span<const std::byte>(raw).first(6), 4);
  ASSERT_FALSE(partial.has_value());
  EXPECT_EQ(partial.error().code, errc::invalid_argument);
}

// The typed encoder refuses to convert a text holding an unpaired surrogate
// (or, from UTF-32, a value that is no character): invalid_object.
TEST(WideText, UnpairedSurrogateInvalidObject) {
  for (const char16_t lone : {char16_t{0xD800}, char16_t{0xDBFF}, char16_t{0xDC00}, char16_t{0xDFFF}}) {
    const std::array<char16_t, 3> a{u'x', lone, u'y'};
    blfx::test_structure s;
    s.name = w16(a);
    blfx::encode_options o;
    o.wide_char_width = 4;
    auto size = s.encoded_size(o);
    ASSERT_FALSE(size.has_value()) << static_cast<unsigned>(lone);
    EXPECT_EQ(size.error().code, errc::invalid_object) << static_cast<unsigned>(lone);
  }
  for (const char32_t bad : {char32_t{0xD800}, char32_t{0xDFFF}, char32_t{0x110000}, char32_t{0xFFFFFFFF}}) {
    const std::array<char32_t, 1> a{bad};
    blfx::test_structure s;
    s.executing_object_name = w32(a);
    blfx::encode_options o;
    o.wide_char_width = 2;
    auto size = s.encoded_size(o);
    ASSERT_FALSE(size.has_value()) << static_cast<std::uint32_t>(bad);
    EXPECT_EQ(size.error().code, errc::invalid_object);
  }
  // A valid pair converts.
  const std::array<char16_t, 2> pair{0xD83D, 0xDE00};
  blfx::test_structure ok;
  ok.text = w16(pair);
  blfx::encode_options o;
  o.wide_char_width = 4;
  auto size = ok.encoded_size(o);
  ASSERT_TRUE(size.has_value());
  EXPECT_EQ(size.value(), 64u);
}

}  // namespace
