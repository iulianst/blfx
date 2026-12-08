// The 144-byte file statistics header (internal: src/format/file_header.hpp;
// docs/format-notes.md §2). The expected image is written by hand from the
// field map, with a distinct value in every field.
#include "format/file_header.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace {

using blfx::system_time;
using blfx::detail::file_header_size;
using blfx::detail::parse_file_header;
using blfx::detail::provisional_header;
using blfx::detail::raw_header;
using blfx::detail::serialise_file_header;

using image = std::array<std::byte, 144>;

template <std::size_t N>
image make_image(const std::array<unsigned, N>& prefix) {
  image out{};
  for (std::size_t i = 0; i < N; ++i) {
    out[i] = static_cast<std::byte>(prefix[i]);
  }
  return out;
}

// Every field of the header at its offset; 0x60..0x8F stay zero.
const image expected_image = make_image(std::array<unsigned, 0x60>{
    0x4C, 0x4F, 0x47, 0x47,  // 0x00 "LOGG"
    0x90, 0x00, 0x00, 0x00,  // 0x04 header length 144
    0xE8, 0x10, 0x4D, 0x00,  // 0x08 version field 5050600
    0x11,                    // 0x0C application id
    0x06,                    // 0x0D compression level
    0x12,                    // 0x0E application major
    0x13,                    // 0x0F application minor
    0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01,  // 0x10 file length
    0x18, 0x17, 0x16, 0x15, 0x14, 0x13, 0x12, 0x11,  // 0x18 uncompressed size
    0x24, 0x23, 0x22, 0x21,                          // 0x20 object count
    0x25, 0xFD, 0xC4, 0xFF,                          // 0x24 build, 0x25 time zone flags, 0x26 offset -60
    // 0x28 measurement start 2021-03-09 (day of week 2) 13:14:15.678
    0xE5, 0x07, 0x03, 0x00, 0x02, 0x00, 0x09, 0x00, 0x0D, 0x00, 0x0E, 0x00, 0x0F, 0x00, 0xA6, 0x02,
    // 0x38 last object time 2022-11-27 (day of week 0) 22:58:59.999
    0xE6, 0x07, 0x0B, 0x00, 0x00, 0x00, 0x1B, 0x00, 0x16, 0x00, 0x3A, 0x00, 0x3B, 0x00, 0xE7, 0x03,
    0x38, 0x37, 0x36, 0x35, 0x34, 0x33, 0x32, 0x31,  // 0x48 tail offset
    0x44, 0x43, 0x42, 0x41,                          // 0x50 tail length
    0x54, 0x53, 0x52, 0x51,                          // 0x54 final length
    0x15, 0xCD, 0x5B, 0x07,                          // 0x58 start ns 123456789
    0x55, 0xF8, 0x06, 0x00,                          // 0x5C last object time ns 456789
});

raw_header expected_fields() {
  raw_header h;
  h.header_length = 144;
  h.version_field = 5050600;
  h.application_id = 0x11;
  h.compression_level = 6;
  h.application_major = 0x12;
  h.application_minor = 0x13;
  h.file_length = 0x0102030405060708;
  h.uncompressed_size = 0x1112131415161718;
  h.object_count = 0x21222324;
  h.application_build = 0x25;
  h.measurement_start = system_time{2021, 3, 2, 9, 13, 14, 15, 678};
  h.last_object_time = system_time{2022, 11, 0, 27, 22, 58, 59, 999};
  h.tail_offset = 0x3132333435363738;
  h.tail_length = 0x41424344;
  h.final_length = 0x51525354;
  h.time_zone_flags = 0xFD;
  h.utc_offset_minutes = -60;
  h.measurement_start_ns = 123456789;
  h.last_object_time_ns = 456789;
  return h;
}

void expect_time_eq(const system_time& a, const system_time& b) {
  EXPECT_EQ(a.year, b.year);
  EXPECT_EQ(a.month, b.month);
  EXPECT_EQ(a.day_of_week, b.day_of_week);
  EXPECT_EQ(a.day, b.day);
  EXPECT_EQ(a.hour, b.hour);
  EXPECT_EQ(a.minute, b.minute);
  EXPECT_EQ(a.second, b.second);
  EXPECT_EQ(a.millisecond, b.millisecond);
}

void expect_fields_eq(const raw_header& a, const raw_header& b) {
  EXPECT_EQ(a.header_length, b.header_length);
  EXPECT_EQ(a.version_field, b.version_field);
  EXPECT_EQ(a.application_id, b.application_id);
  EXPECT_EQ(a.compression_level, b.compression_level);
  EXPECT_EQ(a.application_major, b.application_major);
  EXPECT_EQ(a.application_minor, b.application_minor);
  EXPECT_EQ(a.file_length, b.file_length);
  EXPECT_EQ(a.uncompressed_size, b.uncompressed_size);
  EXPECT_EQ(a.object_count, b.object_count);
  EXPECT_EQ(a.application_build, b.application_build);
  expect_time_eq(a.measurement_start, b.measurement_start);
  expect_time_eq(a.last_object_time, b.last_object_time);
  EXPECT_EQ(a.tail_offset, b.tail_offset);
  EXPECT_EQ(a.tail_length, b.tail_length);
  EXPECT_EQ(a.final_length, b.final_length);
  EXPECT_EQ(a.time_zone_flags, b.time_zone_flags);
  EXPECT_EQ(a.utc_offset_minutes, b.utc_offset_minutes);
  EXPECT_EQ(a.measurement_start_ns, b.measurement_start_ns);
  EXPECT_EQ(a.last_object_time_ns, b.last_object_time_ns);
}

