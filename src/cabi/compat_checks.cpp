// Compile-time checks of the binlog-compatible C header against blfx's own
// tables (internal): the object type constants against blfx::object_type,
// the object header structures against the header sizes the object stream
// frames with and the codecs' header rows, and the system time structure
// against blfx::system_time. The tests check the header against hand-written
// values independently of these tables (docs/format-notes.md §17).
#include <blfx/binlog_compat.h>

#include "../format/object_stream.hpp"
#include "../types/layouts/can_general.inc"
#include "../types/layouts/most.inc"

#include <blfx/object_type.hpp>
#include <blfx/system_time.hpp>

#include <cstddef>
#include <cstdint>

namespace blfx::detail {
namespace {

constexpr std::uint64_t number(object_type t) noexcept {
  return static_cast<std::uint64_t>(t);
}

// The object headers: the base header the stream frames by, the version-1
// header of a CAN message, the version-2 header of a MOST object and the
// version-3 header of a trigger condition (type 128).
static_assert(sizeof(VBLObjectHeaderBase) == object_base_header_size);
static_assert(sizeof(VBLObjectHeader) == layouts::can_message[0].size);
static_assert(sizeof(VBLVarObjectHeader) == layouts::trigger_condition[0].size);
static_assert(offsetof(VBLVarObjectHeader, mObjectTimeStamp) + sizeof(std::uint64_t) ==
              layouts::trigger_condition[1].disk_offset);
static_assert(sizeof(VBLObjectHeader2) == layouts::most_hw_mode[0].size);
static_assert(sizeof(VBLObjectHeader2) == max_common_header);
static_assert(offsetof(VBLObjectHeader, mObjectTimeStamp) + sizeof(std::uint64_t) ==
              layouts::can_message[1].disk_offset);
static_assert(offsetof(VBLObjectHeader2, mOriginalTimeStamp) + sizeof(std::uint64_t) ==
              layouts::most_hw_mode[1].disk_offset);

static_assert(std::uint64_t{BL_OBJ_SIGNATURE} == 0x4A424F4Cu);  // "LOBJ"

static_assert(sizeof(SYSTEMTIME) == sizeof(system_time));
static_assert(alignof(SYSTEMTIME) == alignof(system_time));
static_assert(offsetof(VBLFileStatisticsEx, mLastObjectTime) - offsetof(VBLFileStatisticsEx, mMeasurementStartTime) ==
              sizeof(system_time));

// Every object type blfx names has the constant of the same number; type
// 124's two names and the numbers blfx does not name are checked by the
// tests only.
static_assert(std::uint64_t{BL_OBJ_TYPE_CAN_MESSAGE} == number(object_type::can_message));
static_assert(std::uint64_t{BL_OBJ_TYPE_CAN_ERROR} == number(object_type::can_error_frame));
static_assert(std::uint64_t{BL_OBJ_TYPE_CAN_OVERLOAD} == number(object_type::can_overload_frame));
static_assert(std::uint64_t{BL_OBJ_TYPE_CAN_STATISTIC} == number(object_type::can_driver_statistic));
static_assert(std::uint64_t{BL_OBJ_TYPE_APP_TRIGGER} == number(object_type::app_trigger));
static_assert(std::uint64_t{BL_OBJ_TYPE_ENV_INTEGER} == number(object_type::env_integer));
static_assert(std::uint64_t{BL_OBJ_TYPE_ENV_DOUBLE} == number(object_type::env_double));
static_assert(std::uint64_t{BL_OBJ_TYPE_ENV_STRING} == number(object_type::env_string));
static_assert(std::uint64_t{BL_OBJ_TYPE_ENV_DATA} == number(object_type::env_data));
static_assert(std::uint64_t{BL_OBJ_TYPE_LOG_CONTAINER} == number(object_type::log_container));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_MESSAGE} == number(object_type::lin_message));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_CRC_ERROR} == number(object_type::lin_crc_error));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_DLC_INFO} == number(object_type::lin_dlc_info));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_RCV_ERROR} == number(object_type::lin_receive_error));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_SND_ERROR} == number(object_type::lin_send_error));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_SLV_TIMEOUT} == number(object_type::lin_slave_timeout));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_SCHED_MODCH} == number(object_type::lin_scheduler_mode_change));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_SYN_ERROR} == number(object_type::lin_sync_error));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_BAUDRATE} == number(object_type::lin_baudrate_event));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_SLEEP} == number(object_type::lin_sleep_mode_event));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_WAKEUP} == number(object_type::lin_wakeup_event));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_SPY} == number(object_type::most_spy));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_CTRL} == number(object_type::most_ctrl));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_LIGHTLOCK} == number(object_type::most_light_lock));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_STATISTIC} == number(object_type::most_statistic));
static_assert(std::uint64_t{BL_OBJ_TYPE_FLEXRAY_DATA} == number(object_type::flexray_data));
static_assert(std::uint64_t{BL_OBJ_TYPE_FLEXRAY_SYNC} == number(object_type::flexray_sync));
static_assert(std::uint64_t{BL_OBJ_TYPE_CAN_DRIVER_ERROR} == number(object_type::can_driver_error));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_PKT} == number(object_type::most_pkt));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_PKT2} == number(object_type::most_pkt2));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_HWMODE} == number(object_type::most_hw_mode));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_REG} == number(object_type::most_reg));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_GENREG} == number(object_type::most_gen_reg));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_NETSTATE} == number(object_type::most_net_state));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_DATALOST} == number(object_type::most_data_lost));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_TRIGGER} == number(object_type::most_trigger));
static_assert(std::uint64_t{BL_OBJ_TYPE_FLEXRAY_CYCLE} == number(object_type::flexray_v6_start_cycle_event));
static_assert(std::uint64_t{BL_OBJ_TYPE_FLEXRAY_MESSAGE} == number(object_type::flexray_v6_message));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_CHECKSUM_INFO} == number(object_type::lin_checksum_info));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_SPIKE_EVENT} == number(object_type::lin_spike_event));
static_assert(std::uint64_t{BL_OBJ_TYPE_CAN_DRIVER_SYNC} == number(object_type::can_driver_hw_sync));
static_assert(std::uint64_t{BL_OBJ_TYPE_FLEXRAY_STATUS} == number(object_type::flexray_status_event));
static_assert(std::uint64_t{BL_OBJ_TYPE_GPS_EVENT} == number(object_type::gps_event));
static_assert(std::uint64_t{BL_OBJ_TYPE_FR_ERROR} == number(object_type::flexray_vfr_error));
static_assert(std::uint64_t{BL_OBJ_TYPE_FR_STATUS} == number(object_type::flexray_vfr_status));
static_assert(std::uint64_t{BL_OBJ_TYPE_FR_STARTCYCLE} == number(object_type::flexray_vfr_start_cycle));
static_assert(std::uint64_t{BL_OBJ_TYPE_FR_RCVMESSAGE} == number(object_type::flexray_vfr_receive_msg));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_STATISTIC} == number(object_type::lin_statistic_event));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_MESSAGE2} == number(object_type::lin_message2));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_SND_ERROR2} == number(object_type::lin_send_error2));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_SYN_ERROR2} == number(object_type::lin_sync_error2));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_CRC_ERROR2} == number(object_type::lin_crc_error2));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_RCV_ERROR2} == number(object_type::lin_receive_error2));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_WAKEUP2} == number(object_type::lin_wakeup_event2));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_SPIKE_EVENT2} == number(object_type::lin_spike_event2));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_LONG_DOM_SIG} == number(object_type::lin_long_dom_signal_event));
static_assert(std::uint64_t{BL_OBJ_TYPE_APP_TEXT} == number(object_type::app_text));
static_assert(std::uint64_t{BL_OBJ_TYPE_FR_RCVMESSAGE_EX} == number(object_type::flexray_vfr_receive_msg_ex));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_STATISTICEX} == number(object_type::most_statistic_ex));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_TXLIGHT} == number(object_type::most_tx_light));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_ALLOCTAB} == number(object_type::most_alloc_tab));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_STRESS} == number(object_type::most_stress));
static_assert(std::uint64_t{BL_OBJ_TYPE_ETHERNET_FRAME} == number(object_type::ethernet_frame));
static_assert(std::uint64_t{BL_OBJ_TYPE_SYS_VARIABLE} == number(object_type::system_variable));
static_assert(std::uint64_t{BL_OBJ_TYPE_CAN_ERROR_EXT} == number(object_type::can_error_frame_ext));
static_assert(std::uint64_t{BL_OBJ_TYPE_CAN_DRIVER_ERROR_EXT} == number(object_type::can_driver_error_ext));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_LONG_DOM_SIG2} == number(object_type::lin_long_dom_signal_event2));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_150_MESSAGE} == number(object_type::most150_message));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_150_PKT} == number(object_type::most150_pkt));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_ETHERNET_PKT} == number(object_type::most_ethernet_pkt));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_150_MESSAGE_FRAGMENT} == number(object_type::most150_message_fragment));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_150_PKT_FRAGMENT} == number(object_type::most150_pkt_fragment));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_ETHERNET_PKT_FRAGMENT} == number(object_type::most_ethernet_pkt_fragment));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_SYSTEM_EVENT} == number(object_type::most_system_event));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_150_ALLOCTAB} == number(object_type::most150_alloc_tab));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_50_MESSAGE} == number(object_type::most50_message));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_50_PKT} == number(object_type::most50_pkt));
static_assert(std::uint64_t{BL_OBJ_TYPE_CAN_MESSAGE2} == number(object_type::can_message2));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_UNEXPECTED_WAKEUP} == number(object_type::lin_unexpected_wakeup));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_SHORT_OR_SLOW_RESPONSE} == number(object_type::lin_short_or_slow_response));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_DISTURBANCE_EVENT} == number(object_type::lin_disturbance_event));
static_assert(std::uint64_t{BL_OBJ_TYPE_EVENT_COMMENT} == number(object_type::event_comment));
static_assert(std::uint64_t{BL_OBJ_TYPE_WLAN_FRAME} == number(object_type::wlan_frame));
static_assert(std::uint64_t{BL_OBJ_TYPE_WLAN_STATISTIC} == number(object_type::wlan_statistic));
static_assert(std::uint64_t{BL_OBJ_TYPE_MOST_ECL} == number(object_type::most_ecl));
static_assert(std::uint64_t{BL_OBJ_TYPE_GLOBAL_MARKER} == number(object_type::global_marker));
static_assert(std::uint64_t{BL_OBJ_TYPE_AFDX_FRAME} == number(object_type::afdx_frame));
static_assert(std::uint64_t{BL_OBJ_TYPE_AFDX_STATISTIC} == number(object_type::afdx_statistic));
static_assert(std::uint64_t{BL_OBJ_TYPE_CAN_FD_MESSAGE} == number(object_type::can_fd_message));
static_assert(std::uint64_t{BL_OBJ_TYPE_CAN_FD_MESSAGE_64} == number(object_type::can_fd_message64));
static_assert(std::uint64_t{BL_OBJ_TYPE_ETHERNET_RX_ERROR} == number(object_type::ethernet_rx_error));
static_assert(std::uint64_t{BL_OBJ_TYPE_ETHERNET_STATUS} == number(object_type::ethernet_status));
static_assert(std::uint64_t{BL_OBJ_TYPE_CAN_FD_ERROR_64} == number(object_type::can_fd_error_frame64));
static_assert(std::uint64_t{BL_OBJ_TYPE_LIN_SHORT_OR_SLOW_RESPONSE2} == number(object_type::lin_short_or_slow_response2));
static_assert(std::uint64_t{BL_OBJ_TYPE_AFDX_STATUS} == number(object_type::afdx_status));
static_assert(std::uint64_t{BL_OBJ_TYPE_AFDX_BUS_STATISTIC} == number(object_type::afdx_bus_statistic));
static_assert(std::uint64_t{BL_OBJ_TYPE_AFDX_ERROR_EVENT} == number(object_type::afdx_error_event));
static_assert(std::uint64_t{BL_OBJ_TYPE_A429_ERROR} == number(object_type::a429_error_event));
static_assert(std::uint64_t{BL_OBJ_TYPE_A429_STATUS} == number(object_type::a429_status));
static_assert(std::uint64_t{BL_OBJ_TYPE_A429_BUS_STATISTIC} == number(object_type::a429_bus_statistic));
static_assert(std::uint64_t{BL_OBJ_TYPE_A429_MESSAGE} == number(object_type::a429_message));
static_assert(std::uint64_t{BL_OBJ_TYPE_ETHERNET_STATISTIC} == number(object_type::ethernet_statistic));
static_assert(std::uint64_t{BL_OBJ_TYPE_reserved_5} == number(object_type::tail_index));
static_assert(std::uint64_t{BL_OBJ_TYPE_TEST_STRUCTURE} == number(object_type::test_structure));
static_assert(std::uint64_t{BL_OBJ_TYPE_DIAG_REQUEST_INTERPRETATION} == number(object_type::diag_request_interpretation));
static_assert(std::uint64_t{BL_OBJ_TYPE_ETHERNET_FRAME_EX} == number(object_type::ethernet_frame_ex));
static_assert(std::uint64_t{BL_OBJ_TYPE_ETHERNET_FRAME_FORWARDED} == number(object_type::ethernet_frame_forwarded));
static_assert(std::uint64_t{BL_OBJ_TYPE_ETHERNET_ERROR_EX} == number(object_type::ethernet_error_ex));
static_assert(std::uint64_t{BL_OBJ_TYPE_ETHERNET_ERROR_FORWARDED} == number(object_type::ethernet_error_forwarded));
static_assert(std::uint64_t{BL_OBJ_TYPE_DATA_LOST_BEGIN} == number(object_type::data_lost_begin));
static_assert(std::uint64_t{BL_OBJ_TYPE_DATA_LOST_END} == number(object_type::data_lost_end));
static_assert(std::uint64_t{BL_OBJ_TYPE_WATER_MARK_EVENT} == number(object_type::water_mark_event));
static_assert(std::uint64_t{BL_OBJ_TYPE_TRIGGER_CONDITION} == number(object_type::trigger_condition));
static_assert(std::uint64_t{BL_OBJ_TYPE_CAN_SETTING_CHANGED} == number(object_type::can_settings_changed));
static_assert(std::uint64_t{BL_OBJ_TYPE_ETHERNET_PHY_STATE} == number(object_type::ethernet_phy_state));

}  // namespace
}  // namespace blfx::detail
