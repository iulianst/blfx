// The object type table (docs/format-notes.md §7, §9, §10, §11).
//
// Header: version 1 and 32 bytes, except the MOST objects that carry
// version 2 (40 bytes) and types 128, 139 and 140 with version 3
// (CAN_and_General §3.1.4 to §3.1.6). Disk fixed size: a fixed-size object's whole size, which is
// its 64-bit structure with tail padding; for a variable-length object the
// offset where the variable parts start, which is the 32-bit structure, or
// that structure up to its first pointer member (format-notes §11). The
// structure sizes are those of the C interface (format-notes §17). Evidence
// classes: W, R, L, C (format-notes §1, §10).
#include "type_table.hpp"

#include "type_rows.inc"

#include <blfx/object_type.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace blfx::detail {

namespace {

using type_rows_data::rows;

// A dense index built at compile time from the rows: the entry for a type
// number holds its row's position + 1, or 0 when the number has no row.
// Numbers are unique (type_rows.inc's sorted_and_unique), so each entry is
// written at most once.
constexpr std::size_t index_size = 256;

constexpr std::array<std::uint8_t, index_size> make_index() {
  std::array<std::uint8_t, index_size> index{};
  for (std::size_t i = 0; i < rows.size(); ++i) {
    if (rows[i].number < index_size) {
      index[rows[i].number] = static_cast<std::uint8_t>(i + 1);
    }
  }
  return index;
}

constexpr std::array<std::uint8_t, index_size> row_index = make_index();

constexpr bool every_row_indexed() {
  for (std::size_t i = 0; i < rows.size(); ++i) {
    if (rows[i].number >= index_size || row_index[rows[i].number] != i + 1) {
      return false;
    }
  }
  return true;
}

static_assert(rows.size() < 255, "a row's position + 1 must fit in the index's byte");
static_assert(rows[rows.size() - 1].number < index_size,
              "a type number at or above the index size needs a wider index");
static_assert(every_row_indexed(), "every row must be reachable through the index");

}  // namespace

std::span<const type_row> type_rows() noexcept { return rows; }

const type_row* find_type(std::uint32_t number) noexcept {
  // A type number read from a file: compared with the index size before it
  // indexes anything.
  if (number >= index_size) {
    return nullptr;
  }
  const std::uint8_t position = row_index[number];
  return position == 0 ? nullptr : &rows[position - 1];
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
