/// @file
/// Typed structs for the objects of the LIN document (docs/format-notes.md
/// §12.4): types 11 to 21, 42, 43, 54, 57 to 64, 75, 87 to 89 and 105, and
/// the four common LIN event structures (LIN §3.1.4 to §3.1.7; @ref
/// objects_lin_events) the objects
/// hold as one member each. The objects with versioned layouts (17, 57, 58,
/// 60, 61) come after the others; their own comment block says how their
/// versions are read and written (@ref objects_lin_versioned).
///
/// All twenty-seven are fixed-size and follow the rules of the fixed-size CAN
/// objects (blfx/objects/can.hpp): the object's header and its members in the
/// measured order and width, named after the document's members; a member
/// present only when the object holds all its bytes (a nested event
/// structure only when it holds all of that structure); fixed_part_short on
/// an object shorter than its structure; `trailing` from the end of the last
/// present member to the object's end; and on encode the type's header, the
/// present members, zero in the alignment gaps before the last present
/// member, then `trailing`, widened with zeros to the whole structure only
/// when every member is present and the struct is not fixed_part_short. A
/// decode then encode gives the input back byte for byte except for non-zero
/// bytes in an alignment gap between two present members (bytes 34..35 of
/// type 43, 34..39 of type 54), which come back as zero (docs/format-notes.md
/// §11, §12.4).
///
/// The data arrays are held whole: the frame length (`dlc`) of types 11 and
/// 12, and the message descriptor's frame length in types 57, 60 and 61, is
/// reported as found and never cuts the 8-byte data array, and a frame length
/// above 8 flags the struct exceeds_documented_max (the array holds the
/// frame's data bytes, LIN §3.2.1, §3.2.2, §3.3, §3.4, §3.5); so does a
/// response byte count above 9 in types 88 and 105 (the 9-byte response
/// array, LIN §3.18, §3.20). Such a struct is still written.
/// Enumerated and bit-field members (direction, LIN §3.1.8; state and reason;
/// sleep flags; checksum model; disturbance type) are held raw.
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
#ifndef BLFX_OBJECTS_LIN_HPP
#define BLFX_OBJECTS_LIN_HPP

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
/// @file
/// @section objects_lin_events The common LIN event structures
/// The common LIN event structures (LIN §3.1.4 to §3.1.7), each nesting the
/// one before it at its start; offsets are relative to the structure. They
/// have no alignment gap. An object holds one as a single member, present
/// only when the object holds all of it.

/// LIN §3.1.4: the common header of LIN bus events, 16 bytes.
///
/// The rules of its group: @ref objects_lin_events.
struct lin_bus_event {
  std::uint64_t sof = 0;                ///< +0, start of the frame or event
  std::uint32_t event_baudrate = 0;     ///< +8, bit/s
  std::uint16_t channel = 0;            ///< +12
  std::array<std::byte, 2> reserved{};  ///< +14, reserved: kept as found and written back

  /// Equal when every member is equal.
  friend constexpr bool operator==(const lin_bus_event&, const lin_bus_event&) = default;
};

/// LIN §3.1.5: a bus event with break field data, 32 bytes.
///
/// The rules of its group: @ref objects_lin_events.
struct lin_synch_field_event {
  blfx::lin_bus_event lin_bus_event;     ///< +0, the nested LIN structure
  std::uint64_t synch_break_length = 0;  ///< +16, ns
  std::uint64_t synch_del_length = 0;    ///< +24, ns

  /// Equal when every member is equal.
  friend constexpr bool operator==(const lin_synch_field_event&, const lin_synch_field_event&) = default;
};

/// LIN §3.1.6: a bus event with LIN header data, 40 bytes.
///
/// The rules of its group: @ref objects_lin_events.
struct lin_message_descriptor {
  blfx::lin_synch_field_event lin_synch_field_event;  ///< +0, the nested LIN structure
  std::uint16_t supplier_id = 0;                       ///< +32
  std::uint16_t message_id = 0;                        ///< +34
  std::uint8_t nad = 0;                                ///< +36
  std::uint8_t id = 0;                                 ///< +37
  std::uint8_t dlc = 0;                                ///< +38, frame length as found
  std::uint8_t checksum_model = 0;                     ///< +39

  /// Equal when every member is equal.
  friend constexpr bool operator==(const lin_message_descriptor&, const lin_message_descriptor&) = default;
};

