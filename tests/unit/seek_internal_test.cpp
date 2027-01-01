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

// The later form: n entries from osz = 48 + 24n, n at least one; the
// prefix's count field 24n; header size 32, header version 1, object
// version 0, type 115. The first form is not the later form, nor the other
// way round (their sizes differ modulo 24).
TEST(SeekIndex, LaterEntryBytesLayout) {
  using blfx::detail::index_entry_bytes;
  using blfx::detail::index_later_entry_bytes;
  const bytes two = blfx::test::index_later_object({index_point{1, 2, 3, 0}, index_point{4, 5, 6, 0}});
  ASSERT_EQ(two.size(), 96u);
  const auto entries = index_later_entry_bytes(two);
  ASSERT_TRUE(entries.has_value());
  EXPECT_EQ(entries->size(), 48u);
  EXPECT_EQ(entries->data(), two.data() + 48);
  EXPECT_FALSE(index_entry_bytes(two).has_value());
  EXPECT_FALSE(index_later_entry_bytes(index_object({index_point{1, 2, 3, 0}})).has_value());
  const auto broken = [&](std::size_t at, std::uint64_t v, int width) {
    bytes b = two;
    blfx::test::put_field(b, at, v, width);
    return index_later_entry_bytes(b).has_value();
  };
  EXPECT_FALSE(broken(32 + 14, 24 * 3, 2));
  EXPECT_FALSE(broken(32 + 14, 8 + 24 * 2, 2));
  EXPECT_FALSE(broken(22, 1, 2));    // object version 1
  EXPECT_FALSE(broken(6, 2, 2));     // header version 2
  EXPECT_FALSE(broken(4, 40, 2));    // header size 40
  EXPECT_FALSE(broken(12, 116, 4));  // type 116
  // No entries (48 bytes, count 0), and every size from 32 to 71.
  for (std::size_t size = 32; size < 72; ++size) {
    bytes b = two;
    b.resize(size);
    blfx::test::put_field(b, 8, size, 4);
    if (size >= 48) {
      blfx::test::put_field(b, 32 + 14, 0, 2);
    }
    EXPECT_FALSE(index_later_entry_bytes(b).has_value()) << "size " << size;
  }
}

