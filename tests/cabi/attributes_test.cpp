// Reading the comment attributes through the C interface
// (docs/format-notes.md §14, §15, §18): names by index in ascending order
// of their UTF-16 code units, one per name (the later object of a name
// wins), malformed ones last; values by name; both in the platform's
// wchar_t (2 bytes on Windows, 4 on Linux) converted by the one
// converter whatever width the file holds. Sizes are bytes and count the
// terminator. A size too small: 0, nothing written, the needed size
// returned; an index past the end, and an unknown name: 0 and size 0, the
// buffer untouched, or the size as it was with no buffer, as the reference
// library does. Expected sizes and texts
// are worked by hand here.
#include "cabi_files.hpp"
#include "tail_file.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

using blfx::test::narrow;
using blfx::test::scratch_dir;

constexpr std::uint32_t read_mode = 0x80000000u;   // GENERIC_READ
constexpr std::uint32_t write_mode = 0x40000000u;  // GENERIC_WRITE
constexpr std::uint32_t wchar_size = sizeof(wchar_t);
constexpr wchar_t fill = static_cast<wchar_t>(0x5A5A);

// A read handle on `file` written into `dir` as `name`, closed when the
// object goes.
class handle {
public:
  handle(const scratch_dir& dir, const char* name, const std::vector<std::byte>& file) {
    const auto p = dir / name;
    blfx::test::write_file(p, file);
    h_ = BLCreateFile(narrow(p).c_str(), read_mode);
    EXPECT_NE(h_, BLINVALID_HANDLE_VALUE);
  }
  handle(const handle&) = delete;
  handle& operator=(const handle&) = delete;
  ~handle() { BLCloseHandle(h_); }
  BLHANDLE get() const noexcept { return h_; }

private:
  BLHANDLE h_ = BLINVALID_HANDLE_VALUE;
};

// A buffer of `n` wchar_t, every one `fill`.
std::vector<wchar_t> filled(std::size_t n) { return std::vector<wchar_t>(n, fill); }

// The first `n` units of `b`.
std::wstring units(const std::vector<wchar_t>& b, std::size_t n) { return std::wstring(b.data(), n); }

bool untouched(const std::vector<wchar_t>& b) {
  for (const wchar_t c : b) {
    if (c != fill) {
      return false;
    }
  }
  return true;
}

// A closed file whose final container holds `attributes` (type-65 objects,
// each followed by its inner pad, osz mod 4 zero bytes).
std::vector<std::byte> file_with(const std::vector<std::vector<std::byte>>& attributes) {
  std::vector<std::byte> payload;
  for (const auto& a : attributes) {
    blfx::test::append(payload, a, a.size() % 4);
  }
  blfx::test::tail_file_options o;
  o.final_payload = payload;
  return blfx::test::tail_file(o).bytes();
}

}  // namespace

// The standard tail file holds "N1" = "X1" and then "AB" = "C" at width 2,
// listed by name: index 0 names "AB" (3 units with the terminator: 6 bytes
// on Windows, 12 on Linux), index 1 "N1"; the value of "AB" is "C" (2
// units), of "N1" "X1". Each call sets the size to the bytes it wrote.
TEST(CabiAttr, Sizes) {
  scratch_dir dir;
  handle h(dir, "t.blf", blfx::test::tail_file().bytes());
  struct name_case {
    std::uint32_t index;
    std::wstring name;
    std::wstring value;
  };
  for (const name_case& c : {name_case{0, L"AB", L"C"}, name_case{1, L"N1", L"X1"}}) {
    SCOPED_TRACE(c.index);
    auto b = filled(16);
    std::uint32_t size = 16 * wchar_size;
    ASSERT_EQ(BLGetCommentAttributeName(h.get(), c.index, b.data(), &size), 1);
    EXPECT_EQ(size, (c.name.size() + 1) * wchar_size);
    EXPECT_EQ(units(b, c.name.size() + 1), c.name + L'\0');
    EXPECT_EQ(b[c.name.size() + 1], fill);  // nothing past the terminator

    auto v = filled(16);
    size = 16 * wchar_size;
    ASSERT_EQ(BLGetCommentAttributeString(h.get(), c.name.c_str(), v.data(), &size), 1);
    EXPECT_EQ(size, (c.value.size() + 1) * wchar_size);
    EXPECT_EQ(units(v, c.value.size() + 1), c.value + L'\0');
    EXPECT_EQ(v[c.value.size() + 1], fill);
  }
  // An exact size is enough.
  auto b = filled(3);
  std::uint32_t size = 3 * wchar_size;
  ASSERT_EQ(BLGetCommentAttributeName(h.get(), 1, b.data(), &size), 1);
  EXPECT_EQ(units(b, 3), std::wstring(L"N1") + L'\0');
}

