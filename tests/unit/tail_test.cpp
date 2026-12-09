// The closing tail through the public API: a valid tail is hidden from
// next() and kept in tail(), with its comment attributes sorted by name; a
// tail whose final container alone was removed is still valid; the option
// that returns the tail's objects; type-115 objects in the data region
// (docs/format-notes.md §14, §15); tail and final regions of several
// containers. Files come from the hand assembler
// (tests/support/tail_file.hpp); every expected value is written here.
#include "blf_builder.hpp"
#include "failing_sink.hpp"
#include "tail_file.hpp"

#include <blfx/file_info.hpp>
#include <blfx/object.hpp>
#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <algorithm>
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

using blfx::reader;
using blfx::reader_options;
using blfx::tail_status;
using blfx::test::tail_file;
using blfx::test::tail_file_options;

reader open(const std::vector<std::byte>& file, reader_options o = {}) {
  auto r = reader::open(blfx::make_memory_source(file), o);
  EXPECT_TRUE(r.has_value());
  return std::move(r).value();
}

std::vector<std::byte> bytes_of(std::span<const std::byte> s) { return {s.begin(), s.end()}; }

// Every object next() returns, until the end; an error fails the test.
std::vector<std::vector<std::byte>> read_all(reader& r) {
  std::vector<std::vector<std::byte>> out;
  for (;;) {
    auto v = r.next();
    EXPECT_TRUE(v.has_value());
    if (!v.has_value() || !v.value().has_value()) {
      return out;
    }
    out.push_back(bytes_of(v.value()->bytes()));
  }
}

std::vector<std::vector<std::byte>> tail_objects(reader& r) {
  std::vector<std::vector<std::byte>> out;
  for (const blfx::object& o : r.tail().objects()) {
    out.push_back(bytes_of(o.view().bytes()));
  }
  return out;
}

std::vector<std::byte> truncated(const std::vector<std::byte>& file, std::size_t size) {
  return {file.begin(), file.begin() + static_cast<std::ptrdiff_t>(size)};
}

}  // namespace

// The standard closed file (788 bytes, tail at 488): next() returns the
// five data objects only; tail() holds the two type-115 objects and the two
// attributes, which the file holds as "N1" = "X1", then "AB" = "C" (UTF-16),
// listed by name: "AB" first ('A' 0x41 before 'N' 0x4E).
TEST(Tail, ValidCompleteHidesTailObjects) {
  const tail_file f;
  ASSERT_EQ(f.bytes().size(), 788u);
  reader r = open(f.bytes());
  EXPECT_EQ(r.info().tail, tail_status::valid);
  EXPECT_EQ(r.info().tail_check_offset, 488u);
  EXPECT_EQ(r.info().tail_offset, 488u);
  EXPECT_EQ(r.info().tail_length, 148u);
  EXPECT_EQ(r.info().final_length, 152u);
  EXPECT_EQ(read_all(r), f.data);
  EXPECT_EQ(r.info().objects_read, 5u);
  EXPECT_EQ(tail_objects(r), f.tail);
  ASSERT_EQ(r.tail().objects().size(), 2u);
  EXPECT_EQ(r.tail().objects()[0].view().type(), 115u);
  EXPECT_EQ(r.tail().objects()[1].view().header().object_version, 1u);
  EXPECT_FALSE(r.tail().index_decoded());
  const auto attrs = r.tail().comment_attributes();
  ASSERT_EQ(attrs.size(), 2u);
  EXPECT_FALSE(attrs[1].malformed);
  EXPECT_EQ(attrs[1].width, 2);
  EXPECT_EQ(attrs[1].name_utf8(), "N1");
  EXPECT_EQ(attrs[1].value_utf8(), "X1");
  EXPECT_EQ(attrs[1].name_utf16(), u"N1");
  EXPECT_EQ(attrs[1].value_utf32(), U"X1");
  EXPECT_EQ(attrs[1].name, (std::vector<std::byte>{std::byte{'N'}, std::byte{0}, std::byte{'1'}, std::byte{0}}));
  EXPECT_EQ(attrs[0].name_utf8(), "AB");
  EXPECT_EQ(attrs[0].value_utf8(), "C");
  EXPECT_EQ(attrs[0].value, (std::vector<std::byte>{std::byte{'C'}, std::byte{0}}));
}

