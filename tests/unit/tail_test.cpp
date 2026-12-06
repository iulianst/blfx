// The closing tail through the public API: a valid tail is hidden from
// next() and kept in tail(), with its comment attributes in file order; a
// tail whose final container alone was removed is still valid; the option
// that returns the tail's objects; type-115 objects in the data region
// (docs/format-notes.md §14, §15). Files come from the hand assembler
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
#include <span>
#include <string>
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
// attributes in file order ("N1" = "X1", then "AB" = "C", UTF-16).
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
  EXPECT_FALSE(attrs[0].malformed);
  EXPECT_EQ(attrs[0].width, 2);
  EXPECT_EQ(attrs[0].name_utf8(), "N1");
  EXPECT_EQ(attrs[0].value_utf8(), "X1");
  EXPECT_EQ(attrs[0].name_utf16(), u"N1");
  EXPECT_EQ(attrs[0].value_utf32(), U"X1");
  EXPECT_EQ(attrs[0].name, (std::vector<std::byte>{std::byte{'N'}, std::byte{0}, std::byte{'1'}, std::byte{0}}));
  EXPECT_EQ(attrs[1].name_utf8(), "AB");
  EXPECT_EQ(attrs[1].value_utf8(), "C");
  EXPECT_EQ(attrs[1].value, (std::vector<std::byte>{std::byte{'C'}, std::byte{0}}));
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
