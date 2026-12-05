// Hostile seek indexes (docs/format-notes.md §15, §16). Every entry is a
// claim the reader verifies before use: an entry outside the data region,
// not at a container boundary, past its container's payload, or whose
// timestamp fits its object in neither unit, and an index object whose
// size or prefix does not follow the layout, leave the index unused: the
// seek scans from the first object, never crashes, and lands where the
// exact scan lands.
//
// The base file: 200 type-86 objects of 56 bytes in stored containers of
// 1000 payload bytes; object i at (i + 1) ms (flags 2), except object 0 at
// 10 s; entries for objects 0, 50, 100 and 150, each with its object's
// time. A 120.5-ms seek that starts at the entry for object 100 (101 ms)
// lands on object 120; one scanned from the first object lands on object 0
// (10 s). So landing on object 0 shows the index was not used.
#include "blf_builder.hpp"
#include "seek_file.hpp"

#include <blfx/error.hpp>
#include <blfx/file_info.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace {

using blfx::reader;
using blfx::reader_options;
using blfx::tail_status;
using blfx::test::index_object;
using blfx::test::index_point;
using blfx::test::indexed_file;
using blfx::test::timed_object;
using bytes = std::vector<std::byte>;

constexpr std::uint64_t ms = 1000000;
constexpr std::uint64_t target = 120500000;

std::uint64_t time_of(std::size_t i) { return i == 0 ? 10000 * ms : (i + 1) * ms; }

// The base file, with its entries and index object edited as asked.
indexed_file make_file(const std::function<void(std::vector<index_point>&, const indexed_file&)>& edit_entries = {},
                       const std::function<void(bytes&)>& edit_index = {}) {
  std::vector<bytes> data;
  for (std::size_t i = 0; i < 200; ++i) {
    data.push_back(timed_object(2, time_of(i), static_cast<std::uint32_t>(i + 100)));
  }
  indexed_file f(std::move(data), 1000, 0);
  std::vector<index_point> entries;
  for (std::size_t i = 0; i < 200; i += 50) {
    entries.push_back(f.point(i, time_of(i)));
  }
  if (edit_entries) {
    edit_entries(entries, f);
  }
  bytes index = index_object(entries);
  if (edit_index) {
    edit_index(index);
  }
  f.close({index, blfx::test::tail_v1_object()});
  return f;
}

std::optional<bytes> lands(const bytes& file, blfx::seek_options so = {}, reader_options o = {}) {
  auto opened = reader::open(blfx::make_memory_source(file), o);
  EXPECT_TRUE(opened.has_value());
  if (!opened.has_value()) {
    return std::nullopt;
  }
  reader r = std::move(opened).value();
  auto s = r.seek_time(target, so);
  EXPECT_TRUE(s.has_value()) << (s.has_value() ? "" : s.error().message);
  if (!s.has_value() || !s.value()) {
    return std::nullopt;
  }
  auto v = r.next();
  EXPECT_TRUE(v.has_value());
  if (!v.has_value() || !v.value().has_value()) {
    return std::nullopt;
  }
  const auto b = v.value()->bytes();
  return bytes(b.begin(), b.end());
}

bool index_decoded(const bytes& file) {
  auto r = reader::open(blfx::make_memory_source(file));
  EXPECT_TRUE(r.has_value());
  EXPECT_EQ(r.value().info().tail, tail_status::valid);
  return r.has_value() && r.value().tail().index_decoded();
}

// The index is not used: object 0 in both recovery modes, as the exact scan.
void expect_unused(const indexed_file& f) {
  for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
    reader_options o;
    o.recovery = mode;
    EXPECT_EQ(lands(f.bytes(), {}, o), f.objects[0]) << "mode " << static_cast<int>(mode);
    EXPECT_EQ(lands(f.bytes(), blfx::seek_options{true}, o), f.objects[0]);
  }
}

}  // namespace

// The base file itself: the index is used (object 120), so the cases below
// would land there too if their index were.
TEST(SeekHostile, BaseFileUsesIndex) {
  const indexed_file f = make_file();
  EXPECT_TRUE(index_decoded(f.bytes()));
  EXPECT_EQ(lands(f.bytes()), f.objects[120]);
}

// Entry 2's container offset (a file-derived offset) outside the data
// region [144, 0x48): 0, below the header's end, the tail container at 0x48
// itself, past it inside the file, the file's size, and far beyond.
TEST(SeekHostile, IndexEntriesOutsideFile) {
  const indexed_file base = make_file();
  const std::uint64_t tail = blfx::test::read_le(base.bytes(), 0x48, 8);
  const std::uint64_t size = base.bytes().size();
  for (const std::uint64_t at : {std::uint64_t{0}, std::uint64_t{143}, tail, tail + 4, size, size + 1000,
                                 std::uint64_t{1} << 63, std::numeric_limits<std::uint64_t>::max()}) {
    SCOPED_TRACE(::testing::Message() << "container offset " << at);
    const indexed_file f =
        make_file([at](std::vector<index_point>& e, const indexed_file&) { e[2].container_offset = at; });
    EXPECT_TRUE(index_decoded(f.bytes()));
    expect_unused(f);
  }
}