// The final container alone removed (the file ends at 636 = 0x48 + 0x50,
// 0x54 still 152): the tail is valid, its objects still hidden, and there
// are no attributes.
TEST(Tail, FinalContainerMissing) {
  const tail_file f;
  reader r = open(truncated(f.bytes(), 636));
  EXPECT_EQ(r.info().tail, tail_status::final_container_missing);
  EXPECT_EQ(r.info().tail_check_offset, 488u);
  EXPECT_EQ(read_all(r), f.data);
  EXPECT_EQ(tail_objects(r), f.tail);
  EXPECT_TRUE(r.tail().comment_attributes().empty());
}

// A file without a final container (0x54 = 0, ending at 0x48 + 0x50): the
// complete case, valid, no attributes.
TEST(Tail, NoFinalContainerValid) {
  tail_file_options o;
  o.with_final = false;
  const tail_file f(o);
  ASSERT_EQ(f.bytes().size(), 636u);
  reader r = open(f.bytes());
  EXPECT_EQ(r.info().tail, tail_status::valid);
  EXPECT_EQ(r.info().final_length, 0u);
  EXPECT_EQ(read_all(r), f.data);
  EXPECT_EQ(tail_objects(r), f.tail);
  EXPECT_TRUE(r.tail().comment_attributes().empty());
}

// return_tail_objects: next() returns the data, then the tail's and the
// final container's objects; tail() still holds them.
TEST(Tail, ReturnTailObjectsOption) {
  const tail_file f;
  reader_options o;
  o.return_tail_objects = true;
  reader r = open(f.bytes(), o);
  EXPECT_EQ(r.info().tail, tail_status::valid);
  auto expected = f.data;
  expected.insert(expected.end(), f.tail.begin(), f.tail.end());
  expected.insert(expected.end(), f.attributes.begin(), f.attributes.end());
  EXPECT_EQ(read_all(r), expected);
  // objects_read leaves out the tail and final containers' objects.
  EXPECT_EQ(r.info().objects_read, 5u);
  EXPECT_EQ(tail_objects(r), f.tail);
  EXPECT_EQ(r.tail().comment_attributes().size(), 2u);
  // skip() counts the same way.
  ASSERT_TRUE(r.rewind().has_value());
  for (std::size_t i = 0; i < expected.size(); ++i) {
    auto k = r.skip();
    ASSERT_TRUE(k.has_value());
    EXPECT_TRUE(k.value());
  }
  auto end = r.skip();
  ASSERT_TRUE(end.has_value());
  EXPECT_FALSE(end.value());
  EXPECT_EQ(r.info().objects_read, 10u);
}

// rewind() goes back to the first object of the same data region: the tail
// stays hidden.
TEST(Tail, RewindKeepsTailHidden) {
  const tail_file f;
  reader r = open(f.bytes());
  EXPECT_EQ(read_all(r), f.data);
  ASSERT_TRUE(r.rewind().has_value());
  EXPECT_EQ(read_all(r), f.data);
  EXPECT_EQ(r.info().objects_read, 10u);
}

// A type-115 object a caller wrote among the data is data: returned by
// next(), not taken into tail().
TEST(Tail, CallerWrittenType115InDataRegionReturned) {
  tail_file_options o;
  o.extra_data_object = blfx::test::make_object(115, 60, 9);
  const tail_file f(o);
  reader r = open(f.bytes());
  EXPECT_EQ(r.info().tail, tail_status::valid);
  const auto got = read_all(r);
  ASSERT_EQ(got.size(), 6u);
  EXPECT_EQ(got.back(), o.extra_data_object);
  EXPECT_EQ(tail_objects(r), f.tail);
}

// tail() and info() between next() and a read of the view's bytes leave the
// view valid (a stale view aborts in builds that check views).
TEST(Tail, TailDoesNotInvalidateViews) {
  const tail_file f;
  reader r = open(f.bytes());
  auto v = r.next();
  ASSERT_TRUE(v.has_value() && v.value().has_value());
  const blfx::object_view view = *v.value();
  EXPECT_EQ(r.tail().objects().size(), 2u);
  EXPECT_EQ(r.info().tail, tail_status::valid);
  EXPECT_EQ(r.tail().comment_attributes().size(), 2u);
  EXPECT_EQ(bytes_of(view.bytes()), f.data[0]);
  EXPECT_EQ(view.type(), 86u);
}

