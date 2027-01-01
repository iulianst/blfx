/// @file
/// Reading a BLF file object by object.
///
/// The reader opens a file, checks its statistics header, then frames the
/// objects of the stream its log containers hold, in file order
/// (docs/format-notes.md §4 to §7). Every size it reads from the file is
/// checked before use and no buffer grows past reader_options' caps.
///
/// Errors are values. An error from peek(), next() or skip() names the file
/// offset of a container (a damaged container: that container; a damaged,
/// cut or mis-sized object: the container the object starts in; bytes at
/// the end too few for an object: the container they start in), the offset
/// in the object stream, and the index of the object concerned (counted
/// from the first object; after a seek_time() that started at a seek index
/// entry, from that entry's object, with the stream offset counted from the
/// start of that entry's container payload and the error flagged
/// index_relative, until the next rewind() or seek). After errc::truncated,
/// an I/O error, or any error in strict mode the reader is at its end (later
/// calls return the end, after a valid tail's objects when
/// reader_options::return_tail_objects asks for them). In recovery mode a
/// damaged container or object is reported once and the next call goes on
/// after it; the damaged object is not counted, so the next object read has
/// the index the error named.
///
/// Exceptions: std::bad_alloc, and anything a caller's byte_source throws
/// (blfx/io.hpp), propagate out of the call, and every view taken before the
/// call is invalidated. Beyond that:
/// - next() and peek() leave the reader as it was before the call, except
///   that a skip() left pending (below) which the call finished before the
///   throw stays finished, and that what the call learnt about the file
///   stays learnt (a tail claim it refuted stays refuted, as for
///   seek_time()): the same call made again gives what it would have given
///   without the throw, no object lost or read twice;
/// - seek_time() leaves the reader as it was (see seek_time());
/// - skip() is not undone: it stays pending. The next peek() or next()
///   finishes it first, then does its own work; the next skip() finishes it
///   and passes over nothing more. Either way one object is passed over, not
///   two. A seek_time() that returns, or a rewind() that succeeds, drops it
///   with the rest of the position;
/// - tail() and check_tail() leave the reader as it was;
/// - rewind() leaves the reader as it was: the new position is built before
///   the old one is replaced;
/// - open() destroys the source it was given, as when it returns an error.
///
/// Views from next() are valid until the next call of next(), skip(), peek(),
/// seek_time() or rewind(), or the reader's move or destruction
/// (blfx/object.hpp).
///
/// The closing tail: a file closed by the reference library ends with a
/// tail region of type-115 objects and a final region of comment
/// attributes (each one or more containers), located by the header's 0x48, 0x50 and 0x54. That location
/// is a claim: it is checked (file_info::tail, blfx/file_info.hpp) and
/// used only when every check passes. open() checks all but one thing, which
/// would take a read per container: whether the tail's offset is where a
/// container ends. The read of the data tells that when it gets there; a
/// read that ends sooner with an error (before it returns it), seek_time(),
/// tail() and check_tail() find it out first. The objects, their errors and
/// the tail are those of a check made by open(). Only an error of the source
/// while that is found out comes later: from the call that needed the
/// answer. With reader_options::return_tail_objects, a read that reaches its
/// end without the answer looks for it there: such an error is returned once,
/// and then the end, without the tail's objects. Without the option it is not
/// returned; check_tail() tells it. With a valid claim next() stops before the tail
/// (with return_tail_objects, it returns the tail's objects once the data
/// region's read has ended) and tail() holds its objects and attributes;
/// otherwise the whole file is read and nothing is dropped. A claim that
/// passed every check falls only when an object that starts before 0x48 and
/// runs past it comes back whole when read on past 0x48 (blfx/file_info.hpp,
/// tail_status; docs/format-notes.md §15).
#ifndef BLFX_READER_HPP
#define BLFX_READER_HPP

