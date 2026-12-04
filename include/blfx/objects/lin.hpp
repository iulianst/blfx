// Typed structs for the objects of the LIN document (docs/format-notes.md
// §12.4): types 11 to 16, 18 to 21, 42, 43, 54, 62 to 64, 75, 87 and 89, and
// the four common LIN event structures (LIN §3.1.4 to §3.1.7) the objects
// hold as one member each. The objects with versioned layouts and those
// built on the larger event structures (17, 57 to 61, 88 and 105) have no
// typed struct yet and are read as opaque objects.
//
// All nineteen are fixed-size and follow the rules of the fixed-size CAN
// objects (blfx/objects/can.hpp): the object's header and its members in the
// measured order and width, named after the document's members; a member
// present only when the object holds all its bytes (a nested event
// structure only when it holds all of that structure); fixed_part_short on
// an object shorter than its structure; `trailing` from the end of the last
// present member to the object's end; and on encode the type's header, the
// present members, zero in the alignment gaps before the last present
// member, then `trailing`, widened with zeros to the whole structure only
// when every member is present and the struct is not fixed_part_short. A
// decode then encode gives the input back byte for byte except for non-zero
// bytes in an alignment gap between two present members (bytes 34..35 of
// type 43, 34..39 of type 54), which come back as zero (docs/format-notes.md
// §11, §12.4).
//
// The data arrays are held whole: the frame length (`dlc`) of types 11 and
// 12 is reported as found and never cuts the 8-byte data array, and a frame
// length above 8 flags the struct exceeds_documented_max (the array holds the
// frame's data bytes, LIN §3.2.1, §3.2.2); such a struct is still written.
// Enumerated and bit-field members (direction, LIN §3.1.8; state and reason;
// sleep flags; checksum model; disturbance type) are held raw.
//
// `trailing` points into the bytes the struct was decoded from and is valid
// exactly as long as those are (blfx/object.hpp). Every other member is a
// copy held by the struct.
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
// The common LIN event structures (LIN §3.1.4 to §3.1.7), each nesting the
// one before it at its start; offsets are relative to the structure. They
// have no alignment gap. An object holds one as a single member, present
// only when the object holds all of it.

// LIN §3.1.4: the common header of LIN bus events, 16 bytes.
struct lin_bus_event {
  std::uint64_t sof = 0;                // +0, start of the frame or event
  std::uint32_t event_baudrate = 0;     // +8, bit/s
  std::uint16_t channel = 0;            // +12
  std::array<std::byte, 2> reserved{};  // +14

  friend constexpr bool operator==(const lin_bus_event&, const lin_bus_event&) = default;
};

// LIN §3.1.5: a bus event with break field data, 32 bytes.
struct lin_synch_field_event {
  blfx::lin_bus_event lin_bus_event;     // +0
  std::uint64_t synch_break_length = 0;  // +16, ns
  std::uint64_t synch_del_length = 0;    // +24, ns

  friend constexpr bool operator==(const lin_synch_field_event&, const lin_synch_field_event&) = default;
};

// LIN §3.1.6: a bus event with LIN header data, 40 bytes.
struct lin_message_descriptor {
  blfx::lin_synch_field_event lin_synch_field_event;  // +0
  std::uint16_t supplier_id = 0;                       // +32
  std::uint16_t message_id = 0;                        // +34
  std::uint8_t nad = 0;                                // +36
  std::uint8_t id = 0;                                 // +37
  std::uint8_t dlc = 0;                                // +38, frame length as found
  std::uint8_t checksum_model = 0;                     // +39

  friend constexpr bool operator==(const lin_message_descriptor&, const lin_message_descriptor&) = default;
};

// LIN §3.1.7: a bus event with response data byte timestamps, 112 bytes.
// databyte_timestamps (ns) is held raw: element 0 is the last header byte,
// elements 1 to 8 the response data bytes D1 to D8 (the document's "Indexes
// 1-9" cannot hold for a nine-element array of eight data bytes after
// index 0; format-notes §12.4).
struct lin_databyte_timestamp_event {
  blfx::lin_message_descriptor lin_msg_descr_event;    // +0
  std::array<std::uint64_t, 9> databyte_timestamps{};  // +40

  friend constexpr bool operator==(const lin_databyte_timestamp_event&,
                                   const lin_databyte_timestamp_event&) = default;
};

// ---------------------------------------------------------------------------
// The objects.

