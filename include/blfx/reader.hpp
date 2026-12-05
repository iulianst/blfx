// Reading a BLF file object by object.
//
// The reader opens a file, checks its statistics header, then frames the
// objects of the stream its log containers hold, in file order
// (docs/format-notes.md §4 to §7). Every size it reads from the file is
// checked before use and no buffer grows past reader_options' caps.
//
// Errors are values. An error from peek(), next() or skip() names the file
// offset of a container (a damaged container: that container; a damaged,
// cut or mis-sized object: the container the object starts in; bytes at
// the end too few for an object: the container they start in), the offset
// in the object stream, and the index of the object concerned (counted
// from the first object; after a seek_time() that started at a seek index
// entry, from that entry's object, with the stream offset counted from the
// start of that entry's container payload and the error flagged
// index_relative, until the next rewind() or seek). After errc::truncated,
// an I/O error, or any error in strict mode the reader is at its end (later
// calls return the end, after a valid tail's objects when
// reader_options::return_tail_objects asks for them). In recovery mode a
// damaged container or object is reported once and the next call goes on
// after it; the damaged object is not counted, so the next object read has
// the index the error named.
//
// Views from next() are valid until the next call of next(), skip(), peek(),
// seek_time() or rewind(), or the reader's move or destruction
// (blfx/object.hpp).
//
// The closing tail: a file closed by the reference library ends with a
// tail container of type-115 objects and a final container of comment
// attributes, located by the header's 0x48, 0x50 and 0x54. That location
// is a claim: open() checks it (file_info::tail, blfx/file_info.hpp) and
// uses it only when every check passes. Then next() stops before the tail
// (with return_tail_objects, it returns the tail's objects once the data
// region's read has ended) and tail() holds its objects and attributes;
// otherwise the whole file is read and nothing is dropped. A claim that
// open() accepted falls only when an object that starts before 0x48 and
// runs past it comes back whole when read on past 0x48 (blfx/file_info.hpp,
// tail_status; docs/format-notes.md §15).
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

// One comment attribute: a type-65 object of the final container whose
// text is `name NUL value NUL` in the writing library's wide characters,
// 2 or 4 bytes each (docs/format-notes.md §14, §15). `name` and `value`
// hold the units as the file holds them, terminators left out, and `width`
// says their size. A text whose width cannot be told, that lacks its two
// terminators, or that runs past its object is malformed: `name` then
// holds the raw text bytes the object holds (from +48, at most its text
// length), `value` is empty, `width` is 0, and every conversion below
// returns an empty string. A conversion replaces each invalid unit with
// one U+FFFD (blfx/wide_text.hpp).
struct comment_attribute {
  std::vector<std::byte> name, value;
  int width = 0;
  bool malformed = false;

  BLFX_API std::string name_utf8() const;
  BLFX_API std::string value_utf8() const;
  BLFX_API std::u16string name_utf16() const;
  BLFX_API std::u16string value_utf16() const;
  BLFX_API std::u32string name_utf32() const;
  BLFX_API std::u32string value_utf32() const;
};

// What open() kept from a valid closing tail (empty otherwise): the tail
// container's type-115 objects in file order, owned copies carrying the
// anomalies next() would give them, and the comment attributes in file
// order (the reference library lists them in the reverse order of
// setting). Reading it reads no file bytes and invalidates no view. When a
// later read refutes the claim (file_info::tail turns not_a_boundary), both
// lists read empty from then on; the copies themselves stay where they
// are until the reader is destroyed, so a span or reference taken from
// them before stays valid.
class BLFX_API tail_info {
public:
  std::span<const object> objects() const noexcept;
  // Whether a seek index was decoded from the tail's objects: at least one
  // type-115 object of object version 0 has the observed index layout
  // (docs/format-notes.md §15). The index itself is not exposed; it serves
  // reader::seek_time(). False once the claim is refuted; an index that
  // misled once and is no longer used still counts as decoded.
  bool index_decoded() const noexcept;
  std::span<const comment_attribute> comment_attributes() const noexcept;

private:
  friend struct detail::tail_access;
  std::vector<object> objects_;
  std::vector<comment_attribute> attributes_;
  bool index_decoded_ = false;
  bool dropped_ = false;  // the claim was refuted after open()
};

class BLFX_API reader {
public:
  static result<reader> open(const std::filesystem::path& path, reader_options options = {});
  // Reads from `source` (a memory source, or a caller's own). A null source
  // is errc::invalid_argument.
  static result<reader> open(std::unique_ptr<byte_source> source, reader_options options = {});

