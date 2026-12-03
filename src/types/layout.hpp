// Layout rows (internal): one row per member of a typed object, and one per
// variable part, as the per-document tables under layouts/ list them
// (docs/format-notes.md §11, §12).
//
// Offsets and sizes are the measured structure layouts; the names are the
// published documents'. For a fixed-size object the disk offset is the
// 64-bit structure's offset; for a variable-length object it is the 32-bit
// structure's, since that is the disk form of the fixed part (format-notes
// §11).
#ifndef BLFX_SRC_TYPES_LAYOUT_HPP
#define BLFX_SRC_TYPES_LAYOUT_HPP

#include <cstdint>
#include <span>
#include <string_view>

namespace blfx::detail {

enum class member_kind : std::uint8_t {
  u8, u16, u32, u64, i8, i16, i32, i64, f64,
  bytes,     // a byte array or a nested structure, copied as bytes
  pointer,   // a pointer slot of the C structure: zero bytes on disk, a variable part in C++
  reserved,  // a member the documents do not list (reserved_<offset>)
};

struct member_row {
  std::string_view name;
  std::uint32_t disk_offset = 0;
  std::uint32_t size = 0;
  member_kind kind = member_kind::u8;
  std::uint32_t mem64_offset = 0;
  std::uint32_t mem32_offset = 0;
};

// A variable part: its length member and the pointer slot of the C
// structure that carries it.
struct variable_part_row {
  std::string_view name;
  std::uint32_t length_disk_offset = 0;  // the length member, inside the fixed part
  std::uint8_t length_width = 4;         // its width in bytes: 2 or 4
  std::uint8_t unit = 1;                 // bytes per length unit (1; the wide text decides its own)
  std::uint32_t pointer_mem64_offset = 0;
  std::uint32_t pointer_mem32_offset = 0;
};

struct layout {
  std::span<const member_row> members;
  std::span<const variable_part_row> parts;  // in disk order
};

}  // namespace blfx::detail

#endif