// Type 11 (LIN §3.2.1, obsolete); layout: format-notes §12.4. 52..55 tail
// padding.
struct lin_message {
  static constexpr object_type type = object_type::lin_message;
  static constexpr std::uint32_t disk_fixed_size = 56;
  // A frame length above this flags exceeds_documented_max: the 8-byte data
  // array (LIN §3.2.1).
  static constexpr std::uint32_t documented_max_dlc = 8;

  object_header header;
  std::optional<std::uint16_t> channel;          // +32
  std::optional<std::uint8_t> id;                // +34
  std::optional<std::uint8_t> dlc;               // +35, frame length as found; above 8 flagged
  std::optional<std::array<std::byte, 8>> data;  // +36, always 8 bytes
  std::optional<std::uint8_t> fsm_id;            // +44
  std::optional<std::uint8_t> fsm_state;         // +45
  std::optional<std::uint8_t> header_time;       // +46, bit times
  std::optional<std::uint8_t> full_time;         // +47, bit times
  std::optional<std::uint16_t> crc;              // +48
  std::optional<std::uint8_t> dir;               // +50 (LIN §3.1.8)
  std::optional<std::uint8_t> reserved;          // +51
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<lin_message> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 12 (LIN §3.2.2, obsolete); layout: format-notes §12.4. The layout of
// type 11; 52..55 tail padding.
struct lin_crc_error {
  static constexpr object_type type = object_type::lin_crc_error;
  static constexpr std::uint32_t disk_fixed_size = 56;
  // A frame length above this flags exceeds_documented_max: the 8-byte data
  // array (LIN §3.2.2).
  static constexpr std::uint32_t documented_max_dlc = 8;

  object_header header;
  std::optional<std::uint16_t> channel;          // +32
  std::optional<std::uint8_t> id;                // +34
  std::optional<std::uint8_t> dlc;               // +35, frame length as found; above 8 flagged
  std::optional<std::array<std::byte, 8>> data;  // +36, always 8 bytes
  std::optional<std::uint8_t> fsm_id;            // +44
  std::optional<std::uint8_t> fsm_state;         // +45
  std::optional<std::uint8_t> header_time;       // +46, bit times
  std::optional<std::uint8_t> full_time;         // +47, bit times
  std::optional<std::uint16_t> crc;              // +48
  std::optional<std::uint8_t> dir;               // +50 (LIN §3.1.8)
  std::optional<std::uint8_t> reserved;          // +51
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<lin_crc_error> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 14 (LIN §3.2.3, obsolete); layout: format-notes §12.4. 44..47 tail
// padding.
struct lin_receive_error {
  static constexpr object_type type = object_type::lin_receive_error;
  static constexpr std::uint32_t disk_fixed_size = 48;

  object_header header;
  std::optional<std::uint16_t> channel;                      // +32
  std::optional<std::uint8_t> id;                            // +34
  std::optional<std::uint8_t> dlc;                           // +35, frame length as found
  std::optional<std::uint8_t> fsm_id;                        // +36
  std::optional<std::uint8_t> fsm_state;                     // +37
  std::optional<std::uint8_t> header_time;                   // +38, bit times
  std::optional<std::uint8_t> full_time;                     // +39, bit times
  std::optional<std::uint8_t> state_reason;                  // +40, raw: state bits 0-3, reason bits 4-7
  std::optional<std::uint8_t> offending_byte;                // +41
  std::optional<std::uint8_t> short_error;                   // +42, 0 short, 1 full
  std::optional<std::uint8_t> timeout_during_dlc_detection;  // +43
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<lin_receive_error> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 15 (LIN §3.2.4, obsolete); layout: format-notes §12.4. No gap.
struct lin_send_error {
  static constexpr object_type type = object_type::lin_send_error;
  static constexpr std::uint32_t disk_fixed_size = 40;

  object_header header;
  std::optional<std::uint16_t> channel;     // +32
  std::optional<std::uint8_t> id;           // +34
  std::optional<std::uint8_t> dlc;          // +35, frame length as found
  std::optional<std::uint8_t> fsm_id;       // +36
  std::optional<std::uint8_t> fsm_state;    // +37
  std::optional<std::uint8_t> header_time;  // +38, bit times
  std::optional<std::uint8_t> full_time;    // +39, bit times
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<lin_send_error> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 18 (LIN §3.2.5, obsolete); layout: format-notes §12.4. 44..47 tail
// padding.
struct lin_sync_error {
  static constexpr object_type type = object_type::lin_sync_error;
  static constexpr std::uint32_t disk_fixed_size = 48;

