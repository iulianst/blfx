/// @file
/// Typed structs for the CAN and CAN FD objects of the CAN_and_General document
/// (docs/format-notes.md §12, §13): the fixed-size CAN objects first, then the
/// CAN FD 64 objects (types 101 and 104), which have rules of their own, then
/// the variable-length CAN XL objects (types 139 and 140).
///
/// @section objects_codec The codec contract
/// These rules hold for every typed struct; the per-file and per-family
/// notes (the CAN FD 64 forms, CAN XL, the variable-length types, structs
/// shared by several type numbers) add to or override them.
///
/// The fixed-size CAN objects (types 1 to 5, 31, 44, 73, 74, 86 and 129): each
/// struct holds the object's header and its members in the measured order and
/// width (docs/format-notes.md §11, §12.1), named after the document's
/// members. A member is present only when the object holds all its bytes; an
/// object shorter than its structure has the later members absent and is
/// flagged fixed_part_short in `anomalies`. `trailing` holds the bytes from
/// the end of the last present member (the header's end when none is
/// present) to the object's end: the structure's tail padding, a partial last
/// member of a short object, and anything past the structure
/// (docs/format-notes.md §11).
///
/// Encoding writes the type's header, the present members, zero in the
/// alignment gaps before the last present member (and in an absent member
/// that comes before a present one), then `trailing` right after the last
/// present member. The object is that long, except that a struct with every
/// member present and no fixed_part_short is widened with zeros to the whole
/// structure. So a decode then encode gives the input back byte for byte,
/// short and long objects included, except for non-zero bytes in an
/// alignment gap between two present members (type 129's byte 35), which
/// come back as zero. A struct built in code with its last members left
/// absent encodes only up to its last present member. The header's
/// signature, sizes, header version and type are the type's own, never the decoded
/// ones. `out` may overlap the bytes `trailing` points into.
///
/// `trailing` always starts at the end of the last present member, also in a
/// struct built or changed in code, so two cases do not read back as written
/// (the object stays well-formed in both):
/// - Last members absent and `trailing` long enough to cover one of them
///   whole: the trailing bytes are written where those members belong, and a
///   reader reads them back as members (a 40-byte type 86 given 16 trailing
///   bytes encodes as 56 bytes and reads back with every member present and
///   no trailing bytes). A decoded short object never does this: its
///   trailing bytes end before its first absent member does.
/// - Every member present, no fixed_part_short, and `trailing` shorter than
///   the structure's tail padding: the trailing bytes are written at the last
///   member's end, not at the structure's end, then the object is widened
///   with zeros, and the reader takes the whole tail as trailing (a type 2,
///   whose members end at 36, given 2 trailing bytes encodes as 40 bytes and
///   reads back with 4 trailing bytes, the last two zero).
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
///
/// @section objects_can The CAN objects
/// The DLC of types 1 and 86 is kept as stored and never cuts the 8-byte data
/// array, which is held whole. The document makes it the count of valid
/// data bytes, at most 8 (CAN_and_General §3.2.1, §3.3), so a DLC above 8 flags
/// the struct exceeds_documented_max; a short object holding the DLC is
/// judged by it, and such a struct is still written (docs/format-notes.md
/// §12.1). Type 73's DLC, of a corrupted message, states no maximum and is
/// not flagged.
///
/// `trailing` points into the bytes the struct was decoded from and is valid
/// exactly as long as those are (blfx/object.hpp). Every other member is a
/// copy held by the struct, and valid_data() points into the struct's own
/// `data` array: it is valid only as long as the struct is.
#ifndef BLFX_OBJECTS_CAN_HPP
#define BLFX_OBJECTS_CAN_HPP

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

