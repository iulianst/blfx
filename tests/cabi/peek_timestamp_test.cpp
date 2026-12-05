// The timestamp peek through the C interface (docs/format-notes.md §9,
// §16): the announced object's seek key, the value blfx's seek compares it
// by. Bit 0 of the flags means 10-microsecond units (raw x 10000, modulo
// 2^64), any other flags value nanoseconds; a header version other than 1,
// 2 or 3 fails with the output unchanged, and so does an object shorter
// than 32 bytes, which holds no timestamp (the reference library returns a
// value left over from an earlier object there; blfx keeps no such value).
// The object stays announced in every case. Header versions 1, 2 and 3
// all hold the flags (+16) and the timestamp (+24) in an object's first 32
// bytes (format-notes §9), so an object of exactly 32 bytes, and a
// version-2 object of 32 to 39 bytes (whose original timestamp is cut),
// report their value. Expected values are worked by hand from those rules.
#include "cabi_files.hpp"
#include "read_files.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

namespace {

using blfx::test::can_at;
using blfx::test::expect_next_is;
using blfx::test::put_field;
using blfx::test::read_handle;
using blfx::test::scratch_dir;
using blfx::test::timed_object;

constexpr std::uint64_t canary = 0xDEADBEEFDEADBEEFull;
constexpr std::uint32_t id_case = 0x222;

// A 56-byte CAN message with `flags` and raw timestamp `raw`, id 0x222,
// header version `version` (+6).
std::vector<std::byte> case_object(std::uint32_t flags, std::uint64_t raw, std::uint16_t version = 1,
                                   std::uint32_t size = 56) {
  auto o = timed_object(flags, raw, 2, size);
  if (size >= 40) {
    put_field(o, 36, id_case, 4);
  }
  put_field(o, 6, version, 2);
  return o;
}

// After A (1 ms) is read: the case object's timestamp peek, twice, each
// with the canary in the output. Returns both results; the output of each.
struct peeked {
  int first = -1, second = -1;
  std::uint64_t first_out = 0, second_out = 0;
};

peeked peek_ts_twice(BLHANDLE h) {
  peeked p;
  VBLObjectHeaderBase base;
  if (!blfx::test::peek(h, base)) {
    ADD_FAILURE() << "the case object does not peek";
    return p;
  }
  std::uint64_t out = canary;
  p.first = BLPeekTimestamp(h, &base, &out);
  p.first_out = out;
  out = canary;
  p.second = BLPeekTimestamp(h, &base, &out);
  p.second_out = out;
  return p;
}

// A file of A (1 ms, flags 2), `object`, the 3-ms object (flags 2). The
// case object's timestamp peek gives `expected` (or fails with the canary
// unchanged when empty); afterwards a skip passes over it (on one handle)
// and a read returns its bytes (on another), and the 3-ms object follows.
void expect_case(const scratch_dir& dir, const std::vector<std::byte>& object, std::optional<std::uint64_t> expected,
                 const std::string& name) {
  SCOPED_TRACE(name);
  const std::vector<std::vector<std::byte>> objects = {can_at(1000000, blfx::test::id_a), object,
                                                       can_at(3000000, blfx::test::id_s, 3)};
  for (const bool read : {false, true}) {
    read_handle h(dir, objects, (name + (read ? "_read" : "_skip")).c_str());
    expect_next_is(h.get(), blfx::test::id_a);
    const peeked p = peek_ts_twice(h.get());
    if (expected) {
      EXPECT_EQ(p.first, 1);
      EXPECT_EQ(p.second, 1);
      EXPECT_EQ(p.first_out, *expected);
      EXPECT_EQ(p.second_out, *expected);
    } else {
      EXPECT_EQ(p.first, 0);
      EXPECT_EQ(p.second, 0);
      EXPECT_EQ(p.first_out, canary);
      EXPECT_EQ(p.second_out, canary);
    }
    VBLObjectHeaderBase base;
    std::memcpy(&base, object.data(), sizeof base);
    if (read) {
      blfx::test::guarded_buffer b(object.size());
      b.put_base(base);
      ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), b.size()), 1);
      EXPECT_EQ(std::memcmp(b.data(), object.data(), object.size()), 0);
      EXPECT_TRUE(b.guard_intact());
    } else {
      ASSERT_EQ(BLSkipObject(h.get(), &base), 1);
    }
    expect_next_is(h.get(), blfx::test::id_s);
  }
}

