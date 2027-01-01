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

// A data container whose header is damaged refuses the tail claim: no
// attribute is listed, though the file opens without looking at every
// container and the statistics are those of the header.
TEST(CabiAttr, NoneBehindADamagedContainer) {
  const scratch_dir dir;
  blfx::test::blf_builder b = blfx::test::tail_file().builder;
  b.put_u32(344 + 12, 11);  // data container B's type
  const handle h(dir, "damaged.blf", b.bytes());
  VBLFileStatistics before{};
  before.mStatisticsSize = sizeof before;
  ASSERT_EQ(BLGetFileStatistics(h.get(), &before), 1);
  std::uint32_t count = 99;
  ASSERT_EQ(BLGetNumCommentAttributes(h.get(), &count), 1);
  EXPECT_EQ(count, 0u);
  std::uint32_t size = 7;
  wchar_t text[8] = {};
  EXPECT_EQ(BLGetCommentAttributeName(h.get(), 0, text, &size), 0);
  EXPECT_EQ(size, 0u);
  size = 7;
  EXPECT_EQ(BLGetCommentAttributeString(h.get(), L"N1", text, &size), 0);
  EXPECT_EQ(size, 0u);
  VBLFileStatistics after{};
  after.mStatisticsSize = sizeof after;
  ASSERT_EQ(BLGetFileStatistics(h.get(), &after), 1);
  EXPECT_EQ(after.mFileSize, before.mFileSize);
  EXPECT_EQ(after.mObjectsRead, before.mObjectsRead);
  EXPECT_EQ(after.mObjectCount, before.mObjectCount);
}

// A file cut short by another program while it is open: whether its tail is
// one cannot be told, and the calls fail as for an unknown name. The
// attributes set on the handle still answer by name.
TEST(CabiAttr, SourceErrorInTheTailCheck) {
  const scratch_dir dir;
  const handle h(dir, "cut.blf", blfx::test::tail_file().bytes());
  ASSERT_EQ(BLSetCommentAttributeString(h.get(), L"own", L"v"), 1);
  std::filesystem::resize_file(dir / "cut.blf", 300);  // data container B is at 344
  std::uint32_t count = 99;
  EXPECT_EQ(BLGetNumCommentAttributes(h.get(), &count), 0);
  EXPECT_EQ(count, 99u);
  auto b = filled(8);
  std::uint32_t size = 7;
  EXPECT_EQ(BLGetCommentAttributeName(h.get(), 0, b.data(), &size), 0);
  EXPECT_EQ(size, 0u);
  size = 7;
  EXPECT_EQ(BLGetCommentAttributeName(h.get(), 0, nullptr, &size), 0);
  EXPECT_EQ(size, 7u);
  EXPECT_EQ(BLGetCommentAttributeString(h.get(), L"N1", b.data(), &size), 0);
  EXPECT_EQ(size, 0u);
  size = 7;
  EXPECT_EQ(BLGetCommentAttributeString(h.get(), L"N1", nullptr, &size), 0);
  EXPECT_EQ(size, 7u);
  EXPECT_EQ(b, filled(8));
  size = 8 * wchar_size;
  ASSERT_EQ(BLGetCommentAttributeString(h.get(), L"own", b.data(), &size), 1);
  EXPECT_EQ(units(b, 2), std::wstring(L"v\0", 2));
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

// A read handle's own set sorting after every key of the file, whose final
// container also holds a malformed attribute (no key): the file's keyed
// attributes and the handle's own in name order, then the keyless one.
TEST(CabiAttr, OwnSetBeforeKeyless) {
  scratch_dir dir;
  const auto n0 = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string(u"N0\0V0\0", 6)));
  const auto bad = blfx::test::attribute_object(blfx::test::utf16_bytes(u"KQ"));
  const auto n2 = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string(u"N2\0V2\0", 6)));
  handle h(dir, "keyless.blf", file_with({n0, bad, n2}));
  ASSERT_EQ(BLSetCommentAttributeString(h.get(), L"ZZ", L"own"), 1);
  std::uint32_t count = 0;
  ASSERT_EQ(BLGetNumCommentAttributes(h.get(), &count), 1);
  ASSERT_EQ(count, 4u);
  std::vector<std::wstring> names;
  for (std::uint32_t i = 0; i < count; ++i) {
    auto b = filled(16);
    std::uint32_t size = 16 * wchar_size;
    ASSERT_EQ(BLGetCommentAttributeName(h.get(), i, b.data(), &size), 1) << i;
    names.emplace_back(b.data());
  }
  EXPECT_EQ(names, (std::vector<std::wstring>{L"N0", L"N2", L"ZZ", L""}));
  auto b = filled(16);
  std::uint32_t size = 16 * wchar_size;
  ASSERT_EQ(BLGetCommentAttributeString(h.get(), L"ZZ", b.data(), &size), 1);
  EXPECT_EQ(std::wstring(b.data()), L"own");
}

