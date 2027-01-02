// The C interface's conversions between the disk form and the in-memory
// form of variable-length objects (docs/format-notes.md §11, §14, §18).
#include "memory_form.hpp"

#include "../internal_error.hpp"
#include "../types/layouts/can_general.inc"
#include "../types/layouts/ethernet.inc"
#include "../types/layouts/most.inc"
#include "../types/layouts/tpdiag.inc"
#include "../types/type_rows.inc"
#include "../types/type_table.hpp"
#include "../types/wide.hpp"

#include <blfx/endian.hpp>
#include <blfx/options.hpp>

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
  if (row < type_rows_data::rows.size()) {
    m.mem64_size = type_rows_data::rows[row].mem64_size;
    m.mem32_size = type_rows_data::rows[row].mem32_size;
    if (type_rows_data::rows[row].header_version == 3 && type_rows_data::rows[row].disk_fixed_size >= 32) {
      m.static_size = static_cast<std::uint16_t>(type_rows_data::rows[row].disk_fixed_size - 32);
    }
  }
  // The types whose read returns the size on disk in the size field, as the
  // reference library's read did (format-notes §18); every other converted
  // type returns the structure's size plus its parts' bytes in memory.
  m.size_field_is_disk_size = number == 71 || number == 78 || number == 83 || number == 92 || number == 102 ||
                              (number >= 120 && number <= 123) || number == 128 || number == 139 || number == 140;
  // The types whose empty part reads as a null pointer, as the 2026
  // reference library's read leaves it (format-notes §12.1, §18).
  m.empty_part_null = number == 139 || number == 140;
  return m;
}

