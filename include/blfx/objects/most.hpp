// Typed structs for the objects of the MOST document (docs/format-notes.md
// §12.5). The fixed-size objects come first: types 22 to 25 (MOST §3.2 to
// §3.5), with the 32-byte version-1 header, and 34 to 39, 67, 68, 70, 82
// and 95 (§3.8 to §3.15, §3.17, §3.24, §3.28), with the 40-byte version-2
// header (MOST §3.1.3; format-notes §6, §9). The variable-length objects
// (types 32, 33, 69, 76 to 81, 83 to 85) are read as opaque objects until
// the change that adds them.
//
// The fixed-size objects follow the rules of the fixed-size CAN objects
// (blfx/objects/can.hpp): the object's header and its members in the
// measured order and width, named after the document's members; a member
// present only when the object holds all its bytes; fixed_part_short on an
// object shorter than its structure; `trailing` from the end of the last
// present member to the object's end; and on encode the type's header, the
// present members, then `trailing`, widened with zeros to the whole
// structure only when every member is present and the struct is not
// fixed_part_short. None of these structures has an alignment gap, so a
// decode then encode gives the input back byte for byte, except the header
// fields a typed encode always writes as its type's (format-notes §11): the
// header size and version, and the version-2 header's reserved byte (+21),
// which a typed decode flags header_mismatch when it is not zero.
//
// Members the document does not list are real members of the measured
// structures (format-notes §12.5); each is a reserved_<offset> member, read
// as found and written back. Some of them move documented members away from
// a natural reading of the document: the acknowledge code of types 22 and 23
// is at +67, type 34's HW mode and type 39's mode at +44, and type 82's
// identifier is 2 bytes wide.
//
// Enumerated and bit-field members (direction, MOST §3.1.4; states, modes,
// sub types, register IDs, MOST §3.1.5 to §3.1.11) are held raw. Type 35's
// register data array is held whole: its length is reported as found, never
// cuts it, and above 16 flags the struct exceeds_documented_max (the 16-byte
// array, MOST §3.9); such a struct is still written.
//
// `trailing` points into the bytes the struct was decoded from and is valid
// exactly as long as those are (blfx/object.hpp). Every other member is a
// copy held by the struct.
#ifndef BLFX_OBJECTS_MOST_HPP
#define BLFX_OBJECTS_MOST_HPP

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

// Type 22 (MOST §3.2); layout: format-notes §12.5. Version-1 header; no gap.
struct most_spy {
  static constexpr object_type type = object_type::most_spy;
  static constexpr std::uint32_t disk_fixed_size = 72;

  object_header header;
  std::optional<std::uint16_t> channel;           // +32
  std::optional<std::uint8_t> dir;                // +34 (MOST §3.1.4)
  std::optional<std::uint8_t> reserved_35;        // +35, not in the document
  std::optional<std::uint32_t> source_adr;        // +36
  std::optional<std::uint32_t> dest_adr;          // +40
  std::optional<std::array<std::byte, 17>> msg;   // +44, all 17 bytes
  std::optional<std::uint8_t> reserved_61;        // +61, not in the document
  std::optional<std::uint16_t> r_typ;             // +62 (MOST §3.1.5)
  std::optional<std::uint8_t> r_typ_adr;          // +64 (MOST §3.1.6)
  std::optional<std::uint8_t> state;              // +65, raw (MOST §3.1.7)
  std::optional<std::uint8_t> reserved_66;        // +66, not in the document
  std::optional<std::uint8_t> ack_nack;           // +67, raw (MOST §3.1.9)
  std::optional<std::uint32_t> crc;               // +68
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<most_spy> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 23 (MOST §3.3); layout: format-notes §12.5. Version-1 header; as
// type 22 without the CRC; 68..71 tail padding.
struct most_ctrl {
  static constexpr object_type type = object_type::most_ctrl;
  static constexpr std::uint32_t disk_fixed_size = 72;

