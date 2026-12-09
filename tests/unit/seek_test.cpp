// Seeking by time through the public API (docs/format-notes.md §15, §16):
// the seek key (bit 0 of the flags: 10-microsecond units, the product taken
// modulo 2^64; any other flags: nanoseconds; the header version ignored),
// objects shorter than 32 bytes never a target, the first object in file
// order whose key is at or after the target, the seek index and its
// verification, and the closing tail's objects. Files come from the hand
// assembler; every expected landing is worked by hand in the comments.
#include "blf_builder.hpp"
#include "failing_sink.hpp"
#include "seek_file.hpp"
#include "tail_file.hpp"

#include <blfx/error.hpp>
#include <blfx/file_info.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using blfx::errc;
using blfx::reader;
using blfx::reader_options;
using blfx::seek_options;
using blfx::tail_status;
using blfx::test::index_object;
using blfx::test::index_point;
using blfx::test::indexed_file;
using blfx::test::ns_object;
using blfx::test::one_container_file;
using blfx::test::timed_object;
using bytes = std::vector<std::byte>;

constexpr std::uint64_t ms = 1000000;
constexpr std::uint64_t max64 = std::numeric_limits<std::uint64_t>::max();

reader open(const bytes& file, reader_options o = {}) {
  auto r = reader::open(blfx::make_memory_source(file), o);
  EXPECT_TRUE(r.has_value()) << (r.has_value() ? "" : r.error().message);
  return std::move(r).value();
}

bytes bytes_of(std::span<const std::byte> s) { return {s.begin(), s.end()}; }

// The object next() gives now (empty at the end); an error fails the test.
std::optional<bytes> next_object(reader& r) {
  auto v = r.next();
  EXPECT_TRUE(v.has_value()) << (v.has_value() ? "" : v.error().message);
  if (!v.has_value() || !v.value().has_value()) {
    return std::nullopt;
  }
  return bytes_of(v.value()->bytes());
}

// Every object next() gives until the end.
std::vector<bytes> rest_of(reader& r) {
  std::vector<bytes> out;
  while (auto o = next_object(r)) {
    out.push_back(*o);
  }
  return out;
}

// A fresh reader seeks to `target`: the object it lands on (the next
// next() gives it), or empty for false (then next() gives the end too).
std::optional<bytes> lands(const bytes& file, std::uint64_t target, reader_options o = {}, seek_options so = {}) {
  reader r = open(file, o);
  auto s = r.seek_time(target, so);
  EXPECT_TRUE(s.has_value()) << (s.has_value() ? "" : s.error().message);
  if (!s.has_value()) {
    return std::nullopt;
  }
  auto got = next_object(r);
  EXPECT_EQ(s.value(), got.has_value()) << "seek_time's result and the next object disagree";
  return got;
}

void expect_lands(const bytes& file, const std::vector<std::uint64_t>& targets, const std::optional<bytes>& want,
                  const char* what) {
  for (const std::uint64_t t : targets) {
    SCOPED_TRACE(::testing::Message() << what << ", target " << t);
    EXPECT_EQ(lands(file, t), want);
  }
}

// 2^64 / 10000 + 1: its x 10000 product is 2^64 + 8384, so its key wraps to
// 8384 (format-notes §16).
constexpr std::uint64_t overflow_raw = 1844674407370956;

}  // namespace

// S16 (16 bytes), A (flags 2, 1 ms), OVF (flags 1, raw 2^64 / 10000 + 1,
// key 8384), S24 (24 bytes), B (flags 2, 2 ms). Target 0: S16 has no key, A's
// 1000000 >= 0 -> A. 1.5 ms: A's 1000000 < 1500000, OVF's 8384 < 1500000,
// S24 keyless, B's 2000000 -> B. 3 ms: nothing reaches it -> false.
TEST(Seek, KeylessAndOverflowFile) {
  const bytes s16 = blfx::test::make_object(86, 16, 11);
  const bytes a = ns_object(1 * ms, 12);
  const bytes ovf = timed_object(1, overflow_raw, 13);
  const bytes s24 = timed_object(2, 0, 14, 24);
  const bytes b = ns_object(2 * ms, 15);
  const bytes file = one_container_file({s16, a, ovf, s24, b});
  EXPECT_EQ(lands(file, 0), a);
  EXPECT_EQ(lands(file, 1500000), b);
  EXPECT_EQ(lands(file, 3 * ms), std::nullopt);
}

// The five files of wrapping keys (format-notes §16), every object 56
// bytes, header version 1, one stored container, no index; OV = flags 1,
// raw 2^64 / 10000 + 1, key (2^64 + 8384) mod 2^64 = 8384.
TEST(Seek, WrappingKeyCases) {
  const bytes ov = timed_object(1, overflow_raw, 20);
  {
    // (a) [A 1 ms][OV][C 5 ms]: up to 1000000, A comes first; above it A is
    // below the target and so is OV (8384), C's 5000000 is reached up to
    // 5000000; above that nothing.
    const bytes a = ns_object(1 * ms, 21);
    const bytes c = ns_object(5 * ms, 22);
    const bytes file = one_container_file({a, ov, c});
    expect_lands(file, {0, 8383, 8384, 8385, 1000000}, a, "(a) A");
    expect_lands(file, {1000001, 2000000, 5000000}, c, "(a) C");
    expect_lands(file, {6000000, max64 - 1, max64}, std::nullopt, "(a) none");
  }
  {
    // (b) [OV][A 1 ms][B 2 ms]: OV's 8384 serves targets up to 8384; then A
    // up to 1000000, B up to 2000000, then nothing.
    const bytes a = ns_object(1 * ms, 23);
    const bytes b = ns_object(2 * ms, 24);
    const bytes file = one_container_file({ov, a, b});
    expect_lands(file, {0, 5000, 8384}, ov, "(b) OV");
    expect_lands(file, {8385, 10000, 1000000}, a, "(b) A");
    expect_lands(file, {1500000, 2000000}, b, "(b) B");
    expect_lands(file, {2000001, max64}, std::nullopt, "(b) none");
    // On OV, the C++ header keeps no ns value (the product does not fit),
    // while the seek compared the wrapped key.
    reader r = open(file);
    ASSERT_TRUE(r.seek_time(5000).value());
    const auto h = r.peek();
    ASSERT_TRUE(h.has_value() && h.value().has_value());
    EXPECT_EQ(h.value()->timestamp, overflow_raw);
    EXPECT_EQ(h.value()->timestamp_ns(), std::nullopt);
  }
  {
    // (c) X: flags 1, raw 1844674407370955, key 18446744073709550000
    // (no overflow).
    const bytes x = timed_object(1, 1844674407370955, 25);
    const bytes file = one_container_file({ns_object(1 * ms, 26), x, ns_object(5 * ms, 27)});
    expect_lands(file, {2000000, 6000000, 18446744073709550000u}, x, "(c) X");
    expect_lands(file, {18446744073709550001u, max64}, std::nullopt, "(c) none");
  }
  {
    // (d) Y: flags 1, raw 2^64 - 1, key (2^64 - 1) x 10000 mod 2^64 =
    // 2^64 - 10000 = 18446744073709541616.
    const bytes first = ns_object(1 * ms, 28);
    const bytes y = timed_object(1, max64, 29);
    const bytes file = one_container_file({first, y, ns_object(5 * ms, 30)});
    expect_lands(file, {0, 1000000}, first, "(d) 1 ms");
    expect_lands(file, {2000000, 6000000, 18446744073709541615u, 18446744073709541616u}, y, "(d) Y");
    expect_lands(file, {max64}, std::nullopt, "(d) none");
  }
  {
    // (e) Z: flags 2, raw 2^64 - 1: its key is the raw value, at or after
    // every target.
    const bytes z = timed_object(2, max64, 31);
    const bytes file = one_container_file({ns_object(1 * ms, 32), z, ns_object(5 * ms, 33)});
    expect_lands(file, {2000000, max64 - 1, max64}, z, "(e) Z");
  }
}