// Attributes from the Linux library: 4-byte units ("N2" = "X2", text 24
// bytes).
TEST(Tail, Utf32AttributeRead) {
  const auto attr = blfx::test::attribute_object(blfx::test::utf32_bytes(std::u32string_view(U"N2\0X2\0", 6)));
  ASSERT_EQ(attr.size(), 72u);
  tail_file_options o;
  o.final_payload = attr;  // osz 72: no pad
  const tail_file f(o);
  reader r = open(f.bytes());
  EXPECT_EQ(r.info().tail, tail_status::valid);
  const auto attrs = r.tail().comment_attributes();
  ASSERT_EQ(attrs.size(), 1u);
  EXPECT_FALSE(attrs[0].malformed);
  EXPECT_EQ(attrs[0].width, 4);
  EXPECT_EQ(attrs[0].name_utf8(), "N2");
  EXPECT_EQ(attrs[0].value_utf16(), u"X2");
  EXPECT_EQ(attrs[0].name.size(), 8u);
}

// A character outside the BMP in a UTF-16 attribute (a surrogate pair) and
// an empty value: "\U0001F600" = "".
TEST(Tail, Utf16PairAndEmptyValue) {
  const auto text = blfx::test::utf16_bytes(std::u16string_view(u"\xD83D\xDE00\0\0", 4));
  tail_file_options o;
  o.final_payload = blfx::test::attribute_object(text);  // osz 56: no pad
  const tail_file f(o);
  reader r = open(f.bytes());
  const auto attrs = r.tail().comment_attributes();
  ASSERT_EQ(attrs.size(), 1u);
  EXPECT_FALSE(attrs[0].malformed);
  EXPECT_EQ(attrs[0].width, 2);
  EXPECT_EQ(attrs[0].name_utf32(), U"\U0001F600");
  EXPECT_EQ(attrs[0].name_utf8(), "\xF0\x9F\x98\x80");
  EXPECT_TRUE(attrs[0].value.empty());
  EXPECT_EQ(attrs[0].value_utf8(), "");
}

// A header longer than 144 bytes followed at once by a valid tail: an empty
// data region, the tail still read.
TEST(Tail, EmptyDataRegionAfterLongHeader) {
  blfx::test::blf_builder b(160);
  const auto t = blfx::test::make_object(115, 56, 7);
  b.add_tail_container(t);
  b.set_tail_pointers();
  ASSERT_EQ(b.size(), 160u + 32u + 56u);
  auto r = reader::open(blfx::make_memory_source(b.bytes()));
  ASSERT_TRUE(r.has_value());
  EXPECT_EQ(r.value().info().tail, tail_status::valid);
  EXPECT_EQ(r.value().info().tail_check_offset, 160u);
  auto n = r.value().next();
  ASSERT_TRUE(n.has_value());
  EXPECT_FALSE(n.value().has_value());
  ASSERT_EQ(r.value().tail().objects().size(), 1u);
  EXPECT_EQ(bytes_of(r.value().tail().objects()[0].view().bytes()), t);
}

// A moved-from reader has an empty tail.
TEST(Tail, MovedFromReaderEmptyTail) {
  const tail_file f;
  reader r = open(f.bytes());
  reader s = std::move(r);
  EXPECT_TRUE(r.tail().objects().empty());  // NOLINT(bugprone-use-after-move): the moved-from state is tested
  EXPECT_TRUE(r.tail().comment_attributes().empty());
  EXPECT_EQ(s.tail().objects().size(), 2u);
}

// An empty tail container (no object at all, osz 32) is a sequence of whole
// type-115 objects too: valid, nothing in tail().
TEST(Tail, EmptyTailContainerValid) {
  // emplace() builds the empty payload in place: assigning a temporary
  // vector to the disengaged optional trips gcc 13's -O3
  // -Wmaybe-uninitialized on the optional's unused storage.
  tail_file_options o;
  o.tail_payload.emplace();
  const tail_file f(o);
  reader r = open(f.bytes());
  EXPECT_EQ(r.info().tail, tail_status::valid);
  EXPECT_EQ(r.info().tail_length, 32u);
  EXPECT_EQ(read_all(r), f.data);
  EXPECT_TRUE(r.tail().objects().empty());
  EXPECT_EQ(r.tail().comment_attributes().size(), 2u);
}