  object_header header;
  std::optional<std::uint16_t> channel;           // +32
  std::optional<std::uint8_t> dir;                // +34 (MOST §3.1.4)
  std::optional<std::uint8_t> reserved_35;        // +35, not in the document
  std::optional<std::uint32_t> source_adr;        // +36
  std::optional<std::uint32_t> dest_adr;          // +40
  std::optional<std::array<std::byte, 17>> msg;   // +44, all 17 bytes
  std::optional<std::uint8_t> reserved_61;        // +61, not in the document
  std::optional<std::uint16_t> r_typ;             // +62 (MOST §3.1.5)
  std::optional<std::uint8_t> r_typ_adr;          // +64 (MOST §3.1.6)
  std::optional<std::uint8_t> state;              // +65, raw (MOST §3.1.7)
  std::optional<std::uint8_t> reserved_66;        // +66, not in the document
  std::optional<std::uint8_t> ack_nack;           // +67, raw (MOST §3.1.9)
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<most_ctrl> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 24 (MOST §3.4); layout: format-notes §12.5. Version-1 header; 36..39
// tail padding.
struct most_light_lock {
  static constexpr object_type type = object_type::most_light_lock;
  static constexpr std::uint32_t disk_fixed_size = 40;

  object_header header;
  std::optional<std::uint16_t> channel;  // +32
  std::optional<std::int16_t> state;     // +34, signal state, raw
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<most_light_lock> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 25 (MOST §3.5); layout: format-notes §12.5. Version-1 header; no gap.
struct most_statistic {
  static constexpr object_type type = object_type::most_statistic;
  static constexpr std::uint32_t disk_fixed_size = 48;

  object_header header;
  std::optional<std::uint16_t> channel;      // +32
  std::optional<std::uint16_t> pkt_cnt;      // +34
  std::optional<std::int32_t> frm_cnt;       // +36
  std::optional<std::int32_t> light_cnt;     // +40
  std::optional<std::int32_t> buffer_level;  // +44
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<most_statistic> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 34 (MOST §3.8); layout: format-notes §12.5. Version-2 header; no
// gap; the mode and its mask follow an unlisted member at +42.
struct most_hw_mode {
  static constexpr object_type type = object_type::most_hw_mode;
  static constexpr std::uint32_t disk_fixed_size = 48;

  object_header header;
  std::optional<std::uint16_t> channel;       // +40
  std::optional<std::uint16_t> reserved_42;   // +42, not in the document
  std::optional<std::uint16_t> hw_mode;       // +44, raw bits
  std::optional<std::uint16_t> hw_mode_mask;  // +46
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<most_hw_mode> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 35 (MOST §3.9); layout: format-notes §12.5. Version-2 header; no gap.
struct most_reg {
  static constexpr object_type type = object_type::most_reg;
  static constexpr std::uint32_t disk_fixed_size = 72;
  // A register data length above this flags exceeds_documented_max: the
  // 16-byte register data array (MOST §3.9).
  static constexpr std::uint32_t documented_max_reg_data_len = 16;

  object_header header;
  std::optional<std::uint16_t> channel;               // +40
  std::optional<std::uint8_t> sub_type;               // +42 (MOST §3.1.10)
  std::optional<std::uint8_t> reserved_43;            // +43, not in the document
  std::optional<std::uint32_t> handle;                // +44
  std::optional<std::uint32_t> offset;                // +48
  std::optional<std::uint16_t> chip;                  // +52
  std::optional<std::uint16_t> reg_data_len;          // +54, as found; above 16 flagged
  std::optional<std::array<std::byte, 16>> reg_data;  // +56, all 16 bytes
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<most_reg> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 36 (MOST §3.10); layout: format-notes §12.5. Version-2 header; no
// gap; three unlisted members, at +43, +50 and +52.
struct most_gen_reg {
  static constexpr object_type type = object_type::most_gen_reg;
  static constexpr std::uint32_t disk_fixed_size = 64;

  object_header header;
  std::optional<std::uint16_t> channel;      // +40
  std::optional<std::uint8_t> sub_type;      // +42 (MOST §3.1.10)
  std::optional<std::uint8_t> reserved_43;   // +43, not in the document
  std::optional<std::uint32_t> handle;       // +44
  std::optional<std::uint16_t> reg_id;       // +48 (MOST §3.1.11)
  std::optional<std::uint16_t> reserved_50;  // +50, not in the document
  std::optional<std::uint32_t> reserved_52;  // +52, not in the document
  std::optional<std::uint64_t> reg_value;    // +56
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<most_gen_reg> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 37 (MOST §3.11); layout: format-notes §12.5. Version-2 header; no
// gap; an unlisted member at +46.
struct most_net_state {
  static constexpr object_type type = object_type::most_net_state;
  static constexpr std::uint32_t disk_fixed_size = 48;

