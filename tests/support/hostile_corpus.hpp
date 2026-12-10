// blfx's hostile inputs as labelled files (tests only, public API and the
// hand assembler): the file-shaped cases of the hostile suites, each with
// its defect class and the outcome expected from the C interface, the C++
// reader in strict mode and the C++ reader in recovery mode. The program
// blfx_hostile_corpus writes them into a directory with a manifest
// (manifest.tsv), for comparing readers on the same files; the unit test
// hostile_corpus_test.cpp writes them the same way and checks every row
// against blfx itself.
//
// Each expected outcome is worked out from how the file is built and from
// the rule it tests (docs/format-notes.md and README.md "Differences from
// binlog", cited per row in `ruling`), never from what a reader returned.
//
// Outcomes are lists of key=value tokens separated by ';':
//   C++ (strict and recovery):
//     open=ok | open=<errc>           reader::open(path, options)
//     objects=N                       objects next() returned
//     flagged=N                       of those, how many carry an anomaly:
//                                     the view's own anomalies() or those of
//                                     blfx::visit()'s typed decode (an opaque
//                                     visit's typed_decode_failed included)
//     flags=-|<flag>,<flag>...        the object_flags set on any object,
//                                     by name, sorted
//     errors=none | <errc>,<errc>...  the errors next() returned, in order
//                                     (strict: at most one, the last call)
//     tail=<tail_status>              file_info::tail after the read
//     attrs=-|name:value|...          tail().comment_attributes() in order,
//                                     ASCII, a malformed one as #malformed
//     docs=-|length:type[!]|...       for_each_metadata's documents in
//                                     order ('!' marks one flagged malformed)
//     doc_count=N                     the number of those documents
//     doc_error=none|<errc>           for_each_metadata's result
//     wide=fffd|clean                 a type-118 text converted to UTF-16
//                                     holds U+FFFD, or none does
//     seek=none|ns:<t>|error:<errc>   where seek_time(120.5 ms) lands: the
//                                     raw timestamp of the object it
//                                     positions before
//     seek_exact=...                  the same for seek_time(t, exact)
//   C:
//     create=ok | create=fails        BLCreateFile(path, GENERIC_READ)
//     objects=N                       BLReadObjectSecure calls returning 1
//                                     after a BLPeekObject returning 1
//     failed_reads=N                  reads returning 0 on a peeked object;
//                                     each is followed by a BLSkipObject
//     failed_skips=N                  of those skips, how many returned 0
//     attrs=..., attr_count=N         BLGetNumCommentAttributes and the
//                                     names and values by index, as above
//     docs=..., doc_count=N           BLEnumMetadata's callbacks (C has no
//                                     malformed flag)
//     wide=q31@W                      a type-118 text of a file stored in
//                                     W-byte units reads as format-notes §14 says: with
//                                     U+FFFD for an invalid unit when
//                                     wchar_t is not W bytes wide, the
//                                     units as stored when it is
//     seek=none|ns:<t>                where BLSeekTime(120.5 ms) lands: the
//                                     raw timestamp of the object announced
// Every key a row gives is checked; a row gives at least open (create),
// and when that succeeds objects, flagged, errors and tail (objects,
// failed_reads and failed_skips).
//
// Not ported (no file, or a file too large for a test corpus): the CAN FD
// 64, CAN XL, Ethernet, MOST and TPDiag variable-length and over-maximum
// cases and the C pointer-read wrap cases (variable_length uses types 118,
// 65, 9, 72 and 92, over_maximum types 86 and 1); a compressed container
// input above 2 x cap + 1024 bytes (a file over 32 MiB); a stored payload
// above 16 MiB; a 2^24-byte document chain; a tail region of 1000
// containers inflating 16 MiB each; the metadata work-meter rows; the
// writer's sink-failure rows and the io, EINTR and allocation tests (they
// leave no file to read).
#ifndef BLFX_TESTS_SUPPORT_HOSTILE_CORPUS_HPP
#define BLFX_TESTS_SUPPORT_HOSTILE_CORPUS_HPP

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace blfx::test::hostile {

// The seek target of the rows with a seek key (ns): 120.5 ms.
inline constexpr std::uint64_t seek_target_ns = 120500000;

struct corpus_row {
  std::string id;            // the file is <id>.blf
  std::string defect_class;  // one of defect_classes()
  std::string ruling;        // where the expected outcome comes from
  std::string source;        // the hostile suite case the file comes from
  std::string c;             // expected through the C interface
  std::string strict;        // expected through the C++ reader, strict mode
  std::string recover;       // expected through the C++ reader, recovery mode
  // A note: where the class rule of the hostile-input comparison and the format notes
  // disagree on this row (the expected outcome follows the format notes).
  std::string note;
  std::function<std::vector<std::byte>()> make;
};

// The defect classes of the hostile-input comparison, in its order,
// then "well_formed" (files with no defect, the controls) and the two
// classes the table lacks for the closing tail's contents ("metadata",
// "comment_attributes").
const std::vector<std::string>& defect_classes();

// Every row, in manifest order.
const std::vector<corpus_row>& rows();

// Writes <dir>/<id>.blf for every row (or only the rows `select` accepts) and
// <dir>/manifest.tsv (one header line, then one line per row written: id,
// file, defect_class, c, strict, recover, ruling, source, note,
// tab-separated, ASCII). Creates `dir` when needed.
// Returns the number of rows written; throws std::runtime_error when a file
// cannot be written.
std::size_t write_corpus(const std::filesystem::path& dir,
                         const std::function<bool(const corpus_row&)>& select = {});

// One line of manifest.tsv.
struct manifest_row {
  std::string id, file, defect_class, c, strict, recover, ruling, source, note;
};

// Reads manifest.tsv; throws std::runtime_error when it is malformed.
std::vector<manifest_row> read_manifest(const std::filesystem::path& file);

// An outcome's tokens; throws std::runtime_error for a token without '='
// or a key given twice.
std::map<std::string, std::string> parse_outcome(std::string_view tokens);

}  // namespace blfx::test::hostile

#endif
