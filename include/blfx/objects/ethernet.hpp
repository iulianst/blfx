/// @file
/// Typed structs for the objects of the Ethernet document (docs/format-notes.md
/// §12.2).
///
/// The fixed-size objects (types 103, 114, 133, 134, 136, 137 and 141) follow
/// the rules of the fixed-size CAN objects (blfx/objects/can.hpp): the
/// object's header and its
/// members in the measured order and width, named after the document's
/// members; a member present only when the object holds all its bytes;
/// fixed_part_short on an object shorter than its structure; `trailing` from
/// the end of the last present member to the object's end; and on encode the
/// type's header, the present members, zero in the alignment gaps before the
/// last present member, then `trailing`, widened with zeros to the whole
/// structure only when every member is present and the struct is not
/// fixed_part_short (docs/format-notes.md §11).
///
/// The variable-length objects (types 71, 102 and 120 to 123) follow the rules
/// of the variable-length general objects (blfx/objects/general.hpp,
/// @ref objects_variable): a fixed
/// part (the 32-bit C structure, its pointer slot zero, for type 71; that
/// structure up to its pointer for 102 and 120 to 123), then the frame bytes
/// directly after it. The frame's length member is decoded as found and
/// written from the frame span; it is 2 bytes wide, so a frame above 65535
/// bytes is errc::invalid_object. A length running past the object's end makes
/// the decode fail with errc::corrupt_object (the object itself stays
/// readable). An object shorter than its fixed part has no frame and is
/// flagged fixed_part_short; a struct still flagged fixed_part_short is
/// written as it was decoded, and holding a frame then, or reaching the fixed
/// part's size with its last present member's end plus its trailing bytes,
/// is errc::invalid_object. The trailing bytes may lie in the output buffer
/// (an in-place re-encode); a frame lying there is errc::invalid_argument.
/// `trailing` and the frame span point into the bytes the struct was decoded
/// from and are valid exactly as long as those are (blfx/object.hpp).
///
/// The structure-length member at +32 of types 102 and 120 to 123 is reported
/// as found and never used to locate anything. For 120 to 123 the encoder
/// writes 30 there, whatever the struct holds, in a whole fixed part, and in
/// a struct flagged fixed_part_short when the struct holds the member (one
/// that does not hold it has it written as zero, as any absent member before
/// a present one, or not at all when no member follows). So a decoded object
/// holding another value comes back with 30 there: with type 71's pointer
/// slot and tail padding (written as zero), the only bytes a decode then
/// encode of an object of these types changes besides those the header rules
/// of docs/format-notes.md §11 change (the header of an object flagged
/// header_mismatch). For 102 the encoder writes the
/// struct's value, 18 unless set (docs/format-notes.md §12.2).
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
#ifndef BLFX_OBJECTS_ETHERNET_HPP
#define BLFX_OBJECTS_ETHERNET_HPP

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

// ---------------------------------------------------------------------------
// The fixed-size Ethernet objects.

