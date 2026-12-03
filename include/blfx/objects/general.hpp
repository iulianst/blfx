// Typed structs for the general, AFDX, A429 and test objects of the
// CAN_and_General document (docs/format-notes.md §12). Each struct is filled
// in by the change that adds its type; until then the type is read as an
// opaque object.
//
// The fixed-size general, AFDX and A429 objects (types 46, 94, 98, 106, 107,
// 109 to 113 and 125 to 127) follow the rules of the fixed-size CAN objects
// (blfx/objects/can.hpp): the object's header and its members in the
// measured order and width, named after the document's members (an unlisted
// member as reserved_<offset>); a member present only when the object holds
// all its bytes; fixed_part_short on an object shorter than its structure;
// `trailing` from the end of the last present member to the object's end;
// and on encode the type's header, the present members, zero in the
// alignment gaps before the last present member (and inside a nested
// structure), then `trailing`, widened with zeros to the whole structure
// only when every member is present and the struct is not fixed_part_short.
// A decode then encode gives the input back byte for byte except for
// non-zero bytes in an alignment gap between two present members or inside
// a present nested structure, which come back as zero
// (docs/format-notes.md §11, §12.1).
//
// A fixed text member (char[512]) is held as its raw bytes; its *_view()
// gives the text up to the first NUL, never past the member's own bytes (the
// whole member when it holds no NUL). Like the CAN messages' valid_data(),
// that view points into the struct's own array: it is valid only as long as
// the struct is, it is not offered on a temporary, and a blfx::visit()
// visitor must not return it (blfx/visit.hpp). `trailing` points into the
// bytes the struct was decoded from and is valid exactly as long as those
// are (blfx/object.hpp).
#ifndef BLFX_OBJECTS_GENERAL_HPP
#define BLFX_OBJECTS_GENERAL_HPP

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
#include <string_view>

namespace blfx {

namespace detail {
// The text of a fixed char[N] member: up to its first NUL, at most N
// characters (a member without a NUL is all text).
template <std::size_t N>
constexpr std::string_view fixed_text(const std::optional<std::array<char, N>>& member) noexcept {
  if (!member) {
    return {};
  }
  std::size_t n = 0;
  while (n < N && (*member)[n] != '\0') {
    ++n;
  }
  return std::string_view(member->data(), n);
}
}  // namespace detail

// Type 46 (CAN_and_General §3.16); layout: format-notes §12.1. The latitude
// and longitude are stored as found: the document gives latitude the range
// -180..180 and longitude -90..90, the other way round from the usual
// convention; blfx neither checks nor swaps them.
struct gps_event {
  static constexpr object_type type = object_type::gps_event;
  static constexpr std::uint32_t disk_fixed_size = 80;

  object_header header;
  std::optional<std::uint32_t> flags;     // +32
  std::optional<std::uint16_t> channel;   // +36
  std::optional<std::uint16_t> reserved;  // +38
  std::optional<double> latitude;         // +40
  std::optional<double> longitude;        // +48
  std::optional<double> altitude;         // +56, m
  std::optional<double> speed;            // +64, km/h
  std::optional<double> course;           // +72
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<gps_event> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 94 (CAN_and_General §3.18); layout: format-notes §12.1.
struct wlan_statistic {
  static constexpr object_type type = object_type::wlan_statistic;
  static constexpr std::uint32_t disk_fixed_size = 64;

  object_header header;
  std::optional<std::uint16_t> channel;          // +32
  std::optional<std::uint16_t> flags;            // +34: bit 0 Rx/Tx counters valid, bit 1 error counters valid
  std::optional<std::uint32_t> rx_packet_count;  // +36
  std::optional<std::uint32_t> rx_byte_count;    // +40
  std::optional<std::uint32_t> tx_packet_count;  // +44
  std::optional<std::uint32_t> tx_byte_count;    // +48
  std::optional<std::uint32_t> collision_count;  // +52
  std::optional<std::uint32_t> error_count;      // +56
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<wlan_statistic> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 98 (CAN_and_General §3.25); layout: format-notes §12.1.
struct afdx_statistic {
  static constexpr object_type type = object_type::afdx_statistic;
  static constexpr std::uint32_t disk_fixed_size = 88;