// A value by name prefers the handle's own attribute: the file holds the
// name A followed by the unpaired unit D800 (given as A U+FFFD) = "F", the
// handle sets A U+FFFD = "own"; both are listed (their keys differ), the
// file's first, and the name A U+FFFD gives "own".
TEST(CabiAttr, OwnSetAnswersByName) {
  scratch_dir dir;
  const std::u16string text{u'A', static_cast<char16_t>(0xD800), u'\0', u'F', u'\0'};
  handle h(dir, "invalid.blf", file_with({blfx::test::attribute_object(blfx::test::utf16_bytes(text))}));
  const std::wstring name{L'A', static_cast<wchar_t>(0xFFFD)};
  ASSERT_EQ(BLSetCommentAttributeString(h.get(), name.c_str(), L"own"), 1);
  std::uint32_t count = 0;
  ASSERT_EQ(BLGetNumCommentAttributes(h.get(), &count), 1);
  ASSERT_EQ(count, 2u);
  for (std::uint32_t i = 0; i < 2; ++i) {
    auto b = filled(16);
    std::uint32_t size = 16 * wchar_size;
    ASSERT_EQ(BLGetCommentAttributeName(h.get(), i, b.data(), &size), 1) << i;
    EXPECT_EQ(std::wstring(b.data()), name) << i;
  }
  auto b = filled(16);
  std::uint32_t size = 16 * wchar_size;
  ASSERT_EQ(BLGetCommentAttributeString(h.get(), name.c_str(), b.data(), &size), 1);
  EXPECT_EQ(std::wstring(b.data()), L"own");
}

// Null size pointers and names fail; a closed handle and a value the
// registry never handed out fail with the size unchanged.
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
  EXPECT_EQ(BLCloseHandle(w), 1);
  for (BLHANDLE x : {w, static_cast<BLHANDLE>(nullptr), BLINVALID_HANDLE_VALUE}) {
    size = 16 * wchar_size;
    EXPECT_EQ(BLGetCommentAttributeName(x, 0, b.data(), &size), 0);
    EXPECT_EQ(BLGetCommentAttributeName(x, 5, b.data(), &size), 0);
    EXPECT_EQ(BLGetCommentAttributeString(x, L"N1", b.data(), &size), 0);
    EXPECT_EQ(size, 16 * wchar_size);
    EXPECT_EQ(BLSetCommentAttributeString(x, L"N1", L"V"), 0);
  }
  EXPECT_TRUE(untouched(b));
}

