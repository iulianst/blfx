/// @file
/// Writing a BLF file object by object.
///
/// writer::create() writes a provisional 144-byte file header at once, so a
/// file whose writer never closes it is still a valid BLF file (it reads as
/// the objects of its whole containers). Objects are copied, as they are,
/// into log containers of 131072 uncompressed bytes, each followed by the
/// inner pad its type needs; a full container is compressed and written,
/// with its own pad, before write() returns. close() writes the last
/// container, then the closing tail (a seek index over the objects written
/// and the list of metadata documents, then the final region of comment
/// attributes, each region one or more containers) as the
/// reference library writes it, and
/// rewrites the header with the file's statistics and the tail's place
/// (docs/format-notes.md §8, §15).
///
/// Errors are values. An I/O error from the sink makes the writer failed:
/// the sink is cut back, inside the failing call, to the end of the last
/// container written whole (byte_sink::truncate), later writes and flushes
/// return the same error (until close() has rewritten the header: see the
/// closing state below), and close() still rewrites the header so that it
/// describes exactly the objects of the containers kept. A sink that cannot
/// truncate (the default byte_sink::truncate) keeps the torn container, and
/// the error's message says the truncate failed. A failed flush of the sink
/// (flush(), flush_mode::file) makes the writer failed too, but tears
/// nothing: the sink is not cut, and the container the writer still held
/// (flush_mode::file leaves it open) is written by close() before the
/// header, so the file keeps every object accepted before the flush; close()
/// returns the flush's error (docs/format-notes.md §8). A throw from the
/// sink's flush is an exception like any other (below).
///
/// Exceptions: std::bad_alloc, and anything a caller's sink throws, propagate
/// out of the call. One that leaves write(), flush() or close() after the
/// call began placing or writing bytes makes the writer failed, exactly as an
/// I/O error would (errc::io_error, "interrupted by an exception"): the
/// object being written and every object after the last container written
/// whole are dropped: the sink is cut back to the end of that container
/// before the exception leaves the call (a cut that fails or throws is
/// tried again by close()), later writes and flushes return that error, and
/// close() rewrites the header as above. One thrown before that, while the
/// arguments or the object are checked or while the error of a refused
/// object or of a writer that had already failed is made, leaves the writer
/// as it was. One thrown while the
/// error of a new I/O failure is made leaves the writer failed by that I/O
/// error, as if the error had been returned. A throw from close() leaves it
/// unclosed: calling close() again finishes it (and returns that failure).
/// Once close() has rewritten the header and flushed, a throw leaves only the
/// closing of a file the writer opened (done at most once) and the result:
/// calling close() again finishes them without writing to the sink, and
/// names the file's closing as interrupted when the throw came while its
/// error was being made. Until a later close() returns, the writer is
/// closing: write(), flush() and the setters return errc::invalid_state
/// ("the writer is closing; call close() again"), a failed writer's too,
/// before any other check, and change nothing, so that nothing is accepted
/// that the header already written would not hold; statistics() reports
/// that header, with closed false.
///
/// The writer is busy while a call that builds an object or can call the
/// sink runs, from its state checks to its return: a typed write (encode_to
/// or encode_with, the copy into the container and the sink calls that write
/// makes), write(object_view), flush() and close() (the destructor's and an
/// assignment's close() included). Meanwhile every other call on the same
/// writer, from encode_to, encode_with or any callback of the sink (write,
/// write_at, flush, truncate, size), returns errc::invalid_state ("the writer
/// is busy writing an object (a call from encode_to, encode_with or a sink
/// callback)") and changes nothing, except statistics(); destroying,
/// assigning to or moving from the writer then aborts the program (see
/// write(const T&)). A sink callback's write would otherwise be placed in the
/// container the sink is being given, and lost when it ends. While
/// statistics() asks the sink its size, a call from the sink's size() is
/// refused, or aborts, the same way; statistics() keeps any existing mark
/// in place.
///
/// A sink given to create() is owned by the writer until the writer is
/// destroyed (its bytes stay readable after close()); a file the writer
/// opened itself is closed by close().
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
#include <optional>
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

// A typed struct (blfx/objects/*.hpp), or a caller's own type: it can say
// its encoded size and encode itself. The contract writer::write holds a
// caller's own type to is documented on writer::write().
template <class T>
concept encodable_object = requires(const T& typed, const encode_options& options, std::span<std::byte> out) {
  { typed.encoded_size(options) } -> std::same_as<result<std::uint64_t>>;
  { typed.encode_to(out, options) } -> std::same_as<result<void>>;
};