// A size one byte short of the text and its terminator, and 0: 0, nothing
// written, the size set to the bytes needed (index 1, "N1": 3 units; "X1":
// 3 units). A null buffer gets the needed size too.
TEST(CabiAttr, TooSmallBuffer) {
  scratch_dir dir;
  handle h(dir, "t.blf", blfx::test::tail_file().bytes());
  const std::uint32_t needed = 3 * wchar_size;
  for (const std::uint32_t given : {needed - 1, 0u}) {
    SCOPED_TRACE(given);
    auto b = filled(4);
    std::uint32_t size = given;
    EXPECT_EQ(BLGetCommentAttributeName(h.get(), 1, b.data(), &size), 0);
    EXPECT_EQ(size, needed);
    EXPECT_TRUE(untouched(b));
    size = given;
    EXPECT_EQ(BLGetCommentAttributeString(h.get(), L"N1", b.data(), &size), 0);
    EXPECT_EQ(size, needed);
    EXPECT_TRUE(untouched(b));
  }
  std::uint32_t size = 64;
  EXPECT_EQ(BLGetCommentAttributeName(h.get(), 1, nullptr, &size), 0);
  EXPECT_EQ(size, needed);
  size = 64;
  EXPECT_EQ(BLGetCommentAttributeString(h.get(), L"N1", nullptr, &size), 0);
  EXPECT_EQ(size, needed);
}

// An index past the last attribute (2 and above, with two attributes):
// 0, the size set to 0, nothing written; with no buffer, 0 and the size as
// it was (as the reference library); a file with none: index 0 too.
TEST(CabiAttr, IndexPastEnd) {
  scratch_dir dir;
  handle h(dir, "t.blf", blfx::test::tail_file().bytes());
  for (const std::uint32_t index : {2u, 3u, 0xFFFFFFFFu}) {
    SCOPED_TRACE(index);
    auto b = filled(16);
    std::uint32_t size = 16 * wchar_size;
    EXPECT_EQ(BLGetCommentAttributeName(h.get(), index, b.data(), &size), 0);
    EXPECT_EQ(size, 0u);
    EXPECT_TRUE(untouched(b));
    size = 64 * wchar_size;
    EXPECT_EQ(BLGetCommentAttributeName(h.get(), index, nullptr, &size), 0);
    EXPECT_EQ(size, 64 * wchar_size);
  }
  blfx::test::tail_file_options o;
  o.with_final = false;
  handle bare(dir, "bare.blf", blfx::test::tail_file(o).bytes());
  auto b = filled(16);
  std::uint32_t size = 16 * wchar_size;
  EXPECT_EQ(BLGetCommentAttributeName(bare.get(), 0, b.data(), &size), 0);
  EXPECT_EQ(size, 0u);
  EXPECT_TRUE(untouched(b));
}

