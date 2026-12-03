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
// from the start of the stream or the last rewind()). After errc::truncated,
// an I/O error, or any error in strict mode the reader is at its end (later
// calls return the end). In recovery mode a damaged container or object is
// reported once and the next call goes on after it; the damaged object is
// not counted, so the next object read has the index the error named.
//
// Views from next() are valid until the next call of next(), skip(), peek()
// or rewind(), or the reader's move or destruction (blfx/object.hpp).
#ifndef BLFX_READER_HPP
#define BLFX_READER_HPP

#include <blfx/error.hpp>
#include <blfx/export.hpp>
#include <blfx/file_info.hpp>
#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/object_header.hpp>
#include <blfx/options.hpp>

#include <filesystem>
#include <memory>
#include <optional>

#ifdef _MSC_VER
// Exported classes have standard-library members (C4251); see error.hpp.
#pragma warning(push)
#pragma warning(disable : 4251 4275)
#endif

namespace blfx {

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
  // closed (its file length field is not zero), and how many objects next()
  // and skip() have passed so far. Reads no file bytes and invalidates no
  // view.
  const file_info& info() const noexcept;

  // The next object's header, without moving on: calling it again gives the
  // same header. Empty at the end.
  result<std::optional<object_header>> peek();
  // The next object, then moves past it. Empty at the end.
  result<std::optional<object_view>> next();
  // Moves past the next object without handing out its bytes. False at the
  // end.
  result<bool> skip();
  // Back to the first object. objects_read keeps counting.
  result<void> rewind();

private:
  struct impl;
  explicit reader(std::unique_ptr<impl> state) noexcept;
  std::unique_ptr<impl> impl_;
};

}  // namespace blfx

#ifdef _MSC_VER
#pragma warning(pop)
#endif

#endif
