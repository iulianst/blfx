// Shared cases of the C interface's sized read, BLReadObjectSecure
// (docs/format-notes.md §18), for the types copied as stored and for the
// types whose structure holds pointers, and of freeing what such a read
// hands out, BLFreeObject. Compiled into two executables: the C
// interface tests (BLFX_TEST_COUNTING_NEW=0), which run under
// AddressSanitizer on the sanitizer builds, where the caller's buffers of
// an exact size make every read or write past them a report; and the
// allocation tests (BLFX_TEST_COUNTING_NEW=1, CTest names prefixed
// "alloc."), whose counting operator new asserts that a refused read
// allocates no block (at most a node for the read records, which every
// sized read updates) and that a read allocates
// exactly the block its parts need. Public API only, apart from the counting allocator.
//
// The files hold three objects: A (a 56-byte CAN message at 1 ms, id
// 0x111), the case object, and S (a 56-byte CAN message at 3 ms, id
// 0x333); the caller's buffer is `size` bytes of 0xCC followed by 64 guard
// bytes of 0xCC in the same allocation.
#include "read_files.hpp"

#include <blfx/binlog_compat.h>
#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#ifndef BLFX_TEST_COUNTING_NEW
#error "BLFX_TEST_COUNTING_NEW must be defined to 0 or 1 by the target"
#endif
#if BLFX_TEST_COUNTING_NEW
#include "cabi/read_blocks.hpp"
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
    const auto seen = blfx::test::counting_new::snapshot();
    arrays_ = seen.array_count;
    array_bytes_ = seen.array_total;
    array_live_ = seen.array_live;
    return seen.count;
#else
    return 0;
#endif
  }
  // After close(): the array-form allocations (blfx's blocks) it saw and
  // their bytes (always 0 without the counting allocator).
  std::uint64_t arrays() const noexcept { return arrays_; }
  std::uint64_t array_bytes() const noexcept { return array_bytes_; }
  // After close(): array-form allocations minus deallocations in the
  // window, earlier allocations freed in it included (always 0 without the
  // counting allocator).
  std::int64_t array_live() const noexcept { return array_live_; }

private:
  std::uint64_t arrays_ = 0;
  std::uint64_t array_bytes_ = 0;
  std::int64_t array_live_ = 0;
};

// Whether this build counts allocations.
constexpr bool counting = BLFX_TEST_COUNTING_NEW != 0;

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

// The size is checked before the caller's header is read: a buffer of
// exactly 8 bytes, declared as 8, is never read (AddressSanitizer would
// report a read of its +12). Every sized read records its buffer, so the
// refused read records it with its 8 bytes (format-notes §18): the first
// call allocates no block (at most a record node); a repeated call
// replaces the record in place and allocates nothing.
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
  (void)w.close();
  EXPECT_EQ(returned, 0);
  EXPECT_EQ(w.arrays(), 0u);  // the read record only, no block
  allocation_window again;
  EXPECT_EQ(BLReadObjectSecure(h.get(), b.object(), 8), 0);
  EXPECT_EQ(again.close(), 0u);
  // Still announced.
  EXPECT_EQ(BLSkipObject(h.get(), &base), 1);
  expect_next_is(h.get(), id_s);
}

// Every check that fails writes no byte of the buffer and leaves the
// announced object announced: a read without a peek, sizes 0, 1 and 15, a
// zeroed header, a header naming another type or signature, and a
// pointer-type object whose part runs past its end (a frame length of 11
// where 10 bytes follow). None allocates a block. Every sized read records
// its buffer (format-notes §18): the first read into a buffer address
// allocates no block (at most a record node), and later reads into the same
// address replace the record in place and allocate nothing.
TEST(CabiRead, FailedChecksWriteAndAllocateNothing) {
  scratch_dir dir;
  const auto a = blfx::test::can_at(1000000, id_a);
  auto past_end = blfx::test::ethernet_frame_ex_reference();
  blfx::test::put_field(past_end, 54, 11, 2);
  read_handle h(dir, {a, blfx::test::can_at(2000000, 0x222, 2), past_end, blfx::test::can_at(3000000, id_s, 3)},
                "checks.blf");
  guarded_buffer b(56);
  std::memcpy(b.data(), a.data(), 16);  // A's base header, as a peek would give it
  const std::vector<unsigned char> image(b.data(), b.data() + 56 + 64);
  const auto unchanged = [&] { return std::vector<unsigned char>(b.data(), b.data() + 56 + 64) == image; };

  // No peek yet: the first read into b, which records it, then a second,
  // which replaces that record in place.
  {
    allocation_window w;
    const int returned = BLReadObjectSecure(h.get(), b.object(), 56);
    (void)w.close();
    EXPECT_EQ(returned, 0);
    EXPECT_EQ(w.arrays(), 0u);  // the read record only, no block
    EXPECT_TRUE(unchanged());
    allocation_window again;
    EXPECT_EQ(BLReadObjectSecure(h.get(), b.object(), 56), 0);
    EXPECT_EQ(again.close(), 0u);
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
    (void)w.close();
    EXPECT_EQ(returned, 0);
    EXPECT_EQ(w.arrays(), 0u);  // the read record of a new address only, no block
    EXPECT_EQ(std::vector<unsigned char>(other.data(), other.data() + 56 + 64), other_image);
    // A repeated read into the same buffer replaces its record in place.
    allocation_window again;
    EXPECT_EQ(BLReadObjectSecure(h.get(), other.object(), 56), 0);
    EXPECT_EQ(again.close(), 0u);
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
    (void)w.close();
    EXPECT_EQ(returned, 0);
    EXPECT_EQ(w.arrays(), 0u);  // the read record only, no block
    EXPECT_EQ(w.array_live(), 0);
    EXPECT_EQ(std::vector<unsigned char>(p.data(), p.data() + 72 + 64), p_image);
  }
  EXPECT_EQ(BLSkipObject(h.get(), &base), 1);
  expect_next_is(h.get(), id_s);
}

