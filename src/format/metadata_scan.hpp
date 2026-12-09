// The metadata enumeration (internal; docs/format-notes.md §15): the
// version-1 type-115 objects of a closing tail, which list where each
// metadata document starts, and the scan that frames the documents they
// name, or, without a usable list, the leading run of type-65 objects of
// source 2 at the start of the data region (as the reference library does).
//
// Every entry is framed on its own: a container reader at the entry's
// container (reached by a strict walk over container headers from the
// nearest container boundary already known), an object stream restarted
// for it, and the entry's document collected from there; nothing an
// earlier entry read decides this one. The readers read through a metering
// source and report to a work meter (work_meter.hpp), and share a two-slot
// cache of loaded containers (container_cache.hpp), so a file whose entries
// name its documents once, in order, is read once, and any other file
// costs at most the meter's allowances.
#ifndef BLFX_SRC_FORMAT_METADATA_SCAN_HPP
#define BLFX_SRC_FORMAT_METADATA_SCAN_HPP

#include <blfx/error.hpp>
#include <blfx/io.hpp>
#include <blfx/metadata.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace blfx::detail {

// The version-1 objects' layout (observed; docs/format-notes.md §15).
inline constexpr std::uint32_t metadata_list_type = 115;
inline constexpr std::size_t metadata_first_base = 60;  // 32-byte header + 28-byte prefix
inline constexpr std::size_t metadata_later_base = 48;  // 32-byte header + 16-byte prefix
inline constexpr std::size_t metadata_entry_bytes = 16;
inline constexpr std::size_t metadata_count_field = 46;  // the prefix's @14 (from +32), u16

// One entry of the list: the file offset of the data container holding a
// document's first byte, and that byte's offset in its uncompressed
// payload (the 4 bytes after them are not read).
struct metadata_entry {
  std::uint64_t container_offset = 0;
  std::uint32_t payload_offset = 0;
};

// The entries of the version-1 objects among `tail_objects` (a valid tail's
// copies), in file order, read in place. A version-1 object is a type-115
// object with a 32-byte header (header size 32, header version 1) of object
// version 1. The first is read in the first form (entries from +60), every
// later one in the later form (entries from +48). Each gives min(⌊@14 /
// 16⌋, the whole entries its bytes hold): @14 sets the count as in the
// reference library, but no entry is read past the object. A first one of
// fewer than 60 bytes means no list at all (no later object is read); a
// later one of fewer than 48 bytes gives no entries and the list goes on.
class metadata_entries {
public:
  explicit metadata_entries(std::span<const object> tail_objects) noexcept : objects_(tail_objects) {}
  // The next entry, or empty at the end of the list.
  [[nodiscard]] std::optional<metadata_entry> next() noexcept;

private:
  std::span<const object> objects_;
  std::size_t next_object_ = 0;
  bool first_seen_ = false;
  bool ended_ = false;
  std::span<const std::byte> entries_;  // the current object's entries not yet given
};

// True when the list holds at least one entry (tail_info::
// metadata_index_decoded(), and entry mode).
[[nodiscard]] bool metadata_list_has_entry(std::span<const object> tail_objects) noexcept;

// Where an enumeration reads.
struct metadata_region {
  byte_source* source = nullptr;  // the file; read through the scan's own wrappers only
  std::uint32_t header_length = 0;
  // The data region's end: a standing tail claim's 0x48, else the file's
  // size. D, the meter's data bytes, is end - header_length.
  std::uint64_t end = 0;
  // A standing claim's tail copies (empty without one): the list.
  std::span<const object> tail_objects;
};

// What tests read from, and set in, one scan (never used by blfx itself).
struct metadata_scan_probe {
  // Set before the scan, each applied when set: the slack of each of the
  // three allowances, and the read and inflation allowances whole.
  std::optional<std::uint64_t> read_slack;
  std::optional<std::uint64_t> inflate_slack;
  std::optional<std::uint64_t> framed_slack;
  std::optional<std::uint64_t> read_allowance;
  std::optional<std::uint64_t> inflate_allowance;
  // Read after the scan.
  bool entry_mode = false;
  bool tripped = false;
  std::uint64_t data_bytes = 0;  // D
  std::uint64_t read = 0;        // R
  std::uint64_t inflated = 0;    // I
  std::uint64_t framed = 0;      // F
  std::uint64_t yielded = 0;     // Y
  std::uint64_t header_steps = 0;
  std::uint64_t deliveries = 0;
  std::uint64_t read_allowance_used = 0;     // A_R as applied
  std::uint64_t inflate_allowance_used = 0;  // A_I as applied
};

// Enumerates the documents of `region` (blfx/metadata.hpp), calling
// `visit(context, document)` for each. Strict reading whatever
// options.recovery says, under options' object and payload caps. Returns
// errc::too_large when the work meter trips, else the first error the
// region's source reported, else success. `probe` may be null.
[[nodiscard]] result<void> scan_metadata(const metadata_region& region, const reader_options& options, void* context,
                                         metadata_visit_fn visit, metadata_scan_probe* probe);

// for_each_metadata()'s work (src/api/metadata.cpp): the file's own view
// opened as reader::open opens it, then scan_metadata() with `probe`.
[[nodiscard]] result<void> scan_metadata_of(byte_source& source, const reader_options& options, void* context,
                                            metadata_visit_fn visit, metadata_scan_probe* probe);

}  // namespace blfx::detail

#endif
