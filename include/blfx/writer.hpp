// Writing a BLF file object by object.
//
// writer::create() writes a provisional 144-byte file header at once, so a
// file whose writer never closes it is still a valid BLF file (it reads as
// the objects of its whole containers). Objects are copied, as they are,
// into log containers of 131072 uncompressed bytes, each followed by the
// inner pad its type needs; a full container is compressed and written,
// with its own pad, before write() returns. close() writes the last
// container and rewrites the header with the file's statistics
// (docs/format-notes.md §8).
//
// Errors are values. An I/O error from the sink makes the writer failed:
// the sink is cut back, inside the failing call, to the end of the last
// container written whole (byte_sink::truncate), later writes and flushes
// return the same error (until close() has rewritten the header: see the
// closing state below), and close() still rewrites the header so that it
// describes exactly the objects of the containers kept. A sink that cannot
// truncate (the default byte_sink::truncate) keeps the torn container, and
// the error's message says the truncate failed. A failed flush of the sink
// (flush(), flush_mode::file) makes the writer failed too, but tears
// nothing: the sink is not cut, and the container the writer still held
// (flush_mode::file leaves it open) is written by close() before the
// header, so the file keeps every object accepted before the flush; close()
// returns the flush's error (docs/format-notes.md §8). A throw from the
// sink's flush is an exception like any other (below).
//
// Exceptions: std::bad_alloc, and anything a caller's sink throws, propagate
// out of the call. One that leaves write(), flush() or close() after the
// call began placing or writing bytes makes the writer failed, exactly as an
// I/O error would (errc::io_error, "interrupted by an exception"): the
// object being written and every object after the last container written
// whole are dropped, and close() cuts the sink back and rewrites the header
// as above. One thrown before that, while the arguments or the object are
// checked or while the error of a refused object or of a writer that had
// already failed is made, leaves the writer as it was. One thrown while the
// error of a new I/O failure is made leaves the writer failed by that I/O
// error, as if the error had been returned. A throw from close() leaves it
// unclosed: calling close() again finishes it (and returns that failure).
// Once close() has rewritten the header and flushed, a throw leaves only the
// closing of a file the writer opened (done at most once) and the result:
// calling close() again finishes them without writing to the sink, and
// names the file's closing as interrupted when the throw came while its
// error was being made. Until a later close() returns, the writer is
// closing: write(), flush() and the setters return errc::invalid_state
// ("the writer is closing; call close() again"), a failed writer's too,
// before any other check, and change nothing, so that nothing is accepted
// that the header already written would not hold; statistics() reports
// that header, with closed false.
//
// A sink given to create() is owned by the writer until the writer is
// destroyed (its bytes stay readable after close()); a file the writer
// opened itself is closed by close().
#ifndef BLFX_WRITER_HPP
#define BLFX_WRITER_HPP

#include <blfx/error.hpp>
#include <blfx/export.hpp>
#include <blfx/file_info.hpp>
#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/system_time.hpp>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string_view>

#ifdef _MSC_VER
// Exported classes have standard-library members (C4251); see error.hpp.
#pragma warning(push)
#pragma warning(disable : 4251 4275)
#endif

namespace blfx {

class reader;

namespace detail {
class closing_sink;
struct writer_access;

// A typed struct (blfx/objects/*.hpp): it can say its encoded size and
// encode itself.
template <class T>
concept encodable_object = requires(const T& typed, const encode_options& options, std::span<std::byte> out) {
  { typed.encoded_size(options) } -> std::same_as<result<std::uint64_t>>;
  { typed.encode_to(out, options) } -> std::same_as<result<void>>;
};
}  // namespace detail

class BLFX_API writer {
public:
  // Creates (or empties) the file and writes the provisional header. The
  // options are checked first (as below): options it refuses leave a file
  // already at `path` untouched.
  static result<writer> create(const std::filesystem::path& path, writer_options options = {});
  // Writes to `sink`, which must be empty. A null sink or a sink holding
  // bytes is errc::invalid_argument, as are a negative compression level and
  // a wide character width other than 2 or 4.
  static result<writer> create(std::unique_ptr<byte_sink> sink, writer_options options = {});

  // A moved-from writer reports errc::invalid_state. Assigning to a writer
  // that is not closed closes it first, as its destructor would.
  writer(writer&& other) noexcept;
  writer& operator=(writer&& other) noexcept;
  writer(const writer&) = delete;
  writer& operator=(const writer&) = delete;
  // Calls close() when it has not been called; errors and exceptions are
  // swallowed (call close() to see them).
  ~writer();