// The copies tail() holds carry the anomalies the reader sets, as the same
// objects read by next() do: a stored tail container whose declared length
// is 4 more than its stored bytes (container_length_mismatch on both), and
// two zero bytes between its type-115 objects, which have no inner pad
// (padding_anomaly on the first, format-notes §7).
TEST(Tail, TailCopiesKeepReaderFlags) {
  const tail_file plain;
  std::vector<std::byte> payload;
  blfx::test::append(payload, plain.tail[0], 2);
  blfx::test::append(payload, plain.tail[1]);
  tail_file_options o;
  o.tail_payload = payload;
  o.tail_container.declared_length = static_cast<std::uint32_t>(payload.size() + 4);
  const tail_file f(o);
  reader r = open(f.bytes());
  ASSERT_EQ(r.info().tail, tail_status::valid);
  const auto kept = r.tail().objects();
  ASSERT_EQ(kept.size(), 2u);
  using blfx::object_flags;
  EXPECT_EQ(kept[0].view().anomalies(), object_flags::padding_anomaly | object_flags::container_length_mismatch);
  EXPECT_EQ(kept[1].view().anomalies(), object_flags::container_length_mismatch);
  EXPECT_EQ(bytes_of(kept[0].view().bytes()), f.tail[0]);
  EXPECT_EQ(bytes_of(kept[1].view().bytes()), f.tail[1]);

  reader_options ro;
  ro.return_tail_objects = true;
  reader all = open(f.bytes(), ro);
  for (std::size_t i = 0; i < f.data.size(); ++i) {
    ASSERT_TRUE(all.skip().has_value());
  }
  for (std::size_t i = 0; i < 2; ++i) {
    auto v = all.next();
    ASSERT_TRUE(v.has_value() && v.value().has_value());
    EXPECT_EQ(v.value()->anomalies(), kept[i].view().anomalies()) << i;
  }
}

namespace {

// A memory source whose reads fail with errc::truncated (as a source may
// report a file cut under it) from `fail_from` on.
class failing_source final : public blfx::byte_source {
public:
  failing_source(std::vector<std::byte> bytes, std::uint64_t fail_from)
      : bytes_(std::move(bytes)), fail_from_(fail_from) {}
  std::uint64_t size() const noexcept override { return bytes_.size(); }
  blfx::result<void> read_at(std::uint64_t offset, std::span<std::byte> out) override {
    if (offset + out.size() > fail_from_) {
      return blfx::test::failed(blfx::error{blfx::errc::truncated, offset, 0, 0, false, "the source was cut"});
    }
    std::copy_n(bytes_.begin() + static_cast<std::ptrdiff_t>(offset), out.size(), out.begin());
    return {};
  }

private:
  std::vector<std::byte> bytes_;
  std::uint64_t fail_from_;
};

}  // namespace

// Any error the source reports while the tail is checked fails open() with
// that error, whichever container it was reading: the tail container's
// payload (from 488 + 16), the final container's (from 636 + 16).
TEST(Tail, SourceErrorWhileCheckingTailFailsOpen) {
  const tail_file f;
  for (const std::uint64_t from : {std::uint64_t{488 + 16}, std::uint64_t{636 + 16}}) {
    auto r = reader::open(std::make_unique<failing_source>(f.bytes(), from));
    ASSERT_FALSE(r.has_value()) << from << " " << static_cast<int>(r.value().info().tail);
    EXPECT_EQ(r.error().code, blfx::errc::truncated) << from;
    EXPECT_EQ(r.error().message, "the source was cut") << from;
  }
}

