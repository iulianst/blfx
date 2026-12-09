// Comment attributes written by blfx's writer (blfx/writer.hpp,
// set_comment_attribute; docs/format-notes.md §15): one type-65 object per
// name in the final region, in ascending order of the names' UTF-16 code
// units, a later set of a name replacing its value; header size 32, version
// 1, +16..+31 zero, source +32 0, +36 0, +40 the text's byte count,
// +44..+47 0, the text `name NUL value NUL`, then osz mod 4 pad bytes; the
// region cut at 131072 payload bytes. Every expected size is worked out
// here by hand from the reference library's observed files. Public API
// only.
#include "blf_builder.hpp"
#include "failing_sink.hpp"
#include "writer_helpers.hpp"

#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using blfx::errc;
using blfx::flush_mode;
using blfx::writer_options;
using blfx::test::closed_parts;
using blfx::test::make_object;
using blfx::test::make_sink_writer;
using blfx::test::read_le;
using blfx::test::walk_file;
using blfx::test::write_bytes;
using bytes = std::vector<std::byte>;

writer_options level(int l, int width = 2) {
  writer_options o;
  o.compression_level = l;
  o.wide_char_width = width;
  return o;
}

// The final region of a closed file: its containers walked by hand (the
// region put behind 144 bytes of nothing, where walk_file starts), the
// payloads joined, and the objects found in them (each followed by its
// osz mod 4 pad).
struct final_region {
  blfx::test::walked_file walked;
  std::vector<bytes> objects;
  std::uint64_t length = 0;  // 0x54
};

final_region final_of(const bytes& file) {
  final_region f;
  const auto parts = closed_parts(file);
  EXPECT_TRUE(parts.has_tail);
  bytes padded(144);
  padded.insert(padded.end(), parts.final_region.begin(), parts.final_region.end());
  f.walked = walk_file(padded);
  EXPECT_TRUE(f.walked.clean) << f.walked.problem;
  f.length = read_le(file, 0x54, 4);
  const bytes& s = f.walked.stream;
  std::size_t at = 0;
  while (at + 16 <= s.size()) {
    const auto size = static_cast<std::size_t>(read_le(s, at + 8, 4));
    if (size < 16 || size > s.size() - at) {
      ADD_FAILURE() << "an object that does not frame at " << at;
      break;
    }
    f.objects.emplace_back(s.begin() + static_cast<std::ptrdiff_t>(at),
                           s.begin() + static_cast<std::ptrdiff_t>(at + size));
    at += size + size % 4;
  }
  EXPECT_EQ(at, s.size()) << "bytes after the last object";
  return f;
}

// `text` as little-endian units of `width` bytes, each char16_t one unit
// (the tests' texts hold no surrogate at width 4).
bytes units(std::u16string_view text, int width) {
  bytes out;
  for (const char16_t c : text) {
    for (int i = 0; i < width; ++i) {
      out.push_back(static_cast<std::byte>((static_cast<unsigned>(c) >> (8 * i)) & 0xFFu));
    }
  }
  return out;
}

// The expected object of an attribute: the layout above, field by field.
bytes attribute_object(std::u16string_view name, std::u16string_view value, int width) {
  bytes text = units(name, width);
  text.resize(text.size() + static_cast<std::size_t>(width));
  const bytes v = units(value, width);
  text.insert(text.end(), v.begin(), v.end());
  text.resize(text.size() + static_cast<std::size_t>(width));
  bytes o(48);
  const auto put = [&o](std::size_t at, std::uint64_t field, int n) {
    for (int i = 0; i < n; ++i) {
      o[at + static_cast<std::size_t>(i)] = static_cast<std::byte>((field >> (8 * i)) & 0xFFu);
    }
  };
  put(0, 0x4A424F4Cu, 4);
  put(4, 32, 2);
  put(6, 1, 2);
  put(8, 48 + text.size(), 4);
  put(12, 65, 4);
  put(40, text.size(), 4);
  o.insert(o.end(), text.begin(), text.end());
  return o;
}

