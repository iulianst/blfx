// The C interface's write conversion (docs/format-notes.md §11, §18).
#include "memory_form.hpp"

#include "../types/layouts/can_general.inc"
#include "../types/layouts/ethernet.inc"
#include "../types/layouts/most.inc"
#include "../types/layouts/tpdiag.inc"
#include "../types/type_rows.inc"
#include "../types/type_table.hpp"
#include "../types/wide.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <cwchar>
#include <limits>
#include <optional>

namespace blfx::detail::cabi {

namespace {

namespace L = layouts;

// The index of the row of the length member of `part`: the one non-pointer
// row at its disk offset; no_row when there is none or it is not as wide as
// the part row says.
constexpr std::size_t no_row = static_cast<std::size_t>(-1);
constexpr std::size_t length_row(std::span<const member_row> members, const variable_part_row& part) {
  std::size_t found = no_row;
  for (std::size_t i = 0; i < members.size(); ++i) {
    const member_row& r = members[i];
    if (r.kind != member_kind::pointer && r.disk_offset == part.length_disk_offset) {
      if (found != no_row) {
        return no_row;
      }
      found = i;
    }
  }
  if (found == no_row || members[found].size != part.length_width ||
      (part.length_width != 2 && part.length_width != 4) || part.unit != 1) {
    return no_row;
  }
  return found;
}

// A conversion entry: its rows, with the fixed size of its type row and
// each part's length row found at compile time (a number without a type
// row, or a part without its length row, fails the checks below).
constexpr memory_layout entry(std::uint32_t number, std::span<const member_row> members,
                              std::span<const variable_part_row> parts) {
  memory_layout m;
  m.number = number;
  m.members = members;
  m.parts = parts;
  const std::size_t row = type_rows_data::index_of(number);
  m.start = row < type_rows_data::rows.size() ? type_rows_data::rows[row].disk_fixed_size : 0;
  m.length_rows.fill(no_row);
  for (std::size_t j = 0; j < parts.size() && j < max_parts; ++j) {
    m.length_rows[j] = length_row(members, parts[j]);
  }
  m.wide_text = number == 118;
  m.struct_length_30 = number >= 120 && number <= 123;
  m.static_size_12 = number == 128;
  return m;
}

// Every variable-length type the C interface converts, sorted by number:
// the padded family, 102, 118 to 123 and 128 (format-notes §11), and type
// 32 by position (format-notes §12.7).
constexpr std::array layouts_by_number{
    entry(6, L::environment_variable, L::environment_variable_parts),
    entry(7, L::environment_variable, L::environment_variable_parts),
    entry(8, L::environment_variable, L::environment_variable_parts),
    entry(9, L::environment_variable, L::environment_variable_parts),
    entry(32, L::most_pkt, L::most_pkt_parts),
    entry(33, L::most_pkt2, L::most_pkt2_parts),
    entry(65, L::app_text, L::app_text_parts),
    entry(69, L::most_alloc_tab, L::most_alloc_tab_parts),
    entry(71, L::ethernet_frame, L::ethernet_frame_parts),
    entry(72, L::system_variable, L::system_variable_parts),
    entry(76, L::most150_message, L::most150_message_parts),
    entry(77, L::most150_pkt, L::most150_pkt_parts),
    entry(78, L::most_ethernet_pkt, L::most_ethernet_pkt_parts),
    entry(79, L::most150_message_fragment, L::most150_message_fragment_parts),
    entry(80, L::most150_pkt_fragment, L::most150_pkt_fragment_parts),
    entry(81, L::most_ethernet_pkt_fragment, L::most_ethernet_pkt_fragment_parts),
    entry(83, L::most150_alloc_tab, L::most150_alloc_tab_parts),
    entry(84, L::most50_message, L::most50_message_parts),
    entry(85, L::most50_pkt, L::most50_pkt_parts),
    entry(92, L::event_comment, L::event_comment_parts),
    entry(93, L::wlan_frame, L::wlan_frame_parts),
    entry(96, L::global_marker, L::global_marker_parts),
    entry(97, L::afdx_frame, L::afdx_frame_parts),
    entry(102, L::ethernet_rx_error, L::ethernet_rx_error_parts),
    entry(118, L::test_structure, L::test_structure_parts),
    entry(119, L::diag_request_interpretation, L::diag_request_interpretation_parts),
    entry(120, L::ethernet_frame_ex, L::ethernet_frame_ex_parts),
    entry(121, L::ethernet_frame_ex, L::ethernet_frame_ex_parts),
    entry(122, L::ethernet_error_ex, L::ethernet_error_ex_parts),
    entry(123, L::ethernet_error_ex, L::ethernet_error_ex_parts),
    entry(128, L::trigger_condition, L::trigger_condition_parts),
};

// A member's width in a structure whose pointers are `pointer` bytes (a
// pointer row is a 4-byte slot on disk).
constexpr std::uint64_t width_in(const member_row& r, std::uint64_t pointer) noexcept {
  return r.kind == member_kind::pointer ? pointer : r.size;
}

// The tables' own rules, checked at compile time:
// - the entry's type has a row, variable-length (or type 32, which has no
//   typed layout, format-notes §12.7), with as many parts as the entry, at
//   most max_parts, and the entry's start is that row's disk fixed size;
// - the first row is the header at offset 0; the rows go up in disk offset
//   without overlapping;
// - every row lies inside both the 64-bit and the 32-bit structure; every
//   member that is not a pointer lies at the same offset in both
//   structures and on disk, inside the disk fixed part and before every
//   pointer slot of both structures (so the fixed part is the structure's
//   prefix, and reading a member never touches a pointer slot);
// - the pointer rows are the parts' pointers, in the parts' order, at both
//   structure offsets; every part has its length member.
constexpr bool layout_sound(const memory_layout& m) {
  const std::size_t index = type_rows_data::index_of(m.number);
  if (index >= type_rows_data::rows.size()) {
    return false;
  }
  const type_row* const row = &type_rows_data::rows[index];
  if (!(row->kind == layout_kind::variable || (m.number == 32 && row->kind == layout_kind::no_layout)) ||
      row->variable_parts != m.parts.size() || m.parts.size() > max_parts || m.start != row->disk_fixed_size) {
    return false;
  }
  if (m.members.empty() || m.parts.empty() || m.members[0].disk_offset != 0 || m.members[0].mem64_offset != 0 ||
      m.members[0].mem32_offset != 0 || m.members[0].size < 32) {
    return false;
  }
  for (std::size_t i = 1; i < m.members.size(); ++i) {
    const member_row& a = m.members[i - 1];
    const member_row& b = m.members[i];
    if (std::uint64_t{a.disk_offset} + a.size > b.disk_offset) {
      return false;
    }
  }
  std::uint64_t first_pointer64 = std::numeric_limits<std::uint64_t>::max();
  std::uint64_t first_pointer32 = std::numeric_limits<std::uint64_t>::max();
  for (const member_row& r : m.members) {
    if (std::uint64_t{r.mem64_offset} + width_in(r, 8) > row->mem64_size ||
        std::uint64_t{r.mem32_offset} + width_in(r, 4) > row->mem32_size) {
      return false;
    }
    if (r.kind == member_kind::pointer) {
      first_pointer64 = std::min<std::uint64_t>(first_pointer64, r.mem64_offset);
      first_pointer32 = std::min<std::uint64_t>(first_pointer32, r.mem32_offset);
    }
  }
  std::size_t pointer = 0;
  for (const member_row& r : m.members) {
    if (r.kind != member_kind::pointer) {
      const std::uint64_t end = std::uint64_t{r.disk_offset} + r.size;
      if (r.mem64_offset != r.disk_offset || r.mem32_offset != r.disk_offset || end > m.start ||
          end > first_pointer64 || end > first_pointer32) {
        return false;
      }
      continue;
    }
    if (pointer >= m.parts.size() || r.size != 4 || r.mem64_offset != m.parts[pointer].pointer_mem64_offset ||
        r.mem32_offset != m.parts[pointer].pointer_mem32_offset) {
      return false;
    }
    ++pointer;
  }
  if (pointer != m.parts.size()) {
    return false;
  }
  for (std::size_t j = 0; j < m.parts.size(); ++j) {
    if (m.length_rows[j] == no_row || m.length_rows[j] != length_row(m.members, m.parts[j])) {
      return false;
    }
  }
  return true;
}

// The index of the entry of `number`, or layouts_by_number.size().
constexpr std::size_t entry_index(std::uint32_t number) {
  for (std::size_t i = 0; i < layouts_by_number.size(); ++i) {
    if (layouts_by_number[i].number == number) {
      return i;
    }
  }
  return layouts_by_number.size();
}

// Every entry sound, the numbers going up.
constexpr bool all_sound() {
  for (std::size_t i = 0; i < layouts_by_number.size(); ++i) {
    if (!layout_sound(layouts_by_number[i])) {
      return false;
    }
    if (i > 0 && layouts_by_number[i - 1].number >= layouts_by_number[i].number) {
      return false;
    }
  }
  return true;
}
// The other way round: every row of the type table that is variable-length
// or has variable parts of any other kind (type 32, which has no typed
// layout, and any row added later) has an entry with its number of parts,
// so no type the reader takes as variable-length is written as the
// caller's bytes. The one kind left out is CAN FD 64 (101, 104): its parts
// are inline arrays of its structure, not pointers, and the caller's bytes
// are its disk form (format-notes §13, §18).
constexpr bool every_variable_type_converted() {
  for (const type_row& r : type_rows_data::rows) {
    if (r.kind == layout_kind::variable || (r.variable_parts != 0 && r.kind != layout_kind::can_fd64)) {
      const std::size_t i = entry_index(r.number);
      if (i >= layouts_by_number.size() || layouts_by_number[i].parts.size() != r.variable_parts) {
        return false;
      }
    }
  }
  return true;
}
static_assert(all_sound(), "a conversion table breaks its rules");
static_assert(every_variable_type_converted(), "a variable-length type has no conversion entry");

constexpr bool pointer64 = sizeof(void*) == 8;
static_assert(sizeof(void*) == 8 || sizeof(void*) == 4);

constexpr std::uint32_t pointer_offset(const variable_part_row& p) noexcept {
  return pointer64 ? p.pointer_mem64_offset : p.pointer_mem32_offset;
}

// A length member's value (at its disk offset, the same in the structure).
std::uint32_t read_length(const unsigned char* object, const member_row& r) noexcept {
  if (r.size == 2) {
    std::uint16_t v = 0;
    std::memcpy(&v, object + r.disk_offset, sizeof v);
    return v;
  }
  std::uint32_t v = 0;
  std::memcpy(&v, object + r.disk_offset, sizeof v);
  return v;
}

bool is_length_row(const memory_layout& layout, std::size_t index) noexcept {
  for (std::size_t j = 0; j < layout.parts.size(); ++j) {
    if (layout.length_rows[j] == index) {
      return true;
    }
  }
  return false;
}

constexpr std::uint32_t object_signature = 0x4A424F4Cu;  // "LOBJ" read little-endian

void put_le(std::vector<std::byte>& out, std::size_t at, std::uint64_t value, std::size_t width) noexcept {
  for (std::size_t i = 0; i < width; ++i) {
    out[at + i] = static_cast<std::byte>((value >> (8 * i)) & 0xFF);
  }
}

// One part as read from the caller's structure.
struct part_in {
  const unsigned char* data = nullptr;  // read only for a length that is not 0
  std::uint32_t length = 0;             // the caller's length member (bytes, or wchar_t units)
  std::uint64_t disk_bytes = 0;         // the bytes it takes on disk
  std::uint64_t disk_length = 0;        // the length member written (bytes, or disk units)
};

}  // namespace

const memory_layout* find_memory_layout(std::uint32_t number) noexcept {
  const std::size_t i = entry_index(number);
  return i < layouts_by_number.size() ? &layouts_by_number[i] : nullptr;
}

bool build_disk_form(const memory_layout& layout, const unsigned char* object, int disk_width,
                     std::uint64_t max_object_size, std::vector<std::byte>& out) {
  if (disk_width != 2 && disk_width != 4) {
    return false;
  }
  const std::uint64_t start = layout.start;
  const std::size_t part_count = layout.parts.size();  // at most max_parts (checked at compile time)

  // What is read of the caller's memory (format-notes §18): the length
  // members first; then the pointer slot of each part whose length is not
  // 0 (an empty part's slot may lie past what the caller owns); later the
  // other members that are not pointers, and the parts (converted wide
  // text twice: counted, then converted). The pointers and the size are
  // checked before any part byte is read or anything is allocated, except
  // that converted wide text is checked on a lower bound before it is read
  // and on its exact size after it is counted (a count that reads each
  // part within its length member), still before anything is allocated.
  std::array<part_in, max_parts> parts{};
  for (std::size_t j = 0; j < part_count; ++j) {
    parts[j].length = read_length(object, layout.members[layout.length_rows[j]]);
  }
  for (std::size_t j = 0; j < part_count; ++j) {
    part_in& in = parts[j];
    if (in.length == 0) {
      continue;
    }
    const void* pointer = nullptr;
    std::memcpy(&pointer, object + pointer_offset(layout.parts[j]), sizeof pointer);
    if (pointer == nullptr) {
      return false;
    }
    in.data = static_cast<const unsigned char*>(pointer);
  }

  constexpr std::uint64_t caller_unit = sizeof(wchar_t);
  const bool converting = layout.wide_text && caller_unit != static_cast<std::uint64_t>(disk_width);
  std::uint64_t least = start;  // the smallest the object can be, in 64 bits
  for (std::size_t j = 0; j < part_count; ++j) {
    part_in& in = parts[j];
    if (!layout.wide_text) {
      in.disk_bytes = in.length;
      in.disk_length = in.length;
    } else if (!converting) {
      in.disk_bytes = std::uint64_t{in.length} * caller_unit;
      in.disk_length = in.length;
    }
    // A converted unit is at least 2 bytes on disk: one UTF-16 unit for
    // each UTF-32 one, one UTF-32 unit for at most two UTF-16 ones.
    least += converting ? std::uint64_t{in.length} * 2 : in.disk_bytes;
  }
  constexpr std::uint64_t size_field_max = std::numeric_limits<std::uint32_t>::max();
  if (least > size_field_max || least > max_object_size) {
    return false;
  }

  // Wide text whose width differs from the disk's: converted, and refused
  // when a unit cannot be (the C++ writer's rule, format-notes §14); the
  // length members count the disk's units.
  std::uint64_t size = start;
  for (std::size_t j = 0; j < part_count; ++j) {
    part_in& in = parts[j];
    if (converting && in.length != 0) {
      const wide_units units{
          std::span<const std::byte>(reinterpret_cast<const std::byte*>(in.data),
                                     static_cast<std::size_t>(std::uint64_t{in.length} * caller_unit)),
          static_cast<int>(caller_unit)};
      const std::optional<std::uint64_t> count = count_valid(units, disk_width);
      if (!count) {
        return false;
      }
      in.disk_length = *count;
      in.disk_bytes = *count * static_cast<std::uint64_t>(disk_width);
    }
    size += in.disk_bytes;
  }
  if (size > size_field_max || size > max_object_size) {
    return false;
  }
  for (std::size_t j = 0; j < part_count; ++j) {
    if (parts[j].disk_length > (layout.parts[j].length_width == 2 ? 0xFFFFu : size_field_max)) {
      return false;  // a converted length too wide for its member
    }
  }

  // The fixed part: each member that is not a pointer or a length at its
  // offset (the same in the structure and on disk), each length member from
  // the part written, every other byte zero.
  out.assign(static_cast<std::size_t>(size), std::byte{0});
  for (std::size_t i = 0; i < layout.members.size(); ++i) {
    const member_row& r = layout.members[i];
    if (r.kind != member_kind::pointer && !is_length_row(layout, i)) {
      std::memcpy(out.data() + r.disk_offset, object + r.disk_offset, r.size);
    }
  }
  // The signature and the type number as the caller checked them (the
  // signature "LOBJ", the type this layout was found for), not a second
  // read of the caller's memory, which may have changed since.
  put_le(out, 0, object_signature, 4);
  put_le(out, 12, layout.number, 4);
  put_le(out, 8, size, 4);  // the object size, computed
  if (layout.struct_length_30) {
    put_le(out, 32, 30, 2);
  }
  if (layout.static_size_12) {
    put_le(out, 20, 12, 2);
  }
  // The parts back to back.
  std::uint64_t at = start;
  for (std::size_t j = 0; j < part_count; ++j) {
    const variable_part_row& p = layout.parts[j];
    const part_in& in = parts[j];
    put_le(out, p.length_disk_offset, in.disk_length, p.length_width);
    if (in.disk_bytes == 0) {
      continue;
    }
    const auto dest = std::span<std::byte>(out).subspan(static_cast<std::size_t>(at),
                                                        static_cast<std::size_t>(in.disk_bytes));
    if (converting) {
      const wide_units units{
          std::span<const std::byte>(reinterpret_cast<const std::byte*>(in.data),
                                     static_cast<std::size_t>(std::uint64_t{in.length} * caller_unit)),
          static_cast<int>(caller_unit)};
      convert_into(units, disk_width, dest);
    } else {
      std::memcpy(dest.data(), in.data, dest.size());
    }
    at += in.disk_bytes;
  }
  return true;
}

}  // namespace blfx::detail::cabi
