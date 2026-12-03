// A hand assembler for synthetic BLF files (tests only).
//
// It writes a file byte by byte exactly as a test asks: the file header,
// containers (stored, or zlib through the test's own compress2 call), pad
// bytes and raw bytes, with a knob for every field a hostile test changes.
// It uses none of blfx's code, so reader tests never depend on blfx's writer
// or codecs, and it can build what blfx never writes (missing pads, unknown
// methods, damaged streams). Every multi-byte field is little-endian.
#ifndef BLFX_TESTS_SUPPORT_BLF_BUILDER_HPP
#define BLFX_TESTS_SUPPORT_BLF_BUILDER_HPP

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace blfx::test {

struct container_options {
  // 0: stored, method 0. 1..9: one zlib stream made by compress2 at that
  // level, method 2.
  int level = 0;
  std::optional<std::uint16_t> method;           // +16 instead of the level's method
  std::optional<std::uint32_t> declared_length;  // +24 instead of the payload's length
  std::optional<std::uint32_t> object_size;      // +8 instead of 32 + the data bytes
  std::optional<std::uint32_t> type;             // +12 instead of 10
  std::optional<std::uint16_t> header_size;      // +4 instead of 16
  std::string signature = "LOBJ";                // +0, four characters
  // The data bytes after +32 instead of the payload or its compression.
  std::optional<std::vector<std::byte>> data;
  // Bytes appended to the data, inside the container (counted in its size).
  std::vector<std::byte> after_data;
  // Pad bytes after the container: by default (32 + data bytes) mod 4.
  std::optional<std::size_t> pad;
  std::byte pad_byte{0};
};

class blf_builder {
public:
  // A file header of max(144, header_length) bytes: "LOGG", the header
  // length, the version field 5050600, every other byte zero.
  explicit blf_builder(std::uint32_t header_length = 144);

  // Appends a container holding `payload` and its pad; returns its offset.
  std::uint64_t container(std::span<const std::byte> payload, const container_options& options = {});
  // Appends bytes as they are.
  void raw(std::span<const std::byte> bytes);
  void zeros(std::size_t n);
  // Overwrites a little-endian field at `offset` (which must lie in the file).
  void put_u16(std::uint64_t offset, std::uint16_t v);
  void put_u32(std::uint64_t offset, std::uint32_t v);
  void put_u64(std::uint64_t offset, std::uint64_t v);

  std::uint64_t size() const noexcept { return bytes_.size(); }
  const std::vector<std::byte>& bytes() const noexcept { return bytes_; }

private:
  std::vector<std::byte> bytes_;
};

// One zlib stream of `data`, made by zlib's compress2 at `level`.
std::vector<std::byte> zlib_compress(std::span<const std::byte> data, int level);

// n pseudo-random bytes from `seed`, poorly compressible, holding no 0x4C
// ('L'), so no "LOBJ" can appear in them by chance.
std::vector<std::byte> noise(std::size_t n, std::uint32_t seed);

// n bytes of a short repeating pattern from `seed` (compresses well), also
// without 0x4C.
std::vector<std::byte> pattern(std::size_t n, std::uint32_t seed);

}  // namespace blfx::test

#endif