// ---------------------------------------------------------------------------
// The types whose structure holds pointers (docs/format-notes.md §17, §18).
// The expected structures are written here by hand per target from the
// measured layouts and the reference library's observed reads, never from
// sizeof or blfx's tables: the 64-bit numbers (Windows x64 and Linux
// x86-64) and, under _WIN32 && !_WIN64, the 32-bit Windows ones.

using blfx::test::slot_bytes;
using blfx::test::wchars;
using blfx::test::win32;

// A pointer slot of the expected structure and the bytes its part holds.
struct expected_slot {
  std::size_t at = 0;
  std::vector<unsigned char> content;
};

// The structure a read with a buffer at least its size gives: `image`, its
// bytes with every pointer slot zero, and its slots.
struct expected_form {
  std::vector<unsigned char> image;
  std::vector<expected_slot> slots;
};

inline void put_u32(std::vector<unsigned char>& v, std::size_t at, std::uint32_t x) {
  for (std::size_t i = 0; i < 4; ++i) {
    v.at(at + i) = static_cast<unsigned char>((x >> (8 * i)) & 0xFF);
  }
}

// The bytes [from, to) of `object` at the same offsets of `image`.
inline void keep(std::vector<unsigned char>& image, const std::vector<unsigned char>& object, std::size_t from,
                 std::size_t to) {
  for (std::size_t i = from; i < to; ++i) {
    image.at(i) = object.at(i);
  }
}

// Type 65 (CAN_and_General §3.21): the header, source, reserved and text
// length (0..43) as on disk; 64-bit: 44..47 an alignment gap, the text's
// slot at 48, 56 bytes, size field 56 + 8; 32-bit Windows: the slot at 44,
// 48 bytes, size field 48 + 8.
inline expected_form app_text_form() {
  const auto o = blfx::test::uchars(blfx::test::app_text_reference());
  const std::vector<unsigned char> text = {'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H'};
  expected_form e;
  if (win32) {
    e.image.assign(48, 0);
    keep(e.image, o, 0, 44);
    put_u32(e.image, 8, 56);
    e.slots = {{44, text}};
  } else {
    e.image.assign(56, 0);
    keep(e.image, o, 0, 44);
    put_u32(e.image, 8, 64);
    e.slots = {{48, text}};
  }
  return e;
}

// Type 120 (Ethernet §3.6): 0..63 as on disk, the frame data's slot at 64,
// 72 bytes on every target (32-bit Windows: 68..71 tail padding), size
// field the size on disk, 74.
inline expected_form frame_ex_form() {
  const auto o = blfx::test::uchars(blfx::test::ethernet_frame_ex_reference());
  expected_form e;
  e.image.assign(72, 0);
  keep(e.image, o, 0, 64);
  put_u32(e.image, 8, 74);
  std::vector<unsigned char> frame;
  for (unsigned char i = 0; i < 10; ++i) {
    frame.push_back(static_cast<unsigned char>(0xA0 + i));
  }
  e.slots = {{64, frame}};
  return e;
}

// Type 118 (CAN_and_General §3.34) read from a file of `width`-byte units:
// 0..37 and 40..59 as on disk (38..39 an alignment gap); 64-bit: 60..63 a
// gap, the slots at 64, 72 and 80, 88 bytes, size field 88 + 7 units x
// wchar_t (Linux 116, Windows x64 102); 32-bit Windows: the slots at 60, 64
// and 68, 72 bytes, size field 72 + 7 x 2 = 86. The texts in wchar_t
// units.
inline expected_form test_structure_form(int width) {
  const auto o = blfx::test::uchars(blfx::test::test_structure_reference(width));
  expected_form e;
  const std::vector<unsigned char> ab = wchars({'a', 'b'}), cd = wchars({'c', 'd'}), efg = wchars({'e', 'f', 'g'});
  if (win32) {
    e.image.assign(72, 0);
    keep(e.image, o, 0, 38);
    keep(e.image, o, 40, 60);
    put_u32(e.image, 8, 86);
    e.slots = {{60, ab}, {64, cd}, {68, efg}};
  } else {
    e.image.assign(88, 0);
    keep(e.image, o, 0, 38);
    keep(e.image, o, 40, 60);
#if defined(_WIN32)
    put_u32(e.image, 8, 102);
#else
    put_u32(e.image, 8, 116);
#endif
    e.slots = {{64, ab}, {72, cd}, {80, efg}};
  }
  return e;
}

