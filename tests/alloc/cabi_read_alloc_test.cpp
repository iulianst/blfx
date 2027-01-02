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
// is allocated after the reader gave the object (the buffer's read record
// before it, and it stays): the object
// stays announced with its bytes held, and the retry reads it.
#include "../cabi/secure_read_cases.inc"


#include "blf_builder.hpp"
#include "counting_new.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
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

// Each allocation of the read of X made to fail in turn, a node for the
// read records among them when the read makes one (every sized read
// records its buffer, format-notes §18):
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

// A sized read that fails because its record could not be made still limits
// the free of its buffer (docs/format-notes.md §18). Shown with structures
// that name live blocks: a free that read past the size given would find one
// and return 1. `a`, read into before with a larger size, is given to a
// 16-byte read; `fresh`, never read into, likewise, until it is read into again; so is
// `second` after it, and a structure at any other address is freed in full as
// before. With `third` while `second` still waits, the size of `second` is no
// longer known, and a free of any address without a record reads nothing. The
// reads that were recorded stay freeable.
TEST(CabiReadAlloc, FailedRecordStillLimitsTheFree) {
  exempt_guard exempt;
  scratch_dir dir;
  const std::vector<std::byte> frame = blfx::test::ethernet_frame_ex_reference();
  read_handle h(dir, "record.blf", blfx::test::one_container_file({frame, frame, frame, frame, frame}));
  constexpr std::size_t size = 88 + 64;
  guarded_buffer a(size);
  guarded_buffer b(size);
  guarded_buffer c(size);
  guarded_buffer fresh(size);
  guarded_buffer second(size);
  guarded_buffer third(size);
  guarded_buffer other(size);
  guarded_buffer copied(size);
  VBLObjectHeaderBase base;
  for (guarded_buffer* into : {&a, &b, &c}) {
    ASSERT_TRUE(blfx::test::peek(h.get(), base));
    into->put_base(base);
    ASSERT_EQ(BLReadObjectSecure(h.get(), into->object(), size), 1);
  }
  std::memcpy(fresh.data(), b.data(), size);
  std::memcpy(second.data(), b.data(), size);
  std::memcpy(third.data(), b.data(), size);
  std::memcpy(copied.data(), c.data(), size);
  std::memcpy(other.data(), b.data(), size);
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  const auto failed_read = [&](guarded_buffer& into) {
    const int before = cn::injected_failures();
    cn::fail_after(0);
    const int returned = BLReadObjectSecure(h.get(), into.object(), 16);
    cn::fail_after(-1);
    EXPECT_EQ(cn::injected_failures(), before + 1);
    EXPECT_EQ(returned, 0);
  };
  failed_read(a);
  EXPECT_EQ(BLFreeObject(h.get(), a.object()), 0);
  failed_read(fresh);
  EXPECT_EQ(BLFreeObject(h.get(), fresh.object()), 0);
  failed_read(fresh);  // the same buffer again: still known
  EXPECT_EQ(BLFreeObject(h.get(), fresh.object()), 0);
  // The object is still announced, and a read into the same buffer records it.
  fresh.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h.get(), fresh.object(), size), 1);
  EXPECT_EQ(BLFreeObject(h.get(), fresh.object()), 1);
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  failed_read(second);
  EXPECT_EQ(BLFreeObject(h.get(), second.object()), 0);
  EXPECT_EQ(BLFreeObject(h.get(), copied.object()), 1);
  failed_read(third);
  EXPECT_EQ(BLFreeObject(h.get(), third.object()), 0);
  EXPECT_EQ(BLFreeObject(h.get(), second.object()), 0);
  EXPECT_EQ(BLFreeObject(h.get(), other.object()), 0);
  EXPECT_EQ(BLFreeObject(h.get(), b.object()), 1);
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
// (the handle's record of the buffer and the block of its parts): the read returns 0, writes nothing, leaves no block
// allocated, and the object stays announced (a second peek fails, the
// timestamp peek answers for it); the retry returns 1 with the parts, and
// S is next. The type-120 reference object, and a test structure whose
// text is converted to the platform's wchar_t (docs/format-notes.md §18).
// The object is the second of two alike after A: the first is skipped, or
// read and freed, so that the read under test runs both with no freed
// block to reuse and with one. Each case runs twice: once
// counting the read alone (no block left after a failure), once counting
// from before the handle is opened to after it is closed (every allocation
// released: nothing a failure left behind outlives the handle).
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
  constexpr std::size_t size = 88 + 64;  // larger than either structure
  for (const pointer_case& c : cases) {
    const std::string file_name = std::string("ptr_") + c.name + ".blf";
    const std::vector<std::byte> file = blfx::test::one_container_file(
        {blfx::test::can_at(1000000, id_a), c.object, c.object, blfx::test::can_at(3000000, id_s, 3)});
    for (const bool freed_first : {false, true}) {
      for (const bool whole_handle : {false, true}) {
        SCOPED_TRACE(std::string(c.name) + (freed_first ? " freed first" : " skipped first") +
                     (whole_handle ? ", whole handle" : ", read alone"));
        // Opens the file, passes over the first object (freed_first: reads
        // and frees it), peeks the second and reads it with the k-th
        // allocation failing (k < 0: none). Returns whether a failure was
        // injected; `completed` when the read ran without one. `counted`
        // false: the whole-handle window is not opened.
        const auto attempt = [&](int k, bool& completed, bool counted) {
          const bool whole = whole_handle && counted;
          const int before = cn::injected_failures();
          if (whole) {
            cn::reset();
          }
          {
            read_handle h(dir, file_name, file);
            expect_next_is(h.get(), id_a);
            VBLObjectHeaderBase first;
            EXPECT_TRUE(blfx::test::peek(h.get(), first));
            guarded_buffer b1(size);
            if (freed_first) {
              b1.put_base(first);
              EXPECT_EQ(BLReadObjectSecure(h.get(), b1.object(), size), 1);
              EXPECT_EQ(BLFreeObject(h.get(), b1.object()), 1);
            } else {
              EXPECT_EQ(BLSkipObject(h.get(), &first), 1);
            }
            VBLObjectHeaderBase base;
            EXPECT_TRUE(blfx::test::peek(h.get(), base));
            guarded_buffer b(size);
            b.put_base(base);
            if (!whole_handle) {
              cn::reset();
            }
            cn::fail_after(k);
            const int returned = BLReadObjectSecure(h.get(), b.object(), size);
            cn::fail_after(-1);
            if (!whole_handle) {
              // A block the first object's free kept is not allocated anew.
              const bool kept = freed_first && blfx::detail::cabi::keeps_freed_blocks();
              EXPECT_EQ(cn::snapshot().array_live, cn::injected_failures() == before && !kept ? 1 : 0)
                  << "a failed read left a block";
            }
            if (cn::injected_failures() == before) {
              EXPECT_EQ(returned, 1);
              EXPECT_EQ(blfx::test::part_bytes(blfx::test::slot_at(b, c.slot), c.first.size()), c.first);
              expect_next_is(h.get(), id_s);
              completed = true;
            } else {
              EXPECT_EQ(returned, 0);
              EXPECT_EQ(std::memcmp(b.data(), &base, sizeof base), 0);
              EXPECT_EQ(b.changed_from(16), 0u);
              std::uint64_t ts = canary;
              EXPECT_EQ(BLPeekTimestamp(h.get(), &base, &ts), 1);
              EXPECT_EQ(ts, 2000000u);
              VBLObjectHeaderBase again = blfx::test::filled_base();
              EXPECT_EQ(BLPeekObject(h.get(), &again), 0);
              EXPECT_EQ(BLReadObjectSecure(h.get(), b.object(), size), 1);
              EXPECT_EQ(blfx::test::part_bytes(blfx::test::slot_at(b, c.slot), c.first.size()), c.first);
              EXPECT_TRUE(b.guard_intact());
              expect_next_is(h.get(), id_s);
            }
          }
          if (whole) {
            const cn::stats seen = cn::snapshot();
            EXPECT_EQ(seen.live, 0) << "an allocation outlived the handle";
            EXPECT_EQ(seen.array_live, 0) << "a block outlived the handle";
          }
          return cn::injected_failures() != before;
        };
        // Once without a failure first: what the first handle of the run
        // allocates for good (the handle registry's buckets) is not counted.
        bool warmed = false;
        attempt(-1, warmed, false);
        ASSERT_TRUE(warmed);
        int failures = 0;
        bool completed = false;
        for (int k = 0; k < 200 && !completed; ++k) {
          SCOPED_TRACE(k);
          if (attempt(k, completed, true)) {
            ++failures;
          }
          if (::testing::Test::HasFailure()) {
            return;
          }
        }
        EXPECT_TRUE(completed) << "the read never ran without a failure";
        EXPECT_GE(failures, 1) << "no failure hit the read";
      }
    }
  }
}

