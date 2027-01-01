// The closing tail of a BLF file (internal; docs/format-notes.md §15).
//
// A file closed by the reference library ends with two regions after its
// data, each one or more containers: the tail region (header 0x48 its
// offset, 0x50 its length, the sum over its containers with their pads)
// holding type-115 objects, and the final region (0x54 its length, summed
// the same way) holding one type-65 object per comment attribute, in
// ascending order of the names (order_attributes()).
// The header's three fields are a claim. check_tail() verifies all of it
// before the reader uses it, and never makes the reader drop data: a claim
// that fails any check leaves the whole file as the data region and only
// reports which check failed (blfx/file_info.hpp, tail_status).
//
// The reference library cuts each region at 131072 payload bytes, so the
// tail region and the final region are each one or more containers; 0x50
// and 0x54 are their lengths, pads included.
//
// The check walks the container headers from the header length to 0x48
// (16 bytes read per container, no payload, nothing stored per container);
// reader::open() leaves that walk, the only part that grows with the file,
// until something needs it (tail_walk). It reads the tail and final regions under the reader's caps, in strict
// mode whatever the reader's recovery mode: each region's containers walked
// first, by size and pad only, landing exactly on its end; then its
// payload, its containers together yielding at most the payload cap in each
// pass.
#ifndef BLFX_SRC_FORMAT_TAIL_HPP
#define BLFX_SRC_FORMAT_TAIL_HPP

#include "file_header.hpp"

#include <blfx/error.hpp>
#include <blfx/file_info.hpp>
#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace blfx::detail {

// The version field (0x08) from which the reference reader uses 0x48.
inline constexpr std::uint32_t min_tail_version = 4010600;
inline constexpr std::uint32_t tail_object_type = 115;
inline constexpr std::uint32_t attribute_object_type = 65;

// What each copy a tail keeps costs against the payload cap beyond the
// bytes it holds: fixed figures, the same in every build, so that the same
// file and options give the same tail_status everywhere (blfx/file_info.hpp).
// Each is at least the size of the structure it stands for in any build.
inline constexpr std::uint64_t object_copy_cost = 128;
inline constexpr std::uint64_t attribute_copy_cost = 128;
static_assert(sizeof(object) <= object_copy_cost);
static_assert(sizeof(comment_attribute) <= attribute_copy_cost);

struct tail_check {
  tail_status status = tail_status::none;
  std::uint64_t check_offset = 0;
  // Where the data region ends: 0x48 for a valid tail (both valid
  // statuses), else the file's size.
  std::uint64_t data_end = 0;
  std::vector<object> objects;               // the tail region's, in file order
  // The final region's attributes, sorted by name, one per name
  // (order_attributes()).
  std::vector<comment_attribute> attributes;
  // With return_tail_objects: the final region's objects (copies, as
  // `objects`), in file order, which next() returns after the tail's.
  std::vector<object> final_objects;
  // Both valid statuses: the payload bytes from 0x48 to the file's end (the
  // tail region's containers', then the final region's), which a read of
  // the whole file gives after the data region; and the first
  // min(16, after_size) of them, read across the containers.
  std::uint64_t after_size = 0;
  std::array<std::byte, 16> after_head{};
  std::size_t after_head_size = 0;
  // Both valid statuses, with tail_walk::when_needed: 0x48 is not yet known
  // to be a container boundary (walk_to_tail() or a read of the data tells).
  bool walk_pending = false;
};

struct walk_stop;  // container_reader.hpp

// When check_tail_with_stats() walks the container headers to 0x48.
enum class tail_walk {
  now,          // before the regions are read
  // Only when the claim fails another check, for the status and offset the
  // order of the checks gives; else tail_check::walk_pending is set.
  when_needed
};

// The walk over the container headers of a file of `file_size` bytes, from
// the header length to `tail_offset` (a claim within the file), strictly,
// 16 bytes read per container: landed when 0x48 is a container boundary.
[[nodiscard]] result<walk_stop> walk_to_tail(byte_source& source, std::uint32_t header_length,
                                             std::uint64_t tail_offset, std::uint64_t file_size,
                                             const reader_options& options);