// Types 139 and 140 (CAN_and_General §3.39, §3.40): the static part's
// members as on disk, its alignment gaps zero, the data's slot at 136 /
// 144, 144 / 152 bytes on every target (32-bit Windows: 4 bytes of tail
// padding after the slot), size field the size on disk, 141 / 149.
inline expected_form can_xl_form(std::uint32_t type) {
  const auto o = blfx::test::uchars(blfx::test::can_xl_reference(type));
  expected_form e;
  std::vector<unsigned char> data;
  for (unsigned char i = 0; i < 5; ++i) {
    data.push_back(static_cast<unsigned char>(0xD0 + i));
  }
  if (type == 139) {
    e.image.assign(144, 0);
    keep(e.image, o, 0, 35);  // gaps 35, 42..43, 49, 59, 65..67
    keep(e.image, o, 36, 42);
    keep(e.image, o, 44, 49);
    keep(e.image, o, 50, 59);
    keep(e.image, o, 60, 65);
    keep(e.image, o, 68, 136);
    put_u32(e.image, 8, 141);
    e.slots = {{136, data}};
  } else {
    e.image.assign(152, 0);
    keep(e.image, o, 0, 33);  // gaps 33..35, 67, 78..79, 92..95
    keep(e.image, o, 36, 67);
    keep(e.image, o, 68, 78);
    keep(e.image, o, 80, 92);
    keep(e.image, o, 96, 144);
    put_u32(e.image, 8, 149);
    e.slots = {{144, data}};
  }
  return e;
}

// Checks a buffer of `size` bytes after a read that returned 1: each slot
// lying wholly within `size` names, outside the buffer, a part holding its
// content; every other byte below `size` is the image's (a slot `size` cuts
// is zero there), zero past the image; the guard is intact.
inline void expect_form(const guarded_buffer& b, std::size_t size, const expected_form& e) {
  std::vector<bool> in_slot(size, false);
  for (const expected_slot& slot : e.slots) {
    if (slot.at + slot_bytes > size) {
      continue;  // cut: compared with the image's zeros below
    }
    for (std::size_t i = slot.at; i < slot.at + slot_bytes; ++i) {
      in_slot[i] = true;
    }
    const unsigned char* p = blfx::test::slot_at(b, slot.at);
    ASSERT_NE(p, nullptr) << "slot " << slot.at;
    EXPECT_TRUE(blfx::test::outside(b, p, slot.content.size())) << "slot " << slot.at;
    EXPECT_EQ(blfx::test::part_bytes(p, slot.content.size()), slot.content) << "slot " << slot.at;
  }
  std::size_t wrong = 0, first_wrong = 0;
  for (std::size_t i = 0; i < size; ++i) {
    if (in_slot[i]) {
      continue;
    }
    const unsigned char expected = i < e.image.size() ? e.image[i] : 0;
    if (b[i] != expected) {
      first_wrong = wrong == 0 ? i : first_wrong;
      ++wrong;
    }
  }
  EXPECT_EQ(wrong, 0u) << "first wrong byte " << first_wrong << ": " << int{b[first_wrong]};
  EXPECT_TRUE(b.guard_intact());
}

// The reference objects of the reads (65 "ABCDEFGH", 120 A0..A9, 118 at
// width 2 and 4), with their structure's size, their disk fixed part, the
// block bytes a read with the structure's size + 64 allocates (each part
// at the next multiple of 8: 65 8; 120 10; 118 Linux 8 + 8 + 12 at 0, 8,
// 16: 28, Windows 4 + 4 + 6: 22), and the block bytes of the small buffers
// 16, 32, fixed part - 1 and structure size - 1 (0 for none: only the
// parts whose whole slot fits are copied).
struct reference_case {
  std::string name;
  std::vector<std::byte> object;
  expected_form form;
  std::size_t struct_size = 0;
  std::size_t fixed = 0;
  std::uint64_t block = 0;
  std::array<std::uint64_t, 4> small_blocks{};
};

inline std::vector<reference_case> reference_cases() {
  std::vector<reference_case> v;
  v.push_back({"app_text", blfx::test::app_text_reference(), app_text_form(), win32 ? 48u : 56u, 48, 8, {0, 0, 0, 0}});
  // 120 at 71: 64-bit, the slot 64..71 is cut; 32-bit Windows, 64..67 fits.
  v.push_back({"frame_ex", blfx::test::ethernet_frame_ex_reference(), frame_ex_form(), 72, 64, 10,
               {0, 0, 0, win32 ? 10u : 0u}});
#if defined(_WIN32)
  constexpr std::uint64_t wide_block = 22, wide_two = 12;  // 4 at 0, 4 at 8 (+ 6 at 16)
#else
  constexpr std::uint64_t wide_block = 28, wide_two = 16;  // 8 at 0, 8 at 8 (+ 12 at 16)
#endif
  for (const int width : {2, 4}) {
    // At structure size - 1 the first two slots fit and the third is cut.
    v.push_back({"test_structure_" + std::to_string(width), blfx::test::test_structure_reference(width),
                 test_structure_form(width), win32 ? 72u : 88u, 60, wide_block, {0, 0, 0, wide_two}});
  }
  // 139 at 143 and 140 at 151: 64-bit, the slot is cut; 32-bit Windows, its
  // 4 bytes fit.
  v.push_back({"can_xl_frame", blfx::test::can_xl_reference(139), can_xl_form(139), 144, 136, 5,
               {0, 0, 0, win32 ? 5u : 0u}});
  v.push_back({"can_xl_error_frame", blfx::test::can_xl_reference(140), can_xl_form(140), 152, 144, 5,
               {0, 0, 0, win32 ? 5u : 0u}});
  return v;
}