// [1 ms, flags 2][24 bytes, flags 1][5 ms, flags 2], target 2 ms: the
// 24-byte object has no key (it holds no timestamp), so the 5-ms object.
TEST(Seek, ShortObjectNeverTarget) {
  const bytes first = ns_object(1 * ms, 40);
  const bytes short_one = timed_object(1, 0, 41, 24);
  const bytes last = ns_object(5 * ms, 42);
  const bytes file = one_container_file({first, short_one, last});
  EXPECT_EQ(lands(file, 2 * ms), last);
  EXPECT_EQ(lands(file, 1 * ms), first);
}

// For each case object (raw timestamp 2000000) in a file 1 ms / case /
// 3 ms (flags 2): flags with bit 0 (1, 3, 0xFFFFFFFF) give 20 s; any other
// flags (2, 0, 4, 0x80000002) give 2 ms; a 16- or 24-byte object has no
// key; header versions 0, 4 and 0xFFFF (flags 2) are ignored, the key is
// 2 ms.
TEST(Seek, FlagAndHeaderCaseFiles) {
  const bytes first = ns_object(1 * ms, 50);
  const bytes last = ns_object(3 * ms, 51);
  const std::vector<std::uint64_t> targets{0, 1500000, 2 * ms, 2500000, 3 * ms, 19000 * ms, 21000 * ms};
  const auto check = [&](const bytes& case_object, const std::vector<std::optional<bytes>>& want, const char* what) {
    const bytes file = one_container_file({first, case_object, last});
    for (std::size_t i = 0; i < targets.size(); ++i) {
      SCOPED_TRACE(::testing::Message() << what << ", target " << targets[i]);
      EXPECT_EQ(lands(file, targets[i]), want[i]);
    }
  };
  for (const std::uint32_t flags : {2u, 0u, 4u, 0x80000002u}) {
    const bytes c = timed_object(flags, 2 * ms, 52);
    check(c, {first, c, c, last, last, std::nullopt, std::nullopt}, "ns-like flags");
  }
  for (const std::uint32_t flags : {1u, 3u, 0xFFFFFFFFu}) {
    const bytes c = timed_object(flags, 2 * ms, 53);
    check(c, {first, c, c, c, c, c, std::nullopt}, "10-us flags");
  }
  for (const std::uint32_t size : {16u, 24u}) {
    const bytes c = timed_object(2, 2 * ms, 54, size);
    check(c, {first, last, last, last, last, std::nullopt, std::nullopt}, "short object");
  }
  for (const std::uint32_t version : {0u, 4u, 0xFFFFu}) {
    bytes c = timed_object(2, 2 * ms, 55);
    blfx::test::put_field(c, 6, version, 2);
    check(c, {first, c, c, last, last, std::nullopt, std::nullopt}, "header version");
  }
}

// Read 1 ms and 2 ms, peek the 3-ms object, seek to 2 ms: the seek starts
// again from the first object and lands on the 2-ms object; the next peek
// names it, not the 3-ms object peeked before.
TEST(Seek, DropsPeekedHeader) {
  const bytes a = ns_object(1 * ms, 60);
  const bytes b = ns_object(2 * ms, 61);
  const bytes c = ns_object(3 * ms, 62);
  reader r = open(one_container_file({a, b, c}));
  EXPECT_EQ(next_object(r), a);
  EXPECT_EQ(next_object(r), b);
  const auto before = r.peek();
  ASSERT_TRUE(before.has_value() && before.value().has_value());
  EXPECT_EQ(before.value()->timestamp, 3 * ms);
  ASSERT_TRUE(r.seek_time(2 * ms).value());
  const auto after = r.peek();
  ASSERT_TRUE(after.has_value() && after.value().has_value());
  EXPECT_EQ(after.value()->timestamp, 2 * ms);
  EXPECT_EQ(next_object(r), b);
  EXPECT_EQ(next_object(r), c);
}

// A target after every key: false, and peek() and next() give the end.
TEST(Seek, PastEndReturnsFalse) {
  reader r = open(one_container_file({ns_object(1 * ms, 63), ns_object(2 * ms, 64)}));
  auto s = r.seek_time(2 * ms + 1);
  ASSERT_TRUE(s.has_value());
  EXPECT_FALSE(s.value());
  const auto h = r.peek();
  ASSERT_TRUE(h.has_value());
  EXPECT_FALSE(h.value().has_value());
  EXPECT_EQ(next_object(r), std::nullopt);
}

// A seek, then rewind(): back to the first object. Objects passed over by
// the seek are not counted in objects_read; those next() returns are.
TEST(Seek, RewindAfterSeek) {
  const bytes a = ns_object(1 * ms, 65);
  const bytes b = ns_object(2 * ms, 66);
  const bytes c = ns_object(3 * ms, 67);
  reader r = open(one_container_file({a, b, c}));
  ASSERT_TRUE(r.seek_time(3 * ms).value());
  EXPECT_EQ(r.info().objects_read, 0u);
  EXPECT_EQ(next_object(r), c);
  EXPECT_EQ(r.info().objects_read, 1u);
  ASSERT_TRUE(r.rewind().has_value());
  EXPECT_EQ(rest_of(r), (std::vector<bytes>{a, b, c}));
  EXPECT_EQ(r.info().objects_read, 4u);
  // And a seek after reading to the end goes back too.
  ASSERT_TRUE(r.seek_time(2 * ms).value());
  EXPECT_EQ(rest_of(r), (std::vector<bytes>{b, c}));
}

TEST(Seek, MovedFromReader) {
  reader r = open(one_container_file({ns_object(1 * ms, 68)}));
  reader other = std::move(r);
  auto s = r.seek_time(0);  // NOLINT(bugprone-use-after-move): the moved-from state is under test
  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().code, errc::invalid_state);
  EXPECT_TRUE(other.seek_time(0).value());
}

// Strict mode: a damaged object (signature "XOBJ") met by the seek is its
// error, the reader then at its end. Recovery mode passes over it: the
// search finds the 3-ms object, and the seek lands as on an undamaged file.
TEST(Seek, DamageStrictErrorRecoverPassesOver) {
  blfx::test::object_options bad;
  bad.signature = "XOBJ";
  const bytes a = ns_object(1 * ms, 70);
  const bytes c = ns_object(3 * ms, 71);
  const bytes e = ns_object(5 * ms, 72);
  const bytes file = one_container_file({a, blfx::test::make_object(86, 56, 73, bad), c, e});
  {
    reader r = open(file);
    auto s = r.seek_time(2 * ms);
    ASSERT_FALSE(s.has_value());
    EXPECT_EQ(s.error().code, errc::corrupt_object);
    EXPECT_FALSE(s.error().index_relative);
    EXPECT_EQ(s.error().object_index, 1u);
    EXPECT_EQ(next_object(r), std::nullopt);
  }
  reader_options o;
  o.recovery = blfx::recovery_mode::recover;
  EXPECT_EQ(lands(file, 2 * ms, o), c);
  EXPECT_EQ(lands(file, 4 * ms, o), e);
  EXPECT_EQ(lands(file, 6 * ms, o), std::nullopt);
}

// --- The seek index ------------------------------------------------------
//
// The index files: 1000 type-86 objects of 56 bytes in containers of 4000
// payload bytes; object i at (i + 1) ms, flags 2, except object 0 at 10 s,
// a key later than every target below. Index entries for objects 0, 100,
// ..., 900, each holding (i + 1) ms: as if object 0 were at 1 ms, so the
// entries are not the running maximum of the keys they should hold
// (docs/format-notes.md §15). The reader follows them as written: a seek to
// 500.5 ms starts at the entry before the first one at or after the target
// (entry 4, object 400; entry 5 holds 501 ms) and lands on object 500
// (501 ms), where a scan from the first object stops at object 0 (10 s >=
// 500.5 ms). So the position tells whether the index was used.
namespace {

struct index_case {
  std::uint32_t flags = 2;
  // The raw timestamp of object i, and its entry's timestamp from the
  // (i + 1)-ms time the entries pretend.
  std::uint64_t (*raw)(std::size_t) = nullptr;
  std::uint64_t (*entry)(std::uint64_t ns) = nullptr;
  int level = 6;
};

std::uint64_t ns_raw(std::size_t i) { return i == 0 ? 10000 * ms : (i + 1) * ms; }
std::uint64_t us10_raw(std::size_t i) { return i == 0 ? 1000000 : (i + 1) * 100; }  // x 10000: as ns_raw
std::uint64_t entry_ns(std::uint64_t ns) { return ns; }
std::uint64_t entry_div10000(std::uint64_t ns) { return ns / 10000; }

indexed_file make_index_file(const index_case& c, bool object0_late = true,
                             const std::function<void(std::vector<index_point>&, const indexed_file&)>& edit = {}) {
  std::vector<bytes> data;
  for (std::size_t i = 0; i < 1000; ++i) {
    std::uint64_t raw = c.raw(i);
    if (i == 0 && !object0_late) {
      raw = c.raw(1) / 2;  // 1 ms, or 100 x 10 us: before every other object
    }
    data.push_back(timed_object(c.flags, raw, static_cast<std::uint32_t>(i + 100)));
  }
  indexed_file f(std::move(data), 4000, c.level);
  std::vector<index_point> entries;
  for (std::size_t i = 0; i < 1000; i += 100) {
    entries.push_back(f.point(i, c.entry((i + 1) * ms)));
  }
  if (edit) {
    edit(entries, f);
  }
  f.close({index_object(entries), blfx::test::tail_v1_object()});
  return f;
}

}  // namespace

