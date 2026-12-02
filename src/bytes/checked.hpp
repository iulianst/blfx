// Checked 64-bit size arithmetic (internal).
//
// Every size, offset and count blfx derives from a file is combined with these
// helpers, in std::uint64_t (std::size_t is 32-bit on the experimental 32-bit
// Windows target): a sum or product that does not fit, or a difference below
// zero, is empty instead of wrapping.
#ifndef BLFX_SRC_BYTES_CHECKED_HPP
#define BLFX_SRC_BYTES_CHECKED_HPP

#include <cstdint>
#include <optional>

namespace blfx::detail {

inline constexpr std::uint64_t u64_limit = ~std::uint64_t{0};  // 2^64 - 1

// a + b, or empty when the sum exceeds 2^64 - 1.
[[nodiscard]] constexpr std::optional<std::uint64_t> checked_add(std::uint64_t a, std::uint64_t b) noexcept {
  if (b > u64_limit - a) {
    return std::nullopt;
  }
  return a + b;
}

// a * b, or empty when the product exceeds 2^64 - 1.
[[nodiscard]] constexpr std::optional<std::uint64_t> checked_mul(std::uint64_t a, std::uint64_t b) noexcept {
  if (a != 0 && b > u64_limit / a) {
    return std::nullopt;
  }
  return a * b;
}

// a - b, or empty when b > a.
[[nodiscard]] constexpr std::optional<std::uint64_t> checked_sub(std::uint64_t a, std::uint64_t b) noexcept {
  if (b > a) {
    return std::nullopt;
  }
  return a - b;
}

}  // namespace blfx::detail

#endif