  // Writes the object's bytes as they are, then its type's inner pad.
  // errc::invalid_object, writing nothing, for an object of fewer than 16
  // bytes, without the signature "LOBJ", whose size field is below 16 or
  // differs from its bytes, or of type 10 unless
  // writer_options::allow_container_objects is set; errc::invalid_argument,
  // writing nothing, for an object larger than reader_options'
  // default max_object_size (64 MiB), which blfx's reader refuses by
  // default. The writer keeps no pointer to the object after the call.
  result<void> write(object_view object);

  // Encodes a typed struct with this writer's wide character width and CAN
  // FD 64 form, then writes it as write(object_view) does. The writer's
  // state is checked first (a closed, closing, failed or moved-from writer
  // refuses as above), then the struct's encoded size (errc::invalid_object
  // above 2^32 - 1 bytes, errc::invalid_argument above 64 MiB as above);
  // the struct is encoded into a buffer the writer keeps for the next typed
  // write, so a typed write allocates only when an object is larger than
  // every one before it. The struct's spans are read during the call only.
  template <detail::encodable_object T>
  result<void> write(const T& typed) {
    auto options = typed_write_options();
    if (!options) {
      return detail::error_result<void>(std::move(options).error());
    }
    auto size = typed.encoded_size(options.value());
    if (!size) {
      return detail::error_result<void>(std::move(size).error());
    }
    auto buffer = typed_write_buffer(size.value());
    if (!buffer) {
      return detail::error_result<void>(std::move(buffer).error());
    }
    auto encoded = typed.encode_to(buffer.value(), options.value());
    if (!encoded) {
      return detail::error_result<void>(std::move(encoded).error());
    }
    return write_encoded(buffer.value());
  }

  // The header values; they take effect at close(), also after objects were
  // written. A negative level is errc::invalid_argument. A new level takes
  // effect from the next container: a container already holding bytes is
  // written at the level in force when its first byte was placed.
  result<void> set_application(std::uint8_t id, std::uint8_t major, std::uint8_t minor, std::uint8_t build);
  result<void> set_compression_level(int level);
  result<void> set_measurement_start(const system_time& start);
  // Comment attributes are not written in this release: errc::not_supported.
  result<void> set_comment_attribute(std::u16string_view name, std::u16string_view value);

  // flush_mode bits; other bits are ignored.
  result<void> flush(flush_mode mode);

  // The header as close() would write it now: the object count, the
  // uncompressed size (the current container included), the application
  // values, the level, the start and last object times. file_length is the
  // bytes written so far (the header and the containers written whole;
  // compressed sizes are known only once written), actual_file_size the
  // sink's size, closed whether close() has run. After close(), and while
  // the writer is closing (see above), it is the header written. All zero
  // on a moved-from writer.
  file_info statistics() const;

  // Writes the current container, rewrites the header, flushes the sink and
  // closes a file the writer opened. Returns the first I/O error the writer
  // met, else the first error of the header rewrite, the flush or the file's
  // closing, with every later failure of these steps (and a failed truncate)
  // named in its message; else success. A second call does nothing and
  // returns the first call's result.
  result<void> close();

private:
  friend struct detail::writer_access;
  struct impl;
  explicit writer(std::unique_ptr<impl> state) noexcept;
  // The typed write's steps: the state checks and the options to encode
  // with; a buffer of exactly `size` bytes (the size checks first); writing
  // the encoded object.
  result<encode_options> typed_write_options() const;
  result<std::span<std::byte>> typed_write_buffer(std::uint64_t size);
  result<void> write_encoded(std::span<const std::byte> object);
  // `file` is the sink itself when it is a file the writer opened (closed by
  // close()), else null.
  static result<writer> make(std::unique_ptr<byte_sink> sink, const writer_options& options,
                             detail::closing_sink* file);
  std::unique_ptr<impl> impl_;
};

// Writes every object `from` returns, in order, to `to` (objects only: the
// containers, the compression level and the header values are the writer's
// own). A reader opened with reader_options::return_tail_objects also
// returns its closing tail's objects (the seek index, the comment
// attributes): they are written as data objects, and the copy has no
// closing tail of its own (docs/format-notes.md §8, §15). Stops at the
// first error of either side and returns it; the objects before it are
// written. A type-10 object stops the copy with
// errc::invalid_object unless `to` allows container objects; an object
// above 64 MiB (readable when `from` was opened with a larger
// max_object_size) stops it with errc::invalid_argument.
BLFX_API result<void> copy(reader& from, writer& to);

}  // namespace blfx

#ifdef _MSC_VER
#pragma warning(pop)
#endif

#endif