// A read whose allocations fail in turn while earlier reads' blocks are
// held: every earlier block stays held with its bytes, and its free still
// finds it. The type-120 reference four times after A, each read into its
// own buffer and none freed; the failures start with the second (its block,
// its buffer's record, and the entry the block held before moves to).
TEST(CabiReadPtrAlloc, FailedAllocationKeepsEarlierBlocks) {
  exempt_guard exempt;
  scratch_dir dir;
  const std::vector<unsigned char> frame = {0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8, 0xA9};
  const auto object = blfx::test::ethernet_frame_ex_reference();
  const auto file =
      blfx::test::one_container_file({blfx::test::can_at(1000000, id_a), object, object, object, object});
  int failures = 0;
  bool completed = false;
  for (int k = 0; k < 200 && !completed; ++k) {
    SCOPED_TRACE(k);
    read_handle h(dir, "held.blf", file);
    expect_next_is(h.get(), id_a);
    std::vector<std::unique_ptr<guarded_buffer>> buffers;
    completed = true;
    for (int i = 0; i < 4; ++i) {
      buffers.push_back(std::make_unique<guarded_buffer>(72));
      guarded_buffer& b = *buffers.back();
      VBLObjectHeaderBase base;
      ASSERT_TRUE(blfx::test::peek(h.get(), base));
      b.put_base(base);
      const int before = cn::injected_failures();
      cn::reset();
      if (i != 0) {
        cn::fail_after(k);
      }
      int returned = BLReadObjectSecure(h.get(), b.object(), b.size());
      cn::fail_after(-1);
      if (cn::injected_failures() != before) {
        ++failures;
        completed = false;
        EXPECT_EQ(returned, 0);
        EXPECT_EQ(cn::snapshot().array_live, 0) << "a failed read left a block or freed an earlier one";
        returned = BLReadObjectSecure(h.get(), b.object(), b.size());
      }
      ASSERT_EQ(returned, 1);
      for (const auto& earlier : buffers) {
        ASSERT_EQ(blfx::test::part_bytes(blfx::test::slot_at(*earlier, 64), frame.size()), frame);
      }
    }
    for (const auto& b : buffers) {
      EXPECT_EQ(BLFreeObject(h.get(), b->object()), 1);
      EXPECT_EQ(BLFreeObject(h.get(), b->object()), 0);
    }
    if (::testing::Test::HasFailure()) {
      return;
    }
  }
  EXPECT_TRUE(completed) << "the reads never ran without a failure";
  EXPECT_GE(failures, 3) << "fewer failures than allocations the reads make";
}

