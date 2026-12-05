// The seek key function, the index layout check and the index's use as seen
// through the zlib inflate count (docs/format-notes.md §15, §16). Internal:
// built against a static blfx only.
#include "blf_builder.hpp"
#include "failing_sink.hpp"
#include "seek_file.hpp"

#include "format/object_stream.hpp"
#include "format/recording_source.hpp"
#include "format/seek_index.hpp"
#include "format/zlib_codec.hpp"
#include "types/seek_key.hpp"

#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace {

using blfx::reader;
using blfx::test::index_object;
using blfx::test::index_point;
using blfx::test::indexed_file;
using blfx::test::timed_object;
using bytes = std::vector<std::byte>;

constexpr std::uint64_t ms = 1000000;
constexpr std::uint64_t max64 = std::numeric_limits<std::uint64_t>::max();

reader open(const bytes& file) {
  auto r = reader::open(blfx::make_memory_source(file));
  EXPECT_TRUE(r.has_value());
  return std::move(r).value();
}

// 1000 objects of 56 bytes, object i at (i + 1) ms (flags 2), in
// containers of 4000 payload bytes compressed at level 6 (14 containers);
// entries for objects 0, 100, ..., 900. `bad_entry`: entry 4's container
// offset one byte on (not a container boundary).
indexed_file make_file(bool bad_entry) {
  std::vector<bytes> data;
  for (std::size_t i = 0; i < 1000; ++i) {
    data.push_back(timed_object(2, (i + 1) * ms, static_cast<std::uint32_t>(i + 100)));
  }
  indexed_file f(std::move(data), 4000, 6);
  std::vector<index_point> entries;
  for (std::size_t i = 0; i < 1000; i += 100) {
    entries.push_back(f.point(i, (i + 1) * ms));
  }
  if (bad_entry) {
    ++entries[4].container_offset;
  }
  f.close({index_object(entries), blfx::test::tail_v1_object()});
  return f;
}

// The containers inflated by one seek on a freshly opened reader, and where
// it landed.
struct measured {
  std::uint64_t inflated = 0;
  std::optional<bytes> landed;
};

measured seek_counting(const bytes& file, std::uint64_t target, bool exact, int seeks = 1) {
  reader r = open(file);
  measured m;
  for (int i = 0; i < seeks; ++i) {
    const std::uint64_t before = blfx::detail::inflate_call_count();
    EXPECT_TRUE(r.seek_time(target, blfx::seek_options{exact}).value());
    m.inflated = blfx::detail::inflate_call_count() - before;
  }
  auto v = r.next();
  EXPECT_TRUE(v.has_value());
  if (v.has_value() && v.value().has_value()) {
    const auto b = v.value()->bytes();
    m.landed = bytes(b.begin(), b.end());
  }
  return m;
}

}  // namespace

TEST(SeekKey, FlagsBitZeroAndWrap) {
  using blfx::detail::seek_key;
  EXPECT_EQ(seek_key(2, 2000000), 2000000u);
  EXPECT_EQ(seek_key(0, 2000000), 2000000u);
  EXPECT_EQ(seek_key(4, 2000000), 2000000u);
  EXPECT_EQ(seek_key(0x80000002u, 2000000), 2000000u);
  EXPECT_EQ(seek_key(1, 2000000), 20000000000u);
  EXPECT_EQ(seek_key(3, 2000000), 20000000000u);
  EXPECT_EQ(seek_key(0xFFFFFFFFu, 2000000), 20000000000u);
  // (2^64 / 10000 + 1) x 10000 = 2^64 + 8384, modulo 2^64: 8384.
  EXPECT_EQ(seek_key(1, 1844674407370956), 8384u);
  EXPECT_EQ(seek_key(1, 1844674407370955), 18446744073709550000u);
  // (2^64 - 1) x 10000 modulo 2^64 = 2^64 - 10000.
  EXPECT_EQ(seek_key(1, max64), 18446744073709541616u);
  EXPECT_EQ(seek_key(2, max64), max64);
}

