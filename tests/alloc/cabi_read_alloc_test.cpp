// The C interface's sized read with the counting allocator: the shared
// cases of secure_read_cases.inc, compiled here with
// BLFX_TEST_COUNTING_NEW=1 so that every refused read is shown to allocate
// no block, only its read record (docs/format-notes.md §18). Their CTest names carry the prefix
// "alloc.".
//
// Below them, an allocation made to fail inside the reader during a read
// or a skip that passed its checks (docs/format-notes.md §18): the call
// returns 0 and writes nothing. A failed read keeps the object announced,
// so that a retry reads the same object; a failed skip has already
// forgotten it, and the reader's next call finishes the skip, so the next
// peek names the object after it and the old header is never paired with
// that object. The same for a read of a pointer-type object, whose block
// and block record are allocated after the reader gave the object (the
// buffer's read record before it, and it stays): the object
// stays announced with its bytes held, and the retry reads it.
#include "../cabi/secure_read_cases.inc"

#include "blf_builder.hpp"
#include "counting_new.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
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

// Each allocation of the read of X made to fail in turn, the first being
// its buffer's read record (every sized read makes one, format-notes §18):
// the read returns 0 with nothing written, X stays announced (the
// timestamp peek still answers for it, a second peek fails), and the retry
// returns X's bytes, S next.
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

// Each allocation of the read of a pointer-type object made to fail in turn
// (the handle's record of the buffer, the block of its parts, and the
// handle's record of the block): the read returns 0, writes nothing, leaves no block
// allocated, and the object stays announced (a second peek fails, the
// timestamp peek answers for it); the retry returns 1 with the parts, and
// S is next. The type-120 reference object, and a test structure whose
// text is converted to the platform's wchar_t (docs/format-notes.md §18).
TEST(CabiReadPtrAlloc, FailedAllocationKeepsTheObject) {
  exempt_guard exempt;
  scratch_dir dir;
#if defined(_WIN32)
  const auto wide = blfx::test::test_structure_reference(4);  // converted to 2-byte units
#else
  const auto wide = blfx::test::test_structure_reference(2);  // converted to 4-byte units
#endif
  struct pointer_case {
    const char* name;
    std::vector<std::byte> object;
    std::size_t slot;  // of the first part
    std::vector<unsigned char> first;
  };
  const std::size_t frame_slot = 64;
  const std::size_t name_slot = blfx::test::win32 ? 60 : 64;
  const std::vector<pointer_case> cases = {
      {"frame_ex", blfx::test::ethernet_frame_ex_reference(), frame_slot,
       {0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8, 0xA9}},
      {"test_structure", wide, name_slot, blfx::test::wchars({'a', 'b'})},
  };
  for (const pointer_case& c : cases) {
    SCOPED_TRACE(c.name);
    int failures = 0;
    bool completed = false;
    for (int k = 0; k < 200; ++k) {
      SCOPED_TRACE(k);
      read_handle h(dir, std::string("ptr_") + c.name + ".blf",
                    blfx::test::one_container_file(blfx::test::around(c.object)));
      expect_next_is(h.get(), id_a);
      VBLObjectHeaderBase base;
      ASSERT_TRUE(blfx::test::peek(h.get(), base));
      constexpr std::size_t size = 88 + 64;  // larger than either structure
      guarded_buffer b(size);
      b.put_base(base);
      const int before = cn::injected_failures();
      cn::reset();
      cn::fail_after(k);
      const int returned = BLReadObjectSecure(h.get(), b.object(), size);
      cn::fail_after(-1);
      const cn::stats seen = cn::snapshot();
      if (cn::injected_failures() == before) {
        ASSERT_EQ(returned, 1);
        EXPECT_EQ(blfx::test::part_bytes(blfx::test::slot_at(b, c.slot), c.first.size()), c.first);
        expect_next_is(h.get(), id_s);
        completed = true;
        break;
      }
      ++failures;
      EXPECT_EQ(returned, 0);
      EXPECT_EQ(seen.array_live, 0);  // no block left
      EXPECT_EQ(std::memcmp(b.data(), &base, sizeof base), 0);
      EXPECT_EQ(b.changed_from(16), 0u);
      std::uint64_t ts = canary;
      EXPECT_EQ(BLPeekTimestamp(h.get(), &base, &ts), 1);
      EXPECT_EQ(ts, 2000000u);
      VBLObjectHeaderBase again = blfx::test::filled_base();
      EXPECT_EQ(BLPeekObject(h.get(), &again), 0);
      ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), size), 1);
      EXPECT_EQ(blfx::test::part_bytes(blfx::test::slot_at(b, c.slot), c.first.size()), c.first);
      EXPECT_TRUE(b.guard_intact());
      expect_next_is(h.get(), id_s);
    }
    EXPECT_TRUE(completed) << "the read never ran without a failure";
    EXPECT_GE(failures, 1) << "no failure hit the read";
  }
}