namespace {

// The names a handle lists by index, then each name's value by name.
struct listing {
  std::vector<std::wstring> names;
  std::vector<std::wstring> values;
};

listing listed(BLHANDLE h) {
  listing out;
  std::uint32_t count = 0;
  EXPECT_EQ(BLGetNumCommentAttributes(h, &count), 1);
  for (std::uint32_t i = 0; i < count && i < 64; ++i) {
    auto b = filled(32);
    std::uint32_t size = 32 * wchar_size;
    EXPECT_EQ(BLGetCommentAttributeName(h, i, b.data(), &size), 1) << i;
    out.names.emplace_back(b.data());
  }
  for (const std::wstring& name : out.names) {
    auto b = filled(32);
    std::uint32_t size = 32 * wchar_size;
    EXPECT_EQ(BLGetCommentAttributeString(h, name.c_str(), b.data(), &size), 1);
    out.values.emplace_back(b.data());
  }
  return out;
}

// The standard tail file's data, tail and final region, with the tail
// claim falling once the data is read: the last data object D ends past
// 0x48, its first 4 bytes cut before it and the tail object T after them
// (as Tail.ClaimFallAcrossTailContainers builds it). The final container
// holds "N1" = "X1" and "AB" = "C".
std::vector<std::byte> claim_falls_file() {
  blfx::test::blf_builder b;
  std::vector<std::byte> a;
  blfx::test::append(a, blfx::test::make_object(86, 56, 1));
  blfx::test::append(a, blfx::test::make_object(86, 56, 2));
  blfx::test::object_options tv;
  tv.object_version = 0;
  const auto t = blfx::test::make_object(115, 65564, 7, tv);
  auto d = blfx::test::make_object(65564, 4 + 65564, 4);
  std::copy(t.begin(), t.end(), d.begin() + 4);
  std::vector<std::byte> last;
  blfx::test::append(last, blfx::test::make_object(86, 56, 3));
  last.insert(last.end(), d.begin(), d.begin() + 4);
  b.container(a);
  b.container(last);
  b.add_tail_region(t, blfx::test::region_options{{0, 2}, 0, {}, std::nullopt, 0});
  std::vector<std::byte> fp;
  blfx::test::append(fp, blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string_view(u"N1\0X1\0", 6))));
  blfx::test::append(fp, blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string_view(u"AB\0C\0", 5))), 2);
  b.add_final_container(fp);
  b.set_tail_pointers();
  return b.bytes();
}

}  // namespace

// A set on a read handle returns 1 and is listed by that handle's getters
// in name order with the file's ("N1" = "X1", "AB" = "C"): "B" = "y" goes
// between them; a set of "N1" replaces the file's value. The file is not
// changed (its bytes before and after the handle is closed). A file with no
// tail, and one whose claim falls once the data is read, list the sets
// alone (after the fall the file's attributes are no longer listed).
TEST(CabiAttr, ReadHandleSet) {
  scratch_dir dir;
  const auto file = blfx::test::tail_file().bytes();
  {
    handle h(dir, "t.blf", file);
    ASSERT_EQ(BLSetCommentAttributeString(h.get(), L"B", L"y"), 1);
    listing l = listed(h.get());
    EXPECT_EQ(l.names, (std::vector<std::wstring>{L"AB", L"B", L"N1"}));
    EXPECT_EQ(l.values, (std::vector<std::wstring>{L"C", L"y", L"X1"}));
    ASSERT_EQ(BLSetCommentAttributeString(h.get(), L"N1", L"Z"), 1);
    l = listed(h.get());
    EXPECT_EQ(l.names, (std::vector<std::wstring>{L"AB", L"B", L"N1"}));
    EXPECT_EQ(l.values, (std::vector<std::wstring>{L"C", L"y", L"Z"}));
    ASSERT_EQ(BLSetCommentAttributeString(h.get(), L"0", L""), 1);
    l = listed(h.get());
    EXPECT_EQ(l.names, (std::vector<std::wstring>{L"0", L"AB", L"B", L"N1"}));
  }
  EXPECT_EQ(blfx::test::file_bytes(dir / "t.blf"), file);
  {
    blfx::test::tail_file_options o;
    o.with_final = false;
    handle bare(dir, "bare.blf", blfx::test::tail_file(o).bytes());
    ASSERT_EQ(BLSetCommentAttributeString(bare.get(), L"K", L"v"), 1);
    const listing l = listed(bare.get());
    EXPECT_EQ(l.names, (std::vector<std::wstring>{L"K"}));
    EXPECT_EQ(l.values, (std::vector<std::wstring>{L"v"}));
  }
  {
    handle falls(dir, "falls.blf", claim_falls_file());
    ASSERT_EQ(BLSetCommentAttributeString(falls.get(), L"K", L"v"), 1);
    EXPECT_EQ(listed(falls.get()).names, (std::vector<std::wstring>{L"AB", L"K", L"N1"}));
    VBLObjectHeaderBase base{};
    int skipped = 0;
    while (BLSkipObject(falls.get(), &base) == 1 && skipped < 100) {
      ++skipped;
    }
    EXPECT_GT(skipped, 3);
    const listing l = listed(falls.get());
    EXPECT_EQ(l.names, (std::vector<std::wstring>{L"K"}));
    EXPECT_EQ(l.values, (std::vector<std::wstring>{L"v"}));
  }
}

