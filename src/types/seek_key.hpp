// The seek key: the time an object is compared with when seeking
// (internal; docs/format-notes.md §16).
//
// Its own function, never derived from object_header::timestamp_ns(): the
// two differ on purpose. timestamp_ns() is empty when the 10-microsecond
// product does not fit 64 bits and for header versions other than 1, 2 and
// 3; the seek key wraps the product modulo 2^64 and ignores the header
// version, as the reference library's seek was observed to do.
#ifndef BLFX_SRC_TYPES_SEEK_KEY_HPP
#define BLFX_SRC_TYPES_SEEK_KEY_HPP

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace blfx::detail {

// The smallest object that has a seek key: the common header's flags (+16)
// and timestamp (+24) lie within its first 32 bytes.
inline constexpr std::uint32_t seek_key_min_size = 32;

// The key of flags and a raw timestamp: bit 0 of the flags set, the raw
// value counts 10-microsecond units and is multiplied by 10000 modulo 2^64
// (a product above 2^64 - 1 wraps; it is never saturated); any other flags
// value, whatever its other bits, gives the raw value as nanoseconds
// (docs/format-notes.md §16). The wrap is deliberate and this is blfx's only
// wrapping product of a timestamp: its result is compared with a target and
// reported, and never sizes, offsets or indexes anything.
[[nodiscard]] constexpr std::uint64_t seek_key(std::uint32_t flags, std::uint64_t raw) noexcept {
  constexpr std::uint32_t ten_microsecond_unit = 1;  // flags bit 0 (CAN_and_General §3.1.4)
  constexpr std::uint64_t ns_per_10us = 10000;
  return (flags & ten_microsecond_unit) != 0 ? raw * ns_per_10us : raw;
}

// The seek key of an object of `object_size` bytes whose first bytes are
// `first` (at least min(object_size, 32) of them): the flags at +16 and the
// raw timestamp at +24, whatever the header version. Empty for an object of
// fewer than 32 bytes, which has no key and is never a seek target (blfx's
// rule, docs/format-notes.md §16), and when `first` holds fewer than 32
// bytes. Nothing at or past object_size is read.
[[nodiscard]] std::optional<std::uint64_t> object_seek_key(std::span<const std::byte> first,
                                                           std::uint32_t object_size) noexcept;

// The raw timestamp at +24 of such an object (empty as above).
[[nodiscard]] std::optional<std::uint64_t> object_raw_timestamp(std::span<const std::byte> first,
                                                                std::uint32_t object_size) noexcept;

}  // namespace blfx::detail

#endif