// The key of an object's bytes: none below 32 bytes (nothing past the
// object is read), the header version ignored.
TEST(SeekKey, ObjectBytes) {
  using blfx::detail::object_seek_key;
  bytes o = timed_object(1, 7, 1);
  EXPECT_EQ(object_seek_key(o, 56), 70000u);
  blfx::test::put_field(o, 6, 0, 2);  // header version 0
  EXPECT_EQ(object_seek_key(o, 56), 70000u);
  EXPECT_EQ(object_seek_key(o, 32), 70000u);
  EXPECT_EQ(object_seek_key(o, 31), std::nullopt);
  EXPECT_EQ(object_seek_key(std::span<const std::byte>(o).first(24), 24), std::nullopt);
  EXPECT_EQ(object_seek_key(std::span<const std::byte>(o).first(31), 56), std::nullopt);
}

// The layout check: n entries from osz = 56 + 24n; the prefix's three
// fields; header size 32, header version 1, object version 0, type 115.
TEST(SeekIndex, EntryBytesLayout) {
  using blfx::detail::index_entry_bytes;
  const bytes two = index_object({index_point{1, 2, 3, 0}, index_point{4, 5, 6, 0}});
  ASSERT_EQ(two.size(), 104u);
  const auto entries = index_entry_bytes(two);
  ASSERT_TRUE(entries.has_value());
  EXPECT_EQ(entries->size(), 48u);
  EXPECT_EQ(entries->data(), two.data() + 56);
  EXPECT_TRUE(index_entry_bytes(index_object({})).has_value());  // n = 0, prefix 8
  const auto broken = [&](std::size_t at, std::uint64_t v, int width) {
    bytes b = two;
    blfx::test::put_field(b, at, v, width);
    return index_entry_bytes(b).has_value();
  };
  EXPECT_FALSE(broken(32 + 14, 8 + 24 * 3, 2));
  EXPECT_FALSE(broken(32 + 16, 9, 2));
  EXPECT_FALSE(broken(32 + 18, 23, 2));
  EXPECT_FALSE(broken(22, 1, 2));    // object version 1
  EXPECT_FALSE(broken(6, 2, 2));     // header version 2
  EXPECT_FALSE(broken(4, 40, 2));    // header size 40
  EXPECT_FALSE(broken(12, 116, 4));  // type 116
  EXPECT_TRUE(broken(32 + 20, 64000, 4));  // the interval is not checked
}

// The index decoded from the tail, checked entry by entry: one bit per
// entry, set only for the entries a seek verified.
TEST(SeekIndex, ValidationBitsOnlyForCheckedEntries) {
  const indexed_file f = make_file(false);
  auto source = blfx::make_memory_source(f.bytes());
  const std::vector<blfx::object> tail{blfx::object{blfx::object_view::from_bytes(index_object({
                                           f.point(0, 1 * ms), f.point(100, 101 * ms), f.point(200, 201 * ms)}))
                                                                .value()}};
  blfx::detail::seek_index idx;
  idx.decode(tail);
  ASSERT_TRUE(idx.decoded());
  EXPECT_EQ(idx.size(), 3u);
  const blfx::reader_options options;
  const blfx::detail::index_place place{source.get(), 144, blfx::test::read_le(f.bytes(), 0x48, 8), &options, nullptr};
  auto started = idx.start(150 * ms, place);
  ASSERT_TRUE(started.has_value());
  ASSERT_TRUE(started.value().has_value());
  EXPECT_FALSE(idx.validated(0));
  EXPECT_TRUE(idx.validated(1));
  EXPECT_FALSE(idx.validated(2));
  EXPECT_FALSE(idx.validated(3));  // past the entries: no state
  EXPECT_TRUE(idx.usable());
}

namespace {

// A source over a file's bytes whose every read fails with errc::truncated,
// as a file that became shorter while open reports it.
class shrunk_source final : public blfx::byte_source {
public:
  explicit shrunk_source(std::uint64_t size) : size_(size) {}
  std::uint64_t size() const noexcept override { return size_; }
  blfx::result<void> read_at(std::uint64_t offset, std::span<std::byte>) override {
    return blfx::test::failed(
        blfx::error{blfx::errc::truncated, offset, 0, 0, false, "the file became shorter while open"});
  }

private:
  std::uint64_t size_;
};

}  // namespace