// The getters answer on a write handle from the attributes set so far, in
// name order, with a read handle's size rules: the count, names by index
// and values by name; an index past the end or an unknown name with a
// buffer: 0, size 0, the buffer untouched; with no buffer: 0, the size as
// it was; a known index or name with no buffer: 0, the size needed. The
// closed file lists the same.
TEST(CabiAttr, WriteHandleGetters) {
  scratch_dir dir;
  const auto path = narrow(dir / "w.blf");
  BLHANDLE w = BLCreateFile(path.c_str(), write_mode);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  std::uint32_t count = 7;
  ASSERT_EQ(BLGetNumCommentAttributes(w, &count), 1);
  EXPECT_EQ(count, 0u);
  ASSERT_EQ(BLSetCommentAttributeString(w, L"b", L"2"), 1);
  ASSERT_EQ(BLSetCommentAttributeString(w, L"a", L"1"), 1);
  ASSERT_EQ(BLSetCommentAttributeString(w, L"b", L"22"), 1);
  const listing l = listed(w);
  EXPECT_EQ(l.names, (std::vector<std::wstring>{L"a", L"b"}));
  EXPECT_EQ(l.values, (std::vector<std::wstring>{L"1", L"22"}));
  for (const std::uint32_t index : {2u, 0xFFFFFFFFu}) {
    SCOPED_TRACE(index);
    auto b = filled(16);
    std::uint32_t size = 16 * wchar_size;
    EXPECT_EQ(BLGetCommentAttributeName(w, index, b.data(), &size), 0);
    EXPECT_EQ(size, 0u);
    EXPECT_TRUE(untouched(b));
    size = 64 * wchar_size;
    EXPECT_EQ(BLGetCommentAttributeName(w, index, nullptr, &size), 0);
    EXPECT_EQ(size, 64 * wchar_size);
  }
  for (const wchar_t* name : {L"c", L"", L"A"}) {
    SCOPED_TRACE(std::wstring(name).size());
    auto b = filled(16);
    std::uint32_t size = 16 * wchar_size;
    EXPECT_EQ(BLGetCommentAttributeString(w, name, b.data(), &size), 0);
    EXPECT_EQ(size, 0u);
    EXPECT_TRUE(untouched(b));
    size = 64 * wchar_size;
    EXPECT_EQ(BLGetCommentAttributeString(w, name, nullptr, &size), 0);
    EXPECT_EQ(size, 64 * wchar_size);
  }
  std::uint32_t size = 64 * wchar_size;
  EXPECT_EQ(BLGetCommentAttributeName(w, 1, nullptr, &size), 0);
  EXPECT_EQ(size, 2 * wchar_size);
  size = 64 * wchar_size;
  EXPECT_EQ(BLGetCommentAttributeString(w, L"b", nullptr, &size), 0);
  EXPECT_EQ(size, 3 * wchar_size);
  ASSERT_EQ(BLCloseHandle(w), 1);
  BLHANDLE r = BLCreateFile(path.c_str(), read_mode);
  ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
  const listing back = listed(r);
  EXPECT_EQ(back.names, l.names);
  EXPECT_EQ(back.values, l.values);
  EXPECT_EQ(BLCloseHandle(r), 1);
}

