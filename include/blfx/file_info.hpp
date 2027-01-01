/// @file
/// What a BLF file's statistics header says about it (docs/format-notes.md,
/// section 2), and what the reader derived. Every header field is reported as
/// the file holds it. The file length, the uncompressed size and the object
/// count are the writer's claims and are not trusted for reading; the start
/// and last object times are not validated. The tail fields (0x48, 0x50 and
/// 0x54) are a claim the reader checks before it uses it (tail_status,
/// docs/format-notes.md §15).
#ifndef BLFX_FILE_INFO_HPP
#define BLFX_FILE_INFO_HPP

#include <blfx/system_time.hpp>

#include <cstdint>
#include <optional>

namespace blfx {

/// What the reader made of the header's closing-tail claim: 0x48 the tail
/// region's offset, 0x50 its length and 0x54 the final region's length
/// (docs/format-notes.md §15). Each region is one or more containers, each
/// followed by its pad of osz mod 4 bytes, the lengths counting the pads;
/// the reference library cuts a region into containers of 131072 payload
/// bytes. A region's containers are walked from its start by their sizes
/// and pads alone (16 bytes read per container) and must take exactly its
/// length: a container that would end past it, a pad that would, a missing
/// pad, or any bytes at a step that are not a container header (all-zero
/// bytes too few for one included) refuse the region. The checks run in
/// this order; the first that fails is reported, and
/// file_info::tail_check_offset names the file offset concerned:
/// - none: 0x48 is zero, no tail is claimed. Offset 0.
/// - version_too_old: the version field (0x08) is below 4010600, the value
///   from which the reference reader uses 0x48. Offset 8, the field's own.
/// - offset_out_of_range: 0x48 is below the header length or past the end
///   of the file, or 0x48 + 0x50 is past it (or beyond 64 bits). Offset:
///   the value of 0x48.
/// - walk_failed: walking the container headers from the header length
///   towards 0x48 met bytes that are not a container header (or too few
///   for one, or a size below 32). Offset: where that header was looked for.
/// - not_a_boundary: the walk stepped past 0x48 without landing on it.
///   Offset: the container whose size and pad step past it.
/// - bad_tail_container: 0x50 is below 32 (a tail region holds at least one
///   container), or the containers from 0x48 do not take exactly 0x50 bytes
///   with their pads, or their payloads cannot be read under the reader's
///   caps (their payloads together at most the payload cap), or they hold
///   anything but whole objects of type 115 (none at all is accepted; an
///   object crossing the region's end refuses it, whatever follows; after
///   the last object up to 15 zero bytes are accepted, 16 or more refuse
///   it), or the
///   copies of its objects would need more than the payload cap, each
///   costing its size plus 128 bytes. Offset: the value of 0x48.
/// - size_mismatch: 0x48 + 0x50 + 0x54 is not the file's size, and neither
///   is 0x48 + 0x50 with 0x54 above 0. Offset: 0x48 + 0x50.
/// - bad_final_container: the containers from 0x48 + 0x50 do not take
///   exactly 0x54 bytes with their pads, cannot be read (their payloads
///   together at most the payload cap), hold anything but whole objects of
///   type 65 (an object crossing the region's end refuses it; after the
///   last object up to 15 zero bytes are accepted, 16 or more refuse it), or
///   the
///   region's copies and attributes would need more
///   than the payload cap, each attribute costing its object's size plus
///   128 + 128 bytes plus its text (its size minus 48, when above 48).
///   Offset: 0x48 + 0x50.
///
/// The costs are the same in every build, so a file and its options give
/// the same status everywhere. An error the source reports while the tail is
/// checked is not a status: open() fails with it, or the later walk's call
/// (below).
/// The walk towards 0x48 reads every container's header, so open() runs it
/// only when a later check fails (the walk's status then comes first, as the
/// order above says). When all the others pass, file_info::tail is valid or
/// final_container_missing from open() on, and turns to walk_failed or
/// not_a_boundary (and tail_check_offset with it) if the walk's steps then
/// fail: found by the read of the data as it takes the same steps, or
/// before that by the first reader::check_tail(), tail() or seek_time(), or
/// when an error ends the read, or at the read's end. An error the source
/// reports in that walk is returned by the call that made it, with these
/// exceptions: tail() is empty for that call; a read that an error ended
/// returns its own; and the read's end returns it once, only with
/// reader_options::return_tail_objects. The status then stays as it was
/// until a later call decides it (reader::check_tail()).
/// When every check passes: valid, or final_container_missing when 0x54 is
/// above 0 and the file ends at 0x48 + 0x50 (then there are no comment
/// attributes). Offset: the value of 0x48. Then the reader's next() reads
/// the data region before 0x48, and the objects from 0x48 on are kept in its
/// tail() (reader_options::return_tail_objects returns them from next() as
/// well, once the data region's read has ended). In every other case nothing
/// is dropped: the whole file is read, and the objects of a claimed tail
/// come back from next() as ordinary objects.
/// A claim that passed every check falls only when an object that starts before
/// 0x48 and runs past it comes back whole when read on past 0x48: its end
/// lies within the payload bytes of the tail and final regions (their
/// containers' payloads joined, in file order), which open() read. The rule is the same with return_tail_objects either way.
/// (A read that started at a seek-index entry never makes the claim fall
/// itself; reader::seek_time says how such a read is decided and ends.)
/// The reader then reads on to the file's end exactly as a read of the whole
/// file does, so that object comes back whole and everything after it as
/// data, the tail and final regions' objects included; rewind() reads
/// the whole file too. From then on the status is not_a_boundary with the
/// value of 0x48 as its offset, and tail() reports nothing. Anything else
/// before 0x48 (bytes that cannot start such an object, an object whose size
/// runs past those payload bytes, a source error past 0x48 before the fall
/// is recorded, which is when that object is framed with the payload at 0x48
/// loaded or read whole) leaves the claim standing: the data region's read
/// ends at 0x48 as a read of the region alone ends, with one exception. The
/// padding tolerance after the last object judges the positions before 0x48
/// over the bytes on both sides of it, where a read of the region alone sees
/// too few bytes to apply it: when fewer than seven bytes lie between the
/// last object and 0x48 and they hold the signature "LOBJ" (of a header cut
/// by 0x48) at one of the four positions after the object other than its
/// pad's end, with only zero bytes before it, that object carries
/// padding_anomaly and the read ends with errc::truncated at the signature,
/// not at the pad's end. Such a source error ends the read with that error,
/// in both recovery modes, and no position at or past 0x48 starts a data
/// object.
enum class tail_status {
  none,                     ///< 0x48 is zero: no tail is claimed
  valid,                    ///< every check passed (the walk maybe still to come, see above)
  final_container_missing,  ///< as valid, but 0x54 is above 0 and the file ends at 0x48 + 0x50
  version_too_old,          ///< the version field (0x08) is below 4010600
  offset_out_of_range,      ///< 0x48, or 0x48 + 0x50, lies outside the file
  not_a_boundary,           ///< the container walk stepped past 0x48, or a later read refuted the claim
  bad_tail_container,       ///< the tail region's containers or objects fail their checks
  bad_final_container,      ///< the final region's containers or objects fail their checks
  size_mismatch,            ///< 0x48 + 0x50 + 0x54 is not the file's size
  walk_failed               ///< the walk towards 0x48 met bytes that are not a container header
};

/// What a file's statistics header says, and what the reader derived (see
/// blfx/file_info.hpp).
struct file_info {
  std::uint32_t header_length,  ///< 0x04: the header length
      version_field;            ///< 0x08: the library version number
  std::uint8_t application_id,  ///< 0x0C: the application id
      compression_level,        ///< 0x0D: the compression level
      application_major,        ///< 0x0E: the application major number
      application_minor,        ///< 0x0F: the application minor number
      application_build;        ///< 0x24: the application build number
  std::uint64_t file_length,    ///< 0x10: the file length (the writer's claim, not trusted for reading)
      uncompressed_size;        ///< 0x18: the uncompressed size (the writer's claim, not trusted for reading)
  /// The object count (0x20): the writer's claim, not trusted for reading.
  std::uint32_t object_count;
  system_time measurement_start,  ///< 0x28: the measurement start time, as the file holds it; not validated
      last_object_time;           ///< 0x38: the last object time, as the file holds it; not validated
  /// 0x48: the tail region's offset (see tail_status).
  std::uint64_t tail_offset;
  std::uint32_t tail_length,  ///< 0x50: the tail region's length (see tail_status)
      final_length;           ///< 0x54: the final region's length (see tail_status)
  // Derived by the reader, not read from the header.
  std::uint64_t actual_file_size;   ///< the file's size when it was opened
  bool closed;                      ///< the file length field (0x10) is not zero
  tail_status tail;                 ///< what the reader made of the tail claim
  std::uint64_t tail_check_offset;  ///< the file offset `tail` names
  /// Objects next() and skip() have passed so far, a valid tail's objects
  /// (the tail and final regions', which return_tail_objects returns)
  /// excluded; once the claim is refuted they are data and count.
  std::uint64_t objects_read;
  // Header 0x58, 0x5C, 0x25 and 0x26 as the file holds them (zero in files
  // written by binlog 5.5.6 and by earlier blfx releases); not validated.
  std::uint32_t measurement_start_ns;  ///< 0x58: nanoseconds the start carries below its millisecond
  std::uint32_t last_object_time_ns;   ///< 0x5C: nanoseconds of the last object time below its millisecond
  std::uint8_t time_zone_flags;        ///< 0x25: bit 0 time zone valid, bit 1 daylight saving
  std::int16_t utc_offset_minutes;     ///< 0x26 (two bytes, 0x26 and 0x27): the UTC offset, signed, east positive
  /// Derived: present when bit 0 of 0x25 is set, then {0x26, bit 1 of 0x25};
  /// bits 2 to 7 of 0x25 are ignored.
  std::optional<time_zone_info> time_zone;
};

}  // namespace blfx

#endif