// The class that declares the member function a pointer of type M points
// to (no `type` for any other M: a static or ref-qualified member, a data
// member, an overload set).
template <class M>
struct declaring_class {};
template <class R, class C, class... A>
struct declaring_class<R (C::*)(A...) const> {
  using type = C;
};
template <class R, class C, class... A>
struct declaring_class<R (C::*)(A...) const noexcept> {
  using type = C;
};

// An encodable_object that also encodes in one call: encode_with(options,
// output) taking the provider by const reference and returning result<void>,
// as blfx's typed structs do (blfx/objects/*.hpp), declared in the same
// class as its encoded_size and encode_to, each of the three one function
// (not an overload set). When writer::write uses it, and the contract it
// holds a caller's encode_with to, are documented on writer::write().
template <class T>
concept encodable_with =
    encodable_object<T> &&
    requires(const T& typed, const encode_options& options, const output_provider& output) {
      { typed.encode_with(options, output) } -> std::same_as<result<void>>;
    } &&
    requires {
      requires std::same_as<typename declaring_class<decltype(&T::encode_with)>::type,
                            typename declaring_class<decltype(&T::encode_to)>::type>;
      requires std::same_as<typename declaring_class<decltype(&T::encoded_size)>::type,
                            typename declaring_class<decltype(&T::encode_to)>::type>;
    };
}  // namespace detail

/// Writes a BLF file object by object (see blfx/writer.hpp).
///
/// Threads: the calls that change a writer (every non-const member
/// function, and its move or destruction) must not run at the same time as
/// each other or as any other call on the same writer, on any threads;
/// const calls such as statistics() may run at the same time as each other
/// (see statistics()). Builds with BLFX_DEBUG_VIEWS stop the program when a
/// call that changes a writer, or its move or destruction, starts while
/// such a call runs on another thread.
class BLFX_API writer {
public:
  /// Creates (or empties) the file and writes the provisional header. The
  /// options are checked first (as below): options it refuses leave a file
  /// already at `path` untouched.
  static result<writer> create(const std::filesystem::path& path, writer_options options = {});
  /// Writes to `sink`, which must be empty. A null sink or a sink holding
  /// bytes is errc::invalid_argument, as are a negative compression level and
  /// a wide character width other than 2 or 4. On an error or an exception
  /// (one from the sink's write of the provisional header included) the sink
  /// is destroyed.
  static result<writer> create(std::unique_ptr<byte_sink> sink, writer_options options = {});

  /// A moved-from writer reports errc::invalid_state. Assigning to a writer
  /// that is not closed closes it first, as its destructor would. Moving
  /// from, assigning to or destroying a writer while it is busy writing an
  /// object (from encode_to, encode_with or a sink callback) aborts the
  /// program (see the top of this file).
  writer(writer&& other) noexcept;
  /// The same as the move constructor; a writer assigned to that is not
  /// closed is closed first.
  writer& operator=(writer&& other) noexcept;
  /// A writer is not copyable.
  writer(const writer&) = delete;
  /// A writer is not copy-assignable.
  writer& operator=(const writer&) = delete;
  /// Calls close() when it has not been called, and once more when that
  /// close() threw (the second call finishes the file: see close()); errors
  /// and exceptions, the second throw included, are swallowed (call close()
  /// to see them). The move assignment closes the writer assigned to the
  /// same way.
  ~writer();

  /// Writes the object's bytes as they are, then its type's inner pad.
  /// errc::invalid_object, writing nothing, for an object of fewer than 16
  /// bytes, without the signature "LOBJ", whose size field is below 16 or
  /// differs from its bytes, or of type 10 unless
  /// writer_options::allow_container_objects is set, and for an object of 32
  /// bytes or more whose time offset reaches 2^63 ns: with bit 0 of the flags
  /// at +16 set, the timestamp at +24 times 10000 ns, judged exactly (a
  /// product past 2^64 is refused too); else with bit 1 set, the timestamp in
  /// ns; with neither bit there is no offset (docs/format-notes.md §3, §8);
  /// each such refusal leaves the writer usable; errc::invalid_argument,
  /// writing nothing, for an object larger than reader_options'
  /// default max_object_size (64 MiB), which blfx's reader refuses by
  /// default; errc::invalid_state, writing nothing, for a closed, closing or
  /// moved-from writer, and while the writer is busy writing an object (see
  /// the top of this file); a failed writer's error (its first I/O error),
  /// writing nothing. The writer keeps no pointer to the object
  /// after the call. The object's bytes may lie anywhere, even in memory the
  /// sink changes or frees when it is written to (a memory_sink's own
  /// bytes()): every byte of the object is read before the sink is first
  /// called. An object that does not fit the room left in the current
  /// container is copied, from that room on, into a buffer the writer keeps
  /// first, so write() allocates only when such an object is larger than
  /// every earlier object that did not fit (std::bad_alloc then leaves the
  /// writer as it was).
  result<void> write(object_view object);

