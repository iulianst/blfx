/// @file
/// Typed structs for the general, AFDX, A429 and test objects of the
/// CAN_and_General document (docs/format-notes.md §12).
///
/// The fixed-size general, AFDX and A429 objects (types 46, 94, 98, 106 to
/// 113, 125 to 127 and 138) follow the rules of the fixed-size CAN objects
/// (blfx/objects/can.hpp): the object's header and its members in the
/// measured order and width, named after the document's members (an unlisted
/// member as `reserved_<offset>`); a member present only when the object holds
/// all its bytes; fixed_part_short on an object shorter than its structure;
/// `trailing` from the end of the last present member to the object's end;
/// and on encode the type's header, the present members, zero in the
/// alignment gaps before the last present member (and inside a nested
/// structure), then `trailing`, widened with zeros to the whole structure
/// only when every member is present and the struct is not fixed_part_short.
/// A decode then encode gives the input back byte for byte except for
/// non-zero bytes in an alignment gap between two present members or inside
/// a present nested structure, which come back as zero
/// (docs/format-notes.md §11, §12.1).
///
/// A fixed text member (char[512]) is held as its raw bytes; its `*_view()`
/// gives the text up to the first NUL, never past the member's own bytes (the
/// whole member when it holds no NUL). Like the CAN messages' valid_data(),
/// that view points into the struct's own array: it is valid only as long as
/// the struct is, it is not offered on a temporary, and a blfx::visit()
/// visitor must not return it (blfx/visit.hpp). `trailing` points into the
/// bytes the struct was decoded from and is valid exactly as long as those
/// are (blfx/object.hpp).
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
#ifndef BLFX_OBJECTS_GENERAL_HPP
#define BLFX_OBJECTS_GENERAL_HPP

#include <blfx/error.hpp>
#include <blfx/export.hpp>
#include <blfx/object.hpp>
#include <blfx/object_header.hpp>
#include <blfx/object_type.hpp>
#include <blfx/options.hpp>
#include <blfx/wide_text.hpp>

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

/// Type 46 (CAN_and_General §3.16); layout: format-notes §12.1. The latitude
/// and longitude are stored as found: the document gives latitude the range
/// -180..180 and longitude -90..90, the other way round from the usual
/// convention; blfx neither checks nor swaps them.
struct gps_event {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::gps_event;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 80;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint32_t> flags;     ///< +32
  std::optional<std::uint16_t> channel;   ///< +36
  std::optional<std::uint16_t> reserved;  ///< +38, reserved: kept as found and written back
  std::optional<double> latitude;         ///< +40
  std::optional<double> longitude;        ///< +48
  std::optional<double> altitude;         ///< +56, m
  std::optional<double> speed;            ///< +64, km/h
  std::optional<double> course;           ///< +72
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<gps_event> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 94 (CAN_and_General §3.18); layout: format-notes §12.1.
struct wlan_statistic {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::wlan_statistic;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 64;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;          ///< +32
  std::optional<std::uint16_t> flags;            ///< +34: bit 0 Rx/Tx counters valid, bit 1 error counters valid
  std::optional<std::uint32_t> rx_packet_count;  ///< +36
  std::optional<std::uint32_t> rx_byte_count;    ///< +40
  std::optional<std::uint32_t> tx_packet_count;  ///< +44
  std::optional<std::uint32_t> tx_byte_count;    ///< +48
  std::optional<std::uint32_t> collision_count;  ///< +52
  std::optional<std::uint32_t> error_count;      ///< +56
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<wlan_statistic> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 98 (CAN_and_General §3.25); layout: format-notes §12.1.
struct afdx_statistic {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::afdx_statistic;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 88;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;                              ///< +32
  std::optional<std::uint16_t> flags;                                ///< +34
  std::optional<std::uint32_t> rx_packet_count;                      ///< +36
  std::optional<std::uint32_t> rx_byte_count;                        ///< +40
  std::optional<std::uint32_t> tx_packet_count;                      ///< +44
  std::optional<std::uint32_t> tx_byte_count;                        ///< +48
  std::optional<std::uint32_t> collision_count;                      ///< +52
  std::optional<std::uint32_t> error_count;                          ///< +56
  std::optional<std::uint32_t> stat_dropped_redundant_packet_count;  ///< +60
  std::optional<std::uint32_t> stat_dropped_redundant_error_count;   ///< +64
  std::optional<std::uint32_t> stat_dropped_integrity_error_count;   ///< +68
  std::optional<std::uint32_t> stat_avrg_period_msec;                ///< +72
  std::optional<std::uint32_t> stat_avrg_jitter_mysec;               ///< +76
  std::optional<std::uint32_t> vl_id;                                ///< +80
  std::optional<std::uint32_t> stat_duration;                        ///< +84, ms
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<afdx_statistic> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// The link status of one AFDX adapter line (CAN_and_General §3.27), held
/// twice by afdx_status: 16 bytes, 10..11 an alignment gap (written as zero).
struct afdx_line_status {
  std::uint16_t flags = 0;        ///< +0: which of the following are valid
  std::uint8_t link_status = 0;   ///< +2
  std::uint8_t ethernet_phy = 0;  ///< +3
  std::uint8_t duplex = 0;        ///< +4
  std::uint8_t mdi = 0;           ///< +5
  std::uint8_t connector = 0;     ///< +6
  std::uint8_t clock_mode = 0;    ///< +7
  std::uint8_t pairs = 0;         ///< +8
  std::uint8_t reserved = 0;      ///< +9, reserved: kept as found and written back
  std::uint32_t bitrate = 0;      ///< +12, kbit/s

