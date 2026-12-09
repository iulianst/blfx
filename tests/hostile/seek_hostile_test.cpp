// Hostile seek indexes (docs/format-notes.md §15, §16). Every entry is a
// claim the reader checks before use: an entry outside the data region, not
// at a container boundary, or past its container's payload, or at its end
// with no object starting in the next container, is never used
// (a seek that picks it scans from the first object, never crashes, and
// lands where the exact scan lands, while the other entries stay in use);
// an index object whose size or prefix does not follow its form ends the
// list there; an entry that names a readable object is followed as written,
// its timestamp not compared with that object.
//
// The base file: 200 type-86 objects of 56 bytes in stored containers of
// 1000 payload bytes; object i at (i + 1) ms (flags 2), except object 0 at
// 10 s; entries for objects 0, 50, 100 and 150, each holding (i + 1) ms (as
// if object 0 were at 1 ms: not the running maximum of the keys). A
// 120.5-ms seek starts at the entry before the first one at or after the
// target (entry 2, object 100; entry 3 holds 151 ms) and lands on object
// 120; one scanned from the first object lands on object 0 (10 s). So
// landing on object 0 shows the entry was not used.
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
    entries.push_back(f.point(i, (i + 1) * ms));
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
// start. Offset 1000 is the payload's end, which names the next
// container's first byte: that is inside object 107 (stream offsets 5992
// to 6048, across the cut at 6000), so no object starts there and the
// entry is refused all the same.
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

// Entry 2's timestamp is not compared with its object (the reference
// library trusts it, docs/format-notes.md §16): one more and one less than
// its object's key (101 ms), and its key / 10000, all below the target, so
// that the entry is still the one picked: the seek starts there and lands
// on object 120.
TEST(SeekHostile, EntryTimestampNotCheckedAgainstObject) {
  for (const std::uint64_t ts : {101 * ms + 1, 101 * ms - 1, 101 * ms / 10000}) {
    SCOPED_TRACE(::testing::Message() << "entry timestamp " << ts);
    const indexed_file f = make_file([ts](std::vector<index_point>& e, const indexed_file&) { e[2].timestamp = ts; });
    EXPECT_EQ(lands(f.bytes()), f.objects[120]);
  }
}

// An entry that fails its check is never used, but the index stays in use
// for the other entries: entry 2 one byte past its container's start. A
// 120.5-ms seek picks it and scans from the first object (object 0); a
// 60.5-ms seek on the same reader picks entry 1 (entry 2, 101 ms, is the
// first at or after it) and lands on object 60, which only a start at entry
// 1 gives (a scan from the first object stops at object 0, 10 s); the
// 120.5-ms seek again scans from the first object.
TEST(SeekHostile, FailedEntryLeavesOthersInUse) {
  const indexed_file f = make_file([](std::vector<index_point>& e, const indexed_file&) { ++e[2].container_offset; });
  auto opened = reader::open(blfx::make_memory_source(f.bytes()));
  ASSERT_TRUE(opened.has_value());
  reader r = std::move(opened).value();
  const auto seek_lands = [&r](std::uint64_t t) -> std::optional<bytes> {
    auto s = r.seek_time(t);
    EXPECT_TRUE(s.has_value() && s.value());
    auto v = r.next();
    if (!v.has_value() || !v.value().has_value()) {
      return std::nullopt;
    }
    const auto got = v.value()->bytes();
    return bytes(got.begin(), got.end());
  };
  EXPECT_EQ(seek_lands(target), f.objects[0]);
  EXPECT_EQ(seek_lands(60500000), f.objects[60]);
  EXPECT_EQ(seek_lands(target), f.objects[0]);
  EXPECT_EQ(seek_lands(160500000), f.objects[160]);
}