// The flags cases and the short objects: flags 2, 0, 4 and 0x80000002 give
// the raw value as nanoseconds; 1, 3 and 0xFFFFFFFF give raw x 10000; 16-
// and 24-byte objects and header versions 0, 4 and 0xFFFF fail with the
// output unchanged.
TEST(CabiPeekTs, FlagsAndShortObjects) {
  scratch_dir dir;
  constexpr std::uint64_t raw = 2000000;
  for (const std::uint32_t flags : {2u, 0u, 4u, 0x80000002u}) {
    expect_case(dir, case_object(flags, raw), raw, "flags_ns_" + std::to_string(flags));
  }
  for (const std::uint32_t flags : {1u, 3u, 0xFFFFFFFFu}) {
    expect_case(dir, case_object(flags, raw), std::uint64_t{20000000000}, "flags_10us_" + std::to_string(flags));
  }
  expect_case(dir, case_object(2, raw, 1, 16), std::nullopt, "short_16");
  expect_case(dir, case_object(2, raw, 1, 24), std::nullopt, "short_24");
  for (const std::uint16_t version : {std::uint16_t{0}, std::uint16_t{4}, std::uint16_t{0xFFFF}}) {
    expect_case(dir, case_object(2, raw, version), std::nullopt, "version_" + std::to_string(version));
  }
}

// Header versions 2 and 3 report like version 1: raw 2000000 as
// nanoseconds under flags 2, raw x 10000 = 20000000000 under flags 1.
// The 32-byte boundary: objects of exactly 32 bytes with versions 1, 2 and
// 3, and version-2 objects of 33, 36 and 39 bytes (shorter than the
// 40-byte version-2 header) report too.
TEST(CabiPeekTs, HeaderVersions2And3And32Bytes) {
  scratch_dir dir;
  constexpr std::uint64_t raw = 2000000;
  for (const std::uint16_t version : {std::uint16_t{2}, std::uint16_t{3}}) {
    const std::string v = std::to_string(version);
    expect_case(dir, case_object(2, raw, version), raw, "version_" + v + "_ns");
    expect_case(dir, case_object(1, raw, version), std::uint64_t{20000000000}, "version_" + v + "_10us");
  }
  for (const std::uint16_t version : {std::uint16_t{1}, std::uint16_t{2}, std::uint16_t{3}}) {
    expect_case(dir, case_object(2, raw, version, 32), raw, "size_32_version_" + std::to_string(version));
  }
  for (const std::uint32_t size : {33u, 36u, 39u}) {
    expect_case(dir, case_object(2, raw, 2, size), raw, "version_2_size_" + std::to_string(size));
  }
  expect_case(dir, case_object(1, raw, 2, 32), std::uint64_t{20000000000}, "size_32_version_2_10us");
}

// Short objects whose header version is not 1, 2 or 3 fail as well, the
// output unchanged: a 16-byte object with version 0 and a 24-byte object
// with version 0xFFFF (the 24-byte version-0 case is below).
TEST(CabiPeekTs, ShortObjectsOtherHeaderVersions) {
  scratch_dir dir;
  expect_case(dir, case_object(2, 2000000, 0, 16), std::nullopt, "short_16_version_0");
  expect_case(dir, case_object(2, 2000000, 0xFFFF, 24), std::nullopt, "short_24_version_FFFF");
}