  /// Encodes a typed struct with this writer's wide character width and CAN FD
  /// 64 form, then writes it as write(object_view) does. The writer's state is
  /// checked first (a closed, closing, failed or moved-from writer refuses as
  /// above, and so does a call made while the writer is busy writing an
  /// object), then the struct's encoded size: encoded_size() runs before the
  /// write is under way, so a writer call from inside it is not refused.
  /// errc::invalid_object above 2^32 - 1 bytes comes only from a blfx struct's
  /// own encoded_size(). Then the size itself, both before encode_to() is
  /// called: errc::invalid_argument above 64 MiB as above, checked first, then
  /// errc::invalid_object below 16. The struct is encoded straight into the
  /// current container when it fits there, else into a buffer the writer keeps
  /// for the next write, so a typed write allocates only when an object is
  /// larger than every one before it; builds configured with BLFX_DEBUG_VIEWS
  /// (blfx/config.hpp; on by default with sanitizers) encode each typed write
  /// into its own allocation instead, freed when the write returns, so that a
  /// span kept by encode_to is a use after free a sanitizer reports. While the
  /// write runs (encode_to, the copy, the sink calls) the writer refuses every
  /// other call (see the top of this file). The struct's spans are read during
  /// the call only.
  ///
  /// A type with encode_with (every blfx typed struct has one; for a
  /// caller's own type see below) is written through it instead, in one
  /// call: neither encoded_size() nor encode_to() is called, the state is
  /// checked first as above, then encode_with runs with the writer busy, and
  /// the size checks apply to its one request (a blfx struct's own refusals,
  /// the 2^32 - 1 limit included, come before it). The bytes written are the
  /// same.
  ///
  /// A caller's own type is held to this contract. encode_to() gets `out`,
  /// exactly the encoded size's bytes, all zero when it is called, and valid
  /// during the call only: a span kept past the call is undefined behaviour
  /// (writing through it can corrupt objects already accepted or the file,
  /// and is a use after free once the fallback buffer regrows; builds with
  /// BLFX_DEBUG_VIEWS catch it). Bytes it leaves unwritten are written as
  /// zeros. It must not call the writer: such a call returns
  /// errc::invalid_state, and destroying, assigning to or moving from the
  /// writer there aborts the program. An error or exception from it writes
  /// nothing and leaves the writer as it was.
  ///
  /// A caller's own type may add `encode_with(options, output)`, taking the
  /// output_provider by const reference and returning `result<void>`; write()
  /// then calls it instead of encoded_size() and encode_to(), but only when
  /// encode_with, encoded_size and encode_to are each one function (not an
  /// overload set) declared in the same class. A type deriving from a blfx
  /// struct that overrides either of the other two calls, or brings the
  /// struct's encode_with in with a using-declaration, is written through
  /// encoded_size() and encode_to(), so that the struct's encode_with never
  /// encodes the struct in the type's place; so is a type whose encode_with
  /// has another return type or takes the provider by value (it cannot be
  /// copied). encode_with calls `output.request(size)` once, `size` being the
  /// object's whole size: 16 bytes to 64 MiB, else the request returns
  /// errc::invalid_object below 16 or errc::invalid_argument above, and no
  /// span. The span returned is exactly `size` bytes, all zero (bytes left
  /// unwritten are written as zeros), and valid during the call only, as
  /// encode_to's `out` is (a provider or span kept past the call is undefined
  /// behaviour; builds with BLFX_DEBUG_VIEWS catch it); the object written
  /// there must say `size` in its size field. A second request is refused
  /// (errc::invalid_state, or the first request's refusal again). write()
  /// returns the error of encode_with, else the first refused request's
  /// error, else errc::invalid_object when encode_with returned without a
  /// granted request; in each case nothing is written. An exception from
  /// encode_with, or from its request (a std::bad_alloc taking the span),
  /// propagates, writes nothing and leaves the writer as it was. Calls on the
  /// writer from encode_with are refused as from encode_to.
  template <detail::encodable_object T>
  result<void> write(const T& typed) {
    if constexpr (detail::encodable_with<T>) {
      return write_with(encoder_with_ref{std::addressof(typed), &encode_with_thunk<T>});
    } else {
      auto options = typed_write_options();
      if (!options) {
        return detail::error_result<void>(std::move(options).error());
      }
      auto size = typed.encoded_size(options.value());
      if (!size) {
        return detail::error_result<void>(std::move(size).error());
      }
      return write_typed(size.value(), options.value(), encoder_ref{std::addressof(typed), &encode_thunk<T>});
    }
  }

