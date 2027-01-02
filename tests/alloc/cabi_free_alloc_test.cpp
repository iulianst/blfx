// Freeing through the C interface with the counting allocator
// (docs/format-notes.md §18): a free releases exactly the block it finds
// (frees it, or keeps it for the next read) and allocates nothing; a second free, or a free whose slots name memory
// blfx never handed out (the caller's own, an address inside a block,
// anything else), releases nothing; the close releases every block still
// outstanding. Blocks are blfx's operator new[] allocations, so their
// releases show in the array-form counts.
#include "cabi/read_blocks.hpp"

#include "../cabi/cabi_files.hpp"
#include "../cabi/read_files.hpp"
#include "counting_new.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

namespace {

namespace cn = blfx::test::counting_new;
using blfx::test::expect_next_is;
using blfx::test::guarded_buffer;
using blfx::test::id_a;
using blfx::test::read_handle;
using blfx::test::scratch_dir;
using blfx::test::slot_at;

// The type-118 structure (CAN_and_General §3.34) and its text slots, by
// hand (format-notes §17): 88 bytes, slots at 64, 72 and 80 on 64-bit
// targets; 72 bytes, slots at 60, 64 and 68 on 32-bit Windows.
constexpr std::size_t ts_size = blfx::test::win32 ? 72 : 88;
constexpr std::size_t ts_slot[3] = {blfx::test::win32 ? 60u : 64u, blfx::test::win32 ? 64u : 72u,
                                    blfx::test::win32 ? 68u : 80u};

// Reads the object after A in `h` into `b` (its whole size).
void read_into(BLHANDLE h, guarded_buffer& b) {
  expect_next_is(h, id_a);
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h, base));
  b.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h, b.object(), b.size()), 1);
}

// A file whose object after A is the type-118 reference (texts "ab", "cd",
// "efg": one block holding all three).
std::vector<std::byte> test_structure_file() {
  return blfx::test::one_container_file(blfx::test::around(blfx::test::test_structure_reference(2)));
}

// The counts of a call, between reset() and snapshot().
template <class F>
cn::stats counted(F&& call) {
  cn::reset();
  call();
  return cn::snapshot();
}

// What a free of a small block gives back to the allocator: nothing where
// the handle keeps one freed block for the next read.
std::int64_t freed_at_once() { return blfx::detail::cabi::keeps_freed_blocks() ? 0 : 1; }

}  // namespace

// The first free releases the block (at most one array-form deallocation,
// no allocation) and returns 1; the second finds nothing: 0, nothing released.
TEST(CabiFree, DoubleFree) {
  scratch_dir dir;
  read_handle h(dir, "double.blf", test_structure_file());
  guarded_buffer b(ts_size);
  read_into(h.get(), b);
  int returned = -1;
  const cn::stats first = counted([&] { returned = BLFreeObject(h.get(), b.object()); });
  EXPECT_EQ(returned, 1);
  EXPECT_EQ(first.count, 0u);
  EXPECT_EQ(first.array_live, -freed_at_once());
  const cn::stats second = counted([&] { returned = BLFreeObject(h.get(), b.object()); });
  EXPECT_EQ(returned, 0);
  EXPECT_EQ(second.count, 0u);
  EXPECT_EQ(second.array_live, 0);
}

// Slots naming memory blfx did not hand out as a block: the test's own
// heap buffer, the second and third parts of a live block (inside it, not
// its start), and an arbitrary value. Each free returns 0 and releases
// nothing; the block is still released by a free of the structure read.
TEST(CabiFree, ForeignPointer) {
  scratch_dir dir;
  read_handle h(dir, "foreign.blf", test_structure_file());
  guarded_buffer x(ts_size);
  read_into(h.get(), x);
  const unsigned char* block = slot_at(x, ts_slot[0]);
  ASSERT_NE(block, nullptr);

  auto own = std::make_unique<unsigned char[]>(16);
  const unsigned char* inside1 = slot_at(x, ts_slot[1]);
  const unsigned char* inside2 = slot_at(x, ts_slot[2]);
  ASSERT_EQ(inside1, block + 8);
  ASSERT_EQ(inside2, block + 16);
  const auto arbitrary = reinterpret_cast<const unsigned char*>(std::uintptr_t{0x1230});
  for (const unsigned char* p : {static_cast<const unsigned char*>(own.get()), inside1, inside2, arbitrary}) {
    guarded_buffer f(ts_size);
    std::memcpy(f.data(), x.data(), ts_size);
    for (const std::size_t at : ts_slot) {
      std::memcpy(f.data() + at, &p, sizeof p);
    }
    int returned = -1;
    const cn::stats s = counted([&] { returned = BLFreeObject(h.get(), f.object()); });
    EXPECT_EQ(returned, 0);
    EXPECT_EQ(s.count, 0u);
    EXPECT_EQ(s.array_live, 0);
  }
  int returned = -1;
  const cn::stats s = counted([&] { returned = BLFreeObject(h.get(), x.object()); });
  EXPECT_EQ(returned, 1);
  EXPECT_EQ(s.array_live, -freed_at_once());
}

