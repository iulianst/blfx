// Files, handles and buffers for the C interface's read tests (tests only,
// public API): synthetic files built by the hand assembler, a read handle
// that closes itself, and caller buffers of an exact size followed by guard
// bytes in the same allocation, so that AddressSanitizer reports a read or
// write past them.
#ifndef BLFX_TESTS_CABI_READ_FILES_HPP
#define BLFX_TESTS_CABI_READ_FILES_HPP

#include "blf_builder.hpp"
#include "cabi_files.hpp"
#include "seek_file.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

namespace blfx::test {

inline constexpr std::uint32_t cabi_read_mode = 0x80000000u;  // GENERIC_READ

// The CAN message ids (+36, CAN_and_General §3.3) of the objects around a
// case object: A before it, S (the sentinel) after it.
inline constexpr std::uint32_t id_a = 0x111;
inline constexpr std::uint32_t id_s = 0x333;

// A 56-byte CAN message (type 86, header version 1, flags 2) at `ns`
// nanoseconds with CAN id `id`.
inline std::vector<std::byte> can_at(std::uint64_t ns, std::uint32_t id, std::uint32_t seed = 1) {
  auto o = timed_object(2, ns, seed, 56);
  put_field(o, 36, id, 4);
  return o;
}

// A read handle on a file of `objects` back to back in one stored
// container (none of the test's types is padded, docs/format-notes.md §7),
// written into `dir` as `name`; closed when the object goes.
class read_handle {
public:
  read_handle(const scratch_dir& dir, const std::vector<std::vector<std::byte>>& objects, const char* name)
      : read_handle(dir, name, one_container_file(objects)) {}
  // A read handle on the file `file` (its bytes as given).
  read_handle(const scratch_dir& dir, const char* name, const std::vector<std::byte>& file) {
    const auto path = dir / name;
    write_file(path, file);
    handle_ = BLCreateFile(narrow(path).c_str(), cabi_read_mode);
    EXPECT_NE(handle_, BLINVALID_HANDLE_VALUE);
  }
  read_handle(const scratch_dir& dir, const std::string& name, const std::vector<std::byte>& file)
      : read_handle(dir, name.c_str(), file) {}
  read_handle(const read_handle&) = delete;
  read_handle& operator=(const read_handle&) = delete;
  ~read_handle() { BLCloseHandle(handle_); }

  BLHANDLE get() const noexcept { return handle_; }

private:
  BLHANDLE handle_ = BLINVALID_HANDLE_VALUE;
};

// A file of A (1 ms), `object`, S (3 ms).
inline std::vector<std::vector<std::byte>> around(const std::vector<std::byte>& object) {
  return {can_at(1000000, id_a), object, can_at(3000000, id_s, 3)};
}

// `size` bytes for the caller and `guard` more after them, all 0xCC, in one
// allocation of exactly size + guard bytes (new[], so AddressSanitizer
// knows its end).
class guarded_buffer {
public:
  static constexpr unsigned char fill = 0xCC;

  explicit guarded_buffer(std::size_t size, std::size_t guard = 64)
      : size_(size), guard_(guard), bytes_(new unsigned char[size + guard]) {
    std::memset(bytes_.get(), fill, size + guard);
  }

  unsigned char* data() noexcept { return bytes_.get(); }
  const unsigned char* data() const noexcept { return bytes_.get(); }
  VBLObjectHeaderBase* object() noexcept { return reinterpret_cast<VBLObjectHeaderBase*>(bytes_.get()); }
  std::size_t size() const noexcept { return size_; }
  unsigned char operator[](std::size_t i) const noexcept { return bytes_[i]; }

  // Copies a peeked base header into the first 16 bytes, as a caller does
  // before a read.
  void put_base(const VBLObjectHeaderBase& base) { std::memcpy(bytes_.get(), &base, sizeof base); }

