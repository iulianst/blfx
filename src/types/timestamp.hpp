// Object timestamps in nanoseconds (internal; docs/format-notes.md §9).
#ifndef BLFX_SRC_TYPES_TIMESTAMP_HPP
#define BLFX_SRC_TYPES_TIMESTAMP_HPP

#include <cstdint>
#include <optional>

namespace blfx::detail {

// A raw timestamp in nanoseconds by the reference library's rule: bit 0 of
// the flags set, the raw value counts 10-microsecond units (x 10000);
// otherwise, whatever the other bits, it is nanoseconds already. Empty when
// the product does not fit 64 bits: it never wraps. (The seek key, which
// does wrap, is a separate function.)
[[nodiscard]] std::optional<std::uint64_t> timestamp_to_ns(std::uint32_t flags, std::uint64_t raw) noexcept;

}  // namespace blfx::detail

#endif
