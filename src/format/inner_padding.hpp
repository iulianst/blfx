// Inner padding of objects in the object stream (internal).
//
// After an object of size osz in the stream, a writer adds osz mod 4 zero
// bytes for some object types and none for every other type, known or not.
// Which types are padded is keyed on the type number alone and is an
// observed fact (docs/format-notes.md §7).
#ifndef BLFX_SRC_FORMAT_INNER_PADDING_HPP
#define BLFX_SRC_FORMAT_INNER_PADDING_HPP

#include <cstdint>

namespace blfx::detail {

// True for the padded types: 6, 7, 8, 9, 32, 33, 65, 69, 71, 72, 76 to 81,
// 83, 84, 85, 90, 92, 93, 96, 97 and 102.
[[nodiscard]] bool is_padded_type(std::uint32_t type) noexcept;

// The number of pad bytes after an object of this type and size: osz mod 4
// for a padded type, else 0.
[[nodiscard]] std::uint32_t inner_pad(std::uint32_t type, std::uint32_t object_size) noexcept;

}  // namespace blfx::detail

#endif