#include <blfx/error.hpp>
#include <blfx/export.hpp>
#include <blfx/file_info.hpp>
#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/object_header.hpp>
#include <blfx/options.hpp>

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#ifdef _MSC_VER
// Exported classes have standard-library members (C4251); see error.hpp.
#pragma warning(push)
#pragma warning(disable : 4251 4275)
#endif

namespace blfx {

namespace detail {
struct tail_access;
struct reader_access;
}

/// One comment attribute: a type-65 object of the final region whose
/// text is `name NUL value NUL` in the writing library's wide characters,
/// 2 or 4 bytes each (docs/format-notes.md §14, §15). `name` and `value`
/// hold the units as the file holds them, terminators left out, and `width`
/// says their size. A text whose width cannot be told, that lacks its two
/// terminators, or that runs past its object is malformed: `name` then
/// holds the raw text bytes the object holds (from +48, at most its text
/// length), `value` is empty, `width` is 0, and every conversion below
/// returns an empty string. A conversion replaces each invalid unit with
/// one U+FFFD (blfx/wide_text.hpp).
struct comment_attribute {
  std::vector<std::byte> name,  ///< the name's units as the file holds them, terminator left out (see above)
      value;                    ///< the value's units as the file holds them, terminator left out (see above)
  int width = 0;  ///< 2 or 4: the bytes per unit; 0 for a malformed text
  bool malformed = false;  ///< the text is malformed (see above)

  /// The name as UTF-8 (empty when malformed).
  BLFX_API std::string name_utf8() const;
  /// The value as UTF-8 (empty when malformed).
  BLFX_API std::string value_utf8() const;
  /// The name as UTF-16 (empty when malformed).
  BLFX_API std::u16string name_utf16() const;
  /// The value as UTF-16 (empty when malformed).
  BLFX_API std::u16string value_utf16() const;
  /// The name as UTF-32 (empty when malformed).
  BLFX_API std::u32string name_utf32() const;
  /// The value as UTF-32 (empty when malformed).
  BLFX_API std::u32string value_utf32() const;
};

/// What a valid closing tail holds (empty otherwise), as open() read it: the
/// tail region's type-115 objects in file order, owned copies carrying the
/// anomalies next() would give them, and the comment attributes sorted by
/// name, one per name, malformed ones after them, in file order
/// (comment_attributes() below). Reading it reads no file bytes and
/// invalidates no view. When a later read refutes the claim
/// (file_info::tail turns not_a_boundary), both lists read empty from then
/// on; the copies themselves stay where they are until the reader is
/// destroyed, so a span or reference taken from them before stays valid.
class BLFX_API tail_info {
public:
  /// The tail region's type-115 objects, owned copies, in file order (see
  /// above).
  std::span<const object> objects() const noexcept;
  /// Whether a seek index was decoded from the tail's objects: the first
  /// version-0 type-115 object has the observed layout of the index's first
  /// object, and the index objects hold at most 65536 entries in all (an
  /// index of more is not used); a later index object off its layout only
  /// holds no entries, and index objects after the 65536th looked at are
  /// ignored, the list up to there still used (docs/format-notes.md §15).
  /// The index itself is not exposed; it serves reader::seek_time(). False
  /// once the claim is refuted; an index that is no longer used still counts
  /// as decoded.
  bool index_decoded() const noexcept;
  /// Whether the tail's version-1 type-115 objects list at least one
  /// metadata document (blfx/metadata.hpp: for_each_metadata then follows
  /// the list). False once the claim is refuted.
  bool metadata_index_decoded() const noexcept;
  /// The final region's comment attributes as the reference library lists
  /// them: in ascending order of the name's UTF-16 code units (a name held
  /// in 4-byte units compared as its UTF-16 form), one per name (of objects
  /// with the same name, the later in the file is kept); malformed ones,
  /// and 4-byte names holding a unit of surrogate value or above U+10FFFF,
  /// after them in file order (docs/format-notes.md §15).
  std::span<const comment_attribute> comment_attributes() const noexcept;

private:
  friend struct detail::tail_access;
  std::vector<object> objects_;
  std::vector<comment_attribute> attributes_;
  bool index_decoded_ = false;
  bool metadata_index_decoded_ = false;
  bool dropped_ = false;  // the claim was refuted after open()
};

/// Reads a BLF file object by object (see blfx/reader.hpp).
///
/// Threads: the calls that change a reader (every non-const member
/// function, tail() included, and its move or destruction) must not run at
/// the same time as each other or as any other call on the same reader, on
/// any threads; const calls such as info() may run at the same time as each
/// other. Builds with BLFX_DEBUG_VIEWS stop the program when a call that
/// changes a reader, or its move or destruction, starts while such a call
/// runs on another thread. Moving from, assigning to or destroying a reader
/// from a callback of its own source, during one of its calls, is forbidden
/// too: the call would go on through a reader that is gone (builds with
/// BLFX_DEBUG_VIEWS stop the program).
class BLFX_API reader {
public:
  /// Opens the file at `path` and checks its statistics header and its
  /// closing tail claim.
  static result<reader> open(const std::filesystem::path& path, reader_options options = {});
  /// Reads from `source` (a memory source, or a caller's own). A null source
  /// is errc::invalid_argument. On an error or an exception the source is
  /// destroyed (see the top of this file).
  static result<reader> open(std::unique_ptr<byte_source> source, reader_options options = {});