  object_header header;
  std::optional<std::uint16_t> channel;                   // +32
  std::optional<std::uint16_t> dummy;                     // +34
  std::optional<std::array<std::uint16_t, 4>> time_diff;  // +36, us; present when all 8 bytes are
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<lin_sync_error> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 21 (LIN §3.2.6, obsolete); layout: format-notes §12.4. 36..39 tail
// padding.
struct lin_wakeup_event {
  static constexpr object_type type = object_type::lin_wakeup_event;
  static constexpr std::uint32_t disk_fixed_size = 40;

  object_header header;
  std::optional<std::uint16_t> channel;  // +32
  std::optional<std::uint8_t> signal;    // +34
  std::optional<std::uint8_t> external;  // +35
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<lin_wakeup_event> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 43 (LIN §3.2.7, obsolete); layout: format-notes §12.4. 34..35 an
// alignment gap.
struct lin_spike_event {
  static constexpr object_type type = object_type::lin_spike_event;
  static constexpr std::uint32_t disk_fixed_size = 40;

  object_header header;
  std::optional<std::uint16_t> channel;  // +32
  std::optional<std::uint32_t> width;    // +36, us
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<lin_spike_event> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 64 (LIN §3.2.8, obsolete); layout: format-notes §12.4. 52..55 tail
// padding.
struct lin_long_dom_signal_event {
  static constexpr object_type type = object_type::lin_long_dom_signal_event;
  static constexpr std::uint32_t disk_fixed_size = 56;

  object_header header;
  std::optional<blfx::lin_bus_event> lin_bus_event;  // +32, present when all 16 bytes are
  // +48, the document's mType: the event's place in its sequence (0
  // detected, 1 continuation, 2 finished).
  std::optional<std::uint8_t> signal_state;
  std::optional<std::array<std::byte, 3>> reserved;  // +49
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<lin_long_dom_signal_event> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 54 (LIN §3.2.9, obsolete); layout: format-notes §12.4. 34..39 an
// alignment gap, 68..71 tail padding.
struct lin_statistic_event {
  static constexpr object_type type = object_type::lin_statistic_event;
  static constexpr std::uint32_t disk_fixed_size = 72;

  object_header header;
  std::optional<std::uint16_t> channel;            // +32
  std::optional<double> bus_load;                  // +40, percent
  std::optional<std::uint32_t> bursts_total;       // +48
  std::optional<std::uint32_t> bursts_overrun;     // +52
  std::optional<std::uint32_t> frames_sent;        // +56
  std::optional<std::uint32_t> frames_received;    // +60
  std::optional<std::uint32_t> frames_unanswered;  // +64
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<lin_statistic_event> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 62 (LIN §3.8); layout: format-notes §12.4. 52..55 tail padding.
struct lin_wakeup_event2 {
  static constexpr object_type type = object_type::lin_wakeup_event2;
  static constexpr std::uint32_t disk_fixed_size = 56;

  object_header header;
  std::optional<blfx::lin_bus_event> lin_bus_event;  // +32, present when all 16 bytes are
  std::optional<std::uint8_t> length_info;           // +48, 0 OK, 1 too short, 2 too long
  std::optional<std::uint8_t> signal;                // +49
  std::optional<std::uint8_t> external;              // +50
  std::optional<std::uint8_t> reserved;              // +51
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<lin_wakeup_event2> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 63 (LIN §3.9); layout: format-notes §12.4. No gap.
struct lin_spike_event2 {
  static constexpr object_type type = object_type::lin_spike_event2;
  static constexpr std::uint32_t disk_fixed_size = 56;

  object_header header;
  std::optional<blfx::lin_bus_event> lin_bus_event;  // +32, present when all 16 bytes are
  std::optional<std::uint32_t> width;                // +48, us
  std::optional<std::uint8_t> internal;              // +52, 0 real, 1 simulated
  std::optional<std::array<std::byte, 3>> reserved;  // +53
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<lin_spike_event2> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 75 (LIN §3.10); layout: format-notes §12.4. No gap.
struct lin_long_dom_signal_event2 {
  static constexpr object_type type = object_type::lin_long_dom_signal_event2;
  static constexpr std::uint32_t disk_fixed_size = 64;

