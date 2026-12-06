// Options for reading and writing a BLF file.
//
// Reading: the two caps bound every allocation blfx sizes from a file: no
// object buffer grows past max_object_size and no container payload, stored
// or decompressed, past max_container_payload. A file that needs more is
// refused, never read partly. The recovery mode decides what happens after a
// damaged container or object: strict stops there, recover skips it and
// reports the skip as an error before reading on.
//
// Writing: see blfx/writer.hpp.
#ifndef BLFX_OPTIONS_HPP
#define BLFX_OPTIONS_HPP

#include <blfx/system_time.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>

namespace blfx {

enum class recovery_mode { strict, recover };

// How reader::seek_time() finds its object. exact = true scans from the
// first object for any file, never starting at a seek index entry: the
// index's shortcut lands on the first object at or after the target only
// for an index written as the reference library writes one (each entry
// the largest key up to the object it names, an object of the file's
// object stream), which the reader's checks of an entry cannot prove (an
// entry naming bytes inside another object's body passes them). exact
// gives the file-order result from an index that is not trusted
// (blfx/reader.hpp).
struct seek_options {
  bool exact = false;
};

struct reader_options {
  std::size_t max_object_size = 64u << 20;         // largest object read, in bytes
  std::size_t max_container_payload = 16u << 20;   // largest container payload, in bytes
  recovery_mode recovery = recovery_mode::strict;  // what a damaged container or object does
  // true: a valid closing tail's objects (the tail container's type-115
  // objects, then the final container's attribute objects) are returned by
  // next() too, after the data. The data region is read exactly as without
  // the option: the same objects, flags and errors, and the claim falls by
  // the same rule (blfx/file_info.hpp, tail_status). Once that read has
  // ended, cleanly or with the error that ends it, next(), peek() and
  // skip() go on with those objects in file order, as tail() holds them
  // (docs/format-notes.md §15); objects_read does not count them, and
  // rewind() returns them again after the data. A claim that falls returns
  // them as data instead.
  bool return_tail_objects = false;
};

// What writer::flush() does, as bits (the C interface's flush flags): bit 0
// writes the current container now, so that the next object starts a new
// one; bit 1 flushes the sink (a file's buffers to the operating system).
enum class flush_mode : unsigned { container = 1, file = 2, both = 3 };

// The form a CAN FD 64 message or error frame is written in: full, the whole
// C structure (data zero-filled to 64 bytes, the extension block at the
// structure's place when there is one); compact, the data followed directly
// by the extension block, as real logs hold them (docs/format-notes.md §13).
enum class fd64_form { full, compact };

// How a typed struct is encoded (its encoded_size() and encode_to());
// writer::write(const T&) takes both values from its writer_options.
struct encode_options {
  int wide_char_width = 2;                  // bytes per wide character written: 2 or 4
  fd64_form can_fd_form = fd64_form::full;  // the CAN FD 64 form written
};

struct writer_options {
  // 0 stores the containers' payloads; 1 to 9 compress them with zlib at
  // that level; a higher level acts as 9. A negative level is refused.
  int compression_level = 6;
  // The header's library version number (0x08). The default is a value the
  // observed reference library wrote, kept as a compatibility value so that
  // readers which look at it accept blfx's files; it does not claim that
  // library wrote the file.
  std::uint32_t version_field = 5050600;
  std::uint8_t application_id = 0, application_major = 0, application_minor = 0, application_build = 0;
  // Written to the header as given (0x28), and the base of the last object
  // time (0x38). Without one both stay zero.
  std::optional<system_time> measurement_start;
  int wide_char_width = 2;                      // bytes per wide character written: 2 or 4
  fd64_form can_fd_form = fd64_form::full;
  // Writes type-10 objects (log containers) as ordinary objects instead of
  // refusing them. The reference reader stops reading at such an object.
  bool allow_container_objects = false;
};

}  // namespace blfx

#endif