  /// The header values; they take effect at close(), also after objects were
  /// written. errc::invalid_state for a closed, closing or moved-from writer,
  /// and while the writer is busy writing an object (see the top of this
  /// file).
  result<void> set_application(std::uint8_t id, std::uint8_t major, std::uint8_t minor, std::uint8_t build);
  /// The compression level. Errors: the writer's state, as set_application();
  /// a negative level is errc::invalid_argument. A new level applies to every
  /// container written from then on, also one already holding bytes, as the
  /// reference library does. A container that an object (or its pad) filled
  /// exactly was written when it filled, at the level in force then.
  result<void> set_compression_level(int level);
  /// The start alone: it also clears the start's nanoseconds and time zone,
  /// as the reference library's BLSetMeasurementStartTime does after its
  /// BLSetMeasurementStartTime2. Takes effect at close(). Errors:
  /// errc::invalid_state for a closed, closing or moved-from writer, and
  /// while the writer is busy writing an object; nothing else is checked.
  result<void> set_measurement_start(const system_time& start);
  /// The start with its nanoseconds and time zone (the C interface's
  /// BLSetMeasurementStartTime2; header 0x28, 0x58, 0x25 and 0x26..0x27). No
  /// value is range checked: the start is written as given (an invalid one
  /// gives a zero last object time, as above), the UTC offset too, and
  /// nanoseconds of 1000000 or more move the last object time as they do in
  /// the reference library 5.9.2. The later of this call and the one above
  /// wins whole. Errors: as set_measurement_start(start).
  result<void> set_measurement_start(const system_time& start, std::uint32_t start_ns,
                                     std::optional<time_zone_info> zone = std::nullopt);
  /// Stores a comment attribute, written at close() into the final
  /// container(s) (docs/format-notes.md §15), one per name: a later set of
  /// the same name replaces the value. Written in ascending order of the
  /// name's UTF-16 code units. Takes effect at close(), also after objects
  /// were written. Errors: errc::invalid_argument, nothing stored, for a
  /// name or value holding U+0000, an invalid unit when it must be
  /// converted, a writer whose version field is below 4010600, or a set
  /// that would pass the limit below (checked in that order); the writer's
  /// state (moved-from, closed, closing, busy) as set_measurement_start(start);
  /// a failed writer: its failure, nothing stored.
  /// The limit: the final region's copies, measured as blfx's default reader
  /// measures them when it reads the file back (each attribute: its object's
  /// bytes, 256, and its name and value text bytes), stay within that
  /// reader's payload cap of 16 MiB (about 8 MiB of text). The text is
  /// written at writer_options::wide_char_width: at 2 the units as given
  /// (unpaired surrogates included), at 4 each character as one unit (a
  /// surrogate pair joined; an unpaired surrogate is the invalid unit
  /// above). An empty name or value is accepted. A writer that fails before
  /// close() writes no closing tail: the attributes set before the failure
  /// are lost, and close()'s error says so.
  result<void> set_comment_attribute(std::u16string_view name, std::u16string_view value);