  object_header header;
  std::optional<std::uint16_t> channel;      // +40
  std::optional<std::uint16_t> state_new;    // +42, raw
  std::optional<std::uint16_t> state_old;    // +44, raw
  std::optional<std::uint16_t> reserved_46;  // +46, not in the document
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<most_net_state> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 38 (MOST §3.12); layout: format-notes §12.5. Version-2 header; no
// gap; an unlisted member at +42.
struct most_data_lost {
  static constexpr object_type type = object_type::most_data_lost;
  static constexpr std::uint32_t disk_fixed_size = 72;

  object_header header;
  std::optional<std::uint16_t> channel;                  // +40
  std::optional<std::uint16_t> reserved_42;              // +42, not in the document
  std::optional<std::uint32_t> info;                     // +44, raw bits
  std::optional<std::uint32_t> lost_msgs_ctrl;           // +48
  std::optional<std::uint32_t> lost_msgs_async;          // +52
  std::optional<std::uint64_t> last_good_time_stamp_ns;  // +56
  std::optional<std::uint64_t> next_good_time_stamp_ns;  // +64
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<most_data_lost> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 39 (MOST §3.13); layout: format-notes §12.5. Version-2 header; no
// gap; the mode and the hardware follow an unlisted member at +42.
struct most_trigger {
  static constexpr object_type type = object_type::most_trigger;
  static constexpr std::uint32_t disk_fixed_size = 56;

  object_header header;
  std::optional<std::uint16_t> channel;                 // +40
  std::optional<std::uint16_t> reserved_42;             // +42, not in the document
  std::optional<std::uint16_t> mode;                    // +44, raw
  std::optional<std::uint16_t> hw;                      // +46, raw
  std::optional<std::uint32_t> previous_trigger_value;  // +48
  std::optional<std::uint32_t> current_trigger_value;   // +52
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<most_trigger> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 67 (MOST §3.14); layout: format-notes §12.5. Version-2 header; an
// unlisted member at +42; 52..55 tail padding.
struct most_statistic_ex {
  static constexpr object_type type = object_type::most_statistic_ex;
  static constexpr std::uint32_t disk_fixed_size = 56;

  object_header header;
  std::optional<std::uint16_t> channel;        // +40
  std::optional<std::uint16_t> reserved_42;    // +42, not in the document
  std::optional<std::uint32_t> coding_errors;  // +44
  std::optional<std::uint32_t> frame_counter;  // +48
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<most_statistic_ex> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 68 (MOST §3.15); layout: format-notes §12.5. Version-2 header; 44..47
// tail padding.
struct most_tx_light {
  static constexpr object_type type = object_type::most_tx_light;
  static constexpr std::uint32_t disk_fixed_size = 48;

  object_header header;
  std::optional<std::uint16_t> channel;  // +40
  std::optional<std::uint16_t> state;    // +42, raw
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<most_tx_light> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 70 (MOST §3.17); layout: format-notes §12.5. Version-2 header; no
// gap; an unlisted member at +46.
struct most_stress {
  static constexpr object_type type = object_type::most_stress;
  static constexpr std::uint32_t disk_fixed_size = 48;

  object_header header;
  std::optional<std::uint16_t> channel;      // +40
  std::optional<std::uint16_t> state;        // +42, raw
  std::optional<std::uint16_t> mode;         // +44, raw
  std::optional<std::uint16_t> reserved_46;  // +46, not in the document
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<most_stress> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 82 (MOST §3.24); layout: format-notes §12.5. Version-2 header; the
// identifier is 2 bytes wide (the document prints 1); 52..55 tail padding.
struct most_system_event {
  static constexpr object_type type = object_type::most_system_event;
  static constexpr std::uint32_t disk_fixed_size = 56;

  object_header header;
  std::optional<std::uint16_t> channel;    // +40
  std::optional<std::uint16_t> id;         // +42, raw
  std::optional<std::uint32_t> value;      // +44
  std::optional<std::uint32_t> value_old;  // +48
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<most_system_event> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 95 (MOST §3.28); layout: format-notes §12.5. Version-2 header; no
// gap; an unlisted member at +46.
struct most_ecl {
  static constexpr object_type type = object_type::most_ecl;
  static constexpr std::uint32_t disk_fixed_size = 48;

  object_header header;
  std::optional<std::uint16_t> channel;      // +40
  std::optional<std::uint16_t> mode;         // +42, raw
  std::optional<std::uint16_t> ecl_state;    // +44, raw
  std::optional<std::uint16_t> reserved_46;  // +46, not in the document
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<most_ecl> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

}  // namespace blfx

#endif
