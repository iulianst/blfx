// The file header's last object time at 0x38 (internal): the measurement
// start time plus the timestamp of the last object written, computed as
// docs/format-notes.md §3 records.
#ifndef BLFX_SRC_FORMAT_LAST_OBJECT_TIME_HPP
#define BLFX_SRC_FORMAT_LAST_OBJECT_TIME_HPP

#include <blfx/endian.hpp>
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

// The smallest object that holds a timestamp: base header (16), flags (+16),
// client index (+20), object version (+22), timestamp (+24, 8 bytes).
inline constexpr std::uint64_t timed_object_min_size = 32;

// The last_object for an object's bytes. Precondition: the span size equals
// the object's size field (the caller passes exactly the object, checked
// against that field); the size is taken from the span, never from the field.
// The flags at +16 and the timestamp at +24 are read only when the object
// holds at least 32 bytes; a shorter object carries no timestamp. The header
// version is not looked at.
// Inline: every object written calls it.
[[nodiscard]] inline last_object last_object_from_bytes(std::span<const std::byte> object) noexcept {
  last_object out;
  out.object_size = object.size();
  if (out.object_size < timed_object_min_size) {
    return out;  // nothing past the object's own bytes is read
  }
  // Both lie inside the 32 bytes.
  out.flags = load_le<std::uint32_t>(object, 16).value_or(0);
  out.timestamp = load_le<std::uint64_t>(object, 24).value_or(0);
  return out;
}

// The header's two last-object fields: 0x38 and 0x5C.
struct last_object_stamp {
  system_time time{};          // 0x38
  std::uint32_t time_ns = 0;   // 0x5C: the nanoseconds below time's millisecond
};

// 0x38 and 0x5C (docs/format-notes.md §3), from one computation so that
// their zero cases cannot drift apart. `start_ns` is the start's nanoseconds
// (header 0x58), any 32-bit value; it joins the last object's offset in
// nanoseconds before the division to 100-ns units, as the reference library
// 5.9.2 does. Both fields are zero when no start time is set, when the start
// fails the start check, or when the sum reaches 2^63 units of 100 ns;
// otherwise 0x38 is the date the sum names, whole milliseconds, with the day
// of week recomputed, and 0x5C the start's nanoseconds plus the offset in
// nanoseconds, modulo 10^6. With no object written, or a last object that
// carries no offset (under 32 bytes, or neither unit bit set in its flags),
// 0x38 is the start alone (the start's nanoseconds not added) and 0x5C is 0.
[[nodiscard]] last_object_stamp last_object_stamp_of(const std::optional<system_time>& start,
                                                     std::uint32_t start_ns,
                                                     const last_object_input& last) noexcept;

// 0x38 alone, for a start without nanoseconds: last_object_stamp_of(start,
// 0, last).time.
[[nodiscard]] system_time last_object_time(const std::optional<system_time>& start,
                                           const last_object_input& last) noexcept;

}  // namespace blfx::detail

#endif
