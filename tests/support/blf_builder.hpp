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

// A closing tail's region of several containers (blf_builder::add_tail_region,
// add_final_region): a stream of objects cut into containers.
struct region_options {
  // The payload bytes of each container, as split() takes them; the bytes
  // left after the last piece go in one more container. A 0 is an empty
  // container.
  std::vector<std::size_t> pieces;
  int level = 0;            // every container's level (0 stored, 1..9 zlib) ...
  std::vector<int> levels;  // ... or the i-th container's, when given (the rest at `level`)
  // This container written without its pad (osz mod 4 bytes).
  std::optional<std::size_t> unpadded;
  // Zero bytes after the last container and its pad, counted in the
  // region's length.
  std::size_t trailing_zeros = 0;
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

  // Appends containers holding consecutive pieces of `stream`, the i-th of
  // pieces[i] bytes; the bytes left after the last piece go in one more
  // container (none when nothing is left). Returns their offsets.
  std::vector<std::uint64_t> split(std::span<const std::byte> stream, const std::vector<std::size_t>& pieces,
                                   const container_options& options = {});

  // The closing tail: append the tail container (type-115 objects) and the
  // final container (comment attributes) as container() does, recording
  // each one's offset and its length with its pad; return the offset.
  std::uint64_t add_tail_container(std::span<const std::byte> payload, const container_options& options = {});
  std::uint64_t add_final_container(std::span<const std::byte> payload, const container_options& options = {});
  // The same for a region of several containers holding `stream` cut as
  // `options` says; the region's length is every byte from its first
  // container to the builder's end. Return the containers' offsets.
  std::vector<std::uint64_t> add_tail_region(std::span<const std::byte> stream, const region_options& options = {});
  std::vector<std::uint64_t> add_final_region(std::span<const std::byte> stream, const region_options& options = {});
  // Writes the header's tail fields from what was recorded: 0x48 the tail
  // container's offset, 0x50 its length, 0x54 the final container's length
  // (0 for one not added); and 0x10, the file length, as the size now.
  void set_tail_pointers();
  // Writes the three tail fields as given (0x10 untouched).
  void set_tail_pointers(std::uint64_t offset, std::uint32_t tail_length, std::uint32_t final_length);

  std::uint64_t size() const noexcept { return bytes_.size(); }
  const std::vector<std::byte>& bytes() const noexcept { return bytes_; }

private:
  std::vector<std::uint64_t> region(std::span<const std::byte> stream, const region_options& options);

  std::vector<std::byte> bytes_;
  std::uint64_t tail_offset_ = 0;
  std::uint32_t tail_length_ = 0;
  std::uint32_t final_length_ = 0;
};

// The fields of a synthetic object (blfx::test::make_object).
struct object_options {
  std::string signature = "LOBJ";               // +0, four characters
  std::uint16_t header_size = 32;               // +4
  std::uint16_t header_version = 1;             // +6
  std::optional<std::uint32_t> object_size;     // +8 instead of the object's real size
  std::uint32_t flags = 2;                      // +16 (when the object reaches it)
  std::uint16_t client_index = 0;               // +20 (versions 1 and 3); +20 low byte is the
                                                // timestamp status for version 2
  std::uint16_t object_version = 0;             // +22
  std::uint64_t timestamp = 0;                  // +24
  std::uint64_t original_timestamp = 0;         // +32 (version 2 only)
};

// An object of `size` bytes (at least 16) of type `type`: the base header,
// then, as far as `size` reaches, the common header of its header version
// (versions 1 and 3: 32 bytes; 2: 40; any other: none), then bytes of
// pattern(..., seed), which hold no 0x4C, so no "LOBJ" appears by chance.
std::vector<std::byte> make_object(std::uint32_t type, std::uint32_t size, std::uint32_t seed = 1,
                                   const object_options& options = {});

// Appends `object` and then `pad` bytes of `pad_byte` to `stream`.
void append(std::vector<std::byte>& stream, std::span<const std::byte> object, std::size_t pad = 0,
            std::byte pad_byte = std::byte{0});

// One zlib stream of `data`, made by zlib's compress2 at `level`.
std::vector<std::byte> zlib_compress(std::span<const std::byte> data, int level);

// n pseudo-random bytes from `seed`, poorly compressible, holding no 0x4C
// ('L'), so no "LOBJ" can appear in them by chance.
std::vector<std::byte> noise(std::size_t n, std::uint32_t seed);

// n bytes of a short repeating pattern from `seed` (compresses well), also
// without 0x4C.
std::vector<std::byte> pattern(std::size_t n, std::uint32_t seed);


// One container found by walk_file().
struct walked_container {
  std::uint64_t offset = 0;
  bool signature_ok = false;  // "LOBJ", header size 16, header version 1, type 10
  bool zero_fields = false;   // +18, +20 and +28 are zero
  std::uint32_t object_size = 0;
  std::uint16_t method = 0;
  std::uint32_t declared_length = 0;  // +24
  std::vector<std::byte> data;        // the bytes after +32: stored payload or zlib stream
  std::vector<std::byte> payload;     // stored, or inflated by zlib's uncompress2
  std::uint64_t pad = 0;              // object_size mod 4
  bool pad_zero = true;
};

struct walked_file {
  bool clean = true;  // every container whole, with its pad, up to the file's end
  std::string problem;
  std::vector<walked_container> containers;
  std::vector<std::byte> stream;  // the payloads concatenated
};

// Walks a file's containers from offset 144 by hand (not with blfx's
// reader), each followed by object_size mod 4 pad bytes, up to the file's
// end; stops at the first container that does not frame, or whose payload
// is not exactly its +24 length (stored), or does not inflate to exactly
// that length with no byte after the stream's end (zlib).
walked_file walk_file(const std::vector<std::byte>& file);

// A little-endian field of `width` bytes (1 to 8) at `offset`.
std::uint64_t read_le(const std::vector<std::byte>& file, std::uint64_t offset, int width);

}  // namespace blfx::test

#endif