// Entry 2's container offset inside a container: its pad-free middle, one
// byte after its start, 32 bytes on (its payload's start), and one byte
// before the next container.
TEST(SeekHostile, AtNonBoundaries) {
  for (const std::int64_t delta : {1, 16, 32, 500}) {
    SCOPED_TRACE(::testing::Message() << "delta " << delta);
    const indexed_file f = make_file([delta](std::vector<index_point>& e, const indexed_file&) {
      e[2].container_offset += static_cast<std::uint64_t>(delta);
    });
    expect_unused(f);
  }
  const indexed_file before = make_file([](std::vector<index_point>& e, const indexed_file& f) {
    e[2].container_offset = f.containers.at(1) - 1;
  });
  expect_unused(before);
}

// An entry naming bytes inside a stored container that look like a
// container of their own: data container X holds object A (10 s), then the
// 32 header bytes of a container N (type 10, stored, 56 payload bytes),
// then F (5 ms, N's payload), then B (1 ms). The entry names N with F's
// time. Read as a stream, X holds A, an object of type 10 (N's header with
// F as its body; key 56, its declared length read as a time) and B, so the
// exact 6-ms seek lands on A. The walk from the header steps over X and
// never lands on N: the entry is not used.
TEST(SeekHostile, EntryInsideContainerLooksLikeContainer) {
  const bytes a = timed_object(2, 10000 * ms, 1);
  const bytes fake = timed_object(2, 5 * ms, 2);
  const bytes b = timed_object(2, 1 * ms, 3);
  bytes n;
  const auto le = [&n](std::uint64_t v, int width) {
    for (int i = 0; i < width; ++i) {
      n.push_back(static_cast<std::byte>((v >> (8 * i)) & 0xFF));
    }
  };
  for (const char c : {'L', 'O', 'B', 'J'}) {
    n.push_back(static_cast<std::byte>(c));
  }
  le(16, 2);
  le(1, 2);
  le(32 + fake.size(), 4);
  le(10, 4);
  le(0, 2);
  le(0, 2);
  le(0, 4);
  le(fake.size(), 4);
  le(0, 4);
  bytes payload;
  blfx::test::append(payload, a);
  blfx::test::append(payload, n);
  blfx::test::append(payload, fake);
  blfx::test::append(payload, b);
  blfx::test::blf_builder builder;
  const std::uint64_t x = builder.container(payload);
  const std::uint64_t n_offset = x + 32 + a.size();
  builder.add_tail_container(
      [&] {
        bytes t;
        blfx::test::append(t, index_object({index_point{5 * ms, n_offset, 0, 0}}));
        blfx::test::append(t, blfx::test::tail_v1_object());
        return t;
      }());
  builder.set_tail_pointers();
  for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
    reader_options o;
    o.recovery = mode;
    auto r = reader::open(blfx::make_memory_source(builder.bytes()), o);
    ASSERT_TRUE(r.has_value());
    EXPECT_TRUE(r.value().tail().index_decoded());
    auto s = r.value().seek_time(6 * ms);
    ASSERT_TRUE(s.has_value()) << s.error().message;
    ASSERT_TRUE(s.value());
    auto v = r.value().next();
    ASSERT_TRUE(v.has_value() && v.value().has_value());
    const auto got = v.value()->bytes();
    EXPECT_EQ(bytes(got.begin(), got.end()), a);
  }
}

// Entry 2's object offset (a file-derived offset) at or past its
// container's payload (1000 bytes), and inside an object rather than at its
// start.
TEST(SeekHostile, ObjectOffsetBeyondPayload) {
  for (const std::uint32_t at : {1000u, 1001u, 4096u, 0xFFFFFFFFu, 0u, 1u}) {
    SCOPED_TRACE(::testing::Message() << "object offset " << at);
    const indexed_file f = make_file([at](std::vector<index_point>& e, const indexed_file& file) {
      // Offset 0 of object 100's container is not an object start (object
      // 100 starts at 600 there; 0 is inside object 89).
      ASSERT_EQ(file.offset_in[100], 600u);
      e[2].object_offset = at;
    });
    expect_unused(f);
  }
}

