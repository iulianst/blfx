// Inner padding by type number (docs/format-notes.md §7): the type table's
// padded column.
#include "inner_padding.hpp"

#include "../types/type_table.hpp"

namespace blfx::detail {

bool is_padded_type(std::uint32_t type) noexcept {
  const type_row* row = find_type(type);
  return row != nullptr && row->padded;
}

std::uint32_t inner_pad(std::uint32_t type, std::uint32_t object_size) noexcept {
  return is_padded_type(type) ? object_size % 4 : 0;
}

}  // namespace blfx::detail
