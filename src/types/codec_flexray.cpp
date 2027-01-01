// The objects of the FlexRay document (§3.5 to §3.11): decode and encode by
// the layout rows of layouts/flexray.inc through the shared fixed-size codec
// (codec_fixed.hpp; docs/format-notes.md §11, §12.3). The obsolete types 29,
// 30 and 45 (§3.4) have no layout in the document and stay opaque.
#include "codec_fixed.hpp"
#include "layouts/flexray.inc"

#include <blfx/objects/flexray.hpp>

#include <cstdint>
#include <optional>
#include <tuple>

namespace blfx {

namespace detail {

BLFX_FIXED_BINDING(flexray_v6_start_cycle_event, flexray_v6_start_cycle_event, s.channel, s.dir, s.low_time,
                   s.fpga_tick, s.fpga_tick_overflow, s.client_index, s.cluster_time, s.data_bytes, s.reserved);
BLFX_FIXED_BINDING(flexray_v6_message, flexray_v6_message, s.channel, s.dir, s.low_time, s.fpga_tick,
                   s.fpga_tick_overflow, s.client_index, s.cluster_time, s.frame_id, s.header_crc, s.frame_state,
                   s.length, s.cycle, s.header_bit_mask, s.reserved1, s.reserved2, s.data_bytes);
BLFX_FIXED_BINDING(flexray_vfr_receive_msg, flexray_vfr_receive_msg, s.channel, s.version, s.channel_mask, s.dir,
                   s.client_index, s.cluster_no, s.frame_id, s.header_crc1, s.header_crc2, s.byte_count,
                   s.data_count, s.cycle, s.tag, s.data, s.frame_flags, s.app_parameter, s.data_bytes);
BLFX_FIXED_BINDING(flexray_vfr_receive_msg_ex, flexray_vfr_receive_msg_ex, s.channel, s.version, s.channel_mask,
                   s.dir, s.client_index, s.cluster_no, s.frame_id, s.header_crc1, s.header_crc2, s.byte_count,
                   s.data_count, s.cycle, s.tag, s.data, s.frame_flags, s.app_parameter, s.frame_crc,
                   s.frame_length_ns, s.frame_id1, s.pdu_offset, s.blf_log_mask, s.reserved_w, s.reserved,
                   s.data_bytes);
BLFX_FIXED_BINDING(flexray_vfr_start_cycle, flexray_vfr_start_cycle, s.channel, s.version, s.channel_mask, s.dir,
                   s.cycle, s.client_index, s.cluster_no, s.nm_size, s.data_bytes, s.tag, s.data, s.reserved);
BLFX_FIXED_BINDING(flexray_vfr_status, flexray_vfr_status, s.channel, s.version, s.channel_mask, s.cycle,
                   s.client_index, s.cluster_no, s.wus, s.cc_sync_state, s.tag, s.data, s.reserved);
BLFX_FIXED_BINDING(flexray_vfr_error, flexray_vfr_error, s.channel, s.version, s.channel_mask, s.cycle,
                   s.client_index, s.cluster_no, s.tag, s.data, s.reserved);

// Each binding is checked here by name, and again inside decode_fixed,
// fixed_size and encode_fixed.
#define BLFX_ROWS_OK(S) static_assert(rows_ok<S>, "the layout rows of " #S " do not match its members")
BLFX_ROWS_OK(flexray_v6_start_cycle_event);
BLFX_ROWS_OK(flexray_v6_message);
BLFX_ROWS_OK(flexray_vfr_receive_msg);
BLFX_ROWS_OK(flexray_vfr_receive_msg_ex);
BLFX_ROWS_OK(flexray_vfr_start_cycle);
BLFX_ROWS_OK(flexray_vfr_status);
BLFX_ROWS_OK(flexray_vfr_error);
#undef BLFX_ROWS_OK

// exceeds_documented_max when a present count is above the maximum the
// document states for it (format-notes §12.3). Only the flag: the payload
// arrays are held whole and the count is kept as found.
template <class T>
object_flags count_above(const std::optional<T>& count, std::uint32_t max) noexcept {
  return count && *count > max ? object_flags::exceeds_documented_max : object_flags::none;
}

// Type 41: the payload array holds 64 bytes (FlexRay §3.6); the unit of the
// length is not stated, so only a length above 64 in either unit is flagged.
template <>
struct fixed_hooks<flexray_v6_message> {
  static object_flags decode_flags(const flexray_v6_message& s) noexcept {
    return count_above(s.length, flexray_v6_message::documented_max_length);
  }
};

// Types 50 and 66: the data count is the number of payload bytes stored in
// the 254-byte array (FlexRay §3.7, §3.8). The byte count, the frame's
// payload length, may exceed what is stored and is not flagged.
template <>
struct fixed_hooks<flexray_vfr_receive_msg> {
  static object_flags decode_flags(const flexray_vfr_receive_msg& s) noexcept {
    return count_above(s.data_count, flexray_vfr_receive_msg::documented_max_data);
  }
};

template <>
struct fixed_hooks<flexray_vfr_receive_msg_ex> {
  static object_flags decode_flags(const flexray_vfr_receive_msg_ex& s) noexcept {
    return count_above(s.data_count, flexray_vfr_receive_msg_ex::documented_max_data);
  }
};

// Type 49: the NM vector is at most 12 bytes (FlexRay §3.9.2).
template <>
struct fixed_hooks<flexray_vfr_start_cycle> {
  static object_flags decode_flags(const flexray_vfr_start_cycle& s) noexcept {
    return count_above(s.nm_size, flexray_vfr_start_cycle::documented_max_nm_size);
  }
};

}  // namespace detail

BLFX_FIXED_CODEC(flexray_v6_start_cycle_event)  // type 40 (FlexRay §3.5)
BLFX_FIXED_CODEC(flexray_v6_message)            // type 41 (§3.6)
BLFX_FIXED_CODEC_HOT(flexray_vfr_receive_msg)       // type 50 (§3.7)
BLFX_FIXED_CODEC_HOT(flexray_vfr_receive_msg_ex)    // type 66 (§3.8)
BLFX_FIXED_CODEC(flexray_vfr_start_cycle)       // type 49 (§3.9)
BLFX_FIXED_CODEC(flexray_vfr_status)            // type 48 (§3.10; one 32-byte reserved array, format-notes §12.3)
BLFX_FIXED_CODEC(flexray_vfr_error)             // type 47 (§3.11)

}  // namespace blfx
