// The file header's last object time at 0x38 (internal:
// src/format/last_object_time.hpp; docs/format-notes.md §3).
//
// Every expected date below was worked out by hand from the rule in
// docs/format-notes.md §3 (100-ns units since 1601-01-01, offset and sum
// modulo 2^64, start check, zeros at or above 2^63, whole milliseconds), and
// matches the files the observations describe. Day of week: 0 = Sunday.
#include "format/last_object_time.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace {

using blfx::system_time;
using blfx::detail::last_object;
using blfx::detail::last_object_from_bytes;
using blfx::detail::last_object_stamp;
using blfx::detail::last_object_stamp_of;
using blfx::detail::last_object_time;

constexpr std::uint64_t two_63 = std::uint64_t{1} << 63;
constexpr std::uint64_t u64_max = ~std::uint64_t{0};  // 2^64 - 1
constexpr std::uint64_t ns_per_day = 86'400'000'000'000;

// A start time; the day of week is the last argument because it is ignored.
system_time at(std::uint16_t year, std::uint16_t month, std::uint16_t day, std::uint16_t hour,
               std::uint16_t minute, std::uint16_t second, std::uint16_t ms,
               std::uint16_t day_of_week = 0) {
  return system_time{year, month, day_of_week, day, hour, minute, second, ms};
}

// "YYYY-MM-DD dW hh:mm:ss.mmm", so a failure shows the whole value.
std::string fmt(const system_time& t) {
  std::array<char, 64> buf{};
  std::snprintf(buf.data(), buf.size(), "%04u-%02u-%02u d%u %02u:%02u:%02u.%03u",
                unsigned{t.year}, unsigned{t.month}, unsigned{t.day}, unsigned{t.day_of_week},
                unsigned{t.hour}, unsigned{t.minute}, unsigned{t.second}, unsigned{t.millisecond});
  return std::string(buf.data());
}

const std::string zeros = "0000-00-00 d0 00:00:00.000";

// 2021-03-09 (a Tuesday) 13:14:15.678.
const system_time start_2021 = at(2021, 3, 9, 13, 14, 15, 678, 2);

// 0x38 for a last object of `size` bytes with these flags and raw timestamp.
std::string with_last(const system_time& start, std::uint32_t flags, std::uint64_t raw,
                      std::uint64_t size = 56) {
  return fmt(last_object_time(start, last_object{size, flags, raw}));
}

// 0x38 with no object written.
std::string with_none(const std::optional<system_time>& start) {
  return fmt(last_object_time(start, std::nullopt));
}

// An object of `size` bytes (at least 32) with a version-1-shaped header
// whose header version field is `header_version`.
std::vector<std::byte> object_bytes(std::uint32_t size, std::uint16_t header_version,
                                    std::uint32_t flags, std::uint64_t timestamp) {
  std::vector<std::byte> v(size, std::byte{0});
  const auto put = [&v](std::size_t at_offset, std::uint64_t value, std::size_t width) {
    for (std::size_t i = 0; i < width; ++i) {
      v[at_offset + i] = static_cast<std::byte>((value >> (8 * i)) & 0xFF);
    }
  };
  put(0, 0x4A424F4C, 4);  // "LOBJ"
  put(4, 32, 2);          // header size
  put(6, header_version, 2);
  put(8, size, 4);        // object size
  put(12, 86, 4);         // object type
  put(16, flags, 4);
  put(24, timestamp, 8);
  return v;
}

}  // namespace