// Every variable-length type the C interface converts, sorted by number:
// the padded family, 102, 118 to 123, 128, 139 and 140 (format-notes §11), and type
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
    entry(139, L::can_xl_channel_frame, L::can_xl_channel_frame_parts),
    entry(140, L::can_xl_channel_error_frame, L::can_xl_channel_error_frame_parts),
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
  // Both structures hold the size field (+8..+11) and fit the read's image;
  // the fixed part fits the 32-bit structure.
  if (m.mem64_size != row->mem64_size || m.mem32_size != row->mem32_size || m.mem64_size < 16 ||
      m.mem32_size < 16 || m.mem64_size > max_memory_size || m.mem32_size > max_memory_size ||
      m.start > m.mem32_size) {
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
  // The fixed-offset writes of the disk form lie within its fixed part:
  // the structure length at +32..+33 (types 120 to 123) and the header's
  // +20..+21 (the version-3 types).
  if ((m.struct_length_30 && m.start < 34) || (m.static_size != 0 && m.start < 22)) {
    return false;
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

// find_memory_layout()'s table: for each number up to the largest entry's,
// the index of its entry, or layouts_by_number.size() when it has none; a
// larger number has none (the numbers go up, all_sound()). One indexed load
// instead of a scan of every entry, which a type without an entry paid in
// full on each read and free.
static_assert(layouts_by_number.size() < 0xFF, "an entry index fits in a byte");
constexpr std::size_t index_table_size = std::size_t{layouts_by_number.back().number} + 1;
constexpr std::array<std::uint8_t, index_table_size> make_index_table() {
  std::array<std::uint8_t, index_table_size> t{};
  for (std::size_t n = 0; n < t.size(); ++n) {
    t[n] = static_cast<std::uint8_t>(entry_index(static_cast<std::uint32_t>(n)));
  }
  return t;
}
constexpr std::array<std::uint8_t, index_table_size> index_by_number = make_index_table();

// The table answers as the scan does for every number it holds, and the
// scan finds nothing past it.
constexpr bool index_table_matches_scan() {
  for (std::size_t n = 0; n < index_by_number.size(); ++n) {
    if (index_by_number[n] != entry_index(static_cast<std::uint32_t>(n))) {
      return false;
    }
  }
  return entry_index(static_cast<std::uint32_t>(index_by_number.size())) == layouts_by_number.size();
}
static_assert(index_table_matches_scan(), "the layout index table disagrees with the entries");

// The copies of the members both forms hold, at the same offsets
// (fill_disk_form, write_memory_form): an entry's rows that are neither
// pointers nor length members, joined where one ends at the next one's
// offset, so each run is one memcpy. Built at compile time from the rows. A
// run never spans an alignment gap, a pointer slot or a length member:
// those bytes stay as the function writes them (zero, a planned length, a
// pointer), and a gap is never read (memory_form.hpp).
struct copy_run {
  std::uint32_t offset = 0;  // the same in the structure and on disk
  std::uint32_t bytes = 0;
};
constexpr std::size_t max_runs = 8;  // room for every entry's runs (checked below)
struct copy_runs {
  std::array<copy_run, max_runs> runs{};
  std::size_t count = 0;
  bool fits = true;  // false: the entry needs more than max_runs
};

// Whether row `index` of `m` is the length member of one of its parts.
constexpr bool is_length_index(const memory_layout& m, std::size_t index) {
  for (std::size_t j = 0; j < m.parts.size() && j < max_parts; ++j) {
    if (m.length_rows[j] == index) {
      return true;
    }
  }
  return false;
}

// Whether row `r` (row `index` of `m`) is copied as it is.
constexpr bool copied_row(const memory_layout& m, std::size_t index) {
  return m.members[index].kind != member_kind::pointer && !is_length_index(m, index);
}

// `m`'s runs, its rows taken in order (they go up in disk offset without
// overlapping, all_sound()).
constexpr copy_runs runs_of(const memory_layout& m) {
  copy_runs out;
  for (std::size_t i = 0; i < m.members.size(); ++i) {
    const member_row& r = m.members[i];
    if (!copied_row(m, i) || r.size == 0) {
      continue;
    }
    if (out.count != 0 && out.runs[out.count - 1].offset + out.runs[out.count - 1].bytes == r.disk_offset) {
      out.runs[out.count - 1].bytes += r.size;
      continue;
    }
    if (out.count == max_runs) {
      out.fits = false;
      return out;
    }
    out.runs[out.count] = copy_run{r.disk_offset, r.size};
    ++out.count;
  }
  return out;
}

constexpr std::array<copy_runs, layouts_by_number.size()> make_runs_table() {
  std::array<copy_runs, layouts_by_number.size()> t{};
  for (std::size_t i = 0; i < t.size(); ++i) {
    t[i] = runs_of(layouts_by_number[i]);
  }
  return t;
}
constexpr std::array<copy_runs, layouts_by_number.size()> runs_by_entry = make_runs_table();

// Every entry's runs cover exactly the bytes of its copied rows: the runs
// fit, are not empty, go up with a byte not copied between two of them,
// and end inside the fixed part; every copied row lies inside one run; and
// the runs hold as many bytes as the copied rows. The rows do not overlap
// (all_sound()), so together these leave no byte of a run outside a copied
// row (no gap, pointer slot or length member) and no copied byte outside
// a run. A copied row is told here from the part rows' length offsets, not
// through copied_row(), so a builder that copies a length fails the check.
constexpr bool is_length_offset(const memory_layout& m, std::uint32_t disk_offset) {
  for (const variable_part_row& p : m.parts) {
    if (p.length_disk_offset == disk_offset) {
      return true;
    }
  }
  return false;
}
constexpr bool runs_cover_exactly() {
  for (std::size_t e = 0; e < layouts_by_number.size(); ++e) {
    const memory_layout& m = layouts_by_number[e];
    const copy_runs& c = runs_by_entry[e];
    if (!c.fits) {
      return false;
    }
    std::uint64_t run_bytes = 0;
    for (std::size_t k = 0; k < c.count; ++k) {
      const copy_run& run = c.runs[k];
      if (run.bytes == 0 || std::uint64_t{run.offset} + run.bytes > m.start ||
          (k > 0 && run.offset <= std::uint64_t{c.runs[k - 1].offset} + c.runs[k - 1].bytes)) {
        return false;
      }
      run_bytes += run.bytes;
    }
    std::uint64_t row_bytes = 0;
    for (const member_row& r : m.members) {
      if (r.kind == member_kind::pointer || is_length_offset(m, r.disk_offset) || r.size == 0) {
        continue;
      }
      row_bytes += r.size;
      bool inside = false;
      for (std::size_t k = 0; k < c.count && !inside; ++k) {
        inside = c.runs[k].offset <= r.disk_offset &&
                 std::uint64_t{r.disk_offset} + r.size <= std::uint64_t{c.runs[k].offset} + c.runs[k].bytes;
      }
      if (!inside) {
        return false;
      }
    }
    if (run_bytes != row_bytes) {
      return false;
    }
  }
  return true;
}
static_assert(runs_cover_exactly(), "the runs do not cover exactly the members that are not pointers or lengths");

// The runs of `layout`, an entry of the table (find_memory_layout()).
const copy_runs& runs_for(const memory_layout& layout) noexcept {
  const std::size_t i =
      layout.number < index_by_number.size() ? index_by_number[layout.number] : layouts_by_number.size();
  if (i >= layouts_by_number.size() || &layouts_by_number[i] != &layout) {
    internal_error("a form written from a layout outside the table");
  }
  return runs_by_entry[i];
}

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

constexpr std::uint32_t object_signature = 0x4A424F4Cu;  // "LOBJ" read little-endian

void put_le(std::span<std::byte> out, std::size_t at, std::uint64_t value, std::size_t width) noexcept {
  for (std::size_t i = 0; i < width; ++i) {
    out[at + i] = static_cast<std::byte>((value >> (8 * i)) & 0xFF);
  }
}

}  // namespace

const memory_layout* find_memory_layout(std::uint32_t number) noexcept {
  if (number >= index_by_number.size()) {
    return nullptr;
  }
  const std::size_t i = index_by_number[number];
  return i < layouts_by_number.size() ? &layouts_by_number[i] : nullptr;
}

bool place_converted(std::span<std::byte> dest, wide_units units, int disk_width, convert_fn convert) noexcept {
  const std::uint64_t planned = dest.size() / static_cast<std::size_t>(disk_width == 4 ? 4 : 2);
  return convert(units, disk_width, dest) == planned;
}

std::optional<std::uint64_t> place_parts(std::span<const disk_part> parts, std::uint64_t start, bool converting,
                                         int disk_width, std::span<std::byte> out, convert_fn convert) noexcept {
  constexpr std::uint64_t caller_unit = sizeof(wchar_t);
  std::uint64_t at = start;
  for (const disk_part& in : parts) {
    if (at > out.size() || in.disk_bytes > out.size() - at) {
      internal_error("a part of the disk form ends past its object");
    }
    if (in.disk_bytes == 0) {
      continue;
    }
    const auto dest = out.subspan(static_cast<std::size_t>(at), static_cast<std::size_t>(in.disk_bytes));
    if (converting) {
      const wide_units units{
          std::span<const std::byte>(reinterpret_cast<const std::byte*>(in.data),
                                     static_cast<std::size_t>(std::uint64_t{in.length} * caller_unit)),
          static_cast<int>(caller_unit)};
      if (!place_converted(dest, units, disk_width, convert)) {
        return std::nullopt;
      }
    } else {
      std::memcpy(dest.data(), in.data, dest.size());
    }
    at += in.disk_bytes;
  }
  return at;
}

std::optional<disk_plan> plan_disk_form(const memory_layout& layout, const unsigned char* object, int disk_width,
                                        std::uint64_t max_object_size) noexcept {
  if (disk_width != 2 && disk_width != 4) {
    return std::nullopt;
  }
  disk_plan plan;
  plan.disk_width = disk_width;
  plan.start = layout.start;
  const std::size_t part_count = layout.parts.size();  // at most max_parts (checked at compile time)

  // What is read of the caller's memory here (format-notes §18): the length
  // members first; then the pointer slot of each part whose length is not
  // 0 (an empty part's slot may lie past what the caller owns); then
  // converted wide text, counted. The pointers and the size are checked
  // before any part byte is read, except that converted wide text is
  // checked on a lower bound before it is read and on its exact size after
  // it is counted (a count that reads each part within its length member).
  // Each length and pointer is read once: the fill takes them from the plan.
  for (std::size_t j = 0; j < part_count; ++j) {
    plan.parts[j].length = read_length(object, layout.members[layout.length_rows[j]]);
  }
  for (std::size_t j = 0; j < part_count; ++j) {
    disk_part& in = plan.parts[j];
    if (in.length == 0) {
      continue;
    }
    const void* pointer = nullptr;
    std::memcpy(&pointer, object + pointer_offset(layout.parts[j]), sizeof pointer);
    if (pointer == nullptr) {
      return std::nullopt;
    }
    in.data = static_cast<const unsigned char*>(pointer);
  }

  constexpr std::uint64_t caller_unit = sizeof(wchar_t);
  plan.converting = layout.wide_text && caller_unit != static_cast<std::uint64_t>(disk_width);
  const bool converting = plan.converting;
  std::uint64_t least = plan.start;  // the smallest the object can be, in 64 bits
  for (std::size_t j = 0; j < part_count; ++j) {
    disk_part& in = plan.parts[j];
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
    return std::nullopt;
  }

  // Wide text whose width differs from the disk's: converted, and refused
  // when a unit cannot be (the C++ writer's rule, format-notes §14); the
  // length members count the disk's units.
  std::uint64_t size = plan.start;
  for (std::size_t j = 0; j < part_count; ++j) {
    disk_part& in = plan.parts[j];
    if (converting && in.length != 0) {
      const wide_units units{
          std::span<const std::byte>(reinterpret_cast<const std::byte*>(in.data),
                                     static_cast<std::size_t>(std::uint64_t{in.length} * caller_unit)),
          static_cast<int>(caller_unit)};
      const std::optional<std::uint64_t> count = count_valid(units, disk_width);
      if (!count) {
        return std::nullopt;
      }
      in.disk_length = *count;
      in.disk_bytes = *count * static_cast<std::uint64_t>(disk_width);
    }
    size += in.disk_bytes;
  }
  if (size > size_field_max || size > max_object_size) {
    return std::nullopt;
  }
  for (std::size_t j = 0; j < part_count; ++j) {
    if (plan.parts[j].disk_length > (layout.parts[j].length_width == 2 ? 0xFFFFu : size_field_max)) {
      return std::nullopt;  // a converted length too wide for its member
    }
  }
  plan.size = size;
  return plan;
}

bool fill_disk_form(const disk_plan& plan, const memory_layout& layout, const unsigned char* object,
                    std::span<std::byte> out, convert_fn convert) noexcept {
  if (out.size() != plan.size) {
    return false;
  }
  const std::size_t part_count = layout.parts.size();
  // `out` may hold bytes of an earlier object or container (it is the
  // writer's fallback buffer or the current container's payload): every
  // byte of this object is written below. The fixed part: zeroed, then
  // the members that are not pointers or lengths at their offsets (the same
  // in the structure and on disk), one copy for each run of adjacent ones
  // (runs_by_entry), each length member from the plan; every other byte of
  // it (pointer slots, gaps, tail padding) stays zero.
  std::memset(out.data(), 0, static_cast<std::size_t>(plan.start));
  const copy_runs& runs = runs_for(layout);
  for (std::size_t k = 0; k < runs.count; ++k) {
    const copy_run& run = runs.runs[k];
    std::memcpy(out.data() + run.offset, object + run.offset, run.bytes);
  }
  // The signature and the type number as the caller checked them (the
  // signature "LOBJ", the type this layout was found for), not a second
  // read of the caller's memory, which may have changed since.
  put_le(out, 0, object_signature, 4);
  put_le(out, 12, layout.number, 4);
  put_le(out, 8, plan.size, 4);  // the object size, planned
  if (layout.struct_length_30) {
    put_le(out, 32, 30, 2);
  }
  if (layout.static_size != 0) {
    put_le(out, 20, layout.static_size, 2);
  }
  for (std::size_t j = 0; j < part_count; ++j) {
    const variable_part_row& p = layout.parts[j];
    put_le(out, p.length_disk_offset, plan.parts[j].disk_length, p.length_width);
  }
  // The parts back to back over the rest of the object, every byte of it
  // (checked): a conversion that writes fewer units than were counted, the
  // caller's text having changed in between, refuses the object rather than
  // leave bytes it did not write.
  const std::optional<std::uint64_t> at = place_parts(std::span<const disk_part>(plan.parts.data(), part_count),
                                                      plan.start, plan.converting, plan.disk_width, out, convert);
  if (!at) {
    return false;
  }
  if (*at != plan.size) {
    internal_error("the parts of a disk form do not end at its size");
  }
  return true;
}

// ---------------------------------------------------------------------------
// Reading (format-notes §18)

namespace {

// The platform's wide character, the unit of type 118's text in memory.
constexpr std::uint64_t wchar_unit = sizeof(wchar_t);
static_assert(wchar_unit == 2 || wchar_unit == 4);

constexpr std::uint64_t pointer_bytes = sizeof(void*);

// The size field of a read fits its 32 bits for every object the C
// interface's reader takes (its default object cap): the largest is a type
// 118 whose 2-byte text becomes 4-byte wchar_t, 88 + 2 x (cap - 60). A
// larger cap needs a rule for larger sizes first.
static_assert(std::uint64_t{88} + 2 * (std::uint64_t{reader_options{}.max_object_size} - 60) <=
                  std::numeric_limits<std::uint32_t>::max(),
              "the read's size field could pass 32 bits under the default object cap");

// The shared empty-part sentinel: aligned to 8, at least alignof(wchar_t).
alignas(8) constexpr unsigned char sentinel_bytes[8] = {};
static_assert(alignof(wchar_t) <= 8);

std::uint64_t memory_size(const memory_layout& m) noexcept { return pointer64 ? m.mem64_size : m.mem32_size; }

std::uint64_t member_offset(const member_row& r) noexcept { return pointer64 ? r.mem64_offset : r.mem32_offset; }

// The extent [offset, offset + bytes) of `object`; it lies inside it (the
// object check bounded it).
std::span<const std::byte> extent_of(std::span<const std::byte> object, std::uint64_t offset,
                                     std::uint64_t bytes) noexcept {
  if (!le_range_fits(object.size(), offset, bytes)) {
    internal_error("a part outside the object passed the object check");
  }
  return object.subspan(static_cast<std::size_t>(offset), static_cast<std::size_t>(bytes));
}

std::uint64_t align8(std::uint64_t n) noexcept { return (n + 7) & ~std::uint64_t{7}; }

}  // namespace

bool holds_fixed_part(const memory_layout& layout, std::uint64_t object_size) noexcept {
  return object_size >= layout.start;
}

std::optional<checked_object> check_object(const memory_layout& layout, std::span<const std::byte> object) noexcept {
  const std::uint64_t osz = object.size();
  // (i) The fixed part, which holds every length member.
  if (!holds_fixed_part(layout, osz)) {
    return std::nullopt;
  }
  checked_object c;
  c.object_size = osz;
  // The lengths, summed in 64 bits: three 32-bit members cannot wrap it.
  std::uint64_t sum = 0;
  for (std::size_t j = 0; j < layout.parts.size(); ++j) {
    const member_row& r = layout.members[layout.length_rows[j]];
    const std::optional<std::uint32_t> v =
        r.size == 2 ? std::optional<std::uint32_t>(load_le<std::uint16_t>(object, r.disk_offset))
                    : load_le<std::uint32_t>(object, r.disk_offset);
    if (!v) {
      internal_error("a length member inside the fixed part could not be read");
    }
    c.parts[j].units = *v;
    sum += *v;
  }
  std::uint64_t unit_bytes = 1;
  if (layout.wide_text) {
    // (iii) The text's width is read from the size: the bytes after the
    // fixed part are exactly 2 or 4 times the units (2 for none). An exact
    // fit at that width is also the bound of (ii).
    const std::uint64_t room = osz - layout.start;  // osz >= start: (i)
    if (room == 2 * sum) {
      c.width = 2;
    } else if (room == 4 * sum) {
      c.width = 4;
    } else {
      return std::nullopt;
    }
    unit_bytes = static_cast<std::uint64_t>(c.width);
  } else if (layout.start + sum > osz) {
    return std::nullopt;  // (ii) a part runs past the object
  }
  std::uint64_t at = layout.start;
  for (std::size_t j = 0; j < layout.parts.size(); ++j) {
    c.parts[j].offset = at;
    c.parts[j].bytes = c.parts[j].units * unit_bytes;
    at += c.parts[j].bytes;
  }
  if (at > osz) {
    internal_error("the parts end past the object after the object check");
  }
  return c;
}

memory_plan plan_memory_form(const memory_layout& layout, const checked_object& checked,
                             std::span<const std::byte> object, std::size_t size) noexcept {
  if (object.size() != checked.object_size) {
    internal_error("an object read other than the one checked");
  }
  memory_plan p;
  const bool converting = layout.wide_text && static_cast<std::uint64_t>(checked.width) != wchar_unit;
  std::uint64_t variable_bytes = 0;
  for (std::size_t j = 0; j < layout.parts.size(); ++j) {
    const part_extent& e = checked.parts[j];
    if (converting) {
      // Every part is counted, whether its slot fits or not: the counts are
      // the lengths returned and enter the size field.
      p.units[j] = count_converted(wide_units{extent_of(object, e.offset, e.bytes), checked.width},
                                   static_cast<int>(wchar_unit));
    } else {
      p.units[j] = e.units;
    }
    if (p.units[j] > std::numeric_limits<std::uint32_t>::max()) {
      internal_error("a converted length passed 32 bits");
    }
    p.mem_bytes[j] = layout.wide_text ? p.units[j] * wchar_unit : e.bytes;
    variable_bytes += p.mem_bytes[j];
    p.slot_fits[j] = slot_within(layout, j, size);
  }
  std::uint64_t end = 0;
  bool first = true;
  for (std::size_t j = 0; j < layout.parts.size(); ++j) {
    if (!p.slot_fits[j] || p.mem_bytes[j] == 0) {
      continue;
    }
    p.in_block[j] = true;
    p.block_offset[j] = first ? 0 : align8(end);
    end = p.block_offset[j] + p.mem_bytes[j];
    first = false;
  }
  p.block_size = end;
  const std::uint64_t field =
      layout.size_field_is_disk_size ? checked.object_size : memory_size(layout) + variable_bytes;
  if (field > std::numeric_limits<std::uint32_t>::max()) {
    internal_error("a read's size field passed 32 bits");
  }
  p.size_field = static_cast<std::uint32_t>(field);
  return p;
}

void fill_block(const memory_layout& layout, const checked_object& checked, const memory_plan& plan,
                std::span<const std::byte> object, std::span<std::byte> block) noexcept {
  if (block.size() != plan.block_size) {
    internal_error("a block of another size than planned");
  }
  const bool converting = layout.wide_text && static_cast<std::uint64_t>(checked.width) != wchar_unit;
  // The block comes uninitialised: every byte before `filled` is written (a
  // part's, or a zeroed alignment gap before a part), and the last part
  // must end the block, so no byte of it reaches the caller unwritten.
  std::uint64_t filled = 0;
  for (std::size_t j = 0; j < layout.parts.size(); ++j) {
    if (!plan.in_block[j]) {
      continue;
    }
    const part_extent& e = checked.parts[j];
    const std::span<const std::byte> from = extent_of(object, e.offset, e.bytes);
    if (plan.block_offset[j] < filled) {
      internal_error("a part starts before the previous part's end");
    }
    if (!le_range_fits(block.size(), plan.block_offset[j], plan.mem_bytes[j])) {
      internal_error("a part outside its block");
    }
    // filled <= block_offset[j] <= block.size() (both checked): the gap
    // lies in the block.
    std::memset(block.data() + filled, 0, static_cast<std::size_t>(plan.block_offset[j] - filled));
    filled = plan.block_offset[j] + plan.mem_bytes[j];  // <= block.size() (checked)
    const std::span<std::byte> to = block.subspan(static_cast<std::size_t>(plan.block_offset[j]),
                                                  static_cast<std::size_t>(plan.mem_bytes[j]));
    if (converting) {
      if (convert_into(wide_units{from, checked.width}, static_cast<int>(wchar_unit), to) != plan.units[j]) {
        internal_error("wide text converted to another count than it was counted");
      }
    } else {
      if (from.size() != to.size()) {
        internal_error("a part copied to another size");
      }
      std::memcpy(to.data(), from.data(), to.size());
    }
  }
  if (filled != block.size()) {
    internal_error("a block byte left unwritten");
  }
}

void write_memory_form(const memory_layout& layout, const memory_plan& plan, std::span<const std::byte> object,
                       const std::byte* block, unsigned char* out, std::size_t size) noexcept {
  // The structure is built whole first, then copied up to `size`.
  std::array<unsigned char, max_memory_size> image{};
  const std::uint64_t struct_size = memory_size(layout);  // <= max_memory_size (compile time)
  // The members that are neither pointers nor lengths, at the same offsets
  // in the structure and on disk, one copy for each run of adjacent ones
  // (runs_by_entry): inside the fixed part, which the object holds
  // (checked), and so inside the structure (compile time).
  if (object.size() < layout.start) {
    internal_error("an object without its fixed part passed the object check");
  }
  const copy_runs& runs = runs_for(layout);
  for (std::size_t k = 0; k < runs.count; ++k) {
    const copy_run& run = runs.runs[k];
    std::memcpy(image.data() + run.offset, object.data() + run.offset, run.bytes);
  }
  // The length members as counted, the size field as computed.
  for (std::size_t j = 0; j < layout.parts.size(); ++j) {
    const member_row& r = layout.members[layout.length_rows[j]];
    if (r.size == 2) {
      const auto v = static_cast<std::uint16_t>(plan.units[j]);  // a 2-byte member's own value
      std::memcpy(image.data() + member_offset(r), &v, sizeof v);
    } else {
      const auto v = static_cast<std::uint32_t>(plan.units[j]);  // <= 2^32 - 1 (planned)
      std::memcpy(image.data() + member_offset(r), &v, sizeof v);
    }
  }
  std::memcpy(image.data() + 8, &plan.size_field, sizeof plan.size_field);
  // The pointer slots that lie wholly within `size`; the others stay zero.
  for (std::size_t j = 0; j < layout.parts.size(); ++j) {
    if (!plan.slot_fits[j]) {
      continue;
    }
    const void* part = nullptr;
    if (plan.in_block[j]) {
      if (block == nullptr) {
        internal_error("a part planned in a block that was not made");
      }
      part = block + plan.block_offset[j];
    } else if (plan.mem_bytes[j] == 0) {
      part = layout.empty_part_null ? nullptr : empty_part_sentinel();
    } else {
      internal_error("a non-empty part whose slot fits is not in the block");
    }
    std::memcpy(image.data() + pointer_offset(layout.parts[j]), &part, sizeof part);
  }
  const std::size_t copied = std::min<std::size_t>(size, static_cast<std::size_t>(struct_size));
  std::memcpy(out, image.data(), copied);
  std::memset(out + copied, 0, size - copied);  // copied <= size
}

const void* empty_part_sentinel() noexcept { return sentinel_bytes; }

std::uint32_t slot_offset(const memory_layout& layout, std::size_t part) noexcept {
  return pointer_offset(layout.parts[part]);
}

bool slot_within(const memory_layout& layout, std::size_t part, std::uint64_t size) noexcept {
  return std::uint64_t{slot_offset(layout, part)} + pointer_bytes <= size;
}

}  // namespace blfx::detail::cabi
