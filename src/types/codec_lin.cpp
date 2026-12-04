// The LIN document's objects without versioned layouts (LIN §3.2.1 to
// §3.2.9, §3.8 to §3.13, §3.15 to §3.17, §3.19): decode and encode by the
// layout rows of layouts/lin.inc through the shared fixed-size codec
// (codec_fixed.hpp; docs/format-notes.md §11, §12.4). The common LIN event
// structures they nest are bound in codec_lin_helpers.hpp.
#include "codec_fixed.hpp"
#include "codec_lin_helpers.hpp"
#include "layouts/lin.inc"

#include <blfx/objects/lin.hpp>

#include <cstdint>
#include <optional>
#include <tuple>

namespace blfx {

namespace detail {

BLFX_FIXED_BINDING(lin_message, lin_message, s.channel, s.id, s.dlc, s.data, s.fsm_id, s.fsm_state, s.header_time,
                   s.full_time, s.crc, s.dir, s.reserved);
BLFX_FIXED_BINDING(lin_crc_error, lin_crc_error, s.channel, s.id, s.dlc, s.data, s.fsm_id, s.fsm_state, s.header_time,
                   s.full_time, s.crc, s.dir, s.reserved);
BLFX_FIXED_BINDING(lin_receive_error, lin_receive_error, s.channel, s.id, s.dlc, s.fsm_id, s.fsm_state, s.header_time,
                   s.full_time, s.state_reason, s.offending_byte, s.short_error, s.timeout_during_dlc_detection);
BLFX_FIXED_BINDING(lin_send_error, lin_send_error, s.channel, s.id, s.dlc, s.fsm_id, s.fsm_state, s.header_time,
                   s.full_time);
BLFX_FIXED_BINDING(lin_sync_error, lin_sync_error, s.channel, s.dummy, s.time_diff);
BLFX_FIXED_BINDING(lin_wakeup_event, lin_wakeup_event, s.channel, s.signal, s.external);
BLFX_FIXED_BINDING(lin_spike_event, lin_spike_event, s.channel, s.width);
BLFX_FIXED_BINDING(lin_long_dom_signal_event, lin_long_dom_signal_event, s.lin_bus_event, s.signal_state,
                   s.reserved);
BLFX_FIXED_BINDING(lin_statistic_event, lin_statistic_event, s.channel, s.bus_load, s.bursts_total, s.bursts_overrun,
                   s.frames_sent, s.frames_received, s.frames_unanswered);
BLFX_FIXED_BINDING(lin_wakeup_event2, lin_wakeup_event2, s.lin_bus_event, s.length_info, s.signal, s.external,
                   s.reserved);
BLFX_FIXED_BINDING(lin_spike_event2, lin_spike_event2, s.lin_bus_event, s.width, s.internal, s.reserved);
BLFX_FIXED_BINDING(lin_long_dom_signal_event2, lin_long_dom_signal_event2, s.lin_bus_event, s.signal_state,
                   s.reserved, s.length);
BLFX_FIXED_BINDING(lin_dlc_info, lin_dlc_info, s.channel, s.id, s.dlc);
BLFX_FIXED_BINDING(lin_checksum_info, lin_checksum_info, s.channel, s.id, s.checksum_model);
BLFX_FIXED_BINDING(lin_slave_timeout, lin_slave_timeout, s.channel, s.slave_id, s.state_id, s.follow_state_id);
BLFX_FIXED_BINDING(lin_baudrate_event, lin_baudrate_event, s.channel, s.dummy, s.baudrate);
BLFX_FIXED_BINDING(lin_sleep_mode_event, lin_sleep_mode_event, s.channel, s.reason, s.flags);
BLFX_FIXED_BINDING(lin_unexpected_wakeup, lin_unexpected_wakeup, s.lin_bus_event, s.width, s.signal, s.reserved);
BLFX_FIXED_BINDING(lin_disturbance_event, lin_disturbance_event, s.channel, s.id, s.disturbing_frame_id,
                   s.disturbance_type, s.byte_index, s.bit_index, s.bit_offset_in_sixteenth_bits,
                   s.disturbance_length_in_sixteenth_bits);

// Each binding is checked here by name, and again inside decode_fixed,
// fixed_size and encode_fixed.
#define BLFX_ROWS_OK(S) static_assert(rows_ok<S>, "the layout rows of " #S " do not match its members")
BLFX_ROWS_OK(lin_message);
BLFX_ROWS_OK(lin_crc_error);
BLFX_ROWS_OK(lin_receive_error);
BLFX_ROWS_OK(lin_send_error);
BLFX_ROWS_OK(lin_sync_error);
BLFX_ROWS_OK(lin_wakeup_event);
BLFX_ROWS_OK(lin_spike_event);
BLFX_ROWS_OK(lin_long_dom_signal_event);
BLFX_ROWS_OK(lin_statistic_event);
BLFX_ROWS_OK(lin_wakeup_event2);
BLFX_ROWS_OK(lin_spike_event2);
BLFX_ROWS_OK(lin_long_dom_signal_event2);
BLFX_ROWS_OK(lin_dlc_info);
BLFX_ROWS_OK(lin_checksum_info);
BLFX_ROWS_OK(lin_slave_timeout);
BLFX_ROWS_OK(lin_baudrate_event);
BLFX_ROWS_OK(lin_sleep_mode_event);
BLFX_ROWS_OK(lin_unexpected_wakeup);
BLFX_ROWS_OK(lin_disturbance_event);
#undef BLFX_ROWS_OK

// exceeds_documented_max when a present frame length is above the data
// array's 8 bytes (format-notes §12.4). Only the flag: the array is held
// whole and the length is kept as found.
template <class S>
object_flags dlc_above_array(const S& s) noexcept {
  return s.dlc && *s.dlc > S::documented_max_dlc ? object_flags::exceeds_documented_max : object_flags::none;
}

// Types 11 and 12: the frame length beside the 8-byte data array (LIN
// §3.2.1, §3.2.2).
template <>
struct fixed_hooks<lin_message> {
  static object_flags decode_flags(const lin_message& s) noexcept { return dlc_above_array(s); }
};

template <>
struct fixed_hooks<lin_crc_error> {
  static object_flags decode_flags(const lin_crc_error& s) noexcept { return dlc_above_array(s); }
};

}  // namespace detail

BLFX_FIXED_CODEC(lin_message)                 // type 11 (LIN §3.2.1)
BLFX_FIXED_CODEC(lin_crc_error)               // type 12 (§3.2.2)
BLFX_FIXED_CODEC(lin_receive_error)           // type 14 (§3.2.3)
BLFX_FIXED_CODEC(lin_send_error)              // type 15 (§3.2.4)
BLFX_FIXED_CODEC(lin_sync_error)              // type 18 (§3.2.5)
BLFX_FIXED_CODEC(lin_wakeup_event)            // type 21 (§3.2.6)
BLFX_FIXED_CODEC(lin_spike_event)             // type 43 (§3.2.7; 34..35 an alignment gap)
BLFX_FIXED_CODEC(lin_long_dom_signal_event)   // type 64 (§3.2.8, with §3.1.4 nested)
BLFX_FIXED_CODEC(lin_statistic_event)         // type 54 (§3.2.9; 34..39 an alignment gap)
BLFX_FIXED_CODEC(lin_wakeup_event2)           // type 62 (§3.8, with §3.1.4 nested)
BLFX_FIXED_CODEC(lin_spike_event2)            // type 63 (§3.9, with §3.1.4 nested)
BLFX_FIXED_CODEC(lin_long_dom_signal_event2)  // type 75 (§3.10, with §3.1.4 nested)
BLFX_FIXED_CODEC(lin_dlc_info)                // type 13 (§3.11)
BLFX_FIXED_CODEC(lin_checksum_info)           // type 42 (§3.12)
BLFX_FIXED_CODEC(lin_slave_timeout)           // type 16 (§3.13)
BLFX_FIXED_CODEC(lin_baudrate_event)          // type 19 (§3.15)
BLFX_FIXED_CODEC(lin_sleep_mode_event)        // type 20 (§3.16)
BLFX_FIXED_CODEC(lin_unexpected_wakeup)       // type 87 (§3.17, with §3.1.4 nested)
BLFX_FIXED_CODEC(lin_disturbance_event)       // type 89 (§3.19)

}  // namespace blfx