// A name no attribute has ("ZZ", "N", "N1X", the empty name, and the value
// "X1" taken as a name): 0 with the size set to 0 and nothing written, at
// every buffer size the reference library was observed with (0, 1, 2, 16
// and 64 units); with no buffer, 0 and the size as it was (as the
// reference library).
TEST(CabiAttr, UnknownName) {
  scratch_dir dir;
  handle h(dir, "t.blf", blfx::test::tail_file().bytes());
  for (const wchar_t* name : {L"ZZ", L"N", L"N1X", L"", L"X1"}) {
    SCOPED_TRACE(std::wstring(name).size());
    for (const std::uint32_t units : {0u, 1u, 2u, 16u, 64u}) {
      SCOPED_TRACE(units);
      auto b = filled(64);
      std::uint32_t size = units * wchar_size;
      EXPECT_EQ(BLGetCommentAttributeString(h.get(), name, b.data(), &size), 0);
      EXPECT_EQ(size, 0u);
      EXPECT_TRUE(untouched(b));
    }
    std::uint32_t size = 64 * wchar_size;
    EXPECT_EQ(BLGetCommentAttributeString(h.get(), name, nullptr, &size), 0);
    EXPECT_EQ(size, 64 * wchar_size);
  }
}

// Text at either width is given in the platform's wchar_t, converted
// (format-notes §14): "N" U+1F600 = "V" at width 4 and at width 2 (the
// character as the pair D83D DE00). On Windows (2-byte wchar_t) the name
// is N D83D DE00 and a terminator, 4 units, 8 bytes; on Linux (4-byte) N
// 1F600 and a terminator, 3 units, 12 bytes. Its value "V": 2 units. The
// name is found by the caller's wchar_t spelling of it.
TEST(CabiAttr, BothWidthsConverted) {
  scratch_dir dir;
  const std::u32string text32 = std::u32string(U"N\U0001F600") + U'\0' + U"V" + U'\0';
  const std::u16string text16 = {u'N', static_cast<char16_t>(0xD83D), static_cast<char16_t>(0xDE00), u'\0',
                                  u'V', u'\0'};
#if defined(_WIN32)
  const std::wstring name = {L'N', static_cast<wchar_t>(0xD83D), static_cast<wchar_t>(0xDE00)};
#else
  const std::wstring name = {L'N', static_cast<wchar_t>(0x1F600)};
#endif
  int n = 0;
  for (const auto& text : {blfx::test::utf32_bytes(text32), blfx::test::utf16_bytes(text16)}) {
    SCOPED_TRACE(n);
    const std::string file = "w" + std::to_string(n++) + ".blf";
    handle h(dir, file.c_str(), file_with({blfx::test::attribute_object(text)}));
    std::uint32_t count = 0;
    ASSERT_EQ(BLGetNumCommentAttributes(h.get(), &count), 1);
    ASSERT_EQ(count, 1u);
    auto b = filled(8);
    std::uint32_t size = 8 * wchar_size;
    ASSERT_EQ(BLGetCommentAttributeName(h.get(), 0, b.data(), &size), 1);
    EXPECT_EQ(size, (name.size() + 1) * wchar_size);
    EXPECT_EQ(units(b, name.size() + 1), name + L'\0');
    auto v = filled(8);
    size = 8 * wchar_size;
    ASSERT_EQ(BLGetCommentAttributeString(h.get(), name.c_str(), v.data(), &size), 1);
    EXPECT_EQ(size, 2 * wchar_size);
    EXPECT_EQ(units(v, 2), std::wstring(L"V") + L'\0');
  }
}