// The attributes blfx's reader lists for `file`, as (name, value) in UTF-16.
std::vector<std::pair<std::u16string, std::u16string>> read_back(const bytes& file) {
  std::vector<std::pair<std::u16string, std::u16string>> out;
  auto r = blfx::reader::open(blfx::make_memory_source(file));
  EXPECT_TRUE(r.has_value());
  if (!r) {
    return out;
  }
  EXPECT_EQ(r.value().info().tail, blfx::tail_status::valid);
  for (const blfx::comment_attribute& a : r.value().tail().comment_attributes()) {
    EXPECT_FALSE(a.malformed);
    out.emplace_back(a.name_utf16(), a.value_utf16());
  }
  return out;
}

// A writer over a fresh sink at `options`, `sets` made in order (each must
// succeed), closed: the file.
bytes written_with(const writer_options& options, const std::vector<std::pair<std::u16string, std::u16string>>& sets) {
  auto s = make_sink_writer(options);
  for (const auto& [n, v] : sets) {
    const auto r = s->set_comment_attribute(n, v);
    EXPECT_TRUE(r.has_value()) << r.error().message;
  }
  const auto c = s->close();
  EXPECT_TRUE(c.has_value()) << c.error().message;
  return s.bytes();
}

using pairs = std::vector<std::pair<std::u16string, std::u16string>>;

// Each object's name, read from its text at `width`.
std::vector<std::u16string> object_names(const final_region& f, int width) {
  std::vector<std::u16string> out;
  for (const bytes& o : f.objects) {
    std::u16string name;
    for (std::size_t at = 48; at + static_cast<std::size_t>(width) <= o.size();
         at += static_cast<std::size_t>(width)) {
      const auto u = static_cast<char16_t>(read_le(o, at, 2));
      if (read_le(o, at, width) == 0) {
        break;
      }
      name.push_back(u);
    }
    out.push_back(name);
  }
  return out;
}

}  // namespace

// The reference library's example (level 0, 2-byte text): "N1" = "V1" and
// "Name2" = "Value-2" give one final container of 168 bytes, 32 + 60 + 76:
// texts of 12 and 28 bytes, no pad; +44..+47 written 0; read back.
TEST(WriterAttributes, Written) {
  const bytes file = written_with(level(0), {{u"N1", u"V1"}, {u"Name2", u"Value-2"}});
  const final_region f = final_of(file);
  ASSERT_EQ(f.walked.containers.size(), 1u);
  EXPECT_EQ(f.walked.containers[0].object_size, 168u);
  EXPECT_EQ(f.length, 168u);
  ASSERT_EQ(f.objects.size(), 2u);
  EXPECT_EQ(f.objects[0], attribute_object(u"N1", u"V1", 2));
  EXPECT_EQ(f.objects[1], attribute_object(u"Name2", u"Value-2", 2));
  EXPECT_EQ(f.objects[0].size(), 60u);
  EXPECT_EQ(f.objects[1].size(), 76u);
  EXPECT_EQ(read_le(f.objects[0], 40, 4), 12u);
  EXPECT_EQ(read_le(f.objects[1], 40, 4), 28u);
  EXPECT_EQ(read_le(f.objects[1], 44, 4), 0u);
  EXPECT_EQ(read_back(file), (pairs{{u"N1", u"V1"}, {u"Name2", u"Value-2"}}));
}

// One object per name, the last set winning: N = A, N = BB gives one
// object N = BB; N = A, M = x, N = BB, N = CCC gives M = x and N = CCC.
TEST(WriterAttributes, LastSetWins) {
  {
    const bytes file = written_with(level(0), {{u"N", u"A"}, {u"N", u"BB"}});
    const final_region f = final_of(file);
    ASSERT_EQ(f.objects.size(), 1u);
    EXPECT_EQ(f.objects[0], attribute_object(u"N", u"BB", 2));
    EXPECT_EQ(read_back(file), (pairs{{u"N", u"BB"}}));
  }
  {
    const bytes file = written_with(level(0), {{u"N", u"A"}, {u"M", u"x"}, {u"N", u"BB"}, {u"N", u"CCC"}});
    const final_region f = final_of(file);
    ASSERT_EQ(f.objects.size(), 2u);
    EXPECT_EQ(f.objects[0], attribute_object(u"M", u"x", 2));
    EXPECT_EQ(f.objects[1], attribute_object(u"N", u"CCC", 2));
    EXPECT_EQ(read_back(file), (pairs{{u"M", u"x"}, {u"N", u"CCC"}}));
  }
}

