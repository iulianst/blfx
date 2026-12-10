/// @file
/// A calendar date and time as BLF files store it: eight little-endian
/// 16-bit fields (year, month, day of week, day, hour, minute, second,
/// millisecond), used by the file statistics header's measurement start time
/// and last object time (docs/format-notes.md, sections 2 and 3). The day of
/// week counts from 0 = Sunday. blfx reports the fields as the file holds them
/// and does not validate them on read.
#ifndef BLFX_SYSTEM_TIME_HPP
#define BLFX_SYSTEM_TIME_HPP

#include <cstdint>

namespace blfx {

/// A calendar date and time as a BLF file header holds it (see
/// blfx/system_time.hpp): eight 16-bit fields, not validated on read. The
/// writer computes the last object time from a start whose fields lie in
/// the ranges below (year 1601 to 30827; docs/format-notes.md §3).
struct system_time {
  std::uint16_t year,  ///< the year
      month,           ///< the month, 1 to 12
      day_of_week,     ///< the day of the week, 0 = Sunday (not checked)
      day,             ///< the day of the month, 1 to its length
      hour,            ///< the hour, 0 to 23
      minute,          ///< the minute, 0 to 59
      second,          ///< the second, 0 to 59
      millisecond;     ///< the millisecond, 0 to 999
};

/// A start time's time zone (the BINLOG manual §2.20; header 0x25, 0x26;
/// docs/format-notes.md §2).
struct time_zone_info {
  std::int16_t utc_offset_minutes = 0;  ///< east of Greenwich positive, daylight saving included
  bool daylight_saving = false;  ///< Daylight saving is in effect (bit 1 of header 0x25).
};

}  // namespace blfx

#endif