  object_header header;
  std::optional<blfx::lin_bus_event> lin_bus_event;  // +32, present when all 16 bytes are
  // +48, the document's mType: the event's place in its sequence (0
  // detected, 1 continuation, 2 finished).
  std::optional<std::uint8_t> signal_state;
  std::optional<std::array<std::byte, 7>> reserved;  // +49
  std::optional<std::uint64_t> length;               // +56, ns
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<lin_long_dom_signal_event2> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 13 (LIN §3.11); layout: format-notes §12.4. 36..39 tail padding.
struct lin_dlc_info {
  static constexpr object_type type = object_type::lin_dlc_info;
  static constexpr std::uint32_t disk_fixed_size = 40;

  object_header header;
  std::optional<std::uint16_t> channel;  // +32
  std::optional<std::uint8_t> id;        // +34
  std::optional<std::uint8_t> dlc;       // +35, frame length as found
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<lin_dlc_info> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 42 (LIN §3.12); layout: format-notes §12.4. 36..39 tail padding.
struct lin_checksum_info {
  static constexpr object_type type = object_type::lin_checksum_info;
  static constexpr std::uint32_t disk_fixed_size = 40;

  object_header header;
  std::optional<std::uint16_t> channel;        // +32
  std::optional<std::uint8_t> id;              // +34
  std::optional<std::uint8_t> checksum_model;  // +35, 0 classic, 1 enhanced, 0xFF unknown
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<lin_checksum_info> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 16 (LIN §3.13); layout: format-notes §12.4. No gap.
struct lin_slave_timeout {
  static constexpr object_type type = object_type::lin_slave_timeout;
  static constexpr std::uint32_t disk_fixed_size = 40;

  object_header header;
  std::optional<std::uint16_t> channel;          // +32
  std::optional<std::uint8_t> slave_id;          // +34
  std::optional<std::uint8_t> state_id;          // +35
  std::optional<std::uint32_t> follow_state_id;  // +36
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<lin_slave_timeout> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 19 (LIN §3.15); layout: format-notes §12.4. No gap.
struct lin_baudrate_event {
  static constexpr object_type type = object_type::lin_baudrate_event;
  static constexpr std::uint32_t disk_fixed_size = 40;

  object_header header;
  std::optional<std::uint16_t> channel;  // +32
  std::optional<std::uint16_t> dummy;    // +34
  std::optional<std::int32_t> baudrate;  // +36, bit/s, signed
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<lin_baudrate_event> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 20 (LIN §3.16); layout: format-notes §12.4. 36..39 tail padding.
// `flags` is raw: bit 0 awake before the event, bit 1 awake now, bit 2 an
// external event.
struct lin_sleep_mode_event {
  static constexpr object_type type = object_type::lin_sleep_mode_event;
  static constexpr std::uint32_t disk_fixed_size = 40;

  object_header header;
  std::optional<std::uint16_t> channel;  // +32
  std::optional<std::uint8_t> reason;    // +34
  std::optional<std::uint8_t> flags;     // +35
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<lin_sleep_mode_event> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 87 (LIN §3.17); layout: format-notes §12.4. No gap.
struct lin_unexpected_wakeup {
  static constexpr object_type type = object_type::lin_unexpected_wakeup;
  static constexpr std::uint32_t disk_fixed_size = 64;

  object_header header;
  std::optional<blfx::lin_bus_event> lin_bus_event;  // +32, present when all 16 bytes are
  std::optional<std::uint64_t> width;                // +48, ns
  std::optional<std::uint8_t> signal;                // +56
  std::optional<std::array<std::byte, 7>> reserved;  // +57
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<lin_unexpected_wakeup> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 89 (LIN §3.19); layout: format-notes §12.4. No gap.
struct lin_disturbance_event {
  static constexpr object_type type = object_type::lin_disturbance_event;
  static constexpr std::uint32_t disk_fixed_size = 56;

  object_header header;
  std::optional<std::uint16_t> channel;                               // +32
  std::optional<std::uint8_t> id;                                     // +34
  std::optional<std::uint8_t> disturbing_frame_id;                    // +35
  std::optional<std::uint32_t> disturbance_type;                      // +36
  std::optional<std::uint32_t> byte_index;                            // +40
  std::optional<std::uint32_t> bit_index;                             // +44
  std::optional<std::uint32_t> bit_offset_in_sixteenth_bits;          // +48
  std::optional<std::uint32_t> disturbance_length_in_sixteenth_bits;  // +52
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<lin_disturbance_event> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

}  // namespace blfx

#endif
