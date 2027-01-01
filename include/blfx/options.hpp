/// @file
/// Options for reading and writing a BLF file.
///
/// Reading: the two caps bound every allocation blfx sizes from a file: no
/// object buffer grows past max_object_size and no container payload, stored
/// or decompressed, past max_container_payload. A file that needs more is
/// refused, never read partly. The recovery mode decides what happens after a
/// damaged container or object: strict stops there, recover skips it and
/// reports the skip as an error before reading on.
///
/// Writing: see blfx/writer.hpp.
#ifndef BLFX_OPTIONS_HPP
#define BLFX_OPTIONS_HPP

#include <blfx/error.hpp>
#include <blfx/system_time.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace blfx {

/// What the reader does after a damaged container or object: strict stops
/// there, recover skips it and reports the skip as an error before reading
/// on (see blfx/options.hpp).
enum class recovery_mode {
  strict,  ///< stop at the first damaged container or object
  recover  ///< report a damaged container or object once, skip it and read on
};

/// How reader::seek_time() finds its object. exact = true scans from the
/// first object for any file, never starting at a seek index entry: the
/// index's shortcut lands on the first object at or after the target only
/// for an index written as the reference library writes one (each entry
/// the largest key up to the object it names, an object of the file's
/// object stream), which the reader's checks of an entry cannot prove (an
/// entry naming bytes inside another object's body passes them). exact
/// gives the file-order result from an index that is not trusted
/// (blfx/reader.hpp).
struct seek_options {
  bool exact = false;  ///< Always scan from the first object (see above).
};

/// Options for reading a file (see blfx/options.hpp).
struct reader_options {
  std::size_t max_object_size = 64u << 20;         ///< largest object read, in bytes
  std::size_t max_container_payload = 16u << 20;   ///< largest container payload, in bytes
  recovery_mode recovery = recovery_mode::strict;  ///< what a damaged container or object does
  /// true: a valid closing tail's objects (the tail region's type-115
  /// objects, then the final region's attribute objects) are returned by
  /// next() too, after the data. The data region is read exactly as without
  /// the option: the same objects, flags and errors, and the claim falls by
  /// the same rule (blfx/file_info.hpp, tail_status). Once that read has
  /// ended, cleanly or with the error that ends it, next(), peek() and
  /// skip() go on with those objects in file order, as tail() holds them
  /// (docs/format-notes.md §15); objects_read does not count them, and
  /// rewind() returns them again after the data. A claim that falls returns
  /// them as data instead.
  bool return_tail_objects = false;
};

/// What writer::flush() does, as bits (the C interface's flush flags): bit 0
/// writes the current container now, so that the next object starts a new
/// one; bit 1 flushes the sink (a file's buffers to the operating system).
enum class flush_mode : unsigned {
  container = 1,  ///< write the current container now
  file = 2,       ///< flush the sink
  both = 3        ///< both
};

/// The form a CAN FD 64 message or error frame is written in: full, the whole
/// C structure (data zero-filled to 64 bytes, the extension block at the
/// structure's place when there is one); compact, the data followed directly
/// by the extension block, as real logs hold them (docs/format-notes.md §13).
enum class fd64_form {
  full,    ///< the whole C structure, data zero-filled to 64 bytes
  compact  ///< the data followed directly by the extension block
};

/// How a typed struct is encoded (its encoded_size(), encode_to() and
/// encode_with()); writer::write(const T&) takes both values from its
/// writer_options.
struct encode_options {
  int wide_char_width = 2;                  ///< bytes per wide character written: 2 or 4
  fd64_form can_fd_form = fd64_form::full;  ///< the CAN FD 64 form written
};

namespace detail {
struct output_provider_access;  // blfx's own codecs and writer
}  // namespace detail