// An entry that names a readable object other than its own is followed as
// written (docs/format-notes.md §16): entry 2 naming object 130 (131 ms,
// at or after the target) makes the 120.5-ms seek land on object 130 where
// the exact scan lands on object 0; naming object 110 (an earlier object),
// on object 120. Memory-safe either way: the entry was checked against
// every bound first.
TEST(SeekHostile, ReadableWrongObjectIsFollowed) {
  for (const std::size_t named : {std::size_t{130}, std::size_t{110}}) {
    SCOPED_TRACE(::testing::Message() << "entry 2 names object " << named);
    const indexed_file f = make_file([named](std::vector<index_point>& e, const indexed_file& file) {
      e[2].container_offset = file.container_of.at(named);
      e[2].object_offset = file.offset_in.at(named);
    });
    EXPECT_EQ(lands(f.bytes()), f.objects[named == 130 ? 130 : 120]);
    EXPECT_EQ(lands(f.bytes(), blfx::seek_options{true}), f.objects[0]);
  }
}

// Entry timestamps that decrease (docs/format-notes.md §16): the seek starts
// at the entry before the FIRST one at or after the target, not at the last
// one below it. Object 130 at 10 s as well (hidden by the entries); entry 2
// holds 2^63. A 160.5-ms seek: entry 2 is the first at or after it, so the
// seek starts at entry 1 (object 50) and lands on object 130 (10 s); a start
// at entry 3 (151 ms, the last entry below the target) would land on 160.
TEST(SeekHostile, DecreasingEntryTimestamps) {
  std::vector<bytes> data;
  for (std::size_t i = 0; i < 200; ++i) {
    data.push_back(timed_object(2, i == 130 ? 10000 * ms : time_of(i), static_cast<std::uint32_t>(i + 100)));
  }
  indexed_file f(std::move(data), 1000, 0);
  std::vector<index_point> entries;
  for (std::size_t i = 0; i < 200; i += 50) {
    entries.push_back(f.point(i, (i + 1) * ms));
  }
  entries[2].timestamp = std::uint64_t{1} << 63;
  f.close({index_object(entries), blfx::test::tail_v1_object()});
  auto r = reader::open(blfx::make_memory_source(f.bytes()));
  ASSERT_TRUE(r.has_value());
  ASSERT_TRUE(r.value().seek_time(160500000).value());
  auto v = r.value().next();
  ASSERT_TRUE(v.has_value() && v.value().has_value());
  const auto got = v.value()->bytes();
  EXPECT_EQ(bytes(got.begin(), got.end()), f.objects[130]);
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

// --- The list over several index objects ----------------------------------
//
// The base file's four entries split over a first index object (entries 0
// and 1, 24-byte prefix) and a later one (entries 2 and 3, 16-byte prefix):
// one list (docs/format-notes.md §15).
namespace {

indexed_file split_file(const std::function<void(bytes& first, bytes& later)>& edit = {},
                        bool later_first_form = false) {
  std::vector<bytes> data;
  for (std::size_t i = 0; i < 200; ++i) {
    data.push_back(timed_object(2, time_of(i), static_cast<std::uint32_t>(i + 100)));
  }
  indexed_file f(std::move(data), 1000, 0);
  const std::vector<index_point> head{f.point(0, 1 * ms), f.point(50, 51 * ms)};
  const std::vector<index_point> rest{f.point(100, 101 * ms), f.point(150, 151 * ms)};
  bytes first = index_object(head);
  bytes later = later_first_form ? index_object(rest) : blfx::test::index_later_object(rest);
  if (edit) {
    edit(first, later);
  }
  f.close({first, later, blfx::test::tail_v1_object()});
  return f;
}

}  // namespace

// Entry 1's container offset one byte on (+8 of the second entry, after
// the first object's 24-byte prefix): a seek that picks it scans from the
// first object (object 0).
namespace {

void break_entry1(bytes& first) {
  const std::size_t at = 56 + 24 + 8;
  blfx::test::put_field(first, at, blfx::test::read_le(first, at, 8) + 1, 8);
}

}  // namespace

// The later object's entries are used: with entry 1 broken, the 120.5-ms
// seek lands on object 120 only from entry 2, which the later object holds
// (without it the seek would pick entry 1 and land on object 0).
TEST(SeekHostile, LaterIndexObjectUsed) {
  const indexed_file f = split_file([](bytes& first, bytes&) { break_entry1(first); });
  EXPECT_TRUE(index_decoded(f.bytes()));
  EXPECT_EQ(lands(f.bytes()), f.objects[120]);
}

// A broken first object: no index (the list cannot start), whatever
// follows; the seek scans from the first object (object 0).
TEST(SeekHostile, BrokenFirstIndexObjectNoIndex) {
  const indexed_file f = split_file([](bytes& first, bytes&) { blfx::test::put_field(first, 32 + 14, 0, 2); });
  EXPECT_FALSE(index_decoded(f.bytes()));
  expect_unused(f);
}

// A later object off its form holds no entries, and the list goes on with
// the next one (docs/format-notes.md §16: the reference library still used
// the entries after a second object whose count field was 0). Entries 0
// and 1 (entry 1 broken) in the first object, entry 2 (object 100, 101 ms)
// in the second, entry 3 (object 150, 151 ms) in a third. With the second
// object off its form the list is entries 0, 1 and 3: a 120.5-ms seek picks
// entry 1 and scans from the first object (object 0; with the second object
// intact it starts at entry 2 and lands on object 120), and a 170.5-ms seek
// starts at entry 3 and lands on object 170 (a list ending at the second
// object would pick entry 1 and land on object 0).
namespace {

indexed_file split3_file(const std::function<void(bytes& later)>& edit, bool later_first_form = false) {
  std::vector<bytes> data;
  for (std::size_t i = 0; i < 200; ++i) {
    data.push_back(timed_object(2, time_of(i), static_cast<std::uint32_t>(i + 100)));
  }
  indexed_file f(std::move(data), 1000, 0);
  bytes first = index_object({f.point(0, 1 * ms), f.point(50, 51 * ms)});
  break_entry1(first);
  bytes second = later_first_form ? index_object({f.point(100, 101 * ms)})
                                  : blfx::test::index_later_object({f.point(100, 101 * ms)});
  if (edit) {
    edit(second);
  }
  const bytes third = blfx::test::index_later_object({f.point(150, 151 * ms)});
  f.close({first, second, third, blfx::test::tail_v1_object()});
  return f;
}

std::optional<bytes> lands_at(const bytes& file, std::uint64_t t) {
  auto opened = reader::open(blfx::make_memory_source(file));
  EXPECT_TRUE(opened.has_value());
  if (!opened.has_value()) {
    return std::nullopt;
  }
  auto s = opened.value().seek_time(t);
  EXPECT_TRUE(s.has_value() && s.value());
  auto v = opened.value().next();
  if (!v.has_value() || !v.value().has_value()) {
    return std::nullopt;
  }
  const auto got = v.value()->bytes();
  return bytes(got.begin(), got.end());
}

}  // namespace

TEST(SeekHostile, LaterIndexObjectOffItsFormSkipped) {
  {
    const indexed_file intact = split3_file({});
    EXPECT_EQ(lands_at(intact.bytes(), target), intact.objects[120]);
    EXPECT_EQ(lands_at(intact.bytes(), 170500000), intact.objects[170]);
  }
  struct edit_case {
    const char* what;
    std::function<void(bytes&)> edit;
  };
  const std::vector<edit_case> cases{
      {"count field 24n + 24", [](bytes& later) { blfx::test::put_field(later, 32 + 14, 48, 2); }},
      {"count field 0", [](bytes& later) { blfx::test::put_field(later, 32 + 14, 0, 2); }},
      {"count field 0xFFFF", [](bytes& later) { blfx::test::put_field(later, 32 + 14, 0xFFFF, 2); }},
      {"header version 2", [](bytes& later) { blfx::test::put_field(later, 6, 2, 2); }},
      {"header size 40", [](bytes& later) { blfx::test::put_field(later, 4, 40, 2); }},
      {"size not 48 + 24n",
       [](bytes& later) {
         later.resize(later.size() - 1);
         blfx::test::put_field(later, 8, later.size(), 4);
       }},
      {"no entries (48 bytes)",
       [](bytes& later) {
         later.resize(48);
         blfx::test::put_field(later, 8, 48, 4);
         blfx::test::put_field(later, 32 + 14, 0, 2);
       }},
  };
  for (const edit_case& c : cases) {
    SCOPED_TRACE(c.what);
    const indexed_file f = split3_file(c.edit);
    EXPECT_TRUE(index_decoded(f.bytes()));
    EXPECT_EQ(lands_at(f.bytes(), target), f.objects[0]);
    EXPECT_EQ(lands_at(f.bytes(), 170500000), f.objects[170]);
  }
  // A later object in the first object's form (24-byte prefix) is off the
  // later form too.
  const indexed_file f = split3_file({}, true);
  EXPECT_TRUE(index_decoded(f.bytes()));
  EXPECT_EQ(lands_at(f.bytes(), target), f.objects[0]);
  EXPECT_EQ(lands_at(f.bytes(), 170500000), f.objects[170]);
}

// At most 65536 version-0 type-115 objects are looked at for the list: the
// file of LaterIndexObjectOffItsFormSkipped with the second object replaced
// by `fillers` index objects of 48 bytes and no entries (each off the later
// form). With 65534 of them the third object is the 65536th looked at and
// its entry is used (170.5 ms lands on object 170); with 65535 it is not
// looked at, the list ends with entry 1, and the seek scans from the first
// object (object 0).
TEST(SeekHostile, IndexObjectsLookedAtAreBounded) {
  for (const std::size_t fillers : {std::size_t{65534}, std::size_t{65535}}) {
    SCOPED_TRACE(::testing::Message() << "fillers " << fillers);
    std::vector<bytes> data;
    for (std::size_t i = 0; i < 200; ++i) {
      data.push_back(timed_object(2, time_of(i), static_cast<std::uint32_t>(i + 100)));
    }
    indexed_file f(std::move(data), 1000, 0);
    bytes first = index_object({f.point(0, 1 * ms), f.point(50, 51 * ms)});
    break_entry1(first);
    bytes filler = blfx::test::index_later_object({});
    ASSERT_EQ(filler.size(), 48u);
    std::vector<bytes> tail{first};
    tail.insert(tail.end(), fillers, filler);
    tail.push_back(blfx::test::index_later_object({f.point(150, 151 * ms)}));
    tail.push_back(blfx::test::tail_v1_object());
    f.close(tail);
    EXPECT_TRUE(index_decoded(f.bytes()));
    EXPECT_EQ(lands_at(f.bytes(), 170500000), f.objects[fillers == 65534 ? 170 : 0]);
  }
}

// The running maximum (docs/format-notes.md §16): the base file (object 0 at
// 10 s), entries for every 25th object (8 entries) at (i + 1) ms, entry 1
// set to 2^63. For 160.5 ms the first entry at or after the target is entry
// 1 (2^63), so the seek starts at entry 0 (object 0) and lands there (10
// s). Picking by each entry's own timestamp instead of the running maximum
// would find entry 7 (176 ms) first and start at entry 6 (object 150),
// landing on object 160.
TEST(SeekHostile, PickUsesRunningMaximum) {
  std::vector<bytes> data;
  for (std::size_t i = 0; i < 200; ++i) {
    data.push_back(timed_object(2, time_of(i), static_cast<std::uint32_t>(i + 100)));
  }
  indexed_file f(std::move(data), 1000, 0);
  std::vector<index_point> entries;
  for (std::size_t i = 0; i < 200; i += 25) {
    entries.push_back(f.point(i, (i + 1) * ms));
  }
  entries[1].timestamp = std::uint64_t{1} << 63;
  f.close({index_object(entries), blfx::test::tail_v1_object()});
  EXPECT_EQ(lands_at(f.bytes(), 160500000), f.objects[0]);
}

// More entries than blfx::detail's bound (65536) over the index objects: the
// index is not used at all (fail closed), the seek scans from the first
// object. One entry fewer than the bound past it is still used.
TEST(SeekHostile, TooManyEntriesNoIndex) {
  for (const std::size_t extra : {std::size_t{0}, std::size_t{1}}) {
    SCOPED_TRACE(::testing::Message() << "entries 65536 + " << extra);
    std::vector<bytes> data;
    for (std::size_t i = 0; i < 200; ++i) {
      data.push_back(timed_object(2, time_of(i), static_cast<std::uint32_t>(i + 100)));
    }
    indexed_file f(std::move(data), 1000, 0);
    // Entries 0..65535(+1), all naming object 100 with 101 ms, then one for
    // object 150 (151 ms): every entry but the last is below 120.5 ms, so
    // the seek starts at the second last (object 100) when the index is used.
    std::vector<index_point> entries((std::size_t{1} << 16) - 1 + extra, f.point(100, 101 * ms));
    entries.push_back(f.point(150, 151 * ms));
    std::vector<bytes> tail = blfx::test::index_objects(entries, 2000);
    tail.push_back(blfx::test::tail_v1_object());
    f.close(tail);
    EXPECT_EQ(index_decoded(f.bytes()), extra == 0);
    EXPECT_EQ(lands(f.bytes()), f.objects[extra == 0 ? 120 : 0]);
  }
}

// An entry at the end of its container whose next container starts with an
// object is used (docs/format-notes.md §16): container 6 (stream offsets
// 6000 to 7000) ends where object 125 (7000 = 125 x 56) starts, at offset 0
// of container 7. Entry 2 as (container 6, 1000): the 120.5-ms seek starts
// there and lands on object 125 (126 ms), in both recovery modes; a scan
// from the first object would land on object 0.
TEST(SeekHostile, ObjectOffsetAtPayloadEnd) {
  const indexed_file f = make_file([](std::vector<index_point>& e, const indexed_file& file) {
    ASSERT_EQ(file.offset_in[125], 0u);
    ASSERT_EQ(file.container_of[124], file.containers[6]);
    e[2].container_offset = file.containers[6];
    e[2].object_offset = 1000;
  });
  for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
    reader_options o;
    o.recovery = mode;
    EXPECT_EQ(lands(f.bytes(), {}, o), f.objects[125]) << "mode " << static_cast<int>(mode);
  }
}

