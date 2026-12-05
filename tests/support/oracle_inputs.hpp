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
// two libraries' arithmetic agrees (docs/format-notes.md §3).
#ifndef BLFX_TESTS_SUPPORT_ORACLE_INPUTS_HPP
#define BLFX_TESTS_SUPPORT_ORACLE_INPUTS_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace blfx::test::oracle {

// A pointer member of an object's structure: where the pointer lies in the
// 64-bit structure, the offset and width of the length member that counts
// its part, and the bytes per counted unit in memory (1, or wchar_t's size
// for type 118's text).
struct pointer_slot {
  std::size_t slot = 0;
  std::size_t length_at = 0;
  std::size_t length_width = 0;
  std::size_t unit = 1;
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
};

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

// The objects the differential test writes through both libraries and
// reads back, from `files` (oracle_files()): every type, then the type-118
// file at this platform's wchar_t width, the only width the platform's
// library reads (docs/format-notes.md §14).
std::vector<object_entry> written_objects(const std::vector<file_entry>& files);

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
  bool compare_windows = true;  // 0x38 compared with the Windows library's
  bool compare_linux = false;   // 0x38 compared with the Linux library's
  // has_object false only: blfx's own 0x38, asserted alone.
  start_time blfx_expected;
};

std::vector<header_time_case> header_time_cases();

}  // namespace blfx::test::oracle

#endif