// Entry 2's timestamp fits its object in neither unit (its raw value and
// its key are both 101 ms), each below the target so that the entry is the
// one picked: one more and one less than its key, and its key / 10000 (a
// 10-microsecond reading of an ns value).
TEST(SeekHostile, WrongUnits) {
  for (const std::uint64_t ts : {101 * ms + 1, 101 * ms - 1, 101 * ms / 10000}) {
    SCOPED_TRACE(::testing::Message() << "entry timestamp " << ts);
    const indexed_file f = make_file([ts](std::vector<index_point>& e, const indexed_file&) { e[2].timestamp = ts; });
    expect_unused(f);
    // Not used again either: a second seek on the same reader.
    auto r = reader::open(blfx::make_memory_source(f.bytes()));
    ASSERT_TRUE(r.has_value());
    ASSERT_TRUE(r.value().seek_time(target).value());
    ASSERT_TRUE(r.value().seek_time(target).value());
    auto v = r.value().next();
    ASSERT_TRUE(v.has_value() && v.value().has_value());
    const auto got = v.value()->bytes();
    EXPECT_EQ(bytes(got.begin(), got.end()), f.objects[0]);
  }
}

// The prefix's count field (+14 of the prefix, 8 + 24n for n = 4: 104)
// disagrees with the entries the size holds: not decoded.
TEST(SeekHostile, CountDisagreesWithPrefix) {
  for (const std::uint64_t field : {104u - 24u, 104u + 24u, 0u, 0xFFFFu}) {
    SCOPED_TRACE(::testing::Message() << "count field " << field);
    const indexed_file f = make_file({}, [field](bytes& index) { blfx::test::put_field(index, 32 + 14, field, 2); });
    EXPECT_FALSE(index_decoded(f.bytes()));
    expect_unused(f);
  }
}

// An index object whose size less 56 is not a multiple of 24: 8 bytes more
// than its four entries, and 23 bytes less one entry; the count field
// still says four entries (104).
TEST(SeekHostile, OszNotMultipleOf24) {
  for (const int extra : {8, -1}) {
    SCOPED_TRACE(::testing::Message() << "extra " << extra);
    const indexed_file f = make_file({}, [extra](bytes& index) {
      if (extra > 0) {
        index.insert(index.end(), static_cast<std::size_t>(extra), std::byte{0});
      } else {
        index.resize(index.size() - 1);
      }
      blfx::test::put_field(index, 8, index.size(), 4);  // the object's size field
    });
    EXPECT_FALSE(index_decoded(f.bytes()));
    expect_unused(f);
  }
}

// Type-115 objects of object version 0 too short for a whole prefix (osz 32
// to 55): not decoded (the size is checked before anything is subtracted
// from it), and seeking scans from the first object.
TEST(SeekHostile, IndexOszBelow56) {
  for (std::uint32_t osz = 32; osz < 56; ++osz) {
    SCOPED_TRACE(::testing::Message() << "osz " << osz);
    std::vector<bytes> data;
    for (std::size_t i = 0; i < 3; ++i) {
      data.push_back(timed_object(2, (i + 1) * ms, static_cast<std::uint32_t>(i + 1)));
    }
    indexed_file f(data, 1000, 0);
    blfx::test::object_options o;
    o.object_version = 0;
    bytes short_index = blfx::test::make_object(115, osz, 5, o);
    for (std::size_t i = 32; i < short_index.size(); ++i) {
      short_index[i] = std::byte{0};
    }
    f.close({short_index, blfx::test::tail_v1_object()});
    EXPECT_FALSE(index_decoded(f.bytes()));
    auto r = reader::open(blfx::make_memory_source(f.bytes()));
    ASSERT_TRUE(r.has_value());
    ASSERT_TRUE(r.value().seek_time(2 * ms).value());
    auto v = r.value().next();
    ASSERT_TRUE(v.has_value() && v.value().has_value());
    const auto got = v.value()->bytes();
    EXPECT_EQ(bytes(got.begin(), got.end()), data[1]);
  }
}

// Entries in raw units in a file of 10-microsecond objects (flags 1, raw
// (i + 1) x 100, so object i at (i + 1) ms; object 0 at 10 s), except that
// object 100 is a flags-2 object whose raw value is its entry's, 10100
// (10.1 microseconds as ns). The first entry checked (object 150's, picked
// while the unit is unknown) shows the raw unit; under it object 100's entry
// reads as 101 ms and is picked for 120.5 ms, but its object's key is
// 10100: the entries follow no one rule, and the index is not used.
TEST(SeekHostile, MixedUnitsInvalidateIndex) {
  std::vector<bytes> data;
  for (std::size_t i = 0; i < 200; ++i) {
    const std::uint64_t raw = i == 0 ? 1000000 : (i + 1) * 100;
    data.push_back(timed_object(i == 100 ? 2 : 1, raw, static_cast<std::uint32_t>(i + 100)));
  }
  indexed_file f(data, 1000, 0);
  std::vector<index_point> entries;
  for (std::size_t i = 0; i < 200; i += 50) {
    entries.push_back(f.point(i, i == 0 ? 1000000 : (i + 1) * 100));
  }
  f.close({index_object(entries), blfx::test::tail_v1_object()});
  EXPECT_TRUE(index_decoded(f.bytes()));
  expect_unused(f);
}