// Three files of the observations: objects at 1, 2 and 3 ms in nanoseconds;
// three in the 10-us unit ending at raw 3000000 (30 s); and a last object at
// 1 s from 23:59:59.500, which carries into the next day.
TEST(LastObjectTime, ObservedLastObjectCases) {
  EXPECT_EQ(with_last(start_2021, 2, 3'000'000), "2021-03-09 d2 13:14:15.681");
  EXPECT_EQ(with_last(start_2021, 1, 3'000'000), "2021-03-09 d2 13:14:45.678");
  EXPECT_EQ(with_last(at(2021, 3, 9, 23, 59, 59, 500, 2), 2, 1'000'000'000),
            "2021-03-10 d3 00:00:00.500");
}

TEST(LastObjectTime, SubMillisecondTruncated) {
  EXPECT_EQ(with_last(start_2021, 2, 499'999), "2021-03-09 d2 13:14:15.678");
  EXPECT_EQ(with_last(start_2021, 2, 500'000), "2021-03-09 d2 13:14:15.678");
  EXPECT_EQ(with_last(start_2021, 2, 999'999), "2021-03-09 d2 13:14:15.678");
  EXPECT_EQ(with_last(start_2021, 2, 1'400'000), "2021-03-09 d2 13:14:15.679");
  EXPECT_EQ(with_last(start_2021, 2, 1'500'000), "2021-03-09 d2 13:14:15.679");
  EXPECT_EQ(with_last(start_2021, 2, 1'600'000), "2021-03-09 d2 13:14:15.679");
  EXPECT_EQ(with_last(start_2021, 2, 1'999'999), "2021-03-09 d2 13:14:15.679");
  EXPECT_EQ(with_last(start_2021, 2, 2'500'000), "2021-03-09 d2 13:14:15.680");
}

// Bit 0 selects 10 us, else bit 1 selects ns, else nothing is added; the
// other bits do not matter.
TEST(LastObjectTime, FlagBitsSelectUnit) {
  for (const std::uint32_t flags : {0u, 4u, 0x8000'0000u}) {
    SCOPED_TRACE(flags);
    EXPECT_EQ(with_last(start_2021, flags, 1'500'000), "2021-03-09 d2 13:14:15.678");
    EXPECT_EQ(with_last(start_2021, flags, 123'456'789), "2021-03-09 d2 13:14:15.678");
  }
  for (const std::uint32_t flags : {1u, 3u, 0xFFFF'FFFFu}) {
    SCOPED_TRACE(flags);
    EXPECT_EQ(with_last(start_2021, flags, 1'500'000), "2021-03-09 d2 13:14:30.678");
    EXPECT_EQ(with_last(start_2021, flags, 123'456'789), "2021-03-09 d2 13:34:50.245");
  }
  for (const std::uint32_t flags : {2u, 0x8000'0002u}) {
    SCOPED_TRACE(flags);
    EXPECT_EQ(with_last(start_2021, flags, 1'500'000), "2021-03-09 d2 13:14:15.679");
    EXPECT_EQ(with_last(start_2021, flags, 123'456'789), "2021-03-09 d2 13:14:15.801");
  }
}

// An object under 32 bytes carries no timestamp: it adds nothing, whatever
// flags and timestamp the caller's struct holds.
TEST(LastObjectTime, ShortLastObjectAddsNothing) {
  for (const std::uint64_t size : {16u, 24u, 31u}) {
    SCOPED_TRACE(size);
    EXPECT_EQ(with_last(start_2021, 2, 999'999'999, size), "2021-03-09 d2 13:14:15.678");
    EXPECT_EQ(with_last(start_2021, 1, 100, size), "2021-03-09 d2 13:14:15.678");
  }
  EXPECT_EQ(with_last(start_2021, 2, 1'500'000, 32), "2021-03-09 d2 13:14:15.679");
}

// The header version field is not looked at: versions 0, 4 and 0xFFFF give
// what version 1 gives, for 32- and 56-byte objects.
TEST(LastObjectTime, FromBytesIgnoresHeaderVersion) {
  for (const std::uint16_t version : {std::uint16_t{0}, std::uint16_t{1}, std::uint16_t{4},
                                      std::uint16_t{0xFFFF}}) {
    for (const std::uint32_t size : {32u, 56u}) {
      SCOPED_TRACE(testing::Message() << "version " << version << " size " << size);
      const auto ns = object_bytes(size, version, 2, 1'500'000);
      EXPECT_EQ(fmt(last_object_time(start_2021, last_object_from_bytes(ns))),
                "2021-03-09 d2 13:14:15.679");
      const auto tm = object_bytes(size, version, 1, 1'500'000);
      EXPECT_EQ(fmt(last_object_time(start_2021, last_object_from_bytes(tm))),
                "2021-03-09 d2 13:14:30.678");
    }
  }
}

// A 16- or 24-byte object is read only within its own bytes, even when the
// memory after it holds a flags word and a timestamp.
TEST(LastObjectTime, FromBytesShortObjectReadsNothingPastIt) {
  auto buffer = object_bytes(64, 1, 2, 999'999'999);
  for (const std::size_t size : {std::size_t{16}, std::size_t{24}}) {
    SCOPED_TRACE(size);
    const last_object got = last_object_from_bytes(std::span<const std::byte>(buffer.data(), size));
    EXPECT_EQ(got.object_size, size);
    EXPECT_EQ(got.flags, 0u);
    EXPECT_EQ(got.timestamp, 0u);
    EXPECT_EQ(fmt(last_object_time(start_2021, got)), "2021-03-09 d2 13:14:15.678");
  }
  // Exactly 16 bytes on the heap: a read past them leaves the allocation.
  std::vector<std::byte> exact(buffer.begin(), buffer.begin() + 16);
  exact.shrink_to_fit();
  EXPECT_EQ(fmt(last_object_time(start_2021, last_object_from_bytes(exact))),
            "2021-03-09 d2 13:14:15.678");
}

// A start with an invalid field gives zeros, offset or not.
TEST(LastObjectTime, InvalidStartGivesZeros) {
  const system_time bad[] = {
      at(2021, 13, 9, 13, 14, 15, 678),  // month 13
      at(2021, 0, 9, 13, 14, 15, 678),   // month 0
      at(2021, 4, 31, 13, 14, 15, 678),  // April has 30 days
      at(2021, 2, 30, 13, 14, 15, 678),
      at(2021, 2, 29, 13, 14, 15, 678),  // 2021 is a common year
      at(2021, 3, 0, 13, 14, 15, 678),   // day 0
      at(2021, 3, 300, 13, 14, 15, 678),
      at(2021, 3, 265, 13, 14, 15, 678),  // 265 = 256 + 9: kept whole, not cut to 8 bits
      at(2021, 259, 9, 13, 14, 15, 678),  // 259 = 256 + 3
      at(2021, 3, 9, 24, 14, 15, 678),   // hour 24
      at(2021, 3, 9, 13, 60, 15, 678),   // minute 60
      at(2021, 3, 9, 13, 14, 60, 678),   // second 60
      at(2021, 3, 9, 13, 14, 15, 1000),  // ms 1000
      at(0, 3, 9, 13, 14, 15, 678),      // year 0
  };
  for (const system_time& s : bad) {
    SCOPED_TRACE(fmt(s));
    EXPECT_EQ(with_last(s, 2, 1'500'000), zeros);
    EXPECT_EQ(with_last(s, 0, 0), zeros);
  }
  EXPECT_EQ(with_last(at(2020, 2, 29, 13, 14, 15, 678), 2, 1'500'000), "2020-02-29 d6 13:14:15.679");
}

// The Gregorian century rule in the start check: a year divisible by 100 but
// not by 400 is common, so February 29 of 1700, 1800, 1900 and 2100 fails.
// The carry from February 28 of 1900 lands on March 1. Expected values were
// computed independently (Python datetime, day of week isoweekday() % 7).
TEST(LastObjectTime, CenturyCommonYearsHaveNoLeapDay) {
  for (const std::uint16_t year :
       {std::uint16_t{1700}, std::uint16_t{1800}, std::uint16_t{1900}, std::uint16_t{2100}}) {
    SCOPED_TRACE(year);
    EXPECT_EQ(with_last(at(year, 2, 29, 13, 14, 15, 678), 2, 1'500'000), zeros);
    EXPECT_EQ(with_none(at(year, 2, 29, 13, 14, 15, 678)), zeros);
  }
  EXPECT_EQ(with_last(at(1900, 2, 28, 23, 59, 59, 999), 2, 1'000'000), "1900-03-01 d4 00:00:00.000");
}

// A year divisible by 400 is a leap year: February 29 of 2000 and 2400 passes
// (both Tuesdays), and the carry from February 28 lands on February 29.
TEST(LastObjectTime, FourHundredYearsHaveLeapDay) {
  EXPECT_EQ(with_last(at(2000, 2, 29, 13, 14, 15, 678), 2, 1'500'000), "2000-02-29 d2 13:14:15.679");
  EXPECT_EQ(with_last(at(2400, 2, 29, 13, 14, 15, 678), 2, 1'500'000), "2400-02-29 d2 13:14:15.679");
  EXPECT_EQ(with_none(at(2000, 2, 29, 23, 59, 59, 999)), "2000-02-29 d2 23:59:59.999");
  EXPECT_EQ(with_last(at(2000, 2, 29, 23, 59, 59, 999), 2, 1'000'000), "2000-03-01 d3 00:00:00.000");
  EXPECT_EQ(with_last(at(2400, 2, 29, 23, 59, 59, 999), 2, 1'000'000), "2400-03-01 d3 00:00:00.000");
  EXPECT_EQ(with_last(at(2000, 2, 28, 23, 59, 59, 999), 2, 1'000'000), "2000-02-29 d2 00:00:00.000");
}

// The start's day of week is neither checked nor copied.
TEST(LastObjectTime, WrongDayOfWeekRecomputed) {
  for (const std::uint16_t dow : {std::uint16_t{7}, std::uint16_t{5}, std::uint16_t{0xFFFF}}) {
    SCOPED_TRACE(dow);
    const system_time s = at(2021, 3, 9, 13, 14, 15, 678, dow);
    EXPECT_EQ(with_last(s, 0, 1'500'000), "2021-03-09 d2 13:14:15.678");
    EXPECT_EQ(with_last(s, 2, 1'500'000), "2021-03-09 d2 13:14:15.679");
  }
}

// No object written: the start with offset 0 under the start check, the day
// of week recomputed, never a copy of the start's bytes.
TEST(LastObjectTime, NoObjectGivesStart) {
  for (const std::uint16_t dow : {std::uint16_t{2}, std::uint16_t{7}, std::uint16_t{5}}) {
    SCOPED_TRACE(dow);
    EXPECT_EQ(with_none(at(2021, 3, 9, 13, 14, 15, 678, dow)), "2021-03-09 d2 13:14:15.678");
  }
}

TEST(LastObjectTime, NoObjectInvalidStartGivesZeros) {
  EXPECT_EQ(with_none(at(2021, 13, 9, 13, 14, 15, 678, 2)), zeros);
  EXPECT_EQ(with_none(at(1600, 12, 31, 23, 59, 59, 999, 0)), zeros);
  EXPECT_EQ(with_none(at(30828, 9, 14, 2, 48, 5, 477, 4)), zeros);
  EXPECT_EQ(with_none(at(0, 3, 9, 13, 14, 15, 678, 2)), zeros);
}

TEST(LastObjectTime, NoStartGivesZeros) {
  EXPECT_EQ(with_none(std::nullopt), zeros);
  EXPECT_EQ(fmt(last_object_time(std::nullopt, last_object{56, 1, 1'500'000})), zeros);
}

// Nothing is carried from one computation to the next.
TEST(LastObjectTime, NoObjectAfterTimedObjectAddsNothing) {
  EXPECT_EQ(with_last(start_2021, 1, 1'500'000), "2021-03-09 d2 13:14:30.678");
  EXPECT_EQ(with_none(start_2021), "2021-03-09 d2 13:14:15.678");
}

// Flags bit 0: raw x 100 units. Raw 1844674407370956 x 10 us is 2^64 + 8384
// ns, past 64-bit nanoseconds, yet the 100-ns product (about 1.8e17) is exact.
TEST(LastObjectTime, TenMicrosecondProductExactBeyond64BitNanoseconds) {
  EXPECT_EQ(with_last(start_2021, 1, 1'844'674'407'370'956), "2605-09-28 d6 12:48:49.387");
  EXPECT_EQ(with_last(start_2021, 1, 1'844'674'407'370'955), "2605-09-28 d6 12:48:49.387");
  EXPECT_EQ(with_last(start_2021, 1, 1'844'674'407'370'956 + 100'000), "2605-09-28 d6 12:48:50.387");
}

// Raw x 100 and the sum wrap modulo 2^64. Raw 184467440737095516 gives
// 2^64 - 16 units (start - 1.6 us), raw 2^64 - 1 gives 2^64 - 100 (start - 10
// us): both truncate to .677. Raw 184467440737095517 gives 84 units, raw 2^63
// gives 0.
TEST(LastObjectTime, HundredNanosecondSumWrapsModulo2Pow64) {
  EXPECT_EQ(with_last(start_2021, 1, 184'467'440'737'095'516), "2021-03-09 d2 13:14:15.677");
  EXPECT_EQ(with_last(start_2021, 1, 184'467'440'737'095'517), "2021-03-09 d2 13:14:15.678");
  EXPECT_EQ(with_last(start_2021, 1, 184'467'440'737'095'517 + 360'000'000),
            "2021-03-09 d2 14:14:15.678");
  EXPECT_EQ(with_last(start_2021, 1, u64_max), "2021-03-09 d2 13:14:15.677");
  EXPECT_EQ(with_last(start_2021, 1, two_63), "2021-03-09 d2 13:14:15.678");
  EXPECT_EQ(with_last(start_2021, 1, 900'000'000'000'000), "2306-05-22 d2 05:14:15.678");
}

// Flags bit 1: raw / 100 units, raw unsigned (no sign change at 2^63).
TEST(LastObjectTime, NanosecondTimestampUnsigned) {
  EXPECT_EQ(with_last(start_2021, 2, u64_max), "2605-09-28 d6 12:48:49.387");
  EXPECT_EQ(with_last(start_2021, 2, u64_max - 1'500'000 + 1), "2605-09-28 d6 12:48:49.386");
  EXPECT_EQ(with_last(start_2021, 2, u64_max - ns_per_day + 1), "2605-09-27 d5 12:48:49.387");
  EXPECT_EQ(with_last(start_2021, 2, two_63 - 1), "2313-06-19 d4 13:01:32.532");
  EXPECT_EQ(with_last(start_2021, 2, two_63), "2313-06-19 d4 13:01:32.532");
  EXPECT_EQ(with_last(start_2021, 2, u64_max - 36'500 * ns_per_day + 1), "2505-10-22 d4 12:48:49.387");
  EXPECT_EQ(with_last(start_2021, 2, 9'145'440'000'000'000'000), "2310-12-30 d5 13:14:15.678");
}

// A sum at or above 2^63 units gives zeros; below it any year is written.
TEST(LastObjectTime, SumAtOrAbove2Pow63GivesZeros) {
  EXPECT_EQ(with_last(start_2021, 1, 100'000'000'000'000'000), zeros);  // 10^19 units, wrapped
  EXPECT_EQ(with_last(start_2021, 1, 92'233'720'368'547'758), zeros);   // 2^63 - 8 units + S
  EXPECT_EQ(with_last(start_2021, 1, 90'000'000'000'000'000), "30541-01-19 d4 05:14:15.678");
  EXPECT_EQ(with_last(start_2021, 1, 80'000'000'000'000'000), "27372-03-05 d4 19:27:35.678");
  EXPECT_EQ(with_last(start_2021, 1, 87'000'000'000'000'000), "29590-05-22 d2 23:54:15.678");
  EXPECT_EQ(with_last(at(1601, 1, 1, 0, 0, 0, 0), 1, u64_max), zeros);  // 2^64 - 100 units
}

// The start check is on the start's calendar fields (year 1601 to 30827),
// not on its value in units: 30828-09-14 02:48:05.000 is below 2^63 units
// yet refused, while a sum landing in year 30828 is written.
TEST(LastObjectTime, StartCheckByCalendarFields) {
  EXPECT_EQ(with_last(at(1601, 1, 1, 0, 0, 0, 0), 2, 1'500'000), "1601-01-01 d1 00:00:00.001");
  EXPECT_EQ(with_last(at(1600, 12, 31, 23, 59, 59, 999), 0, 0), zeros);
  EXPECT_EQ(with_last(at(1600, 12, 31, 23, 59, 59, 999), 2, 1'500'000), zeros);
  EXPECT_EQ(with_last(at(1500, 6, 15, 12, 0, 0, 0), 0, 0), zeros);
  EXPECT_EQ(with_last(at(30828, 9, 14, 2, 48, 5, 477), 2, 10'000'000), zeros);
  EXPECT_EQ(with_last(at(30828, 9, 14, 2, 48, 5, 477), 0, 0), zeros);
  EXPECT_EQ(with_last(at(30828, 9, 14, 2, 48, 5, 0), 2, 0), zeros);
  EXPECT_EQ(with_last(at(30828, 12, 31, 0, 0, 0, 0), 0, 0), zeros);
  EXPECT_EQ(with_last(at(30827, 12, 31, 23, 59, 59, 999), 0, 0), "30827-12-31 d5 23:59:59.999");
  EXPECT_EQ(with_last(at(30827, 12, 31, 23, 59, 59, 999), 2, 1'000'000), "30828-01-01 d6 00:00:00.000");
  EXPECT_EQ(with_last(at(30827, 12, 31, 23, 59, 59, 0), 2, 500'000'000), "30827-12-31 d5 23:59:59.500");
}

// ---------------------------------------------------------------------------
// The start's nanoseconds (header 0x58) and 0x5C (docs/format-notes.md §3):
// T = S + (start ns + offset ns) / 100 in 100-ns units, rounded down, so the
// start's nanoseconds join the offset before the division; 0x5C = (start
// ns + offset ns) mod 10^6; both zero where 0x38 is. Every expected value
// was worked by hand (and checked against an independent exact-nanosecond
// computation); the rows of format-notes §3 are the reference library
// 5.9.2's observed results.

namespace {

// "<0x38> / <0x5C>" for a last object of 56 bytes.
std::string stamp(const std::optional<system_time>& start, std::uint32_t start_ns, std::uint32_t flags,
                  std::uint64_t raw, std::uint64_t size = 56) {
  const last_object_stamp s = last_object_stamp_of(start, start_ns, last_object{size, flags, raw});
  return fmt(s.time) + " / " + std::to_string(s.time_ns);
}

std::string stamp_none(const std::optional<system_time>& start, std::uint32_t start_ns) {
  const last_object_stamp s = last_object_stamp_of(start, start_ns, std::nullopt);
  return fmt(s.time) + " / " + std::to_string(s.time_ns);
}

constexpr std::uint32_t u32_max = 0xFFFF'FFFFu;

// 30827-12-31 23:59:59.999, the latest start that passes the start check:
// S = 9223149887999990000 units. With start ns 2^32 - 1 (42949672 units and
// 95 ns), an offset of 100 x (2^63 - 1 - S - 42949672 - 1) + 5 ns puts T at
// 2^63 - 1 through the carry of 95 + 5 ns.
const system_time start_top = at(30827, 12, 31, 23, 59, 59, 999, 5);
constexpr std::uint64_t at_top_with_carry = 22'214'881'183'613'405;     // T = 2^63 - 1
constexpr std::uint64_t at_top_without_carry = 22'214'881'183'613'504;  // 95 + 4 < 100: T = 2^63 - 1

}  // namespace

// The reference library 5.9.2's rows (format-notes §3) with a start of
// 2021-03-09 13:14:15.678.
TEST(LastObjectStamp, ObservedRows) {
  // Below 100 ns: 999950 + 50 ns reaches the next millisecond; + 49 does not.
  EXPECT_EQ(stamp(start_2021, 999'950, 2, 50), "2021-03-09 d2 13:14:15.679 / 0");
  EXPECT_EQ(stamp(start_2021, 999'950, 2, 1'000'050), "2021-03-09 d2 13:14:15.680 / 0");
  EXPECT_EQ(stamp(start_2021, 999'950, 2, 49), "2021-03-09 d2 13:14:15.678 / 999999");
  EXPECT_EQ(stamp(start_2021, 999'950, 2, 149), "2021-03-09 d2 13:14:15.679 / 99");
  EXPECT_EQ(stamp(start_2021, 99, 2, 1), "2021-03-09 d2 13:14:15.678 / 100");
  EXPECT_EQ(stamp(start_2021, 999'999, 2, 1), "2021-03-09 d2 13:14:15.679 / 0");
  EXPECT_EQ(stamp(start_2021, 999'950, 1, 5), "2021-03-09 d2 13:14:15.679 / 49950");
  // 0x5C without start nanoseconds.
  EXPECT_EQ(stamp(start_2021, 0, 2, 1'000'000), "2021-03-09 d2 13:14:15.679 / 0");
  EXPECT_EQ(stamp(start_2021, 0, 2, 1'000'123), "2021-03-09 d2 13:14:15.679 / 123");
  EXPECT_EQ(stamp(start_2021, 0, 1, 123), "2021-03-09 d2 13:14:15.679 / 230000");
  EXPECT_EQ(stamp(start_2021, 0, 1, 100), "2021-03-09 d2 13:14:15.679 / 0");
  EXPECT_EQ(stamp(start_2021, 0, 2, (std::uint64_t{1} << 40) + 123), "2021-03-09 d2 13:32:35.189 / 627899");
  // With 123456789 start nanoseconds.
  EXPECT_EQ(stamp(start_2021, 123'456'789, 2, 1'000'000), "2021-03-09 d2 13:14:15.802 / 456789");
  EXPECT_EQ(stamp(start_2021, 123'456'789, 2, 1'000'123), "2021-03-09 d2 13:14:15.802 / 456912");
  EXPECT_EQ(stamp(start_2021, 123'456'789, 1, 123), "2021-03-09 d2 13:14:15.802 / 686789");
  EXPECT_EQ(stamp(start_2021, 123'456'789, 2, 5'000'000'123), "2021-03-09 d2 13:14:20.801 / 456912");
  EXPECT_EQ(stamp(start_2021, 123'456'789, 2, (std::uint64_t{1} << 40) + 123),
            "2021-03-09 d2 13:32:35.313 / 84688");
  EXPECT_EQ(stamp(start_2021, u32_max, 2, (std::uint64_t{1} << 40) + 123), "2021-03-09 d2 13:32:39.484 / 595194");
  EXPECT_EQ(stamp(start_2021, 123'456'789, 1, 500'000'000), "2021-03-09 d2 14:37:35.801 / 456789");
  // The 32-bit extremes, an object at 1 ms.
  EXPECT_EQ(stamp(start_2021, 0x7FFF'FFFFu, 2, 1'000'000), "2021-03-09 d2 13:14:17.826 / 483647");
  EXPECT_EQ(stamp(start_2021, 0x8000'0000u, 2, 1'000'000), "2021-03-09 d2 13:14:17.826 / 483648");
  EXPECT_EQ(stamp(start_2021, u32_max, 2, 1'000'000), "2021-03-09 d2 13:14:19.973 / 967295");
}

// No object written: the start alone, the nanoseconds not added, 0x5C 0.
// A last object that carries no time offset (under 32 bytes, or neither
// unit bit) gives the same: the reference library 5.9.2, with 123456789
// start nanoseconds and a 56-byte object of flags 0 at raw 1000000, wrote
// the bare start (13:14:15.678) and 0 at 0x5C (format-notes §3).
TEST(LastObjectStamp, NoObjectAndNoOffset) {
  EXPECT_EQ(stamp_none(start_2021, 123'456'789), "2021-03-09 d2 13:14:15.678 / 0");
  EXPECT_EQ(stamp_none(start_2021, u32_max), "2021-03-09 d2 13:14:15.678 / 0");
  EXPECT_EQ(stamp(start_2021, 123'456'789, 0, 1'000'000), "2021-03-09 d2 13:14:15.678 / 0");
  for (const std::uint32_t flags : {0u, 4u, 0x8000'0000u}) {
    SCOPED_TRACE(flags);
    EXPECT_EQ(stamp(start_2021, 123'456'789, flags, 5'000'000), "2021-03-09 d2 13:14:15.678 / 0");
    EXPECT_EQ(stamp(start_2021, u32_max, flags, 999'999), "2021-03-09 d2 13:14:15.678 / 0");
  }
  for (const std::uint64_t size : {16u, 24u, 31u}) {
    SCOPED_TRACE(size);
    EXPECT_EQ(stamp(start_2021, 123'456'789, 2, 999'999'999, size), "2021-03-09 d2 13:14:15.678 / 0");
    EXPECT_EQ(stamp(start_2021, 999'999, 1, 100, size), "2021-03-09 d2 13:14:15.678 / 0");
  }
  // A 32-byte object with a unit bit still adds both.
  EXPECT_EQ(stamp(start_2021, 123'456'789, 2, 1'000'000, 32), "2021-03-09 d2 13:14:15.802 / 456789");
}

// Every zero case of 0x38 gives 0x5C 0 as well: no start, a start that fails
// the check (month 13, year 1600), and a sum at 2^63.
TEST(LastObjectStamp, ZerosTogether) {
  const std::string none = zeros + " / 0";
  EXPECT_EQ(stamp(std::nullopt, 123'456'789, 2, 1'000'123), none);
  EXPECT_EQ(stamp(at(2021, 13, 9, 13, 14, 15, 678), 123'456'789, 2, 1'000'000), none);
  EXPECT_EQ(stamp(at(1600, 3, 9, 13, 14, 15, 678), 123'456'789, 2, 1'000'000), none);
  EXPECT_EQ(stamp_none(at(2021, 13, 9, 13, 14, 15, 678), 123'456'789), none);
  EXPECT_EQ(stamp(start_top, u32_max, 2, at_top_with_carry + 100), none);
}

// The 2^63 boundary with start ns 2^32 - 1, by value (the sum is a wrapping
// uint64 by design; no sanitizer reports an unsigned wrap): T = 2^63 - 1 is
// 30828-09-14 02:48:05.477, a Thursday (+ 95 ns trades the carry for a
// whole unit: the same T); one unit more gives zeros. The last pair is
// decided by the carry alone: 95 + 4 ns stay below 100 (T = 2^63 - 1),
// 95 + 5 reach it (T = 2^63).
TEST(LastObjectStamp, Boundary2Pow63WithStartNanoseconds) {
  EXPECT_EQ(stamp(start_top, u32_max, 2, at_top_with_carry), "30828-09-14 d4 02:48:05.477 / 580700");
  EXPECT_EQ(stamp(start_top, u32_max, 2, at_top_with_carry + 95), "30828-09-14 d4 02:48:05.477 / 580795");
  EXPECT_EQ(stamp(start_top, u32_max, 2, at_top_without_carry), "30828-09-14 d4 02:48:05.477 / 580799");
  EXPECT_EQ(stamp(start_top, u32_max, 2, at_top_without_carry + 1), zeros + " / 0");
  // Without the start's nanoseconds the first row lands 4.294967295 s
  // earlier.
  EXPECT_EQ(stamp(start_top, 0, 2, at_top_with_carry), "30828-09-14 d4 02:48:01.182 / 613405");
}

// Flags bit 0 with the start's nanoseconds: raw 2^64 - 1 x 100 units wraps
// to start - 10 us, plus 42949672 units and 95 ns: 13:14:19.972; 0x5C from
// the exact product, (4294967295 + (raw mod 100) x 10000) mod 10^6 = 117295.
TEST(LastObjectStamp, TenMicrosecondWrapWithStartNanoseconds) {
  EXPECT_EQ(stamp(start_2021, u32_max, 1, u64_max), "2021-03-09 d2 13:14:19.972 / 117295");
}