// The objects in ascending order of the names' UTF-16 code units, case
// sensitive, whatever the order of the sets: b, B, a, A, _, 1, ab, Ab give
// 1, A, Ab, B, _, a, ab, b. At width 4 a character above U+FFFF orders as
// its surrogate pair: U+1F600 before U+E000 (the order blfx's reader lists).
TEST(WriterAttributes, FileOrderByKey) {
  const pairs sets = {{u"b", u"1"}, {u"B", u"2"},  {u"a", u"3"},  {u"A", u"4"},
                      {u"_", u"5"}, {u"1", u"6"}, {u"ab", u"7"}, {u"Ab", u"8"}};
  const bytes file = written_with(level(0), sets);
  const final_region f = final_of(file);
  const std::vector<std::u16string> order = {u"1", u"A", u"Ab", u"B", u"_", u"a", u"ab", u"b"};
  EXPECT_EQ(object_names(f, 2), order);
  const auto back = read_back(file);
  ASSERT_EQ(back.size(), order.size());
  for (std::size_t i = 0; i < order.size(); ++i) {
    EXPECT_EQ(back[i].first, order[i]) << i;
  }
  for (const int width : {2, 4}) {
    SCOPED_TRACE(width);
    const bytes wide = written_with(level(0, width), {{u"", u"e"}, {u"\U0001F600", u"s"}, {u"Z", u"z"}});
    const final_region w = final_of(wide);
    ASSERT_EQ(w.objects.size(), 3u);
    // +48: the name's first unit.
    EXPECT_EQ(read_le(w.objects[0], 48, 2), 0x5Au);
    EXPECT_EQ(read_le(w.objects[1], 48, width), width == 4 ? 0x1F600u : 0xD83Du);
    EXPECT_EQ(read_le(w.objects[2], 48, 2), 0xE000u);
    EXPECT_EQ(read_back(wide), (pairs{{u"Z", u"z"}, {u"\U0001F600", u"s"}, {u"", u"e"}}));
  }
}

// An empty name or value is written: `NUL v NUL` (text 6 bytes), `n NUL
// NUL`, `NUL NUL` (text 4 bytes, osz 52); each read back.
TEST(WriterAttributes, EmptyNameOrValue) {
  const pairs cases = {{u"", u"v"}, {u"n", u""}, {u"", u""}};
  const std::uint32_t sizes[] = {54, 54, 52};
  for (std::size_t i = 0; i < cases.size(); ++i) {
    SCOPED_TRACE(i);
    const bytes file = written_with(level(0), {cases[i]});
    const final_region f = final_of(file);
    ASSERT_EQ(f.objects.size(), 1u);
    EXPECT_EQ(f.objects[0], attribute_object(cases[i].first, cases[i].second, 2));
    EXPECT_EQ(f.objects[0].size(), sizes[i]);
    EXPECT_EQ(read_back(file), (pairs{cases[i]}));
  }
}

// U+0000 in the name or the value would split the text: refused with
// errc::invalid_argument, nothing stored (the final region empty).
TEST(WriterAttributes, NulRefused) {
  const std::u16string_view with_nul(u"a\0b", 3);
  auto s = make_sink_writer(level(0));
  for (const auto& [n, v] : {std::pair{with_nul, std::u16string_view(u"v")}, std::pair{std::u16string_view(u"n"), with_nul}}) {
    const auto r = s->set_comment_attribute(n, v);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, errc::invalid_argument);
  }
  ASSERT_TRUE(s->close().has_value());
  const final_region f = final_of(s.bytes());
  EXPECT_TRUE(f.objects.empty());
  EXPECT_EQ(f.length, 32u);
}

