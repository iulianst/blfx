// The seek index and the metadata document list a closing tail holds, as
// the writer keeps and writes them (internal; docs/format-notes.md §15,
// §16).
//
// The reference library's placement, observed exactly on every file tried:
// objects are counted from 0 in the order they are written; the object at
// ordinal I (I = 1000 at first) is due, and after each due object the next
// is due I + 1 objects later. A due object adds one entry: the largest seek
// key of the objects up to and including it (format-notes §16; an object
// of fewer than 32 bytes has none and leaves it unchanged) and the place of
// its first byte (the file offset of its container and its offset in that
// container's payload). When an object falls due on a list of 1000
// entries, the list keeps its 2nd, 4th, ..., 1000th entries (500 remain),
// the object is not added, I doubles, and the next object is due I + 1
// objects after it. So the list never holds more than 1000 entries: their
// array (24,000 bytes) is allocated once, when the writer is made, and
// writing allocates nothing for the index. The chunks of a metadata
// document are not counted in the ordinal (observed: a three-chunk
// document shifts no entry), but each is a last object for the tail
// objects' headers.
//
// The tail region is the index's version-0 type-115 objects (the first
// with a 24-byte prefix, every later one with a 16-byte prefix, at most 83
// entries each), then the version-1 type-115 objects listing the metadata
// documents in the order written (the first with a 28-byte prefix and at
// most 124 entries, every later one with a 16-byte prefix and at most 125
// entries, as the reference library writes them; observed). Every one has
// the 32-byte header of version 1 with the flags and timestamp of the last
// object written of 32 bytes or more (0 and 0 with none; a document's
// chunk gives 0 and 0).
#ifndef BLFX_SRC_FORMAT_SEEK_INDEX_WRITER_HPP
#define BLFX_SRC_FORMAT_SEEK_INDEX_WRITER_HPP

#include "last_object_time.hpp"
#include "tail.hpp"
#include "../types/seek_key.hpp"

#include <blfx/endian.hpp>
#include <blfx/error.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <utility>

namespace blfx::detail {

inline constexpr std::size_t written_index_capacity = 1000;
inline constexpr std::uint64_t first_index_interval = 1000;
inline constexpr std::size_t written_entries_per_object = 83;
inline constexpr std::size_t written_entry_size = 24;
inline constexpr std::size_t written_object_header_size = 32;
inline constexpr std::size_t written_first_prefix_size = 24;   // version 0, first object
inline constexpr std::size_t written_later_prefix_size = 16;   // version 0, every later object
inline constexpr std::size_t written_metadata_prefix_size = 28;  // version 1, first object
inline constexpr std::size_t written_metadata_later_prefix_size = 16;  // version 1, every later object
inline constexpr std::size_t written_metadata_first_entries = 124;  // version 1, first object
inline constexpr std::size_t written_metadata_later_entries = 125;  // version 1, every later object
inline constexpr std::size_t written_metadata_entry_size = 16;
inline constexpr std::uint32_t written_tail_type = 115;

// Where an object's first byte is placed: the file offset of its container
// and the offset in that container's uncompressed payload.
struct object_place {
  std::uint64_t container_offset = 0;
  std::uint32_t payload_offset = 0;
};

struct written_index_entry {
  std::uint64_t key = 0;
  std::uint64_t container_offset = 0;
  std::uint32_t payload_offset = 0;
};

// Inlined into the write nearly every object takes (MSVC otherwise keeps it
// out of line there, a call on every write).
#if defined(__GNUC__) || defined(__clang__)
#define BLFX_INDEX_RECORD_INLINE [[gnu::always_inline]] inline
#elif defined(_MSC_VER)
#define BLFX_INDEX_RECORD_INLINE __forceinline
#else
#define BLFX_INDEX_RECORD_INLINE inline
#endif

class index_builder {
public:
  // Allocates the 1000-entry array: std::bad_alloc propagates.
  static index_builder make();

  index_builder(index_builder&&) noexcept = default;
  index_builder& operator=(index_builder&&) noexcept = default;
  index_builder(const index_builder&) = delete;
  index_builder& operator=(const index_builder&) = delete;
  ~index_builder() = default;

  // Whether the next object counted is due: its place must be sampled
  // before any of its bytes are placed.
  [[nodiscard]] bool due() const noexcept { return ordinal_ == next_due_; }

  // Counts one object written: `last` is what the header's 0x38 takes from
  // it (its size, and for 32 bytes or more its flags and raw timestamp);
  // `place` is used only when the object is due (due() before it was
  // placed).
  void record(const last_object& last, const object_place& place) noexcept {
    if (last.object_size >= seek_key_min_size) {
      record_time(last.flags, last.timestamp);
    }
    if (due()) {
      add_due(place);
    }
    ++ordinal_;
  }
  // record() for an object of 32 bytes or more, with its flags and raw
  // timestamp, before any of its bytes is placed: its place is asked from
  // `place()`, and only when it is due.
  template <class Place>
  BLFX_INDEX_RECORD_INLINE void record_timed(std::uint32_t flags, std::uint64_t timestamp, Place&& place) noexcept {
    static_assert(seek_key_min_size == timed_object_min_size, "an object with a timestamp has a seek key");
    record_time(flags, timestamp);
    if (due()) [[unlikely]] {
      add_due(place());
    }
    ++ordinal_;
  }