/// Type 103 (Ethernet §3.2); layout: format-notes §12.2. The link-up duration
/// arrived with revision 1.5 of the document: an older 48-byte object decodes
/// with it absent (and, being shorter than the 56-byte structure, flagged
/// fixed_part_short) and re-encodes as the same 48 bytes. A struct with
/// link_up_duration left empty encodes as the older 48-byte form.
struct ethernet_status {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::ethernet_status;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 56;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;           ///< +32
  /// +34, which members are valid (Ethernet §3.2): bit 0 link status, 1 bit
  /// rate, 2 Ethernet PHY, 3 duplex, 4 MDI type, 5 connector, 6 clock mode,
  /// 7 pairs, 8 hardware channel, 9 link-up duration.
  std::optional<std::uint16_t> flags;
  std::optional<std::uint8_t> link_status;        ///< +36
  std::optional<std::uint8_t> ethernet_phy;       ///< +37
  std::optional<std::uint8_t> duplex;             ///< +38
  std::optional<std::uint8_t> mdi;                ///< +39
  std::optional<std::uint8_t> connector;          ///< +40
  std::optional<std::uint8_t> clock_mode;         ///< +41
  std::optional<std::uint8_t> pairs;              ///< +42
  std::optional<std::uint8_t> hardware_channel;   ///< +43
  std::optional<std::uint32_t> bitrate;           ///< +44, kbit/s
  std::optional<std::uint64_t> link_up_duration;  ///< +48, ns; absent in 48-byte objects
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<ethernet_status> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 133 (Ethernet §3.3); layout: format-notes §12.2. Byte 39 is tail
/// padding (trailing).
struct ethernet_phy_state {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::ethernet_phy_state;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 40;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;          ///< +32
  std::optional<std::uint16_t> flags;            ///< +34: bit 0 PHY state, 1 PHY event, 2 hardware channel valid
  std::optional<std::uint8_t> phy_state;         ///< +36
  std::optional<std::uint8_t> phy_event;         ///< +37
  std::optional<std::uint8_t> hardware_channel;  ///< +38
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<ethernet_phy_state> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 114 (Ethernet §3.4); layout: format-notes §12.2. Bytes 34..39 are an
/// alignment gap (written as zero), 100..103 tail padding (trailing).
struct ethernet_statistic {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::ethernet_statistic;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 104;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;           ///< +32
  std::optional<std::uint64_t> rcv_ok_hw;         ///< +40
  std::optional<std::uint64_t> xmit_ok_hw;        ///< +48
  std::optional<std::uint64_t> rcv_error_hw;      ///< +56
  std::optional<std::uint64_t> xmit_error_hw;     ///< +64
  std::optional<std::uint64_t> rcv_bytes_hw;      ///< +72
  std::optional<std::uint64_t> xmit_bytes_hw;     ///< +80 (the document prints mtXmitBytes_HW)
  std::optional<std::uint64_t> rcv_no_buffer_hw;  ///< +88
  std::optional<std::int16_t> sqi;                ///< +96
  std::optional<std::uint16_t> hardware_channel;  ///< +98
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<ethernet_statistic> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 134 (Ethernet §3.10, 2026 edition); layout: format-notes §12.2. Byte
/// 43 is an alignment gap (written as zero). Flag bits the document does not
/// list are kept as found.
struct macsec_status {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::macsec_status;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 48;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;  ///< +32
  /// +34, which members are valid (Ethernet §3.10): bit 0 hardware channel,
  /// 1 link-up duration (no such member; format-notes §22), 2 MACsec status,
  /// 3 secure channel ID (SCI), 4 association number (AN).
  std::optional<std::uint16_t> flags;
  std::optional<std::uint8_t> link_status;       ///< +36, a state code from 0 to 10: the link states, then the secure association events (Ethernet §3.10; format-notes §12.2)
  std::optional<std::array<std::byte, 6>> addr;  ///< +37, the address part of the secure channel ID
  std::optional<std::uint16_t> port;             ///< +44, the SCI port number
  std::optional<std::uint8_t> an;                ///< +46, the secure association number
  std::optional<std::uint8_t> hardware_channel;  ///< +47
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<macsec_status> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 136 (Ethernet §3.11, 2026 edition); layout: format-notes §12.2.
/// Bytes 37..39 are tail padding (trailing).
struct ten_base_t1s_status {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::ten_base_t1s_status;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 40;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;  ///< +32
  /// +34, the status field: bits 0 to 8 are the PLCA and decode events that
  /// Ethernet §3.11 lists (format-notes §12.2); bits 9 to 15 are reserved and
  /// kept as found.
  std::optional<std::uint16_t> status_field;
  std::optional<std::uint8_t> hardware_channel;  ///< +36
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<ten_base_t1s_status> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 137 (Ethernet §3.12, 2026 edition); layout: format-notes §12.2. Bytes
/// 34..35 are an alignment gap (written as zero), 46..47 tail padding
/// (trailing). The hardware channel is 2 bytes wide, as measured; the
/// document prints uint8_t.
struct ten_base_t1s_statistic {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::ten_base_t1s_statistic;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 48;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;                   ///< +32
  std::optional<std::uint32_t> remote_jabber_count;       ///< +36
  std::optional<std::uint32_t> corrupted_transmit_count;  ///< +40
  std::optional<std::uint16_t> hardware_channel;          ///< +44
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<ten_base_t1s_statistic> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 141 (Ethernet §3.13, 2026 edition); layout: format-notes §12.2. Bytes
/// 34..39 are an alignment gap (written as zero), 66..71 tail padding
/// (trailing). The document describes the longest cycle time as the "maximum
/// observed shortest cycle in interval".
struct ten_base_t1s_cycle_statistic {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::ten_base_t1s_cycle_statistic;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 72;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;                   ///< +32
  std::optional<std::uint64_t> cycle_counter;             ///< +40
  std::optional<std::uint16_t> observed_empty_cycles;     ///< +48
  std::optional<std::uint16_t> observed_cycles;           ///< +50
  std::optional<std::uint32_t> curr_shortest_cycle_time;  ///< +52
  std::optional<std::uint32_t> curr_longest_cycle_time;   ///< +56
  std::optional<std::uint32_t> flags;                     ///< +60, special events; kept as found
  std::optional<std::uint16_t> hardware_channel;          ///< +64
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<ten_base_t1s_cycle_statistic> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

// ---------------------------------------------------------------------------
// The variable-length Ethernet objects.

/// Type 71 (Ethernet §3.1); layout: format-notes §12.2. Fixed part 64 bytes
/// (56..59 the pointer slot, 60..63 the 32-bit structure's tail padding, both
/// written as zero). The document states at most 1582 payload bytes: a decode
/// of a longer payload flags the struct exceeds_documented_max, and such a
/// struct is still written.
struct ethernet_frame {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::ethernet_frame;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 64;
  /// The most payload bytes the document states: a decode of a longer
  /// payload flags exceeds_documented_max; such a struct is still written.
  static constexpr std::uint32_t documented_max_payload = 1582;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::array<std::byte, 6>> source_address;       ///< +32, network byte order
  std::optional<std::uint16_t> channel;                         ///< +38
  std::optional<std::array<std::byte, 6>> destination_address;  ///< +40, network byte order
  std::optional<std::uint16_t> dir;                             ///< +46: 0 Rx, 1 Tx, 2 TxRq
  std::optional<std::uint16_t> ether_type;                      ///< +48 (the document's mType)
  std::optional<std::uint16_t> tpid;                            ///< +50
  std::optional<std::uint16_t> tci;                             ///< +52
  std::optional<std::uint16_t> payload_length;                  ///< +54; decoded as found, written from `payload`
  /// The frame's payload, right after the fixed part, as many bytes as
  /// `payload_length` says; absent when the object is fixed_part_short, and
  /// written as empty when absent.
  std::optional<std::span<const std::byte>> payload;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<ethernet_frame> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 102 (Ethernet §3.5); layout: format-notes §12.2. Fixed part 52 bytes,
/// no gap. The 2-byte member at +46 is not in the document (reserved_46, kept
/// as found). The structure length at +32 is written as the struct holds it:
/// 18 unless set (the fixed part after the header less the member itself,
/// 52 - 32 - 2; a choice between 18 and 22, format-notes §12.2); empty, as any absent member, it is written as zero. A
/// code-built struct flagged fixed_part_short that holds only trailing bytes
/// is written with its struct_length (18 unless set) at +32 and the trailing
/// bytes after it, unless the caller resets struct_length; a type-120 struct
/// built the same way gets its trailing bytes at +32. The document states no
/// maximum for the frame.
struct ethernet_rx_error {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::ethernet_rx_error;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 52;
  /// The structure length a struct holds unless set: the fixed part after
  /// the header less the member itself (52 - 32 - 2).
  static constexpr std::uint16_t default_struct_length = 18;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> struct_length = default_struct_length;  ///< +32; written as held
  std::optional<std::uint16_t> channel;                                ///< +34
  std::optional<std::uint16_t> dir;                                    ///< +36: 0 Rx
  std::optional<std::uint16_t> hardware_channel;                       ///< +38
  std::optional<std::uint32_t> fcs;                                    ///< +40
  std::optional<std::uint16_t> frame_data_length;  ///< +44; decoded as found, written from `frame_data`
  std::optional<std::uint16_t> reserved_46;        ///< +46, not in the document
  std::optional<std::uint32_t> error;              ///< +48: 1 data length, 2 CRC, 3 invalid data, 4 collision
  /// The received frame's bytes, right after the fixed part, as many as
  /// `frame_data_length` says; absent when the object is fixed_part_short,
  /// and written as empty when absent.
  std::optional<std::span<const std::byte>> frame_data;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<ethernet_rx_error> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Types 120 and 121 (Ethernet §3.6, §3.7: the extended-logging frame and the
/// forwarded frame, one structure); layout: format-notes §12.2. Fixed part 64
/// bytes, no gap. `kind` is the number the object carries and the number
/// written (ethernet_frame_ex or ethernet_frame_forwarded). The structure
/// length at +32 is decoded as found and written as written_struct_length
/// (30): always in a whole fixed part, in a short struct when it holds the
/// member (see the top of this file). The document states at most
/// 1612 frame bytes: a decode of a longer frame flags the struct
/// exceeds_documented_max, and such a struct is still written.
struct ethernet_frame_ex {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::ethernet_frame_ex;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 64;
  /// The most frame bytes the document states: a decode of a longer frame
  /// flags exceeds_documented_max; such a struct is still written.
  static constexpr std::uint32_t documented_max_frame = 1612;
  /// The structure length the encoder writes at +32 whenever the struct
  /// holds the member (and in a whole fixed part), whatever `struct_length`
  /// holds (see the file text).
  static constexpr std::uint16_t written_struct_length = 30;
  /// True for the type numbers this struct decodes and writes: 120 and 121.
  static constexpr bool accepts_type(std::uint32_t number) noexcept { return number == 120 || number == 121; }

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  /// The object's type number: the one decoded, and the one written
  /// (ethernet_frame_ex or ethernet_frame_forwarded).
  object_type kind = object_type::ethernet_frame_ex;
  std::optional<std::uint16_t> struct_length;     ///< +32; decoded as found, written as 30
  std::optional<std::uint16_t> flags;             ///< +34: bits 1 to 4 say which members are valid
  std::optional<std::uint16_t> channel;           ///< +36
  std::optional<std::uint16_t> hardware_channel;  ///< +38
  std::optional<std::uint64_t> frame_duration;    ///< +40, ns
  std::optional<std::uint32_t> frame_checksum;    ///< +48
  std::optional<std::uint16_t> dir;               ///< +52: 0 Rx, 1 Tx, 2 TxRq
  std::optional<std::uint16_t> frame_length;      ///< +54; decoded as found, written from `frame_data`
  std::optional<std::uint32_t> frame_handle;      ///< +56
  std::optional<std::uint32_t> reserved;          ///< +60, reserved: kept as found and written back
  /// The frame's bytes, right after the fixed part, as many as
  /// `frame_length` says; absent when the object is fixed_part_short, and
  /// written as empty when absent.
  std::optional<std::span<const std::byte>> frame_data;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<ethernet_frame_ex> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Types 122 and 123 (Ethernet §3.8, §3.9: the extended-logging error and the
/// forwarded error, one structure); layout: format-notes §12.2. As
/// ethernet_frame_ex (`kind` ethernet_error_ex or ethernet_error_forwarded),
/// with the error code at +60.
struct ethernet_error_ex {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::ethernet_error_ex;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 64;
  /// The most frame bytes the document states, as ethernet_frame_ex's.
  static constexpr std::uint32_t documented_max_frame = 1612;
  /// The structure length the encoder writes at +32, as ethernet_frame_ex's.
  static constexpr std::uint16_t written_struct_length = 30;
  /// True for the type numbers this struct decodes and writes: 122 and 123.
  static constexpr bool accepts_type(std::uint32_t number) noexcept { return number == 122 || number == 123; }

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  /// The object's type number: the one decoded, and the one written
  /// (ethernet_error_ex or ethernet_error_forwarded).
  object_type kind = object_type::ethernet_error_ex;
  std::optional<std::uint16_t> struct_length;     ///< +32; decoded as found, written as 30
  std::optional<std::uint16_t> flags;             ///< +34: bits 1 to 4 say which members are valid
  std::optional<std::uint16_t> channel;           ///< +36
  std::optional<std::uint16_t> hardware_channel;  ///< +38
  std::optional<std::uint64_t> frame_duration;    ///< +40, ns
  std::optional<std::uint32_t> frame_checksum;    ///< +48
  std::optional<std::uint16_t> dir;               ///< +52: 0 Rx, 1 Tx, 2 TxRq
  std::optional<std::uint16_t> frame_length;      ///< +54; decoded as found, written from `frame_data`
  std::optional<std::uint32_t> frame_handle;      ///< +56
  std::optional<std::uint32_t> error;             ///< +60: 1 data length, 2 CRC, 3 invalid data, 4 collision
  /// The frame's bytes, as ethernet_frame_ex's `frame_data`.
  std::optional<std::span<const std::byte>> frame_data;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<ethernet_error_ex> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

}  // namespace blfx

#endif
