// Freeing what the C interface's reads hand out (docs/format-notes.md §18):
// BLFreeObject looks each pointer slot of the structure's type up among the
// blocks the handle handed out (a read record limits it to the slots that
// lay within the read's buffer size), frees a block it finds, counts the
// shared empty-part sentinel as released and ignores any other value; it
// never writes the structure. 1 for a type without pointers or when a slot
// named a block or the sentinel, else 0. The structures' numbers are
// written here by hand from the measured layouts (format-notes §17): type
// 6's text slots at 40 and 48 of 56 bytes on 64-bit targets (40 and 44 of
// 48 on 32-bit Windows), type 118's at 64, 72 and 80 of 88 (60, 64 and 68
// of 72). The allocation counts are in tests/alloc/cabi_free_alloc_test.cpp
// and the cases shared with them in secure_read_cases.inc.
#include "cabi_files.hpp"
#include "read_files.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {

using blfx::test::around_padded;
using blfx::test::case_object;
using blfx::test::expect_next_is;
using blfx::test::guarded_buffer;
using blfx::test::id_a;
using blfx::test::id_s;
using blfx::test::read_handle;
using blfx::test::scratch_dir;
using blfx::test::slot_at;
using blfx::test::win32;

// A type-6 object (CAN_and_General §3.10) with texts of `a` and `b` bytes
// (lengths at +32 and +36, the texts from +48), the file around it
// (type 6 is padded to a multiple of 4).
std::vector<std::byte> env_file(std::uint32_t a, std::uint32_t b) {
  auto o = case_object(6, 48 + a + b);
  blfx::test::put_field(o, 32, a, 4);
  blfx::test::put_field(o, 36, b, 4);
  return around_padded(o, o.size() % 4);
}

// Reads the object after A in `h` into `b` (its whole size): 1 expected.
void read_into(BLHANDLE h, guarded_buffer& b) {
  expect_next_is(h, id_a);
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h, base));
  b.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h, b.object(), b.size()), 1);
}

std::vector<unsigned char> bytes_of(const guarded_buffer& b) {
  return std::vector<unsigned char>(b.data(), b.data() + b.size() + 64);
}

}  // namespace

// Every part empty: each slot names the sentinel, which counts as
// released, so the free returns 1, and again for a second free (nothing
// was allocated, nothing is left to find). Type 6 with both lengths 0 and
// type 118 with all three 0. The structure is not written.
TEST(CabiFree, AllEmptyPartsReturns1) {
  scratch_dir dir;
  {
    read_handle h(dir, "env.blf", env_file(0, 0));
    guarded_buffer b(win32 ? 48 : 56);
    read_into(h.get(), b);
    ASSERT_NE(slot_at(b, 40), nullptr);
    ASSERT_NE(slot_at(b, win32 ? 44 : 48), nullptr);
    const auto image = bytes_of(b);
    EXPECT_EQ(BLFreeObject(h.get(), b.object()), 1);
    EXPECT_EQ(BLFreeObject(h.get(), b.object()), 1);
    EXPECT_EQ(bytes_of(b), image);
    expect_next_is(h.get(), id_s);
  }
  {
    read_handle h(dir, "ts.blf", around_padded(blfx::test::test_structure(2, {{}, {}, {}}), 0));
    guarded_buffer b(win32 ? 72 : 88);
    read_into(h.get(), b);
    const auto image = bytes_of(b);
    EXPECT_EQ(BLFreeObject(h.get(), b.object()), 1);
    EXPECT_EQ(bytes_of(b), image);
  }
}

// A type-6 object with texts of 3 and 4 bytes read with a buffer of
// exactly 24 bytes (no slot fits: none is filled, no block is made), then
// freed through that 24-byte buffer: the read record limits the free to
// the slots within 24 bytes, none, so nothing past byte 24 is read (on the
// sanitizer builds the buffer's end is reported) and the free returns 0.
TEST(CabiFree, SmallSizeReadThenFreeReadsNothingPast24) {
  scratch_dir dir;
  read_handle h(dir, "small.blf", env_file(3, 4));
  expect_next_is(h.get(), id_a);
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  guarded_buffer b(24, 0);  // exactly 24 bytes, no guard
  b.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), 24), 1);
  const std::vector<unsigned char> image(b.data(), b.data() + 24);
  EXPECT_EQ(BLFreeObject(h.get(), b.object()), 0);
  EXPECT_EQ(std::vector<unsigned char>(b.data(), b.data() + 24), image);
  expect_next_is(h.get(), id_s);
}

// A second free of a small read (the free keeps the buffer's read
// record): the type-6 object above read into an exact 24-byte heap buffer,
// freed twice. Both frees read nothing past byte 24 (the record survives
// the first free; on the sanitizer builds a read of the slots at 40 and 48
// is reported as a heap-buffer-overflow) and return 0; neither writes it.
TEST(CabiFree, SecondFreeOfSmallReadReadsNothingPast24) {
  scratch_dir dir;
  read_handle h(dir, "small2.blf", env_file(3, 4));
  expect_next_is(h.get(), id_a);
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  guarded_buffer b(24, 0);  // exactly 24 bytes, no guard
  b.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), 24), 1);
  const std::vector<unsigned char> image(b.data(), b.data() + 24);
  EXPECT_EQ(BLFreeObject(h.get(), b.object()), 0);
  EXPECT_EQ(BLFreeObject(h.get(), b.object()), 0);
  EXPECT_EQ(std::vector<unsigned char>(b.data(), b.data() + 24), image);
  expect_next_is(h.get(), id_s);
}

