// Inner padding of objects in the object stream (internal).
//
// After an object of size osz in the stream, a writer adds osz mod 4 zero
// bytes for some object types and none for every other type, known or not.
// Which types are padded is keyed on the type number alone and is an
// observed fact (docs/format-notes.md §7): the type table's padded column.
#ifndef BLFX_SRC_FORMAT_INNER_PADDING_HPP
#define BLFX_SRC_FORMAT_INNER_PADDING_HPP

#include "../types/type_facts.hpp"

#include <cstdint>

namespace blfx::detail {

// True for the padded types: 6, 7, 8, 9, 32, 33, 65, 69, 71, 72, 76 to 81,
// 83, 84, 85, 90, 92, 93, 96, 97 and 102.
[[nodiscard]] constexpr bool is_padded_type(std::uint32_t type) noexcept {
  return (type_facts_of(type) & type_fact_padded) != 0;
}

// The number of pad bytes after an object of this type and size: osz mod 4
// for a padded type, else 0.
[[nodiscard]] constexpr std::uint32_t inner_pad(std::uint32_t type, std::uint32_t object_size) noexcept {
  return is_padded_type(type) ? object_size % 4 : 0;
}

}  // namespace blfx::detail

#endif