  // A move invalidates every view taken from the moved-from reader; the
  // moved-from reader then reports errc::invalid_state.
  reader(reader&& other) noexcept;
  reader& operator=(reader&& other) noexcept;
  reader(const reader&) = delete;
  reader& operator=(const reader&) = delete;
  ~reader();

  // The statistics header's fields, the file's actual size, whether it was
  // closed (its file length field is not zero), what the reader made of the
  // tail claim (set by open(); a read that refutes the claim turns it to
  // not_a_boundary), and how many objects next() and skip() have passed so
  // far, a valid tail's objects excluded (blfx/file_info.hpp). Reads no file
  // bytes and invalidates no view.
  const file_info& info() const noexcept;

  // The next object's header, without moving on: calling it again gives the
  // same header. Empty at the end.
  result<std::optional<object_header>> peek();
  // The next object, then moves past it. Empty at the end.
  result<std::optional<object_view>> next();
  // Moves past the next object without handing out its bytes. False at the
  // end.
  result<bool> skip();
  // Positions the reader before the first object, in the order next()
  // returns them, whose seek key is at or after `ns`: true when positioned
  // before an object (the next peek() and next() give it), false when there
  // is none (the next next() gives the end). The seek key is the object's
  // raw timestamp as nanoseconds, multiplied by 10000 when bit 0 of its
  // flags is set (10-microsecond units) and then taken modulo 2^64; the
  // header version is ignored. So an object whose product overflows has the
  // wrapped key, while its object_header::timestamp_ns() is empty. An object
  // shorter than 32 bytes has no key and is never the target: the reader
  // lands on the next object with a key (docs/format-notes.md §16). Objects
  // are compared in file order; timestamps are not assumed sorted.
  //
  // The object found is read whole before the seek returns, and kept for
  // the next peek() and next(), which give it without reading it again. When
  // it cannot be read whole (its bytes run into a damaged container, or past
  // the end), strict mode returns that error, the reader left as next()
  // leaves it after returning the same error; recovery mode passes the
  // damage over, as below, and goes on to the next object with a key.
  //
  // With a decoded seek index the scan may start at a verified index entry
  // instead of the first object. The result is the exact scan's for a file
  // whose keys do not decrease and whose index entries name objects of the
  // file's object stream (where a read from the first object frames an
  // object). The checks an entry passes cannot prove the latter: an entry
  // that names bytes inside another object's body passes them, and the seek
  // may then land on an object that body holds; damage a recovery-mode read
  // passes over can do the same to an honest entry (a corrupt size field
  // whose object takes in the entry's). In a file where an earlier object's
  // key is later than the target, the index may skip it.
  // seek_options::exact always scans from the first object, and gives the
  // file-order result whatever the index holds. An index that misleads once
  // is not used again.
  //
  // A valid tail's objects are compared only when next() would return them
  // (reader_options::return_tail_objects); a tail claim that falls during a
  // scan from the first object falls as it would during next(), and a seek
  // after that compares the whole file. A read that started at an index
  // entry never makes the claim fall itself: when the seek's scan meets an
  // object that would, the index is not used again and the seek is made
  // from the first object; when a later peek(), next() or skip() meets one,
  // a read from the first object decides: if it makes the claim fall too,
  // the read goes on as a read of the whole file; otherwise the index is not
  // used again and the read ends there (errc::truncated, index_relative),
  // nothing past the tail's offset handed out, the claim and tail() kept.
  //
  // Every outcome drops a pending peek() and invalidates every view. Objects
  // passed over are not counted in objects_read. An error after which the
  // reader is at its end (see above) is returned. In recovery mode an error
  // after which the read goes on (a damaged container or object) is passed
  // over, unreported, and the seek goes on after it: a seek that reported
  // it would meet the same damage again on every retry and never land. A
  // throw (an allocation failure, or one from a caller's byte_source) leaves
  // the reader where it was before the call, a pending peek() or skip()
  // included, except that views are invalidated; what the seek verified of
  // the index is kept.
  result<bool> seek_time(std::uint64_t ns, seek_options options = {});
  // Back to the first object. objects_read keeps counting.
  result<void> rewind();
  // The closing tail open() found valid: its objects and comment
  // attributes (empty when file_info::tail is neither valid nor
  // final_container_missing, which includes a claim refuted after open(),
  // and for a moved-from reader). Only what open() kept: reads no file
  // bytes, and invalidates no view nor anything it returned before.
  const tail_info& tail();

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