/// Where a typed struct's encode_with() (`blfx/objects/*.hpp`) encodes to: a
/// function and its context, asked once for exactly the encoded size's
/// bytes. writer::write(const T&) passes one of its own; a caller may build
/// one to encode a struct into its own buffer in one call:
///
/// ```
///   blfx::output_provider output{&context, &function};
///   auto r = message.encode_with(options, output);
/// ```
///
/// It is neither copied nor moved. The provider, and every span it returns,
/// are valid only during the encode_with() call that received them. blfx
/// keeps no state in a caller's provider, so whether one may be used again,
/// re-entrantly or from several threads is up to its function. The span
/// needs no alignment: blfx stores the bytes one by one or with memcpy. The
/// struct, and the bytes its spans view, must not change during
/// encode_with(), the provider's function included: blfx encodes the sizes,
/// offsets and spans it planned before the request (a span changed meanwhile
/// is not followed, and its old bytes are read), while the members' values
/// and which optional members are present are read when it encodes.
class output_provider {
public:
  /// A provider whose requests call `function` with `context`.
  constexpr output_provider(void* context, result<std::span<std::byte>> (*function)(void*, std::uint64_t)) noexcept
      : context_(context), function_(function) {}
  /// Deleted: a provider is valid only during the encode_with() call that
  /// received it, so it is never copied.
  output_provider(const output_provider&) = delete;
  /// Deleted: a provider is valid only during its encode_with() call, so it
  /// is never moved.
  output_provider(output_provider&&) = delete;
  /// Deleted, as the copy constructor.
  output_provider& operator=(const output_provider&) = delete;
  /// Deleted, as the move constructor.
  output_provider& operator=(output_provider&&) = delete;
  /// Destroys the provider; its context is not touched.
  ~output_provider() = default;

  /// The function's result for `size` bytes; errc::invalid_argument, without
  /// a call, when the function is null. An exception from the function
  /// propagates (out of encode_with() too).
  result<std::span<std::byte>> request(std::uint64_t size) const {
    if (function_ == nullptr) {
      return detail::error_result<std::span<std::byte>>(error{errc::invalid_argument, 0, 0, 0, false, {}});
    }
    return function_(context_, size);
  }

private:
  friend struct detail::output_provider_access;
  void* context_;
  result<std::span<std::byte>> (*function_)(void*, std::uint64_t);
};

/// Options for writing a file (blfx/writer.hpp).
struct writer_options {
  /// 0 stores the containers' payloads; 1 to 9 compress them as zlib streams
  /// at that level; a higher level acts as 9. A negative level is refused.
  /// Level 1 with zlib-ng, blfx's default library, writes clearly larger
  /// files than zlib does; 6 is the recommended level with both.
  int compression_level = 6;
  /// The header's library version number (0x08). The default is a value the
  /// observed reference library wrote, kept as a compatibility value so that
  /// readers which look at it accept blfx's files; it does not claim that
  /// library wrote the file.
  std::uint32_t version_field = 5050600;
  std::uint8_t application_id = 0,  ///< the header's application id (0x0C)
      application_major = 0,        ///< the header's application major number (0x0E)
      application_minor = 0,        ///< the header's application minor number (0x0F)
      application_build = 0;        ///< the header's application build number (0x24)
  /// Written to the header as given (0x28), and the base of the last object
  /// time (0x38). Without one both stay zero.
  std::optional<system_time> measurement_start;
  int wide_char_width = 2;                      ///< bytes per wide character written: 2 or 4
  fd64_form can_fd_form = fd64_form::full;  ///< the CAN FD 64 form written
  /// Writes type-10 objects (log containers) as ordinary objects instead of
  /// refusing them. The reference reader stops reading at such an object.
  bool allow_container_objects = false;
  /// The start time's nanoseconds below its millisecond, header 0x58, written
  /// as given. Any value is written, 1000000 and above too, and joins the last
  /// object time (0x38, 0x5C) when the last object has a time offset, as the
  /// reference library 5.9.2 adds it (docs/format-notes.md section 3: not
  /// with no object, nor for a last object with neither time unit bit or
  /// under 32 bytes). Needs measurement_start: create()
  /// refuses a non-zero value without one (errc::invalid_argument).
  std::uint32_t measurement_start_ns = 0;
  /// The start time's time zone, header 0x25 and 0x26..0x27. Empty: both
  /// zero. Needs measurement_start: create() refuses one without it
  /// (errc::invalid_argument).
  std::optional<time_zone_info> time_zone;
};

}  // namespace blfx

#endif