// return_tail_objects returns every object of the final region, in file
// order, duplicates included, while tail() lists the attributes sorted, one
// per name. The final region holds "N" = "x", "M" = "m", "N" = "A" (UTF-16,
// each object 48 + 8 = 56 bytes, no pad): next() gives the data, the two
// tail objects, then those three objects as they are; tail() lists "M" =
// "m" and "N" = "A" (the later "N").
TEST(Tail, ReturnTailObjectsUnmerged) {
  const auto nx = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string_view(u"N\0x\0", 4)));
  const auto mm = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string_view(u"M\0m\0", 4)));
  const auto na = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string_view(u"N\0A\0", 4)));
  ASSERT_EQ(nx.size(), 56u);
  std::vector<std::byte> payload;
  for (const auto* a : {&nx, &mm, &na}) {
    payload.insert(payload.end(), a->begin(), a->end());
  }
  tail_file_options to;
  to.final_payload = payload;
  const tail_file f(to);
  reader_options o;
  o.return_tail_objects = true;
  reader r = open(f.bytes(), o);
  EXPECT_EQ(r.info().tail, tail_status::valid);
  auto expected = f.data;
  expected.insert(expected.end(), f.tail.begin(), f.tail.end());
  expected.insert(expected.end(), {nx, mm, na});
  EXPECT_EQ(read_all(r), expected);
  const auto attrs = r.tail().comment_attributes();
  ASSERT_EQ(attrs.size(), 2u);
  EXPECT_EQ(attrs[0].name_utf16(), u"M");
  EXPECT_EQ(attrs[0].value_utf16(), u"m");
  EXPECT_EQ(attrs[1].name_utf16(), u"N");
  EXPECT_EQ(attrs[1].value_utf16(), u"A");
}

namespace {

using blfx::test::region_options;

std::vector<std::vector<std::byte>> attribute_list(reader& r) {
  std::vector<std::vector<std::byte>> out;
  for (const blfx::comment_attribute& a : r.tail().comment_attributes()) {
    std::vector<std::byte> v = a.name;
    v.push_back(std::byte{'='});
    v.insert(v.end(), a.value.begin(), a.value.end());
    out.push_back(std::move(v));
  }
  return out;
}

std::vector<std::vector<std::byte>> standard_attribute_list() {
  const tail_file plain;
  reader r = open(plain.bytes());
  return attribute_list(r);
}

}  // namespace

// The reference library cuts the tail and final regions into containers of
// 131072 payload bytes each (docs/format-notes.md §15), so either region
// may be several containers, objects crossing the cuts. The standard
// file's tail region in three containers (payload 116 = 30 + 50 + 36: the
// first type-115 object, 56 bytes, crosses the cut at 30, the second, from
// 56, the cut at 80) and its final region in six (payload 120 = 10 + 20 +
// 15 + 25 + 30 + 20, both attributes crossing cuts), every container stored
// or every one zlib: valid, the data read to 0x48, both tail objects and
// both attributes kept, 0x50 and 0x54 the regions' lengths with their pads.
TEST(Tail, MultiContainerRegionsValid) {
  const auto want_attrs = standard_attribute_list();
  ASSERT_EQ(want_attrs.size(), 2u);
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    tail_file_options o;
    o.tail_region = region_options{{30, 50}, level, {}, std::nullopt, 0};
    o.final_region = region_options{{10, 20, 15, 25, 30}, level, {}, std::nullopt, 0};
    const tail_file f(o);
    const std::uint64_t tail_length = blfx::test::read_le(f.bytes(), 0x50, 4);
    const std::uint64_t final_length = blfx::test::read_le(f.bytes(), 0x54, 4);
    if (level == 0) {
      // 3 containers of 30, 50, 36 payload bytes (osz 62 + 2 pad, 82 + 2,
      // 68) and 6 of 10, 20, 15, 25, 30, 20 (osz 42 + 2, 52, 47 + 3, 57 + 1,
      // 62 + 2, 52).
      EXPECT_EQ(tail_length, 64u + 84u + 68u);
      EXPECT_EQ(final_length, 44u + 52u + 50u + 58u + 64u + 52u);
    }
    EXPECT_EQ(488 + tail_length + final_length, f.bytes().size());
    reader r = open(f.bytes());
    EXPECT_EQ(r.info().tail, tail_status::valid);
    EXPECT_EQ(r.info().tail_check_offset, 488u);
    EXPECT_EQ(r.info().tail_offset, 488u);
    EXPECT_EQ(r.info().tail_length, tail_length);
    EXPECT_EQ(r.info().final_length, final_length);
    EXPECT_EQ(read_all(r), f.data);
    EXPECT_EQ(tail_objects(r), f.tail);
    EXPECT_EQ(attribute_list(r), want_attrs);

    // return_tail_objects: the tail's objects, then the final region's,
    // after the data.
    reader_options ro;
    ro.return_tail_objects = true;
    reader all = open(f.bytes(), ro);
    auto every = f.data;
    every.insert(every.end(), f.tail.begin(), f.tail.end());
    every.insert(every.end(), f.attributes.begin(), f.attributes.end());
    EXPECT_EQ(read_all(all), every);
  }
}