// A reference object read with its structure's size + 64: 1; the structure
// as expected, zeros after it, the guard intact; one block of the parts'
// bytes; S next, and it reads back; the parts unchanged after that.
TEST(CabiReadPtr, MatchedFullBuffer) {
  scratch_dir dir;
  for (const reference_case& c : reference_cases()) {
    SCOPED_TRACE(c.name);
    read_handle h(dir, "full_" + c.name + ".blf", blfx::test::one_container_file(around(c.object)));
    expect_next_is(h.get(), id_a);
    const std::size_t size = c.struct_size + 64;
    read_result r{-1, guarded_buffer(size)};
    VBLObjectHeaderBase base;
    ASSERT_TRUE(blfx::test::peek(h.get(), base));
    r.buffer.put_base(base);
    allocation_window w;
    r.returned = BLReadObjectSecure(h.get(), r.buffer.object(), size);
    w.close();
    ASSERT_EQ(r.returned, 1);
    expect_form(r.buffer, size, c.form);
    if (counting) {
      EXPECT_EQ(w.arrays(), 1u);
      EXPECT_EQ(w.array_bytes(), c.block);
    }
    expect_next_is(h.get(), id_s);
    // The parts are copies the handle owns, not views of the reader's
    // buffers: unchanged after the reader has moved on (on the sanitizer
    // builds each object the reader hands out is its own allocation, freed
    // when the reader moves on).
    VBLObjectHeaderBase end;
    EXPECT_FALSE(blfx::test::peek(h.get(), end));
    expect_form(r.buffer, size, c.form);
  }
}

// The reference objects read with buffers of 16 and 32 bytes, the disk
// fixed part - 1 and the structure's size - 1: 1; exactly `size` bytes
// written, the structure's bytes except that a slot the size cuts is zero;
// a block only for the parts whose whole slot fits; S next.
TEST(CabiReadPtr, MatchedSmallBuffers) {
  scratch_dir dir;
  for (const reference_case& c : reference_cases()) {
    const std::array<std::size_t, 4> sizes = {16, 32, c.fixed - 1, c.struct_size - 1};
    for (std::size_t k = 0; k < sizes.size(); ++k) {
      const std::size_t size = sizes[k];
      SCOPED_TRACE(c.name + " read with size " + std::to_string(size));
      read_handle h(dir, "small_" + c.name + "_" + std::to_string(size) + ".blf",
                    blfx::test::one_container_file(around(c.object)));
      expect_next_is(h.get(), id_a);
      VBLObjectHeaderBase base;
      ASSERT_TRUE(blfx::test::peek(h.get(), base));
      guarded_buffer b(size);
      b.put_base(base);
      allocation_window w;
      const int returned = BLReadObjectSecure(h.get(), b.object(), size);
      w.close();
      ASSERT_EQ(returned, 1);
      expect_form(b, size, c.form);
      if (counting) {
        EXPECT_EQ(w.arrays(), c.small_blocks[k] == 0 ? 0u : 1u);
        EXPECT_EQ(w.array_bytes(), c.small_blocks[k]);
      }
      expect_next_is(h.get(), id_s);
    }
  }
}

// One object the object check refuses: its name, bytes, inner pad and the
// buffer size it is read with.
struct refusal {
  std::string name;
  std::vector<std::byte> object;
  std::size_t pad = 0;
  std::size_t size = 200;  // larger than every structure here
};

inline std::vector<std::byte> with(std::vector<std::byte> o, std::size_t at, std::uint64_t value, int width) {
  blfx::test::put_field(o, at, value, width);
  return o;
}