TEST(Seek, IndexUsedWhenValid) {
  const indexed_file f = make_index_file({2, ns_raw, entry_ns});
  reader r = open(f.bytes());
  EXPECT_EQ(r.info().tail, tail_status::valid);
  EXPECT_TRUE(r.tail().index_decoded());
  ASSERT_TRUE(r.seek_time(500500000).value());
  EXPECT_EQ(next_object(r), f.objects[500]);
  // Again, from the entries already checked, and further on.
  ASSERT_TRUE(r.seek_time(950500000).value());
  EXPECT_EQ(next_object(r), f.objects[950]);
  // 50 ms: entry 1 (101 ms) is the first at or after it, so the seek starts
  // at entry 0 (object 0, 10 s) and lands there.
  ASSERT_TRUE(r.seek_time(50 * ms).value());
  EXPECT_EQ(next_object(r), f.objects[0]);
  // 1 ms: entry 0 (1 ms) is already at or after it, so the scan starts at
  // the first object.
  ASSERT_TRUE(r.seek_time(1 * ms).value());
  EXPECT_EQ(next_object(r), f.objects[0]);
  // Past the end: no entry at or after it, so the seek starts at the last
  // entry (object 900) and finds nothing.
  EXPECT_FALSE(r.seek_time(20000 * ms).value());
  EXPECT_EQ(next_object(r), std::nullopt);
}

// Entry timestamps are in nanoseconds whatever the objects' flags
// (docs/format-notes.md §15): in a file of 10-microsecond objects (flags 1,
// raw (i + 1) x 100) entries holding ns are used as in the ns file. Entries
// holding the raw values instead are all below 500.5 ms read as ns: the
// seek starts at the last entry (object 900) and lands there (901 ms), the
// index followed as written.
TEST(Seek, IndexTimestampsAreNanoseconds) {
  EXPECT_EQ(lands(make_index_file({1, us10_raw, entry_ns}).bytes(), 500500000),
            make_index_file({1, us10_raw, entry_ns}).objects[500]);
  const indexed_file raw = make_index_file({1, us10_raw, entry_div10000});
  EXPECT_EQ(lands(raw.bytes(), 500500000), raw.objects[900]);
  EXPECT_EQ(lands(raw.bytes(), 500500000, {}, seek_options{true}), raw.objects[0]);
}

// An entry that is not at a container boundary is never used: a seek that
// picks it scans from the first object (object 0), every time it picks it,
// while seeks that pick other entries still use them.
TEST(Seek, IndexInvalidEntryFallsBackToLinear) {
  // Entry 4 (object 400): its container offset one byte on.
  const indexed_file f = make_index_file({2, ns_raw, entry_ns}, true,
                                         [](std::vector<index_point>& e, const indexed_file&) {
                                           ++e[4].container_offset;
                                         });
  reader r = open(f.bytes());
  EXPECT_TRUE(r.tail().index_decoded());
  ASSERT_TRUE(r.seek_time(500500000).value());
  EXPECT_EQ(next_object(r), f.objects[0]);
  ASSERT_TRUE(r.seek_time(950500000).value());
  EXPECT_EQ(next_object(r), f.objects[950]);
  ASSERT_TRUE(r.seek_time(450500000).value());
  EXPECT_EQ(next_object(r), f.objects[0]);
  ASSERT_TRUE(r.seek_time(350500000).value());
  EXPECT_EQ(next_object(r), f.objects[350]);
  EXPECT_EQ(lands(f.bytes(), 500500000, {}, seek_options{true}), f.objects[0]);
}

TEST(Seek, ExactForcesLinear) {
  const indexed_file f = make_index_file({2, ns_raw, entry_ns});
  reader r = open(f.bytes());
  ASSERT_TRUE(r.seek_time(500500000, seek_options{true}).value());
  EXPECT_EQ(next_object(r), f.objects[0]);
  ASSERT_TRUE(r.seek_time(500500000).value());
  EXPECT_EQ(next_object(r), f.objects[500]);
}

// An index whose timestamps are not the running maximum of the keys
// (object 0 at 10 s, entries as if it were at 1 ms) makes the seek skip
// object 0; exact finds it. In the same file with object 0 at 1 ms the
// entries are honest and both give object 500.
TEST(Seek, DishonestIndexCaveat) {
  const indexed_file late = make_index_file({2, ns_raw, entry_ns});
  EXPECT_EQ(lands(late.bytes(), 500500000), late.objects[500]);
  EXPECT_EQ(lands(late.bytes(), 500500000, {}, seek_options{true}), late.objects[0]);
  const indexed_file sorted = make_index_file({2, ns_raw, entry_ns}, false);
  EXPECT_EQ(lands(sorted.bytes(), 500500000), sorted.objects[500]);
  EXPECT_EQ(lands(sorted.bytes(), 500500000, {}, seek_options{true}), sorted.objects[500]);
}

// Object 650's signature is damaged. After a seek that started at the entry
// for object 400, the error names object 650 as 250 objects after that
// entry's object, flagged index_relative; after rewind() it is object 650.
TEST(Seek, ErrorAfterIndexSeekIsIndexRelative) {
  std::vector<bytes> data;
  for (std::size_t i = 0; i < 1000; ++i) {
    data.push_back(timed_object(2, (i + 1) * ms, static_cast<std::uint32_t>(i + 100)));
  }
  data[650][0] = std::byte{'X'};
  indexed_file f(std::move(data), 4000, 6);
  std::vector<index_point> entries;
  for (std::size_t i = 0; i < 1000; i += 100) {
    entries.push_back(f.point(i, (i + 1) * ms));
  }
  f.close({index_object(entries), blfx::test::tail_v1_object()});

  reader r = open(f.bytes());
  ASSERT_TRUE(r.seek_time(500500000).value());
  EXPECT_EQ(next_object(r), f.objects[500]);
  blfx::error err;
  for (;;) {
    auto v = r.next();
    if (!v.has_value()) {
      err = v.error();
      break;
    }
    ASSERT_TRUE(v.value().has_value());
  }
  EXPECT_EQ(err.code, errc::corrupt_object);
  EXPECT_TRUE(err.index_relative);
  EXPECT_EQ(err.object_index, 250u);
  EXPECT_EQ(err.file_offset, f.container_of[650]);
  // The seek's own error: from the entry for object 600 (entry 7, 701 ms,
  // is the first at or after 700.5 ms) to object 650.
  auto s = r.seek_time(700500000);
  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().code, errc::corrupt_object);
  EXPECT_TRUE(s.error().index_relative);
  EXPECT_EQ(s.error().object_index, 50u);
  // After rewind() the index is absolute again.
  ASSERT_TRUE(r.rewind().has_value());
  for (;;) {
    auto v = r.next();
    if (!v.has_value()) {
      err = v.error();
      break;
    }
    ASSERT_TRUE(v.value().has_value());
  }
  EXPECT_FALSE(err.index_relative);
  EXPECT_EQ(err.object_index, 650u);
  // And after an exact seek.
  auto e = r.seek_time(700500000, seek_options{true});
  ASSERT_FALSE(e.has_value());
  EXPECT_FALSE(e.error().index_relative);
  EXPECT_EQ(e.error().object_index, 650u);
}

