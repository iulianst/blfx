// The LIN document's objects (LIN §3.2.1 to §3.20): decode and encode by the
// layout rows of layouts/lin.inc through the shared fixed-size codec
// (codec_fixed.hpp; docs/format-notes.md §11, §12.4). The common LIN event
// structures they nest are bound in codec_lin_helpers.hpp. The versioned
// objects (17, 57, 58, 60, 61) are bound to their newest layout; an older
// object is a byte prefix of it, and type 17's later members follow its
// object version.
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
BLFX_FIXED_BINDING(lin_sync_error2, lin_sync_error2, s.lin_synch_field_event, s.time_diff);
BLFX_FIXED_BINDING(lin_short_or_slow_response, lin_short_or_slow_response, s.lin_timestamp_event,
                   s.number_or_resp_bytes, s.resp_bytes, s.slow_response, s.interrupted_by_break, s.reserved);
BLFX_FIXED_BINDING(lin_short_or_slow_response2, lin_short_or_slow_response2, s.lin_timestamp_event,
                   s.number_or_resp_bytes, s.resp_bytes, s.slow_response, s.interrupted_by_break, s.reserved,
                   s.exact_header_baudrate, s.early_stopbit_offset);
BLFX_FIXED_BINDING(lin_scheduler_mode_change, lin_scheduler_mode_change, s.channel, s.old_mode, s.new_mode,
                   s.old_slot, s.new_slot, s.first_event_after_wake_up);
BLFX_FIXED_BINDING(lin_message2, lin_message2, s.lin_timestamp_event, s.data, s.crc, s.dir, s.simulated, s.is_etf,
                   s.etf_assoc_index, s.etf_assoc_etf_id, s.fsm_id, s.fsm_state, s.reserved, s.resp_baudrate,
                   s.exact_header_baudrate, s.early_stopbit_offset, s.early_stopbit_offset_response);
BLFX_FIXED_BINDING(lin_send_error2, lin_send_error2, s.lin_msg_descr_event, s.eoh, s.is_etf, s.fsm_id, s.fsm_state,
                   s.reserved, s.reserved2, s.exact_header_baudrate, s.early_stopbit_offset);
BLFX_FIXED_BINDING(lin_crc_error2, lin_crc_error2, s.lin_timestamp_event, s.data, s.crc, s.dir, s.fsm_id,
                   s.fsm_state, s.simulated, s.reserved, s.resp_baudrate, s.reserved2, s.exact_header_baudrate,
                   s.early_stopbit_offset, s.early_stopbit_offset_response);
BLFX_FIXED_BINDING(lin_receive_error2, lin_receive_error2, s.lin_timestamp_event, s.data, s.fsm_id, s.fsm_state,
                   s.state_reason, s.offending_byte, s.short_error, s.timeout_during_dlc_detection, s.is_etf,
                   s.has_databytes, s.resp_baudrate, s.reserved, s.exact_header_baudrate, s.early_stopbit_offset,
                   s.early_stopbit_offset_response);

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
BLFX_ROWS_OK(lin_sync_error2);
BLFX_ROWS_OK(lin_short_or_slow_response);
BLFX_ROWS_OK(lin_short_or_slow_response2);
BLFX_ROWS_OK(lin_scheduler_mode_change);
BLFX_ROWS_OK(lin_message2);
BLFX_ROWS_OK(lin_send_error2);
BLFX_ROWS_OK(lin_crc_error2);
BLFX_ROWS_OK(lin_receive_error2);
#undef BLFX_ROWS_OK

// exceeds_documented_max when a present frame length is above the data
// array's 8 bytes (format-notes §12.4). Only the flag: the array is held
// whole and the length is kept as found.
template <class S>
object_flags dlc_above_array(const S& s) noexcept {
  return s.dlc && *s.dlc > S::documented_max_dlc ? object_flags::exceeds_documented_max : object_flags::none;
}

// The same for the frame length of the message descriptor inside a present
// databyte timestamp event (types 57, 60, 61): the descriptor's frame
// length member beside the object's 8-byte data array. The event is one member,
// present only when the object holds all of it, so an object cut inside it
// is not judged.
template <class S>
object_flags descriptor_dlc_above_array(const S& s) noexcept {
  return s.lin_timestamp_event && s.lin_timestamp_event->lin_msg_descr_event.dlc > S::documented_max_dlc
             ? object_flags::exceeds_documented_max
             : object_flags::none;
}