  /// Writes `document` as a metadata document (blfx/metadata.hpp;
  /// docs/format-notes.md §12.1, §15): its bytes, as they are, in chunks of
  /// at most 2048 bytes, each a type-65 object of source 2 with flags 0 and
  /// time stamp 0, its +36 the bytes from that chunk on with `type` in the
  /// top byte, its +40 that chunk's length, +44..+47 zero, padded as every
  /// type 65; and the place of its first byte listed once in the closing
  /// tail, which close() writes. Accepted before and after objects. Each
  /// chunk counts as an object in the header's object count and is the last
  /// object written (a document written last gives the bare start as the
  /// last object time), but none moves the seek index's placement. Any
  /// type byte is accepted. errc::invalid_argument, writing nothing, for an
  /// empty document, one of 2^24 bytes or more (its length shares +36 with
  /// its type), a writer whose version field is below 4010600 (no closing
  /// tail would list it), and a document that would make the closing tail
  /// larger than blfx's reader accepts with its default options (about
  /// 962,000 documents in all); the writer's state (busy included) and I/O
  /// errors as write(), an I/O error partway leaving the chunks before it in
  /// the file as data. The bytes are read during the call only, and may lie
  /// anywhere, even in memory the sink changes or frees when it is written
  /// to: a document whose chunks do not fit the room left in the current
  /// container is copied first, into a buffer the writer keeps. The list of
  /// documents grows by doubling (16 bytes per document) and that buffer to
  /// the largest such document, the only allocations (std::bad_alloc then
  /// leaves the writer as it was).
  result<void> write_metadata(std::span<const std::byte> document, std::uint8_t type);
  /// The same, for a document given as text.
  result<void> write_metadata(std::string_view document, std::uint8_t type);

  /// Whether close() has the operating system write the file to disk (fsync
  /// on POSIX, FlushFileBuffers on Windows) before it returns: on by default.
  /// It applies to blfx's own file sinks only: the file create(path) opens,
  /// and a sink create_file_sink() made given to create(sink). Off, close()
  /// still writes every byte to the file but does not wait for the disk: the
  /// file may not be on disk yet when close() returns (a crash or power loss
  /// can lose it), and an error the operating system meets writing it back
  /// later (a full disk, an I/O error) is not reported by close(). Any other
  /// sink, a caller's own wrapper around a create_file_sink() sink included,
  /// is flushed with its flush() at close() either way. flush(flush_mode::file)
  /// always syncs. Takes effect at close(): accepted any time before it, on a
  /// failed writer too (whose close() still applies it); errc::invalid_state
  /// for a closed, closing or moved-from writer, and while the writer is busy
  /// writing an object (see the top of this file).
  result<void> set_sync_on_close(bool on);

  /// flush_mode bits; other bits are ignored. flush_mode::container writes
  /// the current container, an empty one included (payload length 0), except
  /// right after a container that ended full, which stands for it
  /// (docs/format-notes.md §8). errc::invalid_state for a
  /// closed, closing or moved-from writer, and while the writer is busy
  /// writing an object (see the top of this file); a failed writer's error.
  result<void> flush(flush_mode mode);

  /// The header as close() would write it now: the object count, the
  /// uncompressed size (the current container included), the application
  /// values, the level, the start and last object times. file_length is the
  /// bytes written so far (the header and the containers written whole;
  /// compressed sizes are known only once written), actual_file_size the
  /// sink's size, closed whether close() has run; tail_offset, tail_length
  /// and final_length are 0 and the closing tail is not counted until close()
  /// writes it. After close(), and while the writer is closing (see above),
  /// it is the header written, its tail fields included. After a close()
  /// that could neither cut the sink back nor overwrite the tail bytes it
  /// kept with zeros, the header written has file_length 0 (closed stays
  /// true; docs/format-notes.md §8). All zero
  /// on a moved-from writer. A call made from the sink's size() while
  /// statistics() asks it is refused (see the top of this file).
  /// statistics() calls may run at the same time as each other, on other
  /// threads too (the sink's size() must allow that); like any const call,
  /// not at the same time as a call that changes the writer. A call the
  /// sink's size() makes on the writer counts as a call that changes it,
  /// although it is refused: such calls from statistics() on several threads
  /// must not overlap (builds with BLFX_DEBUG_VIEWS stop the program).
  file_info statistics() const;

