// What a BLF file's statistics header says about it (docs/format-notes.md,
// section 2), and what the reader derived. Every header field is reported as
// the file holds it. The file length, the uncompressed size and the object
// count are the writer's claims and are not trusted for reading; the start
// and last object times are not validated.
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
  // Derived by the reader, not read from the header.
  std::uint64_t actual_file_size;  // the file's size when it was opened
  bool closed;                     // the file length field (0x10) is not zero
  // The tail's status and check offset come here, between closed and
  // objects_read, once the reader reads the closing tail; objects_read
  // stays the last member.
  std::uint64_t objects_read;      // objects next() and skip() have passed so far
};

}  // namespace blfx

#endif