  // Records a metadata document's chunk of `last.object_size` bytes (32 or
  // more): it is the last object for the tail objects' headers (flags and
  // timestamp, 0 and 0 as written), and nothing else. It is not counted in
  // the ordinal, so it is never due, and its key (0) never raises the
  // maximum.
  void record_chunk(const last_object& last) noexcept {
    stamp_flags_ = last.flags;
    stamp_timestamp_ = last.timestamp;
  }

  [[nodiscard]] std::size_t size() const noexcept { return size_; }
  [[nodiscard]] std::span<const written_index_entry> entries() const noexcept { return {entries_.get(), size_}; }
  [[nodiscard]] std::uint64_t interval() const noexcept { return interval_; }
  // The flags and raw timestamp of the last object counted of 32 bytes or
  // more (0 and 0 with none): every tail object's header takes them.
  [[nodiscard]] std::uint32_t stamp_flags() const noexcept { return stamp_flags_; }
  [[nodiscard]] std::uint64_t stamp_timestamp() const noexcept { return stamp_timestamp_; }

private:
  explicit index_builder(std::unique_ptr<written_index_entry[]> entries) noexcept : entries_(std::move(entries)) {}
  void add_due(const object_place& place) noexcept;
  // The seek key and the tail objects' flags and timestamp an object gives.
  void record_time(std::uint32_t flags, std::uint64_t timestamp) noexcept {
    const std::uint64_t key = seek_key(flags, timestamp);
    if (key > max_key_) {
      max_key_ = key;
    }
    stamp_flags_ = flags;
    stamp_timestamp_ = timestamp;
  }