  /// Equal when every member is equal.
  friend constexpr bool operator==(const afdx_line_status&, const afdx_line_status&) = default;
};

/// Type 106 (CAN_and_General §3.28); layout: format-notes §12.1.
struct afdx_status {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::afdx_status;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 72;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;      ///< +32
  std::optional<afdx_line_status> status_a;  ///< +36, line A; present when all 16 bytes are
  std::optional<afdx_line_status> status_b;  ///< +52, line B; present when all 16 bytes are
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<afdx_status> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 107 (CAN_and_General §3.26); layout: format-notes §12.1.
struct afdx_bus_statistic {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::afdx_bus_statistic;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 96;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;                    ///< +32
  std::optional<std::uint16_t> flags;                      ///< +34
  std::optional<std::uint32_t> stat_duration;              ///< +36, us
  std::optional<std::uint32_t> stat_rx_packet_count_hw;    ///< +40
  std::optional<std::uint32_t> stat_tx_packet_count_hw;    ///< +44
  std::optional<std::uint32_t> stat_rx_error_count_hw;     ///< +48
  std::optional<std::uint32_t> stat_tx_error_count_hw;     ///< +52
  std::optional<std::uint32_t> stat_rx_bytes_hw;           ///< +56
  std::optional<std::uint32_t> stat_tx_bytes_hw;           ///< +60
  std::optional<std::uint32_t> stat_rx_packet_count;       ///< +64
  std::optional<std::uint32_t> stat_tx_packet_count;       ///< +68
  std::optional<std::uint32_t> stat_dropped_packet_count;  ///< +72
  std::optional<std::uint32_t> stat_invalid_packet_count;  ///< +76
  std::optional<std::uint32_t> stat_lost_packet_count;     ///< +80
  std::optional<std::uint8_t> line;                        ///< +84: 0 line A, 1 line B
  std::optional<std::uint8_t> link_status;                 ///< +85
  std::optional<std::uint16_t> link_speed;                 ///< +86
  std::optional<std::uint16_t> link_lost;                  ///< +88
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<afdx_bus_statistic> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 109 (CAN_and_General §3.29); layout: format-notes §12.1.
struct afdx_error_event {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::afdx_error_event;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 1064;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;                   ///< +32
  std::optional<std::uint16_t> error_level;               ///< +34: 0 error, 1 warning, 2 information
  std::optional<std::uint32_t> source_identifier;         ///< +36
  std::optional<std::array<char, 512>> error_text;        ///< +40, raw bytes
  std::optional<std::array<char, 512>> error_attributes;  ///< +552, raw bytes
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// The text of `error_text` up to its first NUL (see the comment at the
  /// top of blfx/objects/general.hpp); empty when the member is absent.
  std::string_view error_text_view() const& noexcept { return detail::fixed_text(error_text); }
  /// Deleted: the view would point into a temporary struct.
  std::string_view error_text_view() const&& = delete;
  /// The text of `error_attributes` up to its first NUL, as
  /// error_text_view().
  std::string_view error_attributes_view() const& noexcept { return detail::fixed_text(error_attributes); }
  /// Deleted: the view would point into a temporary struct.
  std::string_view error_attributes_view() const&& = delete;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<afdx_error_event> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 110 (CAN_and_General §3.31); layout: format-notes §12.1.
struct a429_error_event {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::a429_error_event;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 1072;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;                   ///< +32
  std::optional<std::uint16_t> error_type;                ///< +34: 0 error, 1 warning, 2 information
  std::optional<std::uint32_t> source_identifier;         ///< +36
  std::optional<std::uint32_t> err_reason;                ///< +40
  std::optional<std::array<char, 512>> error_text;        ///< +44, raw bytes
  std::optional<std::array<char, 512>> error_attributes;  ///< +556, raw bytes
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// The text of `error_text` up to its first NUL (see the comment at the
  /// top of blfx/objects/general.hpp); empty when the member is absent.
  std::string_view error_text_view() const& noexcept { return detail::fixed_text(error_text); }
  /// Deleted: the view would point into a temporary struct.
  std::string_view error_text_view() const&& = delete;
  /// The text of `error_attributes` up to its first NUL, as
  /// error_text_view().
  std::string_view error_attributes_view() const& noexcept { return detail::fixed_text(error_attributes); }
  /// Deleted: the view would point into a temporary struct.
  std::string_view error_attributes_view() const&& = delete;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<a429_error_event> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 111 (CAN_and_General §3.32); layout: format-notes §12.1.
struct a429_status {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::a429_status;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 56;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;      ///< +32
  std::optional<std::uint8_t> dir;           ///< +34: 0 Rx, 1 Tx
  std::optional<std::uint16_t> parity;       ///< +36
  std::optional<std::uint32_t> min_gap;      ///< +40, 1/8 bit time
  std::optional<std::uint32_t> bitrate;      ///< +44, Hz
  std::optional<std::uint32_t> min_bitrate;  ///< +48, Hz
  std::optional<std::uint32_t> max_bitrate;  ///< +52, Hz
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<a429_status> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 112 (CAN_and_General §3.33); layout: format-notes §12.1.
struct a429_bus_statistic {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::a429_bus_statistic;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 584;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;                       ///< +32
  std::optional<std::uint8_t> dir;                            ///< +34: 0 Rx, 1 Tx
  std::optional<std::uint32_t> busload;                       ///< +36, 0.01 %
  std::optional<std::uint32_t> data_total;                    ///< +40
  std::optional<std::uint32_t> error_total;                   ///< +44
  std::optional<std::uint32_t> bitrate;                       ///< +48
  std::optional<std::uint16_t> parity_errors;                 ///< +52
  std::optional<std::uint16_t> bitrate_errors;                ///< +54
  std::optional<std::uint16_t> gap_errors;                    ///< +56
  std::optional<std::uint16_t> line_errors;                   ///< +58
  std::optional<std::uint16_t> format_errors;                 ///< +60
  std::optional<std::uint16_t> duty_factor_errors;            ///< +62
  std::optional<std::uint16_t> word_len_errors;               ///< +64
  std::optional<std::uint16_t> coding_errors;                 ///< +66
  std::optional<std::uint16_t> idle_errors;                   ///< +68
  std::optional<std::uint16_t> level_errors;                  ///< +70
  std::optional<std::array<std::uint16_t, 256>> label_count;  ///< +72, by label; present when all 512 bytes are
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<a429_bus_statistic> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 113 (CAN_and_General §3.30); layout: format-notes §12.1 (an unlisted
/// byte at 39, the error reason signed, the frame gap 8 bytes wide at 56: 88
/// bytes, not the document's reading).
struct a429_message {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::a429_message;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 88;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::array<std::byte, 4>> a429_data;  ///< +32, the raw A429 word
  std::optional<std::uint16_t> channel;               ///< +36
  std::optional<std::uint8_t> dir;                    ///< +38: 0 Rx, 1 Tx
  std::optional<std::uint8_t> reserved_39;            ///< +39, not in the document
  std::optional<std::uint32_t> bitrate;               ///< +40, bit/s
  std::optional<std::int32_t> err_reason;             ///< +44, bit-coded
  std::optional<std::uint16_t> err_position;          ///< +48
  std::optional<std::uint64_t> frame_gap;             ///< +56, ns
  std::optional<std::uint32_t> frame_length;          ///< +64, ns
  std::optional<std::uint16_t> msg_ctrl;              ///< +68
  std::optional<std::uint32_t> cycle_time;            ///< +72, us
  std::optional<std::uint32_t> error;                 ///< +76
  std::optional<std::uint32_t> bit_len_of_last_bit;   ///< +80, ns
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<a429_message> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 125 (CAN_and_General §3.35); layout: format-notes §12.1.
struct data_lost_begin {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::data_lost_begin;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 40;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint32_t> queue_identifier;  ///< +32
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<data_lost_begin> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 126 (CAN_and_General §3.36); layout: format-notes §12.1 (the time
/// stamp is 8 bytes wide at 40, as the 2026 edition prints it; the 2021
/// edition printed 4).
struct data_lost_end {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::data_lost_end;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 56;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint32_t> queue_identifier;              ///< +32
  std::optional<std::uint64_t> first_object_lost_time_stamp;  ///< +40, ns
  std::optional<std::uint32_t> number_of_lost_events;         ///< +48
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<data_lost_end> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 127 (CAN_and_General §3.37); layout: format-notes §12.1.
struct water_mark_event {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::water_mark_event;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 40;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint32_t> queue_state;  ///< +32
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<water_mark_event> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 138 (CAN_and_General §3.41, 2026 edition); layout: format-notes
/// §12.1. The document calls the two type members internal identifiers.
/// Bytes 52..55 are tail padding (trailing).
struct tunnel_protocol_decoder_event {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::tunnel_protocol_decoder_event;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 56;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint32_t> decoder_type;  ///< +32
  std::optional<std::uint32_t> event_type;    ///< +36
  std::optional<std::uint32_t> device_id;     ///< +40
  std::optional<std::uint32_t> stream_id;     ///< +44
  std::optional<std::uint32_t> interface_id;  ///< +48
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<tunnel_protocol_decoder_event> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 108 (CAN_and_General §3.42, 2026 edition); layout: format-notes
/// §12.1. It matches a video frame number to the timestamp in its header.
struct video_sync {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::video_sync;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 40;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint64_t> frame_number;  ///< +32
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<video_sync> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

// ---------------------------------------------------------------------------
/// @file
/// @section objects_variable The variable-length general objects
/// The variable-length general objects (types 6 to 9, 65, 72, 92, 93, 96, 97
/// and 128). On disk each is a fixed part (the 32-bit C structure, its
/// pointer slots zero; for type 128 the structure up to its first pointer)
/// followed directly by the variable parts in the order the document lists
/// them, without terminators (docs/format-notes.md §11, §12.1). Each struct
/// holds the header, the fixed members (each present only when the object
/// holds all its bytes, length members included), each part as an optional
/// span into the decoded bytes, `trailing` and `anomalies`. Type 118 (at the
/// end) holds wide texts instead, with its own rules for widths and lengths.
///
/// Decoding: an object shorter than its fixed part has no parts, is flagged
/// fixed_part_short, its length members are not used, and its trailing bytes
/// run from the last present member's end. Otherwise each part is taken from
/// its length member, in order from the end of the fixed part; lengths that
/// together run past the object's end make the decode fail with
/// errc::corrupt_object (the object itself stays readable). The bytes after
/// the last part are `trailing`. Text parts are bytes as found: the
/// documents name no character encoding, and no terminator is stored.
///
/// Encoding: each length member is written from its part's size, never from
/// the struct's length member (an absent part is empty); a part too long for
/// its length member (65535 bytes for a 2-byte one) or an object above
/// 2^32 - 1 bytes is errc::invalid_object. The fixed part is written whole,
/// gaps, pointer slots and absent members zero, then the parts, then
/// `trailing`. A decode then encode gives the input back byte for byte when
/// its gap and pointer-slot bytes were zero; other bytes there come back as
/// zero, and type 128's word at +20 comes back as 12 whatever was read
/// (docs/format-notes.md §11). A struct still flagged fixed_part_short is
/// written as it was decoded (header, present members, trailing); holding a
/// part then is errc::invalid_object, as is reaching the fixed part's size
/// with its last present member's end plus its trailing bytes. The trailing bytes may lie in the
/// output buffer (an in-place re-encode); a part lying there is
/// errc::invalid_argument.

/// Types 6 to 9 (CAN_and_General §3.14); layout: format-notes §12.1. One
/// struct for the four type numbers; `kind` is the number the object carries
/// (env_integer, env_double, env_string or env_data: the type of the data)
/// and the number written.
///
/// Its encoding and decoding: @ref objects_variable.
struct environment_variable {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::env_integer;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 48;
  /// True for the type numbers this struct decodes and writes: 6 to 9.
  static constexpr bool accepts_type(std::uint32_t number) noexcept { return number >= 6 && number <= 9; }

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  /// The object's type number, which gives the type of the data: the one
  /// decoded, and the one written (env_integer, env_double, env_string or
  /// env_data).
  object_type kind = object_type::env_integer;
  std::optional<std::uint32_t> name_length;  ///< +32; decoded as found, written from `name`
  std::optional<std::uint32_t> data_length;  ///< +36; decoded as found, written from `data`
  std::optional<std::span<const std::byte>> name;  ///< first part; absent when fixed_part_short, written as empty when absent
  std::optional<std::span<const std::byte>> data;  ///< second part; absent and written as `name` is
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<environment_variable> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 65 (CAN_and_General §3.21); layout: format-notes §12.1. The text is
/// 8-bit characters of an unnamed encoding, held as bytes. For the source
/// db_channel_info the reserved member holds the channel information; the
/// accessors below read it (empty for any other source).
///
/// Its encoding and decoding: @ref objects_variable.
struct app_text {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::app_text;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 48;
  /// `source` 0: the text is a measurement comment.
  static constexpr std::uint32_t source_measurement_comment = 0;
  /// `source` 1: the text holds database information for a channel, and
  /// `reserved` the channel information (the db_ accessors below).
  static constexpr std::uint32_t source_db_channel_info = 1;
  /// `source` 2: one chunk of a metadata document; `reserved` holds the
  /// document's bytes from this chunk on in its low 24 bits and the
  /// document's type in its top byte (docs/format-notes.md §12.1).
  static constexpr std::uint32_t source_metadata = 2;
  /// `source` 3: the text refers to an attached file (CAN_and_General
  /// §3.21).
  static constexpr std::uint32_t source_attachment = 3;
  /// `source` 4: a trace line; `reserved` holds the trace-line flags: bits
  /// 0-3 source, bit 4 show in trace, bit 5 text only (docs/format-notes.md
  /// §17).
  static constexpr std::uint32_t source_trace_line = 4;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint32_t> source;       ///< +32
  std::optional<std::uint32_t> reserved;     ///< +36, its meaning depends on `source`
  std::optional<std::uint32_t> text_length;  ///< +40; decoded as found, written from `text`
  /// The text, the only part after the fixed part; absent when the object
  /// is fixed_part_short, and written as empty when absent.
  std::optional<std::span<const std::byte>> text;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Bits 0..7 of the channel information: the version of the data.
  ///
  /// The channel information of a db_channel_info text: bits 0..7 the version
  /// of the data, 8..15 the channel number, 16..23 the bus type (as the 2026
  /// edition prints it; the 2021 edition started that range at bit 15, inside
  /// the channel number), bit 24 set for a CAN FD channel (format-notes
  /// §12.1). Each accessor is empty unless `source` is db_channel_info and
  /// `reserved` is present.
  constexpr std::optional<std::uint8_t> db_channel_version() const noexcept { return db_byte(0); }
  /// Bits 8..15 of the channel information: the channel number (see
  /// db_channel_version()).
  constexpr std::optional<std::uint8_t> db_channel_number() const noexcept { return db_byte(8); }
  /// Bits 16..23 of the channel information: the bus type (see
  /// db_channel_version()).
  constexpr std::optional<std::uint8_t> db_bus_type() const noexcept { return db_byte(16); }
  /// Bit 24 of the channel information: set for a CAN FD channel (see
  /// db_channel_version()).
  constexpr std::optional<bool> db_channel_is_can_fd() const noexcept {
    if (!db_channel_info()) {
      return std::nullopt;
    }
    return ((*reserved >> 24) & 1u) != 0;
  }

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<app_text> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;

private:
  constexpr bool db_channel_info() const noexcept {
    return source == source_db_channel_info && reserved.has_value();
  }
  constexpr std::optional<std::uint8_t> db_byte(unsigned shift) const noexcept {
    if (!db_channel_info()) {
      return std::nullopt;
    }
    return static_cast<std::uint8_t>((*reserved >> shift) & 0xFFu);
  }
};

/// Type 72 (CAN_and_General §3.15); layout: format-notes §12.1. The data is
/// held as bytes. Its elements, by `variable_type`: double (1) and LONGLONG
/// (6) 8 bytes, LONG (2) 4 bytes, the arrays of those (4, 5) multiples of
/// them, the string (3) and byte array (7) single bytes. A decode flags the
/// struct malformed when the data's length is not a whole number of its
/// elements; the bytes are kept either way. `representation` says whether a
/// LONG or LONGLONG is signed (0) or unsigned (1).
///
/// Its encoding and decoding: @ref objects_variable.
struct system_variable {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::system_variable;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 64;
  /// `variable_type` 1: one double, 8 bytes.
  static constexpr std::uint32_t type_double = 1;
  /// `variable_type` 2: one LONG, 4 bytes.
  static constexpr std::uint32_t type_long = 2;
  /// `variable_type` 3: a string, 1-byte elements.
  static constexpr std::uint32_t type_string = 3;
  /// `variable_type` 4: an array of doubles, 8 bytes each.
  static constexpr std::uint32_t type_double_array = 4;
  /// `variable_type` 5: an array of LONGs, 4 bytes each.
  static constexpr std::uint32_t type_long_array = 5;
  /// `variable_type` 6: one LONGLONG, 8 bytes.
  static constexpr std::uint32_t type_longlong = 6;
  /// `variable_type` 7: a byte array, 1-byte elements.
  static constexpr std::uint32_t type_byte_array = 7;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint32_t> variable_type;                 ///< +32 (the document's mType)
  std::optional<std::uint32_t> representation;                ///< +36
  std::optional<std::array<std::uint32_t, 2>> reserved;       ///< +40, present when all 8 bytes are
  std::optional<std::uint32_t> name_length;                   ///< +48; decoded as found, written from `name`
  std::optional<std::uint32_t> data_length;                   ///< +52; decoded as found, written from `data`
  /// The variable's name, the first part; absent when the object is
  /// fixed_part_short, and written as empty when absent.
  std::optional<std::span<const std::byte>> name;
  /// The variable's value as bytes, the second part; absent and written as
  /// `name` is.
  std::optional<std::span<const std::byte>> data;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// The width in bytes of one element of a variable of type `variable_type`
  /// (above); 0 for a number the document does not define.
  static constexpr std::uint32_t element_width(std::uint32_t variable_type) noexcept {
    switch (variable_type) {
      case type_double:
      case type_double_array:
      case type_longlong:
        return 8;
      case type_long:
      case type_long_array:
        return 4;
      case type_string:
      case type_byte_array:
        return 1;
      default:
        return 0;
    }
  }
  /// How many elements the data holds; empty without a type of known width,
  /// without data, or when the data is not a whole number of elements.
  BLFX_API std::optional<std::uint64_t> element_count() const noexcept;
  /// Element `index` as a double (types 1 and 4); empty for other types, out
  /// of range, without data, or when the data is not a whole number of
  /// elements.
  BLFX_API std::optional<double> double_element(std::uint64_t index) const noexcept;
  /// Element `index` of a LONG (2, 5: 4 bytes) or LONGLONG (6: 8 bytes)
  /// variable, sign-extended; `representation` says whether this or
  /// unsigned_element() applies. Empty for other types, out of range,
  /// without data, or when the data is not a whole number of elements.
  BLFX_API std::optional<std::int64_t> signed_element(std::uint64_t index) const noexcept;
  /// Element `index` of a LONG or LONGLONG variable, zero-extended (see
  /// signed_element()). Empty in the same cases as signed_element().
  BLFX_API std::optional<std::uint64_t> unsigned_element(std::uint64_t index) const noexcept;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<system_variable> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 92 (CAN_and_General §3.22); layout: format-notes §12.1.
///
/// Its encoding and decoding: @ref objects_variable.
struct event_comment {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::event_comment;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 48;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint32_t> commented_event_type;  ///< +32
  std::optional<std::uint32_t> text_length;           ///< +36; decoded as found, written from `text`
  /// The comment's text, the only part; absent when the object is
  /// fixed_part_short, and written as empty when absent.
  std::optional<std::span<const std::byte>> text;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<event_comment> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 93 (CAN_and_General §3.17); layout: format-notes §12.1. The document
/// states at most 2342 frame bytes: a decode of a longer frame flags the struct
/// exceeds_documented_max, and such a struct is still written.
///
/// Its encoding and decoding: @ref objects_variable.
struct wlan_frame {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::wlan_frame;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 48;
  /// The most frame bytes the document states: a decode of a longer frame
  /// flags exceeds_documented_max; such a struct is still written.
  static constexpr std::uint32_t documented_max_frame = 2342;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;          ///< +32
  std::optional<std::uint16_t> flags;            ///< +34: bit 0 genuine MAC header, bit 1 correct frame control
  std::optional<std::uint8_t> dir;               ///< +36: 0 Rx, 1 Tx, 2 TxRq
  std::optional<std::uint8_t> radio_channel;     ///< +37
  std::optional<std::int16_t> signal_strength;   ///< +38, dBm
  std::optional<std::uint16_t> signal_quality;   ///< +40
  std::optional<std::uint16_t> frame_length;     ///< +42; decoded as found, written from `frame_data`
  /// The frame's bytes, the only part; absent when the object is
  /// fixed_part_short, and written as empty when absent.
  std::optional<std::span<const std::byte>> frame_data;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<wlan_frame> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 96 (CAN_and_General §3.23); layout: format-notes §12.1.
///
/// Its encoding and decoding: @ref objects_variable.
struct global_marker {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::global_marker;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 72;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint32_t> commented_event_type;  ///< +32
  std::optional<std::uint32_t> foreground_color;      ///< +36
  std::optional<std::uint32_t> background_color;      ///< +40
  std::optional<std::uint8_t> is_relocatable;         ///< +44
  std::optional<std::uint32_t> group_name_length;     ///< +48; decoded as found, written from `group_name`
  std::optional<std::uint32_t> marker_name_length;    ///< +52; decoded as found, written from `marker_name`
  std::optional<std::uint32_t> description_length;    ///< +56; decoded as found, written from `description`
  /// The marker's group name, the first part; absent when the object is
  /// fixed_part_short, and written as empty when absent.
  std::optional<std::span<const std::byte>> group_name;
  /// The marker's name, the second part; absent and written as
  /// `group_name` is.
  std::optional<std::span<const std::byte>> marker_name;
  /// The marker's description, the third part; absent and written as
  /// `group_name` is.
  std::optional<std::span<const std::byte>> description;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<global_marker> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 97 (CAN_and_General §3.24); layout: format-notes §12.1. The document
/// states at most 1500 payload bytes for AFDX and 1582 for raw Ethernet: a
/// decode of a longer payload than 1582 flags the struct
/// exceeds_documented_max, and such a struct is still written.
///
/// Its encoding and decoding: @ref objects_variable.
struct afdx_frame {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::afdx_frame;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 72;
  /// The most payload bytes the document states for raw Ethernet: a decode
  /// of a longer payload flags exceeds_documented_max; such a struct is
  /// still written.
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
  std::optional<std::uint8_t> eth_channel;                      ///< +54
  std::optional<std::uint16_t> afdx_flags;                      ///< +56
  std::optional<std::uint32_t> bag_usec;                        ///< +60
  std::optional<std::uint16_t> payload_length;                  ///< +64; decoded as found, written from `payload`
  /// The frame's payload, the only part; absent when the object is
  /// fixed_part_short, and written as empty when absent.
  std::optional<std::span<const std::byte>> payload;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<afdx_frame> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 128 (CAN_and_General §3.19); layout: format-notes §12.1. Its header is
/// version 3, whose field at +20 (header.client_index_or_static_size) is the
/// size of the static part: decoded as found, always written as
/// static_part_size (12).
///
/// Its encoding and decoding: @ref objects_variable.
struct trigger_condition {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::trigger_condition;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 44;
  /// The static part's size, written into the version-3 header's field at
  /// +20 (`header.client_index_or_static_size`) whatever the struct holds
  /// there: disk_fixed_size less the 32-byte header.
  static constexpr std::uint16_t static_part_size = 12;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint32_t> state;                        ///< +32
  std::optional<std::uint32_t> trigger_block_name_length;    ///< +36; written from `trigger_block_name`
  std::optional<std::uint32_t> trigger_condition_length;     ///< +40; written from `trigger_condition_text`
  /// The trigger block's name, the first part; absent when the object is
  /// fixed_part_short, and written as empty when absent.
  std::optional<std::span<const std::byte>> trigger_block_name;
  /// The trigger condition, the second part (the document's
  /// mTriggerCondition); absent and written as `trigger_block_name` is.
  std::optional<std::span<const std::byte>> trigger_condition_text;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<trigger_condition> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 118 (CAN_and_General §3.34); layout: format-notes §12.1, wide
/// characters: format-notes §14. Its three texts are wide characters of the
/// writing library: 2-byte UTF-16 from the Windows library, 4-byte UTF-32
/// from the Linux one; each length counts characters (code units), not
/// bytes, and the object holds no terminator.
///
/// Decoding: the width is read from the size, which must be exactly the
/// fixed part (60) plus 2 or 4 times the sum of the three lengths (sums and
/// products in 64 bits; a sum of 0 is width 2); any other size makes the
/// decode fail with errc::corrupt_object, so a decoded object has no
/// trailing bytes unless it is shorter than its fixed part (then it has no
/// parts and is flagged fixed_part_short, as for the other variable-length
/// types). Each part is a blfx::wide_text over the object's bytes, the units
/// as found.
///
/// Encoding: the texts are written at encode_options::wide_char_width (the
/// writer's: 2 by default, 4 for files meant for the Linux library). A text
/// already at that width is copied unit for unit, invalid units included; a
/// text of the other width is converted, and one holding a unit that is not
/// a valid character (an unpaired surrogate; in UTF-32 a surrogate value or
/// a value above 0x10FFFF) is errc::invalid_object, nothing written. Each
/// length member is the number of units written, counted after the
/// conversion (a character above 0xFFFF is 2 UTF-16 units, 1 UTF-32 unit). A
/// width other than 2 or 4 is errc::invalid_argument. A struct that is not
/// flagged fixed_part_short and holds trailing bytes is errc::invalid_object:
/// a reader would take them as part of the texts' size. A flagged one must
/// end below 60 bytes, trailing bytes included.
///
/// The other variable-length rules: @ref objects_variable.
struct test_structure {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::test_structure;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 60;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint32_t> executing_object_identity;     ///< +32
  std::optional<std::uint16_t> element_type;                  ///< +36, the document's mType
  std::optional<std::uint32_t> unique_no;                     ///< +40
  std::optional<std::uint16_t> action;                        ///< +44
  std::optional<std::uint16_t> verdict;                       ///< +46, the document's mResult
  std::optional<std::uint32_t> executing_object_name_length;  ///< +48, characters; written from the text
  std::optional<std::uint32_t> name_length;                   ///< +52, characters; written from the text
  std::optional<std::uint32_t> text_length;                   ///< +56, characters; written from the text
  /// The name of the executing object, the first text; absent when the
  /// object is fixed_part_short, and written as empty when absent.
  std::optional<wide_text> executing_object_name;
  /// The element's name, the second text; absent and written as
  /// `executing_object_name` is.
  std::optional<wide_text> name;
  /// The element's text, the third; absent and written as
  /// `executing_object_name` is.
  std::optional<wide_text> text;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<test_structure> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

}  // namespace blfx

#endif
