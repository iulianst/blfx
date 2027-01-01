// What every object read or written asks of its type number, in one byte a
// number (internal): the header version its objects carry and whether the
// inner pad follows them, both the type table's columns (type_rows.inc),
// taken from it at compile time. Inline, so that asking costs no call and no
// second table.
#ifndef BLFX_SRC_TYPES_TYPE_FACTS_HPP
#define BLFX_SRC_TYPES_TYPE_FACTS_HPP

#include "type_rows.inc"
#include "type_table.hpp"

#include <blfx/object.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace blfx::detail {

inline constexpr std::size_t type_facts_size = 256;
inline constexpr std::uint8_t type_fact_version = 3;  // the bits of the header version: 1, 2 or 3, 0 when unknown
inline constexpr std::uint8_t type_fact_padded = 4;   // the inner pad follows the type's objects

[[nodiscard]] constexpr std::array<std::uint8_t, type_facts_size> make_type_facts() {
  std::array<std::uint8_t, type_facts_size> facts{};
  for (const type_row& row : type_rows_data::rows) {
    if (row.number < type_facts_size) {
      facts[row.number] =
          static_cast<std::uint8_t>((row.header_version & type_fact_version) | (row.padded ? type_fact_padded : 0));
    }
  }
  return facts;
}
inline constexpr std::array<std::uint8_t, type_facts_size> type_facts = make_type_facts();

[[nodiscard]] constexpr bool type_facts_match_rows() {
  for (const type_row& row : type_rows_data::rows) {
    if (row.number >= type_facts_size || (type_facts[row.number] & type_fact_version) != row.header_version ||
        ((type_facts[row.number] & type_fact_padded) != 0) != row.padded) {
      return false;
    }
  }
  return true;
}
static_assert(type_facts_match_rows(), "every row's number, header version and padding must fit its byte");

// The byte of a type number read from a file, compared with the table's size
// before it indexes anything; 0 (no known header, no pad) for a number
// without a row.
[[nodiscard]] constexpr std::uint8_t type_facts_of(std::uint32_t number) noexcept {
  return number < type_facts_size ? type_facts[number] : std::uint8_t{0};
}

// header_mismatch when type `number` has a row naming its objects' header
// (version 1, 2 or 3) and `header_version`, an object's own field, differs
// from it; none otherwise (no row, or a type whose header is not known)
// (docs/format-notes.md §9).
[[nodiscard]] constexpr object_flags header_version_flags(std::uint32_t number,
                                                          std::uint16_t header_version) noexcept {
  const std::uint8_t known = type_facts_of(number) & type_fact_version;
  return known == 0 || known == header_version ? object_flags::none : object_flags::header_mismatch;
}

// The anomalies of an object view the reader makes: the flags the object
// stream set when it framed the object (its container's length mismatch, a
// padding anomaly after it) and its header version's for its type.
[[nodiscard]] constexpr object_flags framed_anomalies(object_flags stream_flags, std::uint32_t type,
                                                      std::uint16_t header_version) noexcept {
  return stream_flags | header_version_flags(type, header_version);
}

}  // namespace blfx::detail

#endif