// The block of a read holds its parts one after the other, each at the next
// multiple of 8 after the previous one's end (docs/format-notes.md §18):
// the bytes between two parts are zero, never what the allocator left
// there (it fills every allocation with 0xA5 here). A type-96 object
// (global marker, CAN_and_General §3.23: three parts after a 72-byte fixed
// part, length members at +48, +52 and +56) with parts of 1, 3 and 5
// bytes: the block holds the parts at 0, 8 and 16, so 7 + 5 gap bytes.
TEST(CabiReadPtrAlloc, AlignmentGapsAreZero) {
  scratch_dir dir;
  const std::uint32_t lengths[3] = {1, 3, 5};
  constexpr std::size_t fixed = 72;
  const std::size_t slots[3] = {blfx::test::win32 ? 60u : 64u, blfx::test::win32 ? 64u : 72u,
                                blfx::test::win32 ? 68u : 80u};
  const std::size_t mem = blfx::test::win32 ? 72 : 88;
  constexpr std::size_t osz = fixed + 1 + 3 + 5;
  auto object = blfx::test::case_object(96, static_cast<std::uint32_t>(osz), 1);
  std::size_t at = fixed;
  for (std::size_t j = 0; j < 3; ++j) {
    blfx::test::put_field(object, 48 + 4 * j, lengths[j], 4);
    for (std::uint32_t i = 0; i < lengths[j]; ++i) {
      object.at(at++) = static_cast<std::byte>(0xB0 + 0x10 * j + i);
    }
  }
  read_handle h(dir, "gaps.blf", blfx::test::around_padded(object, osz % 4));  // type 96 is padded (§7)
  expect_next_is(h.get(), id_a);
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  guarded_buffer b(mem);
  b.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), b.size()), 1);
  const unsigned char* block = blfx::test::slot_at(b, slots[0]);
  ASSERT_NE(block, nullptr);
  // The test's own precondition: the parts lie at 0, 8 and 16 of one block,
  // so there are gap bytes to look at.
  ASSERT_EQ(blfx::test::slot_at(b, slots[1]), block + 8);
  ASSERT_EQ(blfx::test::slot_at(b, slots[2]), block + 16);
  for (std::size_t j = 0; j < 3; ++j) {
    for (std::uint32_t i = 0; i < lengths[j]; ++i) {
      EXPECT_EQ(static_cast<std::size_t>(block[8 * j + i]), 0xB0 + 0x10 * j + i) << "part " << j << " byte " << i;
    }
    if (j < 2) {
      for (std::size_t i = lengths[j]; i < 8; ++i) {
        EXPECT_EQ(static_cast<unsigned>(block[8 * j + i]), 0u) << "gap after part " << j << ", byte " << i;
      }
    }
  }
  EXPECT_TRUE(b.guard_intact());
  expect_next_is(h.get(), id_s);
  EXPECT_EQ(BLFreeObject(h.get(), b.object()), 1);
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
