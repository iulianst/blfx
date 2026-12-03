// What a BLF file's statistics header says about it (docs/format-notes.md,
// section 2). Every field is reported as the file holds it. The file length,
// the uncompressed size and the object count are the writer's claims and are
// not trusted for reading; the start and last object times are not validated.
#ifndef BLFX_FILE_INFO_HPP
#define BLFX_FILE_INFO_HPP

#include <blfx/system_time.hpp>

#include <cstdint>

namespace blfx {

struct file_info {
  std::uint32_t header_length, version_field;
  std::uint8_t application_id, compression_level, application_major, application_minor,
      application_build;
  std::uint64_t file_length, uncompressed_size;
  std::uint32_t object_count;
  system_time measurement_start, last_object_time;
  std::uint64_t tail_offset;
  std::uint32_t tail_length, final_length;
};

}  // namespace blfx

#endif