// An entry at the end of a full 131072-byte container where no object
// starts in the next data container: refused, and the seek lands where the
// exact scan lands, nothing read past any buffer. Objects of 64 bytes at
// 1, 2, ... ms; the entry (first container, 131072), its key edited to
// 1024 ms; a 1024.5-ms seek: an entry that were used would land on the
// next container's first object; refused, the scan lands on object 1024
// (1025 ms). Cases: the next container's zlib stream damaged (its first
// byte zeroed); no next container (2048 objects fill the only data
// container, the tail follows); the next container starting inside an
// object (56-byte objects: object 2340 runs across the cut at 131072).
TEST(SeekHostile, EntryAtEndNoNextObject) {
  const auto objects = [](std::size_t n, std::uint32_t size) {
    std::vector<bytes> out;
    for (std::size_t i = 0; i < n; ++i) {
      out.push_back(timed_object(2, (i + 1) * ms, static_cast<std::uint32_t>(i + 100), size));
    }
    return out;
  };
  struct layout {
    const char* name;
    std::size_t count;
    std::uint32_t size;
    int level;
    bool damage_next;
  };
  for (const layout& l : {layout{"damaged next container", 2100, 64, 6, true},
                          layout{"no next container", 2048, 64, 0, false},
                          layout{"no next container, zlib", 2048, 64, 6, false},
                          layout{"next container inside an object", 2400, 56, 0, false},
                          layout{"next container inside an object, zlib", 2400, 56, 6, false}}) {
    SCOPED_TRACE(l.name);
    indexed_file f(objects(l.count, l.size), 131072, l.level);
    f.close({index_object({index_point{1024 * ms, f.containers[0], 131072, 0}}), blfx::test::tail_v1_object()});
    bytes file = f.bytes();
    if (l.damage_next) {
      ASSERT_GE(f.containers.size(), 2u);
      file.at(static_cast<std::size_t>(f.containers[1]) + 32) = std::byte{0};  // the zlib header's first byte
    }
    ASSERT_TRUE(index_decoded(file));
    for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
      reader_options o;
      o.recovery = mode;
      auto opened = reader::open(blfx::make_memory_source(file), o);
      ASSERT_TRUE(opened.has_value());
      reader r = std::move(opened).value();
      auto s = r.seek_time(1024 * ms + ms / 2);
      ASSERT_TRUE(s.has_value()) << s.error().message;
      ASSERT_TRUE(s.value()) << "mode " << static_cast<int>(mode);
      auto v = r.next();
      ASSERT_TRUE(v.has_value() && v.value().has_value()) << "mode " << static_cast<int>(mode);
      const auto got = v.value()->bytes();
      EXPECT_EQ(bytes(got.begin(), got.end()), f.objects[1024]) << "mode " << static_cast<int>(mode);
    }
  }
}