  object_header header;
  std::optional<std::uint16_t> channel;                              // +32
  std::optional<std::uint16_t> flags;                                // +34
  std::optional<std::uint32_t> rx_packet_count;                      // +36
  std::optional<std::uint32_t> rx_byte_count;                        // +40
  std::optional<std::uint32_t> tx_packet_count;                      // +44
  std::optional<std::uint32_t> tx_byte_count;                        // +48
  std::optional<std::uint32_t> collision_count;                      // +52
  std::optional<std::uint32_t> error_count;                          // +56
  std::optional<std::uint32_t> stat_dropped_redundant_packet_count;  // +60
  std::optional<std::uint32_t> stat_dropped_redundant_error_count;   // +64
  std::optional<std::uint32_t> stat_dropped_integrity_error_count;   // +68
  std::optional<std::uint32_t> stat_avrg_period_msec;                // +72
  std::optional<std::uint32_t> stat_avrg_jitter_mysec;               // +76
  std::optional<std::uint32_t> vl_id;                                // +80
  std::optional<std::uint32_t> stat_duration;                        // +84, ms
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<afdx_statistic> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// The link status of one AFDX adapter line (CAN_and_General §3.27), held
// twice by afdx_status: 16 bytes, 10..11 an alignment gap (written as zero).
struct afdx_line_status {
  std::uint16_t flags = 0;        // +0: which of the following are valid
  std::uint8_t link_status = 0;   // +2
  std::uint8_t ethernet_phy = 0;  // +3
  std::uint8_t duplex = 0;        // +4
  std::uint8_t mdi = 0;           // +5
  std::uint8_t connector = 0;     // +6
  std::uint8_t clock_mode = 0;    // +7
  std::uint8_t pairs = 0;         // +8
  std::uint8_t reserved = 0;      // +9
  std::uint32_t bitrate = 0;      // +12, kbit/s

  friend constexpr bool operator==(const afdx_line_status&, const afdx_line_status&) = default;
};

// Type 106 (CAN_and_General §3.28); layout: format-notes §12.1.
struct afdx_status {
  static constexpr object_type type = object_type::afdx_status;
  static constexpr std::uint32_t disk_fixed_size = 72;

  object_header header;
  std::optional<std::uint16_t> channel;      // +32
  std::optional<afdx_line_status> status_a;  // +36, line A; present when all 16 bytes are
  std::optional<afdx_line_status> status_b;  // +52, line B; present when all 16 bytes are
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<afdx_status> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 107 (CAN_and_General §3.26); layout: format-notes §12.1.
struct afdx_bus_statistic {
  static constexpr object_type type = object_type::afdx_bus_statistic;
  static constexpr std::uint32_t disk_fixed_size = 96;

  object_header header;
  std::optional<std::uint16_t> channel;                    // +32
  std::optional<std::uint16_t> flags;                      // +34
  std::optional<std::uint32_t> stat_duration;              // +36, us
  std::optional<std::uint32_t> stat_rx_packet_count_hw;    // +40
  std::optional<std::uint32_t> stat_tx_packet_count_hw;    // +44
  std::optional<std::uint32_t> stat_rx_error_count_hw;     // +48
  std::optional<std::uint32_t> stat_tx_error_count_hw;     // +52
  std::optional<std::uint32_t> stat_rx_bytes_hw;           // +56
  std::optional<std::uint32_t> stat_tx_bytes_hw;           // +60
  std::optional<std::uint32_t> stat_rx_packet_count;       // +64
  std::optional<std::uint32_t> stat_tx_packet_count;       // +68
  std::optional<std::uint32_t> stat_dropped_packet_count;  // +72
  std::optional<std::uint32_t> stat_invalid_packet_count;  // +76
  std::optional<std::uint32_t> stat_lost_packet_count;     // +80
  std::optional<std::uint8_t> line;                        // +84: 0 line A, 1 line B
  std::optional<std::uint8_t> link_status;                 // +85
  std::optional<std::uint16_t> link_speed;                 // +86
  std::optional<std::uint16_t> link_lost;                  // +88
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<afdx_bus_statistic> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 109 (CAN_and_General §3.29); layout: format-notes §12.1.
struct afdx_error_event {
  static constexpr object_type type = object_type::afdx_error_event;
  static constexpr std::uint32_t disk_fixed_size = 1064;

  object_header header;
  std::optional<std::uint16_t> channel;                   // +32
  std::optional<std::uint16_t> error_level;               // +34: 0 error, 1 warning, 2 information
  std::optional<std::uint32_t> source_identifier;         // +36
  std::optional<std::array<char, 512>> error_text;        // +40, raw bytes
  std::optional<std::array<char, 512>> error_attributes;  // +552, raw bytes
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  // The texts up to their first NUL (see the comment at the top).
  std::string_view error_text_view() const& noexcept { return detail::fixed_text(error_text); }
  std::string_view error_text_view() const&& = delete;
  std::string_view error_attributes_view() const& noexcept { return detail::fixed_text(error_attributes); }
  std::string_view error_attributes_view() const&& = delete;

  BLFX_API static result<afdx_error_event> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 110 (CAN_and_General §3.31); layout: format-notes §12.1.
struct a429_error_event {
  static constexpr object_type type = object_type::a429_error_event;
  static constexpr std::uint32_t disk_fixed_size = 1072;

  object_header header;
  std::optional<std::uint16_t> channel;                   // +32
  std::optional<std::uint16_t> error_type;                // +34: 0 error, 1 warning, 2 information
  std::optional<std::uint32_t> source_identifier;         // +36
  std::optional<std::uint32_t> err_reason;                // +40
  std::optional<std::array<char, 512>> error_text;        // +44, raw bytes
  std::optional<std::array<char, 512>> error_attributes;  // +556, raw bytes
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  // The texts up to their first NUL (see the comment at the top).
  std::string_view error_text_view() const& noexcept { return detail::fixed_text(error_text); }
  std::string_view error_text_view() const&& = delete;
  std::string_view error_attributes_view() const& noexcept { return detail::fixed_text(error_attributes); }
  std::string_view error_attributes_view() const&& = delete;