// The status of a claim whose walk did not land.
[[nodiscard]] tail_status walk_status(const walk_stop& stop) noexcept;

// Checks the tail claimed by `header` in `source`, a file of `file_size`
// bytes whose header `header` was parsed from (so its header length is at
// least 144 and within the file). Every failed check is a status, never an
// error; an error is one the source reported while the tail was checked,
// returned as the source gave it (or a file size at or beyond 2^63, which
// no reader can scan).
[[nodiscard]] result<tail_check> check_tail(byte_source& source, const raw_header& header, std::uint64_t file_size,
                                            const reader_options& options);

// The payload bytes each pass over a region yielded (stored bytes read,
// zlib bytes inflated), summed over check_tail's passes: the first pass
// (payload size and first bytes) and the object pass, per region.
struct region_stats {
  std::uint64_t tail_first_pass = 0;
  std::uint64_t tail_object_pass = 0;
  std::uint64_t final_first_pass = 0;
  std::uint64_t final_object_pass = 0;
};

// check_tail(), also reporting what its region passes yielded (tests), and
// walking when `walk` says.
[[nodiscard]] result<tail_check> check_tail_with_stats(byte_source& source, const raw_header& header,
                                                       std::uint64_t file_size, const reader_options& options,
                                                       region_stats& stats, tail_walk walk = tail_walk::now);

// One comment attribute from a type-65 object's bytes (`object` is the
// whole object, osz bytes): source +32, reserved +36, text length +40, four
// unspecified bytes +44, text from +48 (CAN_and_General §3.21;
// docs/format-notes.md §15). The text's width is detected
// (docs/format-notes.md §14); an object too short for its text length
// field, a text length past the object, or a text that fails the width
// test is malformed.
[[nodiscard]] comment_attribute parse_attribute(std::span<const std::byte> object);

// Orders the attributes as the reference library lists them
// (docs/format-notes.md §15): those with a key (attribute_key(), from each
// one's own name and width) first, by a stable sort in ascending key order,
// of each run of equal keys only the last in the list's order kept (the
// later object of a name wins); then the malformed ones and those with no
// key (width-4 units of surrogate value or above U+10FFFF), in the list's
// order, never merged. O(n log n) key comparisons, each bounded by the
// shorter name; the keys and the reordering take at most a list of n keys
// (each no larger than its name), n indices and n attributes besides the
// list. `compares`, when given, gets the number of key comparisons made
// (tests).
void order_attributes(std::vector<comment_attribute>& attributes, std::uint64_t* compares);

// Fills a reader's tail_info (its members are private to blfx).
struct tail_access {
  static void fill(tail_info& info, std::vector<object> objects, std::vector<comment_attribute> attributes) noexcept {
    info.objects_ = std::move(objects);
    info.attributes_ = std::move(attributes);
    info.index_decoded_ = false;
    info.metadata_index_decoded_ = false;
    info.dropped_ = false;
  }
  // A seek index was decoded from the tail's objects (seek_index).
  static void set_index_decoded(tail_info& info, bool decoded) noexcept { info.index_decoded_ = decoded; }
  // The version-1 objects list at least one metadata document (metadata_scan).
  static void set_metadata_index_decoded(tail_info& info, bool decoded) noexcept {
    info.metadata_index_decoded_ = decoded;
  }
  // A claim refuted after open(): the tail reports nothing from now on, its
  // storage kept until the reader's destruction.
  static void drop(tail_info& info) noexcept { info.dropped_ = true; }
  // A claim refused before any of the tail was handed out: nothing points
  // into the copies, which are freed.
  static void refuse(tail_info& info) noexcept {
    info.dropped_ = true;
    info.objects_.clear();
    info.attributes_.clear();
  }
};

}  // namespace blfx::detail

#endif