// raw x 10000 past 2^64 - 1 wraps: 1844674407370956 x 10000 = 2^64 + 8384,
// so 8384.
TEST(CabiPeekTs, OverflowWraps) {
  scratch_dir dir;
  expect_case(dir, case_object(1, 1844674407370956ull), std::uint64_t{8384}, "wraps");
}

// The largest raw value whose product fits: 1844674407370955 x 10000 =
// 18446744073709550000.
TEST(CabiPeekTs, LargestNoWrap) {
  scratch_dir dir;
  expect_case(dir, case_object(1, 1844674407370955ull), std::uint64_t{18446744073709550000ull}, "largest");
}

// A 24-byte object with header version 0 after a 1-ms object: the version
// fails it first.
TEST(CabiPeekTs, ShortHeaderVersion0) {
  scratch_dir dir;
  expect_case(dir, case_object(2, 2000000, 0, 24), std::nullopt, "short_version_0");
}

// A 24-byte object followed by an object whose first bytes would read as
// its flags and timestamp (+24 is the next object's start): 0, the canary
// unchanged. The caller's header is a buffer of exactly 16 bytes, which
// the timestamp peek does not read past.
TEST(CabiPeekTs, ShortObjectNeverReadsPastOsz) {
  scratch_dir dir;
  auto shorty = case_object(1, 0, 1, 24);
  read_handle h(dir, {can_at(1000000, blfx::test::id_a), shorty, can_at(3000000, blfx::test::id_s, 3)}, "past.blf");
  expect_next_is(h.get(), blfx::test::id_a);
  blfx::test::guarded_buffer base(16, 0);
  ASSERT_EQ(BLPeekObject(h.get(), base.object()), 1);
  ASSERT_EQ(base.object()->mObjectSize, 24u);
  blfx::test::guarded_buffer out(sizeof(std::uint64_t), 0);
  std::uint64_t value = canary;
  std::memcpy(out.data(), &value, sizeof value);
  EXPECT_EQ(BLPeekTimestamp(h.get(), base.object(), reinterpret_cast<uint64_t*>(out.data())), 0);
  std::memcpy(&value, out.data(), sizeof value);
  EXPECT_EQ(value, canary);
  ASSERT_EQ(BLSkipObject(h.get(), base.object()), 1);
  expect_next_is(h.get(), blfx::test::id_s);
}

// The first object of the file is 24 bytes long: 0, the canary unchanged
// (no value from any earlier object, nor from the handle).
TEST(CabiPeekTs, FirstObjectShort) {
  scratch_dir dir;
  read_handle h(dir, {case_object(1, 2000000, 1, 24), can_at(3000000, blfx::test::id_s, 3)}, "first.blf");
  const peeked p = peek_ts_twice(h.get());
  EXPECT_EQ(p.first, 0);
  EXPECT_EQ(p.second, 0);
  EXPECT_EQ(p.first_out, canary);
  EXPECT_EQ(p.second_out, canary);
}

// Without an announced object the timestamp peek fails, the output
// unchanged.
TEST(CabiPeekTs, NeedsAnAnnouncedObject) {
  scratch_dir dir;
  const std::vector<std::vector<std::byte>> one = {can_at(1000000, blfx::test::id_a)};
  read_handle h(dir, one, "none.blf");
  VBLObjectHeaderBase base = blfx::test::filled_base();
  std::uint64_t out = canary;
  EXPECT_EQ(BLPeekTimestamp(h.get(), &base, &out), 0);
  EXPECT_EQ(out, canary);
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  EXPECT_EQ(BLPeekTimestamp(h.get(), &base, &out), 1);
  EXPECT_EQ(out, 1000000u);
  ASSERT_EQ(BLSkipObject(h.get(), &base), 1);
  out = canary;
  EXPECT_EQ(BLPeekTimestamp(h.get(), &base, &out), 0);  // consumed
  EXPECT_EQ(out, canary);
}

}  // namespace
