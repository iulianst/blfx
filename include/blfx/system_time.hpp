// A calendar date and time as BLF files store it: eight little-endian
// 16-bit fields (year, month, day of week, day, hour, minute, second,
// millisecond), used by the file statistics header's measurement start time
// and last object time (docs/format-notes.md, sections 2 and 3). The day of
// week counts from 0 = Sunday. blfx reports the fields as the file holds them
// and does not validate them on read.
#ifndef BLFX_SYSTEM_TIME_HPP
#define BLFX_SYSTEM_TIME_HPP

#include <cstdint>

namespace blfx {

struct system_time {
  std::uint16_t year, month, day_of_week, day, hour, minute, second, millisecond;
};

}  // namespace blfx

#endif
