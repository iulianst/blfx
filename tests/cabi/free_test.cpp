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

#if defined(__SANITIZE_ADDRESS__)
#define BLFX_TEST_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define BLFX_TEST_ASAN 1
#endif
#endif
#ifdef BLFX_TEST_ASAN
#include <sanitizer/asan_interface.h>
#endif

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

// Makes the bytes of `b` from `from` (by default its size) to the end of
// its `guard` unaddressable for AddressSanitizer while it lives (nothing
// without it), so that any read past `from` is reported, whatever lies
// after the allocation.
class poisoned_guard {
public:
  poisoned_guard(guarded_buffer& b, std::size_t guard) noexcept : poisoned_guard(b, guard, b.size()) {}
  poisoned_guard(guarded_buffer& b, std::size_t guard, std::size_t from) noexcept
      : at_(b.data() + from), n_(b.size() - from + guard) {
#ifdef BLFX_TEST_ASAN
    ASAN_POISON_MEMORY_REGION(at_, n_);
#endif
  }
  poisoned_guard(const poisoned_guard&) = delete;
  poisoned_guard& operator=(const poisoned_guard&) = delete;
  ~poisoned_guard() {
#ifdef BLFX_TEST_ASAN
    ASAN_UNPOISON_MEMORY_REGION(at_, n_);
#endif
  }

private:
  unsigned char* at_;
  std::size_t n_;
};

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

// A CAN XL frame (139) or error frame (140) with no data reads back with a
// null data pointer, as binlog 5.9.2 reads it (format-notes §12.1, §18);
// every other type's empty part names the shared empty-part address (type
// 6 here). The free of such a read returns 1, as for an empty part of
// another type, and releases nothing.
TEST(CabiFree, CanXlEmptyDataReadsAsNull) {
  scratch_dir dir;
  for (const std::uint32_t type : {139u, 140u}) {
    SCOPED_TRACE(type);
    const std::uint32_t fixed = type == 139 ? 136 : 144;
    auto o = case_object(type, fixed, 3);
    blfx::test::put_field(o, 20, fixed - 32, 2);
    blfx::test::put_field(o, type == 139 ? 52 : 60, 0, 2);
    read_handle h(dir, "xl" + std::to_string(type) + ".blf", around_padded(o, 0));
    guarded_buffer b(fixed + 8);
    read_into(h.get(), b);
    EXPECT_EQ(slot_at(b, fixed), nullptr);
    EXPECT_EQ(BLFreeObject(h.get(), b.object()), 1);
    EXPECT_EQ(BLFreeObject(h.get(), b.object()), 1);
    expect_next_is(h.get(), id_s);
  }
  read_handle h(dir, "env0.blf", env_file(0, 0));
  guarded_buffer b(win32 ? 48 : 56);
  read_into(h.get(), b);
  EXPECT_NE(slot_at(b, 40), nullptr);
  EXPECT_NE(slot_at(b, win32 ? 44 : 48), nullptr);
}

// A null CAN XL data slot counts as released only in a buffer the handle
// read into: a zeroed type-139 structure of the caller's own, never read
// into, frees nothing (0).
TEST(CabiFree, CanXlNullDataNotReadHereReturns0) {
  scratch_dir dir;
  read_handle h(dir, "xlown.blf", env_file(0, 0));
  VBLCANXLChannelFrame own;
  std::memset(&own, 0, sizeof own);
  own.mHeader.mBase.mObjectType = 139;
  ASSERT_EQ(own.mDynamic.mData, nullptr);
  EXPECT_EQ(BLFreeObject(h.get(), &own.mHeader.mBase), 0);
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

// A refused read records its buffer like a successful one (format-notes
// §18): an object whose length member runs past its end, refused by the
// object check with an exact 24-byte heap buffer, then freed through that
// buffer. The free reads only within the 24 bytes the read was given (the
// slots lie past them, in a guard the sanitizer builds poison, so a read of
// one is reported) and returns 0; it writes nothing, and a free after the
// skip is limited the same way. A type-65 object (text length 1000; its
// slot at 48) and a type-6 object (second text length 1000; slots at 40
// and 48).
TEST(CabiFree, RefusedReadThenFreeReadsNothingPast24) {
  scratch_dir dir;
  auto app_text = blfx::test::app_text_reference();
  blfx::test::put_field(app_text, 40, 1000, 4);
  auto env = case_object(6, 48 + 3 + 4);
  blfx::test::put_field(env, 32, 3, 4);
  blfx::test::put_field(env, 36, 1000, 4);
  struct refused_case {
    const char* name;
    std::vector<std::byte> file;
    std::uint32_t type;
  };
  const std::vector<refused_case> cases = {
      {"refused65.blf", blfx::test::one_container_file(blfx::test::around(app_text)), 65},
      {"refused6.blf", around_padded(env, env.size() % 4), 6},
  };
  for (const refused_case& c : cases) {
    SCOPED_TRACE(c.name);
    read_handle h(dir, c.name, c.file);
    expect_next_is(h.get(), id_a);
    VBLObjectHeaderBase base;
    ASSERT_TRUE(blfx::test::peek(h.get(), base));
    ASSERT_EQ(base.mObjectType, c.type);
    guarded_buffer b(24, 40);  // 24 bytes for the caller, then a 40-byte guard
    b.put_base(base);
    ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), 24), 0);
    const std::vector<unsigned char> image(b.data(), b.data() + 24);
    {
      const poisoned_guard poison(b, 40);
      EXPECT_EQ(BLFreeObject(h.get(), b.object()), 0);
      EXPECT_EQ(std::vector<unsigned char>(b.data(), b.data() + 24), image);
      EXPECT_EQ(BLSkipObject(h.get(), &base), 1);
      EXPECT_EQ(BLFreeObject(h.get(), b.object()), 0);
    }
    expect_next_is(h.get(), id_s);
  }
}

