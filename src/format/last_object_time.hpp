// The file header's last object time at 0x38 (internal): the measurement
// start time plus the timestamp of the last object written, computed as
// docs/format-notes.md §3 records.
#ifndef BLFX_SRC_FORMAT_LAST_OBJECT_TIME_HPP
#define BLFX_SRC_FORMAT_LAST_OBJECT_TIME_HPP

#include <blfx/system_time.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace blfx::detail {

// What 0x38 takes from the last object written: its size and, for an object
// of at least 32 bytes, its header's flags and raw timestamp.
struct last_object {
  std::uint64_t object_size = 0;
  std::uint32_t flags = 0;
  std::uint64_t timestamp = 0;
};

// Empty when no object was written.
using last_object_input = std::optional<last_object>;

// The last_object for an object's bytes. Precondition: the span size equals
// the object's size field (the caller passes exactly the object, checked
// against that field); the size is taken from the span, never from the field.
// The flags at +16 and the timestamp at +24 are read only when the object
// holds at least 32 bytes; a shorter object carries no timestamp. The header
// version is not looked at.
[[nodiscard]] last_object last_object_from_bytes(std::span<const std::byte> object) noexcept;

// The 16-byte value for 0x38 (docs/format-notes.md §3). All zero when no
// start time is set, when the start fails the start check, or when the sum
// reaches 2^63 units of 100 ns; otherwise the date the sum names, whole
// milliseconds, with the day of week recomputed. With no object written the
// offset is 0.
[[nodiscard]] system_time last_object_time(const std::optional<system_time>& start,
                                           const last_object_input& last) noexcept;

}  // namespace blfx::detail

#endif