// The object check's refusals (format-notes §18): (a) an object shorter
// than its disk fixed part (120 below 64, 118 below 60, 65 below 48, its
// lengths as far as it holds them those of the reference); (b) exactly the
// fixed part with lengths that are not 0; (c) a length past the object's
// end, up to the member's largest value; (d) a short 120 read with a buffer
// of 16 bytes (the check does not depend on the size); (e) a 118 whose
// bytes after the fixed part fit neither width exactly; and a type-6
// environment variable of 44 bytes (fixed part 48) whose lengths say 1000
// and 1000.
inline std::vector<refusal> refusals() {
  using blfx::test::case_object;
  std::vector<refusal> v;
  for (const std::uint32_t osz : {16u, 32u, 63u}) {
    auto o = case_object(120, osz);
    if (osz >= 56) {
      blfx::test::put_field(o, 54, 10, 2);
    }
    v.push_back({"a_frame_ex_" + std::to_string(osz), o});
  }
  for (const std::uint32_t osz : {16u, 32u, 59u}) {
    auto o = case_object(118, osz);
    if (osz >= 56) {
      blfx::test::put_field(o, 48, 2, 4);
      blfx::test::put_field(o, 52, 2, 4);
    }
    v.push_back({"a_test_structure_" + std::to_string(osz), o});
  }
  for (const std::uint32_t osz : {16u, 32u, 47u}) {
    v.push_back({"a_app_text_" + std::to_string(osz), case_object(65, osz), osz % 4});  // 65 is padded
  }
  v.push_back({"b_frame_ex", with(case_object(120, 64), 54, 10, 2)});
  {
    auto o = case_object(118, 60);
    blfx::test::put_field(o, 48, 2, 4);
    blfx::test::put_field(o, 52, 2, 4);
    blfx::test::put_field(o, 56, 3, 4);
    v.push_back({"b_test_structure", o});
  }
  v.push_back({"b_app_text", with(case_object(65, 48), 40, 8, 4)});
  for (const std::uint64_t n : {11u, 100u, 0xFFFFu}) {
    v.push_back({"c_frame_ex_" + std::to_string(n), with(blfx::test::ethernet_frame_ex_reference(), 54, n, 2)});
  }
  for (const std::uint64_t n : {4u, 50u, 0xFFFFFFFFu}) {
    v.push_back({"c_test_structure_text_" + std::to_string(n),
                 with(blfx::test::test_structure_reference(2), 56, n, 4)});
  }
  v.push_back({"c_test_structure_name_huge", with(blfx::test::test_structure_reference(2), 48, 0xFFFFFFFFu, 4)});
  for (const std::uint64_t n : {9u, 100u, 0xFFFFFFFFu}) {
    v.push_back({"c_app_text_" + std::to_string(n), with(blfx::test::app_text_reference(), 40, n, 4)});
  }
  // Types 139 and 140 (unpadded): one byte short of the fixed part, and a
  // data length one past the object and at its largest value.
  for (const std::uint32_t type : {139u, 140u}) {
    const std::uint32_t fixed = type == 139 ? 136 : 144;
    const std::size_t length_at = type == 139 ? 52 : 60;
    const std::string name = type == 139 ? "can_xl_frame" : "can_xl_error_frame";
    v.push_back({"a_" + name + "_" + std::to_string(fixed - 1), with(case_object(type, fixed - 1, 3), length_at, 0, 2)});
    for (const std::uint64_t n : {6u, 0xFFFFu}) {
      v.push_back({"c_" + name + "_" + std::to_string(n), with(blfx::test::can_xl_reference(type), length_at, n, 2)});
    }
  }
  v.push_back({"d_frame_ex_32_size_16", case_object(120, 32), 0, 16});
  {
    // 16 bytes after the fixed part: 14 at width 2, 28 at width 4.
    auto o = blfx::test::test_structure_reference(2);
    o.push_back(std::byte{0x61});
    o.push_back(std::byte{0x62});
    blfx::test::put_field(o, 8, o.size(), 4);
    v.push_back({"e_test_structure_76", o});
    // Lengths 0/0/0 and 2 bytes after the fixed part.
    auto z = case_object(118, 62);
    blfx::test::put_field(z, 48, 0, 4);
    blfx::test::put_field(z, 52, 0, 4);
    blfx::test::put_field(z, 56, 0, 4);
    v.push_back({"e_test_structure_62", z});
  }
  {
    auto o = case_object(6, 44);
    blfx::test::put_field(o, 32, 1000, 4);
    blfx::test::put_field(o, 36, 1000, 4);
    v.push_back({"environment_variable_44", o});  // 44 % 4 = 0: no pad
  }
  return v;
}

// Each refused object: 0 twice, nothing written, the object still
// announced, then skipped with its header, S next (read_files.hpp).
TEST(CabiReadPtr, ObjectCheckRefuses) {
  scratch_dir dir;
  for (const refusal& c : refusals()) {
    blfx::test::expect_refused(dir, c.name, c.object, c.pad, c.size);
  }
}

// A refused read allocates no block and leaves none allocated: the
// allocation tests count every allocation of the read, the first (which
// takes the object from the reader) and a second. The first records the
// buffer (format-notes §18: every sized read records its buffer's address
// and size), its only allocation; the second replaces that record in place
// and allocates nothing.
TEST(CabiReadPtr, FailureLeavesNoAllocation) {
  scratch_dir dir;
  for (const refusal& c : refusals()) {
    SCOPED_TRACE(c.name);
    read_handle h(dir, "noalloc_" + c.name + ".blf", blfx::test::around_padded(c.object, c.pad));
    expect_next_is(h.get(), id_a);
    VBLObjectHeaderBase base;
    ASSERT_TRUE(blfx::test::peek(h.get(), base));
    guarded_buffer b(c.size);
    b.put_base(base);
    for (int attempt = 0; attempt < 2; ++attempt) {
      allocation_window w;
      const int returned = BLReadObjectSecure(h.get(), b.object(), c.size);
      const std::uint64_t allocations = w.close();
      EXPECT_EQ(returned, 0);
      EXPECT_EQ(w.arrays(), 0u);
      EXPECT_EQ(w.array_live(), 0);
      if (attempt == 1) {
        EXPECT_EQ(allocations, 0u);
      }
    }
    EXPECT_EQ(BLSkipObject(h.get(), &base), 1);
    expect_next_is(h.get(), id_s);
  }
}