// The entry for object 400 names a 24-byte object (it replaces object 400):
// it has no key. blfx's choice (the library's handling of a short entry
// object was not observed), consistent with following every readable
// entry: the seek starts there, passes over it and lands on object 500.
TEST(Seek, EntryOnKeylessObjectIsFollowed) {
  std::vector<bytes> data;
  for (std::size_t i = 0; i < 1000; ++i) {
    data.push_back(i == 400 ? timed_object(2, 0, 9, 24) : timed_object(2, ns_raw(i), static_cast<std::uint32_t>(i + 100)));
  }
  indexed_file f(std::move(data), 4000, 6);
  std::vector<index_point> entries;
  for (std::size_t i = 0; i < 1000; i += 100) {
    entries.push_back(f.point(i, (i + 1) * ms));
  }
  f.close({index_object(entries), blfx::test::tail_v1_object()});
  EXPECT_EQ(lands(f.bytes(), 500500000), f.objects[500]);
}

// --- The closing tail ----------------------------------------------------
//
// The standard closed file (tests/support/tail_file.hpp: five data objects
// at 1..5 ms) with its two type-115 objects at 10 ms (60 bytes each, so
// neither is a seek index) and the two comment attributes (time stamp 0,
// key 0).
namespace {

struct timed_tail {
  bytes t0, t1;
  blfx::test::tail_file file;
};

timed_tail make_timed_tail() {
  blfx::test::object_options o;
  o.timestamp = 10 * ms;
  o.object_version = 0;
  bytes t0 = blfx::test::make_object(115, 60, 7, o);
  o.object_version = 1;
  bytes t1 = blfx::test::make_object(115, 60, 8, o);
  blfx::test::tail_file_options to;
  to.tail_payload = t0;
  to.tail_payload->insert(to.tail_payload->end(), t1.begin(), t1.end());
  return timed_tail{t0, t1, blfx::test::tail_file(to)};
}

}  // namespace

// The tail's objects are compared only when next() returns them
// (return_tail_objects). Without the option a 6-ms seek finds nothing; with
// it, the tail's first object (10 ms) is the target, and next() goes on
// with the rest of the tail and the attributes; a seek past 10 ms gives
// false, and the next next() is the end, in both settings.
TEST(Seek, TailObjectsComparedOnlyWhenServed) {
  const timed_tail t = make_timed_tail();
  const auto& f = t.file;
  {
    reader r = open(f.bytes());
    ASSERT_EQ(r.info().tail, tail_status::valid);
    EXPECT_FALSE(r.tail().index_decoded());
    EXPECT_FALSE(r.seek_time(6 * ms).value());
    EXPECT_EQ(next_object(r), std::nullopt);
    ASSERT_TRUE(r.seek_time(5 * ms).value());
    EXPECT_EQ(rest_of(r), (std::vector<bytes>{f.data[4]}));
    EXPECT_EQ(r.info().tail, tail_status::valid);
  }
  reader_options o;
  o.return_tail_objects = true;
  {
    reader r = open(f.bytes(), o);
    ASSERT_TRUE(r.seek_time(6 * ms).value());
    const auto h = r.peek();
    ASSERT_TRUE(h.has_value() && h.value().has_value());
    EXPECT_EQ(h.value()->object_type_raw, 115u);
    EXPECT_EQ(rest_of(r), (std::vector<bytes>{t.t0, t.t1, f.attributes[0], f.attributes[1]}));
    EXPECT_EQ(r.info().objects_read, 0u);  // tail objects are not counted
    EXPECT_FALSE(r.seek_time(10 * ms + 1).value());
    EXPECT_EQ(next_object(r), std::nullopt);
    const auto end = r.peek();
    ASSERT_TRUE(end.has_value());
    EXPECT_FALSE(end.value().has_value());
    // rewind() after a seek onto the tail: the data first again.
    ASSERT_TRUE(r.seek_time(10 * ms).value());
    ASSERT_TRUE(r.rewind().has_value());
    std::vector<bytes> all = f.data;
    all.insert(all.end(), {t.t0, t.t1, f.attributes[0], f.attributes[1]});
    EXPECT_EQ(rest_of(r), all);
    EXPECT_EQ(r.info().tail, tail_status::valid);
  }
}

// A seek while next() is serving the tail's objects: positioned anew (the
// data's first object for 0, the tail's objects again after the data; the
// tail's first object for 10 ms).
TEST(Seek, SeekWhileServingTailObjects) {
  const timed_tail t = make_timed_tail();
  const auto& f = t.file;
  reader_options o;
  o.return_tail_objects = true;
  reader r = open(f.bytes(), o);
  for (std::size_t i = 0; i < 5; ++i) {
    EXPECT_EQ(next_object(r), f.data[i]);
  }
  EXPECT_EQ(next_object(r), t.t0);
  EXPECT_EQ(next_object(r), t.t1);
  ASSERT_TRUE(r.seek_time(0).value());
  std::vector<bytes> all = f.data;
  all.insert(all.end(), {t.t0, t.t1, f.attributes[0], f.attributes[1]});
  EXPECT_EQ(rest_of(r), all);
  ASSERT_TRUE(r.seek_time(10 * ms).value());
  EXPECT_EQ(next_object(r), t.t0);
}

// A claim that falls during a seek (format-notes §15). Data objects at 1, 2
// and 3 ms (container A: the first two; container B: the third, then the
// first 32 bytes of D), D (type 200, 88 bytes, 4 ms) whose last 56 bytes are
// the tail container's one type-115 object T, then two attributes (key 0).
// Every check passes at open, but D comes back whole read on past 0x48: the
// claim falls. Reference: the same file with 0x48..0x57 zeroed, read whole.
// For every target, mode and option, a fresh reader's seek and the objects
// after it equal the reference's.
namespace {

struct falling_file {
  bytes bytes_claimed, bytes_unclaimed;
  bytes d;
};

falling_file make_falling(const std::vector<bytes>& data, const bytes& t, std::uint64_t d_ns) {
  blfx::test::object_options od;
  od.timestamp = d_ns;
  bytes d = blfx::test::make_object(200, static_cast<std::uint32_t>(32 + t.size()), 4, od);
  std::copy(t.begin(), t.end(), d.begin() + 32);
  blfx::test::blf_builder b;
  bytes a;
  blfx::test::append(a, data[0]);
  blfx::test::append(a, data[1]);
  bytes last;
  blfx::test::append(last, data[2]);
  last.insert(last.end(), d.begin(), d.begin() + 32);
  b.container(a);
  b.container(last);
  b.add_tail_container(t);
  const auto a1 = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string_view(u"N1\0X1\0", 6)));
  const auto a2 = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string_view(u"AB\0C\0", 5)));
  bytes fp;
  blfx::test::append(fp, a1);
  blfx::test::append(fp, a2, 2);
  b.add_final_container(fp);
  b.set_tail_pointers();
  falling_file out{b.bytes(), b.bytes(), d};
  std::fill(out.bytes_unclaimed.begin() + 0x48, out.bytes_unclaimed.begin() + 0x58, std::byte{0});
  return out;
}

struct after_seek {
  bool ok = false;
  bool positioned = false;
  std::vector<bytes> rest;
  bool operator==(const after_seek&) const = default;
};

after_seek seek_and_read(reader& r, std::uint64_t target, seek_options so = {}) {
  after_seek out;
  auto s = r.seek_time(target, so);
  out.ok = s.has_value();
  out.positioned = s.has_value() && s.value();
  if (out.ok) {
    out.rest = rest_of(r);
  }
  return out;
}

}  // namespace

