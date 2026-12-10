/// @file
/// Typed structs for the objects of the FlexRay document (docs/format-notes.md
/// §12.3): types 40, 41, 47, 48, 49, 50 and 66.
///
/// All seven are fixed-size and follow the rules of the fixed-size CAN objects
/// (blfx/objects/can.hpp): the object's header and its members in the measured
/// order and width, named after the document's members; a member present only
/// when the object holds all its bytes; fixed_part_short on an object shorter
/// than its structure; `trailing` from the end of the last present member to
/// the object's end; and on encode the type's header, the present members,
/// zero in the alignment gaps before the last present member, then
/// `trailing`, widened with zeros to the whole structure only when every
/// member is present and the struct is not fixed_part_short. A decode then
/// encode gives the input back byte for byte except for non-zero bytes in an
/// alignment gap between two present members (byte 39 of types 47, 48 and
/// 50, byte 59 of type 50, bytes 62..63 of type 49), which come back as zero
/// (docs/format-notes.md §11, §12.3).
///
/// The controller-specific words (the `data` members, whose meaning depends
/// on the controller type in `tag`, FlexRay §3.3.3, §3.9.1, §3.10.1, §3.11.1)
/// and the frame state and flag words are exposed raw: blfx decodes none of
/// their bit fields. The payload arrays are held whole; the byte and data
/// counts, type 41's length and type 49's NM size are reported as found and
/// never used to cut them. A count above the maximum the document states
/// (type 50 and 66 data count above 254, type 41 length above 64, type 49 NM
/// size above 12) flags the struct exceeds_documented_max, and such a struct
/// is still written (docs/format-notes.md §12.3).
///
/// The obsolete types 29, 30 and 45 (FlexRay §3.4) have no layout in the
/// document and no typed struct: they are read and written as opaque objects.
///
/// `trailing` points into the bytes the struct was decoded from and is valid
/// exactly as long as those are (blfx/object.hpp). Every other member is a
/// copy held by the struct.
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
#ifndef BLFX_OBJECTS_FLEXRAY_HPP
#define BLFX_OBJECTS_FLEXRAY_HPP

#include <blfx/error.hpp>
#include <blfx/export.hpp>
#include <blfx/object.hpp>
#include <blfx/object_header.hpp>
#include <blfx/object_type.hpp>
#include <blfx/options.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace blfx {