// Wide text converted to the platform's wchar_t (format-notes §14, §18):
// one U+FFFD for each unit that is not a character, the pairs joined or
// split, every part counted before anything is allocated (also with a
// buffer whose size holds the length members and no slot), the length
// members and the size field in converted units. At equal widths the units
// are copied as they are, invalid ones included.
TEST(CabiReadPtr, WideConversion) {
  scratch_dir dir;
  struct wide_case {
    std::string name;
    std::vector<std::byte> object;
    std::array<std::uint32_t, 3> lengths;
    std::array<std::vector<unsigned char>, 3> texts;
    std::uint32_t size_field;
    std::uint64_t block;  // read with the structure's size + 64
  };
  std::vector<wide_case> cases;
  const std::size_t struct_size = win32 ? 72 : 88;
  const std::array<std::size_t, 3> slots = win32 ? std::array<std::size_t, 3>{60, 64, 68}
                                                 : std::array<std::size_t, 3>{64, 72, 80};
#if defined(_WIN32)
  // A 4-byte file read with a 2-byte wchar_t: 0x110000 and 0xDC00 are not
  // characters, U+1F600 is the pair D83D DE00. Size field 88 (32-bit: 72)
  // + (1 + 1 + 4) x 2. Block: 2 at 0, 2 at 8, 8 at 16.
  cases.push_back({"utf32_to_utf16",
                   blfx::test::test_structure(4, {{'x'}, {'y'}, {0x110000, 0xDC00, 0x1F600}}),
                   {1, 1, 4},
                   {wchars({'x'}), wchars({'y'}), wchars({0xFFFD, 0xFFFD, 0xD83D, 0xDE00})},
                   win32 ? 84u : 100u,
                   24});
  // Equal widths: a lone high surrogate is copied as it is. Size field 88
  // (72) + (1 + 1 + 2) x 2.
  cases.push_back({"utf16_verbatim", blfx::test::test_structure(2, {{'x'}, {'y'}, {0xD800, 'A'}}),
                   {1, 1, 2}, {wchars({'x'}), wchars({'y'}), wchars({0xD800, 'A'})}, win32 ? 80u : 96u, 20});
  const std::size_t no_slot = win32 ? 60 : 64;  // holds the length members, no slot
  const std::size_t counted = 0;                // the case read with `no_slot`
#else
  // A 2-byte file read with a 4-byte wchar_t: a lone high surrogate D800,
  // the pair D83D DE00 and "A" give U+FFFD, U+1F600, "A". Size field 88 +
  // (1 + 1 + 3) x 4. Block: 4 at 0, 4 at 8, 12 at 16.
  cases.push_back({"utf16_to_utf32", blfx::test::test_structure(2, {{'x'}, {'y'}, {0xD800, 0xD83D, 0xDE00, 'A'}}),
                   {1, 1, 3}, {wchars({'x'}), wchars({'y'}), wchars({0xFFFD, 0x1F600, 'A'})}, 108, 28});
  // D800 D800 DC00: the first high surrogate is unpaired, the second pairs
  // with DC00. Size field 88 + (1 + 1 + 2) x 4.
  cases.push_back({"unpaired_then_pair", blfx::test::test_structure(2, {{'x'}, {'y'}, {0xD800, 0xD800, 0xDC00}}),
                   {1, 1, 2}, {wchars({'x'}), wchars({'y'}), wchars({0xFFFD, 0x10000})}, 104, 24});
  // A pair split across the name and the text: two U+FFFD. Size field 88 +
  // (1 + 2 + 2) x 4. Block: 4 at 0, 8 at 8, 8 at 16.
  cases.push_back({"pair_split_across_parts",
                   blfx::test::test_structure(2, {{'x'}, {'n', 0xD83D}, {0xDE00, 'z'}}),
                   {1, 2, 2}, {wchars({'x'}), wchars({'n', 0xFFFD}), wchars({0xFFFD, 'z'})}, 108, 24});
  // Equal widths: a value above 0x10FFFF is copied as it is. Size field 88
  // + (1 + 1 + 2) x 4.
  cases.push_back({"utf32_verbatim", blfx::test::test_structure(4, {{'x'}, {'y'}, {0x110000, 'A'}}),
                   {1, 1, 2}, {wchars({'x'}), wchars({'y'}), wchars({0x110000, 'A'})}, 104, 24});
  const std::size_t no_slot = 64;  // holds the length members, no slot
  const std::size_t counted = 0;   // the case read with `no_slot`
#endif
  for (const wide_case& c : cases) {
    SCOPED_TRACE(c.name);
    {
      read_handle h(dir, "wide_" + c.name + ".blf", blfx::test::one_container_file(around(c.object)));
      expect_next_is(h.get(), id_a);
      VBLObjectHeaderBase base;
      ASSERT_TRUE(blfx::test::peek(h.get(), base));
      const std::size_t size = struct_size + 64;
      guarded_buffer b(size);
      b.put_base(base);
      allocation_window w;
      const int returned = BLReadObjectSecure(h.get(), b.object(), size);
      w.close();
      ASSERT_EQ(returned, 1);
      for (std::size_t j = 0; j < 3; ++j) {
        EXPECT_EQ(blfx::test::u32_at(b, 48 + 4 * j), c.lengths[j]) << "length " << j;
        EXPECT_EQ(blfx::test::part_bytes(blfx::test::slot_at(b, slots[j]), c.texts[j].size()), c.texts[j])
            << "text " << j;
      }
      EXPECT_EQ(blfx::test::u32_at(b, 8), c.size_field);
      EXPECT_TRUE(b.guard_intact());
      if (counting) {
        EXPECT_EQ(w.arrays(), 1u);
        EXPECT_EQ(w.array_bytes(), c.block);
      }
      expect_next_is(h.get(), id_s);
    }
    if (&c != &cases[counted]) {
      continue;
    }
    // The same object with a buffer that holds the length members and no
    // slot: the lengths and the size field still count the converted units
    // of every part, and no block is made.
    read_handle h(dir, "wide_no_slot_" + c.name + ".blf", blfx::test::one_container_file(around(c.object)));
    expect_next_is(h.get(), id_a);
    VBLObjectHeaderBase base;
    ASSERT_TRUE(blfx::test::peek(h.get(), base));
    guarded_buffer b(no_slot);
    b.put_base(base);
    allocation_window w;
    ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), no_slot), 1);
    w.close();
    for (std::size_t j = 0; j < 3; ++j) {
      EXPECT_EQ(blfx::test::u32_at(b, 48 + 4 * j), c.lengths[j]) << "length " << j;
    }
    EXPECT_EQ(blfx::test::u32_at(b, 8), c.size_field);
    for (std::size_t i = 60; i < no_slot; ++i) {
      EXPECT_EQ(b[i], 0u) << "byte " << i;
    }
    EXPECT_TRUE(b.guard_intact());
    EXPECT_EQ(w.arrays(), 0u);
    expect_next_is(h.get(), id_s);
  }
}