// An empty container inside a region is a container (osz 32 stored, a zlib
// stream of no bytes at level 6): the tail region [first object][empty]
// [second object] and the final region [empty][first attribute][second
// attribute and its pad] are valid.
TEST(Tail, EmptyContainerInRegion) {
  const auto want_attrs = standard_attribute_list();
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    tail_file_options o;
    o.tail_region = region_options{{56, 0}, level, {}, std::nullopt, 0};
    o.final_region = region_options{{0, 60}, level, {}, std::nullopt, 0};
    const tail_file f(o);
    reader r = open(f.bytes());
    EXPECT_EQ(r.info().tail, tail_status::valid);
    EXPECT_EQ(read_all(r), f.data);
    EXPECT_EQ(tail_objects(r), f.tail);
    EXPECT_EQ(attribute_list(r), want_attrs);
  }
}

// The claim falls (docs/format-notes.md §15) when a data object cut by 0x48
// comes back whole from the payload after it, judged over that payload as
// a read of the whole file gives it: here read across the tail region's
// containers. The last data container ends with the first 4 bytes of
// object D, its signature "LOBJ", so D's header size, version, size and
// type fields are the first 12 bytes after 0x48; D's bytes from +4 are T, one
// whole type-115 object of 65564 bytes (D's size field reads T's header size
// 32 and version 1: 0x00010020 = 65568 = 4 + 65564), which is the whole
// tail region, cut into an empty container, one of T's first 2 bytes and
// one of the rest. D's header is therefore judged over bytes joined from
// two containers. Open: valid
// (T alone in tail()); reading the data meets D cut at 0x48 and reads on as
// a read of the whole file does: the data, D whole, the two attributes, and
// the tail reported not_a_boundary.
TEST(Tail, ClaimFallAcrossTailContainers) {
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    blfx::test::blf_builder b;
    std::vector<std::vector<std::byte>> data;
    for (std::uint32_t i = 0; i < 3; ++i) {
      data.push_back(blfx::test::make_object(86, 56, i + 1));
    }
    blfx::test::object_options tv;
    tv.object_version = 0;
    const auto t = blfx::test::make_object(115, 65564, 7, tv);
    auto d = blfx::test::make_object(65564, 4 + 65564, 4);
    std::copy(t.begin(), t.end(), d.begin() + 4);
    std::vector<std::byte> a;
    blfx::test::append(a, data[0]);
    blfx::test::append(a, data[1]);
    std::vector<std::byte> last;
    blfx::test::append(last, data[2]);
    last.insert(last.end(), d.begin(), d.begin() + 4);
    b.container(a);
    b.container(last);
    const auto tail_at = b.size();
    b.add_tail_region(t, region_options{{0, 2}, level, {}, std::nullopt, 0});
    const auto a1 = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string_view(u"N1\0X1\0", 6)));
    const auto a2 = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string_view(u"AB\0C\0", 5)));
    std::vector<std::byte> fp;
    blfx::test::append(fp, a1);
    blfx::test::append(fp, a2, 2);
    b.add_final_container(fp);
    b.set_tail_pointers();

    reader r = open(b.bytes());
    EXPECT_EQ(r.info().tail, tail_status::valid);
    EXPECT_EQ(r.info().tail_check_offset, tail_at);
    ASSERT_EQ(r.tail().objects().size(), 1u);
    EXPECT_EQ(bytes_of(r.tail().objects()[0].view().bytes()), t);
    std::vector<std::vector<std::byte>> want = data;
    want.push_back(d);
    want.push_back(a1);
    want.push_back(a2);
    EXPECT_EQ(read_all(r), want);
    EXPECT_EQ(r.info().tail, tail_status::not_a_boundary);
    EXPECT_EQ(r.info().tail_check_offset, tail_at);
  }
}