// The text at the writer's width: at 2 the units as given, an unpaired
// surrogate copied as it is; at 4 a surrogate pair joined into one unit,
// an unpaired surrogate refused (errc::invalid_argument, nothing stored).
TEST(WriterAttributes, Conversion) {
  {
    const bytes file = written_with(level(0, 2), {{u"\xD800", u"x\xDFFF"}});
    const final_region f = final_of(file);
    ASSERT_EQ(f.objects.size(), 1u);
    EXPECT_EQ(f.objects[0], attribute_object(u"\xD800", u"x\xDFFF", 2));
  }
  {
    const bytes file = written_with(level(0, 4), {{u"\U0001F600", u"v\U0001F600w"}});
    const final_region f = final_of(file);
    ASSERT_EQ(f.objects.size(), 1u);
    // 4 units of name and terminator, value and terminator 4 more: 32 bytes.
    EXPECT_EQ(read_le(f.objects[0], 40, 4), 4u * 6u);
    EXPECT_EQ(read_le(f.objects[0], 48, 4), 0x1F600u);
    EXPECT_EQ(read_le(f.objects[0], 52, 4), 0u);
    EXPECT_EQ(read_le(f.objects[0], 56, 4), 0x76u);  // v
    EXPECT_EQ(read_le(f.objects[0], 60, 4), 0x1F600u);
    EXPECT_EQ(read_le(f.objects[0], 64, 4), 0x77u);  // w
    EXPECT_EQ(read_back(file), (pairs{{u"\U0001F600", u"v\U0001F600w"}}));
  }
  {
    auto s = make_sink_writer(level(0, 4));
    for (const auto& [n, v] : {std::pair{std::u16string_view(u"\xD800"), std::u16string_view(u"v")},
                               std::pair{std::u16string_view(u"n"), std::u16string_view(u"\xDFFF\xD800")}}) {
      const auto r = s->set_comment_attribute(n, v);
      ASSERT_FALSE(r.has_value());
      EXPECT_EQ(r.error().code, errc::invalid_argument);
    }
    ASSERT_TRUE(s->close().has_value());
    EXPECT_TRUE(final_of(s.bytes()).objects.empty());
  }
}

// A writer whose version field is below 4010600 writes no closing tail, so
// a set is refused (errc::invalid_argument) rather than lost.
TEST(WriterAttributes, RefusedBelowVersion4010600) {
  writer_options o = level(0);
  o.version_field = 4010599;
  auto s = make_sink_writer(o);
  const auto r = s->set_comment_attribute(u"N", u"V");
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_argument);
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(read_le(s.bytes(), 0x48, 8), 0u);
  o.version_field = 4010600;
  EXPECT_EQ(read_back(written_with(o, {{u"N", u"V"}})), (pairs{{u"N", u"V"}}));
}

// The refusals come in the order version field, U+0000, invalid unit,
// bound: a set failing several names the first.
TEST(WriterAttributes, RefusalOrder) {
  const std::u16string nul(u"N\0", 2);
  const std::u16string unpaired(1, static_cast<char16_t>(0xD800));
  {
    writer_options o = level(0);
    o.version_field = 4010599;
    o.wide_char_width = 4;
    auto s = make_sink_writer(o);
    const auto r = s->set_comment_attribute(nul, unpaired);
    ASSERT_FALSE(r.has_value());
    EXPECT_TRUE((r.error().message.find("version field") != std::string::npos)) << r.error().message;
  }
  writer_options o = level(0);
  o.wide_char_width = 4;
  auto s = make_sink_writer(o);
  const auto first = s->set_comment_attribute(nul, unpaired);
  ASSERT_FALSE(first.has_value());
  EXPECT_TRUE((first.error().message.find("U+0000") != std::string::npos)) << first.error().message;
  // An unpaired surrogate in a value longer than the cap in units.
  std::u16string past(std::size_t{16777217}, u'v');
  past[5] = static_cast<char16_t>(0xDC00);
  const auto second = s->set_comment_attribute(u"N", past);
  ASSERT_FALSE(second.has_value());
  EXPECT_TRUE((second.error().message.find("unpaired surrogate") != std::string::npos)) << second.error().message;
  past[5] = u'v';
  const auto third = s->set_comment_attribute(u"N", past);
  ASSERT_FALSE(third.has_value());
  EXPECT_TRUE((third.error().message.find("payload cap") != std::string::npos)) << third.error().message;
  ASSERT_TRUE(s->close().has_value());
  EXPECT_TRUE(read_back(s.bytes()).empty());
}

namespace {

// One attribute named "a" whose value is `n` units at width 2 costs, as
// blfx's default reader counts it: osz = 48 + (1 + n + 2) x 2 = 54 + 2n, plus
// 128 + 128 for its copies, plus osz - 48 of text: 316 + 4n. At
// n = 4194225 that is 16777216, the default payload cap, exactly.
constexpr std::size_t at_bound = 4194225;

std::u16string value_of(std::size_t n, char16_t c) { return std::u16string(n, c); }

}  // namespace

