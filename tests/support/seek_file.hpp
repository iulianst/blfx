// Synthetic BLF files for the seek tests (tests only; docs/format-notes.md
// §15, §16). Built by the hand assembler, never by blfx's writer, which
// writes no tail and no seek index.
#ifndef BLFX_TESTS_SUPPORT_SEEK_FILE_HPP
#define BLFX_TESTS_SUPPORT_SEEK_FILE_HPP

#include "blf_builder.hpp"

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace blfx::test {

// A CAN message (type 86, written with no inner pad) of `size` bytes, header
// version 1, with its flags (+16) and raw timestamp (+24) as given, as far
// as `size` reaches.
inline std::vector<std::byte> timed_object(std::uint32_t flags, std::uint64_t raw, std::uint32_t seed = 1,
                                           std::uint32_t size = 56) {
  object_options o;
  o.flags = flags;
  o.timestamp = raw;
  return make_object(86, size, seed, o);
}

// The same, flags 2 (nanoseconds).
inline std::vector<std::byte> ns_object(std::uint64_t ns, std::uint32_t seed = 1) { return timed_object(2, ns, seed); }

// Writes a little-endian field into an object's bytes.
inline void put_field(std::vector<std::byte>& bytes, std::size_t offset, std::uint64_t v, int width) {
  for (int i = 0; i < width; ++i) {
    bytes.at(offset + static_cast<std::size_t>(i)) = static_cast<std::byte>((v >> (8 * i)) & 0xFF);
  }
}

// A file of one stored container holding `objects` back to back (no inner
// pad: type 86), no tail (0x48 = 0).
inline std::vector<std::byte> one_container_file(const std::vector<std::vector<std::byte>>& objects) {
  std::vector<std::byte> payload;
  for (const auto& o : objects) {
    append(payload, o);
  }
  blf_builder b;
  b.container(payload);
  return b.bytes();
}

// One seek index entry as the file holds it.
struct index_point {
  std::uint64_t timestamp = 0;
  std::uint64_t container_offset = 0;
  std::uint32_t object_offset = 0;
  std::uint32_t unspecified = 0;
};

// A seek index object as the reference library writes it
// (docs/format-notes.md §15): type 115, header version 1 (32 bytes),
// object version 0, the given flags and timestamp; a 24-byte prefix whose
// bytes 14..15 hold 8 + 24n, 16..17 hold 8, 18..19 hold 24 and 20..23 the
// interval (1000), the other bytes zero; then the n entries of 24 bytes
// (timestamp, container offset, object offset, 4 unspecified bytes).
inline std::vector<std::byte> index_object(const std::vector<index_point>& entries, std::uint32_t flags = 2,
                                           std::uint64_t timestamp = 0) {
  object_options o;
  o.flags = flags;
  o.timestamp = timestamp;
  o.object_version = 0;
  const auto n = static_cast<std::uint32_t>(entries.size());
  auto obj = make_object(115, 32 + 24 + 24 * n, 3, o);
  for (std::size_t i = 32; i < obj.size(); ++i) {
    obj[i] = std::byte{0};
  }
  put_field(obj, 32 + 14, 8 + 24 * static_cast<std::uint64_t>(n), 2);
  put_field(obj, 32 + 16, 8, 2);
  put_field(obj, 32 + 18, 24, 2);
  put_field(obj, 32 + 20, 1000, 4);
  for (std::uint32_t i = 0; i < n; ++i) {
    const std::size_t at = 56 + 24 * std::size_t{i};
    put_field(obj, at, entries[i].timestamp, 8);
    put_field(obj, at + 8, entries[i].container_offset, 8);
    put_field(obj, at + 16, entries[i].object_offset, 4);
    put_field(obj, at + 20, entries[i].unspecified, 4);
  }
  return obj;
}

// A later seek index object (docs/format-notes.md §15): as index_object(),
// but with a 16-byte prefix whose bytes 14..15 hold 24n, the other bytes
// zero; its entries continue the list of the index objects before it.
inline std::vector<std::byte> index_later_object(const std::vector<index_point>& entries, std::uint32_t flags = 2,
                                                 std::uint64_t timestamp = 0) {
  object_options o;
  o.flags = flags;
  o.timestamp = timestamp;
  o.object_version = 0;
  const auto n = static_cast<std::uint32_t>(entries.size());
  auto obj = make_object(115, 32 + 16 + 24 * n, 3, o);
  for (std::size_t i = 32; i < obj.size(); ++i) {
    obj[i] = std::byte{0};
  }
  put_field(obj, 32 + 14, 24 * static_cast<std::uint64_t>(n), 2);
  for (std::uint32_t i = 0; i < n; ++i) {
    const std::size_t at = 48 + 24 * std::size_t{i};
    put_field(obj, at, entries[i].timestamp, 8);
    put_field(obj, at + 8, entries[i].container_offset, 8);
    put_field(obj, at + 16, entries[i].object_offset, 4);
    put_field(obj, at + 20, entries[i].unspecified, 4);
  }
  return obj;
}

// The index objects holding `entries` as the reference library splits them
// (docs/format-notes.md §15): the first object (24-byte prefix) with the
// first `per` entries, then later objects (16-byte prefix) of up to `per`
// entries each (83 in the library's files).
inline std::vector<std::vector<std::byte>> index_objects(const std::vector<index_point>& entries,
                                                         std::size_t per = 83) {
  std::vector<std::vector<std::byte>> out;
  std::size_t at = 0;
  do {
    const std::size_t n = entries.size() - at < per ? entries.size() - at : per;
    const std::vector<index_point> part(entries.begin() + static_cast<std::ptrdiff_t>(at),
                                        entries.begin() + static_cast<std::ptrdiff_t>(at + n));
    out.push_back(out.empty() ? index_object(part) : index_later_object(part));
    at += n;
  } while (at < entries.size());
  return out;
}

// The version-1 type-115 object the reference library writes after the
// index (60 bytes here; kept as it is by the reader).
inline std::vector<std::byte> tail_v1_object() {
  object_options o;
  o.object_version = 1;
  return make_object(115, 60, 8, o);
}

// Data objects in containers of `piece` payload bytes each (the last one
// holds what is left), every container at `level`; then close() appends a
// tail container holding the given type-115 objects (same level) and
// points 0x48/0x50 at it, with no final container (0x54 = 0). Where each
// data object starts is recorded, so that index entries can name it.
struct indexed_file {
  std::vector<std::vector<std::byte>> objects;
  std::vector<std::uint64_t> container_of;  // file offset of the container object i starts in
  std::vector<std::uint32_t> offset_in;     // its offset in that container's payload
  std::vector<std::uint64_t> containers;    // the data containers' file offsets
  blf_builder builder;
  int level = 0;

  indexed_file(std::vector<std::vector<std::byte>> data, std::size_t piece, int lvl)
      : objects(std::move(data)), level(lvl) {
    std::vector<std::byte> stream;
    std::vector<std::size_t> starts;
    for (const auto& o : objects) {
      starts.push_back(stream.size());
      append(stream, o);
    }
    std::vector<std::size_t> pieces(stream.size() / piece, piece);
    container_options co;
    co.level = level;
    containers = builder.split(stream, pieces, co);
    for (const std::size_t s : starts) {
      container_of.push_back(containers.at(s / piece));
      offset_in.push_back(static_cast<std::uint32_t>(s % piece));
    }
  }

  // The entry naming object i, with its timestamp as given.
  [[nodiscard]] index_point point(std::size_t i, std::uint64_t timestamp) const {
    return index_point{timestamp, container_of.at(i), offset_in.at(i), 0};
  }

  void close(const std::vector<std::vector<std::byte>>& tail_objects) {
    std::vector<std::byte> payload;
    for (const auto& o : tail_objects) {
      append(payload, o);  // type 115: no inner pad
    }
    container_options co;
    co.level = level;
    builder.add_tail_container(payload, co);
    builder.set_tail_pointers();
  }

  [[nodiscard]] const std::vector<std::byte>& bytes() const noexcept { return builder.bytes(); }
};

}  // namespace blfx::test

#endif