TEST(Seek, ClaimFallingDuringSeek) {
  blfx::test::object_options tv;
  tv.object_version = 0;
  const bytes t = blfx::test::make_object(115, 56, 7, tv);
  const std::vector<bytes> data{ns_object(1 * ms, 80), ns_object(2 * ms, 81), ns_object(3 * ms, 82)};
  const falling_file s = make_falling(data, t, 4 * ms);
  for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
    for (const bool with_tail : {false, true}) {
      reader_options o;
      o.recovery = mode;
      o.return_tail_objects = with_tail;
      for (const std::uint64_t target : std::vector<std::uint64_t>{0, 1 * ms, 2500000, 3 * ms + 1, 4 * ms, 4 * ms + 1, max64}) {
        SCOPED_TRACE(::testing::Message() << "mode " << static_cast<int>(mode) << " return_tail_objects "
                                          << with_tail << " target " << target);
        reader reference = open(s.bytes_unclaimed, o);
        EXPECT_EQ(reference.info().tail, tail_status::none);
        reader r = open(s.bytes_claimed, o);
        EXPECT_EQ(r.info().tail, tail_status::valid);
        const after_seek want = seek_and_read(reference, target);
        EXPECT_TRUE(want.ok);
        EXPECT_EQ(seek_and_read(r, target), want);
        EXPECT_EQ(r.info().tail, tail_status::not_a_boundary);  // the read went past D
        // After the fall, a seek compares the whole file, as the reference.
        for (const std::uint64_t again : {std::uint64_t{0}, 4 * ms, 4 * ms + 1}) {
          EXPECT_EQ(seek_and_read(r, again), seek_and_read(reference, again)) << "again " << again;
        }
      }
      // A seek that stops before D leaves the claim standing.
      reader r = open(s.bytes_claimed, o);
      ASSERT_TRUE(r.seek_time(3 * ms).value());
      EXPECT_EQ(r.info().tail, tail_status::valid);
      // A seek that reaches D makes it fall, and lands on D, whole.
      ASSERT_TRUE(r.seek_time(4 * ms).value());
      EXPECT_EQ(r.info().tail, tail_status::not_a_boundary);
      EXPECT_EQ(next_object(r), s.d);
    }
  }
}

// The same layout with T a seek index whose one entry names the 2-ms
// object, and the first object at 10 s. A 3.5-ms seek starts at that entry,
// passes the 3-ms object and meets D, which would make the claim fall. A
// read that started at an entry never decides the claim: the index is not
// used again and the seek is made from the first object, whose read makes
// the claim fall and lands on the 10-s object over the whole file, as the
// reference.
TEST(Seek, ClaimFallingDuringIndexSeekRescans) {
  const std::vector<bytes> data{ns_object(10000 * ms, 83), ns_object(2 * ms, 84), ns_object(3 * ms, 85)};
  // The entry: the 2-ms object starts 56 bytes into container A, the first
  // container (at 144).
  const bytes t = index_object({index_point{2 * ms, 144, 56, 0}});
  const falling_file s = make_falling(data, t, 4 * ms);
  for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
    for (const bool with_tail : {false, true}) {
      SCOPED_TRACE(::testing::Message() << "mode " << static_cast<int>(mode) << " return_tail_objects " << with_tail);
      reader_options o;
      o.recovery = mode;
      o.return_tail_objects = with_tail;
      reader r = open(s.bytes_claimed, o);
      EXPECT_EQ(r.info().tail, tail_status::valid);
      EXPECT_TRUE(r.tail().index_decoded());
      reader reference = open(s.bytes_unclaimed, o);
      const after_seek want = seek_and_read(reference, 3500000);
      ASSERT_TRUE(want.positioned);
      EXPECT_EQ(want.rest.front(), data[0]);
      EXPECT_EQ(seek_and_read(r, 3500000), want);
      EXPECT_EQ(r.info().tail, tail_status::not_a_boundary);
      EXPECT_FALSE(r.tail().index_decoded());
      // The index is not used after the fall either.
      EXPECT_EQ(seek_and_read(r, 3500000), seek_and_read(reference, 3500000));
    }
  }
}

// return_tail_objects with an index: next() serves the tail's first object
// (the index object itself), then a seek that starts at an index entry
// lands on object 500; the tail's objects follow the data again from the
// first one.
TEST(Seek, IndexSeekWhileServingTailObjects) {
  const indexed_file f = make_index_file({2, ns_raw, entry_ns});
  reader_options o;
  o.return_tail_objects = true;
  reader r = open(f.bytes(), o);
  ASSERT_TRUE(r.tail().index_decoded());
  ASSERT_EQ(r.tail().objects().size(), 2u);
  for (std::size_t i = 0; i < f.objects.size(); ++i) {
    ASSERT_EQ(next_object(r), f.objects[i]);
  }
  const auto first_tail = next_object(r);
  ASSERT_TRUE(first_tail.has_value());
  EXPECT_EQ(first_tail->at(12), std::byte{115});
  ASSERT_TRUE(r.seek_time(500500000).value());
  const std::vector<bytes> rest = rest_of(r);
  ASSERT_EQ(rest.size(), 500u + 2u);
  EXPECT_EQ(rest.front(), f.objects[500]);
  EXPECT_EQ(rest[500], *first_tail);
}

// --- The object a seek lands on -------------------------------------------
//
// A (1 ms, 56 bytes), B (2 ms, 120 bytes) and C (3 ms, 56 bytes) in one
// stream: container 1 holds A and B's first 60 bytes, container 2 the rest
// of B with a damaged signature ("XOBJ"), container 3 (when present) C. A
// 1.5-ms seek passes A and lands on B, whose body runs into the damaged
// container. The seek reads B whole before it returns (format-notes §16):
// strict mode returns the error next() would return, the reader then where
// next() leaves it; recovery mode passes the damage over and goes on to C,
// or finds nothing when C is absent.
namespace {

bytes landing_damage_file(bool with_c) {
  const bytes a = ns_object(1 * ms, 90);
  const bytes b = timed_object(2, 2 * ms, 91, 120);
  const bytes c = ns_object(3 * ms, 92);
  bytes stream;
  blfx::test::append(stream, a);
  blfx::test::append(stream, b);
  blfx::test::append(stream, c);
  blfx::test::blf_builder bld;
  bld.container(std::span<const std::byte>(stream.data(), 56 + 60));
  blfx::test::container_options bad;
  bad.signature = "XOBJ";
  bld.container(std::span<const std::byte>(stream.data() + 116, 60), bad);
  if (with_c) {
    bld.container(std::span<const std::byte>(stream.data() + 176, c.size()));
  }
  return bld.bytes();
}

bool same_error(const blfx::error& a, const blfx::error& b) {
  return a.code == b.code && a.file_offset == b.file_offset && a.stream_offset == b.stream_offset &&
         a.object_index == b.object_index && a.index_relative == b.index_relative && a.message == b.message;
}

}  // namespace

TEST(Seek, LandingObjectReadWhole) {
  for (const bool with_c : {false, true}) {
    SCOPED_TRACE(::testing::Message() << "C present " << with_c);
    const bytes file = landing_damage_file(with_c);
    // Strict: next() after A gives B's error, then the end.
    reader reference = open(file);
    ASSERT_TRUE(next_object(reference).has_value());
    auto want = reference.next();
    ASSERT_FALSE(want.has_value());
    const auto after_reference = reference.next();
    reader r = open(file);
    auto s = r.seek_time(1500000);
    ASSERT_FALSE(s.has_value());
    EXPECT_TRUE(same_error(s.error(), want.error())) << s.error().message << " / " << want.error().message;
    const auto after = r.next();
    ASSERT_EQ(after.has_value(), after_reference.has_value());
    if (after.has_value()) {
      EXPECT_EQ(after.value().has_value(), after_reference.value().has_value());
    }
    EXPECT_EQ(r.info().objects_read, 0u);
    // Recovery mode: the damage is passed over.
    reader_options o;
    o.recovery = blfx::recovery_mode::recover;
    reader rr = open(file, o);
    auto sr = rr.seek_time(1500000);
    ASSERT_TRUE(sr.has_value()) << sr.error().message;
    EXPECT_EQ(sr.value(), with_c);
    const auto p = rr.peek();
    ASSERT_TRUE(p.has_value());
    EXPECT_EQ(p.value().has_value(), with_c);
    EXPECT_EQ(rest_of(rr), with_c ? std::vector<bytes>{ns_object(3 * ms, 92)} : std::vector<bytes>{});
  }
}