// The attribute bound: a set whose attributes reach the default reader's
// payload cap exactly is kept and read back with the claim valid; one unit
// more, or any further set, is refused (errc::invalid_argument), the earlier
// set still written.
TEST(WriterAttributes, CheckSevenBound) {
  const std::u16string big = value_of(at_bound, u'x');
  {
    auto s = make_sink_writer(level(0));
    ASSERT_TRUE(s->set_comment_attribute(u"a", big).has_value());
    const auto more = s->set_comment_attribute(u"b", u"");
    ASSERT_FALSE(more.has_value());
    EXPECT_EQ(more.error().code, errc::invalid_argument);
    ASSERT_TRUE(s->close().has_value());
    const auto back = read_back(s.bytes());
    ASSERT_EQ(back.size(), 1u);
    EXPECT_EQ(back[0].first, u"a");
    EXPECT_EQ(back[0].second.size(), at_bound);
  }
  {
    auto s = make_sink_writer(level(0));
    const auto r = s->set_comment_attribute(u"a", value_of(at_bound + 1, u'x'));
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, errc::invalid_argument);
    ASSERT_TRUE(s->set_comment_attribute(u"b", u"").has_value());
    ASSERT_TRUE(s->close().has_value());
    EXPECT_EQ(read_back(s.bytes()), (pairs{{u"b", u""}}));
  }
}

// A set of a stored name is measured without the object it replaces: at
// the bound, a new value of the same length is accepted; one unit longer is
// refused and the stored value kept.
TEST(WriterAttributes, ReplaceAtBound) {
  auto s = make_sink_writer(level(0));
  ASSERT_TRUE(s->set_comment_attribute(u"a", value_of(at_bound, u'x')).has_value());
  const auto same = s->set_comment_attribute(u"a", value_of(at_bound, u'y'));
  ASSERT_TRUE(same.has_value()) << same.error().message;
  const auto longer = s->set_comment_attribute(u"a", value_of(at_bound + 1, u'z'));
  ASSERT_FALSE(longer.has_value());
  EXPECT_EQ(longer.error().code, errc::invalid_argument);
  ASSERT_TRUE(s->close().has_value());
  const auto back = read_back(s.bytes());
  ASSERT_EQ(back.size(), 1u);
  EXPECT_EQ(back[0].second, value_of(at_bound, u'y'));
}