// Two attributes with the same name ("K" = "A", a malformed one, "K" =
// "B"): one is listed, the later in file order, at index 0, and gives "B".
// A malformed attribute (its text lacks its terminators) still counts, is
// listed after the named ones (index 1), and gives an empty name: its name
// call returns 1 with the terminator alone, the size set to one wchar_t; a
// size below that, or no buffer, returns 0 with that size and writes
// nothing. No name finds it, the empty name included (0, size 0).
TEST(CabiAttr, DuplicateAndMalformed) {
  scratch_dir dir;
  const auto first = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string(u"K\0A\0", 4)));
  const auto bad = blfx::test::attribute_object(blfx::test::utf16_bytes(u"KQ"));
  const auto second = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string(u"K\0B\0", 4)));
  handle h(dir, "dup.blf", file_with({first, bad, second}));
  std::uint32_t count = 0;
  ASSERT_EQ(BLGetNumCommentAttributes(h.get(), &count), 1);
  ASSERT_EQ(count, 2u);
  auto v = filled(4);
  std::uint32_t size = 4 * wchar_size;
  ASSERT_EQ(BLGetCommentAttributeString(h.get(), L"K", v.data(), &size), 1);
  EXPECT_EQ(units(v, 2), std::wstring(L"B") + L'\0');
  auto b = filled(4);
  size = 4 * wchar_size;
  EXPECT_EQ(BLGetCommentAttributeName(h.get(), 1, b.data(), &size), 1);
  EXPECT_EQ(size, wchar_size);
  EXPECT_EQ(b[0], L'\0');
  EXPECT_EQ(b[1], fill);
  for (const std::uint32_t given : {wchar_size - 1, 0u}) {
    SCOPED_TRACE(given);
    auto t = filled(4);
    size = given;
    EXPECT_EQ(BLGetCommentAttributeName(h.get(), 1, t.data(), &size), 0);
    EXPECT_EQ(size, wchar_size);
    EXPECT_TRUE(untouched(t));
  }
  size = 64;
  EXPECT_EQ(BLGetCommentAttributeName(h.get(), 1, nullptr, &size), 0);
  EXPECT_EQ(size, wchar_size);
  for (const wchar_t* name : {L"KQ", L""}) {
    SCOPED_TRACE(std::wstring(name).size());
    auto t = filled(4);
    size = 4 * wchar_size;
    EXPECT_EQ(BLGetCommentAttributeString(h.get(), name, t.data(), &size), 0);
    EXPECT_EQ(size, 0u);
    EXPECT_TRUE(untouched(t));
  }
  size = 4 * wchar_size;
  ASSERT_EQ(BLGetCommentAttributeName(h.get(), 0, b.data(), &size), 1);
  EXPECT_EQ(units(b, 2), std::wstring(L"K") + L'\0');
  auto past = filled(4);
  size = 4 * wchar_size;
  EXPECT_EQ(BLGetCommentAttributeName(h.get(), 2, past.data(), &size), 0);
  EXPECT_EQ(size, 0u);
  EXPECT_TRUE(untouched(past));
}

// The index order is the name order: a file holding "Zeta", "Mid", "Beta",
// "Alpha" and again "Mid" (values 4, 3, 2, 1, 5) lists Alpha, Beta, Mid,
// Zeta, the count 4, and "Mid" gives the later object's value, "5".
TEST(CabiAttr, ListedByName) {
  scratch_dir dir;
  std::vector<std::vector<std::byte>> objects;
  for (const std::u16string_view text :
       {std::u16string_view(u"Zeta\0" u"4\0", 7), std::u16string_view(u"Mid\0" u"3\0", 6),
        std::u16string_view(u"Beta\0" u"2\0", 7), std::u16string_view(u"Alpha\0" u"1\0", 8),
        std::u16string_view(u"Mid\0" u"5\0", 6)}) {
    objects.push_back(blfx::test::attribute_object(blfx::test::utf16_bytes(text)));
  }
  handle h(dir, "order.blf", file_with(objects));
  std::uint32_t count = 0;
  ASSERT_EQ(BLGetNumCommentAttributes(h.get(), &count), 1);
  EXPECT_EQ(count, 4u);
  const std::wstring want[] = {L"Alpha", L"Beta", L"Mid", L"Zeta"};
  for (std::uint32_t i = 0; i < 4; ++i) {
    SCOPED_TRACE(i);
    auto b = filled(8);
    std::uint32_t size = 8 * wchar_size;
    ASSERT_EQ(BLGetCommentAttributeName(h.get(), i, b.data(), &size), 1);
    EXPECT_EQ(std::wstring(b.data()), want[i]);
  }
  auto v = filled(4);
  std::uint32_t size = 4 * wchar_size;
  ASSERT_EQ(BLGetCommentAttributeString(h.get(), L"Mid", v.data(), &size), 1);
  EXPECT_EQ(units(v, 2), std::wstring(L"5") + L'\0');
}