  // How many of the size + guard bytes differ from 0xCC, from `from` on.
  std::size_t changed_from(std::size_t from) const noexcept {
    std::size_t n = 0;
    for (std::size_t i = from; i < size_ + guard_; ++i) {
      n += bytes_[i] != fill ? std::size_t{1} : std::size_t{0};
    }
    return n;
  }
  bool guard_intact() const noexcept { return changed_from(size_) == 0; }

private:
  std::size_t size_;
  std::size_t guard_;
  std::unique_ptr<unsigned char[]> bytes_;
};

// A base header whose 16 bytes are all `fill`.
inline VBLObjectHeaderBase filled_base(unsigned char fill = 0xCC) {
  VBLObjectHeaderBase b;
  std::memset(&b, fill, sizeof b);
  return b;
}

// Peeks the next object of `h`: true with its base header in `base`.
inline bool peek(BLHANDLE h, VBLObjectHeaderBase& base) {
  base = filled_base();
  return BLPeekObject(h, &base) == 1;
}

// The next object of `h` is a 56-byte CAN message with id `id`: it peeks,
// and a read of it returns 1 with that id.
inline void expect_next_is(BLHANDLE h, std::uint32_t id) {
  VBLObjectHeaderBase base;
  ASSERT_TRUE(peek(h, base));
  EXPECT_EQ(base.mObjectType, 86u);
  ASSERT_EQ(base.mObjectSize, 56u);
  guarded_buffer b(56);
  b.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h, b.object(), b.size()), 1);
  std::uint32_t got = 0;
  std::memcpy(&got, b.data() + 36, sizeof got);
  EXPECT_EQ(got, id);
  EXPECT_TRUE(b.guard_intact());
}

// The type-120 reference object (Ethernet §3.6): 74 bytes, header version
// 1, flags 2, 2 ms; the frame length (+54) 10 and the frame bytes A0..A9 at
// the disk fixed part's end (+64); the other bytes the builder's pattern.
inline std::vector<std::byte> ethernet_frame_ex_reference() {
  auto o = timed_object(2, 2000000, 5, 74);
  put_field(o, 12, 120, 4);
  put_field(o, 54, 10, 2);
  for (std::size_t i = 0; i < 10; ++i) {
    o.at(64 + i) = static_cast<std::byte>(0xA0 + i);
  }
  return o;
}

// An object of type `type` and `size` bytes as the reference objects below
// are made: header version `version` (its header's size, 40 for version 2,
// else 32), flags 2, 2 ms, the other bytes the builder's pattern.
inline std::vector<std::byte> case_object(std::uint32_t type, std::uint32_t size, std::uint16_t version = 1) {
  object_options o;
  o.header_version = version;
  o.header_size = version == 2 ? 40 : 32;
  o.flags = 2;
  o.timestamp = 2000000;
  return make_object(type, size, 5, o);
}

// The type-65 reference object (CAN_and_General §3.21): 56 bytes; text
// length (+40) 8 and the text "ABCDEFGH" at the disk fixed part's end
// (+48); its 32-bit pointer slot (+44..+47) holding 0x5A bytes, which the
// in-memory form does not carry; the other bytes as case_object().
inline std::vector<std::byte> app_text_reference() {
  auto o = case_object(65, 56);
  put_field(o, 40, 8, 4);
  for (std::size_t i = 44; i < 48; ++i) {
    o.at(i) = std::byte{0x5A};
  }
  for (std::size_t i = 0; i < 8; ++i) {
    o.at(48 + i) = static_cast<std::byte>('A' + i);
  }
  return o;
}

// A type-118 object (CAN_and_General §3.34) holding the three texts
// `parts` (executing object name, name, text) in `width`-byte units (2 or
// 4), little-endian: 60 bytes plus the units, the three length members
// (+48, +52, +56) the unit counts; the alignment gap +38..+39 holding 0x5A
// bytes, which the in-memory form does not carry; the other bytes as
// case_object().
inline std::vector<std::byte> test_structure(int width, const std::vector<std::vector<std::uint32_t>>& parts) {
  std::size_t units = 0;
  for (const auto& p : parts) {
    units += p.size();
  }
  auto o = case_object(118, static_cast<std::uint32_t>(60 + units * static_cast<std::size_t>(width)));
  o.at(38) = std::byte{0x5A};
  o.at(39) = std::byte{0x5A};
  std::size_t at = 60;
  for (std::size_t j = 0; j < 3; ++j) {
    put_field(o, 48 + 4 * j, parts.at(j).size(), 4);
    for (const std::uint32_t u : parts.at(j)) {
      put_field(o, at, u, width);
      at += static_cast<std::size_t>(width);
    }
  }
  return o;
}