  /// A move invalidates every view taken from the moved-from reader; the
  /// moved-from reader then reports errc::invalid_state. Moving from,
  /// assigning to or destroying a reader from its own source's callback is
  /// forbidden (see the class comment).
  reader(reader&& other) noexcept;
  /// Every view taken from `other` or from this reader is invalidated;
  /// `other` then reports errc::invalid_state, as after the move constructor.
  reader& operator=(reader&& other) noexcept;
  /// A reader is not copyable.
  reader(const reader&) = delete;
  /// A reader is not copy-assignable.
  reader& operator=(const reader&) = delete;
  /// Destroys the reader and the source it owns; every view taken from it is invalidated.
  ~reader();

  /// The statistics header's fields, the file's actual size, whether it was
  /// closed (its file length field is not zero), what the reader made of the
  /// tail claim (set by open(), whose valid and final_container_missing can
  /// still turn to walk_failed or not_a_boundary until the claim is decided:
  /// check_tail(); a read that refutes the claim turns it to
  /// not_a_boundary), and how many objects next() and skip() have passed so
  /// far, a valid tail's objects excluded (blfx/file_info.hpp). Reads no file
  /// bytes and invalidates no view.
  const file_info& info() const noexcept;

  /// The next object's header, without moving on: calling it again gives the
  /// same header. Empty at the end.
  result<std::optional<object_header>> peek();
  /// The next object, then moves past it. Empty at the end.
  result<std::optional<object_view>> next();
  /// Moves past the next object without handing out its bytes. False at the
  /// end.
  result<bool> skip();
  /// Positions the reader before the first object, in the order next()
  /// returns them, whose seek key is at or after `ns`: true when positioned
  /// before an object (the next peek() and next() give it), false when there
  /// is none (the next next() gives the end). The seek key is the object's
  /// raw timestamp as nanoseconds, multiplied by 10000 when bit 0 of its
  /// flags is set (10-microsecond units) and then taken modulo 2^64; the
  /// header version is ignored. So an object whose product overflows has the
  /// wrapped key, while its object_header::timestamp_ns() is empty. An object
  /// shorter than 32 bytes has no key and is never the target: the reader
  /// lands on the next object with a key (docs/format-notes.md §16). Objects
  /// are compared in file order; timestamps are not assumed sorted.
  ///
  /// The object found is read whole before the seek returns, and kept for
  /// the next peek() and next(), which give it without reading it again. When
  /// it cannot be read whole (its bytes run into a damaged container, or past
  /// the end), strict mode returns that error, the reader left as next()
  /// leaves it after returning the same error; recovery mode passes the
  /// damage over, as below, and goes on to the next object with a key.
  ///
  /// With a decoded seek index the scan may start at an index entry instead
  /// of the first object: the entry before the first one whose timestamp is
  /// at or after the target (the last entry when none is; the first object
  /// when the first entry already is), the reference library's rule, once
  /// that entry has passed its checks against the file. The result is the
  /// exact scan's for an index whose entries each hold the largest key of
  /// the objects up to and including the one they name, as the reference
  /// library writes them, and name objects of the file's object stream
  /// (where a read from the first object frames an object), whether or not
  /// keys decrease. The checks cannot prove either: an entry is followed as
  /// written, and one that names another readable object, bytes inside
  /// another object's body, or holds a smaller time can make the seek land
  /// elsewhere; damage a recovery-mode read passes over can do the same to
  /// an honest entry (a corrupt size field whose object takes in the
  /// entry's). seek_options::exact always scans from the first object, and
  /// gives the file-order result whatever the index holds. An entry that
  /// fails its checks is never used: a seek that picks it scans from the
  /// first object; the other entries stay in use.
  ///
  /// A tail claim still undecided is decided first, as check_tail() does.
  /// A valid tail's objects are compared only when next() would return them
  /// (reader_options::return_tail_objects); a tail claim that falls during a
  /// scan from the first object falls as it would during next(), and a seek
  /// after that compares the whole file. A read that started at an index
  /// entry never makes the claim fall itself: when the seek's scan meets an
  /// object that would, the index is not used again and the seek is made
  /// from the first object; when a later peek(), next() or skip() meets one,
  /// a read from the first object decides: if it makes the claim fall too,
  /// the read goes on as a read of the whole file; otherwise the index is not
  /// used again and the read ends there (errc::truncated, index_relative),
  /// nothing past the tail's offset handed out, the claim and tail() kept.
  ///
  /// Every outcome drops a pending peek() and invalidates every view. Objects
  /// passed over are not counted in objects_read. An error after which the
  /// reader is at its end (see above) is returned. In recovery mode an error
  /// after which the read goes on (a damaged container or object) is passed
  /// over, unreported, and the seek goes on after it: a seek that reported
  /// it would meet the same damage again on every retry and never land. A
  /// throw (an allocation failure, or one from a caller's byte_source) leaves
  /// the reader where it was before the call, a pending peek() or skip()
  /// included, except that views are invalidated; what the seek verified of
  /// the index is kept.
  result<bool> seek_time(std::uint64_t ns, seek_options options = {});
  /// Back to the first object. objects_read keeps counting.
  result<void> rewind();
  /// The valid closing tail: its objects and comment attributes (empty when
  /// file_info::tail is neither valid nor final_container_missing, which
  /// includes a claim refuted after open(), and for a moved-from reader).
  /// Gives what open() kept, once check_tail() has decided the claim: the
  /// first call may read one header per container, later ones read no file
  /// bytes. An error the source reports during that leaves the tail it
  /// returns empty for this call; check_tail() returns it. Invalidates no
  /// view nor anything it returned before. An exception the source throws
  /// passes through.
  const tail_info& tail();
  /// Decides the tail claim now, when open() left that to the read
  /// (file_info::tail): reads the first bytes of each container from the
  /// file header to the tail's offset, in a file of many containers the
  /// slowest step of opening it. Afterwards info().tail is what the checks
  /// say of the file; only an object that runs past the tail's offset can
  /// still refute it. Does nothing when the claim is decided already or there
  /// is none. Invalidates no view and keeps the reader's position. Returns
  /// only an error the source reported, the claim then left undecided, or
  /// errc::invalid_state for a moved-from reader.
  result<void> check_tail();

private:
  friend struct detail::reader_access;
  struct impl;
  explicit reader(std::unique_ptr<impl> state) noexcept;
  std::unique_ptr<impl> impl_;
};

}  // namespace blfx

#ifdef _MSC_VER
#pragma warning(pop)
#endif

#endif