// The index decoded from the tail, checked entry by entry: a state per
// entry (unchecked, passed, failed), passed only for the entries a seek
// checked.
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
// of one entry each (the first in the first form, the rest in the later
// form; object i at (i + 1) ms, 2000 objects in stored containers of 60000
// bytes), and 200 seeks that each check a new entry. Each seek takes at
// most 64 steps (index objects looked at while locating an entry, running
// maxima looked at while picking one, checked entries looked at for the
// walk's start); a lookup that walks the index objects, the entries or the
// checked entries one by one takes about a thousand per seek here.
TEST(SeekIndex, EntryLookupStepsStayLogarithmic) {
  constexpr std::size_t n = 2000;
  std::vector<bytes> data;
  for (std::size_t i = 0; i < n; ++i) {
    data.push_back(timed_object(2, (i + 1) * 1000, static_cast<std::uint32_t>(i)));
  }
  indexed_file f(std::move(data), 60000, 0);
  std::vector<index_point> entries;
  for (std::size_t i = 0; i < n; ++i) {
    entries.push_back(f.point(i, (i + 1) * 1000));
  }
  std::vector<bytes> tail = blfx::test::index_objects(entries, 1);
  ASSERT_EQ(tail.size(), n);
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

namespace {

// A source over a file's bytes that counts its reads.
class counting_source final : public blfx::byte_source {
public:
  explicit counting_source(const bytes& file, std::uint64_t* reads)
      : inner_(blfx::make_memory_source(file)), reads_(reads) {}
  std::uint64_t size() const noexcept override { return inner_->size(); }
  blfx::result<void> read_at(std::uint64_t offset, std::span<std::byte> out) override {
    ++*reads_;
    return inner_->read_at(offset, out);
  }

private:
  std::unique_ptr<blfx::byte_source> inner_;
  std::uint64_t* reads_;
};

// An indexed file the way the reference library makes one (docs/format-notes.md
// §15): `n` type-86 objects of 56 bytes with the given keys (flags 2), in
// containers of 4000 payload bytes at level 6; an entry for every 100th
// object from object 100 on, holding the largest key of the objects up to
// and including it; the entries split over index objects of `per` entries
// (the first in the first form, the rest in the later form).
indexed_file library_like_file(const std::vector<std::uint64_t>& keys, std::size_t per) {
  std::vector<bytes> data;
  for (std::size_t i = 0; i < keys.size(); ++i) {
    data.push_back(timed_object(2, keys[i], static_cast<std::uint32_t>(i + 7)));
  }
  indexed_file f(std::move(data), 4000, 6);
  std::vector<index_point> entries;
  std::uint64_t largest = 0;
  for (std::size_t i = 0; i < keys.size(); ++i) {
    largest = std::max(largest, keys[i]);
    if (i >= 100 && i % 100 == 0) {
      entries.push_back(f.point(i, largest));
    }
  }
  std::vector<bytes> tail = blfx::test::index_objects(entries, per);
  tail.push_back(blfx::test::tail_v1_object());
  f.close(tail);
  return f;
}

// The first object in file order whose key is at or after `target`.
std::optional<std::size_t> first_at_or_after(const std::vector<std::uint64_t>& keys, std::uint64_t target) {
  for (std::size_t i = 0; i < keys.size(); ++i) {
    if (keys[i] >= target) {
      return i;
    }
  }
  return std::nullopt;
}

}  // namespace

// The index over several index objects is used whole: 10000 objects at
// (i + 1) ms (140 containers at level 6), 99 entries over 10 index objects
// of 10 entries (the last holding 9). A 9550.5-ms seek starts at entry 94
// (object 9500, in the tenth index object) and inflates that object's
// container and the next (the lookahead may load one more); a seek that used
// only the first index object's entries would start at object 1000 and
// inflate about 120 containers, the exact scan about 134.
TEST(Seek, MultiObjectIndexSeekInflatesFewContainers) {
  std::vector<std::uint64_t> keys;
  for (std::size_t i = 0; i < 10000; ++i) {
    keys.push_back((i + 1) * ms);
  }
  const indexed_file f = library_like_file(keys, 10);
  const measured linear = seek_counting(f.bytes(), 9550500000, true);
  const measured indexed = seek_counting(f.bytes(), 9550500000, false);
  EXPECT_EQ(linear.landed, f.objects[9550]);
  EXPECT_EQ(indexed.landed, f.objects[9550]);
  EXPECT_GE(linear.inflated, 100u);
  EXPECT_LE(indexed.inflated, 3u);
  // Backward, and again: as few.
  reader r = open(f.bytes());
  for (const std::uint64_t t : {9550500000ull, 5050500000ull, 9550500000ull, 150500000ull}) {
    SCOPED_TRACE(::testing::Message() << "target " << t);
    const std::uint64_t before = blfx::detail::inflate_call_count();
    ASSERT_TRUE(r.seek_time(t).value());
    EXPECT_LE(blfx::detail::inflate_call_count() - before, 3u);
    auto v = r.next();
    ASSERT_TRUE(v.has_value() && v.value().has_value());
    EXPECT_TRUE(std::ranges::equal(v.value()->bytes(), f.objects[static_cast<std::size_t>(t / ms)]));
  }
}

// Files whose keys decrease, indexed the way the reference library indexes
// them (each entry the running maximum, docs/format-notes.md §15, §16):
// every seek lands on the first object in file order whose key is at or
// after the target, as the exact scan does, while the index is used (each
// seek inflates at most the containers of one entry interval: 100 objects,
// 5600 bytes, so at most 3 containers, plus the lookahead). 10000 objects,
// object i at (i + 1) ms except, scaled from the library's experiments:
// spike (object 5050 at 200 s), a spike at an entry object (5100 at 200 s),
// a dip at an entry object (5100 at 10 ms), a dip between entries (5050 at
// 10 ms), an earlier-timestamp run covering an entry (objects 4000..4099 at
// 1 s + k ms, covering the entry at 4000), and a restart (objects 5000 on
// at 1 ms + k ms). Targets: every 37th key and its neighbours, every key
// of the changed objects and their neighbours, 0, and past every key.
TEST(Seek, DecreasingKeysLandFirstInFileOrder) {
  struct key_case {
    const char* name;
    std::uint64_t (*key)(std::size_t);
    std::vector<std::size_t> changed;
  };
  const std::vector<key_case> cases{
      {"spike", [](std::size_t i) { return i == 5050 ? 200000 * ms : (i + 1) * ms; }, {5050}},
      {"spike at entry", [](std::size_t i) { return i == 5100 ? 200000 * ms : (i + 1) * ms; }, {5100}},
      {"dip at entry", [](std::size_t i) { return i == 5100 ? 10 * ms : (i + 1) * ms; }, {5100}},
      {"dip between entries", [](std::size_t i) { return i == 5050 ? 10 * ms : (i + 1) * ms; }, {5050}},
      {"run over entry",
       [](std::size_t i) { return i >= 4000 && i < 4100 ? 1000 * ms + (i - 4000) * ms : (i + 1) * ms; },
       {4000, 4050, 4099}},
      {"restart", [](std::size_t i) { return i >= 5000 ? (i - 5000 + 1) * ms : (i + 1) * ms; }, {5000, 9999}},
  };
  for (const key_case& c : cases) {
    SCOPED_TRACE(c.name);
    std::vector<std::uint64_t> keys;
    for (std::size_t i = 0; i < 10000; ++i) {
      keys.push_back(c.key(i));
    }
    const indexed_file f = library_like_file(keys, 7);
    std::vector<std::uint64_t> targets{0, 1, *std::max_element(keys.begin(), keys.end()) + 1};
    for (std::size_t i = 0; i < keys.size(); i += 37) {
      targets.insert(targets.end(), {keys[i] - 1, keys[i], keys[i] + 1});
    }
    for (const std::size_t i : c.changed) {
      const std::size_t after = i + 1 < keys.size() ? i + 1 : i;
      targets.insert(targets.end(), {keys[i] - 1, keys[i], keys[i] + 1, keys[i - 1] + 1, keys[after] + 1});
    }
    reader r = open(f.bytes());
    for (const std::uint64_t t : targets) {
      SCOPED_TRACE(::testing::Message() << "target " << t);
      const std::uint64_t before = blfx::detail::inflate_call_count();
      auto s = r.seek_time(t);
      ASSERT_TRUE(s.has_value());
      EXPECT_LE(blfx::detail::inflate_call_count() - before, 4u);
      const auto want = first_at_or_after(keys, t);
      ASSERT_EQ(s.value(), want.has_value());
      auto v = r.next();
      ASSERT_TRUE(v.has_value());
      if (want) {
        ASSERT_TRUE(v.value().has_value());
        EXPECT_TRUE(std::ranges::equal(v.value()->bytes(), f.objects[*want]));
      } else {
        EXPECT_FALSE(v.value().has_value());
      }
    }
  }
}

// Checked entries are reused: a seek to 90%, one back to 50%, then 90%
// again on the same reader. The first seek walks the container headers from
// the header's end to its entry's container; the second from the header's
// end too (no checked entry before it); the third walks nothing (its entry
// is checked), so it reads less than the first. An entry that fails its
// check is not checked again: on a file whose entry for 90% is one byte off
// its container, the second 90% seek reads exactly what an exact seek
// reads (no walk), less than the first (walk, then the scan). The tail
// claim is decided before the reads are counted (check_tail()).
TEST(SeekIndex, CheckedEntriesReused) {
  std::vector<std::uint64_t> keys;
  for (std::size_t i = 0; i < 10000; ++i) {
    keys.push_back((i + 1) * ms);
  }
  const indexed_file f = library_like_file(keys, 10);
  std::uint64_t reads = 0;
  auto opened = reader::open(std::make_unique<counting_source>(f.bytes(), &reads));
  ASSERT_TRUE(opened.has_value());
  reader r = std::move(opened).value();
  ASSERT_TRUE(r.check_tail().has_value());
  std::uint64_t cost[3] = {};
  const std::uint64_t targets[3] = {9000500000, 5000500000, 9000500000};
  for (int k = 0; k < 3; ++k) {
    const std::uint64_t before = reads;
    ASSERT_TRUE(r.seek_time(targets[k]).value());
    cost[k] = reads - before;
    auto v = r.next();
    ASSERT_TRUE(v.has_value() && v.value().has_value());
    EXPECT_TRUE(std::ranges::equal(v.value()->bytes(), f.objects[static_cast<std::size_t>(targets[k] / ms)]));
  }
  EXPECT_LT(cost[2] + 50, cost[0]) << cost[0] << " " << cost[1] << " " << cost[2];

  // The failing entry: 9000.5 ms picks the entry for object 8900 (entry 88;
  // entry 89, object 9000 at 9001 ms, is the first at or after it), its
  // container offset one byte on.
  std::vector<bytes> data;
  for (std::size_t i = 0; i < keys.size(); ++i) {
    data.push_back(timed_object(2, keys[i], static_cast<std::uint32_t>(i + 7)));
  }
  indexed_file g(std::move(data), 4000, 6);
  std::vector<index_point> entries;
  for (std::size_t i = 100; i < 10000; i += 100) {
    entries.push_back(g.point(i, (i + 1) * ms));
  }
  ++entries[88].container_offset;
  std::vector<bytes> tail = blfx::test::index_objects(entries, 10);
  tail.push_back(blfx::test::tail_v1_object());
  g.close(tail);
  std::uint64_t exact_reads = 0;
  {
    auto x = reader::open(std::make_unique<counting_source>(g.bytes(), &exact_reads));
    ASSERT_TRUE(x.has_value());
    ASSERT_TRUE(x.value().check_tail().has_value());
    const std::uint64_t before = exact_reads;
    ASSERT_TRUE(x.value().seek_time(9000500000, blfx::seek_options{true}).value());
    exact_reads -= before;
  }
  std::uint64_t greads = 0;
  auto go = reader::open(std::make_unique<counting_source>(g.bytes(), &greads));
  ASSERT_TRUE(go.has_value());
  ASSERT_TRUE(go.value().check_tail().has_value());
  std::uint64_t gcost[2] = {};
  for (int k = 0; k < 2; ++k) {
    const std::uint64_t before = greads;
    ASSERT_TRUE(go.value().seek_time(9000500000).value());
    gcost[k] = greads - before;
    auto v = go.value().next();
    ASSERT_TRUE(v.has_value() && v.value().has_value());
    EXPECT_TRUE(std::ranges::equal(v.value()->bytes(), g.objects[9000]));
  }
  EXPECT_GT(gcost[0], exact_reads);
  EXPECT_EQ(gcost[1], exact_reads);
}
