// Hostile objects of the types whose structure holds pointers, read through
// the C interface (docs/format-notes.md §5, §14, §18): length members whose
// sum, or wide-text byte count, would wrap to exactly the room the object
// has in 32-bit arithmetic, and an object whose body lies in a damaged
// container. Each read returns 0 and writes nothing into the caller's
// buffer.
#include "../cabi/read_files.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace {

using blfx::test::case_object;
using blfx::test::guarded_buffer;
using blfx::test::read_handle;
using blfx::test::scratch_dir;

// A global marker (type 96, CAN_and_General §3.23) of 80 bytes, 8 bytes
// after its 72-byte fixed part, whose three text lengths (+48, +52, +56)
// are 0x80000000, 0x80000000 and 8: summed in 32 bits they give 8, exactly
// the bytes it holds; in 64 bits they pass it by 2^32. Refused, the object
// skipped, S next.
TEST(CabiReadPtrHostile, LengthSumWrapsIn32Bits) {
  scratch_dir dir;
  auto o = case_object(96, 80);
  blfx::test::put_field(o, 48, 0x80000000u, 4);
  blfx::test::put_field(o, 52, 0x80000000u, 4);
  blfx::test::put_field(o, 56, 8, 4);
  blfx::test::expect_refused(dir, "marker_wrap", o, 0, 88 + 64);
}

// Test structures (type 118, CAN_and_General §3.34) whose character counts
// times the width wrap in 32 bits to exactly the bytes after their 60-byte
// fixed part: counts 0x80000000, 0x80000000 and 1 (sum 2^32 + 1, at width
// 2 giving 2 in 32 bits) with 2 bytes after the fixed part; counts
// 0x40000000, 0 and 1 (sum 2^30 + 1, at width 4 giving 4 in 32 bits) with
// 4 bytes. Neither width fits in 64 bits: refused.
TEST(CabiReadPtrHostile, WideLengthProductWrapsIn32Bits) {
  scratch_dir dir;
  struct wrap_case {
    const char* name;
    std::uint32_t osz;
    std::uint32_t lengths[3];
  };
  for (const wrap_case& c : {wrap_case{"width2_wrap", 62, {0x80000000u, 0x80000000u, 1}},
                             wrap_case{"width4_wrap", 64, {0x40000000u, 0, 1}}}) {
    auto o = case_object(118, c.osz);
    for (std::size_t j = 0; j < 3; ++j) {
      blfx::test::put_field(o, 48 + 4 * j, c.lengths[j], 4);
    }
    blfx::test::expect_refused(dir, c.name, o, 0, 88 + 64);
  }
}

// A (1 ms) and the first 40 bytes of the type-120 reference object in a
// stored container; its last 34 bytes in a second container whose method
// field is 7, which no reader takes (docs/format-notes.md §4); S after
// them. The peek announces the object; the read cannot get its bytes: 0,
// nothing written, and the strict reader is at its end, so nothing is
// announced any more (the timestamp peek fails) and the next peek fails.
TEST(CabiReadPtrHostile, ObjectBodyInDamagedContainer) {
  scratch_dir dir;
  const auto a = blfx::test::can_at(1000000, blfx::test::id_a);
  const auto x = blfx::test::ethernet_frame_ex_reference();
  const auto s = blfx::test::can_at(3000000, blfx::test::id_s, 3);
  std::vector<std::byte> first(a);
  first.insert(first.end(), x.begin(), x.begin() + 40);
  std::vector<std::byte> second(x.begin() + 40, x.end());
  second.insert(second.end(), s.begin(), s.end());
  blfx::test::blf_builder b;
  b.container(first);
  blfx::test::container_options bad;
  bad.method = 7;
  b.container(second, bad);

  read_handle h(dir, "damaged.blf", b.bytes());
  blfx::test::expect_next_is(h.get(), blfx::test::id_a);
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  ASSERT_EQ(base.mObjectType, 120u);
  guarded_buffer buf(72 + 64);
  buf.put_base(base);
  EXPECT_EQ(BLReadObjectSecure(h.get(), buf.object(), 72 + 64), 0);
  EXPECT_EQ(std::memcmp(buf.data(), &base, sizeof base), 0);
  EXPECT_EQ(buf.changed_from(16), 0u);
  std::uint64_t ts = 0xDEADBEEFDEADBEEFull;
  EXPECT_EQ(BLPeekTimestamp(h.get(), &base, &ts), 0);
  EXPECT_EQ(ts, 0xDEADBEEFDEADBEEFull);
  VBLObjectHeaderBase after = blfx::test::filled_base();
  EXPECT_EQ(BLPeekObject(h.get(), &after), 0);
}

}  // namespace
