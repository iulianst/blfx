// The object type table (internal): for every type number blfx knows, the
// header its objects carry, the size of their fixed part on disk, the sizes
// of the matching in-memory structures of the C interface, and whether the
// inner pad follows them (docs/format-notes.md §7, §9, §10, §11).
#ifndef BLFX_SRC_TYPES_TYPE_TABLE_HPP
#define BLFX_SRC_TYPES_TYPE_TABLE_HPP

#include <blfx/object.hpp>

#include <cstdint>
#include <span>
#include <string_view>

namespace blfx::detail {

// What a type's objects hold after their header.
enum class layout_kind : std::uint8_t {
  fixed,         // a fixed-size object; the disk form is the 64-bit structure
  variable,      // a fixed part, then variable parts back to back
  can_fd64,      // types 101 and 104: data of variable length, then an extension block
  no_layout,     // a structure with no member table in the documents: opaque in C++
  tail_index,    // type 115: the reference library's tail index objects, read raw
  container,     // type 10: a log container (inside the stream: an opaque object)
  undocumented,  // a type outside the documents that is known only by its padding
};

struct type_row {
  std::uint32_t number = 0;
  std::string_view pdf_name;          // "" when the documents name no object
  std::uint16_t header_version = 0;   // the header the type's objects carry: 1, 2 or 3
  std::uint16_t header_size = 0;      // 32, 40 (version 2), 16 (type 10); 0 when unknown
  std::uint32_t disk_fixed_size = 0;  // fixed types: the object; variable types: where the
                                      // variable parts start; 101/104: where the data starts
  std::uint32_t mem64_size = 0;       // the C structure on 64-bit targets (0: none)
  std::uint32_t mem32_size = 0;       // the C structure on 32-bit Windows (0: none)
  bool padded = false;                // osz mod 4 pad bytes follow the object
  layout_kind kind = layout_kind::fixed;
  std::uint8_t variable_parts = 0;    // how many variable parts follow the fixed part
  std::string_view evidence;          // how the number was established (format-notes §10)
};

// Every row, sorted by number.
[[nodiscard]] std::span<const type_row> type_rows() noexcept;

// The row of `number`, or null when blfx has none.
[[nodiscard]] const type_row* find_type(std::uint32_t number) noexcept;

// header_mismatch when type `number` has a row naming its objects' header
// (version 1, 2 or 3) and `header_version`, an object's own field, differs
// from it; none otherwise (no row, or a type whose header is not known)
// (docs/format-notes.md §9).
[[nodiscard]] object_flags header_version_flags(std::uint32_t number, std::uint16_t header_version) noexcept;

// The anomalies of an object view the reader makes: the flags the object
// stream set when it framed the object (its container's length mismatch, a
// padding anomaly after it) and its header version's for its type.
[[nodiscard]] inline object_flags framed_anomalies(object_flags stream_flags, std::uint32_t type,
                                                   std::uint16_t header_version) noexcept {
  return stream_flags | header_version_flags(type, header_version);
}

}  // namespace blfx::detail

#endif