void expect_bytes_eq(const image& got, const image& want) {
  for (std::size_t i = 0; i < want.size(); ++i) {
    EXPECT_EQ(static_cast<unsigned>(got[i]), static_cast<unsigned>(want[i])) << "at offset 0x" << std::hex << i;
  }
}

}  // namespace

TEST(FileHeader, SerialiseExpectedBytes) {
  static_assert(file_header_size == 144);
  expect_bytes_eq(serialise_file_header(expected_fields()), expected_image);
}

TEST(FileHeader, ParseReadsEveryField) {
  const auto parsed = parse_file_header(expected_image, 144);
  ASSERT_TRUE(parsed.has_value());
  expect_fields_eq(parsed.value(), expected_fields());
}

// Bytes 0x60..0x8F are not read, and a header longer than 144
// bytes is accepted while it ends inside the file (whether a container
// follows it is checked where containers are read).
TEST(FileHeader, ParseIgnoresUnusedBytesAndAcceptsLongerHeader) {
  image bytes = expected_image;
  for (std::size_t i = 0x60; i < bytes.size(); ++i) {
    bytes[i] = std::byte{0xFF};
  }
  bytes[4] = std::byte{0xA0};  // header length 160
  const auto parsed = parse_file_header(bytes, 160);
  ASSERT_TRUE(parsed.has_value());
  raw_header want = expected_fields();
  want.header_length = 160;
  expect_fields_eq(parsed.value(), want);
}

// Created before anything is written: the signature, header length, version
// field, compression level and application bytes; every other field zero.
TEST(FileHeader, ProvisionalKeepsOnlyKnownFields) {
  image want{};
  const std::array<unsigned, 16> head{0x4C, 0x4F, 0x47, 0x47, 0x90, 0x00, 0x00, 0x00,
                                      0xE8, 0x10, 0x4D, 0x00, 0x11, 0x06, 0x12, 0x13};
  for (std::size_t i = 0; i < head.size(); ++i) {
    want[i] = static_cast<std::byte>(head[i]);
  }
  want[0x24] = std::byte{0x25};
  expect_bytes_eq(provisional_header(expected_fields()), want);
}

// blfx always writes header length 144 (format-notes §2), even when
// the fields come from a file whose longer header length (160 here) was
// parsed; that value stays readable in raw_header.
TEST(FileHeader, WritesHeaderLength144WhateverParsed) {
  image bytes = expected_image;
  bytes[4] = std::byte{0xA0};  // header length 160
  const auto parsed = parse_file_header(bytes, 160);
  ASSERT_TRUE(parsed.has_value());
  ASSERT_EQ(parsed.value().header_length, 160u);

  expect_bytes_eq(serialise_file_header(parsed.value()), expected_image);

  image want_provisional{};
  const std::array<unsigned, 16> head{0x4C, 0x4F, 0x47, 0x47, 0x90, 0x00, 0x00, 0x00,
                                      0xE8, 0x10, 0x4D, 0x00, 0x11, 0x06, 0x12, 0x13};
  for (std::size_t i = 0; i < head.size(); ++i) {
    want_provisional[i] = static_cast<std::byte>(head[i]);
  }
  want_provisional[0x24] = std::byte{0x25};
  expect_bytes_eq(provisional_header(parsed.value()), want_provisional);

  raw_header odd = expected_fields();
  for (const std::uint32_t length : {0u, 143u, 145u, 0xFFFF'FFFFu}) {
    SCOPED_TRACE(length);
    odd.header_length = length;
    expect_bytes_eq(serialise_file_header(odd), expected_image);
    expect_bytes_eq(provisional_header(odd), want_provisional);
  }
}

// The time zone the header gives (docs/format-notes.md §2): present only with
// bit 0 of 0x25, then 0x26's offset and bit 1 as daylight saving; bits 2 to 7
// ignored.
TEST(FileHeader, TimeZoneOf) {
  raw_header h;
  h.utc_offset_minutes = -60;
  for (const unsigned flags : {0x00u, 0x02u, 0xFEu, 0xFCu}) {
    h.time_zone_flags = static_cast<std::uint8_t>(flags);
    EXPECT_FALSE(blfx::detail::time_zone_of(h).has_value()) << flags;
  }
  const struct {
    unsigned flags;
    bool dst;
  } present[] = {{0x01, false}, {0x03, true}, {0xFD, false}, {0xFF, true}};
  for (const auto& p : present) {
    h.time_zone_flags = static_cast<std::uint8_t>(p.flags);
    const auto tz = blfx::detail::time_zone_of(h);
    ASSERT_TRUE(tz.has_value()) << p.flags;
    EXPECT_EQ(tz->utc_offset_minutes, -60);
    EXPECT_EQ(tz->daylight_saving, p.dst) << p.flags;
  }
}