  std::unique_ptr<written_index_entry[]> entries_;
  std::size_t size_ = 0;
  std::uint64_t ordinal_ = 0;
  std::uint64_t interval_ = first_index_interval;
  std::uint64_t next_due_ = first_index_interval;
  std::uint64_t max_key_ = 0;
  std::uint32_t stamp_flags_ = 0;
  std::uint64_t stamp_timestamp_ = 0;
};

#undef BLFX_INDEX_RECORD_INLINE

// The 32-byte header of a tail object (header version 1) of `size` bytes:
// LOBJ, header size 32, version 1, the size, type 115, the flags, client
// index 0, `object_version`, the timestamp.
[[nodiscard]] std::array<std::byte, written_object_header_size> tail_object_header(std::uint32_t size,
                                                                                    std::uint16_t object_version,
                                                                                    std::uint32_t flags,
                                                                                    std::uint64_t timestamp) noexcept;

// The bytes of the tail region's objects, in order, given to `put` as
// spans it must copy before it returns (it may be called many times; each
// object comes in pieces: header, prefix, entries). `documents` are the
// places of the metadata documents' first bytes, in the order written.
// Stops at the first error `put` returns and returns it; a throw from `put`
// propagates. Nothing is allocated.
template <class Put>
result<void> stream_tail_objects(const index_builder& index, std::span<const object_place> documents, Put&& put) {
  const auto entries = index.entries();
  const std::uint32_t flags = index.stamp_flags();
  const std::uint64_t timestamp = index.stamp_timestamp();
  // The first version-0 object always exists (with no entry, 56 bytes).
  std::size_t done = 0;
  bool first = true;
  while (first || done < entries.size()) {
    const std::size_t n = std::min(written_entries_per_object, entries.size() - done);
    const std::size_t prefix = first ? written_first_prefix_size : written_later_prefix_size;
    // At most 32 + 24 + 83 x 24 = 2048 bytes.
    const auto size = static_cast<std::uint32_t>(written_object_header_size + prefix + n * written_entry_size);
    const auto head = tail_object_header(size, 0, flags, timestamp);
    if (auto r = put(std::span<const std::byte>{head}); !r) {
      return r;
    }
    std::array<std::byte, written_first_prefix_size> pre{};
    if (first) {
      // Bytes 0..13 zero; @14 = 8 + 24n, @16 = 8, @18 = 24; @20 = the
      // interval, saturated at 2^32 - 1 (it reaches that only after about
      // 2^41 objects).
      (void)store_le<std::uint16_t>(pre, 14, static_cast<std::uint16_t>(8 + written_entry_size * n));
      (void)store_le<std::uint16_t>(pre, 16, 8);
      (void)store_le<std::uint16_t>(pre, 18, 24);
      const std::uint64_t interval = index.interval();
      (void)store_le<std::uint32_t>(pre, 20,
                                    static_cast<std::uint32_t>(interval < 0xFFFFFFFFu ? interval : 0xFFFFFFFFu));
    } else {
      // Bytes 0..13 zero; @14 = 24n.
      (void)store_le<std::uint16_t>(pre, 14, static_cast<std::uint16_t>(written_entry_size * n));
    }
    if (auto r = put(std::span<const std::byte>{pre}.first(prefix)); !r) {
      return r;
    }
    for (std::size_t i = 0; i < n; ++i) {
      const written_index_entry& e = entries[done + i];
      std::array<std::byte, written_entry_size> b{};  // the last u32 is written 0
      (void)store_le<std::uint64_t>(b, 0, e.key);
      (void)store_le<std::uint64_t>(b, 8, e.container_offset);
      (void)store_le<std::uint32_t>(b, 16, e.payload_offset);
      if (auto r = put(std::span<const std::byte>{b}); !r) {
        return r;
      }
    }
    done += n;
    first = false;
  }
  // The version-1 objects: the first always exists (with no document, 60
  // bytes). The first has a 28-byte prefix (bytes 0..13 and 18..19 zero,
  // @14 = 12 + 16n, @16 = 12, @20 = the number of documents in the file,
  // @24 = 16) and at most 124 entries; every later one a 16-byte prefix
  // (bytes 0..13 zero, @14 = 16n) and at most 125 entries. Entry: u64
  // container offset, u32 payload offset, 4 bytes written 0.
  done = 0;
  first = true;
  while (first || done < documents.size()) {
    const std::size_t most = first ? written_metadata_first_entries : written_metadata_later_entries;
    const std::size_t n = std::min(most, documents.size() - done);
    const std::size_t prefix = first ? written_metadata_prefix_size : written_metadata_later_prefix_size;
    // At most 32 + 28 + 124 x 16 = 2044 or 32 + 16 + 125 x 16 = 2048 bytes.
    const auto size = static_cast<std::uint32_t>(written_object_header_size + prefix + n * written_metadata_entry_size);
    const auto head = tail_object_header(size, 1, flags, timestamp);
    if (auto r = put(std::span<const std::byte>{head}); !r) {
      return r;
    }
    std::array<std::byte, written_metadata_prefix_size> pre{};
    if (first) {
      (void)store_le<std::uint16_t>(pre, 14, static_cast<std::uint16_t>(12 + written_metadata_entry_size * n));
      (void)store_le<std::uint16_t>(pre, 16, 12);
      // The writer refuses a document past the tail cap (about 962,000
      // documents), so the count fits; saturated all the same.
      (void)store_le<std::uint32_t>(
          pre, 20, static_cast<std::uint32_t>(std::min<std::size_t>(documents.size(), 0xFFFFFFFFu)));
      (void)store_le<std::uint32_t>(pre, 24, 16);
    } else {
      (void)store_le<std::uint16_t>(pre, 14, static_cast<std::uint16_t>(written_metadata_entry_size * n));
    }
    if (auto r = put(std::span<const std::byte>{pre}.first(prefix)); !r) {
      return r;
    }
    for (std::size_t i = 0; i < n; ++i) {
      const object_place& d = documents[done + i];
      std::array<std::byte, written_metadata_entry_size> b{};  // the last 4 bytes are written 0
      (void)store_le<std::uint64_t>(b, 0, d.container_offset);
      (void)store_le<std::uint32_t>(b, 8, d.payload_offset);
      if (auto r = put(std::span<const std::byte>{b}); !r) {
        return r;
      }
    }
    done += n;
    first = false;
  }
  return {};
}

// The most bytes the version-0 objects take: 13 for 1000 entries (one of
// 2048 bytes, eleven of 2040, one of 144).
inline constexpr std::uint64_t max_index_objects_size = 2048 + 11 * 2040 + 144;
inline constexpr std::uint64_t max_index_objects = 13;
static_assert(written_index_capacity == 12 * written_entries_per_object + 4,
              "1000 entries take twelve full version-0 objects and one of four entries");

// The tail's cost as blfx's reader measures it with its default options
// (tail.cpp: each object's bytes plus object_copy_cost, the whole region at
// most reader_options::max_container_payload): the version-0 objects at
// their largest (the index may still grow after a document is written:
// 24,632 bytes in 13 objects, 26,296 with their costs), and the version-1
// objects exactly for `documents` documents (the first 60 + 16n bytes, each
// later one 48 + 16n). A count past 2^40 gives the largest value (it never
// fits).
[[nodiscard]] constexpr std::uint64_t tail_cost(std::uint64_t documents) noexcept {
  if (documents >= (std::uint64_t{1} << 40)) {
    return std::numeric_limits<std::uint64_t>::max();
  }
  const std::uint64_t later = documents > written_metadata_first_entries
                                  ? (documents - written_metadata_first_entries + written_metadata_later_entries - 1) /
                                        written_metadata_later_entries
                                  : 0;
  return max_index_objects_size + max_index_objects * object_copy_cost +
         (written_object_header_size + written_metadata_prefix_size + object_copy_cost) +
         documents * written_metadata_entry_size +
         later * (written_object_header_size + written_metadata_later_prefix_size + object_copy_cost);
}
static_assert(tail_cost(0) == 26296 + 188, "the version-0 objects at their largest and the empty version-1 object");

// The largest tail cost blfx writes: what its reader accepts with its
// default options.
inline constexpr std::uint64_t max_tail_cost = reader_options{}.max_container_payload;

}  // namespace blfx::detail

#endif