// A read refused by its size check, of a pointer type announced, with an
// exact 8-byte buffer: the record holds 8, fewer than a base header, so the
// free reads nothing at all (not even the type number at +12, which a
// sanitizer build reports) and returns 0.
TEST(CabiFree, SizeRefusedReadThenFreeReadsNothing) {
  scratch_dir dir;
  read_handle h(dir, "refused8.blf",
                blfx::test::one_container_file(blfx::test::around(blfx::test::ethernet_frame_ex_reference())));
  expect_next_is(h.get(), id_a);
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  guarded_buffer b(8, 0);  // exactly 8 bytes, no guard
  std::memcpy(b.data(), &base, 8);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), 8), 0);
  EXPECT_EQ(BLFreeObject(h.get(), b.object()), 0);
  EXPECT_EQ(BLSkipObject(h.get(), &base), 1);
  expect_next_is(h.get(), id_s);
}

// A read refused because its header names no announced object, its own
// header naming a pointer type (65) while a CAN message is announced: like
// every sized read it records the 24-byte buffer, so the free reads
// nothing past it (returns 0).
TEST(CabiFree, HeaderRefusedReadThenFreeReadsNothingPast24) {
  scratch_dir dir;
  read_handle h(dir, "header24.blf",
                blfx::test::one_container_file(blfx::test::around(blfx::test::app_text_reference())));
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  ASSERT_EQ(base.mObjectType, 86u);  // A
  guarded_buffer b(24, 0);  // exactly 24 bytes, no guard
  b.put_base(base);
  const std::uint32_t app_text = 65;
  std::memcpy(b.data() + 12, &app_text, sizeof app_text);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), 24), 0);
  EXPECT_EQ(BLFreeObject(h.get(), b.object()), 0);
  EXPECT_EQ(BLSkipObject(h.get(), &base), 1);  // A, still announced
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

// Every sized read records its buffer, whatever the type (format-notes
// §18): a read of a CAN message (A, type 86, no pointers) refused by its
// size check, with an exact 8-byte heap buffer, records 8, fewer than a
// base header, so the free reads nothing at all (not even the type number
// at +12, past the buffer's end, which a sanitizer build reports) and
// returns 0. A is still announced.
TEST(CabiFree, SizeRefusedNonPointerReadThenFreeReadsNothing) {
  scratch_dir dir;
  read_handle h(dir, "plain8.blf", two_env_file());
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  ASSERT_EQ(base.mObjectType, 86u);  // A
  guarded_buffer b(8, 0);  // exactly 8 bytes, no guard
  std::memcpy(b.data(), &base, 8);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), 8), 0);
  EXPECT_EQ(BLFreeObject(h.get(), b.object()), 0);
  EXPECT_EQ(BLSkipObject(h.get(), &base), 1);  // A, still announced
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  EXPECT_EQ(base.mObjectType, 6u);  // X next
}

// A refused read of a type without pointers replaces the record an earlier
// read left at the same address (format-notes §18): X (type 6) read into a
// buffer with the structure's full size and freed (1), Y skipped, then S
// (type 86) read into the same buffer with a size of 8, refused by the
// size check, its bytes from 8 on unaddressable in a sanitizer build. The
// record now holds 8, so the free reads nothing (not the type number at
// +12, nor X's slots) and returns 0. S is still announced.
TEST(CabiFree, SizeRefusedNonPointerReadReplacesTheRecord) {
  scratch_dir dir;
  read_handle h(dir, "replace8.blf", two_env_file());
  expect_next_is(h.get(), id_a);
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  ASSERT_EQ(base.mObjectType, 6u);  // X
  guarded_buffer b(win32 ? 48 : 56, 0);
  b.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), b.size()), 1);
  EXPECT_EQ(BLFreeObject(h.get(), b.object()), 1);
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  ASSERT_EQ(base.mObjectType, 6u);  // Y
  ASSERT_EQ(BLSkipObject(h.get(), &base), 1);
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  ASSERT_EQ(base.mObjectType, 86u);  // S
  b.put_base(base);
  {
    const poisoned_guard poison(b, 0, 8);
    ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), 8), 0);
    EXPECT_EQ(BLFreeObject(h.get(), b.object()), 0);
  }
  // S, still announced, reads with its full size.
  guarded_buffer s(56);
  s.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h.get(), s.object(), s.size()), 1);
  std::uint32_t id = 0;
  std::memcpy(&id, s.data() + 36, sizeof id);
  EXPECT_EQ(id, id_s);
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