namespace {

// A, X (type 6, texts of 3 and 4 bytes), Y (type 6, both texts empty), S:
// type 6 is padded to a multiple of 4 (X: 55 bytes, 1 pad byte; Y: 48).
std::vector<std::byte> two_env_file() {
  auto x = case_object(6, 48 + 3 + 4);
  blfx::test::put_field(x, 32, 3, 4);
  blfx::test::put_field(x, 36, 4, 4);
  auto y = case_object(6, 48);
  blfx::test::put_field(y, 32, 0, 4);
  blfx::test::put_field(y, 36, 0, 4);
  std::vector<std::byte> payload;
  blfx::test::append(payload, blfx::test::can_at(1000000, id_a));
  blfx::test::append(payload, x, x.size() % 4);
  blfx::test::append(payload, y, y.size() % 4);
  blfx::test::append(payload, blfx::test::can_at(3000000, id_s, 3));
  blfx::test::blf_builder builder;
  builder.container(payload);
  return builder.bytes();
}

}  // namespace

// The read record of a buffer outlives its free and is replaced only by a
// later read into the same address. X read into a full-size buffer with a
// size of 24 and freed (0: no slot within 24 bytes). The same buffer, now
// holding a full structure whose slots name the sentinel (copied from
// another handle's read), is still freed through the slots within 24 bytes
// only: none, 0. Y read into it with its full size replaces the record:
// its free reads both slots and finds the sentinel, 1, and so does a
// second free (the record stays).
TEST(CabiFree, RecordKeptByTheFree) {
  scratch_dir dir;
  read_handle h(dir, "record.blf", two_env_file());
  expect_next_is(h.get(), id_a);
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  guarded_buffer b(win32 ? 48 : 56);
  b.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), 24), 1);
  EXPECT_EQ(BLFreeObject(h.get(), b.object()), 0);
  // Another handle's read of an all-empty type 6 into a second buffer:
  // its slots name the sentinel, the same address for every handle.
  read_handle other(dir, "empty.blf", env_file(0, 0));
  guarded_buffer e(win32 ? 48 : 56);
  read_into(other.get(), e);
  std::memcpy(b.data(), e.data(), e.size());
  EXPECT_EQ(BLFreeObject(h.get(), b.object()), 0);
  // Y, read with the structure's full size into the same buffer.
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  b.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), b.size()), 1);
  EXPECT_EQ(BLFreeObject(h.get(), b.object()), 1);
  EXPECT_EQ(BLFreeObject(h.get(), b.object()), 1);
  expect_next_is(h.get(), id_s);
}

// The calls that free nothing: a null structure, a handle the registry
// does not hold, a closed one and a write handle return 0; a structure of a
// type without pointers (a CAN message) returns 1; a pointer-type
// structure never read, whose slots hold values blfx never handed out, and
// a second free of a read structure return 0. None writes the structure.
TEST(CabiFree, ReturnValues) {
  scratch_dir dir;
  read_handle h(dir, "values.blf", blfx::test::one_container_file(
                                       blfx::test::around(blfx::test::ethernet_frame_ex_reference())));
  guarded_buffer x(72);
  read_into(h.get(), x);
  const auto image = bytes_of(x);
  EXPECT_EQ(BLFreeObject(h.get(), nullptr), 0);
  EXPECT_EQ(BLFreeObject(nullptr, x.object()), 0);
  EXPECT_EQ(BLFreeObject(BLINVALID_HANDLE_VALUE, x.object()), 0);
  BLHANDLE w = BLCreateFile(blfx::test::narrow(dir / "w.blf").c_str(), 0x40000000u);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLFreeObject(w, x.object()), 0);
  EXPECT_EQ(BLCloseHandle(w), 1);
  EXPECT_EQ(BLFreeObject(w, x.object()), 0);
  EXPECT_EQ(bytes_of(x), image);

  // A CAN message: no pointers.
  guarded_buffer can(56);
  std::memcpy(can.data(), blfx::test::can_at(1000000, id_a).data(), 56);
  EXPECT_EQ(BLFreeObject(h.get(), can.object()), 1);

  // A type-120 structure never read: its slot holds the test's own memory.
  std::vector<unsigned char> own(16, 0x11);
  guarded_buffer foreign(72);
  std::memcpy(foreign.data(), x.data(), 16);
  const unsigned char* p = own.data();
  std::memcpy(foreign.data() + 64, &p, sizeof p);
  const auto foreign_image = bytes_of(foreign);
  EXPECT_EQ(BLFreeObject(h.get(), foreign.object()), 0);
  EXPECT_EQ(bytes_of(foreign), foreign_image);
  EXPECT_EQ(own, std::vector<unsigned char>(16, 0x11));

  EXPECT_EQ(BLFreeObject(h.get(), x.object()), 1);
  EXPECT_EQ(BLFreeObject(h.get(), x.object()), 0);  // a second free
  EXPECT_EQ(bytes_of(x), image);
  expect_next_is(h.get(), id_s);
}