// Parts lie in one block, each at the next multiple of 8 after the one
// before it, the first non-empty part whose slot fits at the block's start
// (format-notes §18): a global marker (type 96, CAN_and_General §3.23)
// with texts of 3, 5 and 7 bytes reads them at +0, +8 and +16 of one
// 23-byte block; one whose first text is empty gives the sentinel for it,
// and the others at +0 and +8 of a 15-byte block.
TEST(CabiReadPtr, PartsEightByteAligned) {
  scratch_dir dir;
  const std::array<std::size_t, 3> slots = win32 ? std::array<std::size_t, 3>{60, 64, 68}
                                                 : std::array<std::size_t, 3>{64, 72, 80};
  const std::size_t struct_size = win32 ? 72 : 88;
  struct marker_case {
    std::string name;
    std::array<std::uint32_t, 3> lengths;
    std::uint64_t block;
  };
  for (const marker_case& c : {marker_case{"3_5_7", {3, 5, 7}, 23}, marker_case{"0_5_7", {0, 5, 7}, 15}}) {
    SCOPED_TRACE(c.name);
    const std::uint32_t osz = 72 + c.lengths[0] + c.lengths[1] + c.lengths[2];
    auto o = blfx::test::case_object(96, osz);
    std::size_t at = 72;
    std::array<std::vector<unsigned char>, 3> texts;
    for (std::size_t j = 0; j < 3; ++j) {
      blfx::test::put_field(o, 48 + 4 * j, c.lengths[j], 4);
      for (std::uint32_t i = 0; i < c.lengths[j]; ++i) {
        texts[j].push_back(static_cast<unsigned char>(0xA0 + 0x10 * j + i));
        o.at(at++) = static_cast<std::byte>(texts[j].back());
      }
    }
    read_handle h(dir, "marker_" + c.name + ".blf", blfx::test::around_padded(o, osz % 4));  // 96 is padded
    expect_next_is(h.get(), id_a);
    VBLObjectHeaderBase base;
    ASSERT_TRUE(blfx::test::peek(h.get(), base));
    guarded_buffer b(struct_size);
    b.put_base(base);
    allocation_window w;
    ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), struct_size), 1);
    w.close();
    std::array<const unsigned char*, 3> p{};
    for (std::size_t j = 0; j < 3; ++j) {
      p[j] = blfx::test::slot_at(b, slots[j]);
      ASSERT_NE(p[j], nullptr);
      EXPECT_EQ(reinterpret_cast<std::uintptr_t>(p[j]) % 8, 0u) << "part " << j;
      EXPECT_EQ(blfx::test::part_bytes(p[j], texts[j].size()), texts[j]) << "part " << j;
    }
    const auto at_of = [&](std::size_t j) { return reinterpret_cast<std::uintptr_t>(p[j]); };
    if (c.lengths[0] != 0) {
      EXPECT_EQ(at_of(1) - at_of(0), 8u);
      EXPECT_EQ(at_of(2) - at_of(0), 16u);
    } else {
      EXPECT_EQ(at_of(2) - at_of(1), 8u);
    }
    if (counting) {
      EXPECT_EQ(w.arrays(), 1u);
      EXPECT_EQ(w.array_bytes(), c.block);
    }
    expect_next_is(h.get(), id_s);
  }
}

// ---------------------------------------------------------------------------
// Freeing what the reads handed out (format-notes §18).

// A type-96 global marker (CAN_and_General §3.23) whose first text is empty
// and whose others hold 5 and 7 bytes, read with a buffer that ends inside
// the second text's slot: the first slot names the empty-part sentinel,
// the second and third are cut, so no part is copied and no block is made.
// The free (the read record limits it to the first slot) finds the
// sentinel and returns 1; no block was allocated across the read and the
// free (the allocation tests count it), so none is left for the close.
TEST(CabiFree, CutSlotNoOrphanBlock) {
  scratch_dir dir;
  const std::array<std::size_t, 3> slots = win32 ? std::array<std::size_t, 3>{60, 64, 68}
                                                 : std::array<std::size_t, 3>{64, 72, 80};
  const std::array<std::uint32_t, 3> lengths = {0, 5, 7};
  const std::uint32_t osz = 72 + 5 + 7;
  auto o = blfx::test::case_object(96, osz);
  std::size_t at = 72;
  for (std::size_t j = 0; j < 3; ++j) {
    blfx::test::put_field(o, 48 + 4 * j, lengths[j], 4);
    for (std::uint32_t i = 0; i < lengths[j]; ++i) {
      o.at(at++) = static_cast<std::byte>(0xB0 + 0x10 * j + i);
    }
  }
  read_handle h(dir, "cut_marker.blf", blfx::test::around_padded(o, osz % 4));  // 96 is padded
  expect_next_is(h.get(), id_a);
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  const std::size_t size = slots[1] + slot_bytes - 2;  // cuts the second slot
  guarded_buffer b(size);
  b.put_base(base);
  allocation_window w;
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), size), 1);
  const unsigned char* first = blfx::test::slot_at(b, slots[0]);
  EXPECT_NE(first, nullptr);  // the sentinel
  EXPECT_EQ(BLFreeObject(h.get(), b.object()), 1);
  w.close();
  if (counting) {
    EXPECT_EQ(w.arrays(), 0u);
    EXPECT_EQ(w.array_live(), 0);
  }
  EXPECT_TRUE(b.guard_intact());
  expect_next_is(h.get(), id_s);
}