/// Bit 7 of the flags byte of the CAN message objects: a remote frame (RTR).
///
/// The flags byte of types 1 and 86 (CAN_and_General §3.1.1): bit 7 remote
/// frame (RTR), bit 6 wake-up (WU), bit 5 single-wire operation (NERR), bits
/// 0 to 3 the direction (0 received, 1 sent).
constexpr bool can_flag_rtr(std::uint8_t flags) noexcept { return (flags & 0x80u) != 0; }
/// Bit 6 of the flags byte (see can_flag_rtr()): wake-up (WU). The
/// document's extraction line for WU masks 0x80, which contradicts its own
/// bit table and its composing line; blfx follows the table
/// (docs/format-notes.md §12.1).
constexpr bool can_flag_wu(std::uint8_t flags) noexcept { return (flags & 0x40u) != 0; }
/// Bit 5 of the flags byte (see can_flag_rtr()): single-wire operation
/// (NERR). As for WU, the document's extraction line masks 0x80; blfx follows
/// its bit table (docs/format-notes.md §12.1).
constexpr bool can_flag_nerr(std::uint8_t flags) noexcept { return (flags & 0x20u) != 0; }
/// Bits 0 to 3 of the flags byte (see can_flag_rtr()): the direction, 0
/// received, 1 sent.
constexpr std::uint8_t can_flag_dir(std::uint8_t flags) noexcept { return static_cast<std::uint8_t>(flags & 0x0Fu); }
/// The flags byte from its parts; bits of `dir` above bit 3 are dropped.
constexpr std::uint8_t can_flags(std::uint8_t dir, bool rtr, bool wu = false, bool nerr = false) noexcept {
  return static_cast<std::uint8_t>((rtr ? 0x80u : 0u) | (wu ? 0x40u : 0u) | (nerr ? 0x20u : 0u) | (dir & 0x0Fu));
}

/// The extended bit timings of a CAN FD channel (CAN_and_General §3.4, the
/// text after the member table): arbitration phase, then data phase.
struct can_fd_ext_frame_data {
  std::uint32_t btr_ext_arb = 0;   ///< +0, the arbitration phase
  std::uint32_t btr_ext_data = 0;  ///< +4, the data phase

  /// Equal when both timings are equal.
  friend constexpr bool operator==(const can_fd_ext_frame_data&, const can_fd_ext_frame_data&) = default;
};

namespace detail {
// The first min(dlc, 8) bytes of a CAN message's 8 data bytes: the DLC is a
// file value and may say more than the 8 bytes the object holds.
inline std::span<const std::byte> can_valid_data(const std::optional<std::array<std::byte, 8>>& data,
                                                 const std::optional<std::uint8_t>& dlc) noexcept {
  if (!data || !dlc) {
    return {};
  }
  const std::size_t n = *dlc < 8 ? *dlc : 8;
  return std::span<const std::byte>(*data).first(n);
}
}  // namespace detail

