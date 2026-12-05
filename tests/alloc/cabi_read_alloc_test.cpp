// The C interface's sized read with the counting allocator: the shared
// cases of secure_read_cases.inc, compiled here with
// BLFX_TEST_COUNTING_NEW=1 so that every refused read is shown to allocate
// nothing (docs/format-notes.md §18). Their CTest names carry the prefix
// "alloc.".
//
// Below them, an allocation made to fail inside the reader during a read
// or a skip that passed its checks (docs/format-notes.md §18): the call
// returns 0 and writes nothing. A failed read keeps the object announced,
// so that a retry reads the same object; a failed skip has already
// forgotten it, and the reader's next call finishes the skip, so the next
// peek names the object after it and the old header is never paired with
// that object.
#include "../cabi/secure_read_cases.inc"

#include "blf_builder.hpp"
#include "counting_new.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace {

namespace cn = blfx::test::counting_new;
using blfx::test::expect_next_is;
using blfx::test::guarded_buffer;
using blfx::test::id_a;
using blfx::test::id_s;
using blfx::test::read_handle;
using blfx::test::scratch_dir;

constexpr std::uint64_t canary = 0xDEADBEEFDEADBEEFull;
constexpr std::uint32_t id_x = 0x222;

// See cabi_alloc_test.cpp: MSVC's debug library allocates an
// iterator-debugging proxy inside noexcept moves; failing it terminates
// the process, so that size is exempt.
std::size_t debug_proxy_size() {
#if defined(_MSC_VER) && defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL != 0
  return sizeof(std::_Container_proxy);
#else
  return 0;
#endif
}

struct exempt_guard {
  exempt_guard() { cn::never_fail_size(debug_proxy_size()); }
  ~exempt_guard() { cn::never_fail_size(0); }
  exempt_guard(const exempt_guard&) = delete;
  exempt_guard& operator=(const exempt_guard&) = delete;
};

// A (1 ms), X (2 ms, id 0x222) and S (3 ms) in two compressed containers,
// X split after its first 40 bytes: its header lies in the first container,
// so the peek frames it there, and reading or skipping it loads the second.
struct split_read_file {
  std::vector<std::byte> x, file;
  split_read_file() {
    x = blfx::test::can_at(2000000, id_x, 2);
    std::vector<std::byte> stream;
    blfx::test::append(stream, blfx::test::can_at(1000000, blfx::test::id_a));
    blfx::test::append(stream, x);
    blfx::test::append(stream, blfx::test::can_at(3000000, blfx::test::id_s, 3));
    blfx::test::blf_builder b;
    blfx::test::container_options z;
    z.level = 6;
    b.split(stream, {56 + 40}, z);
    file = b.bytes();
  }
};

}  // namespace

// Each allocation of the read of X made to fail in turn: the read returns
// 0 with nothing written, X stays announced (the timestamp peek still
// answers for it, a second peek fails), and the retry returns X's bytes,
// S next.
TEST(CabiReadAlloc, FailedReadKeepsTheObjectForARetry) {
  exempt_guard exempt;
  scratch_dir dir;
  const split_read_file f;
  int failures = 0;
  bool completed = false;
  for (int k = 0; k < 2000; ++k) {
    SCOPED_TRACE(k);
    read_handle h(dir, "read.blf", f.file);
    expect_next_is(h.get(), id_a);
    VBLObjectHeaderBase base;
    ASSERT_TRUE(blfx::test::peek(h.get(), base));
    ASSERT_EQ(base.mObjectSize, 56u);
    guarded_buffer b(56);
    b.put_base(base);
    const int before = cn::injected_failures();
    cn::fail_after(k);
    const int returned = BLReadObjectSecure(h.get(), b.object(), b.size());
    cn::fail_after(-1);
    if (cn::injected_failures() == before) {
      ASSERT_EQ(returned, 1);
      EXPECT_EQ(std::memcmp(b.data(), f.x.data(), 56), 0);
      expect_next_is(h.get(), id_s);
      completed = true;
      break;
    }
    ++failures;
    EXPECT_EQ(returned, 0);
    EXPECT_EQ(std::memcmp(b.data(), &base, sizeof base), 0);
    EXPECT_EQ(b.changed_from(16), 0u);
    std::uint64_t ts = canary;
    EXPECT_EQ(BLPeekTimestamp(h.get(), &base, &ts), 1);
    EXPECT_EQ(ts, 2000000u);
    VBLObjectHeaderBase again = blfx::test::filled_base();
    EXPECT_EQ(BLPeekObject(h.get(), &again), 0);
    ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), b.size()), 1);
    EXPECT_EQ(std::memcmp(b.data(), f.x.data(), 56), 0);
    EXPECT_TRUE(b.guard_intact());
    expect_next_is(h.get(), id_s);
    VBLObjectHeaderBase end;
    EXPECT_FALSE(blfx::test::peek(h.get(), end));
  }
  EXPECT_TRUE(completed) << "the read never ran without a failure";
  EXPECT_GE(failures, 1) << "no failure hit the read";
}

// Each allocation of the skip of X made to fail in turn: the skip returns
// 0 but X is passed over (the reader's next call finishes the skip) and
// nothing is announced: the timestamp peek fails, its output untouched,
// and the next peek names S, the object after X. A caller that skips again
// with X's header skips S, since a skip without an announced object does
// not compare the header (docs/format-notes.md §18).
TEST(CabiReadAlloc, FailedSkipPassesOverTheObject) {
  exempt_guard exempt;
  scratch_dir dir;
  const split_read_file f;
  int failures = 0;
  bool completed = false;
  for (int k = 0; k < 2000; ++k) {
    SCOPED_TRACE(k);
    read_handle h(dir, "skip.blf", f.file);
    expect_next_is(h.get(), id_a);
    VBLObjectHeaderBase base;
    ASSERT_TRUE(blfx::test::peek(h.get(), base));
    const int before = cn::injected_failures();
    cn::fail_after(k);
    const int returned = BLSkipObject(h.get(), &base);
    cn::fail_after(-1);
    if (cn::injected_failures() == before) {
      ASSERT_EQ(returned, 1);
      expect_next_is(h.get(), id_s);
      completed = true;
      break;
    }
    ++failures;
    EXPECT_EQ(returned, 0);
    std::uint64_t ts = canary;
    EXPECT_EQ(BLPeekTimestamp(h.get(), &base, &ts), 0);
    EXPECT_EQ(ts, canary);
    expect_next_is(h.get(), id_s);
    VBLObjectHeaderBase end;
    EXPECT_FALSE(blfx::test::peek(h.get(), end));
  }
  EXPECT_TRUE(completed) << "the skip never ran without a failure";
  EXPECT_GE(failures, 1) << "no failure hit the skip";
}