// The type-139 and type-140 reference objects (CAN_and_General §3.39,
// §3.40): header version 3, flags 2, 2 ms, static size +20 104 / 112; data
// length (+52 / +60) 5 and the data D0..D4 at the disk fixed part's end
// (+136 / +144): 141 and 149 bytes; the other bytes the builder's pattern.
inline std::vector<std::byte> can_xl_reference(std::uint32_t type) {
  const std::uint32_t fixed = type == 139 ? 136 : 144;
  auto o = case_object(type, fixed + 5, 3);
  put_field(o, 20, fixed - 32, 2);
  put_field(o, type == 139 ? 52 : 60, 5, 2);
  for (std::size_t i = 0; i < 5; ++i) {
    o.at(fixed + i) = static_cast<std::byte>(0xD0 + i);
  }
  return o;
}

// The type-118 reference object: texts "ab", "cd" and "efg" (lengths 2, 2
// and 3) at `width` bytes a unit: 74 bytes at width 2, 88 at width 4.
inline std::vector<std::byte> test_structure_reference(int width) {
  return test_structure(width, {{'a', 'b'}, {'c', 'd'}, {'e', 'f', 'g'}});
}

// A file of A (1 ms), `object` followed by `pad` zero bytes (the inner pad
// of its type, docs/format-notes.md §7), and S (3 ms), in one stored
// container.
inline std::vector<std::byte> around_padded(const std::vector<std::byte>& object, std::size_t pad) {
  std::vector<std::byte> payload;
  append(payload, can_at(1000000, id_a));
  append(payload, object, pad);
  append(payload, can_at(3000000, id_s, 3));
  blf_builder b;
  b.container(payload);
  return b.bytes();
}

// A CAN FD 64 message (type 101, CAN_and_General §3.4) of `size` bytes,
// header version 1, flags 2, 2 ms: DLC (+33) 8, valid data bytes (+34) 8,
// extension offset (+67) 0, as far as `size` reaches; the other bytes the
// builder's pattern.
inline std::vector<std::byte> canfd64(std::uint32_t size, std::uint32_t type = 101) {
  object_options o;
  o.flags = 2;
  o.timestamp = 2000000;
  auto obj = make_object(type, size, 7, o);
  if (size > 34) {
    put_field(obj, 33, 8, 1);
    put_field(obj, 34, 8, 1);
  }
  if (size > 67) {
    put_field(obj, 67, 0, 1);
  }
  return obj;
}

// The bytes of `object` as unsigned chars.
inline std::vector<unsigned char> uchars(const std::vector<std::byte>& object) {
  std::vector<unsigned char> v(object.size());
  std::memcpy(v.data(), object.data(), object.size());
  return v;
}

// ---------------------------------------------------------------------------
// The types whose structure holds pointers (docs/format-notes.md §17, §18).
// The target's numbers are written here by hand: on Windows x64 and Linux
// x86-64 8-byte pointer slots; on 32-bit Windows 4-byte ones. wchar_t is 2
// bytes on Windows and 4 on Linux.

#if defined(_WIN32) && !defined(_WIN64)
inline constexpr bool win32 = true;
inline constexpr std::size_t slot_bytes = 4;
#else
inline constexpr bool win32 = false;
inline constexpr std::size_t slot_bytes = 8;
#endif
#if defined(_WIN32)
inline constexpr std::size_t wchar_bytes = 2;
#else
inline constexpr std::size_t wchar_bytes = 4;
#endif
static_assert(sizeof(void*) == slot_bytes && sizeof(wchar_t) == wchar_bytes, "the hand-written target numbers");

// `units` as the platform's wchar_t text, little-endian.
inline std::vector<unsigned char> wchars(std::initializer_list<std::uint32_t> units) {
  std::vector<unsigned char> v;
  for (const std::uint32_t u : units) {
    for (std::size_t i = 0; i < wchar_bytes; ++i) {
      v.push_back(static_cast<unsigned char>((u >> (8 * i)) & 0xFF));
    }
  }
  return v;
}

