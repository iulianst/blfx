// The file statistics header (docs/format-notes.md §2).
#include "file_header.hpp"

#include "../result_util.hpp"

#include <blfx/endian.hpp>

#include <cstdlib>
#include <string>
#include <type_traits>

namespace blfx::detail {

namespace {

// Field offsets (docs/format-notes.md §2).
constexpr std::uint64_t off_header_length = 0x04;
constexpr std::uint64_t off_version_field = 0x08;
constexpr std::uint64_t off_application_id = 0x0C;
constexpr std::uint64_t off_compression_level = 0x0D;
constexpr std::uint64_t off_application_major = 0x0E;
constexpr std::uint64_t off_application_minor = 0x0F;
constexpr std::uint64_t off_file_length = 0x10;
constexpr std::uint64_t off_uncompressed_size = 0x18;
constexpr std::uint64_t off_object_count = 0x20;
constexpr std::uint64_t off_application_build = 0x24;
constexpr std::uint64_t off_time_zone_flags = 0x25;
constexpr std::uint64_t off_utc_offset = 0x26;
constexpr std::uint64_t off_measurement_start = 0x28;
constexpr std::uint64_t off_last_object_time = 0x38;
constexpr std::uint64_t off_tail_offset = 0x48;
constexpr std::uint64_t off_tail_length = 0x50;
constexpr std::uint64_t off_final_length = 0x54;
constexpr std::uint64_t off_measurement_start_ns = 0x58;
constexpr std::uint64_t off_last_object_time_ns = 0x5C;

constexpr std::array<std::byte, 4> signature{std::byte{'L'}, std::byte{'O'}, std::byte{'G'},
                                             std::byte{'G'}};

using image = std::array<std::byte, file_header_size>;

// Every offset used with these lies inside the 144-byte image, whose size
// the callers have checked, so a failed load or store is a bug in this file.
template <class T>
T load_field(std::span<const std::byte> bytes, std::uint64_t offset) noexcept {
  const auto v = load_le<T>(bytes, offset);
  if (!v) {
    std::abort();
  }
  return *v;
}

template <class T>
void store_field(std::span<std::byte> out, std::uint64_t offset, std::type_identity_t<T> value) noexcept {
  if (!store_le<T>(out, offset, value)) {
    std::abort();
  }
}

// Eight u16 fields: year, month, day of week, day, hour, minute, second, ms.
system_time get_time(std::span<const std::byte> bytes, std::uint64_t offset) noexcept {
  return system_time{load_field<std::uint16_t>(bytes, offset + 0), load_field<std::uint16_t>(bytes, offset + 2),
                     load_field<std::uint16_t>(bytes, offset + 4), load_field<std::uint16_t>(bytes, offset + 6),
                     load_field<std::uint16_t>(bytes, offset + 8), load_field<std::uint16_t>(bytes, offset + 10),
                     load_field<std::uint16_t>(bytes, offset + 12), load_field<std::uint16_t>(bytes, offset + 14)};
}

void put_time(std::span<std::byte> out, std::uint64_t offset, const system_time& t) noexcept {
  store_field<std::uint16_t>(out, offset + 0, t.year);
  store_field<std::uint16_t>(out, offset + 2, t.month);
  store_field<std::uint16_t>(out, offset + 4, t.day_of_week);
  store_field<std::uint16_t>(out, offset + 6, t.day);
  store_field<std::uint16_t>(out, offset + 8, t.hour);
  store_field<std::uint16_t>(out, offset + 10, t.minute);
  store_field<std::uint16_t>(out, offset + 12, t.second);
  store_field<std::uint16_t>(out, offset + 14, t.millisecond);
}

void put_signature(std::span<std::byte> out) noexcept {
  for (std::size_t i = 0; i < signature.size(); ++i) {
    out[i] = signature[i];
  }
}

}  // namespace

result<raw_header> parse_file_header(std::span<const std::byte> bytes, std::uint64_t file_size) {
  if (std::uint64_t{bytes.size()} > file_size) {
    return fail(errc::invalid_argument, "header bytes longer than the file");
  }
  // A file of at least 144 bytes must be passed with its first 144: fewer is
  // the caller's error, not a property of the file, so it is checked before
  // the signature.
  if (bytes.size() < file_header_size && file_size >= file_header_size) {
    return fail(errc::invalid_argument, "span shorter than the header");
  }
  bool is_logg = bytes.size() >= signature.size();
  for (std::size_t i = 0; is_logg && i < signature.size(); ++i) {
    is_logg = bytes[i] == signature[i];
  }
  if (!is_logg) {
    return fail(errc::not_blf, "the file does not start with \"LOGG\"");
  }
  if (bytes.size() < file_header_size) {
    return fail(errc::not_blf, "the file is shorter than the 144-byte file header");
  }

  raw_header h;
  h.header_length = load_field<std::uint32_t>(bytes, off_header_length);
  if (h.header_length < file_header_size) {
    return fail(errc::bad_header,
                "header length " + std::to_string(h.header_length) + " is below 144",
                off_header_length);
  }
  if (std::uint64_t{h.header_length} > file_size) {
    return fail(errc::bad_header,
                "header length " + std::to_string(h.header_length) + " is beyond the file's end",
                off_header_length);
  }
  h.version_field = load_field<std::uint32_t>(bytes, off_version_field);
  h.application_id = load_field<std::uint8_t>(bytes, off_application_id);
  h.compression_level = load_field<std::uint8_t>(bytes, off_compression_level);
  h.application_major = load_field<std::uint8_t>(bytes, off_application_major);
  h.application_minor = load_field<std::uint8_t>(bytes, off_application_minor);
  h.file_length = load_field<std::uint64_t>(bytes, off_file_length);
  h.uncompressed_size = load_field<std::uint64_t>(bytes, off_uncompressed_size);
  h.object_count = load_field<std::uint32_t>(bytes, off_object_count);
  h.application_build = load_field<std::uint8_t>(bytes, off_application_build);
  h.time_zone_flags = load_field<std::uint8_t>(bytes, off_time_zone_flags);
  h.utc_offset_minutes = load_field<std::int16_t>(bytes, off_utc_offset);
  h.measurement_start = get_time(bytes, off_measurement_start);
  h.last_object_time = get_time(bytes, off_last_object_time);
  h.tail_offset = load_field<std::uint64_t>(bytes, off_tail_offset);
  h.tail_length = load_field<std::uint32_t>(bytes, off_tail_length);
  h.final_length = load_field<std::uint32_t>(bytes, off_final_length);
  h.measurement_start_ns = load_field<std::uint32_t>(bytes, off_measurement_start_ns);
  h.last_object_time_ns = load_field<std::uint32_t>(bytes, off_last_object_time_ns);
  return h;
}

std::optional<time_zone_info> time_zone_of(const raw_header& h) noexcept {
  if ((h.time_zone_flags & 0x01u) == 0) {
    return std::nullopt;
  }
  return time_zone_info{h.utc_offset_minutes, (h.time_zone_flags & 0x02u) != 0};
}

std::array<std::byte, file_header_size> serialise_file_header(const raw_header& h) noexcept {
  image out{};
  const std::span<std::byte> s{out};
  put_signature(s);
  // blfx always writes a 144-byte header (docs/format-notes.md §2); a longer
  // length parsed from a file stays readable in h.header_length.
  store_field<std::uint32_t>(s, off_header_length, file_header_size);
  store_field<std::uint32_t>(s, off_version_field, h.version_field);
  store_field<std::uint8_t>(s, off_application_id, h.application_id);
  store_field<std::uint8_t>(s, off_compression_level, h.compression_level);
  store_field<std::uint8_t>(s, off_application_major, h.application_major);
  store_field<std::uint8_t>(s, off_application_minor, h.application_minor);
  store_field<std::uint64_t>(s, off_file_length, h.file_length);
  store_field<std::uint64_t>(s, off_uncompressed_size, h.uncompressed_size);
  store_field<std::uint32_t>(s, off_object_count, h.object_count);
  store_field<std::uint8_t>(s, off_application_build, h.application_build);
  store_field<std::uint8_t>(s, off_time_zone_flags, h.time_zone_flags);
  store_field<std::int16_t>(s, off_utc_offset, h.utc_offset_minutes);
  put_time(s, off_measurement_start, h.measurement_start);
  put_time(s, off_last_object_time, h.last_object_time);
  store_field<std::uint64_t>(s, off_tail_offset, h.tail_offset);
  store_field<std::uint32_t>(s, off_tail_length, h.tail_length);
  store_field<std::uint32_t>(s, off_final_length, h.final_length);
  store_field<std::uint32_t>(s, off_measurement_start_ns, h.measurement_start_ns);
  store_field<std::uint32_t>(s, off_last_object_time_ns, h.last_object_time_ns);
  return out;
}

std::array<std::byte, file_header_size> provisional_header(const raw_header& h) noexcept {
  raw_header p;  // the header length is written as 144 by serialise_file_header
  p.version_field = h.version_field;
  p.compression_level = h.compression_level;
  p.application_id = h.application_id;
  p.application_major = h.application_major;
  p.application_minor = h.application_minor;
  p.application_build = h.application_build;
  return serialise_file_header(p);
}

}  // namespace blfx::detail