// exceeds_documented_max when a present response byte count is above the
// 9-byte response array (types 88, 105; format-notes §12.4). The array is
// held whole and the count kept as found.
template <class S>
object_flags resp_bytes_above_array(const S& s) noexcept {
  return s.number_or_resp_bytes && *s.number_or_resp_bytes > S::documented_max_resp_bytes
             ? object_flags::exceeds_documented_max
             : object_flags::none;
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

// Types 57, 60 and 61 (LIN §3.3, §3.4, §3.5).
template <>
struct fixed_hooks<lin_message2> {
  static object_flags decode_flags(const lin_message2& s) noexcept { return descriptor_dlc_above_array(s); }
};

template <>
struct fixed_hooks<lin_crc_error2> {
  static object_flags decode_flags(const lin_crc_error2& s) noexcept { return descriptor_dlc_above_array(s); }
};

template <>
struct fixed_hooks<lin_receive_error2> {
  static object_flags decode_flags(const lin_receive_error2& s) noexcept { return descriptor_dlc_above_array(s); }
};

// Types 88 and 105 (LIN §3.18, §3.20).
template <>
struct fixed_hooks<lin_short_or_slow_response> {
  static object_flags decode_flags(const lin_short_or_slow_response& s) noexcept {
    return resp_bytes_above_array(s);
  }
};

template <>
struct fixed_hooks<lin_short_or_slow_response2> {
  static object_flags decode_flags(const lin_short_or_slow_response2& s) noexcept {
    return resp_bytes_above_array(s);
  }
};

// Type 17 (LIN §3.14): its three versions are all 40 bytes, so the object
// version decides which members it has (version 2 is object version 1 and
// adds the slots, version 3 is object version 2 and adds the first-event
// flag; format-notes §12.4). The members a lower object version lacks are
// emptied before the trailing bytes are taken; they are the last members,
// so their bytes become trailing and come back as found.
template <>
struct fixed_hooks<lin_scheduler_mode_change> {
  static object_flags decode_flags(const lin_scheduler_mode_change&) noexcept { return object_flags::none; }
  static void members_by_version(lin_scheduler_mode_change& s) noexcept {
    const std::uint16_t v = s.header.object_version;
    if (v < lin_scheduler_mode_change::slots_object_version) {
      s.old_slot.reset();
      s.new_slot.reset();
    }
    if (v < lin_scheduler_mode_change::first_event_object_version) {
      s.first_event_after_wake_up.reset();
    }
  }
};

}  // namespace detail

BLFX_FIXED_CODEC_HOT(lin_message)                  // type 11 (LIN §3.2.1)
BLFX_FIXED_CODEC(lin_crc_error)                // type 12 (§3.2.2)
BLFX_FIXED_CODEC(lin_receive_error)            // type 14 (§3.2.3)
BLFX_FIXED_CODEC(lin_send_error)               // type 15 (§3.2.4)
BLFX_FIXED_CODEC(lin_sync_error)               // type 18 (§3.2.5)
BLFX_FIXED_CODEC(lin_wakeup_event)             // type 21 (§3.2.6)
BLFX_FIXED_CODEC(lin_spike_event)              // type 43 (§3.2.7; 34..35 an alignment gap)
BLFX_FIXED_CODEC(lin_long_dom_signal_event)    // type 64 (§3.2.8, with §3.1.4 nested)
BLFX_FIXED_CODEC(lin_statistic_event)          // type 54 (§3.2.9; 34..39 an alignment gap)
BLFX_FIXED_CODEC(lin_wakeup_event2)            // type 62 (§3.8, with §3.1.4 nested)
BLFX_FIXED_CODEC(lin_spike_event2)             // type 63 (§3.9, with §3.1.4 nested)
BLFX_FIXED_CODEC(lin_long_dom_signal_event2)   // type 75 (§3.10, with §3.1.4 nested)
BLFX_FIXED_CODEC(lin_dlc_info)                 // type 13 (§3.11)
BLFX_FIXED_CODEC(lin_checksum_info)            // type 42 (§3.12)
BLFX_FIXED_CODEC(lin_slave_timeout)            // type 16 (§3.13)
BLFX_FIXED_CODEC(lin_baudrate_event)           // type 19 (§3.15)
BLFX_FIXED_CODEC(lin_sleep_mode_event)         // type 20 (§3.16)
BLFX_FIXED_CODEC(lin_unexpected_wakeup)        // type 87 (§3.17, with §3.1.4 nested)
BLFX_FIXED_CODEC(lin_disturbance_event)        // type 89 (§3.19)
BLFX_FIXED_CODEC(lin_sync_error2)              // type 59 (§3.7, with §3.1.5 nested)
BLFX_FIXED_CODEC(lin_short_or_slow_response)   // type 88 (§3.18, with §3.1.7 nested)
BLFX_FIXED_CODEC(lin_short_or_slow_response2)  // type 105 (§3.20, with §3.1.7 nested)
BLFX_FIXED_CODEC(lin_scheduler_mode_change)    // type 17 (§3.14; members by object version)
BLFX_FIXED_CODEC_HOT(lin_message2)                 // type 57 (§3.3, with §3.1.7 nested; versions 1 to 3)
BLFX_FIXED_CODEC(lin_send_error2)              // type 58 (§3.6, with §3.1.6 nested; versions 1, 2)
BLFX_FIXED_CODEC(lin_crc_error2)               // type 60 (§3.4, with §3.1.7 nested; versions 1 to 3)
BLFX_FIXED_CODEC(lin_receive_error2)           // type 61 (§3.5, with §3.1.7 nested; versions 1 to 3)

}  // namespace blfx