// The pointer in the slot at `at` of a read buffer.
inline const unsigned char* slot_at(const guarded_buffer& b, std::size_t at) {
  const unsigned char* p = nullptr;
  std::memcpy(&p, b.data() + at, sizeof p);
  return p;
}

// A 32-bit little-endian member of a read buffer.
inline std::uint32_t u32_at(const guarded_buffer& b, std::size_t at) {
  std::uint32_t v = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    v |= static_cast<std::uint32_t>(b[at + i]) << (8 * i);
  }
  return v;
}

// The bytes [p, p + n) of a part a read handed out.
inline std::vector<unsigned char> part_bytes(const unsigned char* p, std::size_t n) {
  return p == nullptr ? std::vector<unsigned char>{} : std::vector<unsigned char>(p, p + n);
}

// True when the n bytes at `p` lie wholly outside the buffer and its guard.
inline bool outside(const guarded_buffer& b, const unsigned char* p, std::size_t n) {
  const auto at = reinterpret_cast<std::uintptr_t>(p);
  const auto first = reinterpret_cast<std::uintptr_t>(b.data());
  return at + n <= first || at >= first + b.size() + 64;
}

// A read of the object after A in `file` (A, the object, S) into a buffer
// of `size` bytes: `returned` and `buffer` hold the result. The handle stays
// open, and the blocks of the read with it, as long as this object lives.
class case_read {
public:
  case_read(const scratch_dir& dir, const std::string& name, const std::vector<std::byte>& file, std::size_t size)
      : handle_(dir, name.c_str(), file), buffer_(size) {
    expect_next_is(handle_.get(), id_a);
    if (!peek(handle_.get(), base_)) {
      ADD_FAILURE() << "no object to peek";
      return;
    }
    buffer_.put_base(base_);
    returned_ = BLReadObjectSecure(handle_.get(), buffer_.object(), size);
  }

  int returned() const noexcept { return returned_; }
  const guarded_buffer& buffer() const noexcept { return buffer_; }
  const VBLObjectHeaderBase& base() const noexcept { return base_; }
  BLHANDLE handle() const noexcept { return handle_.get(); }

private:
  read_handle handle_;
  guarded_buffer buffer_;
  VBLObjectHeaderBase base_{};
  int returned_ = -1;
};

// An object the object check refuses, after A and before S (with `pad`
// bytes of its type's inner pad), read with a buffer of `size` bytes: 0
// twice with no byte of the buffer or its guard written; the object stays
// announced (a peek fails; for an object of 32 bytes or more the timestamp
// peek gives its own 2 ms); a skip with its header passes over it, and S is
// next and reads back, then the end.
inline void expect_refused(const scratch_dir& dir, const std::string& name, const std::vector<std::byte>& object,
                           std::size_t pad, std::size_t size) {
  SCOPED_TRACE(name);
  read_handle h(dir, (name + ".blf").c_str(), around_padded(object, pad));
  expect_next_is(h.get(), id_a);
  VBLObjectHeaderBase base;
  ASSERT_TRUE(peek(h.get(), base));
  ASSERT_EQ(base.mObjectSize, object.size());
  guarded_buffer b(size);
  b.put_base(base);
  const std::vector<unsigned char> before(b.data(), b.data() + size + 64);
  for (int attempt = 0; attempt < 2; ++attempt) {
    SCOPED_TRACE(attempt);
    EXPECT_EQ(BLReadObjectSecure(h.get(), b.object(), size), 0);
    EXPECT_EQ(std::vector<unsigned char>(b.data(), b.data() + size + 64), before);
    VBLObjectHeaderBase again = filled_base();
    EXPECT_EQ(BLPeekObject(h.get(), &again), 0);
  }
  if (object.size() >= 32) {
    std::uint64_t ts = 0xDEADBEEFDEADBEEFull;
    EXPECT_EQ(BLPeekTimestamp(h.get(), &base, &ts), 1);
    EXPECT_EQ(ts, 2000000u);
  }
  EXPECT_EQ(BLSkipObject(h.get(), &base), 1);
  expect_next_is(h.get(), id_s);
  VBLObjectHeaderBase end;
  EXPECT_FALSE(peek(h.get(), end));
}

}  // namespace blfx::test

#endif