// The final region cut at 131072 payload bytes, as the reference library
// cuts it (level 0): a one-character name with a value of 70,000
// characters is one object of 48 + (1 + 1 + 70000 + 1) x 2 = 140054 bytes,
// 140056 with its pad: containers of 131072 and 8984 bytes, 0x54 = 131104
// + 9016 = 140120; the value read back whole. 10,000 attributes a00000 to
// a09999 with two-character values (objects of 68 bytes, 680,000 in all):
// six containers, five of 131072 and one of 24640.
TEST(WriterAttributes, FinalRegionOfSeveralContainers) {
  {
    std::u16string value;
    for (std::size_t i = 0; i < 70000; ++i) {
      value.push_back(static_cast<char16_t>(u'a' + i % 26));
    }
    const bytes file = written_with(level(0), {{u"x", value}});
    const final_region f = final_of(file);
    ASSERT_EQ(f.walked.containers.size(), 2u);
    EXPECT_EQ(f.walked.containers[0].declared_length, 131072u);
    EXPECT_EQ(f.walked.containers[1].declared_length, 8984u);
    EXPECT_EQ(f.length, 140120u);
    ASSERT_EQ(f.objects.size(), 1u);
    EXPECT_EQ(f.objects[0].size(), 140054u);
    EXPECT_EQ(read_back(file), (pairs{{u"x", value}}));
  }
  {
    pairs sets;
    for (int i = 0; i < 10000; ++i) {
      std::u16string name = u"a0";
      const std::string digits = std::to_string(10000 + i).substr(1);
      for (const char c : digits) {
        name.push_back(static_cast<char16_t>(c));
      }
      sets.emplace_back(name, u"vv");
    }
    const bytes file = written_with(level(0), sets);
    const final_region f = final_of(file);
    ASSERT_EQ(f.walked.containers.size(), 6u);
    for (std::size_t i = 0; i < 5; ++i) {
      EXPECT_EQ(f.walked.containers[i].declared_length, 131072u) << i;
    }
    EXPECT_EQ(f.walked.containers[5].declared_length, 24640u);
    EXPECT_EQ(f.objects.size(), 10000u);
    const auto back = read_back(file);
    ASSERT_EQ(back.size(), 10000u);
    EXPECT_EQ(back.front().first, u"a00000");
    EXPECT_EQ(back.back().first, u"a09999");
  }
  // A payload of exactly 131072 bytes (osz 54 + 2 x 65509, no pad): one
  // container, no empty one after it. A payload is a sum of objects with
  // their pads, a multiple of 4: the next one, 131076 bytes (osz 54 + 2 x
  // 65511), is two containers, 131072 and 4 bytes.
  for (const std::size_t n : {std::size_t{65509}, std::size_t{65511}}) {
    SCOPED_TRACE(n);
    const std::u16string value(n, u'v');
    const bytes file = written_with(level(0), {{u"x", value}});
    const final_region f = final_of(file);
    const bool exact = n == 65509;
    ASSERT_EQ(f.walked.containers.size(), exact ? 1u : 2u);
    EXPECT_EQ(f.walked.containers[0].declared_length, 131072u);
    if (!exact) {
      EXPECT_EQ(f.walked.containers[1].declared_length, 4u);
    }
    EXPECT_EQ(f.length, exact ? 131104u : 131140u);
    EXPECT_EQ(read_le(file, 0x10, 8), file.size());
    ASSERT_EQ(f.objects.size(), 1u);
    EXPECT_EQ(read_back(file), (pairs{{u"x", value}}));
  }
}

// A set takes effect at close() whenever it is made: before any object,
// after objects, after a flush, and with no object at all.
TEST(WriterAttributes, AnyTime) {
  const auto object = make_object(86, 56, 1);
  for (int when = 0; when < 4; ++when) {
    SCOPED_TRACE(when);
    auto s = make_sink_writer(level(0));
    if (when == 0) {
      ASSERT_TRUE(s->set_comment_attribute(u"N", u"V").has_value());
    }
    if (when != 3) {
      ASSERT_TRUE(write_bytes(*s, object).has_value());
    }
    if (when == 1) {
      ASSERT_TRUE(s->set_comment_attribute(u"N", u"V").has_value());
    }
    if (when == 2) {
      ASSERT_TRUE(s->flush(flush_mode::container).has_value());
    }
    if (when >= 2) {
      ASSERT_TRUE(s->set_comment_attribute(u"N", u"V").has_value());
    }
    ASSERT_TRUE(s->close().has_value());
    EXPECT_EQ(read_back(s.bytes()), (pairs{{u"N", u"V"}}));
    EXPECT_EQ(read_le(s.bytes(), 0x20, 4), when == 3 ? 0u : 1u);
  }
}

// Attributes are not objects of the file: 0x20, 0x38, 0x5C and the tail
// region (its objects' flags and timestamps) are those of the same file
// without them; 0x18 counts their container's payload (level 0: 0x18 =
// 0x10, the file's length); at level 6 too.
TEST(WriterAttributes, HeaderUnchanged) {
  for (const int l : {0, 6}) {
    SCOPED_TRACE(l);
    const auto run = [l](bool with) {
      writer_options o = level(l);
      o.measurement_start = blfx::system_time{2021, 3, 2, 9, 13, 14, 15, 678};
      auto s = make_sink_writer(o);
      if (with) {
        EXPECT_TRUE(s->set_comment_attribute(u"N1", u"V1").has_value());
      }
      for (std::uint32_t i = 1; i <= 3; ++i) {
        EXPECT_TRUE(write_bytes(*s, blfx::test::timed_object(86, 56, 2, 1000 * i, i)).has_value());
      }
      if (with) {
        EXPECT_TRUE(s->set_comment_attribute(u"Name2", u"Value-2").has_value());
      }
      EXPECT_TRUE(s->close().has_value());
      return s.bytes();
    };
    const bytes plain = run(false);
    const bytes with = run(true);
    EXPECT_EQ(read_le(with, 0x20, 4), 3u);
    EXPECT_EQ(read_le(with, 0x20, 4), read_le(plain, 0x20, 4));
    for (std::uint64_t at = 0x38; at < 0x48; at += 8) {
      EXPECT_EQ(read_le(with, at, 8), read_le(plain, at, 8)) << at;
    }
    EXPECT_EQ(read_le(with, 0x5C, 4), read_le(plain, 0x5C, 4));
    EXPECT_EQ(closed_parts(with).tail, closed_parts(plain).tail);
    EXPECT_EQ(read_le(with, 0x50, 4), read_le(plain, 0x50, 4));
    // The final region's payload: 136 bytes instead of none.
    EXPECT_EQ(read_le(with, 0x18, 8), read_le(plain, 0x18, 8) + 136);
    if (l == 0) {
      EXPECT_EQ(read_le(with, 0x18, 8), with.size());
      EXPECT_EQ(read_le(with, 0x10, 8), with.size());
    }
    EXPECT_EQ(read_back(with), (pairs{{u"N1", u"V1"}, {u"Name2", u"Value-2"}}));
  }
}

