/// @file
/// Metadata documents: XML or other text a measurement stores beside its
/// objects (BINLOG manual §2.29, §2.30, §4.2). A document is written as one
/// or more type-65 objects of source 2 (CAN_and_General §3.21), each holding
/// at most 2048 of its bytes, its type in the top byte of +36, and the
/// closing tail lists the place of each document's first byte
/// (docs/format-notes.md §12.1, §15). writer::write_metadata writes one;
/// for_each_metadata reads them back.
#ifndef BLFX_METADATA_HPP
#define BLFX_METADATA_HPP

#include <blfx/error.hpp>
#include <blfx/export.hpp>
#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <type_traits>
#include <utility>

namespace blfx {

/// The manual's predefined document types. Any other byte is accepted too:
/// 0x81 to 0xFF are further user-defined types.
namespace metadata_type {
inline constexpr std::uint8_t general = 0x01;  ///< the predefined general document type (BINLOG manual §2.29)
inline constexpr std::uint8_t channel = 0x02;  ///< the predefined channel document type (§2.29)
inline constexpr std::uint8_t identity = 0x03;  ///< the predefined identity document type (§2.29)
inline constexpr std::uint8_t user_defined = 0x80;  ///< the first user-defined type; 0x81 to 0xFF are further ones (§2.29)
}  // namespace metadata_type

/// One document, as the enumeration hands it to its callable.
struct metadata_document {
  /// The document's bytes: the text of its chunks joined, each chunk giving
  /// its stated length (+40). Valid only during the call that receives it:
  /// copy what you keep. (A build with BLFX_DEBUG_VIEWS copies each document
  /// into its own exact-size heap block freed after the call, so a span kept
  /// past it is caught by AddressSanitizer.)
  std::span<const std::byte> data;
  /// The top byte of +36 of the document's last chunk, as the reference
  /// library reports it.
  std::uint8_t type = 0;
  /// object_flags::malformed when the chunks disagree with each other: the
  /// first chunk's +36 (its low 24 bits) is not the document's length, a
  /// later chunk's is not the bytes from that chunk on, or the chunks' type
  /// bytes differ. The document is delivered all the same, as the reference
  /// library delivers it. Otherwise none.
  object_flags anomalies = object_flags::none;
};

namespace detail {
using metadata_visit_fn = bool (*)(void* context, const metadata_document&);
BLFX_API result<void> for_each_metadata_in(byte_source& source, const reader_options& options, void* context,
                                           metadata_visit_fn visit);
BLFX_API result<void> for_each_metadata_at(const std::filesystem::path& path, const reader_options& options,
                                           void* context, metadata_visit_fn visit);

// Calls `run(context, thunk)` with a context and a thunk that call `visit`
// (a callable, possibly const, or a function name passed as its pointer).
template <class F, class Run>
result<void> with_metadata_visit(F& visit, Run&& run) {
  using fn = std::remove_reference_t<F>;  // possibly const
  if constexpr (std::is_function_v<fn>) {
    // A function name: its pointer, an lvalue for the call below.
    fn* pointer = &visit;
    return with_metadata_visit(pointer, std::forward<Run>(run));
  } else {
    fn* p = std::addressof(visit);
    return run(const_cast<void*>(static_cast<const void*>(p)), [](void* context, const metadata_document& d) -> bool {
      return std::invoke(*static_cast<fn*>(context), d);
    });
  }
}
}  // namespace detail

/// Visits the metadata documents of the BLF file `source` holds, as the
/// reference library's BLEnumMetadata finds them (docs/format-notes.md §15):
///
/// - When the file's closing tail is valid (blfx/file_info.hpp, tail_status
///   valid or final_container_missing) and its version-1 type-115 objects
///   list at least one document (entry mode), the documents are the ones
///   those entries name, in the order listed: an entry names the container
///   holding the document's first byte and the byte's offset in that
///   container's payload. An entry that names no document (a container
///   offset that is not a container of the file, an offset past the
///   payload, no object starting there, an object that is not a type-65
///   object of source 2 with a text length that fits it, or a document cut
///   by the tail's offset) delivers nothing, and the enumeration goes on with
///   the next entry. An entry listed twice delivers its document twice.
/// - Otherwise (no tail, a tail that fails its checks, a version field
///   below 4010600, or an empty list: leading-run mode), the documents are
///   read from the first object of the data region on: each type-65 object
///   of source 2 starts a document, each type-65 object of another source
///   is passed over, and the read stops at the first object that is not
///   type 65, at the end, or at a framing error or a damaged container (none
///   of which is an error).
///
/// A document continues into the type-65 objects of source 2 that follow
/// it while a chunk's +36 (low 24 bits) is larger than its +40; one whose
/// chain breaks (another object, a damaged container, the end, or 2^24
/// bytes or more joined) is not delivered. Objects are framed strictly,
/// whatever options.recovery says, under options' caps. Comment attributes
/// are not documents.
///
/// `visit(document)` is called once per document; returning false stops the
/// enumeration (a success). An exception it throws propagates, leaving
/// nothing allocated. `source` must stay alive and unchanged during the
/// call; `visit` may read the same file (with its own reader or source) but
/// must not write it or change `source`.
///
/// Errors: those of reader::open for the file (nothing visited); an error
/// the source reports while documents are read (the documents before it
/// visited, also a document whose bytes were all read before the error);
/// errc::too_large when the enumeration's work bound is reached (the
/// documents before it visited). The bound counts the bytes read, inflated
/// and copied, against about twice the data region read and what one pass
/// over it may inflate (docs/format-notes.md §15); a file whose entries name
/// its documents once, in order, never reaches it.
template <class F>
  requires std::is_invocable_r_v<bool, F&, const metadata_document&>
result<void> for_each_metadata(byte_source& source, F&& visit, const reader_options& options = {}) {
  return detail::with_metadata_visit(visit, [&](void* context, detail::metadata_visit_fn thunk) {
    return detail::for_each_metadata_in(source, options, context, thunk);
  });
}

/// The same over a file: opens it with open_file_source, calls the
/// byte_source overload above on it, and closes it. Errors:
/// open_file_source's error when the file cannot be opened (nothing
/// visited); then those of the overload above.
template <class F>
  requires std::is_invocable_r_v<bool, F&, const metadata_document&>
result<void> for_each_metadata(const std::filesystem::path& path, F&& visit, const reader_options& options = {}) {
  return detail::with_metadata_visit(visit, [&](void* context, detail::metadata_visit_fn thunk) {
    return detail::for_each_metadata_at(path, options, context, thunk);
  });
}

}  // namespace blfx

#endif
