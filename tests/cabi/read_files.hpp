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

}  // namespace blfx::test

#endif
