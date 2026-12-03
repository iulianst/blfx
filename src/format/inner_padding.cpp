// Inner padding by type number (docs/format-notes.md §7).
#include "inner_padding.hpp"

#include <algorithm>
#include <array>

namespace blfx::detail {

namespace {

// Sorted. 82 is not padded; 90 is the only padded type outside the
// published documents; 115 and 118 to 123 are not padded.
constexpr std::array<std::uint32_t, 25> padded_types{6,  7,  8,  9,  32, 33, 65, 69, 71, 72, 76, 77, 78,
                                                      79, 80, 81, 83, 84, 85, 90, 92, 93, 96, 97, 102};
static_assert(std::is_sorted(padded_types.begin(), padded_types.end()));

}  // namespace

bool is_padded_type(std::uint32_t type) noexcept {
  return std::binary_search(padded_types.begin(), padded_types.end(), type);
}

std::uint32_t inner_pad(std::uint32_t type, std::uint32_t object_size) noexcept {
  return is_padded_type(type) ? object_size % 4 : 0;
}

}  // namespace blfx::detail