/// Type 1 (CAN_and_General §3.2.1); layout: format-notes §12.1.
struct can_message {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::can_message;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 48;
  /// A DLC above this flags exceeds_documented_max: the DLC counts the valid
  /// data bytes, at most 8 (CAN_and_General §3.2.1).
  static constexpr std::uint32_t documented_max_dlc = 8;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;          ///< +32
  std::optional<std::uint8_t> flags;             ///< +34, see can_flag_rtr()
  std::optional<std::uint8_t> dlc;               ///< +35, as stored; above 8 flagged
  /// +36, all 32 bits as stored. The library manual (§4.1) marks an extended
  /// identifier by setting the highest bit (0x80000100 for 0x100); blfx
  /// neither sets nor clears it (format-notes §12.1).
  std::optional<std::uint32_t> id;
  std::optional<std::array<std::byte, 8>> data;  ///< +40, always 8 bytes
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// The data bytes the DLC names, at most 8. The span points into this
  /// struct's `data` array, not into the object's bytes: it dangles once the
  /// struct is gone, so it is not offered on a temporary, and a blfx::visit()
  /// visitor must not return it (blfx/visit.hpp).
  std::span<const std::byte> valid_data() const& noexcept { return detail::can_valid_data(data, dlc); }
  /// Deleted: the span would point into a temporary struct.
  std::span<const std::byte> valid_data() const&& = delete;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<can_message> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 2 (CAN_and_General §3.5); layout: format-notes §12.1.
struct can_error_frame {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::can_error_frame;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 40;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;  ///< +32
  std::optional<std::uint16_t> length;   ///< +34
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<can_error_frame> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 3 (CAN_and_General §3.8); layout: format-notes §12.1.
struct can_overload_frame {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::can_overload_frame;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 40;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;  ///< +32
  std::optional<std::uint16_t> dummy;    ///< +34, reserved: kept as found and written back
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<can_overload_frame> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 4 (CAN_and_General §3.9); layout: format-notes §12.1.
struct can_driver_statistic {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::can_driver_statistic;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 64;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;                 ///< +32
  std::optional<std::uint16_t> bus_load;                ///< +34
  std::optional<std::uint32_t> standard_data_frames;    ///< +36, the count of frames of that kind
  std::optional<std::uint32_t> extended_data_frames;    ///< +40, the count of frames of that kind
  std::optional<std::uint32_t> standard_remote_frames;  ///< +44, the count of frames of that kind
  std::optional<std::uint32_t> extended_remote_frames;  ///< +48, the count of frames of that kind
  std::optional<std::uint32_t> error_frames;            ///< +52, the count of frames of that kind
  std::optional<std::uint32_t> overload_frames;         ///< +56, the count of frames of that kind
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<can_driver_statistic> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 5 (CAN_and_General §3.20); layout: format-notes §12.1 (the trigger
/// times are 8 bytes wide, as the 2026 edition prints them; the 2021 edition
/// printed 4).
struct app_trigger {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::app_trigger;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 56;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint64_t> pre_trigger_time;   ///< +32
  std::optional<std::uint64_t> post_trigger_time;  ///< +40
  std::optional<std::uint16_t> channel;            ///< +48
  std::optional<std::uint16_t> flags;              ///< +50: 0 single, 1 start, 2 stop logging
  std::optional<std::uint32_t> app_secific2;       ///< +52, spelled as the document spells it
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<app_trigger> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 31 (CAN_and_General §3.10); layout: format-notes §12.1.
struct can_driver_error {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::can_driver_error;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 40;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;     ///< +32
  std::optional<std::uint8_t> tx_errors;    ///< +34
  std::optional<std::uint8_t> rx_errors;    ///< +35
  std::optional<std::uint32_t> error_code;  ///< +36 (CAN_and_General §3.1.2)
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<can_driver_error> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 44 (CAN_and_General §3.12); layout: format-notes §12.1.
struct can_driver_hw_sync {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::can_driver_hw_sync;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 40;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;  ///< +32
  std::optional<std::uint8_t> flags;     ///< +34: 1 sent, 2 received, 4 received from this hardware
  std::optional<std::uint8_t> dummy;     ///< +35, reserved: kept as found and written back
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<can_driver_hw_sync> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 73 (CAN_and_General §3.6); layout: format-notes §12.1.
struct can_error_frame_ext {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::can_error_frame_ext;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 64;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;             ///< +32
  std::optional<std::uint16_t> length;              ///< +34
  std::optional<std::uint32_t> flags;               ///< +36
  std::optional<std::uint8_t> ecc;                  ///< +40
  std::optional<std::uint8_t> position;             ///< +41
  std::optional<std::uint8_t> dlc;                  ///< +42
  std::optional<std::uint8_t> reserved1;            ///< +43, reserved: kept as found and written back
  std::optional<std::uint32_t> frame_length_in_ns;  ///< +44
  std::optional<std::uint32_t> id;                  ///< +48
  std::optional<std::uint16_t> flags_ext;           ///< +52
  std::optional<std::uint16_t> reserved2;           ///< +54, reserved: kept as found and written back
  std::optional<std::array<std::byte, 8>> data;     ///< +56
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<can_error_frame_ext> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 74 (CAN_and_General §3.11); layout: format-notes §12.1.
struct can_driver_error_ext {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::can_driver_error_ext;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 64;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;                   ///< +32
  std::optional<std::uint8_t> tx_errors;                  ///< +34
  std::optional<std::uint8_t> rx_errors;                  ///< +35
  std::optional<std::uint32_t> error_code;                ///< +36
  std::optional<std::uint32_t> flags;                     ///< +40
  std::optional<std::uint8_t> state;                      ///< +44
  std::optional<std::uint8_t> reserved1;                  ///< +45, reserved: kept as found and written back
  std::optional<std::uint16_t> reserved2;                 ///< +46, reserved: kept as found and written back
  std::optional<std::array<std::uint32_t, 4>> reserved3;  ///< +48, present when all 16 bytes are
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<can_driver_error_ext> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 86 (CAN_and_General §3.3); layout: format-notes §12.1.
struct can_message2 {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::can_message2;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 56;
  /// A DLC above this flags exceeds_documented_max: the DLC counts the valid
  /// data bytes, at most 8 (CAN_and_General §3.3).
  static constexpr std::uint32_t documented_max_dlc = 8;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;          ///< +32
  std::optional<std::uint8_t> flags;             ///< +34, see can_flag_rtr()
  std::optional<std::uint8_t> dlc;               ///< +35, as stored; above 8 flagged
  std::optional<std::uint32_t> id;               ///< +36, as type 1's id
  std::optional<std::array<std::byte, 8>> data;  ///< +40, always 8 bytes
  std::optional<std::uint32_t> frame_length;     ///< +48, ns
  std::optional<std::uint8_t> bit_count;         ///< +52
  std::optional<std::uint8_t> reserved1;         ///< +53, reserved: kept as found and written back
  std::optional<std::uint16_t> reserved2;        ///< +54, reserved: kept as found and written back
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// The data bytes the DLC names, at most 8 (see can_message::valid_data()).
  std::span<const std::byte> valid_data() const& noexcept { return detail::can_valid_data(data, dlc); }
  /// Deleted: the span would point into a temporary struct.
  std::span<const std::byte> valid_data() const&& = delete;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<can_message2> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 129 (CAN_and_General §3.13); layout: format-notes §12.1.
struct can_settings_changed {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::can_settings_changed;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 48;
  /// The change type the document lists as -1 (no valid change), in its 8-bit member.
  static constexpr std::uint8_t change_type_invalid = 0xFF;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;              ///< +32
  std::optional<std::uint8_t> change_type;           ///< +34: 0 reset, 1 bit timing changed, 0xFF invalid
  std::optional<can_fd_ext_frame_data> bit_timings;  ///< +36, present when all 8 bytes are
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<can_settings_changed> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// @file
/// @section objects_canfd64 The CAN FD 64 objects
/// The CAN FD 64 objects (types 101 and 104; docs/format-notes.md §13). Their
/// fixed part (72 / 76 bytes) is read by the member rule above; after it the
/// object holds its data, as many bytes as the valid data bytes member says
/// (at most 64), and an 8-byte extension block wherever the extension data
/// offset member points, measured from the object's start.
///
/// Decoding, bounded by the object's size (osz) alone:
/// - Below the fixed part: no data, no extension block, fixed_part_short;
///   the valid data bytes and the offset are not used, and `trailing` runs
///   from the last present member's end, as for the fixed-size objects.
/// - `data` is the bytes [F, F + min(valid data bytes, 64)), F the fixed
///   part's size, cut at osz; a cut flags data_truncated, and a valid data
///   bytes member above 64 flags exceeds_documented_max.
/// - `ext_frame_data` is present when the offset is not 0 and the object
///   holds the 8 bytes at it; one starting before the data's end
///   (F + min(valid data bytes, 64)), in the fixed part included, is read
///   there all the same and flags ext_overlaps.
/// - `trailing` is the bytes after the data and after the extension block
///   (when present), whichever ends later.
/// - `data_gap` is the bytes between the data's end and an extension block
///   starting after it (in the full form below, the structure's unused data
///   bytes); absent when there is no block or it starts at or before the
///   data's end. Non-zero gap bytes that no form writes back (the block not
///   at F + 64) flag data_gap_dropped.
///
/// Encoding writes the form encode_options::can_fd_form names; the valid data
/// bytes member is written from `data` (at most 64 bytes, else
/// invalid_object; an absent `data` is empty) and the offset from the form,
/// never from the struct's own two members; the DLC is the struct's.
/// - full (the default): the whole C structure (144 / 152 bytes): the data,
///   then, when `ext_frame_data` is present, `data_gap` when it fills the
///   rest of the 64 bytes exactly (else zeros to 64 bytes), the block at
///   F + 64 with the offset F + 64 and `trailing` right after the block;
///   without a block, the offset 0 and `trailing` right after the data. The
///   object is widened with zeros to the structure's size when shorter.
/// - compact (the form real logs hold): the data, then the block right after
///   it (zeros when `ext_frame_data` is absent) with the offset F + the data's
///   size, then `trailing`; nothing else (`data_gap` is never written).
///
/// So a decode then encode gives a full-form object (with or without its
/// block, its gap included) back byte for byte under full, and a compact one
/// under compact; the full form is the lossless one for an object with a
/// gap. Any other object is written in the form asked for, its gap written
/// as zeros or left out (flagged data_gap_dropped on decode when non-zero);
/// that includes an object whose offset dangles (not 0, its block past the
/// object's end: no block on decode, nothing flagged, everything after the
/// data trailing), written with the offset 0 under full and with a zero
/// block at F + the data's size under compact.
/// A struct flagged fixed_part_short is written as it was decoded (header,
/// present members, `trailing`); holding `data`, `data_gap` or
/// `ext_frame_data`, or reaching the fixed part's size with its last present
/// member's end plus `trailing`, it is invalid_object. `trailing` may lie in
/// `out` (it is moved first); `data` lying in `out` is invalid_argument in
/// either form, and `data_gap` lying in `out` is invalid_argument when the
/// full form writes it back (the block present and the gap filling the rest
/// of the 64 bytes), both refused before anything is written; a gap the
/// encode does not write may lie in `out`.
///
/// `data`, `data_gap` and `trailing` point into the bytes the struct was
/// decoded from and are valid exactly as long as those are
/// (blfx/object.hpp); every other member is a copy held by the struct.

/// Type 101 (CAN_and_General §3.4); layout: format-notes §13. Its data,
/// extension block and two encoded forms: @ref objects_canfd64.
struct can_fd_message64 {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::can_fd_message64;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 72;
  /// The most data bytes the document allows: a valid data bytes member
  /// above it flags exceeds_documented_max, and a `data` longer than it is
  /// not written (invalid_object).
  static constexpr std::uint32_t documented_max_data = 64;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint8_t> channel;                  ///< +32
  std::optional<std::uint8_t> dlc;                      ///< +33, as stored
  std::optional<std::uint8_t> valid_data_bytes;         ///< +34; decoded as found, written from `data`
  std::optional<std::uint8_t> tx_count;                 ///< +35: bits 0-3 attempts needed, 4-7 maximum
  std::optional<std::uint32_t> id;                      ///< +36
  std::optional<std::uint32_t> frame_length;            ///< +40, ns
  std::optional<std::uint32_t> flags;                   ///< +44 (bit 12 FDF, 13 BRS, 14 ESI, ...)
  std::optional<std::uint32_t> btr_cfg_arb;             ///< +48
  std::optional<std::uint32_t> btr_cfg_data;            ///< +52
  std::optional<std::uint32_t> time_offset_brs_ns;      ///< +56
  std::optional<std::uint32_t> time_offset_crc_del_ns;  ///< +60
  std::optional<std::uint16_t> bit_count;               ///< +64
  std::optional<std::uint8_t> dir;                      ///< +66
  std::optional<std::uint8_t> ext_data_offset;          ///< +67; decoded as found, written from the form
  std::optional<std::uint32_t> crc;                     ///< +68
  std::optional<std::span<const std::byte>> data;       ///< at +72
  std::optional<std::span<const std::byte>> data_gap;   ///< between the data and the block
  std::optional<can_fd_ext_frame_data> ext_frame_data;  ///< at the offset
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<can_fd_message64> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 104 (CAN_and_General §3.7); layout: format-notes §13. `flags` is 2
/// bytes wide: the low 16 bits of type 73's flags (§3.6). Its data,
/// extension block and two encoded forms: @ref objects_canfd64.
struct can_fd_error_frame64 {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::can_fd_error_frame64;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 76;
  /// The most data bytes the document allows, as can_fd_message64's.
  static constexpr std::uint32_t documented_max_data = 64;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint8_t> channel;                  ///< +32
  std::optional<std::uint8_t> dlc;                      ///< +33, as stored
  std::optional<std::uint8_t> valid_data_bytes;         ///< +34; decoded as found, written from `data`
  std::optional<std::uint8_t> ecc;                      ///< +35
  std::optional<std::uint16_t> flags;                   ///< +36
  std::optional<std::uint16_t> error_code_ext;          ///< +38
  std::optional<std::uint16_t> ext_flags;               ///< +40: bit 0 FDF, 1 BRS, 2 ESI, 3 data phase, 4 FD channel
  std::optional<std::uint8_t> ext_data_offset;          ///< +42; decoded as found, written from the form
  std::optional<std::uint8_t> reserved1;                ///< +43, reserved: kept as found and written back
  std::optional<std::uint32_t> id;                      ///< +44
  std::optional<std::uint32_t> frame_length;            ///< +48, ns
  std::optional<std::uint32_t> btr_cfg_arb;             ///< +52
  std::optional<std::uint32_t> btr_cfg_data;            ///< +56
  std::optional<std::uint32_t> time_offset_brs_ns;      ///< +60
  std::optional<std::uint32_t> time_offset_crc_del_ns;  ///< +64
  std::optional<std::uint32_t> crc;                     ///< +68
  std::optional<std::uint16_t> error_position;          ///< +72
  std::optional<std::uint16_t> reserved2;               ///< +74, reserved: kept as found and written back
  std::optional<std::span<const std::byte>> data;       ///< at +76
  std::optional<std::span<const std::byte>> data_gap;   ///< between the data and the block
  std::optional<can_fd_ext_frame_data> ext_frame_data;  ///< at the offset
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<can_fd_error_frame64> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// @file
/// @section objects_canxl The CAN XL objects
/// The CAN XL objects (types 139 and 140; CAN_and_General §3.39, §3.40, 2026
/// edition; docs/format-notes.md §11, §12.1). Each has the version-3 header,
/// whose field at +20 (header.client_index_or_static_size) is the size of the
/// static part: decoded as found, never used to find the data, always
/// written as static_part_size. On disk the fixed part is the static part
/// (disk_fixed_size bytes with the header), then mDataLength data bytes,
/// then any trailing bytes. They follow the variable-length rules of the
/// general objects (objects/general.hpp, type 128; @ref objects_variable): a member is present
/// only when the object holds all its bytes, an object shorter than its
/// fixed part has no data and is flagged fixed_part_short, and encoding
/// writes the whole fixed part (gaps zero), mDataLength from `data` (a span
/// of more than 65535 bytes is errc::invalid_object), the data, then
/// `trailing`. A decode flags exceeds_documented_max when the data holds
/// more than 2048 bytes (the documents' maximum); such a struct is still
/// written.

/// The bit timing of one CAN XL phase (struct VBLCANXLBitTimingData): the
/// configuration (bits 0..15 TSEG1, 16..31 TSEG2, 32..47 SJW) and the
/// hardware channel settings (bits 0..15 prescaler, 16..31 quartz frequency
/// in MHz), kept as found.
struct can_xl_bit_timing_data {
  std::uint64_t bit_timing_configuration = 0;   ///< +0: bits 0..15 TSEG1, 16..31 TSEG2, 32..47 SJW, 48..55 internal use
  std::uint64_t hardware_channel_settings = 0;  ///< +8: bits 0..15 prescaler, 16..31 quartz frequency in MHz

  /// Equal when both words are equal.
  friend constexpr bool operator==(const can_xl_bit_timing_data&, const can_xl_bit_timing_data&) = default;
};

/// Type 139 (CAN_and_General §3.39). A decode also checks the frame's own
/// relations and flags each it finds broken (frame_inconsistent or
/// exceeds_documented_max; object.hpp lists them); only when the flags, the
/// DLC and the data length are all present. The data maximum (more than
/// 2048 bytes flags exceeds_documented_max) is checked on every decode.
/// The CAN XL rules: @ref objects_canxl.
struct can_xl_channel_frame {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::can_xl_channel_frame;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 136;
  /// The static part's size, written into the version-3 header's field at
  /// +20 (`header.client_index_or_static_size`) whatever the struct holds
  /// there: disk_fixed_size less the 32-byte header.
  static constexpr std::uint16_t static_part_size = 104;
  /// The most data bytes the documents allow: a decode whose data holds more
  /// flags exceeds_documented_max; such a struct is still written.
  static constexpr std::uint32_t documented_max_data = 2048;
  static constexpr std::uint32_t documented_max_xl_dlc = 2047;  ///< data length DLC + 1 at most 2048
  static constexpr std::uint32_t documented_max_dlc = 15;       ///< CAN, CAN FD and remote frames
  static constexpr std::uint32_t flag_remote = 1u << 4;         ///< mFlags bit 4, CAN remote frame
  static constexpr std::uint32_t flag_fdf = 1u << 12;           ///< mFlags bit 12, CAN FD frame
  static constexpr std::uint32_t flag_xlf = 1u << 22;           ///< mFlags bit 22, CAN XL frame

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint8_t> channel;                   ///< +32
  std::optional<std::uint8_t> tx_count;                  ///< +33: bits 0..3 attempts needed, 4..7 maximum
  std::optional<std::uint8_t> dir;                       ///< +34: 0 Rx, 1 Tx
  std::optional<std::uint32_t> frame_length;             ///< +36, ns
  std::optional<std::uint16_t> bit_count;                ///< +40
  std::optional<std::uint32_t> id;                       ///< +44
  std::optional<std::uint8_t> sdt;                       ///< +48
  std::optional<std::uint16_t> dlc;                      ///< +50
  std::optional<std::uint16_t> data_length;              ///< +52; written from `data`
  std::optional<std::uint16_t> sbc;                      ///< +54
  std::optional<std::uint16_t> pcrc;                     ///< +56
  std::optional<std::uint8_t> vcid;                      ///< +58
  std::optional<std::uint32_t> af;                       ///< +60
  std::optional<std::uint8_t> stuff_count;               ///< +64
  std::optional<std::uint32_t> fcrc;                     ///< +68
  std::optional<std::uint32_t> time_offset_brs_ns;       ///< +72
  std::optional<std::uint32_t> time_offset_crc_del_ns;   ///< +76
  std::optional<std::uint32_t> flags;                    ///< +80
  std::optional<std::uint32_t> reserved;                 ///< +84, reserved: kept as found and written back
  std::optional<can_xl_bit_timing_data> arbitration_data;  ///< +88
  std::optional<can_xl_bit_timing_data> fd_phase_data;     ///< +104
  std::optional<can_xl_bit_timing_data> xl_phase_data;     ///< +120
  /// The data bytes right after the fixed part, as many as the data length
  /// member says; absent when the object is fixed_part_short. Written with
  /// `data_length` from its size; more than 65535 bytes is invalid_object.
  std::optional<std::span<const std::byte>> data;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<can_xl_channel_frame> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 140 (CAN_and_General §3.40). Its data length depends on where the
/// error occurred, so no relation between it and the DLC is checked; its
/// CAN XL bit is mMessageFlags bit 6. The CAN XL rules: @ref objects_canxl.
struct can_xl_channel_error_frame {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::can_xl_channel_error_frame;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 144;
  /// The static part's size, as can_xl_channel_frame's (disk_fixed_size less
  /// the 32-byte header).
  static constexpr std::uint16_t static_part_size = 112;
  /// The most data bytes the documents allow, as can_xl_channel_frame's.
  static constexpr std::uint32_t documented_max_data = 2048;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint8_t> channel;                     ///< +32
  std::optional<std::uint32_t> validity_flags;             ///< +36
  std::optional<std::uint16_t> error_code;                 ///< +40
  std::optional<std::uint16_t> error_position;             ///< +42
  std::optional<std::uint32_t> message_flags;              ///< +44
  std::optional<std::uint32_t> frame_length;               ///< +48, ns
  std::optional<std::uint32_t> id;                         ///< +52
  std::optional<std::uint8_t> ads;                         ///< +56
  std::optional<std::uint8_t> sdt;                         ///< +57
  std::optional<std::uint16_t> dlc;                        ///< +58
  std::optional<std::uint16_t> data_length;                ///< +60; written from `data`
  std::optional<std::uint16_t> sbc;                        ///< +62
  std::optional<std::uint16_t> pcrc;                       ///< +64
  std::optional<std::uint8_t> vcid;                        ///< +66
  std::optional<std::uint32_t> af;                         ///< +68
  std::optional<std::uint32_t> fcrc;                       ///< +72
  std::optional<std::uint8_t> fcp;                         ///< +76
  std::optional<std::uint8_t> das;                         ///< +77
  std::optional<std::uint32_t> time_offset_arb2data_ns;    ///< +80
  std::optional<std::uint32_t> time_offset_data2arb_ns;    ///< +84
  std::optional<std::uint32_t> reserved;                   ///< +88, reserved: kept as found and written back
  std::optional<can_xl_bit_timing_data> arbitration_data;  ///< +96
  std::optional<can_xl_bit_timing_data> fd_phase_data;     ///< +112
  std::optional<can_xl_bit_timing_data> xl_phase_data;     ///< +128
  /// The data bytes, as can_xl_channel_frame's `data`.
  std::optional<std::span<const std::byte>> data;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<can_xl_channel_error_frame> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

}  // namespace blfx

#endif