// Two blocks outstanding at the close: the close releases both, so two more
// arrays than the close of the same handle state whose blocks were freed
// first, less the one freed block that handle kept (the reader's own
// buffers are the same in both).
TEST(CabiFree, CloseFreesOutstanding) {
  scratch_dir dir;
  const auto file = blfx::test::one_container_file(
      {blfx::test::can_at(1000000, id_a), blfx::test::test_structure_reference(2), blfx::test::ethernet_frame_ex_reference()});
  std::int64_t live[2] = {0, 0};
  for (const bool free_first : {false, true}) {
    SCOPED_TRACE(free_first);
    blfx::test::write_file(dir / "close.blf", file);
    BLHANDLE h = BLCreateFile(blfx::test::narrow(dir / "close.blf").c_str(), blfx::test::cabi_read_mode);
    ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
    guarded_buffer a(ts_size);
    read_into(h, a);
    VBLObjectHeaderBase base;
    ASSERT_TRUE(blfx::test::peek(h, base));
    guarded_buffer b(72);
    b.put_base(base);
    ASSERT_EQ(BLReadObjectSecure(h, b.object(), b.size()), 1);
    if (free_first) {
      EXPECT_EQ(BLFreeObject(h, a.object()), 1);
      EXPECT_EQ(BLFreeObject(h, b.object()), 1);
    }
    VBLObjectHeaderBase end;
    EXPECT_FALSE(blfx::test::peek(h, end));
    int closed = -1;
    const cn::stats s = counted([&] { closed = BLCloseHandle(h); });
    EXPECT_EQ(closed, 1);
    live[free_first ? 1 : 0] = s.array_live;
  }
  EXPECT_EQ(live[0], live[1] - 1 - freed_at_once());
}

// A close gives back everything its handle allocated: the reader, the blocks
// and records of its reads (into many buffers, none freed) and the
// attributes set on it. Only the entry itself is kept, for the next handle,
// so after a first open and close nothing is left over however many follow,
// and the next handle starts without the last one's attributes.
TEST(CabiFree, CloseFreesEverythingTheHandleHeld) {
  scratch_dir dir;
  std::vector<std::vector<std::byte>> objects;
  for (int i = 0; i < 40; ++i) {
    objects.push_back(blfx::test::test_structure_reference(2));
  }
  blfx::test::write_file(dir / "all.blf", blfx::test::one_container_file(objects));
  const std::string name = blfx::test::narrow(dir / "all.blf");
  std::vector<std::unique_ptr<guarded_buffer>> buffers;
  for (int i = 0; i < 40; ++i) {
    buffers.push_back(std::make_unique<guarded_buffer>(ts_size));
  }
  const auto use = [&] {
    BLHANDLE h = BLCreateFile(name.c_str(), blfx::test::cabi_read_mode);
    EXPECT_NE(h, BLINVALID_HANDLE_VALUE);
    std::uint32_t attributes = 1;
    EXPECT_EQ(BLGetNumCommentAttributes(h, &attributes), 1);
    EXPECT_EQ(attributes, 0u);
    for (const auto& b : buffers) {
      VBLObjectHeaderBase base;
      EXPECT_TRUE(blfx::test::peek(h, base));
      b->put_base(base);
      EXPECT_EQ(BLReadObjectSecure(h, b->object(), b->size()), 1);
    }
    EXPECT_EQ(BLSetCommentAttributeString(h, L"name", L"a value too long to be kept inside a string"), 1);
    EXPECT_EQ(BLCloseHandle(h), 1);
  };
  use();
  const cn::stats s = counted([&] {
    for (int i = 0; i < 5; ++i) {
      use();
    }
  });
  EXPECT_GT(s.count, 0u);
  EXPECT_EQ(s.live, 0);
}

// A read after a free allocates nothing where the handle keeps the freed
// block, and its block alone elsewhere. The type-118 reference twice after
// A, both read into one buffer (its read record made by the first read):
// with the first object still held, the second read allocates its block and
// an entry for the first one's.
TEST(CabiFree, ReadAfterFreeAllocatesNoMore) {
  scratch_dir dir;
  const auto file = blfx::test::one_container_file({blfx::test::can_at(1000000, id_a),
                                                    blfx::test::test_structure_reference(2),
                                                    blfx::test::test_structure_reference(2)});
  for (const bool free_first : {true, false}) {
    SCOPED_TRACE(free_first ? "first freed" : "first held");
    read_handle h(dir, free_first ? "reuse_freed.blf" : "reuse_held.blf", file);
    guarded_buffer b(ts_size);
    read_into(h.get(), b);
    if (free_first) {
      ASSERT_EQ(BLFreeObject(h.get(), b.object()), 1);
    }
    VBLObjectHeaderBase base;
    ASSERT_TRUE(blfx::test::peek(h.get(), base));
    b.put_base(base);
    int returned = -1;
    const cn::stats s = counted([&] { returned = BLReadObjectSecure(h.get(), b.object(), b.size()); });
    ASSERT_EQ(returned, 1);
    if (free_first) {
      EXPECT_EQ(static_cast<std::int64_t>(s.array_count), freed_at_once());
      EXPECT_EQ(s.count, s.array_count) << "a read after a free allocated more than its block";
    } else {
      EXPECT_EQ(s.array_count, 1u);  // the block
      EXPECT_GT(s.count, s.array_count) << "the contrast: a read with a block held allocates an entry";
    }
    EXPECT_EQ(BLFreeObject(h.get(), b.object()), 1);
  }
}