// A read of the type-120 reference object into X, X copied byte for byte
// into X2: freeing through the copy finds X's block (blocks are known by
// their address, not by the buffer read into) and releases it, 1; freeing X
// afterwards finds nothing, 0, and releases nothing more. Neither free writes
// the structure it is given.
TEST(CabiFree, ThroughCopy) {
  scratch_dir dir;
  read_handle h(dir, "copy.blf", blfx::test::one_container_file(around(blfx::test::ethernet_frame_ex_reference())));
  expect_next_is(h.get(), id_a);
  constexpr std::size_t size = 72;  // the type-120 structure on every target
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  guarded_buffer x(size);
  x.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h.get(), x.object(), size), 1);
  ASSERT_NE(blfx::test::slot_at(x, 64), nullptr);
  guarded_buffer x2(size);
  std::memcpy(x2.data(), x.data(), size);
  const std::vector<unsigned char> image(x.data(), x.data() + size + 64);

  allocation_window first;
  EXPECT_EQ(BLFreeObject(h.get(), x2.object()), 1);
  EXPECT_EQ(first.close(), 0u);  // a free allocates nothing
#if BLFX_TEST_COUNTING_NEW
  // The block goes back to the allocator, or is kept for the next read.
  EXPECT_EQ(first.array_live(), blfx::detail::cabi::keeps_freed_blocks() ? 0 : -1);
#endif
  allocation_window second;
  EXPECT_EQ(BLFreeObject(h.get(), x.object()), 0);
  EXPECT_EQ(second.close(), 0u);
  if (counting) {
    EXPECT_EQ(second.array_live(), 0);
  }
  EXPECT_EQ(std::vector<unsigned char>(x.data(), x.data() + size + 64), image);
  EXPECT_EQ(std::vector<unsigned char>(x2.data(), x2.data() + size + 64), image);
  expect_next_is(h.get(), id_s);
}

// The parts outlive the reader's buffers and a seek: a file written by
// blfx at level 0 holding R (the type-120 reference at 1 ms), F (an object
// of an unknown type, 300000 bytes, 2 ms, so it spans three containers)
// and S (3 ms). Peek R and read it into X; peek F and skip it; peek S and
// read it; seek to 0 (R, the first object with a key at or after 0); peek
// R and read it into Y. X's part still holds A0..A9 although every
// container buffer was replaced and the reader started again; Y's part is
// another block with the same bytes; both frees return 1. On the sanitizer
// builds each object the reader hands out is its own allocation, freed when
// the reader moves on, so a part that pointed into the reader's bytes would
// be reported.
TEST(CabiFree, Lifetime) {
  scratch_dir dir;
  auto r = blfx::test::ethernet_frame_ex_reference();
  blfx::test::put_field(r, 24, 1000000, 8);
  blfx::test::object_options fo;
  fo.flags = 2;
  fo.timestamp = 2000000;
  const auto f = blfx::test::make_object(200, 300000, 9, fo);
  const auto s = blfx::test::can_at(3000000, id_s, 3);
  const auto path = dir / "lifetime.blf";
  {
    blfx::writer_options wo;
    wo.compression_level = 0;
    auto w = blfx::writer::create(path, wo);
    ASSERT_TRUE(w.has_value());
    for (const std::vector<std::byte>* o : {static_cast<const std::vector<std::byte>*>(&r), &f, &s}) {
      auto view = blfx::object_view::from_bytes(*o);
      ASSERT_TRUE(view.has_value());
      ASSERT_TRUE(w.value().write(view.value()).has_value());
    }
    ASSERT_TRUE(w.value().close().has_value());
  }
  BLHANDLE h = BLCreateFile(blfx::test::narrow(path).c_str(), blfx::test::cabi_read_mode);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  constexpr std::size_t size = 72;
  const std::vector<unsigned char> frame = {0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8, 0xA9};

  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h, base));
  ASSERT_EQ(base.mObjectType, 120u);
  guarded_buffer x(size);
  x.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h, x.object(), size), 1);
  ASSERT_TRUE(blfx::test::peek(h, base));
  ASSERT_EQ(base.mObjectSize, 300000u);
  ASSERT_EQ(BLSkipObject(h, &base), 1);
  expect_next_is(h, id_s);
  ASSERT_EQ(BLSeekTime(h, 0, nullptr, nullptr, 0), 1);
  ASSERT_TRUE(blfx::test::peek(h, base));
  ASSERT_EQ(base.mObjectType, 120u);
  guarded_buffer y(size);
  y.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h, y.object(), size), 1);

  const unsigned char* xp = blfx::test::slot_at(x, 64);
  const unsigned char* yp = blfx::test::slot_at(y, 64);
  EXPECT_EQ(blfx::test::part_bytes(xp, frame.size()), frame);
  EXPECT_EQ(blfx::test::part_bytes(yp, frame.size()), frame);
  EXPECT_NE(xp, yp);
  EXPECT_EQ(BLFreeObject(h, x.object()), 1);
  EXPECT_EQ(BLFreeObject(h, y.object()), 1);
  EXPECT_EQ(BLCloseHandle(h), 1);
}

}  // namespace secure_read_cases
