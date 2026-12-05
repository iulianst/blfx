// The object type table (docs/format-notes.md §7, §9, §10, §11).
//
// Header: version 1 and 32 bytes, except the MOST objects that carry
// version 2 (40 bytes) and type 128 with version 3 (CAN_and_General §3.1.4
// to §3.1.6). Disk fixed size: a fixed-size object's whole size, which is
// its 64-bit structure with tail padding; for a variable-length object the
// offset where the variable parts start, which is the 32-bit structure, or
// that structure up to its first pointer member (format-notes §11). The
// structure sizes are those of the C interface (format-notes §17). Evidence
// classes: W, R, L, C (format-notes §1, §10).
#include "type_table.hpp"

#include "type_rows.inc"

#include <blfx/object_type.hpp>

#include <algorithm>

namespace blfx::detail {

namespace {

using type_rows_data::rows;

}  // namespace

std::span<const type_row> type_rows() noexcept { return rows; }

const type_row* find_type(std::uint32_t number) noexcept {
  const auto it = std::lower_bound(rows.begin(), rows.end(), number,
                                   [](const type_row& r, std::uint32_t n) { return r.number < n; });
  return it != rows.end() && it->number == number ? &*it : nullptr;
}

object_flags header_version_flags(std::uint32_t number, std::uint16_t header_version) noexcept {
  const type_row* row = find_type(number);
  if (row == nullptr || row->header_version == 0 || row->header_version == header_version) {
    return object_flags::none;
  }
  return object_flags::header_mismatch;
}

}  // namespace blfx::detail

namespace blfx {

std::string_view name(object_type type) noexcept {
  const detail::type_row* row = detail::find_type(static_cast<std::uint32_t>(type));
  return row != nullptr ? row->pdf_name : std::string_view{};
}

}  // namespace blfx