namespace {

// A sink that sets an attribute from inside its first write after `arm`.
class setting_sink : public blfx::test::failing_sink {
public:
  using failing_sink::failing_sink;
  blfx::writer* w = nullptr;
  std::optional<blfx::result<void>> seen;
  blfx::result<void> write(std::span<const std::byte> d) override {
    if (w != nullptr && !seen) {
      seen = w->set_comment_attribute(u"inside", u"x");
    }
    return failing_sink::write(d);
  }
};

}  // namespace

// The writer's state, as for set_measurement_start(start): from a sink
// callback inside an object write and inside close() errc::invalid_state
// (busy), nothing stored; after close()
// errc::invalid_state; on a moved-from writer errc::invalid_state.
TEST(WriterAttributes, BusyAndState) {
  // A set from a sink write inside an object write (the third object of
  // 60,000 bytes ends the first container): errc::invalid_state, nothing
  // stored.
  {
    auto inner_state = std::make_shared<blfx::test::sink_state>();
    auto inner_owned = std::make_unique<setting_sink>(inner_state);
    setting_sink* inner = inner_owned.get();
    auto u = blfx::test::make_sink_writer_over(inner_state, std::move(inner_owned), level(0));
    const auto big = make_object(86, 60000, 1);
    ASSERT_TRUE(write_bytes(*u, big).has_value());
    ASSERT_TRUE(write_bytes(*u, big).has_value());
    inner->w = &*u;
    ASSERT_TRUE(write_bytes(*u, big).has_value());
    ASSERT_TRUE(inner->seen.has_value());
    ASSERT_FALSE(inner->seen->has_value());
    EXPECT_EQ(inner->seen->error().code, errc::invalid_state);
    inner->w = nullptr;
    ASSERT_TRUE(u->close().has_value());
    EXPECT_TRUE(read_back(u.bytes()).empty());
  }

  auto state = std::make_shared<blfx::test::sink_state>();
  auto owned = std::make_unique<setting_sink>(state);
  setting_sink* sink = owned.get();
  auto s = blfx::test::make_sink_writer_over(state, std::move(owned), level(0));
  sink->w = &*s;
  ASSERT_TRUE(s->close().has_value());
  ASSERT_TRUE(sink->seen.has_value());
  ASSERT_FALSE(sink->seen->has_value());
  EXPECT_EQ(sink->seen->error().code, errc::invalid_state);
  EXPECT_TRUE(final_of(s.bytes()).objects.empty());
  const auto closed = s->set_comment_attribute(u"N", u"V");
  ASSERT_FALSE(closed.has_value());
  EXPECT_EQ(closed.error().code, errc::invalid_state);

  auto t = make_sink_writer(level(0));
  blfx::writer moved = std::move(*t);
  const auto from = t->set_comment_attribute(u"N", u"V");
  ASSERT_FALSE(from.has_value());
  EXPECT_EQ(from.error().code, errc::invalid_state);
  ASSERT_TRUE(moved.set_comment_attribute(u"N", u"V").has_value());
  ASSERT_TRUE(moved.close().has_value());
  EXPECT_EQ(read_back(t.bytes()), (pairs{{u"N", u"V"}}));
}