// --- The pick: an entry equal to the target is at or after it --------------
//
// Objects 0..9 with keys 1, 2, 2, 2, 2, 2, 2, 3, 3, 4 ms in stored
// containers of 120 payload bytes; entries name objects 2, 4 and 6 (2 ms)
// and 8 (3 ms). A 2-ms target: entry 0 (2 ms) is already at or after it,
// so the scan starts from the first object and lands on object 1, the
// first with key 2 ms. A start at an entry equal to the target (object 6)
// would skip objects 1 to 5.
TEST(Seek, IndexPickEntryEqualToTargetCounts) {
  const std::uint64_t keys[] = {1, 2, 2, 2, 2, 2, 2, 3, 3, 4};
  std::vector<bytes> data;
  for (std::uint32_t i = 0; i < 10; ++i) {
    data.push_back(ns_object(keys[i] * ms, 300 + i));
  }
  indexed_file f(data, 120, 0);
  f.close({index_object({f.point(2, 2 * ms), f.point(4, 2 * ms), f.point(6, 2 * ms), f.point(8, 3 * ms)}),
           blfx::test::tail_v1_object()});
  EXPECT_EQ(lands(f.bytes(), 2 * ms), data[1]);
  // 2 ms + 1: entry 3 (3 ms) is the first at or after it; the scan from
  // entry 2's object (6) lands on object 7 (3 ms), as from the first object.
  EXPECT_EQ(lands(f.bytes(), 2 * ms + 1), data[7]);
  EXPECT_EQ(lands(f.bytes(), 3 * ms), data[7]);
  EXPECT_EQ(lands(f.bytes(), 3 * ms + 1), data[9]);
}

// --- Entries that do not name object boundaries ------------------------------
//
// An entry naming an object nested inside another object's body passes
// every check (format-notes §16): A (1 ms), E (type 86, 2.6 ms) whose body
// is F1 (1.2 ms) then F2 (2.7 ms), B (3 ms); keys in file order 1, 2.6, 3
// never decrease. The entry names F1. A 2.5-ms seek that starts there
// passes F1 and lands on F2, an object of E's body; the exact scan lands on
// E. The index's guarantee holds only for entries that name object
// boundaries; seek_options::exact gives file order from any index.
TEST(Seek, EntryInsideAnObjectBody) {
  const bytes a = ns_object(1 * ms, 401);
  const bytes f1 = timed_object(2, 1200000, 402);
  const bytes f2 = timed_object(2, 2700000, 403);
  blfx::test::object_options eo;
  eo.timestamp = 2600000;
  bytes e = blfx::test::make_object(86, static_cast<std::uint32_t>(32 + f1.size() + f2.size()), 404, eo);
  std::copy(f1.begin(), f1.end(), e.begin() + 32);
  std::copy(f2.begin(), f2.end(), e.begin() + 32 + static_cast<std::ptrdiff_t>(f1.size()));
  const bytes b = ns_object(3 * ms, 405);
  indexed_file f({a, e, b}, 4000, 0);
  index_point p = f.point(1, 1200000);
  p.object_offset += 32;  // F1, inside E
  f.close({index_object({p}), blfx::test::tail_v1_object()});
  for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
    SCOPED_TRACE(::testing::Message() << "mode " << static_cast<int>(mode));
    reader_options o;
    o.recovery = mode;
    reader r = open(f.bytes(), o);
    ASSERT_TRUE(r.seek_time(2500000).value());
    EXPECT_EQ(rest_of(r), (std::vector<bytes>{f2, b}));
    reader x = open(f.bytes(), o);
    ASSERT_TRUE(x.seek_time(2500000, seek_options{true}).value());
    EXPECT_EQ(rest_of(x), (std::vector<bytes>{e, b}));
  }
}

// --- Index-started reads never decide the tail claim ------------------------
//
// A (1 ms), then R (type 86, 2 ms), the last data object, ending at 0x48.
// R's body holds the first bytes of objects that are not in the file's
// object stream: an entry naming one of them starts a stream out of step
// with the file's. Every claim check passes at open, and a read from the
// first object frames A and R and stops at 0x48: the claim stands.
namespace {

struct fake_crossing {
  bytes file;
  bytes r;
  std::vector<bytes> fakes;  // the objects R's body starts, in order
};

// R's body holds `fakes` back to back, the last one cut by R's end after
// `cut` bytes (it runs past 0x48 into the tail container's payload). The
// index's entries both name the first fake object, with its time.
fake_crossing make_fake_crossing(const std::vector<bytes>& fakes, std::size_t cut) {
  std::size_t body = cut;
  for (std::size_t i = 0; i + 1 < fakes.size(); ++i) {
    body += fakes[i].size();
  }
  blfx::test::object_options ro;
  ro.timestamp = 2 * ms;
  bytes r = blfx::test::make_object(86, static_cast<std::uint32_t>(32 + body), 502, ro);
  std::size_t at = 32;
  for (std::size_t i = 0; i < fakes.size(); ++i) {
    const std::size_t n = i + 1 < fakes.size() ? fakes[i].size() : cut;
    std::copy(fakes[i].begin(), fakes[i].begin() + static_cast<std::ptrdiff_t>(n),
              r.begin() + static_cast<std::ptrdiff_t>(at));
    at += n;
  }
  indexed_file f({ns_object(1 * ms, 501), r}, 4000, 0);
  index_point p = f.point(1, blfx::test::read_le(fakes[0], 24, 8));
  p.object_offset += 32;
  f.close({index_object({p, p}), blfx::test::tail_v1_object()});
  return fake_crossing{f.bytes(), r, fakes};
}

}  // namespace

// The entry names G (1.5 ms, 96 bytes), whose first 56 bytes end R: G runs
// 40 bytes past 0x48 and ends inside the tail container's payload, so a
// stream started at G would make the claim fall. A 1.8-ms seek that starts
// at the entry meets that crossing: the index is not used again and the
// seek is made from the first object, which leaves the claim standing and
// lands on R, as the exact seek does.
TEST(Seek, IndexStartedSeekNeverRefutesClaim) {
  const fake_crossing s = make_fake_crossing({timed_object(2, 1500000, 503, 96)}, 56);
  for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
    for (const bool with_tail : {false, true}) {
      SCOPED_TRACE(::testing::Message() << "mode " << static_cast<int>(mode) << " return_tail_objects " << with_tail);
      reader_options o;
      o.recovery = mode;
      o.return_tail_objects = with_tail;
      reader reference = open(s.file, o);
      ASSERT_EQ(reference.info().tail, tail_status::valid);
      ASSERT_TRUE(reference.tail().index_decoded());
      const after_seek want = seek_and_read(reference, 1800000, seek_options{true});
      ASSERT_TRUE(want.positioned);
      EXPECT_EQ(want.rest.front(), s.r);
      EXPECT_EQ(reference.info().tail, tail_status::valid);
      reader r = open(s.file, o);
      EXPECT_EQ(seek_and_read(r, 1800000), want);
      EXPECT_EQ(r.info().tail, tail_status::valid);
      EXPECT_EQ(r.tail().objects().size(), 2u);
      EXPECT_TRUE(r.tail().index_decoded());
      // Later seeks scan from the first object.
      EXPECT_EQ(seek_and_read(r, 1400000), seek_and_read(reference, 1400000, seek_options{true}));
      EXPECT_EQ(r.info().tail, tail_status::valid);
    }
  }
}

// The call after a seek that meets the crossing: next(), peek() or skip().
namespace {

enum class call { next, peek, skip };

// The call's error, or none when it succeeded.
std::optional<blfx::error> call_error(reader& r, call c) {
  switch (c) {
    case call::next: {
      auto v = r.next();
      return v.has_value() ? std::nullopt : std::optional<blfx::error>{v.error()};
    }
    case call::peek: {
      auto h = r.peek();
      return h.has_value() ? std::nullopt : std::optional<blfx::error>{h.error()};
    }
    case call::skip: {
      auto k = r.skip();
      return k.has_value() ? std::nullopt : std::optional<blfx::error>{k.error()};
    }
  }
  return std::nullopt;
}

std::vector<bytes> tail_objects_of(reader& r) {
  std::vector<bytes> out;
  for (const auto& t : r.tail().objects()) {
    out.push_back(bytes_of(t.view().bytes()));
  }
  return out;
}

// A source over a file's bytes whose reads below `fail_below` fail with
// `code` (errc::io_error, or errc::truncated as a file that became shorter
// while open reports it) once armed.
class failing_below final : public blfx::byte_source {
public:
  failing_below(bytes file, std::uint64_t fail_below, errc code = errc::io_error)
      : file_(std::move(file)), fail_below_(fail_below), code_(code) {}
  std::uint64_t size() const noexcept override { return file_.size(); }
  blfx::result<void> read_at(std::uint64_t offset, std::span<std::byte> out) override {
    if (*armed_ && offset < fail_below_) {
      return blfx::test::failed(blfx::error{code_, offset, 0, 0, false, "injected read failure"});
    }
    if (offset > file_.size() || out.size() > file_.size() - offset) {
      return blfx::test::failed(blfx::error{errc::truncated, offset, 0, 0, false, "past the end"});
    }
    std::copy_n(file_.begin() + static_cast<std::ptrdiff_t>(offset), out.size(), out.begin());
    return {};
  }
  // Shared with the test, which keeps it after the reader owns the source.
  std::shared_ptr<bool> armed() const { return armed_; }

private:
  bytes file_;
  std::uint64_t fail_below_;
  errc code_;
  std::shared_ptr<bool> armed_ = std::make_shared<bool>(false);
};

}  // namespace

