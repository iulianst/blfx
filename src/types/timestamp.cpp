// Object timestamps in nanoseconds (docs/format-notes.md §9).
#include "timestamp.hpp"

#include "../bytes/checked.hpp"

#include <blfx/object_header.hpp>

namespace blfx::detail {

namespace {
constexpr std::uint32_t ten_microsecond_unit = 1;  // flags bit 0 (CAN_and_General §3.1.4)
constexpr std::uint64_t ns_per_10us = 10000;
constexpr std::uint32_t header_v1_size = 32;
}  // namespace

std::optional<std::uint64_t> timestamp_to_ns(std::uint32_t flags, std::uint64_t raw) noexcept {
  if ((flags & ten_microsecond_unit) != 0) {
    return checked_mul(raw, ns_per_10us);
  }
  return raw;
}

}  // namespace blfx::detail

namespace blfx {

std::optional<std::uint64_t> object_header::timestamp_ns() const noexcept {
  // The reference library's rule (format-notes §9): an object of 32 bytes or
  // more holds its flags (+16) and its timestamp (+24) whatever its header
  // version, and those are decoded for versions 1, 2 and 3; a shorter
  // object, or another version, has no timestamp.
  if (object_size < detail::header_v1_size) {
    return std::nullopt;
  }
  if (header_version != 1 && header_version != 2 && header_version != 3) {
    return std::nullopt;
  }
  return detail::timestamp_to_ns(flags, timestamp);
}

}  // namespace blfx