// An entry check whose reads the source fails with errc::truncated returns
// that error, as it returns errc::io_error: a source error says nothing
// about the entry, so the index stays in use (format-notes §16). Without a
// watcher only errc::io_error counts as the source's.
TEST(SeekIndex, SourceTruncatedDuringCheckIsAnError) {
  const indexed_file f = make_file(false);
  const std::vector<blfx::object> tail{blfx::object{blfx::object_view::from_bytes(index_object({
                                           f.point(0, 1 * ms), f.point(100, 101 * ms), f.point(200, 201 * ms)}))
                                                                .value()}};
  blfx::detail::seek_index idx;
  idx.decode(tail);
  ASSERT_TRUE(idx.decoded());
  shrunk_source shrunk(f.bytes().size());
  blfx::detail::recording_source watched(shrunk);
  const blfx::reader_options options;
  const blfx::detail::index_place place{&watched, 144, blfx::test::read_le(f.bytes(), 0x48, 8), &options, nullptr,
                                        &watched};
  auto started = idx.start(150 * ms, place);
  ASSERT_FALSE(started.has_value());
  EXPECT_EQ(started.error().code, blfx::errc::truncated);
  EXPECT_TRUE(idx.usable());
  EXPECT_FALSE(idx.validated(1));
}

// A seek that starts at an index entry inflates fewer containers than the
// exact scan of the same level-6 file: 950.5 ms is object 950 (stream
// offset 53200, container 13); the entry for object 900 (901 ms) is in
// container 12, so the index seek inflates containers 12 and 13 (the
// lookahead may load one more) where the exact scan inflates 0..13.
TEST(Seek, IndexSeekInflatesFewerContainers) {
  const indexed_file f = make_file(false);
  const measured linear = seek_counting(f.bytes(), 950500000, true);
  const measured indexed = seek_counting(f.bytes(), 950500000, false);
  EXPECT_EQ(linear.landed, f.objects[950]);
  EXPECT_EQ(indexed.landed, f.objects[950]);
  EXPECT_GE(linear.inflated, 14u);
  EXPECT_LE(indexed.inflated, 3u);
  EXPECT_LT(indexed.inflated, linear.inflated);
}

// An index whose picked entry is not at a container boundary: the walk
// finds that out from container headers alone, so the seek inflates
// exactly what the exact scan inflates, and so does every later seek.
TEST(Seek, InvalidIndexInflatesAsLinear) {
  const indexed_file f = make_file(true);
  const measured linear = seek_counting(f.bytes(), 500500000, true);
  const measured first = seek_counting(f.bytes(), 500500000, false);
  const measured later = seek_counting(f.bytes(), 500500000, false, 2);
  EXPECT_EQ(first.landed, f.objects[500]);
  EXPECT_EQ(first.inflated, linear.inflated);
  EXPECT_EQ(later.inflated, linear.inflated);
}

// The cost of finding an entry and the walk's start does not grow with the
// number of index objects or of entries checked before: 2000 index objects
// of one entry each (object i at (i + 1) ms, 2000 objects in stored
// containers of 60000 bytes), and 200 seeks that each check a new entry.
// Each seek takes at most 64 steps (entries decoded, index objects looked
// at while locating one, checked entries looked at for the walk's start);
// a lookup that walks the index objects, or the checked entries, one by
// one takes about a thousand per seek here.
TEST(SeekIndex, EntryLookupStepsStayLogarithmic) {
  constexpr std::size_t n = 2000;
  std::vector<bytes> data;
  for (std::size_t i = 0; i < n; ++i) {
    data.push_back(timed_object(2, (i + 1) * 1000, static_cast<std::uint32_t>(i)));
  }
  indexed_file f(std::move(data), 60000, 0);
  std::vector<bytes> tail;
  for (std::size_t i = 0; i < n; ++i) {
    tail.push_back(index_object({f.point(i, (i + 1) * 1000)}));
  }
  tail.push_back(blfx::test::tail_v1_object());
  f.close(tail);
  reader r = open(f.bytes());
  ASSERT_TRUE(r.tail().index_decoded());
  std::uint64_t most = 0;
  for (std::size_t s = 0; s < 200; ++s) {
    const std::size_t i = (s * 7919) % (n - 1);  // object i + 1 exists
    const std::uint64_t before = blfx::detail::index_step_count();
    ASSERT_TRUE(r.seek_time((i + 1) * 1000 + 1).value());
    most = std::max(most, blfx::detail::index_step_count() - before);
    auto v = r.next();
    ASSERT_TRUE(v.has_value() && v.value().has_value());
    EXPECT_TRUE(std::ranges::equal(v.value()->bytes(), f.objects[i + 1]));
  }
  EXPECT_LE(most, 64u);
}