  /// Writes the current container when it holds bytes, then, unless the
  /// writer failed or its version field is below 4010600, the closing tail
  /// (only then is an empty current container written too, except right
  /// after a container that ended full; docs/format-notes.md §8): the
  /// seek index and metadata document list region and the final region of
  /// the comment attributes set (one empty container with none;
  /// docs/format-notes.md §8, §15); a failure there cuts the sink back to the data's end (or,
  /// when the sink cannot be cut, overwrites the bytes written past it with
  /// zeros) and writes a header without the tail. Then it rewrites the
  /// header, flushes the sink (for
  /// blfx's own file sinks, with the operating system's sync unless
  /// set_sync_on_close(false) was called) and closes a file the writer
  /// opened. Returns the first I/O error the writer met, else the first
  /// error of the header rewrite, the flush or the file's closing, with
  /// every later failure of these steps (and a failed truncate, and comment
  /// attributes left unwritten by a failure) named in its message; else
  /// success. A second call does nothing and
  /// returns the first call's result. errc::invalid_state, closing nothing,
  /// for a moved-from writer and while the writer is busy writing an object
  /// (see the top of this file).
  result<void> close();

private:
  friend struct detail::writer_access;
  struct impl;
  explicit writer(std::unique_ptr<impl> state) noexcept;
  // The destructor's and the move assignment's close: close(), and once
  // more when it threw; nothing escapes.
  void close_for_good() noexcept;
  // A typed struct as write_typed() calls it: the struct and a function that
  // encodes it into `out`.
  struct encoder_ref {
    const void* object;
    result<void> (*encode)(const void* object, std::span<std::byte> out, const encode_options& options);
  };
  template <class T>
  static result<void> encode_thunk(const void* object, std::span<std::byte> out, const encode_options& options) {
    return static_cast<const T*>(object)->encode_to(out, options);
  }
  // A typed struct as write_typed_with() calls it: the struct and a function
  // that encodes it through `output`.
  struct encoder_with_ref {
    const void* object;
    result<void> (*encode)(const void* object, const encode_options& options, const output_provider& output);
  };
  template <class T>
  static result<void> encode_with_thunk(const void* object, const encode_options& options,
                                        const output_provider& output) {
    return static_cast<const T*>(object)->encode_with(options, output);
  }
  // The state checks and the options to encode with (write(const T&)'s
  // first step).
  result<encode_options> typed_write_options() const;
  // The rest of write(const T&): the state and size checks, then the encode
  // into the current container or the writer's buffer, then the write.
  result<void> write_typed(std::uint64_t size, const encode_options& options, encoder_ref encoder);
  // write(const T&)'s rest for a type with encode_with: the state checks,
  // then encode_with through the writer's provider (its one request checked
  // for size and given the current container's room when the object fits
  // there, else the writer's buffer), then the write.
  // Reached only by code compiled against blfx 0.3's or older headers, after
  // its own typed_write_options() call; write_with() does both in one call.
  result<void> write_typed_with(const encode_options& options, encoder_with_ref encoder);
  // write(const T&) for a type with encode_with: typed_write_options(), then
  // write_typed_with().
  result<void> write_with(encoder_with_ref encoder);
  // The typed write's later steps in blfx 0.1 (a buffer of exactly `size`
  // bytes, the size checks first; writing the encoded object), kept for
  // code compiled against those headers; write_encoded is also
  // write(object_view)'s body.
  result<std::span<std::byte>> typed_write_buffer(std::uint64_t size);
  result<void> write_encoded(std::span<const std::byte> object);
  // `file` is the sink itself when it is a file the writer opened (closed by
  // close()), else null.
  static result<writer> make(std::unique_ptr<byte_sink> sink, const writer_options& options,
                             detail::closing_sink* file);
  std::unique_ptr<impl> impl_;
};

/// Writes every object `from` returns, in order, to `to` (objects only: the
/// containers, the compression level and the header values are the writer's
/// own). A reader opened with reader_options::return_tail_objects also
/// returns its closing tail's objects (the seek index, the comment
/// attributes): they are written as data objects, and the copy gets its
/// own closing tail over what it writes when `to` is closed
/// (docs/format-notes.md §8, §15). The source's comment attributes are not
/// set on `to` (with return_tail_objects their objects are copied as data,
/// as above). The chunks of the source's metadata
/// documents are copied as plain type-65 objects, not listed in the copy's
/// tail, as the reference library does with such objects written one by
/// one: the copy lists no document. Stops at the
/// first error of either side and returns it; the objects before it are
/// written. A type-10 object stops the copy with
/// errc::invalid_object unless `to` allows container objects, and so does an
/// object whose time offset reaches 2^63 ns (as write() states); an object
/// above 64 MiB (readable when `from` was opened with a larger
/// max_object_size) stops it with errc::invalid_argument.
BLFX_API result<void> copy(reader& from, writer& to);

}  // namespace blfx

#ifdef _MSC_VER
#pragma warning(pop)
#endif

#endif
