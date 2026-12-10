/// @file
/// Typed structs for the objects of the TPDiag document (docs/format-notes.md
/// §12.6): type 119, the diagnostic request interpretation (TPDiag §3.1).
///
/// It follows the rules of the other variable-length structs
/// (blfx/objects/general.hpp, @ref objects_variable; format-notes §11): the version-1 header, the
/// members of its fixed part (the 32-bit structure up to its first pointer
/// member, 56 bytes, no gap), then its three qualifiers back to back in the
/// document's order: ECU, variant, service. Each length member counts its
/// qualifier without a terminator; no terminator is stored, and the
/// qualifiers are held as bytes (8-bit characters of no stated encoding). A
/// length member is decoded as found and written from its qualifier's size.
///
/// The qualifiers and `trailing` point into the bytes the struct was decoded
/// from and are valid exactly as long as those are (blfx/object.hpp). Every
/// other member is a copy held by the struct.
///
/// encode_with(options, output) encodes in one call: it computes the encoded
/// size (and what encode_to() would write) once, refusing what
/// encoded_size() refuses without a request, then calls output.request(size)
/// exactly once, writing nothing before that (blfx/options.hpp,
/// output_provider). An error from request() is returned
/// unchanged. The span it returns must hold exactly `size` bytes: any other
/// size, an empty span included, or a span without data, is
/// errc::invalid_argument and nothing is written. On success every one of the
/// `size` bytes is written, with the bytes encoded_size() and encode_to()
/// give. writer::write() uses it.
#ifndef BLFX_OBJECTS_TPDIAG_HPP
#define BLFX_OBJECTS_TPDIAG_HPP

#include <blfx/error.hpp>
#include <blfx/export.hpp>
#include <blfx/object.hpp>
#include <blfx/object_header.hpp>
#include <blfx/object_type.hpp>
#include <blfx/options.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace blfx {

/// Type 119 (TPDiag §3.1); layout: format-notes §12.6.
struct diag_request_interpretation {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::diag_request_interpretation;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 56;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint32_t> diag_description_handle;   ///< +32, identifier of the diagnostic description (TPDiag §3.1)
  std::optional<std::uint32_t> diag_variant_handle;       ///< +36, identifier of the diagnostic variant (TPDiag §3.1)
  std::optional<std::uint32_t> diag_service_handle;       ///< +40, identifier of the diagnostic service (TPDiag §3.1)
  std::optional<std::uint32_t> ecu_qualifier_length;      ///< +44; decoded as found, written from `ecu_qualifier`
  std::optional<std::uint32_t> variant_qualifier_length;  ///< +48; decoded as found, written from `variant_qualifier`
  std::optional<std::uint32_t> service_qualifier_length;  ///< +52; decoded as found, written from `service_qualifier`
  /// ECU qualifier text (TPDiag §3.1): 8-bit characters, no terminator, the first part after the fixed
  /// part; absent when the object is shorter than its fixed part (fixed_part_short), written as empty
  /// when absent.
  std::optional<std::span<const std::byte>> ecu_qualifier;
  /// Variant qualifier text, as `ecu_qualifier`, the second part; absent and written as `ecu_qualifier`
  /// is.
  std::optional<std::span<const std::byte>> variant_qualifier;
  /// Service qualifier text, as `ecu_qualifier`, the third part; absent and written as `ecu_qualifier`
  /// is.
  std::optional<std::span<const std::byte>> service_qualifier;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<diag_request_interpretation> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

}  // namespace blfx

#endif