/// LIN §3.1.7: a bus event with response data byte timestamps, 112 bytes.
/// databyte_timestamps (ns) is held raw: element 0 is the last header byte,
/// elements 1 to 8 the response data bytes D1 to D8 (the document numbers
/// the data bytes' elements one to nine, which a nine-element array holding
/// eight data bytes after element 0 cannot do; format-notes §12.4).
///
/// The rules of its group: @ref objects_lin_events.
struct lin_databyte_timestamp_event {
  blfx::lin_message_descriptor lin_msg_descr_event;    ///< +0, the nested LIN structure
  std::array<std::uint64_t, 9> databyte_timestamps{};  ///< +40

  /// Equal when every member is equal.
  friend constexpr bool operator==(const lin_databyte_timestamp_event&,
                                   const lin_databyte_timestamp_event&) = default;
};

// ---------------------------------------------------------------------------
// The objects.

/// Type 11 (LIN §3.2.1, obsolete); layout: format-notes §12.4. 52..55 tail
/// padding.
struct lin_message {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_message;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 56;
  /// A frame length above this flags exceeds_documented_max: the 8-byte data
  /// array (LIN §3.2.1).
  static constexpr std::uint32_t documented_max_dlc = 8;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;          ///< +32
  std::optional<std::uint8_t> id;                ///< +34
  std::optional<std::uint8_t> dlc;               ///< +35, frame length as found; above 8 flagged
  std::optional<std::array<std::byte, 8>> data;  ///< +36, always 8 bytes
  std::optional<std::uint8_t> fsm_id;            ///< +44
  std::optional<std::uint8_t> fsm_state;         ///< +45
  std::optional<std::uint8_t> header_time;       ///< +46, bit times
  std::optional<std::uint8_t> full_time;         ///< +47, bit times
  std::optional<std::uint16_t> crc;              ///< +48
  std::optional<std::uint8_t> dir;               ///< +50 (LIN §3.1.8)
  std::optional<std::uint8_t> reserved;          ///< +51, reserved: kept as found and written back
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_message> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 12 (LIN §3.2.2, obsolete); layout: format-notes §12.4. The layout of
/// type 11; 52..55 tail padding.
struct lin_crc_error {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_crc_error;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 56;
  /// A frame length above this flags exceeds_documented_max: the 8-byte data
  /// array (LIN §3.2.2).
  static constexpr std::uint32_t documented_max_dlc = 8;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;          ///< +32
  std::optional<std::uint8_t> id;                ///< +34
  std::optional<std::uint8_t> dlc;               ///< +35, frame length as found; above 8 flagged
  std::optional<std::array<std::byte, 8>> data;  ///< +36, always 8 bytes
  std::optional<std::uint8_t> fsm_id;            ///< +44
  std::optional<std::uint8_t> fsm_state;         ///< +45
  std::optional<std::uint8_t> header_time;       ///< +46, bit times
  std::optional<std::uint8_t> full_time;         ///< +47, bit times
  std::optional<std::uint16_t> crc;              ///< +48
  std::optional<std::uint8_t> dir;               ///< +50 (LIN §3.1.8)
  std::optional<std::uint8_t> reserved;          ///< +51, reserved: kept as found and written back
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_crc_error> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 14 (LIN §3.2.3, obsolete); layout: format-notes §12.4. 44..47 tail
/// padding.
struct lin_receive_error {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_receive_error;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 48;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;                      ///< +32
  std::optional<std::uint8_t> id;                            ///< +34
  std::optional<std::uint8_t> dlc;                           ///< +35, frame length as found
  std::optional<std::uint8_t> fsm_id;                        ///< +36
  std::optional<std::uint8_t> fsm_state;                     ///< +37
  std::optional<std::uint8_t> header_time;                   ///< +38, bit times
  std::optional<std::uint8_t> full_time;                     ///< +39, bit times
  std::optional<std::uint8_t> state_reason;                  ///< +40, raw: state bits 0-3, reason bits 4-7
  std::optional<std::uint8_t> offending_byte;                ///< +41
  std::optional<std::uint8_t> short_error;                   ///< +42, 0 short, 1 full
  std::optional<std::uint8_t> timeout_during_dlc_detection;  ///< +43
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_receive_error> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 15 (LIN §3.2.4, obsolete); layout: format-notes §12.4. No gap.
struct lin_send_error {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_send_error;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 40;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;     ///< +32
  std::optional<std::uint8_t> id;           ///< +34
  std::optional<std::uint8_t> dlc;          ///< +35, frame length as found
  std::optional<std::uint8_t> fsm_id;       ///< +36
  std::optional<std::uint8_t> fsm_state;    ///< +37
  std::optional<std::uint8_t> header_time;  ///< +38, bit times
  std::optional<std::uint8_t> full_time;    ///< +39, bit times
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_send_error> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 18 (LIN §3.2.5, obsolete); layout: format-notes §12.4. 44..47 tail
/// padding.
struct lin_sync_error {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_sync_error;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 48;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;                   ///< +32
  std::optional<std::uint16_t> dummy;                     ///< +34, reserved: kept as found and written back
  std::optional<std::array<std::uint16_t, 4>> time_diff;  ///< +36, us; present when all 8 bytes are
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_sync_error> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 21 (LIN §3.2.6, obsolete); layout: format-notes §12.4. 36..39 tail
/// padding.
struct lin_wakeup_event {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_wakeup_event;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 40;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;  ///< +32
  std::optional<std::uint8_t> signal;    ///< +34
  std::optional<std::uint8_t> external;  ///< +35
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_wakeup_event> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 43 (LIN §3.2.7, obsolete); layout: format-notes §12.4. 34..35 an
/// alignment gap.
struct lin_spike_event {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_spike_event;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 40;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;  ///< +32
  std::optional<std::uint32_t> width;    ///< +36, us
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_spike_event> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 64 (LIN §3.2.8, obsolete); layout: format-notes §12.4. 52..55 tail
/// padding.
struct lin_long_dom_signal_event {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_long_dom_signal_event;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 56;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<blfx::lin_bus_event> lin_bus_event;  ///< +32, present when all 16 bytes are
  /// +48, the document's mType: the event's place in its sequence (0
  /// detected, 1 continuation, 2 finished).
  std::optional<std::uint8_t> signal_state;
  std::optional<std::array<std::byte, 3>> reserved;  ///< +49, reserved: kept as found and written back
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_long_dom_signal_event> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 54 (LIN §3.2.9, obsolete); layout: format-notes §12.4. 34..39 an
/// alignment gap, 68..71 tail padding.
struct lin_statistic_event {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_statistic_event;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 72;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;            ///< +32
  std::optional<double> bus_load;                  ///< +40, percent
  std::optional<std::uint32_t> bursts_total;       ///< +48
  std::optional<std::uint32_t> bursts_overrun;     ///< +52
  std::optional<std::uint32_t> frames_sent;        ///< +56
  std::optional<std::uint32_t> frames_received;    ///< +60
  std::optional<std::uint32_t> frames_unanswered;  ///< +64
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_statistic_event> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 62 (LIN §3.8); layout: format-notes §12.4. 52..55 tail padding.
struct lin_wakeup_event2 {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_wakeup_event2;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 56;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<blfx::lin_bus_event> lin_bus_event;  ///< +32, present when all 16 bytes are
  std::optional<std::uint8_t> length_info;           ///< +48, 0 OK, 1 too short, 2 too long
  std::optional<std::uint8_t> signal;                ///< +49
  std::optional<std::uint8_t> external;              ///< +50
  std::optional<std::uint8_t> reserved;              ///< +51, reserved: kept as found and written back
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_wakeup_event2> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 63 (LIN §3.9); layout: format-notes §12.4. No gap.
struct lin_spike_event2 {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_spike_event2;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 56;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<blfx::lin_bus_event> lin_bus_event;  ///< +32, present when all 16 bytes are
  std::optional<std::uint32_t> width;                ///< +48, us
  std::optional<std::uint8_t> internal;              ///< +52, 0 real, 1 simulated
  std::optional<std::array<std::byte, 3>> reserved;  ///< +53, reserved: kept as found and written back
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_spike_event2> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 75 (LIN §3.10); layout: format-notes §12.4. No gap.
struct lin_long_dom_signal_event2 {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_long_dom_signal_event2;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 64;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<blfx::lin_bus_event> lin_bus_event;  ///< +32, present when all 16 bytes are
  /// +48, the document's mType: the event's place in its sequence (0
  /// detected, 1 continuation, 2 finished).
  std::optional<std::uint8_t> signal_state;
  std::optional<std::array<std::byte, 7>> reserved;  ///< +49, reserved: kept as found and written back
  std::optional<std::uint64_t> length;               ///< +56, ns
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_long_dom_signal_event2> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 13 (LIN §3.11); layout: format-notes §12.4. 36..39 tail padding.
struct lin_dlc_info {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_dlc_info;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 40;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;  ///< +32
  std::optional<std::uint8_t> id;        ///< +34
  std::optional<std::uint8_t> dlc;       ///< +35, frame length as found
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_dlc_info> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 42 (LIN §3.12); layout: format-notes §12.4. 36..39 tail padding.
struct lin_checksum_info {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_checksum_info;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 40;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;        ///< +32
  std::optional<std::uint8_t> id;              ///< +34
  std::optional<std::uint8_t> checksum_model;  ///< +35, 0 classic, 1 enhanced, 0xFF unknown
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_checksum_info> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 16 (LIN §3.13); layout: format-notes §12.4. No gap.
struct lin_slave_timeout {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_slave_timeout;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 40;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;          ///< +32
  std::optional<std::uint8_t> slave_id;          ///< +34
  std::optional<std::uint8_t> state_id;          ///< +35
  std::optional<std::uint32_t> follow_state_id;  ///< +36
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_slave_timeout> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 19 (LIN §3.15); layout: format-notes §12.4. No gap.
struct lin_baudrate_event {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_baudrate_event;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 40;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;  ///< +32
  std::optional<std::uint16_t> dummy;    ///< +34, reserved: kept as found and written back
  std::optional<std::int32_t> baudrate;  ///< +36, bit/s, signed
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_baudrate_event> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 20 (LIN §3.16); layout: format-notes §12.4. 36..39 tail padding.
/// `flags` is raw: bit 0 awake before the event, bit 1 awake now, bit 2 an
/// external event.
struct lin_sleep_mode_event {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_sleep_mode_event;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 40;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;  ///< +32
  std::optional<std::uint8_t> reason;    ///< +34
  std::optional<std::uint8_t> flags;     ///< +35
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_sleep_mode_event> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 87 (LIN §3.17); layout: format-notes §12.4. No gap.
struct lin_unexpected_wakeup {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_unexpected_wakeup;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 64;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<blfx::lin_bus_event> lin_bus_event;  ///< +32, present when all 16 bytes are
  std::optional<std::uint64_t> width;                ///< +48, ns
  std::optional<std::uint8_t> signal;                ///< +56
  std::optional<std::array<std::byte, 7>> reserved;  ///< +57, reserved: kept as found and written back
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_unexpected_wakeup> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 89 (LIN §3.19); layout: format-notes §12.4. No gap.
struct lin_disturbance_event {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_disturbance_event;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 56;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;                               ///< +32
  std::optional<std::uint8_t> id;                                     ///< +34
  std::optional<std::uint8_t> disturbing_frame_id;                    ///< +35
  std::optional<std::uint32_t> disturbance_type;                      ///< +36
  std::optional<std::uint32_t> byte_index;                            ///< +40
  std::optional<std::uint32_t> bit_index;                             ///< +44
  std::optional<std::uint32_t> bit_offset_in_sixteenth_bits;          ///< +48
  std::optional<std::uint32_t> disturbance_length_in_sixteenth_bits;  ///< +52
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_disturbance_event> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

// ---------------------------------------------------------------------------
/// @file
/// @section objects_lin_unversioned The LIN objects on the larger event structures
/// The objects built on the larger event structures without versions (59, 88,
/// 105). The document names no object version for them; their header's
/// object version is 0 unless set.

/// Type 59 (LIN §3.7); layout: format-notes §12.4. No gap.
///
/// The rules of its group: @ref objects_lin_unversioned.
struct lin_sync_error2 {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_sync_error2;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 72;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<blfx::lin_synch_field_event> lin_synch_field_event;  ///< +32, present when all 32 bytes are
  std::optional<std::array<std::uint16_t, 4>> time_diff;              ///< +64, us; present when all 8 bytes are
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_sync_error2> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 88 (LIN §3.18); layout: format-notes §12.4. No gap. The response byte
/// count is reported as found and never cuts the 9-byte response array; a
/// count above 9 flags exceeds_documented_max. The message descriptor's frame
/// length has no array of its own here and is not flagged.
///
/// The rules of its group: @ref objects_lin_unversioned.
struct lin_short_or_slow_response {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_short_or_slow_response;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 160;
  /// A response byte count above this flags exceeds_documented_max: the
  /// 9-byte response array (LIN §3.18).
  static constexpr std::uint32_t documented_max_resp_bytes = 9;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  /// +32, present when all 112 bytes are.
  std::optional<blfx::lin_databyte_timestamp_event> lin_timestamp_event;
  std::optional<std::uint32_t> number_or_resp_bytes;   ///< +144, as found; above 9 flagged
  std::optional<std::array<std::byte, 9>> resp_bytes;  ///< +148, always 9 bytes (checksum included)
  std::optional<std::uint8_t> slow_response;           ///< +157, non-zero: too slow
  std::optional<std::uint8_t> interrupted_by_break;    ///< +158, non-zero: interrupted
  std::optional<std::array<std::byte, 1>> reserved;    ///< +159, reserved: kept as found and written back
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_short_or_slow_response> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 105 (LIN §3.20); layout: format-notes §12.4. 172..175 tail padding.
/// The rules of type 88.
///
/// The rules of its group: @ref objects_lin_unversioned.
struct lin_short_or_slow_response2 {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_short_or_slow_response2;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 176;
  /// A response byte count above this flags exceeds_documented_max: the
  /// 9-byte response array (LIN §3.20).
  static constexpr std::uint32_t documented_max_resp_bytes = 9;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  /// +32, present when all 112 bytes are.
  std::optional<blfx::lin_databyte_timestamp_event> lin_timestamp_event;
  std::optional<std::uint32_t> number_or_resp_bytes;   ///< +144, as found; above 9 flagged
  std::optional<std::array<std::byte, 9>> resp_bytes;  ///< +148, always 9 bytes (checksum included)
  std::optional<std::uint8_t> slow_response;           ///< +157, non-zero: too slow
  std::optional<std::uint8_t> interrupted_by_break;    ///< +158, non-zero: interrupted
  std::optional<std::array<std::byte, 1>> reserved;    ///< +159, reserved: kept as found and written back
  std::optional<double> exact_header_baudrate;         ///< +160, bit/s
  std::optional<std::uint32_t> early_stopbit_offset;   ///< +168, ns
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_short_or_slow_response2> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

// ---------------------------------------------------------------------------
/// @file
/// @section objects_lin_versioned The LIN objects with versioned layouts
/// The objects with versioned layouts (LIN §3.3 to §3.6, §3.14;
/// docs/format-notes.md §11, §12.4). Each struct is the newest layout the
/// document prints; every member of an older version sits at the same offset
/// and width in it, so an older object decodes into the same struct with the
/// newer members absent by the size rule above, and is flagged
/// fixed_part_short like any object shorter than its structure.
///
/// Where an older version's tail padding holds a newer member, the size
/// cannot tell the versions apart and the member is present, holding the
/// older object's padding bytes (zero when its writer zeroed them as the
/// document requires): the response baud rate of a 168-byte type 57 (versions 1 and 2 are
/// both 168 bytes, and both carry object version 0), the second reserved
/// member of a 168-byte type 60 and the reserved member of a 168-byte type 61
/// (version 3 members in version 2's padding), and the second reserved member
/// of an 88-byte type 58 (a version 2 member in version 1's padding). Type 17
/// is the exception: all three of its versions are 40 bytes, so its later
/// members are present only when the header's object version says they exist
/// (format-notes §12.4); their bytes otherwise stay in `trailing`.
///
/// A decode then encode gives every object back byte for byte. A struct built
/// in code is written up to its last present member, then `trailing`, and
/// widened to the newest structure only when every member is present: one
/// whose newer members are left empty is written at its last present
/// member's end, which is not always an older version's size (type 57 without
/// the response baud rate is 164 bytes, not version 1's 168; type 17 without
/// its slots is 36, not 40). Set those members (zero for the padding) to
/// write an older version's exact size.
///
/// `header.object_version` is the header's object version (+22): a decode
/// keeps the object's, and a struct built in code starts at the newest
/// version the document names (`newest_object_version`).

/// Type 17 (LIN §3.14); layout: format-notes §12.4. 39 tail padding. Version
/// 1 (object version 0) holds the channel and the two modes; version 2
/// (object version 1) adds the two slots; version 3 (object version 2) the
/// first-event flag. A decode reports the slots only for object version 1 and
/// up and the flag only for 2 and up, whatever the size; for a lower version
/// their bytes are trailing.
///
/// The rules of its group: @ref objects_lin_versioned.
struct lin_scheduler_mode_change {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_scheduler_mode_change;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 40;
  /// The newest object version the document gives (LIN §3.14.3).
  static constexpr std::uint16_t newest_object_version = 2;
  /// The first object version holding the slots (LIN §3.14.2).
  static constexpr std::uint16_t slots_object_version = 1;
  /// The first object version holding the first-event flag (§3.14.3).
  static constexpr std::uint16_t first_event_object_version = 2;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header = [] {
    object_header h;
    h.object_version = newest_object_version;
    return h;
  }();
  std::optional<std::uint16_t> channel;                   ///< +32
  std::optional<std::uint8_t> old_mode;                   ///< +34
  std::optional<std::uint8_t> new_mode;                   ///< +35
  std::optional<std::uint8_t> old_slot;                   ///< +36, object version 1 and up
  std::optional<std::uint8_t> new_slot;                   ///< +37, object version 1 and up
  std::optional<std::uint8_t> first_event_after_wake_up;  ///< +38, object version 2 and up
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_scheduler_mode_change> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 57 (LIN §3.3); layout: format-notes §12.4. No gap. Version 1 is 168
/// bytes (its members end at 164), version 2 168, version 3 184.
///
/// The rules of its group: @ref objects_lin_versioned.
struct lin_message2 {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_message2;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 184;
  /// The newest object version the document gives (LIN §3.3.3).
  static constexpr std::uint16_t newest_object_version = 1;
  /// A message descriptor frame length above this flags
  /// exceeds_documented_max: the 8-byte data array (LIN §3.3).
  static constexpr std::uint32_t documented_max_dlc = 8;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header = [] {
    object_header h;
    h.object_version = newest_object_version;
    return h;
  }();
  /// +32, present when all 112 bytes are; its descriptor's frame length above
  /// 8 flagged.
  std::optional<blfx::lin_databyte_timestamp_event> lin_timestamp_event;
  std::optional<std::array<std::byte, 8>> data;            ///< +144, always 8 bytes
  std::optional<std::uint16_t> crc;                        ///< +152
  std::optional<std::uint8_t> dir;                         ///< +154 (LIN §3.1.8)
  std::optional<std::uint8_t> simulated;                   ///< +155, 0 real, 1 simulated
  std::optional<std::uint8_t> is_etf;                      ///< +156, 0 no, 1 event-triggered
  std::optional<std::uint8_t> etf_assoc_index;             ///< +157
  std::optional<std::uint8_t> etf_assoc_etf_id;            ///< +158
  std::optional<std::uint8_t> fsm_id;                      ///< +159
  std::optional<std::uint8_t> fsm_state;                   ///< +160
  std::optional<std::array<std::byte, 3>> reserved;        ///< +161, reserved: kept as found and written back
  std::optional<std::uint32_t> resp_baudrate;              ///< +164, bit/s; version 2 (any 168-byte object)
  std::optional<double> exact_header_baudrate;             ///< +168, bit/s; version 3
  std::optional<std::uint32_t> early_stopbit_offset;       ///< +176, ns; version 3
  std::optional<std::uint32_t> early_stopbit_offset_response;  ///< +180, ns; version 3
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_message2> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 58 (LIN §3.6); layout: format-notes §12.4. 100..103 tail padding.
/// Version 1 is 88 bytes (its members end at 84), version 2 104. The message
/// descriptor's frame length has no data array here and is not flagged.
///
/// The rules of its group: @ref objects_lin_versioned.
struct lin_send_error2 {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_send_error2;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 104;
  /// The newest object version the document gives (LIN §3.6.2).
  static constexpr std::uint16_t newest_object_version = 1;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header = [] {
    object_header h;
    h.object_version = newest_object_version;
    return h;
  }();
  /// +32, present when all 40 bytes are.
  std::optional<blfx::lin_message_descriptor> lin_msg_descr_event;
  std::optional<std::uint64_t> eoh;                    ///< +72, end of header, ns
  std::optional<std::uint8_t> is_etf;                  ///< +80, 0 no, 1 event-triggered
  std::optional<std::uint8_t> fsm_id;                  ///< +81
  std::optional<std::uint8_t> fsm_state;               ///< +82
  std::optional<std::uint8_t> reserved;                ///< +83, reserved: kept as found and written back
  std::optional<std::array<std::byte, 4>> reserved2;   ///< +84, the document's second mReserved; version 2
  std::optional<double> exact_header_baudrate;         ///< +88, bit/s; version 2
  std::optional<std::uint32_t> early_stopbit_offset;   ///< +96, ns; version 2
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_send_error2> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 60 (LIN §3.4); layout: format-notes §12.4. No gap. Version 1 is 160
/// bytes, version 2 168 (its members end at 164), version 3 184.
///
/// The rules of its group: @ref objects_lin_versioned.
struct lin_crc_error2 {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_crc_error2;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 184;
  /// The newest object version the document gives (LIN §3.4.3).
  static constexpr std::uint16_t newest_object_version = 1;
  /// A message descriptor frame length above this flags
  /// exceeds_documented_max: the 8-byte data array (LIN §3.4).
  static constexpr std::uint32_t documented_max_dlc = 8;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header = [] {
    object_header h;
    h.object_version = newest_object_version;
    return h;
  }();
  /// +32, present when all 112 bytes are; its descriptor's frame length above
  /// 8 flagged.
  std::optional<blfx::lin_databyte_timestamp_event> lin_timestamp_event;
  std::optional<std::array<std::byte, 8>> data;            ///< +144, always 8 bytes
  std::optional<std::uint16_t> crc;                        ///< +152
  std::optional<std::uint8_t> dir;                         ///< +154 (LIN §3.1.8)
  std::optional<std::uint8_t> fsm_id;                      ///< +155
  std::optional<std::uint8_t> fsm_state;                   ///< +156
  std::optional<std::uint8_t> simulated;                   ///< +157, 0 real, 1 simulated
  std::optional<std::array<std::byte, 2>> reserved;        ///< +158, reserved: kept as found and written back
  std::optional<std::uint32_t> resp_baudrate;              ///< +160, bit/s; version 2
  /// +164, the document's second mReserved; version 3 (any 168-byte object).
  std::optional<std::array<std::byte, 4>> reserved2;
  std::optional<double> exact_header_baudrate;             ///< +168, bit/s; version 3
  std::optional<std::uint32_t> early_stopbit_offset;       ///< +176, ns; version 3
  std::optional<std::uint32_t> early_stopbit_offset_response;  ///< +180, ns; version 3
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_crc_error2> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 61 (LIN §3.5); layout: format-notes §12.4. No gap. Version 1 is 160
/// bytes, version 2 168 (its members end at 164), version 3 184.
///
/// The rules of its group: @ref objects_lin_versioned.
struct lin_receive_error2 {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::lin_receive_error2;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 184;
  /// The newest object version the document gives (LIN §3.5.3).
  static constexpr std::uint16_t newest_object_version = 1;
  /// A message descriptor frame length above this flags
  /// exceeds_documented_max: the 8-byte data array (LIN §3.5).
  static constexpr std::uint32_t documented_max_dlc = 8;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header = [] {
    object_header h;
    h.object_version = newest_object_version;
    return h;
  }();
  /// +32, present when all 112 bytes are; its descriptor's frame length above
  /// 8 flagged.
  std::optional<blfx::lin_databyte_timestamp_event> lin_timestamp_event;
  std::optional<std::array<std::byte, 8>> data;                ///< +144, always 8 bytes
  std::optional<std::uint8_t> fsm_id;                          ///< +152
  std::optional<std::uint8_t> fsm_state;                       ///< +153
  std::optional<std::uint8_t> state_reason;                    ///< +154, raw: state bits 0-3, reason bits 4-7
  std::optional<std::uint8_t> offending_byte;                  ///< +155
  std::optional<std::uint8_t> short_error;                     ///< +156, 0 short, 1 full
  std::optional<std::uint8_t> timeout_during_dlc_detection;    ///< +157
  std::optional<std::uint8_t> is_etf;                          ///< +158, 0 no, 1 event-triggered
  std::optional<std::uint8_t> has_databytes;                   ///< +159
  std::optional<std::uint32_t> resp_baudrate;                  ///< +160, bit/s; version 2
  std::optional<std::array<std::byte, 4>> reserved;            ///< +164; version 3 (any 168-byte object)
  std::optional<double> exact_header_baudrate;                 ///< +168, bit/s; version 3
  std::optional<std::uint32_t> early_stopbit_offset;           ///< +176, ns; version 3
  std::optional<std::uint32_t> early_stopbit_offset_response;  ///< +180, ns; version 3
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<lin_receive_error2> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

}  // namespace blfx

#endif
