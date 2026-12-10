/// @file
/// The object type numbers of BLF files (+12 of every object).
///
/// Each enumerator is the snake_case of the object's name in Vector's
/// published BLF documents, without the "VBL" prefix (VBLCANMessage2 is
/// can_message2); a leading digit is spelled out in words, so
/// VBL10BaseT1SStatus is ten_base_t1s_status. Types 6 to 9 are the four
/// kinds of one environment variable object, and 121 and 123 share the
/// objects of 120 and 122. Types 10 (the log container) and 115 (the
/// reference library's tail index objects) have no object in the documents.
/// The numbers are file facts: how each was
/// established, and with what evidence, is in docs/format-notes.md §10.
///
/// A file may hold any other number too: such an object is read and written
/// back unchanged as an opaque object, so an object_type is converted from a
/// raw number with static_cast and need not name an enumerator.
#ifndef BLFX_OBJECT_TYPE_HPP
#define BLFX_OBJECT_TYPE_HPP

#include <blfx/export.hpp>

#include <cstdint>
#include <string_view>

namespace blfx {

/// The object type number of an object (see blfx/object_type.hpp).
enum class object_type : std::uint32_t {
  can_message = 1,
  can_error_frame = 2,
  can_overload_frame = 3,
  can_driver_statistic = 4,
  app_trigger = 5,
  env_integer = 6,
  env_double = 7,
  env_string = 8,
  env_data = 9,
  log_container = 10,
  lin_message = 11,
  lin_crc_error = 12,
  lin_dlc_info = 13,
  lin_receive_error = 14,
  lin_send_error = 15,
  lin_slave_timeout = 16,
  lin_scheduler_mode_change = 17,
  lin_sync_error = 18,
  lin_baudrate_event = 19,
  lin_sleep_mode_event = 20,
  lin_wakeup_event = 21,
  most_spy = 22,
  most_ctrl = 23,
  most_light_lock = 24,
  most_statistic = 25,
  flexray_data = 29,
  flexray_sync = 30,
  can_driver_error = 31,
  most_pkt = 32,
  most_pkt2 = 33,
  most_hw_mode = 34,
  most_reg = 35,
  most_gen_reg = 36,
  most_net_state = 37,
  most_data_lost = 38,
  most_trigger = 39,
  flexray_v6_start_cycle_event = 40,
  flexray_v6_message = 41,
  lin_checksum_info = 42,
  lin_spike_event = 43,
  can_driver_hw_sync = 44,
  flexray_status_event = 45,
  gps_event = 46,
  flexray_vfr_error = 47,
  flexray_vfr_status = 48,
  flexray_vfr_start_cycle = 49,
  flexray_vfr_receive_msg = 50,
  lin_statistic_event = 54,
  lin_message2 = 57,
  lin_send_error2 = 58,
  lin_sync_error2 = 59,
  lin_crc_error2 = 60,
  lin_receive_error2 = 61,
  lin_wakeup_event2 = 62,
  lin_spike_event2 = 63,
  lin_long_dom_signal_event = 64,
  app_text = 65,
  flexray_vfr_receive_msg_ex = 66,
  most_statistic_ex = 67,
  most_tx_light = 68,
  most_alloc_tab = 69,
  most_stress = 70,
  ethernet_frame = 71,
  system_variable = 72,
  can_error_frame_ext = 73,
  can_driver_error_ext = 74,
  lin_long_dom_signal_event2 = 75,
  most150_message = 76,
  most150_pkt = 77,
  most_ethernet_pkt = 78,
  most150_message_fragment = 79,
  most150_pkt_fragment = 80,
  most_ethernet_pkt_fragment = 81,
  most_system_event = 82,
  most150_alloc_tab = 83,
  most50_message = 84,
  most50_pkt = 85,
  can_message2 = 86,
  lin_unexpected_wakeup = 87,
  lin_short_or_slow_response = 88,
  lin_disturbance_event = 89,
  event_comment = 92,
  wlan_frame = 93,
  wlan_statistic = 94,
  most_ecl = 95,
  global_marker = 96,
  afdx_frame = 97,
  afdx_statistic = 98,
  can_fd_message = 100,
  can_fd_message64 = 101,
  ethernet_rx_error = 102,
  ethernet_status = 103,
  can_fd_error_frame64 = 104,
  lin_short_or_slow_response2 = 105,
  afdx_status = 106,
  afdx_bus_statistic = 107,
  video_sync = 108,
  afdx_error_event = 109,
  a429_error_event = 110,
  a429_status = 111,
  a429_bus_statistic = 112,
  a429_message = 113,
  ethernet_statistic = 114,
  tail_index = 115,
  test_structure = 118,
  diag_request_interpretation = 119,
  ethernet_frame_ex = 120,
  ethernet_frame_forwarded = 121,
  ethernet_error_ex = 122,
  ethernet_error_forwarded = 123,
  data_lost_begin = 125,
  data_lost_end = 126,
  water_mark_event = 127,
  trigger_condition = 128,
  can_settings_changed = 129,
  ethernet_phy_state = 133,
  macsec_status = 134,
  ten_base_t1s_status = 136,
  ten_base_t1s_statistic = 137,
  tunnel_protocol_decoder_event = 138,
  can_xl_channel_frame = 139,
  can_xl_channel_error_frame = 140,
  ten_base_t1s_cycle_statistic = 141
};

/// The name of the type's object in the published documents
/// ("VBLCANMessage2"; "VBLEnvironmentVariable" for 6 to 9), or "" for a number
/// with no object there: 10, 115, and every number not listed above.
BLFX_API std::string_view name(object_type type) noexcept;

}  // namespace blfx

#endif
