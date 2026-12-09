// The inputs of the differential test against a licensed library (tests
// only): every object that test hands to the other library's read calls,
// in the files it builds from them, and the header time cases both writers
// are given. Synthetic bytes only, built here by hand; nothing in this file
// refers to the other library.
//
// The lists are kept here, apart from the differential test, so that the
// default build can check them (tests/unit/oracle_inputs_test.cpp): every
// object passes blfx's own object check for the C interface's sized read
// (docs/format-notes.md §18), since an object that fails it is one the
// reference library reads past (and, for type 118, corrupts its heap on);
// and every header time case compared with the Linux library lies where the
// two libraries' arithmetic agrees (docs/format-notes.md §3). The memory
// forms handed to the other library's write, and the alignment gaps a read
// comparison skips, are checked there too.
#ifndef BLFX_TESTS_SUPPORT_ORACLE_INPUTS_HPP
#define BLFX_TESTS_SUPPORT_ORACLE_INPUTS_HPP

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace blfx::test::oracle {

// A pointer member of an object's structure: where the pointer lies in the
// 64-bit structure, the offset and width of the length member that counts
// its part, and the bytes per counted unit in blfx's C interface (1, or
// wchar_t's size for type 118's text; the other library's width for that
// text is its expectations' library_width).
struct pointer_slot {
  std::size_t slot = 0;
  std::size_t length_at = 0;
  std::size_t length_width = 0;
  std::size_t unit = 1;
};

// `count` bytes of a structure from `at`.
struct byte_span {
  std::size_t at = 0;
  std::size_t count = 0;
};

// One object as a file holds it.
struct object_entry {
  std::string name;
  std::vector<std::byte> bytes;  // the object; its size field says bytes.size()
  std::size_t pad = 0;           // its type's inner pad (docs/format-notes.md §7)
  // The size of its structure on a 64-bit target (a fixed-size object's,
  // a CAN FD 64 object's: the whole structure; a 16- or 24-byte object
  // whose type is 86: that type's 56).
  std::size_t memory_size = 0;
  std::vector<pointer_slot> pointers;  // empty for every type whose structure holds none
  // The alignment gaps of that 64-bit structure: its bytes in no member and
  // no pointer slot (empty for every type whose structure holds no
  // pointer, read as it is stored). What a read leaves there is not
  // compared (docs/format-notes.md §18).
  std::vector<byte_span> gaps;
};

// An object in memory, as a caller hands it to the C interface's write
// (docs/format-notes.md §18): the structure in `storage`, the parts its
// pointer members name in `parts`.
struct memory_form {
  std::vector<std::uint64_t> storage;  // the structure, 8-byte aligned
  std::vector<std::vector<unsigned char>> parts;
  std::uint32_t size_field() const;  // the object size field, at +8
};

// The entry's structure: an object whose structure holds no pointer as its
// bytes, followed by zeros up to at least 32 bytes (so that a writer that
// reads +16 and +24 of a short object reads zeros there); otherwise the
// members before the first pointer, the parts behind the pointers (type
// 118's text in units of `wide_width` bytes, the width of the library the
// form is handed to), and the size field the one the reference writer
// takes (docs/format-notes.md §18): the object's size on disk for types 71,
// 78, 83, 92, 102, 120 to 123 and 128, else the 64-bit structure's size plus
// the parts' bytes in memory.
memory_form to_memory(const object_entry& e, int wide_width);

enum class file_kind {
  // One object of each type blfx has a typed struct for, and the CAN FD 64
  // objects in the full and the compact form; written by both libraries.
  every_type,
  // A type-118 object at one wide width (`wide_width`), between two CAN
  // messages; written by blfx only at the width of the reading library.
  wide_text,
  // [1 ms][case object][3 ms] (docs/format-notes.md §16): the timestamp peek
  // and the seek; `case_index` names the case object.
  timestamp_case,
  // Three 56-byte objects whose keys wrap (docs/format-notes.md §16).
  wrapping_seek,
  // 20000 CAN messages 1 ms apart: seeks with a progress callback, a cancel
  // and a pending peek, and the file whose writer fails part-way.
  seek_series,
};

struct file_entry {
  std::string name;
  file_kind kind = file_kind::every_type;
  std::vector<object_entry> objects;
  std::size_t case_index = 0;  // timestamp_case: the case object
  int wide_width = 0;          // wide_text: 2 or 4
};

// Every file of the differential test, in a fixed order. The only source of
// what the test hands to the other library's peek, read, skip and seek.
std::vector<file_entry> oracle_files();

// What the differential test expects of one version of the other library
// on one platform (docs/format-notes.md §14): the width of type 118's text
// in that library (in its files and in memory) and in blfx's C interface;
// the size field each one's read of the test's type-118 object returns (the
// 64-bit structure, 88 bytes, plus the texts' units at that side's width);
// whether a short object read after a timestamp peek is compared past its
// own bytes; whether the library knows the object types added in 2026; and
// whether it has BLSetMeasurementStartTime2.
struct library_expectations {
  int library_width = 0;
  int blfx_width = 0;
  std::size_t library_type118_size = 0;
  std::size_t blfx_type118_size = 0;
  bool compare_bytes_after_peek = false;
  bool knows_new_types = false;
  bool has_start_time_2 = false;
};

// The expectations for the library that writes `version_field` at file
// header 0x08 (5050600 or 5090200), on Linux or on Windows; none for any
// other value.
std::optional<library_expectations> expectations_for(std::uint32_t version_field, bool linux_library);

// Whether `type` is one of the object types added in 2026 (108, 134 and 136
// to 141), which a library that does not know them writes and reads as
// unknown objects.
bool added_in_2026(std::uint32_t type);

// The objects the differential test writes through both libraries and
// reads back, from `files` (oracle_files()): every type (those added in 2026
// only when the library knows them), then the type-118 file at the
// library's width, the only width it reads (docs/format-notes.md §14).
std::vector<object_entry> written_objects(const std::vector<file_entry>& files, const library_expectations& x);

// Whether `units` code units at `a` (`a_width` bytes each, little-endian)
// and at `b` (`b_width` bytes each) hold the same values: each unit is
// widened to 32 bits, so a 2-byte and a 4-byte text compare unit by unit.
// Reads exactly units x a_width bytes at `a` and units x b_width at `b`.
bool same_units(const unsigned char* a, int a_width, const unsigned char* b, int b_width, std::size_t units);

// The bytes of `e`'s read compared between the two libraries when the read
// follows a timestamp peek on that object: its structure's size; or, where
// the library leaves the bytes past an object shorter than its structure
// undefined there (observed on 16- and 24-byte objects), only the object's
// own bytes.
std::size_t bytes_compared_after_peek(const library_expectations& x, const object_entry& e);

// The targets of the seeks on a file (nanoseconds).
std::vector<std::uint64_t> seek_targets(const file_entry& file);

// The 16 bytes of a start time, as the C interface's SYSTEMTIME holds them.
struct start_time {
  std::uint16_t year = 0;
  std::uint16_t month = 0;
  std::uint16_t day_of_week = 0;
  std::uint16_t day = 0;
  std::uint16_t hour = 0;
  std::uint16_t minute = 0;
  std::uint16_t second = 0;
  std::uint16_t millisecond = 0;
};

// One header time case (docs/format-notes.md §3): a file with the start
// time set, a first 56-byte object at 1 ms (flags 2), then a last type-86
// object of `last_size` bytes with header version `header_version`, flags
// and raw timestamp (as far as its size reaches; a last object shorter than
// 32 bytes is handed to the other library inside a zeroed 32-byte buffer);
// or, with has_object false, no object at all.
struct header_time_case {
  std::string name;
  start_time start;
  bool has_object = true;
  std::uint32_t last_size = 56;
  std::uint16_t header_version = 1;
  std::uint32_t flags = 2;
  std::uint64_t raw = 0;
  // 0x38 compared with the Windows library's, with the Linux library's;
  // with neither when the case's exact time offset reaches 2^63 ns, where
  // the library's versions' Windows libraries can disagree.
  bool compare_windows = true;
  bool compare_linux = false;
  // has_object false only: blfx's own 0x38, asserted alone.
  start_time blfx_expected;
};

std::vector<header_time_case> header_time_cases();

// One start-time-2 case (docs/format-notes.md §2, §3): a file with
// BLSetMeasurementStartTime2(start, ns, valid, offset, dst), then
// BLSetMeasurementStartTime(start) when `old_setter_after`, then one type-86
// object of 56 bytes with `flags` and `raw`. The header's 0x24..0x37 and
// 0x58 are compared on both platforms; 0x38..0x47 and 0x5C with the Windows
// library, and with the Linux library when `compare_linux` (not for a start
// the Linux library normalises, format-notes §3). No case is closed with no
// object (the other library's value there is not determined by the file),
// and no case's start nanoseconds plus exact time offset reach 2^63 ns.
struct start_time_2_case {
  std::string name;
  start_time start;
  std::uint32_t ns = 0;
  std::uint8_t valid = 1;
  std::int16_t offset = 120;
  std::uint8_t dst = 0;
  bool old_setter_after = false;
  std::uint32_t flags = 2;
  std::uint64_t raw = 1000000;
  bool compare_linux = true;
};

std::vector<start_time_2_case> start_time_2_cases();

// The end-of-container seek file (docs/format-notes.md §16): 1020 CAN
// messages (type 86, 56 bytes, flags 2) at 1, 2, ... ms. Each writer
// flushes the stream (BL_FLUSH_STREAM) after the first
// end_of_container_flush_after of them, so data container A holds those
// (56000 bytes) and container B, the last data container, the other 20.
inline constexpr std::size_t end_of_container_flush_after = 1000;
std::vector<object_entry> end_of_container_series();

// 1000 application-text objects of source 0 (type 65; 768 of 132 bytes
// and 232 of 128, so they fill a container's 131072 bytes exactly), then
// exact_fill_cans CAN messages at 1, 2, ... ms with mID 0, 1, ...: the
// 1000th object, the first CAN, falls due for a seek index entry right
// after the full container (docs/format-notes.md §15).
inline constexpr std::size_t exact_fill_cans = 10;
std::vector<object_entry> exact_fill_series();

// 32 application-text objects of source 0 (type 65) of 4096 bytes each,
// which fill a container's 131072 bytes exactly (no pad: 4096 is a
// multiple of 4): a metadata document written right after them has its
// first chunk right after the full container (docs/format-notes.md §15).
std::vector<object_entry> document_fill_series();

// One edit of that file's first seek index entry: its key set to 500 ms and
// its place to container A or B with an object offset of the container's
// payload length (+ 1 when `past_end`). `followed`: the entry names an
// object (the first of the container after it), so a seek to 500.5 ms that
// starts at it lands on object 1000; every other one names none.
struct end_of_container_edit {
  std::string name;
  bool in_first = true;
  bool past_end = false;
  bool followed = false;
};

std::vector<end_of_container_edit> end_of_container_edits();

// A closed file's data containers, before 0x48 (all of them when 0x48 is
// 0): each one's file offset and its payload's length (stored, or as
// inflated). Empty when a container does not decode (blf_builder.hpp,
// walk_file()).
struct data_container {
  std::uint64_t offset = 0;
  std::uint64_t payload = 0;
};

std::vector<data_container> data_containers(const std::vector<std::byte>& file);

// `file`, a closed file whose tail region starts with a version-0 seek
// index object holding at least one entry (docs/format-notes.md §15), with
// that first entry's timestamp, container offset and object offset set as
// given. The tail region's containers are made again around the edited
// payload, cut where they were cut, each with its method (a zlib one
// compressed again, at level 6), and 0x50 and 0x10 set to the new lengths;
// the data and final regions are kept byte for byte. Empty for a file
// that is not of that form.
std::optional<std::vector<std::byte>> with_first_index_entry(const std::vector<std::byte>& file,
                                                             std::uint64_t timestamp, std::uint64_t container,
                                                             std::uint32_t offset);

// The containers and the objects of a closed file's tail region (0x48,
// 0x50) and final region (0x54), counted by walking the containers and
// framing the joined payloads by each object's size field, type-65 objects
// followed by their pad (docs/format-notes.md §7, §15). Empty when a
// container does not decode or the regions do not frame.
struct region_counts {
  std::size_t tail_containers = 0;
  std::size_t tail_objects = 0;
  std::size_t final_containers = 0;
  std::size_t final_objects = 0;
};

std::optional<region_counts> count_regions(const std::vector<std::byte>& file);

}  // namespace blfx::test::oracle

#endif
