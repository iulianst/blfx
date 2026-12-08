// The 144-byte file statistics header at the start of every BLF file
// (internal). Its field map is an observed fact, not part of Vector's
// published documents: docs/format-notes.md §2.
#ifndef BLFX_SRC_FORMAT_FILE_HEADER_HPP
#define BLFX_SRC_FORMAT_FILE_HEADER_HPP

#include <blfx/error.hpp>
#include <blfx/system_time.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace blfx::detail {

inline constexpr std::uint32_t file_header_size = 144;

// The header's fields, as read from a file or as the writer will write them.
// Bytes 0x60..0x8F hold nothing blfx reads; they are written as zeros.
struct raw_header {
  std::uint32_t header_length = file_header_size;           // 0x04
  std::uint32_t version_field = 0;                          // 0x08
  std::uint8_t application_id = 0;                          // 0x0C
  std::uint8_t compression_level = 0;                       // 0x0D
  std::uint8_t application_major = 0;                       // 0x0E
  std::uint8_t application_minor = 0;                       // 0x0F
  std::uint64_t file_length = 0;                            // 0x10
  std::uint64_t uncompressed_size = 0;                      // 0x18
  std::uint32_t object_count = 0;                           // 0x20
  std::uint8_t application_build = 0;                       // 0x24
  std::uint8_t time_zone_flags = 0;                         // 0x25
  std::int16_t utc_offset_minutes = 0;                      // 0x26
  system_time measurement_start{};                          // 0x28
  system_time last_object_time{};                           // 0x38
  std::uint64_t tail_offset = 0;                            // 0x48
  std::uint32_t tail_length = 0;                            // 0x50
  std::uint32_t final_length = 0;                           // 0x54
  std::uint32_t measurement_start_ns = 0;                   // 0x58
  std::uint32_t last_object_time_ns = 0;                    // 0x5C
};

// The time zone the header's 0x25 and 0x26 give: present when bit 0 of 0x25
// is set, then 0x26's offset and bit 1 of 0x25 as daylight saving; bits 2 to
// 7 are ignored (docs/format-notes.md §2). The one derivation the C++ and the
// C statistics share.
[[nodiscard]] std::optional<time_zone_info> time_zone_of(const raw_header& h) noexcept;

// Reads the header from the first bytes of a file of `file_size` bytes.
// `bytes` must not be longer than the file, and must hold 144 bytes when the
// file does (else errc::invalid_argument, checked before the signature). A
// file under 144 bytes, or a signature other than "LOGG", is errc::not_blf;
// a header length below 144 or beyond the file's end is errc::bad_header.
// Whether a header longer than 144 bytes is followed by a container is
// checked where containers are read.
[[nodiscard]] result<raw_header> parse_file_header(std::span<const std::byte> bytes,
                                                   std::uint64_t file_size);

// The 144-byte image of `h`: "LOGG", then every field at its offset, with
// the unused bytes zero. The header length is always written as 144 (spec
// §3.1, write column), whatever h.header_length holds: a longer length
// parsed from a file stays readable there but is never written back.
[[nodiscard]] std::array<std::byte, file_header_size> serialise_file_header(const raw_header& h) noexcept;

// The header written when a file is created, before anything else is known:
// the signature, header length 144, and the version field, compression level
// and four application bytes of `h`; every other field zero, as in a file whose
// writer never closed it (docs/format-notes.md §2).
[[nodiscard]] std::array<std::byte, file_header_size> provisional_header(const raw_header& h) noexcept;

}  // namespace blfx::detail

#endif