// A seek that throws after a refused read (docs/format-notes.md §16, §18).
// The type-120 reference with a length of 100 is refused by the object
// check after the reader gave its bytes: it stays announced, its bytes held
// by the handle, the reader past it. Each allocation of a seek to 0 made to
// fail in turn: the seek returns 0, and the object the refused read held is
// gone (the seek's own entry invalidates the held view, so the handle
// cannot keep it): nothing is announced (the timestamp peek fails, its
// output untouched), and the reader, which a throwing seek leaves where it
// was, gives S next. Once no allocation fails, the seek lands on A (1).
// The same with the object only peeked: the handle forgets it too (the
// timestamp peek fails), but the reader's own peek is still pending, so the
// next peek names the same object again.
TEST(CabiSeekAlloc, ThrowingSeekDropsARefusedRead) {
  exempt_guard exempt;
  scratch_dir dir;
  const auto refused = secure_read_cases::with(blfx::test::ethernet_frame_ex_reference(), 54, 100, 2);
  int failures = 0;
  bool completed = false;
  for (int k = 0; k < 400; ++k) {
    SCOPED_TRACE(k);
    read_handle h(dir, "seek_refused.blf", blfx::test::one_container_file(blfx::test::around(refused)));
    expect_next_is(h.get(), id_a);
    VBLObjectHeaderBase base;
    ASSERT_TRUE(blfx::test::peek(h.get(), base));
    constexpr std::size_t size = 200;
    guarded_buffer b(size);
    b.put_base(base);
    ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), size), 0);
    const int before = cn::injected_failures();
    cn::fail_after(k);
    const int returned = BLSeekTime(h.get(), 0, nullptr, nullptr, 0);
    cn::fail_after(-1);
    if (cn::injected_failures() == before) {
      ASSERT_EQ(returned, 1);
      expect_next_is(h.get(), id_a);
      completed = true;
      break;
    }
    ++failures;
    EXPECT_EQ(returned, 0);
    std::uint64_t ts = canary;
    EXPECT_EQ(BLPeekTimestamp(h.get(), &base, &ts), 0);
    EXPECT_EQ(ts, canary);
    expect_next_is(h.get(), id_s);
  }
  EXPECT_TRUE(completed) << "the seek never ran without a failure";
  EXPECT_GE(failures, 1) << "no failure hit the seek";

  failures = 0;
  completed = false;
  for (int k = 0; k < 400; ++k) {
    SCOPED_TRACE(k);
    read_handle h(dir, "seek_peeked.blf", blfx::test::one_container_file(blfx::test::around(refused)));
    expect_next_is(h.get(), id_a);
    VBLObjectHeaderBase base;
    ASSERT_TRUE(blfx::test::peek(h.get(), base));
    const int before = cn::injected_failures();
    cn::fail_after(k);
    const int returned = BLSeekTime(h.get(), 0, nullptr, nullptr, 0);
    cn::fail_after(-1);
    if (cn::injected_failures() == before) {
      ASSERT_EQ(returned, 1);
      expect_next_is(h.get(), id_a);
      completed = true;
      break;
    }
    ++failures;
    EXPECT_EQ(returned, 0);
    std::uint64_t ts = canary;
    EXPECT_EQ(BLPeekTimestamp(h.get(), &base, &ts), 0);
    EXPECT_EQ(ts, canary);
    VBLObjectHeaderBase again = blfx::test::filled_base();
    ASSERT_EQ(BLPeekObject(h.get(), &again), 1);
    EXPECT_EQ(std::memcmp(&again, &base, sizeof base), 0);
    EXPECT_EQ(BLSkipObject(h.get(), &again), 1);
    expect_next_is(h.get(), id_s);
  }
  EXPECT_TRUE(completed) << "the seek never ran without a failure (peeked)";
  EXPECT_GE(failures, 1) << "no failure hit the seek (peeked)";
}