// A free through another handle releases nothing (format-notes §18): two
// read handles on the file A, T (a type-65 application text "ABCDEFGH"),
// S each read T into a buffer of their own, so each holds one block. The
// free of the first handle's buffer through the second returns 0 (no slot
// names a block the second handed out; the sentinel is not involved, the
// text is not empty) and writes nothing; the first handle's block is still
// there (its text readable; a sanitizer build reports a read of a freed
// block) until the first handle's own free, which returns 1. The second
// handle's own block is freed by its own free.
TEST(CabiFree, FreeThroughAnotherHandleReleasesNothing) {
  scratch_dir dir;
  const auto file = blfx::test::one_container_file(blfx::test::around(blfx::test::app_text_reference()));
  read_handle a(dir, "a.blf", file);
  read_handle b(dir, "b.blf", file);
  const std::size_t size = win32 ? 48 : 56;
  const std::size_t slot = win32 ? 44 : 48;
  guarded_buffer x(size);
  read_into(a.get(), x);
  guarded_buffer y(size);
  read_into(b.get(), y);
  const unsigned char* on_a = slot_at(x, slot);
  const unsigned char* on_b = slot_at(y, slot);
  ASSERT_NE(on_a, nullptr);
  ASSERT_NE(on_b, nullptr);
  ASSERT_NE(on_a, on_b);
  const auto image = bytes_of(x);
  EXPECT_EQ(BLFreeObject(b.get(), x.object()), 0);
  EXPECT_EQ(bytes_of(x), image);
  EXPECT_EQ(std::memcmp(on_a, "ABCDEFGH", 8), 0);
  EXPECT_EQ(BLFreeObject(a.get(), x.object()), 1);
  EXPECT_EQ(BLFreeObject(a.get(), x.object()), 0);  // released once
  EXPECT_EQ(std::memcmp(on_b, "ABCDEFGH", 8), 0);
  EXPECT_EQ(BLFreeObject(b.get(), y.object()), 1);
  expect_next_is(a.get(), id_s);
  expect_next_is(b.get(), id_s);
}

namespace {

// A, T1 (type 65, "ABCDEFGH"), T2 (type 65, "abcdefgh"), S.
std::vector<std::byte> two_text_file() {
  const auto t1 = blfx::test::app_text_reference();
  auto t2 = blfx::test::app_text_reference();
  for (std::size_t i = 0; i < 8; ++i) {
    t2.at(48 + i) = static_cast<std::byte>('a' + i);
  }
  std::vector<std::byte> payload;
  blfx::test::append(payload, blfx::test::can_at(1000000, id_a));
  blfx::test::append(payload, t1, 0);
  blfx::test::append(payload, t2, 0);
  blfx::test::append(payload, blfx::test::can_at(3000000, id_s, 3));
  blfx::test::blf_builder builder;
  builder.container(payload);
  return builder.bytes();
}

}  // namespace

// Repeated reads into one buffer without a free (format-notes §18): every
// block a read hands out stays the handle's until it is freed or the
// handle is closed; a later read into the same buffer frees nothing. T1
// read into the buffer, a copy of the structure kept, then T2 read into
// the same buffer: T1's text is still readable (a sanitizer build reports a
// read of a freed block), T2's slot names a block of its own. The free of
// the buffer releases T2's block alone (1, then 0); T1's text is still
// readable and its block is released through the copy, which names it (1,
// then 0).
TEST(CabiFree, RepeatedReadsIntoOneBufferKeepEveryBlock) {
  scratch_dir dir;
  read_handle h(dir, "twice.blf", two_text_file());
  const std::size_t size = win32 ? 48 : 56;
  const std::size_t slot = win32 ? 44 : 48;
  guarded_buffer b(size);
  read_into(h.get(), b);
  const unsigned char* first = slot_at(b, slot);
  ASSERT_NE(first, nullptr);
  guarded_buffer copy(size);
  std::memcpy(copy.data(), b.data(), size);

  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  ASSERT_EQ(base.mObjectType, 65u);
  b.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), b.size()), 1);
  const unsigned char* second = slot_at(b, slot);
  ASSERT_NE(second, nullptr);
  ASSERT_NE(second, first);
  EXPECT_EQ(std::memcmp(first, "ABCDEFGH", 8), 0);
  EXPECT_EQ(std::memcmp(second, "abcdefgh", 8), 0);

  EXPECT_EQ(BLFreeObject(h.get(), b.object()), 1);
  EXPECT_EQ(BLFreeObject(h.get(), b.object()), 0);
  EXPECT_EQ(std::memcmp(first, "ABCDEFGH", 8), 0);
  EXPECT_EQ(BLFreeObject(h.get(), copy.object()), 1);
  EXPECT_EQ(BLFreeObject(h.get(), copy.object()), 0);
  expect_next_is(h.get(), id_s);
}
