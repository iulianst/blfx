// The file header's last object time (docs/format-notes.md §3).
//
// Every quantity is a std::uint64_t count of 100-ns units since 1601-01-01
// 00:00:00.000 in the proleptic Gregorian calendar. The offset and the sum
// wrap modulo 2^64 on purpose, as the observed files do; they feed only this
// 16-byte field and never size, offset or index anything.
#include "last_object_time.hpp"

#include <blfx/endian.hpp>

#include <chrono>
#include <cstdlib>

namespace blfx::detail {

namespace {

// Every offset used with this lies inside an object whose size the caller
// has checked to be at least 32 bytes, so a failed load is a bug in this
// file.
template <class T>
T load_field(std::span<const std::byte> bytes, std::uint64_t offset) noexcept {
  const auto v = load_le<T>(bytes, offset);
  if (!v) {
    std::abort();
  }
  return *v;
}

namespace chr = std::chrono;

constexpr std::uint64_t units_per_ms = 10'000;                    // 100-ns units
constexpr std::uint64_t units_per_second = 10'000'000;
constexpr std::uint64_t units_per_day = 864'000'000'000;
constexpr std::uint64_t ms_per_day = 86'400'000;
constexpr std::uint64_t two_63 = std::uint64_t{1} << 63;

constexpr std::uint32_t flag_ten_microseconds = 1u;  // (CAN_and_General §3.1.4)
constexpr std::uint32_t flag_nanoseconds = 2u;       // (CAN_and_General §3.1.4)

// The smallest object that holds a timestamp: base header (16), flags (+16),
// client index (+20), object version (+22), timestamp (+24, 8 bytes).
constexpr std::uint64_t timed_object_min_size = 32;
constexpr std::uint64_t off_flags = 16;
constexpr std::uint64_t off_timestamp = 24;

constexpr chr::sys_days epoch_1601 = chr::sys_days{chr::year{1601} / chr::January / 1};
// 1601-01-01 is 369 years, 89 of them leap years, before 1970-01-01:
// 369 * 365 + 89 = 134774 days (docs/format-notes.md §3).
static_assert((chr::sys_days{chr::year{1970} / chr::January / 1} - epoch_1601).count() == 134774);

// The start check (docs/format-notes.md §3): year 1601 to 30827 and every
// field in range for its calendar; the day of week is ignored. Each field is
// range-checked before it reaches std::chrono, whose day and month hold
// values above 255 unspecified.
bool start_passes(const system_time& s) noexcept {
  if (s.year < 1601 || s.year > 30827 || s.month < 1 || s.month > 12 || s.day < 1 || s.day > 31 ||
      s.hour > 23 || s.minute > 59 || s.second > 59 || s.millisecond > 999) {
    return false;
  }
  const chr::year_month_day ymd{chr::year{static_cast<int>(s.year)}, chr::month{s.month},
                                chr::day{s.day}};
  return ymd.ok();  // the day lies within its month (leap years included)
}

// S: a passing start as 100-ns units since the epoch. Below 2^63, since the
// latest passing start (30827-12-31 23:59:59.999) is.
std::uint64_t start_units(const system_time& s) noexcept {
  const chr::year_month_day ymd{chr::year{static_cast<int>(s.year)}, chr::month{s.month},
                                chr::day{s.day}};
  const auto days = static_cast<std::uint64_t>((chr::sys_days{ymd} - epoch_1601).count());
  const std::uint64_t seconds = std::uint64_t{s.hour} * 3600 + std::uint64_t{s.minute} * 60 + s.second;
  return days * units_per_day + seconds * units_per_second + std::uint64_t{s.millisecond} * units_per_ms;
}

// The offset the last object adds, by the flags' bits: bit 0 gives
// raw x 10 us = raw x 100 units (modulo 2^64), else bit 1 gives raw ns =
// raw / 100 units (rounded down), else nothing. An object under 32 bytes
// carries no timestamp and adds nothing.
std::uint64_t offset_units(const last_object_input& last) noexcept {
  if (!last || last->object_size < timed_object_min_size) {
    return 0;
  }
  if ((last->flags & flag_ten_microseconds) != 0) {
    return last->timestamp * 100u;  // modulo 2^64 by design
  }
  if ((last->flags & flag_nanoseconds) != 0) {
    return last->timestamp / 100u;
  }
  return 0;
}

// The calendar date of t (t < 2^63), truncated to whole milliseconds.
system_time to_system_time(std::uint64_t t) noexcept {
  const std::uint64_t total_ms = t / units_per_ms;
  const std::uint64_t day_count = total_ms / ms_per_day;  // below 2^63 / units_per_day
  std::uint64_t ms_of_day = total_ms % ms_per_day;
  const chr::sys_days date = epoch_1601 + chr::days{static_cast<chr::days::rep>(day_count)};
  const chr::year_month_day ymd{date};
  const chr::weekday wd{date};

  system_time out{};
  out.year = static_cast<std::uint16_t>(static_cast<int>(ymd.year()));  // at most 30828
  out.month = static_cast<std::uint16_t>(static_cast<unsigned>(ymd.month()));
  out.day_of_week = static_cast<std::uint16_t>(wd.c_encoding());  // 0 = Sunday
  out.day = static_cast<std::uint16_t>(static_cast<unsigned>(ymd.day()));
  out.hour = static_cast<std::uint16_t>(ms_of_day / 3'600'000);
  ms_of_day %= 3'600'000;
  out.minute = static_cast<std::uint16_t>(ms_of_day / 60'000);
  ms_of_day %= 60'000;
  out.second = static_cast<std::uint16_t>(ms_of_day / 1'000);
  out.millisecond = static_cast<std::uint16_t>(ms_of_day % 1'000);
  return out;
}

}  // namespace

last_object last_object_from_bytes(std::span<const std::byte> object) noexcept {
  last_object out;
  out.object_size = object.size();
  if (out.object_size < timed_object_min_size) {
    return out;  // nothing past the object's own bytes is read
  }
  out.flags = load_field<std::uint32_t>(object, off_flags);
  out.timestamp = load_field<std::uint64_t>(object, off_timestamp);
  return out;
}

system_time last_object_time(const std::optional<system_time>& start,
                             const last_object_input& last) noexcept {
  if (!start || !start_passes(*start)) {
    return system_time{};
  }
  const std::uint64_t t = start_units(*start) + offset_units(last);  // modulo 2^64 by design
  if (t >= two_63) {
    return system_time{};
  }
  return to_system_time(t);
}

}  // namespace blfx::detail
