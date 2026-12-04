// The fixed-size objects of the MOST document (types 22 to 25, 34 to 39, 67,
// 68, 70, 82, 95; MOST §3.2 to §3.5, §3.8 to §3.15, §3.17, §3.24, §3.28):
// decode and encode by the layout rows of layouts/most.inc through the
// shared fixed-size codec (codec_fixed.hpp; docs/format-notes.md §11,
// §12.5). Types 22 to 25 carry the version-1 header, the others the
// version-2 header; the codec takes the header from the type table.
#include "codec_fixed.hpp"
#include "layouts/most.inc"

#include <blfx/objects/most.hpp>

#include <cstdint>
#include <optional>
#include <tuple>

namespace blfx {

namespace detail {

BLFX_FIXED_BINDING(most_spy, most_spy, s.channel, s.dir, s.reserved_35, s.source_adr, s.dest_adr, s.msg,
                   s.reserved_61, s.r_typ, s.r_typ_adr, s.state, s.reserved_66, s.ack_nack, s.crc);
BLFX_FIXED_BINDING(most_ctrl, most_ctrl, s.channel, s.dir, s.reserved_35, s.source_adr, s.dest_adr, s.msg,
                   s.reserved_61, s.r_typ, s.r_typ_adr, s.state, s.reserved_66, s.ack_nack);
BLFX_FIXED_BINDING(most_light_lock, most_light_lock, s.channel, s.state);
BLFX_FIXED_BINDING(most_statistic, most_statistic, s.channel, s.pkt_cnt, s.frm_cnt, s.light_cnt, s.buffer_level);
BLFX_FIXED_BINDING(most_hw_mode, most_hw_mode, s.channel, s.reserved_42, s.hw_mode, s.hw_mode_mask);
BLFX_FIXED_BINDING(most_reg, most_reg, s.channel, s.sub_type, s.reserved_43, s.handle, s.offset, s.chip,
                   s.reg_data_len, s.reg_data);
BLFX_FIXED_BINDING(most_gen_reg, most_gen_reg, s.channel, s.sub_type, s.reserved_43, s.handle, s.reg_id,
                   s.reserved_50, s.reserved_52, s.reg_value);
BLFX_FIXED_BINDING(most_net_state, most_net_state, s.channel, s.state_new, s.state_old, s.reserved_46);
BLFX_FIXED_BINDING(most_data_lost, most_data_lost, s.channel, s.reserved_42, s.info, s.lost_msgs_ctrl,
                   s.lost_msgs_async, s.last_good_time_stamp_ns, s.next_good_time_stamp_ns);
BLFX_FIXED_BINDING(most_trigger, most_trigger, s.channel, s.reserved_42, s.mode, s.hw, s.previous_trigger_value,
                   s.current_trigger_value);
BLFX_FIXED_BINDING(most_statistic_ex, most_statistic_ex, s.channel, s.reserved_42, s.coding_errors,
                   s.frame_counter);
BLFX_FIXED_BINDING(most_tx_light, most_tx_light, s.channel, s.state);
BLFX_FIXED_BINDING(most_stress, most_stress, s.channel, s.state, s.mode, s.reserved_46);
BLFX_FIXED_BINDING(most_system_event, most_system_event, s.channel, s.id, s.value, s.value_old);
BLFX_FIXED_BINDING(most_ecl, most_ecl, s.channel, s.mode, s.ecl_state, s.reserved_46);

// Each binding is checked here by name, and again inside decode_fixed,
// fixed_size and encode_fixed.
#define BLFX_ROWS_OK(S) static_assert(rows_ok<S>, "the layout rows of " #S " do not match its members")
BLFX_ROWS_OK(most_spy);
BLFX_ROWS_OK(most_ctrl);
BLFX_ROWS_OK(most_light_lock);
BLFX_ROWS_OK(most_statistic);
BLFX_ROWS_OK(most_hw_mode);
BLFX_ROWS_OK(most_reg);
BLFX_ROWS_OK(most_gen_reg);
BLFX_ROWS_OK(most_net_state);
BLFX_ROWS_OK(most_data_lost);
BLFX_ROWS_OK(most_trigger);
BLFX_ROWS_OK(most_statistic_ex);
BLFX_ROWS_OK(most_tx_light);
BLFX_ROWS_OK(most_stress);
BLFX_ROWS_OK(most_system_event);
BLFX_ROWS_OK(most_ecl);
#undef BLFX_ROWS_OK

// Type 35: "mRegDataLen ... Number of valid bytes in mRegData" beside the
// 16-byte "mRegData[16]" (MOST §3.9). A present length above 16 flags
// exceeds_documented_max (format-notes §12.5); the array is held whole and
// the length kept as found.
template <>
struct fixed_hooks<most_reg> {
  static object_flags decode_flags(const most_reg& s) noexcept {
    return s.reg_data_len && *s.reg_data_len > most_reg::documented_max_reg_data_len
               ? object_flags::exceeds_documented_max
               : object_flags::none;
  }
};

}  // namespace detail

BLFX_FIXED_CODEC(most_spy)           // type 22 (MOST §3.2)
BLFX_FIXED_CODEC(most_ctrl)          // type 23 (§3.3)
BLFX_FIXED_CODEC(most_light_lock)    // type 24 (§3.4)
BLFX_FIXED_CODEC(most_statistic)     // type 25 (§3.5)
BLFX_FIXED_CODEC(most_hw_mode)       // type 34 (§3.8)
BLFX_FIXED_CODEC(most_reg)           // type 35 (§3.9)
BLFX_FIXED_CODEC(most_gen_reg)       // type 36 (§3.10)
BLFX_FIXED_CODEC(most_net_state)     // type 37 (§3.11)
BLFX_FIXED_CODEC(most_data_lost)     // type 38 (§3.12)
BLFX_FIXED_CODEC(most_trigger)       // type 39 (§3.13)
BLFX_FIXED_CODEC(most_statistic_ex)  // type 67 (§3.14)
BLFX_FIXED_CODEC(most_tx_light)      // type 68 (§3.15)
BLFX_FIXED_CODEC(most_stress)        // type 70 (§3.17)
BLFX_FIXED_CODEC(most_system_event)  // type 82 (§3.24)
BLFX_FIXED_CODEC(most_ecl)           // type 95 (§3.28)

}  // namespace blfx