// Enumeration as a caller writes it: for each index, a size-0 probe for
// the name's size, then the name with that size, until an index past the
// end (0 with size 0); then each name's value, probed the same way. A
// malformed attribute between two valid ones in the file ("N0" = "V0",
// malformed, "N2" = "V2") is listed after them and gives an empty name;
// it does not end the enumeration; the empty name finds no value (0, size
// 0). The loop is bounded, so a call that kept answering "too small" ends
// it.
TEST(CabiAttr, MalformedDoesNotStopEnumeration) {
  scratch_dir dir;
  const auto n0 = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string(u"N0\0V0\0", 6)));
  const auto bad = blfx::test::attribute_object(blfx::test::utf16_bytes(u"KQ"));
  const auto n2 = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string(u"N2\0V2\0", 6)));
  handle h(dir, "enum.blf", file_with({n0, bad, n2}));
  std::vector<std::wstring> names;
  for (std::uint32_t index = 0; index < 8; ++index) {
    std::uint32_t size = 0;
    if (BLGetCommentAttributeName(h.get(), index, nullptr, &size) != 0 || size == 0) {
      break;  // past the end (or a probe that does not answer)
    }
    ASSERT_EQ(size % wchar_size, 0u);
    std::vector<wchar_t> b(size / wchar_size, fill);
    std::uint32_t given = size;
    if (BLGetCommentAttributeName(h.get(), index, b.data(), &given) != 1) {
      break;  // the retry with the size given back failed
    }
    EXPECT_EQ(given, size);
    names.emplace_back(b.data());
  }
  EXPECT_EQ(names, (std::vector<std::wstring>{L"N0", L"N2", L""}));
  std::vector<std::wstring> values;
  for (const std::wstring& name : names) {
    std::uint32_t size = 0;
    if (BLGetCommentAttributeString(h.get(), name.c_str(), nullptr, &size) != 0 || size == 0) {
      values.emplace_back(L"(none)");
      continue;
    }
    std::vector<wchar_t> b(size / wchar_size, fill);
    std::uint32_t given = size;
    ASSERT_EQ(BLGetCommentAttributeString(h.get(), name.c_str(), b.data(), &given), 1);
    values.emplace_back(b.data());
  }
  EXPECT_EQ(values, (std::vector<std::wstring>{L"V0", L"V2", L"(none)"}));
}

// Null size pointers and names fail; a write handle, a closed handle and a
// value the registry never handed out fail with the size unchanged.
TEST(CabiAttr, RefusedArguments) {
  scratch_dir dir;
  handle h(dir, "t.blf", blfx::test::tail_file().bytes());
  auto b = filled(16);
  EXPECT_EQ(BLGetCommentAttributeName(h.get(), 0, b.data(), nullptr), 0);
  EXPECT_EQ(BLGetCommentAttributeString(h.get(), L"N1", b.data(), nullptr), 0);
  std::uint32_t size = 16 * wchar_size;
  EXPECT_EQ(BLGetCommentAttributeString(h.get(), nullptr, b.data(), &size), 0);
  EXPECT_EQ(size, 16 * wchar_size);
  EXPECT_TRUE(untouched(b));

  BLHANDLE w = BLCreateFile(narrow(dir / "w.blf").c_str(), write_mode);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  for (BLHANDLE x : {w, static_cast<BLHANDLE>(nullptr), BLINVALID_HANDLE_VALUE}) {
    size = 16 * wchar_size;
    EXPECT_EQ(BLGetCommentAttributeName(x, 0, b.data(), &size), 0);
    EXPECT_EQ(BLGetCommentAttributeName(x, 5, b.data(), &size), 0);
    EXPECT_EQ(BLGetCommentAttributeString(x, L"N1", b.data(), &size), 0);
    EXPECT_EQ(size, 16 * wchar_size);
  }
  EXPECT_EQ(BLCloseHandle(w), 1);
  EXPECT_TRUE(untouched(b));
}
