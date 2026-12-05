// Hostile files through the C interface's read calls (docs/format-notes.md
// §5, §18): an object whose header the peek reads in one container while
// its body lies in a damaged one. The peek announces it; the read and the
// skip then fail with 0, write nothing into the caller's buffer, and the
// stream is at its end (a read handle is strict): nothing stays announced,
// so a timestamp peek fails with its output untouched.
#include "../cabi/read_files.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace {

using blfx::test::can_at;
using blfx::test::guarded_buffer;
using blfx::test::read_handle;
using blfx::test::scratch_dir;

constexpr std::uint64_t canary = 0xDEADBEEFDEADBEEFull;

// A (1 ms) and the first 40 bytes of X (2 ms) in a stored container; X's
// last 16 bytes in a second container whose method field is 7, which no
// reader takes (docs/format-notes.md §4); S after them.
std::vector<std::byte> damaged_body_file() {
  const auto a = can_at(1000000, blfx::test::id_a);
  const auto x = can_at(2000000, 0x222, 2);
  const auto s = can_at(3000000, blfx::test::id_s, 3);
  std::vector<std::byte> first(a);
  first.insert(first.end(), x.begin(), x.begin() + 40);
  std::vector<std::byte> second(x.begin() + 40, x.end());
  second.insert(second.end(), s.begin(), s.end());
  blfx::test::blf_builder b;
  b.container(first);
  blfx::test::container_options bad;
  bad.method = 7;
  b.container(second, bad);
  return b.bytes();
}

TEST(CabiReadHostile, ObjectBodyInDamagedContainer) {
  scratch_dir dir;
  const auto file = damaged_body_file();
  {
    read_handle h(dir, "read.blf", file);
    blfx::test::expect_next_is(h.get(), blfx::test::id_a);
    VBLObjectHeaderBase base;
    ASSERT_TRUE(blfx::test::peek(h.get(), base));
    EXPECT_EQ(base.mObjectSize, 56u);
    std::uint64_t ts = 0;
    EXPECT_EQ(BLPeekTimestamp(h.get(), &base, &ts), 1);  // from its first 32 bytes
    EXPECT_EQ(ts, 2000000u);
    guarded_buffer buf(56);
    buf.put_base(base);
    EXPECT_EQ(BLReadObjectSecure(h.get(), buf.object(), 56), 0);
    EXPECT_EQ(std::memcmp(buf.data(), &base, sizeof base), 0);
    EXPECT_EQ(buf.changed_from(16), 0u);
    // Nothing is announced any more: the timestamp peek fails, its output
    // untouched (a second peek would fail either way).
    ts = canary;
    EXPECT_EQ(BLPeekTimestamp(h.get(), &base, &ts), 0);
    EXPECT_EQ(ts, canary);
    VBLObjectHeaderBase after = blfx::test::filled_base();
    EXPECT_EQ(BLPeekObject(h.get(), &after), 0);  // the end
    EXPECT_EQ(BLSkipObject(h.get(), &base), 0);
  }
  {
    read_handle h(dir, "skip.blf", file);
    blfx::test::expect_next_is(h.get(), blfx::test::id_a);
    VBLObjectHeaderBase base;
    ASSERT_TRUE(blfx::test::peek(h.get(), base));
    EXPECT_EQ(BLSkipObject(h.get(), &base), 0);
    std::uint64_t ts = canary;
    EXPECT_EQ(BLPeekTimestamp(h.get(), &base, &ts), 0);
    EXPECT_EQ(ts, canary);
    VBLObjectHeaderBase after = blfx::test::filled_base();
    EXPECT_EQ(BLPeekObject(h.get(), &after), 0);
  }
}

}  // namespace