// The same with R's body holding G1 (1.5 ms) and G2 (1.6 ms), whole, then
// the first `cut` bytes of G3 (1.7 ms, 96 bytes), which crosses 0x48: 12
// bytes (framing G3 loads the payload at 0x48; its size field lies before
// 0x48, so its whole 96 bytes end within the tail's payload), 24 (reading
// its 40-byte header does) or 56 (reading its body does). With 8 bytes or
// fewer its size would be read from the tail's own "LOBJ" and G3 never
// comes back whole. A 1.55-ms seek starts at the entry for G1
// and lands on G2 (an object the index made up; format-notes §16). The call
// after next() gave G2 (next(), peek() or skip()) meets G3's crossing. The
// reader decides the claim by a read from the first object, which leaves it
// standing: the read that started at the entry ends there (errc::truncated,
// index_relative) with nothing past 0x48 handed out, the claim and the tail
// kept, and later seeks scan from the first object.
TEST(Seek, IndexStartedReadNeverRefutesClaimLater) {
  const bytes g1 = timed_object(2, 1500000, 504);
  const bytes g2 = timed_object(2, 1600000, 505);
  const bytes g3 = timed_object(2, 1700000, 506, 96);
  for (const std::size_t cut : {std::size_t{12}, std::size_t{24}, std::size_t{56}}) {
    const fake_crossing s = make_fake_crossing({g1, g2, g3}, cut);
    for (const call c : {call::next, call::peek, call::skip}) {
      for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
        for (const bool with_tail : {false, true}) {
          SCOPED_TRACE(::testing::Message() << "cut " << cut << " call " << static_cast<int>(c) << " mode "
                                            << static_cast<int>(mode) << " return_tail_objects " << with_tail);
          reader_options o;
          o.recovery = mode;
          o.return_tail_objects = with_tail;
          reader r = open(s.file, o);
          ASSERT_TRUE(r.seek_time(1550000).value());
          EXPECT_EQ(next_object(r), g2);
          if (c == call::peek && cut >= 40) {
            // G3's 40-byte header lies before 0x48: the peek gives it, and
            // the next() that reads its body meets the crossing.
            const auto h = r.peek();
            ASSERT_TRUE(h.has_value()) << h.error().message;
            ASSERT_TRUE(h.value().has_value());
            EXPECT_EQ(h.value()->object_size, 96u);
          }
          const auto cut_error = call_error(r, c == call::peek && cut >= 40 ? call::next : c);
          ASSERT_TRUE(cut_error.has_value());
          EXPECT_EQ(cut_error->code, errc::truncated);
          EXPECT_TRUE(cut_error->index_relative);
          EXPECT_EQ(r.info().tail, tail_status::valid);
          EXPECT_EQ(r.tail().objects().size(), 2u);
          EXPECT_TRUE(r.tail().index_decoded());
          EXPECT_EQ(r.info().objects_read, 1u);  // G2 only
          // The read is at its end: the tail's objects follow with the option.
          EXPECT_EQ(rest_of(r), with_tail ? tail_objects_of(r) : std::vector<bytes>{});
          EXPECT_EQ(r.info().tail, tail_status::valid);
          // The index is not used again: a default seek gives the exact seek's.
          reader x = open(s.file, o);
          EXPECT_EQ(seek_and_read(r, 1550000), seek_and_read(x, 1550000, seek_options{true}));
          EXPECT_EQ(r.info().tail, tail_status::valid);
        }
      }
    }
  }
}

// The same file (cut 56), the source failing below 0x48 once the seek has
// landed: the deciding read from the first object cannot read, so the
// next() that meets G3's crossing returns the source's error and the reader
// is at its end (the tail's objects follow with the option); the call after
// it does not decide again, and the claim stands. A source's
// errc::truncated (a file that became shorter while open) is the source's
// error too, not a cut file: it is returned as it came, not as the
// index-relative end of the read that started at the entry.
TEST(Seek, IndexStartedReadSourceErrorWhileDeciding) {
  const fake_crossing s = make_fake_crossing(
      {timed_object(2, 1500000, 504), timed_object(2, 1600000, 505), timed_object(2, 1700000, 506, 96)}, 56);
  const std::uint64_t tail_at = blfx::test::read_le(s.file, 0x48, 8);
  for (const errc code : {errc::io_error, errc::truncated}) {
    for (const bool with_tail : {false, true}) {
      SCOPED_TRACE(::testing::Message() << "code " << static_cast<int>(code) << " return_tail_objects " << with_tail);
      reader_options o;
      o.return_tail_objects = with_tail;
      auto source = std::make_unique<failing_below>(s.file, tail_at, code);
      const std::shared_ptr<bool> armed = source->armed();
      auto opened = reader::open(std::move(source), o);
      ASSERT_TRUE(opened.has_value());
      reader r = std::move(opened).value();
      ASSERT_TRUE(r.seek_time(1550000).value());
      *armed = true;
      ASSERT_TRUE(next_object(r).has_value());  // G2, read whole by the seek
      auto failed = r.next();
      ASSERT_FALSE(failed.has_value());
      EXPECT_EQ(failed.error().code, code);
      EXPECT_FALSE(failed.error().index_relative);
      EXPECT_EQ(failed.error().message, "injected read failure");
      EXPECT_EQ(rest_of(r), with_tail ? tail_objects_of(r) : std::vector<bytes>{});
      EXPECT_EQ(r.info().tail, tail_status::valid);
      EXPECT_EQ(r.tail().objects().size(), 2u);
    }
  }
}

// The same file, the source reporting errc::truncated (as a file that
// became shorter while open does) while the seek checks its index entry:
// the seek returns that error, and the index stays in use, since a source
// error says nothing about the entry (format-notes §16). Once the source
// reads again, the 1.55-ms seek starts at the entry and lands on G2, where
// a seek without the index (the exact scan) lands on R.
TEST(Seek, SourceTruncatedDuringEntryCheckKeepsIndex) {
  const bytes g2 = timed_object(2, 1600000, 505);
  const fake_crossing s =
      make_fake_crossing({timed_object(2, 1500000, 504), g2, timed_object(2, 1700000, 506, 96)}, 56);
  const std::uint64_t tail_at = blfx::test::read_le(s.file, 0x48, 8);
  auto source = std::make_unique<failing_below>(s.file, tail_at, errc::truncated);
  const std::shared_ptr<bool> armed = source->armed();
  auto opened = reader::open(std::move(source));
  ASSERT_TRUE(opened.has_value());
  reader r = std::move(opened).value();
  *armed = true;
  auto failed = r.seek_time(1550000);
  ASSERT_FALSE(failed.has_value());
  EXPECT_EQ(failed.error().code, errc::truncated);
  *armed = false;
  ASSERT_TRUE(r.seek_time(1550000).value());
  EXPECT_EQ(next_object(r), g2);
  reader x = open(s.file, reader_options{});
  ASSERT_TRUE(x.seek_time(1550000, seek_options{true}).value());
  EXPECT_EQ(next_object(x), s.r);
}