/// Type 40 (FlexRay §3.5); layout: format-notes §12.3. Kept by the document
/// for older files only (type 49 replaces it).
struct flexray_v6_start_cycle_event {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::flexray_v6_start_cycle_event;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 56;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;                ///< +32
  std::optional<std::uint8_t> dir;                     ///< +34 (FlexRay §3.3.1)
  std::optional<std::uint8_t> low_time;                ///< +35
  std::optional<std::uint32_t> fpga_tick;              ///< +36
  std::optional<std::uint32_t> fpga_tick_overflow;     ///< +40
  std::optional<std::uint32_t> client_index;           ///< +44, as found, not interpreted
  std::optional<std::uint32_t> cluster_time;           ///< +48
  std::optional<std::array<std::byte, 2>> data_bytes;  ///< +52
  std::optional<std::uint16_t> reserved;               ///< +54, reserved: kept as found and written back
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<flexray_v6_start_cycle_event> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 41 (FlexRay §3.6); layout: format-notes §12.3. Kept by the document
/// for older files only (type 66 replaces it).
struct flexray_v6_message {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::flexray_v6_message;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 128;
  /// A length above this flags exceeds_documented_max: the 64-byte payload
  /// array (FlexRay §3.6), whatever the length's unit.
  static constexpr std::uint32_t documented_max_length = 64;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;                 ///< +32
  std::optional<std::uint8_t> dir;                      ///< +34 (FlexRay §3.3.1)
  std::optional<std::uint8_t> low_time;                 ///< +35
  std::optional<std::uint32_t> fpga_tick;               ///< +36
  std::optional<std::uint32_t> fpga_tick_overflow;      ///< +40
  std::optional<std::uint32_t> client_index;            ///< +44, as found, not interpreted
  std::optional<std::uint32_t> cluster_time;            ///< +48
  std::optional<std::uint16_t> frame_id;                ///< +52
  std::optional<std::uint16_t> header_crc;              ///< +54
  std::optional<std::uint16_t> frame_state;             ///< +56, raw
  std::optional<std::uint8_t> length;                   ///< +58, payload length as found; above 64 flagged
  std::optional<std::uint8_t> cycle;                    ///< +59
  std::optional<std::uint8_t> header_bit_mask;          ///< +60, raw
  std::optional<std::uint8_t> reserved1;                ///< +61, reserved: kept as found and written back
  std::optional<std::uint16_t> reserved2;               ///< +62, reserved: kept as found and written back
  std::optional<std::array<std::byte, 64>> data_bytes;  ///< +64, all 64 bytes
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<flexray_v6_message> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 50 (FlexRay §3.7); layout: format-notes §12.3. Kept by the document
/// for older files only (type 66 replaces it). Direction and cycle are one
/// byte wide here; 39 and 59 are alignment gaps, 330..335 tail padding.
struct flexray_vfr_receive_msg {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::flexray_vfr_receive_msg;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 336;
  /// A data count above this flags exceeds_documented_max (FlexRay §3.7).
  static constexpr std::uint32_t documented_max_data = 254;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;                  ///< +32
  std::optional<std::uint16_t> version;                  ///< +34, as found, not interpreted
  std::optional<std::uint16_t> channel_mask;             ///< +36 (FlexRay §3.3.2)
  std::optional<std::uint8_t> dir;                       ///< +38 (FlexRay §3.3.1)
  std::optional<std::uint32_t> client_index;             ///< +40, as found, not interpreted
  std::optional<std::uint32_t> cluster_no;               ///< +44, as found, not interpreted
  std::optional<std::uint16_t> frame_id;                 ///< +48
  std::optional<std::uint16_t> header_crc1;              ///< +50
  std::optional<std::uint16_t> header_crc2;              ///< +52
  std::optional<std::uint16_t> byte_count;               ///< +54, as found, not flagged
  std::optional<std::uint16_t> data_count;               ///< +56, as found; above 254 flagged
  std::optional<std::uint8_t> cycle;                     ///< +58
  std::optional<std::uint32_t> tag;                      ///< +60, controller type (FlexRay §3.3.3)
  std::optional<std::uint32_t> data;                     ///< +64, controller-specific frame state, raw
  std::optional<std::uint32_t> frame_flags;              ///< +68, raw (FlexRay §3.3.5)
  std::optional<std::uint32_t> app_parameter;            ///< +72
  std::optional<std::array<std::byte, 254>> data_bytes;  ///< +76, all 254 bytes
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<flexray_vfr_receive_msg> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 66 (FlexRay §3.8); layout: format-notes §12.3. Direction and cycle
/// are two bytes wide; 370..375 are tail padding.
struct flexray_vfr_receive_msg_ex {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::flexray_vfr_receive_msg_ex;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 376;
  /// A data count above this flags exceeds_documented_max (FlexRay §3.8).
  static constexpr std::uint32_t documented_max_data = 254;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;                  ///< +32
  std::optional<std::uint16_t> version;                  ///< +34, as found, not interpreted
  std::optional<std::uint16_t> channel_mask;             ///< +36 (FlexRay §3.3.2)
  std::optional<std::uint16_t> dir;                      ///< +38 (FlexRay §3.3.1)
  std::optional<std::uint32_t> client_index;             ///< +40, as found, not interpreted
  std::optional<std::uint32_t> cluster_no;               ///< +44, as found, not interpreted
  std::optional<std::uint16_t> frame_id;                 ///< +48
  std::optional<std::uint16_t> header_crc1;              ///< +50
  std::optional<std::uint16_t> header_crc2;              ///< +52
  std::optional<std::uint16_t> byte_count;               ///< +54, as found, not flagged
  std::optional<std::uint16_t> data_count;               ///< +56, as found; above 254 flagged
  std::optional<std::uint16_t> cycle;                    ///< +58
  std::optional<std::uint32_t> tag;                      ///< +60, controller type (FlexRay §3.3.3)
  std::optional<std::uint32_t> data;                     ///< +64, controller-specific frame state, raw
  std::optional<std::uint32_t> frame_flags;              ///< +68, raw (FlexRay §3.3.5)
  std::optional<std::uint32_t> app_parameter;            ///< +72
  std::optional<std::uint32_t> frame_crc;                ///< +76
  std::optional<std::uint32_t> frame_length_ns;          ///< +80
  std::optional<std::uint16_t> frame_id1;                ///< +84
  std::optional<std::uint16_t> pdu_offset;               ///< +86
  std::optional<std::uint16_t> blf_log_mask;             ///< +88
  std::optional<std::uint16_t> reserved_w;               ///< +90, reserved: kept as found and written back
  std::optional<std::array<std::uint32_t, 6>> reserved;  ///< +92, present when all 24 bytes are
  std::optional<std::array<std::byte, 254>> data_bytes;  ///< +116, all 254 bytes
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<flexray_vfr_receive_msg_ex> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 49 (FlexRay §3.9); layout: format-notes §12.3. 62..63 are an
/// alignment gap, 90..95 tail padding.
struct flexray_vfr_start_cycle {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::flexray_vfr_start_cycle;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 96;
  /// An NM size above this flags exceeds_documented_max: the NM vector's
  /// maximum length (FlexRay §3.9.2).
  static constexpr std::uint32_t documented_max_nm_size = 12;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;                 ///< +32
  std::optional<std::uint16_t> version;                 ///< +34, as found, not interpreted
  std::optional<std::uint16_t> channel_mask;            ///< +36 (FlexRay §3.3.2)
  std::optional<std::uint8_t> dir;                      ///< +38 (FlexRay §3.3.1)
  std::optional<std::uint8_t> cycle;                    ///< +39
  std::optional<std::uint32_t> client_index;            ///< +40, as found, not interpreted
  std::optional<std::uint32_t> cluster_no;              ///< +44, as found, not interpreted
  std::optional<std::uint16_t> nm_size;                 ///< +48, as found; above 12 flagged
  std::optional<std::array<std::byte, 12>> data_bytes;  ///< +50, all 12 bytes
  std::optional<std::uint32_t> tag;                     ///< +64, controller type (FlexRay §3.3.3)
  /// +68, controller-specific words, raw (FlexRay §3.9.1); present when all
  /// 20 bytes are.
  std::optional<std::array<std::uint32_t, 5>> data;
  std::optional<std::uint16_t> reserved;  ///< +88, reserved: kept as found and written back
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<flexray_vfr_start_cycle> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 48 (FlexRay §3.10); layout: format-notes §12.3. 39 is an alignment
/// gap, 100..103 tail padding. `reserved` is one array of sixteen 2-byte
/// values at 68, present only when the object holds all 32 bytes; element 0
/// is the symbol type (FlexRay §3.10.2: 0 none, then the kinds of symbol),
/// the others are reserved.
struct flexray_vfr_status {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::flexray_vfr_status;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 104;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;                   ///< +32
  std::optional<std::uint16_t> version;                   ///< +34, as found, not interpreted
  std::optional<std::uint16_t> channel_mask;              ///< +36 (FlexRay §3.3.2)
  std::optional<std::uint8_t> cycle;                      ///< +38
  std::optional<std::uint32_t> client_index;              ///< +40, as found, not interpreted
  std::optional<std::uint32_t> cluster_no;                ///< +44, as found, not interpreted
  std::optional<std::uint32_t> wus;                       ///< +48, wake-up state
  std::optional<std::uint32_t> cc_sync_state;             ///< +52
  std::optional<std::uint32_t> tag;                       ///< +56, controller type (FlexRay §3.3.3)
  std::optional<std::array<std::uint32_t, 2>> data;       ///< +60, controller-specific, raw (FlexRay §3.10.1)
  std::optional<std::array<std::uint16_t, 16>> reserved;  ///< +68, element 0 the symbol type
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<flexray_vfr_status> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 47 (FlexRay §3.11); layout: format-notes §12.3. 39 is an alignment
/// gap, 70..71 tail padding.
struct flexray_vfr_error {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::flexray_vfr_error;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 72;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;              ///< +32
  std::optional<std::uint16_t> version;              ///< +34, as found, not interpreted
  std::optional<std::uint16_t> channel_mask;         ///< +36 (FlexRay §3.3.2)
  std::optional<std::uint8_t> cycle;                 ///< +38
  std::optional<std::uint32_t> client_index;         ///< +40, as found, not interpreted
  std::optional<std::uint32_t> cluster_no;           ///< +44, as found, not interpreted
  std::optional<std::uint32_t> tag;                  ///< +48, controller type (FlexRay §3.3.3)
  std::optional<std::array<std::uint32_t, 4>> data;  ///< +52, controller-specific, raw (FlexRay §3.11.1)
  std::optional<std::uint16_t> reserved;             ///< +68, reserved: kept as found and written back
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<flexray_vfr_error> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

}  // namespace blfx

#endif