  BLFX_API static result<a429_error_event> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 111 (CAN_and_General §3.32); layout: format-notes §12.1.
struct a429_status {
  static constexpr object_type type = object_type::a429_status;
  static constexpr std::uint32_t disk_fixed_size = 56;

  object_header header;
  std::optional<std::uint16_t> channel;      // +32
  std::optional<std::uint8_t> dir;           // +34: 0 Rx, 1 Tx
  std::optional<std::uint16_t> parity;       // +36
  std::optional<std::uint32_t> min_gap;      // +40, 1/8 bit time
  std::optional<std::uint32_t> bitrate;      // +44, Hz
  std::optional<std::uint32_t> min_bitrate;  // +48, Hz
  std::optional<std::uint32_t> max_bitrate;  // +52, Hz
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<a429_status> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 112 (CAN_and_General §3.33); layout: format-notes §12.1.
struct a429_bus_statistic {
  static constexpr object_type type = object_type::a429_bus_statistic;
  static constexpr std::uint32_t disk_fixed_size = 584;

  object_header header;
  std::optional<std::uint16_t> channel;                       // +32
  std::optional<std::uint8_t> dir;                            // +34: 0 Rx, 1 Tx
  std::optional<std::uint32_t> busload;                       // +36, 0.01 %
  std::optional<std::uint32_t> data_total;                    // +40
  std::optional<std::uint32_t> error_total;                   // +44
  std::optional<std::uint32_t> bitrate;                       // +48
  std::optional<std::uint16_t> parity_errors;                 // +52
  std::optional<std::uint16_t> bitrate_errors;                // +54
  std::optional<std::uint16_t> gap_errors;                    // +56
  std::optional<std::uint16_t> line_errors;                   // +58
  std::optional<std::uint16_t> format_errors;                 // +60
  std::optional<std::uint16_t> duty_factor_errors;            // +62
  std::optional<std::uint16_t> word_len_errors;               // +64
  std::optional<std::uint16_t> coding_errors;                 // +66
  std::optional<std::uint16_t> idle_errors;                   // +68
  std::optional<std::uint16_t> level_errors;                  // +70
  std::optional<std::array<std::uint16_t, 256>> label_count;  // +72, by label; present when all 512 bytes are
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<a429_bus_statistic> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 113 (CAN_and_General §3.30); layout: format-notes §12.1 (an unlisted
// byte at 39, the error reason signed, the frame gap 8 bytes wide at 56: 88
// bytes, not the document's reading).
struct a429_message {
  static constexpr object_type type = object_type::a429_message;
  static constexpr std::uint32_t disk_fixed_size = 88;

  object_header header;
  std::optional<std::array<std::byte, 4>> a429_data;  // +32, the raw A429 word
  std::optional<std::uint16_t> channel;               // +36
  std::optional<std::uint8_t> dir;                    // +38: 0 Rx, 1 Tx
  std::optional<std::uint8_t> reserved_39;            // +39, not in the document
  std::optional<std::uint32_t> bitrate;               // +40, bit/s
  std::optional<std::int32_t> err_reason;             // +44, bit-coded
  std::optional<std::uint16_t> err_position;          // +48
  std::optional<std::uint64_t> frame_gap;             // +56, ns
  std::optional<std::uint32_t> frame_length;          // +64, ns
  std::optional<std::uint16_t> msg_ctrl;              // +68
  std::optional<std::uint32_t> cycle_time;            // +72, us
  std::optional<std::uint32_t> error;                 // +76
  std::optional<std::uint32_t> bit_len_of_last_bit;   // +80, ns
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<a429_message> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 125 (CAN_and_General §3.35); layout: format-notes §12.1.
struct data_lost_begin {
  static constexpr object_type type = object_type::data_lost_begin;
  static constexpr std::uint32_t disk_fixed_size = 40;

  object_header header;
  std::optional<std::uint32_t> queue_identifier;  // +32
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<data_lost_begin> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 126 (CAN_and_General §3.36); layout: format-notes §12.1 (the time
// stamp is 8 bytes wide at 40, not the 4 the document prints).
struct data_lost_end {
  static constexpr object_type type = object_type::data_lost_end;
  static constexpr std::uint32_t disk_fixed_size = 56;

  object_header header;
  std::optional<std::uint32_t> queue_identifier;              // +32
  std::optional<std::uint64_t> first_object_lost_time_stamp;  // +40, ns
  std::optional<std::uint32_t> number_of_lost_events;         // +48
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<data_lost_end> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

// Type 127 (CAN_and_General §3.37); layout: format-notes §12.1.
struct water_mark_event {
  static constexpr object_type type = object_type::water_mark_event;
  static constexpr std::uint32_t disk_fixed_size = 40;

  object_header header;
  std::optional<std::uint32_t> queue_state;  // +32
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  BLFX_API static result<water_mark_event> decode(object_view view);
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
};

}  // namespace blfx

#endif