// A null name or value: 0 on both kinds of handle, nothing stored.
TEST(CabiAttr, NullArguments) {
  scratch_dir dir;
  BLHANDLE w = BLCreateFile(narrow(dir / "w.blf").c_str(), write_mode);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  handle r(dir, "t.blf", blfx::test::tail_file().bytes());
  for (BLHANDLE h : {w, r.get()}) {
    EXPECT_EQ(BLSetCommentAttributeString(h, nullptr, L"v"), 0);
    EXPECT_EQ(BLSetCommentAttributeString(h, L"n", nullptr), 0);
    EXPECT_EQ(BLSetCommentAttributeString(h, nullptr, nullptr), 0);
  }
  std::uint32_t count = 7;
  ASSERT_EQ(BLGetNumCommentAttributes(w, &count), 1);
  EXPECT_EQ(count, 0u);
  ASSERT_EQ(BLGetNumCommentAttributes(r.get(), &count), 1);
  EXPECT_EQ(count, 2u);
  EXPECT_EQ(BLCloseHandle(w), 1);
}

// The text is written in 2-byte units on every platform. Where wchar_t is 4
// bytes (Linux) a character above U+FFFF becomes a surrogate pair, and a
// unit with no 2-byte form (a surrogate value, or above U+10FFFF) refuses
// the set (0, nothing stored), on a write and on a read handle alike; where
// it is 2 bytes (Windows) the units are copied as they are, an unpaired
// surrogate included.
TEST(CabiAttr, SetConversion) {
  scratch_dir dir;
  const auto path = narrow(dir / "w.blf");
  BLHANDLE w = BLCreateFile(path.c_str(), write_mode);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  ASSERT_EQ(BLSetWriteOptions(w, 0, 0), 1);  // stored containers
  handle r(dir, "t.blf", blfx::test::tail_file().bytes());
#if defined(_WIN32)
  const std::wstring smile = {static_cast<wchar_t>(0xD83D), static_cast<wchar_t>(0xDE00)};
  const std::wstring lone = {static_cast<wchar_t>(0xD800)};
  for (BLHANDLE h : {w, r.get()}) {
    EXPECT_EQ(BLSetCommentAttributeString(h, lone.c_str(), L"v"), 1);
  }
#else
  const std::wstring smile = {static_cast<wchar_t>(0x1F600)};
  const std::wstring bad[] = {{static_cast<wchar_t>(0xD800)}, {static_cast<wchar_t>(0xDFFF)},
                              {static_cast<wchar_t>(0x110000)}};
  for (BLHANDLE h : {w, r.get()}) {
    for (const std::wstring& b : bad) {
      EXPECT_EQ(BLSetCommentAttributeString(h, b.c_str(), L"v"), 0);
      EXPECT_EQ(BLSetCommentAttributeString(h, L"n", b.c_str()), 0);
    }
  }
#endif
  ASSERT_EQ(BLSetCommentAttributeString(w, smile.c_str(), L"s"), 1);
  ASSERT_EQ(BLSetCommentAttributeString(r.get(), smile.c_str(), L"s"), 1);
  const listing in_reader = listed(r.get());
  EXPECT_EQ(in_reader.names.back(), smile);
  ASSERT_EQ(BLCloseHandle(w), 1);
  const auto f = blfx::test::file_bytes(dir / "w.blf");
  const std::uint64_t final_at = blfx::test::read_le(f, 0x48, 8) + blfx::test::read_le(f, 0x50, 4);
  const auto payload_at = static_cast<std::size_t>(final_at) + 32;
  // The last object (the smile sorts after every name below U+D800): its
  // name's units at +48.
  const auto payload_end =
      payload_at + static_cast<std::size_t>(blfx::test::read_le(f, static_cast<std::size_t>(final_at) + 24, 4));
  ASSERT_LE(payload_end, f.size());
  std::size_t at = payload_at;
  std::size_t last = at;
  while (at + 16 <= payload_end) {
    last = at;
    const auto size = static_cast<std::size_t>(blfx::test::read_le(f, at + 8, 4));
    ASSERT_GE(size, 16u);
    at += size + size % 4;
  }
  EXPECT_EQ(blfx::test::read_le(f, last + 48, 2), 0xD83Du);
  EXPECT_EQ(blfx::test::read_le(f, last + 50, 2), 0xDE00u);
  EXPECT_EQ(blfx::test::read_le(f, last + 52, 2), 0u);
}
