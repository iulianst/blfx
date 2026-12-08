// The fixed-size general, AFDX and A429 objects of the CAN_and_General
// document (§3.16, §3.18, §3.25 to §3.33, §3.35 to §3.37, and §3.41, §3.42
// of the 2026 edition): decode and encode
// by the layout rows of layouts/can_general.inc through the shared
// fixed-size codec (codec_fixed.hpp; docs/format-notes.md §11, §12.1).
#include "codec_fixed.hpp"
#include "layouts/can_general.inc"

#include <blfx/objects/general.hpp>

#include <cstdint>
#include <tuple>

namespace blfx {

namespace detail {

// The AFDX line status (§3.27), nested in type 106 at 36 and 52: 16 bytes,
// 10..11 an alignment gap.
template <>
struct nested_binding<afdx_line_status> {
  static constexpr const auto& rows = layouts::afdx_line_status;
  static constexpr std::uint32_t size = 16;
  template <class X>
  static auto members(X& s) noexcept {
    return std::tie(s.flags, s.link_status, s.ethernet_phy, s.duplex, s.mdi, s.connector, s.clock_mode, s.pairs,
                    s.reserved, s.bitrate);
  }
};

BLFX_FIXED_BINDING(gps_event, gps_event, s.flags, s.channel, s.reserved, s.latitude, s.longitude, s.altitude, s.speed,
                   s.course);
BLFX_FIXED_BINDING(wlan_statistic, wlan_statistic, s.channel, s.flags, s.rx_packet_count, s.rx_byte_count,
                   s.tx_packet_count, s.tx_byte_count, s.collision_count, s.error_count);
BLFX_FIXED_BINDING(afdx_statistic, afdx_statistic, s.channel, s.flags, s.rx_packet_count, s.rx_byte_count,
                   s.tx_packet_count, s.tx_byte_count, s.collision_count, s.error_count,
                   s.stat_dropped_redundant_packet_count, s.stat_dropped_redundant_error_count,
                   s.stat_dropped_integrity_error_count, s.stat_avrg_period_msec, s.stat_avrg_jitter_mysec, s.vl_id,
                   s.stat_duration);
BLFX_FIXED_BINDING(afdx_status, afdx_status, s.channel, s.status_a, s.status_b);
BLFX_FIXED_BINDING(afdx_bus_statistic, afdx_bus_statistic, s.channel, s.flags, s.stat_duration,
                   s.stat_rx_packet_count_hw, s.stat_tx_packet_count_hw, s.stat_rx_error_count_hw,
                   s.stat_tx_error_count_hw, s.stat_rx_bytes_hw, s.stat_tx_bytes_hw, s.stat_rx_packet_count,
                   s.stat_tx_packet_count, s.stat_dropped_packet_count, s.stat_invalid_packet_count,
                   s.stat_lost_packet_count, s.line, s.link_status, s.link_speed, s.link_lost);
BLFX_FIXED_BINDING(afdx_error_event, afdx_error_event, s.channel, s.error_level, s.source_identifier, s.error_text,
                   s.error_attributes);
BLFX_FIXED_BINDING(a429_error_event, a429_error_event, s.channel, s.error_type, s.source_identifier, s.err_reason,
                   s.error_text, s.error_attributes);
BLFX_FIXED_BINDING(a429_status, a429_status, s.channel, s.dir, s.parity, s.min_gap, s.bitrate, s.min_bitrate,
                   s.max_bitrate);
BLFX_FIXED_BINDING(a429_bus_statistic, a429_bus_statistic, s.channel, s.dir, s.busload, s.data_total,
                   s.error_total, s.bitrate, s.parity_errors, s.bitrate_errors, s.gap_errors, s.line_errors,
                   s.format_errors, s.duty_factor_errors, s.word_len_errors, s.coding_errors, s.idle_errors,
                   s.level_errors, s.label_count);
BLFX_FIXED_BINDING(a429_message, a429_message, s.a429_data, s.channel, s.dir, s.reserved_39, s.bitrate, s.err_reason,
                   s.err_position, s.frame_gap, s.frame_length, s.msg_ctrl, s.cycle_time, s.error,
                   s.bit_len_of_last_bit);
BLFX_FIXED_BINDING(data_lost_begin, data_lost_begin, s.queue_identifier);
BLFX_FIXED_BINDING(data_lost_end, data_lost_end, s.queue_identifier, s.first_object_lost_time_stamp,
                   s.number_of_lost_events);
BLFX_FIXED_BINDING(water_mark_event, water_mark_event, s.queue_state);
BLFX_FIXED_BINDING(tunnel_protocol_decoder_event, tunnel_protocol_decoder_event, s.decoder_type, s.event_type,
                   s.device_id, s.stream_id, s.interface_id);
BLFX_FIXED_BINDING(video_sync, video_sync, s.frame_number);

// Each binding is checked here by name, and again inside decode_fixed,
// fixed_size and encode_fixed.
#define BLFX_ROWS_OK(S) static_assert(rows_ok<S>, "the layout rows of " #S " do not match its members")
BLFX_ROWS_OK(gps_event);
BLFX_ROWS_OK(wlan_statistic);
BLFX_ROWS_OK(afdx_statistic);
BLFX_ROWS_OK(afdx_status);
BLFX_ROWS_OK(afdx_bus_statistic);
BLFX_ROWS_OK(afdx_error_event);
BLFX_ROWS_OK(a429_error_event);
BLFX_ROWS_OK(a429_status);
BLFX_ROWS_OK(a429_bus_statistic);
BLFX_ROWS_OK(a429_message);
BLFX_ROWS_OK(data_lost_begin);
BLFX_ROWS_OK(data_lost_end);
BLFX_ROWS_OK(water_mark_event);
BLFX_ROWS_OK(tunnel_protocol_decoder_event);
BLFX_ROWS_OK(video_sync);
#undef BLFX_ROWS_OK

}  // namespace detail

BLFX_FIXED_CODEC(gps_event)           // type 46 (CAN_and_General §3.16)
BLFX_FIXED_CODEC(wlan_statistic)      // type 94 (§3.18)
BLFX_FIXED_CODEC(afdx_statistic)      // type 98 (§3.25)
BLFX_FIXED_CODEC(afdx_status)         // type 106 (§3.28, with §3.27 nested twice)
BLFX_FIXED_CODEC(afdx_bus_statistic)  // type 107 (§3.26)
BLFX_FIXED_CODEC(afdx_error_event)    // type 109 (§3.29)
BLFX_FIXED_CODEC(a429_error_event)    // type 110 (§3.31)
BLFX_FIXED_CODEC(a429_status)         // type 111 (§3.32)
BLFX_FIXED_CODEC(a429_bus_statistic)  // type 112 (§3.33)
BLFX_FIXED_CODEC(a429_message)        // type 113 (§3.30; measured layout, format-notes §12.1)
BLFX_FIXED_CODEC(data_lost_begin)     // type 125 (§3.35)
BLFX_FIXED_CODEC(data_lost_end)       // type 126 (§3.36; 8-byte time stamp, format-notes §12.1)
BLFX_FIXED_CODEC(water_mark_event)    // type 127 (§3.37)
BLFX_FIXED_CODEC(tunnel_protocol_decoder_event)  // type 138 (§3.41, 2026 edition)
BLFX_FIXED_CODEC(video_sync)                     // type 108 (§3.42, 2026 edition)

}  // namespace blfx