// A claim that a read from the first object refutes still falls when an
// index-started read meets it after the seek: the falling file of
// ClaimFallingDuringSeek with a seek index whose one entry names the 2-ms
// object (keys 1, 2, 3, 4 ms never decrease). A 2.5-ms seek starts at the
// entry and lands on the 3-ms object; the next() after it meets D, the
// reader confirms the fall by a read from the first object, and the read
// goes on as a read of the whole file: D whole, then the tail's and the
// final container's objects as data, as the same file with 0x48..0x57
// zeroed gives.
TEST(Seek, IndexStartedReadConfirmedFallLater) {
  const std::vector<bytes> data{ns_object(1 * ms, 86), ns_object(2 * ms, 87), ns_object(3 * ms, 88)};
  const bytes t = index_object({index_point{2 * ms, 144, 56, 0}});
  const falling_file s = make_falling(data, t, 4 * ms);
  for (const call c : {call::next, call::peek, call::skip}) {
    for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
      for (const bool with_tail : {false, true}) {
        SCOPED_TRACE(::testing::Message() << "call " << static_cast<int>(c) << " mode " << static_cast<int>(mode)
                                          << " return_tail_objects " << with_tail);
        reader_options o;
        o.recovery = mode;
        o.return_tail_objects = with_tail;
        reader reference = open(s.bytes_unclaimed, o);
        const after_seek want = seek_and_read(reference, 2500000);
        ASSERT_TRUE(want.positioned);
        ASSERT_GE(want.rest.size(), 2u);
        EXPECT_EQ(want.rest[0], data[2]);
        EXPECT_EQ(want.rest[1], s.d);
        reader r = open(s.bytes_claimed, o);
        ASSERT_TRUE(r.tail().index_decoded());
        ASSERT_TRUE(r.seek_time(2500000).value());
        EXPECT_EQ(r.info().tail, tail_status::valid);
        EXPECT_EQ(next_object(r), data[2]);
        EXPECT_EQ(r.info().tail, tail_status::valid);
        // The call that meets D: D's 32 bytes before 0x48 hold its base
        // header but not its whole 40-byte header, so a peek() meets the
        // crossing too.
        std::vector<bytes> rest{data[2]};
        switch (c) {
          case call::next:
            break;
          case call::peek: {
            const auto h = r.peek();
            ASSERT_TRUE(h.has_value()) << h.error().message;
            ASSERT_TRUE(h.value().has_value());
            EXPECT_EQ(h.value()->object_size, s.d.size());
            break;
          }
          case call::skip: {
            const auto k = r.skip();
            ASSERT_TRUE(k.has_value()) << k.error().message;
            EXPECT_TRUE(k.value());
            rest.push_back(s.d);
            break;
          }
        }
        if (c != call::next) {
          EXPECT_EQ(r.info().tail, tail_status::not_a_boundary);  // decided by the call
        }
        for (const bytes& o2 : rest_of(r)) {
          rest.push_back(o2);
        }
        EXPECT_EQ(rest, want.rest);
        EXPECT_EQ(r.info().tail, tail_status::not_a_boundary);
        EXPECT_FALSE(r.tail().index_decoded());
      }
    }
  }
}

// Entries at the end of a container (docs/format-notes.md §16): an entry
// whose object offset equals its container's payload size names the first
// byte of the next data container. The reference library writes such an
// entry for an object that starts right after an exactly full 131072-byte
// container, and follows such an entry at the end of a container of any
// length to the next container's first object (observed). blfx follows it
// as it follows any entry that checks: it lands on what the entry names
// where a scan from the first object lands elsewhere. Each file's entry
// timestamp is edited below the target, so a seek that starts at the entry
// lands on the next container's first object, and a scan from the first
// object (an entry refused) lands on an earlier one.
namespace {

// The data objects at 1, 2, ... ms (flags 2), `size` bytes each, seeds
// from 100.
std::vector<bytes> ms_objects(std::size_t n, std::uint32_t size = 56) {
  std::vector<bytes> out;
  for (std::size_t i = 0; i < n; ++i) {
    out.push_back(timed_object(2, (i + 1) * ms, static_cast<std::uint32_t>(i + 100), size));
  }
  return out;
}

// `f` closed with one index entry (container, offset) holding `key`.
void close_with_entry(indexed_file& f, std::uint64_t container, std::uint32_t offset, std::uint64_t key) {
  f.close({index_object({index_point{key, container, offset, 0}}), blfx::test::tail_v1_object()});
}

}  // namespace

// 2048 objects of 64 bytes fill the first container exactly (131072
// bytes); 20 more follow in the next one. The entry (first container,
// 131072), its key edited to 1024 ms: a 1024.5-ms seek lands on object
// 2048 (2049 ms, the next container's first object); the scan lands on
// object 1024 (1025 ms).
TEST(Seek, EntryAtFullContainerEnd) {
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    indexed_file f(ms_objects(2068, 64), 131072, level);
    ASSERT_EQ(f.containers.size(), 2u);
    ASSERT_EQ(f.container_of[2048], f.containers[1]);
    ASSERT_EQ(f.offset_in[2048], 0u);
    close_with_entry(f, f.containers[0], 131072, 1024 * ms);
    EXPECT_EQ(lands(f.bytes(), 1024 * ms + ms / 2), f.objects[2048]);
    EXPECT_EQ(lands(f.bytes(), 0), f.objects[0]);
  }
}

// The reference library's own layout: 1000 objects at 1..1000 ms (56
// bytes each) in container A of 56000 bytes, then 20 at 1001..1020 ms in
// container B (1120 bytes), the last data container. One entry, its key
// edited to 500 ms. (A, 56000) names B's first object: a 500.5-ms seek
// lands on object 1000 (1001 ms). (A, 56001), (B, 1120) (no data container
// follows B) and (B, 1121) name no object: refused, the seek scans and lands
// on object 500 (501 ms), as the exact scan does. A 1001-ms seek lands on
// object 1000 and a 0-ms seek on object 0 in every case.
TEST(Seek, EndOfContainerEntryAnyLength) {
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    const auto make = [level](bool in_a, std::uint32_t offset) {
      indexed_file f(ms_objects(1020), 56000, level);
      EXPECT_EQ(f.containers.size(), 2u);
      close_with_entry(f, f.containers.at(in_a ? 0 : 1), offset, 500 * ms);
      return f;
    };
    const indexed_file used = make(true, 56000);
    EXPECT_EQ(lands(used.bytes(), 500 * ms + ms / 2), used.objects[1000]);
    EXPECT_EQ(lands(used.bytes(), 1001 * ms), used.objects[1000]);
    EXPECT_EQ(lands(used.bytes(), 0), used.objects[0]);
    for (const auto& [in_a, offset] : {std::pair{true, 56001u}, std::pair{false, 1120u}, std::pair{false, 1121u}}) {
      SCOPED_TRACE(::testing::Message() << (in_a ? "A" : "B") << " offset " << offset);
      const indexed_file refused = make(in_a, offset);
      EXPECT_EQ(lands(refused.bytes(), 500 * ms + ms / 2), refused.objects[500]);
      EXPECT_EQ(lands(refused.bytes(), 1001 * ms), refused.objects[1000]);
      EXPECT_EQ(lands(refused.bytes(), 0), refused.objects[0]);
    }
  }
}

// Empty containers between: A (1000 objects, 56000 bytes), an empty
// container E, then B (20 objects). (E, 0) and (A, 56000) both name B's
// first object, past E: a 500.5-ms seek lands on object 1000 (1001 ms);
// the scan would land on object 500.
TEST(Seek, EndOfContainerOverEmptyContainers) {
  const auto objects = ms_objects(1020);
  for (const int level : {0, 6}) {
    for (const bool at_empty : {true, false}) {
      SCOPED_TRACE(::testing::Message() << "level " << level << (at_empty ? " (E, 0)" : " (A, 56000)"));
      bytes a;
      bytes b;
      for (std::size_t i = 0; i < objects.size(); ++i) {
        blfx::test::append(i < 1000 ? a : b, objects[i]);
      }
      blfx::test::blf_builder f;
      blfx::test::container_options co;
      co.level = level;
      const std::uint64_t ca = f.container(a, co);
      const std::uint64_t ce = f.container({}, co);
      f.container(b, co);
      bytes tail;
      blfx::test::append(tail, index_object({index_point{500 * ms, at_empty ? ce : ca, at_empty ? 0u : 56000u, 0}}));
      blfx::test::append(tail, blfx::test::tail_v1_object());
      f.add_tail_container(tail, co);
      f.set_tail_pointers();
      EXPECT_EQ(lands(f.bytes(), 500 * ms + ms / 2), objects[1000]);
      EXPECT_EQ(lands(f.bytes(), 0), objects[0]);
    }
  }
}
