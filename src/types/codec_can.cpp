// The fixed-size CAN objects of the CAN_and_General document (§3.2.1, §3.3,
// §3.5, §3.6, §3.8 to §3.13, §3.20): decode and encode by the layout rows of
// layouts/can_general.inc through the shared fixed-size codec
// (codec_fixed.hpp; docs/format-notes.md §11, §12.1).
#include "codec_can_ext.hpp"
#include "codec_fixed.hpp"
#include "layouts/can_general.inc"

#include <blfx/objects/can.hpp>

#include <cstdint>
#include <tuple>

namespace blfx {

namespace detail {

// Type 129's bit timings are the CAN FD extended bit timing block, bound in
// codec_can_ext.hpp.
BLFX_FIXED_BINDING(can_message, can_message, s.channel, s.flags, s.dlc, s.id, s.data);
BLFX_FIXED_BINDING(can_error_frame, can_error_frame, s.channel, s.length);
BLFX_FIXED_BINDING(can_overload_frame, can_overload_frame, s.channel, s.dummy);
BLFX_FIXED_BINDING(can_driver_statistic, can_driver_statistic, s.channel, s.bus_load, s.standard_data_frames,
                   s.extended_data_frames, s.standard_remote_frames, s.extended_remote_frames, s.error_frames,
                   s.overload_frames);
BLFX_FIXED_BINDING(app_trigger, app_trigger, s.pre_trigger_time, s.post_trigger_time, s.channel, s.flags,
                   s.app_secific2);
BLFX_FIXED_BINDING(can_driver_error, can_driver_error, s.channel, s.tx_errors, s.rx_errors, s.error_code);
BLFX_FIXED_BINDING(can_driver_hw_sync, can_driver_hw_sync, s.channel, s.flags, s.dummy);
BLFX_FIXED_BINDING(can_error_frame_ext, can_error_frame_ext, s.channel, s.length, s.flags, s.ecc, s.position, s.dlc,
                   s.reserved1, s.frame_length_in_ns, s.id, s.flags_ext, s.reserved2, s.data);
BLFX_FIXED_BINDING(can_driver_error_ext, can_driver_error_ext, s.channel, s.tx_errors, s.rx_errors, s.error_code,
                   s.flags, s.state, s.reserved1, s.reserved2, s.reserved3);
BLFX_FIXED_BINDING(can_message2, can_message2, s.channel, s.flags, s.dlc, s.id, s.data, s.frame_length, s.bit_count,
                   s.reserved1, s.reserved2);
BLFX_FIXED_BINDING(can_settings_changed, can_settings_changed, s.channel, s.change_type, s.bit_timings);

// Each binding is checked here by name, and again inside decode_fixed,
// fixed_size and encode_fixed, so a binding used by a codec is checked even
// when it is missing from this list.
#define BLFX_ROWS_OK(S) static_assert(rows_ok<S>, "the layout rows of " #S " do not match its members")
BLFX_ROWS_OK(can_message);
BLFX_ROWS_OK(can_error_frame);
BLFX_ROWS_OK(can_overload_frame);
BLFX_ROWS_OK(can_driver_statistic);
BLFX_ROWS_OK(app_trigger);
BLFX_ROWS_OK(can_driver_error);
BLFX_ROWS_OK(can_driver_hw_sync);
BLFX_ROWS_OK(can_error_frame_ext);
BLFX_ROWS_OK(can_driver_error_ext);
BLFX_ROWS_OK(can_message2);
BLFX_ROWS_OK(can_settings_changed);
#undef BLFX_ROWS_OK

// exceeds_documented_max when a present DLC is above the maximum of 8 the
// document states for it (format-notes §12.1). Only the flag: the data array
// is held whole and the DLC is kept as found.
template <class S>
object_flags can_dlc_above_max(const S& s) noexcept {
  return s.dlc && *s.dlc > S::documented_max_dlc ? object_flags::exceeds_documented_max : object_flags::none;
}

// Types 1 and 86: the frame's DLC counts its valid data bytes, at most 8
// (CAN_and_General §3.2.1, §3.3).
template <>
struct fixed_hooks<can_message> {
  static object_flags decode_flags(const can_message& s) noexcept { return can_dlc_above_max(s); }
};

template <>
struct fixed_hooks<can_message2> {
  static object_flags decode_flags(const can_message2& s) noexcept { return can_dlc_above_max(s); }
};

}  // namespace detail

BLFX_FIXED_CODEC_HOT(can_message)           // type 1 (CAN_and_General §3.2.1)
BLFX_FIXED_CODEC(can_error_frame)       // type 2 (§3.5)
BLFX_FIXED_CODEC(can_overload_frame)    // type 3 (§3.8)
BLFX_FIXED_CODEC(can_driver_statistic)  // type 4 (§3.9)
BLFX_FIXED_CODEC(app_trigger)           // type 5 (§3.20; 8-byte trigger times, format-notes §12.1)
BLFX_FIXED_CODEC(can_driver_error)      // type 31 (§3.10)
BLFX_FIXED_CODEC(can_driver_hw_sync)    // type 44 (§3.12)
BLFX_FIXED_CODEC(can_error_frame_ext)   // type 73 (§3.6)
BLFX_FIXED_CODEC(can_driver_error_ext)  // type 74 (§3.11)
BLFX_FIXED_CODEC_HOT(can_message2)          // type 86 (§3.3)
BLFX_FIXED_CODEC(can_settings_changed)  // type 129 (§3.13)

}  // namespace blfx
