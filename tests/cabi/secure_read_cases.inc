// Shared cases of the C interface's sized read, BLReadObjectSecure
// (docs/format-notes.md §18). Compiled into two executables: the C
// interface tests (BLFX_TEST_COUNTING_NEW=0), which run under
// AddressSanitizer on the sanitizer builds, where the caller's buffers of
// an exact size make every read or write past them a report; and the
// allocation tests (BLFX_TEST_COUNTING_NEW=1, CTest names prefixed
// "alloc."), whose counting operator new asserts that a refused read
// allocates nothing. Public API only, apart from the counting allocator.
//
// The files hold three objects: A (a 56-byte CAN message at 1 ms, id
// 0x111), the case object, and S (a 56-byte CAN message at 3 ms, id
// 0x333); the caller's buffer is `size` bytes of 0xCC followed by 64 guard
// bytes of 0xCC in the same allocation.
#include "read_files.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#ifndef BLFX_TEST_COUNTING_NEW
#error "BLFX_TEST_COUNTING_NEW must be defined to 0 or 1 by the target"
#endif
#if BLFX_TEST_COUNTING_NEW
#include "counting_new.hpp"
#endif

namespace secure_read_cases {

using blfx::test::around;
using blfx::test::expect_next_is;
using blfx::test::guarded_buffer;
using blfx::test::id_a;
using blfx::test::id_s;
using blfx::test::read_handle;
using blfx::test::scratch_dir;

// An allocation window around the calls that must not allocate: counted on
// the allocation tests' build, nothing on the other.
class allocation_window {
public:
  allocation_window() noexcept {
#if BLFX_TEST_COUNTING_NEW
    blfx::test::counting_new::reset();
#endif
  }
  allocation_window(const allocation_window&) = delete;
  allocation_window& operator=(const allocation_window&) = delete;
  // Ends the window: how many allocations it saw (always 0 without the
  // counting allocator).
  std::uint64_t close() noexcept {
#if BLFX_TEST_COUNTING_NEW
    return blfx::test::counting_new::snapshot().count;
#else
    return 0;
#endif
  }
};

// Reads the object a peek of `h` announces with a buffer of `size` bytes:
// the return value, and the buffer.
struct read_result {
  int returned = -1;
  guarded_buffer buffer;
};

inline read_result read_next(BLHANDLE h, std::size_t size) {
  VBLObjectHeaderBase base;
  read_result r{-1, guarded_buffer(size)};
  if (!blfx::test::peek(h, base)) {
    ADD_FAILURE() << "no object to peek";
    return r;
  }
  r.buffer.put_base(base);
  r.returned = BLReadObjectSecure(h, r.buffer.object(), size);
  return r;
}

// `object` read after A, with `size`: 1; the first min(size, osz) bytes the
// object's, then zeros up to `size`, the guard untouched, and S next.
inline void expect_read_as_stored(const scratch_dir& dir, const std::vector<std::byte>& object, std::size_t size,
                                  const std::string& name) {
  SCOPED_TRACE(name + " read with size " + std::to_string(size));
  read_handle h(dir, around(object), name.c_str());
  expect_next_is(h.get(), id_a);
  read_result r = read_next(h.get(), size);
  ASSERT_EQ(r.returned, 1);
  const auto want = blfx::test::uchars(object);
  for (std::size_t i = 0; i < size; ++i) {
    const unsigned char expected = i < want.size() ? want[i] : 0;
    ASSERT_EQ(r.buffer[i], expected) << "byte " << i;
  }
  EXPECT_TRUE(r.buffer.guard_intact());
  expect_next_is(h.get(), id_s);
}

// Objects that are not pointer types are copied as stored, whatever their
// size and their members say: CAN FD 64 at its full 144 bytes, in short
// forms (16, 32, 71 and 72 bytes), with lengths or offsets that point past
// it, and read with buffers smaller than the object (format-notes §13,
// §18).
TEST(CabiRead, NonPointerVerbatim) {
  scratch_dir dir;
  constexpr std::size_t full = 144;
  constexpr std::size_t big = full + 64;  // the structure's size + 64
  const auto reference = blfx::test::canfd64(full);
  expect_read_as_stored(dir, reference, big, "full");

  // The size field read back is the object's size on disk.
  {
    read_handle h(dir, around(reference), "size_field");
    expect_next_is(h.get(), id_a);
    read_result r = read_next(h.get(), big);
    ASSERT_EQ(r.returned, 1);
    std::uint32_t size_field = 0;
    std::memcpy(&size_field, r.buffer.data() + 8, sizeof size_field);
    EXPECT_EQ(size_field, full);
  }

  for (const std::uint32_t osz : {16u, 32u, 71u, 72u}) {
    expect_read_as_stored(dir, blfx::test::canfd64(osz), big, "short_" + std::to_string(osz));
  }

  // Lengths and offsets the read neither checks nor changes: 64 valid data
  // bytes with DLC 15 where 8 are meaningful; 0xFF valid data bytes; an
  // extension offset of 200, 140 (the size - 4) and 0xFF.
  struct patch {
    std::size_t at;
    std::uint8_t value;
  };
  const std::vector<std::vector<patch>> patches = {
      {{33, 15}, {34, 64}}, {{34, 0xFF}}, {{67, 200}}, {{67, 140}}, {{67, 0xFF}}};
  int n = 0;
  for (const auto& p : patches) {
    auto o = reference;
    for (const auto& field : p) {
      blfx::test::put_field(o, field.at, field.value, 1);
    }
    expect_read_as_stored(dir, o, big, "patched_" + std::to_string(n++));
  }

  // The CAN FD 64 error frame at 32 bytes.
  expect_read_as_stored(dir, blfx::test::canfd64(32, 104), big, "error_frame_32");

  // Buffers smaller than the object: exactly `size` bytes written.
  for (const std::size_t size : {std::size_t{16}, std::size_t{32}, std::size_t{71}, std::size_t{143}}) {
    expect_read_as_stored(dir, reference, size, "small_" + std::to_string(size));
  }
}

// A type whose structure holds pointers is not read by this version: 0,
// nothing written, nothing allocated, and the object stays announced (a
// second peek fails) until a skip passes over it.
TEST(CabiRead, PointerTypeRefusedForNow) {
  scratch_dir dir;
  read_handle h(dir, around(blfx::test::ethernet_frame_ex_reference()), "pointer.blf");
  expect_next_is(h.get(), id_a);
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  ASSERT_EQ(base.mObjectType, 120u);
  ASSERT_EQ(base.mObjectSize, 74u);
  guarded_buffer b(72 + 64);  // the 64-bit structure's size + 64
  b.put_base(base);           // then 0xCC to the guard's end
  EXPECT_EQ(b.changed_from(16), 0u);
  allocation_window w;
  const int returned = BLReadObjectSecure(h.get(), b.object(), b.size());
  const std::uint64_t allocations = w.close();
  EXPECT_EQ(returned, 0);
  EXPECT_EQ(allocations, 0u);
  EXPECT_EQ(std::memcmp(b.data(), &base, sizeof base), 0);
  EXPECT_EQ(b.changed_from(16), 0u);  // buffer and guard untouched
  VBLObjectHeaderBase again;
  EXPECT_FALSE(blfx::test::peek(h.get(), again));
  EXPECT_EQ(BLSkipObject(h.get(), &base), 1);
  expect_next_is(h.get(), id_s);
}

// The size is checked before the caller's header is read: a buffer of
// exactly 8 bytes, declared as 8, is never read (AddressSanitizer would
// report a read of its +12).
TEST(CabiRead, SizeCheckedBeforeBase) {
  scratch_dir dir;
  read_handle h(dir, around(blfx::test::ethernet_frame_ex_reference()), "size8.blf");
  expect_next_is(h.get(), id_a);
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  guarded_buffer b(8, 0);  // exactly 8 bytes, no guard
  std::memcpy(b.data(), &base, 8);
  allocation_window w;
  const int returned = BLReadObjectSecure(h.get(), b.object(), 8);
  const std::uint64_t allocations = w.close();
  EXPECT_EQ(returned, 0);
  EXPECT_EQ(allocations, 0u);
  // Still announced.
  EXPECT_EQ(BLSkipObject(h.get(), &base), 1);
  expect_next_is(h.get(), id_s);
}

// Every check that fails writes no byte of the buffer, allocates nothing
// and leaves the announced object announced: a read without a peek, sizes
// 0, 1 and 15, a zeroed header, a header naming another type or signature,
// and a pointer type.
TEST(CabiRead, FailedChecksWriteAndAllocateNothing) {
  scratch_dir dir;
  const auto a = blfx::test::can_at(1000000, id_a);
  read_handle h(dir, {a, blfx::test::can_at(2000000, 0x222, 2), blfx::test::ethernet_frame_ex_reference(),
                      blfx::test::can_at(3000000, id_s, 3)},
                "checks.blf");
  guarded_buffer b(56);
  std::memcpy(b.data(), a.data(), 16);  // A's base header, as a peek would give it
  const std::vector<unsigned char> image(b.data(), b.data() + 56 + 64);
  const auto unchanged = [&] { return std::vector<unsigned char>(b.data(), b.data() + 56 + 64) == image; };

  // No peek yet.
  {
    allocation_window w;
    const int returned = BLReadObjectSecure(h.get(), b.object(), 56);
    const std::uint64_t allocations = w.close();
    EXPECT_EQ(returned, 0);
    EXPECT_EQ(allocations, 0u);
    EXPECT_TRUE(unchanged());
  }

  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  for (const std::size_t size : {std::size_t{0}, std::size_t{1}, std::size_t{15}}) {
    SCOPED_TRACE(size);
    allocation_window w;
    const int returned = BLReadObjectSecure(h.get(), b.object(), size);
    const std::uint64_t allocations = w.close();
    EXPECT_EQ(returned, 0);
    EXPECT_EQ(allocations, 0u);
    EXPECT_TRUE(unchanged());
  }
  struct wrong {
    const char* what;
    std::size_t at;
    std::uint32_t value;
  };
  for (const wrong& x : {wrong{"zeroed", 0, 0}, wrong{"type 87", 12, 87}, wrong{"signature", 0, 0x4A424F4D}}) {
    SCOPED_TRACE(x.what);
    guarded_buffer other(56);
    std::memcpy(other.data(), a.data(), 16);
    if (std::string(x.what) == "zeroed") {
      std::memset(other.data(), 0, 16);
    } else {
      std::memcpy(other.data() + x.at, &x.value, sizeof x.value);
    }
    const std::vector<unsigned char> other_image(other.data(), other.data() + 56 + 64);
    allocation_window w;
    const int returned = BLReadObjectSecure(h.get(), other.object(), 56);
    const std::uint64_t allocations = w.close();
    EXPECT_EQ(returned, 0);
    EXPECT_EQ(allocations, 0u);
    EXPECT_EQ(std::vector<unsigned char>(other.data(), other.data() + 56 + 64), other_image);
  }
  // A is still announced: a second peek fails, and A reads.
  VBLObjectHeaderBase again;
  EXPECT_FALSE(blfx::test::peek(h.get(), again));
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), 56), 1);
  EXPECT_EQ(std::memcmp(b.data(), a.data(), 56), 0);

  expect_next_is(h.get(), 0x222);
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  ASSERT_EQ(base.mObjectType, 120u);
  {
    guarded_buffer p(72);
    p.put_base(base);
    const std::vector<unsigned char> p_image(p.data(), p.data() + 72 + 64);
    allocation_window w;
    const int returned = BLReadObjectSecure(h.get(), p.object(), 72);
    const std::uint64_t allocations = w.close();
    EXPECT_EQ(returned, 0);
    EXPECT_EQ(allocations, 0u);
    EXPECT_EQ(std::vector<unsigned char>(p.data(), p.data() + 72 + 64), p_image);
  }
  EXPECT_EQ(BLSkipObject(h.get(), &base), 1);
  expect_next_is(h.get(), id_s);
}

}  // namespace secure_read_cases
