// Compile-time checks of the binlog-compatible C header against blfx's own
// tables (internal): the object type constants against blfx::object_type,
// the object header structures against the header sizes the object stream
// frames with and the codecs' header rows, and the system time structure
// against blfx::system_time, and the CAN and general, Ethernet, FlexRay, LIN,
// MOST and TPDiag object structures against the layout rows of their codecs.
// The tests check the header against hand-written values independently of
// these tables (docs/format-notes.md §17).
#include <blfx/binlog_compat.h>

#include "../format/object_stream.hpp"
#include "../types/layouts/can_general.inc"
#include "../types/layouts/ethernet.inc"
#include "../types/layouts/flexray.inc"
#include "../types/layouts/lin.inc"
#include "../types/layouts/most.inc"
#include "../types/layouts/tpdiag.inc"

#include <blfx/object_type.hpp>
#include <blfx/system_time.hpp>

#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace blfx::detail {
namespace {

constexpr std::uint64_t number(object_type t) noexcept {
  return static_cast<std::uint64_t>(t);
}

// The object headers: the base header the stream frames by, the version-1
// header of a CAN message, the version-2 header of a MOST object and the
// version-3 header of a trigger condition (type 128; types 139 and 140
// share it).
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
static_assert(std::uint64_t{BL_OBJ_TYPE_reserved_4} == number(object_type::tail_index));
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
static_assert(std::uint64_t{BL_OBJ_TYPE_VIDEOSYNC} == number(object_type::video_sync));
static_assert(std::uint64_t{BL_OBJ_TYPE_MACSEC_STATUS} == number(object_type::macsec_status));
static_assert(std::uint64_t{BL_OBJ_TYPE_10BASET1S_STATUS} == number(object_type::ten_base_t1s_status));
static_assert(std::uint64_t{BL_OBJ_TYPE_10BASET1S_STATISTIC} == number(object_type::ten_base_t1s_statistic));
static_assert(std::uint64_t{BL_OBJ_TYPE_TUNNEL_PROTOCOL_DECODER_EVENT} ==
              number(object_type::tunnel_protocol_decoder_event));
static_assert(std::uint64_t{BL_OBJ_TYPE_10BASET1S_CYCLESTATISTIC} ==
              number(object_type::ten_base_t1s_cycle_statistic));
static_assert(std::uint64_t{BL_OBJ_TYPE_CAN_XL_CHANNEL_FRAME} == number(object_type::can_xl_channel_frame));
static_assert(std::uint64_t{BL_OBJ_TYPE_CAN_XL_CHANNEL_ERRORFRAME} ==
              number(object_type::can_xl_channel_error_frame));


// ---------------------------------------------------------------------------
// The CAN and general object structures against the layout rows of their
// codecs (src/types/layouts/can_general.inc): as many listed members as rows
// (the field lists below; a member the lists leave out, such as one added in
// tail padding, is caught by the layout tests' member counts), and each member, by its position, at the row's offset for the target (its
// 64-bit offset, or its 32-bit one on 32-bit Windows, docs/format-notes.md §20) with the row's
// width (a pointer row is the 4-byte slot of the disk form; the member is a
// pointer), and a pointer exactly where the row is a pointer row. The rows
// name the members as the documents do; the header uses the interface's
// spellings, so the comparison goes by position. Type 100 has no rows (no
// document describes it): only the tests check it.

struct field {
  std::size_t offset;
  std::size_t size;
  bool is_pointer;
};

#define BLFX_FIELD(type, member)                                  \
  field {                                                         \
    offsetof(type, member), sizeof(std::declval<type&>().member), \
        std::is_pointer_v<decltype(std::declval<type&>().member)> \
  }

// The rows' offsets for this target: the 64-bit structure's, or the 32-bit
// one's on 32-bit Windows.
constexpr bool pointers_64 = sizeof(void*) == 8;
static_assert(pointers_64 || sizeof(void*) == 4);
constexpr std::size_t target_offset(const member_row& r) { return pointers_64 ? r.mem64_offset : r.mem32_offset; }
constexpr std::size_t target_pointer_offset(const variable_part_row& p) {
  return pointers_64 ? p.pointer_mem64_offset : p.pointer_mem32_offset;
}

template <std::size_t N, std::size_t M>
constexpr bool rows_match(const member_row (&rows)[N], const field (&fields)[M]) {
  if (N != M) {
    return false;
  }
  for (std::size_t i = 0; i < N; ++i) {
    if (target_offset(rows[i]) != fields[i].offset) {
      return false;
    }
    const bool pointer_row = rows[i].kind == member_kind::pointer;
    const std::size_t width = pointer_row ? sizeof(void*) : rows[i].size;
    if (pointer_row && rows[i].size != 4) {
      return false;
    }
    if (fields[i].is_pointer != pointer_row) {
      return false;
    }
    if (width != fields[i].size) {
      return false;
    }
  }
  return true;
}

// The pointer member that carries each variable part, in the parts' order.
template <std::size_t N, std::size_t M>
constexpr bool parts_match(const variable_part_row (&parts)[N], const std::size_t (&pointers)[M]) {
  if (N != M) {
    return false;
  }
  for (std::size_t i = 0; i < N; ++i) {
    if (target_pointer_offset(parts[i]) != pointers[i]) {
      return false;
    }
  }
  return true;
}

constexpr field can_fd_ext_frame_data_fields[] = {
    BLFX_FIELD(VBLCANFDExtFrameData, mBTRExtArb),
    BLFX_FIELD(VBLCANFDExtFrameData, mBTRExtData),
};
static_assert(rows_match(layouts::can_fd_ext_frame_data, can_fd_ext_frame_data_fields));
static_assert(sizeof(VBLCANFDExtFrameData) == 8);

constexpr field can_message_fields[] = {
    BLFX_FIELD(VBLCANMessage, mHeader), BLFX_FIELD(VBLCANMessage, mChannel),
    BLFX_FIELD(VBLCANMessage, mFlags),  BLFX_FIELD(VBLCANMessage, mDLC),
    BLFX_FIELD(VBLCANMessage, mID),     BLFX_FIELD(VBLCANMessage, mData),
};
static_assert(rows_match(layouts::can_message, can_message_fields));

constexpr field can_error_frame_fields[] = {
    BLFX_FIELD(VBLCANErrorFrame, mHeader),
    BLFX_FIELD(VBLCANErrorFrame, mChannel),
    BLFX_FIELD(VBLCANErrorFrame, mLength),
};
static_assert(rows_match(layouts::can_error_frame, can_error_frame_fields));

constexpr field can_overload_frame_fields[] = {
    BLFX_FIELD(VBLCANOverloadFrame, mHeader),
    BLFX_FIELD(VBLCANOverloadFrame, mChannel),
    BLFX_FIELD(VBLCANOverloadFrame, mDummy),
};
static_assert(rows_match(layouts::can_overload_frame, can_overload_frame_fields));

constexpr field can_driver_statistic_fields[] = {
    BLFX_FIELD(VBLCANDriverStatistic, mHeader),
    BLFX_FIELD(VBLCANDriverStatistic, mChannel),
    BLFX_FIELD(VBLCANDriverStatistic, mBusLoad),
    BLFX_FIELD(VBLCANDriverStatistic, mStandardDataFrames),
    BLFX_FIELD(VBLCANDriverStatistic, mExtendedDataFrames),
    BLFX_FIELD(VBLCANDriverStatistic, mStandardRemoteFrames),
    BLFX_FIELD(VBLCANDriverStatistic, mExtendedRemoteFrames),
    BLFX_FIELD(VBLCANDriverStatistic, mErrorFrames),
    BLFX_FIELD(VBLCANDriverStatistic, mOverloadFrames),
};
static_assert(rows_match(layouts::can_driver_statistic, can_driver_statistic_fields));

constexpr field app_trigger_fields[] = {
    BLFX_FIELD(VBLAppTrigger, mHeader),  BLFX_FIELD(VBLAppTrigger, mPreTriggerTime),
    BLFX_FIELD(VBLAppTrigger, mPostTriggerTime), BLFX_FIELD(VBLAppTrigger, mChannel),
    BLFX_FIELD(VBLAppTrigger, mFlags),   BLFX_FIELD(VBLAppTrigger, mAppSecific2),
};
static_assert(rows_match(layouts::app_trigger, app_trigger_fields));

constexpr field can_driver_error_fields[] = {
    BLFX_FIELD(VBLCANDriverError, mHeader),   BLFX_FIELD(VBLCANDriverError, mChannel),
    BLFX_FIELD(VBLCANDriverError, mTXErrors), BLFX_FIELD(VBLCANDriverError, mRXErrors),
    BLFX_FIELD(VBLCANDriverError, mErrorCode),
};
static_assert(rows_match(layouts::can_driver_error, can_driver_error_fields));

constexpr field can_driver_hw_sync_fields[] = {
    BLFX_FIELD(VBLCANDriverHwSync, mHeader), BLFX_FIELD(VBLCANDriverHwSync, mChannel),
    BLFX_FIELD(VBLCANDriverHwSync, mFlags),  BLFX_FIELD(VBLCANDriverHwSync, mDummy),
};
static_assert(rows_match(layouts::can_driver_hw_sync, can_driver_hw_sync_fields));

constexpr field can_error_frame_ext_fields[] = {
    BLFX_FIELD(VBLCANErrorFrameExt, mHeader),    BLFX_FIELD(VBLCANErrorFrameExt, mChannel),
    BLFX_FIELD(VBLCANErrorFrameExt, mLength),    BLFX_FIELD(VBLCANErrorFrameExt, mFlags),
    BLFX_FIELD(VBLCANErrorFrameExt, mECC),       BLFX_FIELD(VBLCANErrorFrameExt, mPosition),
    BLFX_FIELD(VBLCANErrorFrameExt, mDLC),       BLFX_FIELD(VBLCANErrorFrameExt, mReserved1),
    BLFX_FIELD(VBLCANErrorFrameExt, mFrameLengthInNS), BLFX_FIELD(VBLCANErrorFrameExt, mID),
    BLFX_FIELD(VBLCANErrorFrameExt, mFlagsExt),  BLFX_FIELD(VBLCANErrorFrameExt, mReserved2),
    BLFX_FIELD(VBLCANErrorFrameExt, mData),
};
static_assert(rows_match(layouts::can_error_frame_ext, can_error_frame_ext_fields));

constexpr field can_driver_error_ext_fields[] = {
    BLFX_FIELD(VBLCANDriverErrorExt, mHeader),    BLFX_FIELD(VBLCANDriverErrorExt, mChannel),
    BLFX_FIELD(VBLCANDriverErrorExt, mTXErrors),  BLFX_FIELD(VBLCANDriverErrorExt, mRXErrors),
    BLFX_FIELD(VBLCANDriverErrorExt, mErrorCode), BLFX_FIELD(VBLCANDriverErrorExt, mFlags),
    BLFX_FIELD(VBLCANDriverErrorExt, mState),     BLFX_FIELD(VBLCANDriverErrorExt, mReserved1),
    BLFX_FIELD(VBLCANDriverErrorExt, mReserved2), BLFX_FIELD(VBLCANDriverErrorExt, mReserved3),
};
static_assert(rows_match(layouts::can_driver_error_ext, can_driver_error_ext_fields));

constexpr field can_message2_fields[] = {
    BLFX_FIELD(VBLCANMessage2, mHeader),      BLFX_FIELD(VBLCANMessage2, mChannel),
    BLFX_FIELD(VBLCANMessage2, mFlags),       BLFX_FIELD(VBLCANMessage2, mDLC),
    BLFX_FIELD(VBLCANMessage2, mID),          BLFX_FIELD(VBLCANMessage2, mData),
    BLFX_FIELD(VBLCANMessage2, mFrameLength), BLFX_FIELD(VBLCANMessage2, mBitCount),
    BLFX_FIELD(VBLCANMessage2, mReserved1),   BLFX_FIELD(VBLCANMessage2, mReserved2),
};
static_assert(rows_match(layouts::can_message2, can_message2_fields));

constexpr field can_settings_changed_fields[] = {
    BLFX_FIELD(VBLCANSettingsChanged, mHeader),
    BLFX_FIELD(VBLCANSettingsChanged, mChannel),
    BLFX_FIELD(VBLCANSettingsChanged, mChangedType),
    BLFX_FIELD(VBLCANSettingsChanged, mBitTimings),
};
static_assert(rows_match(layouts::can_settings_changed, can_settings_changed_fields));

constexpr field can_fd_message64_fields[] = {
    BLFX_FIELD(VBLCANFDMessage64, mHeader),           BLFX_FIELD(VBLCANFDMessage64, mChannel),
    BLFX_FIELD(VBLCANFDMessage64, mDLC),              BLFX_FIELD(VBLCANFDMessage64, mValidDataBytes),
    BLFX_FIELD(VBLCANFDMessage64, mTxCount),          BLFX_FIELD(VBLCANFDMessage64, mID),
    BLFX_FIELD(VBLCANFDMessage64, mFrameLength),      BLFX_FIELD(VBLCANFDMessage64, mFlags),
    BLFX_FIELD(VBLCANFDMessage64, mBtrCfgArb),        BLFX_FIELD(VBLCANFDMessage64, mBtrCfgData),
    BLFX_FIELD(VBLCANFDMessage64, mTimeOffsetBrsNs),  BLFX_FIELD(VBLCANFDMessage64, mTimeOffsetCrcDelNs),
    BLFX_FIELD(VBLCANFDMessage64, mBitCount),         BLFX_FIELD(VBLCANFDMessage64, mDir),
    BLFX_FIELD(VBLCANFDMessage64, mExtDataOffset),    BLFX_FIELD(VBLCANFDMessage64, mCRC),
    BLFX_FIELD(VBLCANFDMessage64, mData),             BLFX_FIELD(VBLCANFDMessage64, mExtFrameData),
};
static_assert(rows_match(layouts::can_fd_message64, can_fd_message64_fields));
static_assert(sizeof(VBLCANFDMessage64) == layouts::can_fd_message64_size);

constexpr field can_fd_error_frame64_fields[] = {
    BLFX_FIELD(VBLCANFDErrorFrame64, mHeader),           BLFX_FIELD(VBLCANFDErrorFrame64, mChannel),
    BLFX_FIELD(VBLCANFDErrorFrame64, mDLC),              BLFX_FIELD(VBLCANFDErrorFrame64, mValidDataBytes),
    BLFX_FIELD(VBLCANFDErrorFrame64, mECC),              BLFX_FIELD(VBLCANFDErrorFrame64, mFlags),
    BLFX_FIELD(VBLCANFDErrorFrame64, mErrorCodeExt),     BLFX_FIELD(VBLCANFDErrorFrame64, mExtFlags),
    BLFX_FIELD(VBLCANFDErrorFrame64, mExtDataOffset),    BLFX_FIELD(VBLCANFDErrorFrame64, reserved1),
    BLFX_FIELD(VBLCANFDErrorFrame64, mID),               BLFX_FIELD(VBLCANFDErrorFrame64, mFrameLength),
    BLFX_FIELD(VBLCANFDErrorFrame64, mBtrCfgArb),        BLFX_FIELD(VBLCANFDErrorFrame64, mBtrCfgData),
    BLFX_FIELD(VBLCANFDErrorFrame64, mTimeOffsetBrsNs),  BLFX_FIELD(VBLCANFDErrorFrame64, mTimeOffsetCrcDelNs),
    BLFX_FIELD(VBLCANFDErrorFrame64, mCRC),              BLFX_FIELD(VBLCANFDErrorFrame64, mErrorPosition),
    BLFX_FIELD(VBLCANFDErrorFrame64, mReserved2),        BLFX_FIELD(VBLCANFDErrorFrame64, mData),
    BLFX_FIELD(VBLCANFDErrorFrame64, mExtFrameData),
};
static_assert(rows_match(layouts::can_fd_error_frame64, can_fd_error_frame64_fields));
static_assert(sizeof(VBLCANFDErrorFrame64) == layouts::can_fd_error_frame64_size);

constexpr field gps_event_fields[] = {
    BLFX_FIELD(VBLGPSEvent, mHeader),   BLFX_FIELD(VBLGPSEvent, mFlags),
    BLFX_FIELD(VBLGPSEvent, mChannel),  BLFX_FIELD(VBLGPSEvent, mReserved),
    BLFX_FIELD(VBLGPSEvent, mLatitude), BLFX_FIELD(VBLGPSEvent, mLongitude),
    BLFX_FIELD(VBLGPSEvent, mAltitude), BLFX_FIELD(VBLGPSEvent, mSpeed),
    BLFX_FIELD(VBLGPSEvent, mCourse),
};
static_assert(rows_match(layouts::gps_event, gps_event_fields));

constexpr field wlan_statistic_fields[] = {
    BLFX_FIELD(VBLWlanStatistic, mHeader),        BLFX_FIELD(VBLWlanStatistic, mChannel),
    BLFX_FIELD(VBLWlanStatistic, mFlags),         BLFX_FIELD(VBLWlanStatistic, mRxPacketCount),
    BLFX_FIELD(VBLWlanStatistic, mRxByteCount),   BLFX_FIELD(VBLWlanStatistic, mTxPacketCount),
    BLFX_FIELD(VBLWlanStatistic, mTxByteCount),   BLFX_FIELD(VBLWlanStatistic, mCollisionCount),
    BLFX_FIELD(VBLWlanStatistic, mErrorCount),
};
static_assert(rows_match(layouts::wlan_statistic, wlan_statistic_fields));

constexpr field afdx_statistic_fields[] = {
    BLFX_FIELD(VBLAfdxStatistic, mHeader),
    BLFX_FIELD(VBLAfdxStatistic, mChannel),
    BLFX_FIELD(VBLAfdxStatistic, mFlags),
    BLFX_FIELD(VBLAfdxStatistic, mRxPacketCount),
    BLFX_FIELD(VBLAfdxStatistic, mRxByteCount),
    BLFX_FIELD(VBLAfdxStatistic, mTxPacketCount),
    BLFX_FIELD(VBLAfdxStatistic, mTxByteCount),
    BLFX_FIELD(VBLAfdxStatistic, mCollisionCount),
    BLFX_FIELD(VBLAfdxStatistic, mErrorCount),
    BLFX_FIELD(VBLAfdxStatistic, mStatDroppedRedundantPacketCount),
    BLFX_FIELD(VBLAfdxStatistic, mStatRedundantErrorPacketCount),
    BLFX_FIELD(VBLAfdxStatistic, mStatIntegrityErrorPacketCount),
    BLFX_FIELD(VBLAfdxStatistic, mStatAvrgPeriodMsec),
    BLFX_FIELD(VBLAfdxStatistic, mStatAvrgJitterMysec),
    BLFX_FIELD(VBLAfdxStatistic, mVLId),
    BLFX_FIELD(VBLAfdxStatistic, mStatDuration),
};
static_assert(rows_match(layouts::afdx_statistic, afdx_statistic_fields));

constexpr field afdx_line_status_fields[] = {
    BLFX_FIELD(VBLAfdxLineStatus, mFlags),     BLFX_FIELD(VBLAfdxLineStatus, mLinkStatus),
    BLFX_FIELD(VBLAfdxLineStatus, mEthernetPhy), BLFX_FIELD(VBLAfdxLineStatus, mDuplex),
    BLFX_FIELD(VBLAfdxLineStatus, mMdi),       BLFX_FIELD(VBLAfdxLineStatus, mConnector),
    BLFX_FIELD(VBLAfdxLineStatus, mClockMode), BLFX_FIELD(VBLAfdxLineStatus, mPairs),
    BLFX_FIELD(VBLAfdxLineStatus, mReserved),  BLFX_FIELD(VBLAfdxLineStatus, mBitrate),
};
static_assert(rows_match(layouts::afdx_line_status, afdx_line_status_fields));
static_assert(sizeof(VBLAfdxLineStatus) == 16);

constexpr field afdx_status_fields[] = {
    BLFX_FIELD(VBLAfdxStatus, mHeader),  BLFX_FIELD(VBLAfdxStatus, mChannel),
    BLFX_FIELD(VBLAfdxStatus, mStatusA), BLFX_FIELD(VBLAfdxStatus, mStatusB),
};
static_assert(rows_match(layouts::afdx_status, afdx_status_fields));

constexpr field afdx_bus_statistic_fields[] = {
    BLFX_FIELD(VBLAfdxBusStatistic, mHeader),
    BLFX_FIELD(VBLAfdxBusStatistic, mChannel),
    BLFX_FIELD(VBLAfdxBusStatistic, mFlags),
    BLFX_FIELD(VBLAfdxBusStatistic, mStatDuration),
    BLFX_FIELD(VBLAfdxBusStatistic, mStatRxPacketCountHW),
    BLFX_FIELD(VBLAfdxBusStatistic, mStatTxPacketCountHW),
    BLFX_FIELD(VBLAfdxBusStatistic, mStatRxErrorCountHW),
    BLFX_FIELD(VBLAfdxBusStatistic, mStatTxErrorCountHW),
    BLFX_FIELD(VBLAfdxBusStatistic, mStatRxBytesHW),
    BLFX_FIELD(VBLAfdxBusStatistic, mStatTxBytesHW),
    BLFX_FIELD(VBLAfdxBusStatistic, mStatRxPacketCount),
    BLFX_FIELD(VBLAfdxBusStatistic, mStatTxPacketCount),
    BLFX_FIELD(VBLAfdxBusStatistic, mStatDroppedPacketCount),
    BLFX_FIELD(VBLAfdxBusStatistic, mStatInvalidPacketCount),
    BLFX_FIELD(VBLAfdxBusStatistic, mStatLostPacketCount),
    BLFX_FIELD(VBLAfdxBusStatistic, mLine),
    BLFX_FIELD(VBLAfdxBusStatistic, mLinkStatus),
    BLFX_FIELD(VBLAfdxBusStatistic, mLinkSpeed),
    BLFX_FIELD(VBLAfdxBusStatistic, mLinkLost),
};
static_assert(rows_match(layouts::afdx_bus_statistic, afdx_bus_statistic_fields));

constexpr field afdx_error_event_fields[] = {
    BLFX_FIELD(VBLAfdxErrorEvent, mHeader),          BLFX_FIELD(VBLAfdxErrorEvent, mChannel),
    BLFX_FIELD(VBLAfdxErrorEvent, mErrorLevel),      BLFX_FIELD(VBLAfdxErrorEvent, mSourceIdentifier),
    BLFX_FIELD(VBLAfdxErrorEvent, mErrorText),       BLFX_FIELD(VBLAfdxErrorEvent, mErrorAttributes),
};
static_assert(rows_match(layouts::afdx_error_event, afdx_error_event_fields));

constexpr field a429_error_fields[] = {
    BLFX_FIELD(VBLA429Error, mHeader),           BLFX_FIELD(VBLA429Error, mChannel),
    BLFX_FIELD(VBLA429Error, mErrorType),        BLFX_FIELD(VBLA429Error, mSourceIdentifier),
    BLFX_FIELD(VBLA429Error, mErrReason),        BLFX_FIELD(VBLA429Error, mErrorText),
    BLFX_FIELD(VBLA429Error, mErrorAttributes),
};
static_assert(rows_match(layouts::a429_error_event, a429_error_fields));

constexpr field a429_status_fields[] = {
    BLFX_FIELD(VBLA429Status, mHeader),  BLFX_FIELD(VBLA429Status, mChannel),
    BLFX_FIELD(VBLA429Status, mDir),     BLFX_FIELD(VBLA429Status, mParity),
    BLFX_FIELD(VBLA429Status, mMinGap),  BLFX_FIELD(VBLA429Status, mBitrate),
    BLFX_FIELD(VBLA429Status, mMinBitrate), BLFX_FIELD(VBLA429Status, mMaxBitrate),
};
static_assert(rows_match(layouts::a429_status, a429_status_fields));

constexpr field a429_bus_statistic_fields[] = {
    BLFX_FIELD(VBLA429BusStatistic, mHeader),           BLFX_FIELD(VBLA429BusStatistic, mChannel),
    BLFX_FIELD(VBLA429BusStatistic, mDir),              BLFX_FIELD(VBLA429BusStatistic, mBusLoad),
    BLFX_FIELD(VBLA429BusStatistic, mDataTotal),        BLFX_FIELD(VBLA429BusStatistic, mErrorTotal),
    BLFX_FIELD(VBLA429BusStatistic, mBitrate),          BLFX_FIELD(VBLA429BusStatistic, mParityErrors),
    BLFX_FIELD(VBLA429BusStatistic, mBitrateErrors),    BLFX_FIELD(VBLA429BusStatistic, mGapErrors),
    BLFX_FIELD(VBLA429BusStatistic, mLineErrors),       BLFX_FIELD(VBLA429BusStatistic, mFormatErrors),
    BLFX_FIELD(VBLA429BusStatistic, mDutyFactorErrors), BLFX_FIELD(VBLA429BusStatistic, mWordLenErrors),
    BLFX_FIELD(VBLA429BusStatistic, mCodingErrors),     BLFX_FIELD(VBLA429BusStatistic, mIdleErrors),
    BLFX_FIELD(VBLA429BusStatistic, mLevelErrors),      BLFX_FIELD(VBLA429BusStatistic, mLabelCount),
};
static_assert(rows_match(layouts::a429_bus_statistic, a429_bus_statistic_fields));

constexpr field a429_message_fields[] = {
    BLFX_FIELD(VBLA429Message, mHeader),      BLFX_FIELD(VBLA429Message, mA429Data),
    BLFX_FIELD(VBLA429Message, mChannel),     BLFX_FIELD(VBLA429Message, mDir),
    BLFX_FIELD(VBLA429Message, mReserved),    BLFX_FIELD(VBLA429Message, mBitrate),
    BLFX_FIELD(VBLA429Message, mErrReason),   BLFX_FIELD(VBLA429Message, mErrPosition),
    BLFX_FIELD(VBLA429Message, mFrameGap),    BLFX_FIELD(VBLA429Message, mFrameLength),
    BLFX_FIELD(VBLA429Message, mMsgCtrl),     BLFX_FIELD(VBLA429Message, mCycleTime),
    BLFX_FIELD(VBLA429Message, mError),       BLFX_FIELD(VBLA429Message, mBitLenOfLastBit),
};
static_assert(rows_match(layouts::a429_message, a429_message_fields));

constexpr field data_lost_begin_fields[] = {
    BLFX_FIELD(VBLDataLostBegin, mHeader),
    BLFX_FIELD(VBLDataLostBegin, mQueueIdentifier),
};
static_assert(rows_match(layouts::data_lost_begin, data_lost_begin_fields));

constexpr field data_lost_end_fields[] = {
    BLFX_FIELD(VBLDataLostEnd, mHeader),
    BLFX_FIELD(VBLDataLostEnd, mQueueIdentifier),
    BLFX_FIELD(VBLDataLostEnd, mFirstObjectLostTimeStamp),
    BLFX_FIELD(VBLDataLostEnd, mNumberOfLostEvents),
};
static_assert(rows_match(layouts::data_lost_end, data_lost_end_fields));

constexpr field water_mark_event_fields[] = {
    BLFX_FIELD(VBLWaterMarkEvent, mHeader),
    BLFX_FIELD(VBLWaterMarkEvent, mQueueState),
};
static_assert(rows_match(layouts::water_mark_event, water_mark_event_fields));

constexpr field tunnel_protocol_decoder_event_fields[] = {
    BLFX_FIELD(VBLTunnelProtocolDecoderEvent, mHeader),   BLFX_FIELD(VBLTunnelProtocolDecoderEvent, mDecoderType),
    BLFX_FIELD(VBLTunnelProtocolDecoderEvent, mEventType), BLFX_FIELD(VBLTunnelProtocolDecoderEvent, mDeviceId),
    BLFX_FIELD(VBLTunnelProtocolDecoderEvent, mStreamId), BLFX_FIELD(VBLTunnelProtocolDecoderEvent, mInterfaceId),
};
static_assert(rows_match(layouts::tunnel_protocol_decoder_event, tunnel_protocol_decoder_event_fields));

constexpr field video_sync_fields[] = {
    BLFX_FIELD(VBLVideoSync, mHeader),
    BLFX_FIELD(VBLVideoSync, mFrameNumber),
};
static_assert(rows_match(layouts::video_sync, video_sync_fields));

// The variable-length objects: the rows' 64-bit offsets are the structure's
// (the disk offsets are the 32-bit structure's), and each part's pointer.
constexpr field environment_variable_fields[] = {
    BLFX_FIELD(VBLEnvironmentVariable, mHeader),     BLFX_FIELD(VBLEnvironmentVariable, mNameLength),
    BLFX_FIELD(VBLEnvironmentVariable, mDataLength), BLFX_FIELD(VBLEnvironmentVariable, mName),
    BLFX_FIELD(VBLEnvironmentVariable, mData),
};
static_assert(rows_match(layouts::environment_variable, environment_variable_fields));
constexpr std::size_t environment_variable_pointers[] = {offsetof(VBLEnvironmentVariable, mName),
                                                         offsetof(VBLEnvironmentVariable, mData)};
static_assert(parts_match(layouts::environment_variable_parts, environment_variable_pointers));

constexpr field app_text_fields[] = {
    BLFX_FIELD(VBLAppText, mHeader),     BLFX_FIELD(VBLAppText, mSource), BLFX_FIELD(VBLAppText, mReserved),
    BLFX_FIELD(VBLAppText, mTextLength), BLFX_FIELD(VBLAppText, mText),
};
static_assert(rows_match(layouts::app_text, app_text_fields));
constexpr std::size_t app_text_pointers[] = {offsetof(VBLAppText, mText)};
static_assert(parts_match(layouts::app_text_parts, app_text_pointers));

constexpr field system_variable_fields[] = {
    BLFX_FIELD(VBLSystemVariable, mHeader),     BLFX_FIELD(VBLSystemVariable, mType),
    BLFX_FIELD(VBLSystemVariable, mRepresentation), BLFX_FIELD(VBLSystemVariable, mReserved),
    BLFX_FIELD(VBLSystemVariable, mNameLength), BLFX_FIELD(VBLSystemVariable, mDataLength),
    BLFX_FIELD(VBLSystemVariable, mName),       BLFX_FIELD(VBLSystemVariable, mData),
};
static_assert(rows_match(layouts::system_variable, system_variable_fields));
constexpr std::size_t system_variable_pointers[] = {offsetof(VBLSystemVariable, mName),
                                                    offsetof(VBLSystemVariable, mData)};
static_assert(parts_match(layouts::system_variable_parts, system_variable_pointers));

constexpr field event_comment_fields[] = {
    BLFX_FIELD(VBLEventComment, mHeader),     BLFX_FIELD(VBLEventComment, mCommentedEventType),
    BLFX_FIELD(VBLEventComment, mTextLength), BLFX_FIELD(VBLEventComment, mText),
};
static_assert(rows_match(layouts::event_comment, event_comment_fields));
constexpr std::size_t event_comment_pointers[] = {offsetof(VBLEventComment, mText)};
static_assert(parts_match(layouts::event_comment_parts, event_comment_pointers));

constexpr field wlan_frame_fields[] = {
    BLFX_FIELD(VBLWlanFrame, mHeader),         BLFX_FIELD(VBLWlanFrame, mChannel),
    BLFX_FIELD(VBLWlanFrame, mFlags),          BLFX_FIELD(VBLWlanFrame, mDir),
    BLFX_FIELD(VBLWlanFrame, mRadioChannel),   BLFX_FIELD(VBLWlanFrame, mSignalStrength),
    BLFX_FIELD(VBLWlanFrame, mSignalQuality),  BLFX_FIELD(VBLWlanFrame, mFrameLength),
    BLFX_FIELD(VBLWlanFrame, mFrameData),
};
static_assert(rows_match(layouts::wlan_frame, wlan_frame_fields));
constexpr std::size_t wlan_frame_pointers[] = {offsetof(VBLWlanFrame, mFrameData)};
static_assert(parts_match(layouts::wlan_frame_parts, wlan_frame_pointers));

constexpr field global_marker_fields[] = {
    BLFX_FIELD(VBLGlobalMarker, mHeader),            BLFX_FIELD(VBLGlobalMarker, mCommentedEventType),
    BLFX_FIELD(VBLGlobalMarker, mForegroundColor),   BLFX_FIELD(VBLGlobalMarker, mBackgroundColor),
    BLFX_FIELD(VBLGlobalMarker, mIsRelocatable),     BLFX_FIELD(VBLGlobalMarker, mGroupNameLength),
    BLFX_FIELD(VBLGlobalMarker, mMarkerNameLength),  BLFX_FIELD(VBLGlobalMarker, mDescriptionLength),
    BLFX_FIELD(VBLGlobalMarker, mGroupName),         BLFX_FIELD(VBLGlobalMarker, mMarkerName),
    BLFX_FIELD(VBLGlobalMarker, mDescription),
};
static_assert(rows_match(layouts::global_marker, global_marker_fields));
constexpr std::size_t global_marker_pointers[] = {offsetof(VBLGlobalMarker, mGroupName),
                                                  offsetof(VBLGlobalMarker, mMarkerName),
                                                  offsetof(VBLGlobalMarker, mDescription)};
static_assert(parts_match(layouts::global_marker_parts, global_marker_pointers));

constexpr field afdx_frame_fields[] = {
    BLFX_FIELD(VBLAfdxFrame, mHeader),        BLFX_FIELD(VBLAfdxFrame, mSourceAddress),
    BLFX_FIELD(VBLAfdxFrame, mChannel),       BLFX_FIELD(VBLAfdxFrame, mDestinationAddress),
    BLFX_FIELD(VBLAfdxFrame, mDir),           BLFX_FIELD(VBLAfdxFrame, mType),
    BLFX_FIELD(VBLAfdxFrame, mTPID),          BLFX_FIELD(VBLAfdxFrame, mTCI),
    BLFX_FIELD(VBLAfdxFrame, mEthChannel),    BLFX_FIELD(VBLAfdxFrame, mAfdxFlags),
    BLFX_FIELD(VBLAfdxFrame, mBAGusec),       BLFX_FIELD(VBLAfdxFrame, mPayLoadLength),
    BLFX_FIELD(VBLAfdxFrame, mPayLoad),
};
static_assert(rows_match(layouts::afdx_frame, afdx_frame_fields));
constexpr std::size_t afdx_frame_pointers[] = {offsetof(VBLAfdxFrame, mPayLoad)};
static_assert(parts_match(layouts::afdx_frame_parts, afdx_frame_pointers));

// Type 128's rows are flat; the structure holds them in its static and
// dynamic parts.
constexpr field trigger_condition_fields[] = {
    BLFX_FIELD(VBLTriggerCondition, mHeader),
    BLFX_FIELD(VBLTriggerCondition, mStatic.mState),
    BLFX_FIELD(VBLTriggerCondition, mStatic.mTriggerBlockNameLength),
    BLFX_FIELD(VBLTriggerCondition, mStatic.mTriggerConditionLength),
    BLFX_FIELD(VBLTriggerCondition, mDynamic.mTriggerBlockName),
    BLFX_FIELD(VBLTriggerCondition, mDynamic.mTriggerCondition),
};
static_assert(rows_match(layouts::trigger_condition, trigger_condition_fields));
constexpr std::size_t trigger_condition_pointers[] = {offsetof(VBLTriggerCondition, mDynamic.mTriggerBlockName),
                                                      offsetof(VBLTriggerCondition, mDynamic.mTriggerCondition)};
static_assert(parts_match(layouts::trigger_condition_parts, trigger_condition_pointers));

// Types 139 and 140: flat rows as for type 128; each bit timing block is one
// row, its two members checked against the block's own rows.
constexpr field can_xl_bit_timing_data_fields[] = {
    BLFX_FIELD(VBLCANXLBitTimingData, mBitTimingConfiguration),
    BLFX_FIELD(VBLCANXLBitTimingData, mHardwareChannelSettings),
};
static_assert(rows_match(layouts::can_xl_bit_timing_data, can_xl_bit_timing_data_fields));
static_assert(sizeof(VBLCANXLBitTimingData) == 16);

constexpr field can_xl_channel_frame_fields[] = {
    BLFX_FIELD(VBLCANXLChannelFrame, mHeader),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mChannel),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mTxCount),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mDir),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mFrameLength),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mBitCount),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mID),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mSDT),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mDLC),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mDataLength),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mSBC),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mPCRC),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mVCID),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mAF),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mStuffCount),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mFCRC),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mTimeOffsetBrsNs),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mTimeOffsetCrcDelNs),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mFlags),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mReserved),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mArbitrationData),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mFDPhaseData),
    BLFX_FIELD(VBLCANXLChannelFrame, mStatic.mXLPhaseData),
    BLFX_FIELD(VBLCANXLChannelFrame, mDynamic.mData),
};
static_assert(rows_match(layouts::can_xl_channel_frame, can_xl_channel_frame_fields));
constexpr std::size_t can_xl_channel_frame_pointers[] = {offsetof(VBLCANXLChannelFrame, mDynamic.mData)};
static_assert(parts_match(layouts::can_xl_channel_frame_parts, can_xl_channel_frame_pointers));
static_assert(sizeof(VBLCANXLChannelFrame) == 144);

constexpr field can_xl_channel_error_frame_fields[] = {
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mHeader),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mChannel),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mValidityFlags),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mErrorCode),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mErrorPosition),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mMessageFlags),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mFrameLength),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mID),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mADS),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mSDT),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mDLC),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mDataLength),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mSBC),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mPCRC),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mVCID),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mAF),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mFCRC),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mFCP),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mDAS),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mTimeOffsetArb2DataNs),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mTimeOffsetData2ArbNs),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mReserved),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mArbitrationData),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mFDPhaseData),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mStatic.mXLPhaseData),
    BLFX_FIELD(VBLCANXLChannelErrorFrame, mDynamic.mData),
};
static_assert(rows_match(layouts::can_xl_channel_error_frame, can_xl_channel_error_frame_fields));
constexpr std::size_t can_xl_channel_error_frame_pointers[] = {offsetof(VBLCANXLChannelErrorFrame, mDynamic.mData)};
static_assert(parts_match(layouts::can_xl_channel_error_frame_parts, can_xl_channel_error_frame_pointers));
static_assert(sizeof(VBLCANXLChannelErrorFrame) == 152);

constexpr field test_structure_fields[] = {
    BLFX_FIELD(VBLTestStructure, mHeader),
    BLFX_FIELD(VBLTestStructure, mExecutingObjectIdentity),
    BLFX_FIELD(VBLTestStructure, mType),
    BLFX_FIELD(VBLTestStructure, mUniqueNo),
    BLFX_FIELD(VBLTestStructure, mAction),
    BLFX_FIELD(VBLTestStructure, mResult),
    BLFX_FIELD(VBLTestStructure, mExecutingObjectNameLength),
    BLFX_FIELD(VBLTestStructure, mNameLength),
    BLFX_FIELD(VBLTestStructure, mTextLength),
    BLFX_FIELD(VBLTestStructure, mExecutingObjectName),
    BLFX_FIELD(VBLTestStructure, mName),
    BLFX_FIELD(VBLTestStructure, mText),
};
static_assert(rows_match(layouts::test_structure, test_structure_fields));
constexpr std::size_t test_structure_pointers[] = {offsetof(VBLTestStructure, mExecutingObjectName),
                                                   offsetof(VBLTestStructure, mName),
                                                   offsetof(VBLTestStructure, mText)};
static_assert(parts_match(layouts::test_structure_parts, test_structure_pointers));

// ---------------------------------------------------------------------------
// The Ethernet object structures against src/types/layouts/ethernet.inc, by
// position as above (the rows name type 102's unlisted member reserved_46 and
// type 114's Tx byte counter as the document spells it). Types 121 and 123
// use the structures of 120 and 122 (docs/format-notes.md §12.2).

constexpr field ethernet_status_fields[] = {
    BLFX_FIELD(VBLEthernetStatus, mHeader),         BLFX_FIELD(VBLEthernetStatus, mChannel),
    BLFX_FIELD(VBLEthernetStatus, mFlags),          BLFX_FIELD(VBLEthernetStatus, mLinkStatus),
    BLFX_FIELD(VBLEthernetStatus, mEthernetPhy),    BLFX_FIELD(VBLEthernetStatus, mDuplex),
    BLFX_FIELD(VBLEthernetStatus, mMdi),            BLFX_FIELD(VBLEthernetStatus, mConnector),
    BLFX_FIELD(VBLEthernetStatus, mClockMode),      BLFX_FIELD(VBLEthernetStatus, mPairs),
    BLFX_FIELD(VBLEthernetStatus, mHardwareChannel), BLFX_FIELD(VBLEthernetStatus, mBitrate),
    BLFX_FIELD(VBLEthernetStatus, mLinkUpDuration),
};
static_assert(rows_match(layouts::ethernet_status, ethernet_status_fields));

constexpr field ethernet_phy_state_fields[] = {
    BLFX_FIELD(VBLEthernetPhyState, mHeader),   BLFX_FIELD(VBLEthernetPhyState, mChannel),
    BLFX_FIELD(VBLEthernetPhyState, mFlags),    BLFX_FIELD(VBLEthernetPhyState, mPhyState),
    BLFX_FIELD(VBLEthernetPhyState, mPhyEvent), BLFX_FIELD(VBLEthernetPhyState, mHardwareChannel),
};
static_assert(rows_match(layouts::ethernet_phy_state, ethernet_phy_state_fields));

constexpr field ethernet_statistic_fields[] = {
    BLFX_FIELD(VBLEthernetStatistic, mHeader),          BLFX_FIELD(VBLEthernetStatistic, mChannel),
    BLFX_FIELD(VBLEthernetStatistic, mRcvOk_HW),        BLFX_FIELD(VBLEthernetStatistic, mXmitOk_HW),
    BLFX_FIELD(VBLEthernetStatistic, mRcvError_HW),     BLFX_FIELD(VBLEthernetStatistic, mXmitError_HW),
    BLFX_FIELD(VBLEthernetStatistic, mRcvBytes_HW),     BLFX_FIELD(VBLEthernetStatistic, mXmitBytes_HW),
    BLFX_FIELD(VBLEthernetStatistic, mRcvNoBuffer_HW),  BLFX_FIELD(VBLEthernetStatistic, mSQI),
    BLFX_FIELD(VBLEthernetStatistic, mHardwareChannel),
};
static_assert(rows_match(layouts::ethernet_statistic, ethernet_statistic_fields));

constexpr field macsec_status_fields[] = {
    BLFX_FIELD(VBLMacsecStatus, mHeader),     BLFX_FIELD(VBLMacsecStatus, mChannel),
    BLFX_FIELD(VBLMacsecStatus, mFlags),      BLFX_FIELD(VBLMacsecStatus, mLinkStatus),
    BLFX_FIELD(VBLMacsecStatus, mAddr),       BLFX_FIELD(VBLMacsecStatus, mPort),
    BLFX_FIELD(VBLMacsecStatus, mAN),         BLFX_FIELD(VBLMacsecStatus, mHardwareChannel),
};
static_assert(rows_match(layouts::macsec_status, macsec_status_fields));

constexpr field ten_base_t1s_status_fields[] = {
    BLFX_FIELD(VBL10BaseT1SStatus, mHeader),
    BLFX_FIELD(VBL10BaseT1SStatus, mChannel),
    BLFX_FIELD(VBL10BaseT1SStatus, mStatusField),
    BLFX_FIELD(VBL10BaseT1SStatus, mHardwareChannel),
};
static_assert(rows_match(layouts::ten_base_t1s_status, ten_base_t1s_status_fields));

constexpr field ten_base_t1s_statistic_fields[] = {
    BLFX_FIELD(VBL10BaseT1SStatistic, mHeader),
    BLFX_FIELD(VBL10BaseT1SStatistic, mChannel),
    BLFX_FIELD(VBL10BaseT1SStatistic, mRemoteJabberCount),
    BLFX_FIELD(VBL10BaseT1SStatistic, mCorruptedTransmitCount),
    BLFX_FIELD(VBL10BaseT1SStatistic, mHardwareChannel),
};
static_assert(rows_match(layouts::ten_base_t1s_statistic, ten_base_t1s_statistic_fields));

constexpr field ten_base_t1s_cycle_statistic_fields[] = {
    BLFX_FIELD(VBL10BaseT1SCycleStatistic, mHeader),
    BLFX_FIELD(VBL10BaseT1SCycleStatistic, mChannel),
    BLFX_FIELD(VBL10BaseT1SCycleStatistic, mCycleCounter),
    BLFX_FIELD(VBL10BaseT1SCycleStatistic, mObservedEmptyCycles),
    BLFX_FIELD(VBL10BaseT1SCycleStatistic, mObservedCycles),
    BLFX_FIELD(VBL10BaseT1SCycleStatistic, mCurrShortestCycleTime),
    BLFX_FIELD(VBL10BaseT1SCycleStatistic, mCurrLongestCycleTime),
    BLFX_FIELD(VBL10BaseT1SCycleStatistic, mFlags),
    BLFX_FIELD(VBL10BaseT1SCycleStatistic, mHardwareChannel),
};
static_assert(rows_match(layouts::ten_base_t1s_cycle_statistic, ten_base_t1s_cycle_statistic_fields));

constexpr field ethernet_frame_fields[] = {
    BLFX_FIELD(VBLEthernetFrame, mHeader),        BLFX_FIELD(VBLEthernetFrame, mSourceAddress),
    BLFX_FIELD(VBLEthernetFrame, mChannel),       BLFX_FIELD(VBLEthernetFrame, mDestinationAddress),
    BLFX_FIELD(VBLEthernetFrame, mDir),           BLFX_FIELD(VBLEthernetFrame, mType),
    BLFX_FIELD(VBLEthernetFrame, mTPID),          BLFX_FIELD(VBLEthernetFrame, mTCI),
    BLFX_FIELD(VBLEthernetFrame, mPayLoadLength), BLFX_FIELD(VBLEthernetFrame, mPayLoad),
};
static_assert(rows_match(layouts::ethernet_frame, ethernet_frame_fields));
constexpr std::size_t ethernet_frame_pointers[] = {offsetof(VBLEthernetFrame, mPayLoad)};
static_assert(parts_match(layouts::ethernet_frame_parts, ethernet_frame_pointers));

constexpr field ethernet_rx_error_fields[] = {
    BLFX_FIELD(VBLEthernetRxError, mHeader),          BLFX_FIELD(VBLEthernetRxError, mStructLength),
    BLFX_FIELD(VBLEthernetRxError, mChannel),         BLFX_FIELD(VBLEthernetRxError, mDir),
    BLFX_FIELD(VBLEthernetRxError, mHardwareChannel), BLFX_FIELD(VBLEthernetRxError, mFcs),
    BLFX_FIELD(VBLEthernetRxError, mFrameDataLength), BLFX_FIELD(VBLEthernetRxError, mReserved2),
    BLFX_FIELD(VBLEthernetRxError, mError),           BLFX_FIELD(VBLEthernetRxError, mFrameData),
};
static_assert(rows_match(layouts::ethernet_rx_error, ethernet_rx_error_fields));
constexpr std::size_t ethernet_rx_error_pointers[] = {offsetof(VBLEthernetRxError, mFrameData)};
static_assert(parts_match(layouts::ethernet_rx_error_parts, ethernet_rx_error_pointers));

constexpr field ethernet_frame_ex_fields[] = {
    BLFX_FIELD(VBLEthernetFrameEx, mHeader),          BLFX_FIELD(VBLEthernetFrameEx, mStructLength),
    BLFX_FIELD(VBLEthernetFrameEx, mFlags),           BLFX_FIELD(VBLEthernetFrameEx, mChannel),
    BLFX_FIELD(VBLEthernetFrameEx, mHardwareChannel), BLFX_FIELD(VBLEthernetFrameEx, mFrameDuration),
    BLFX_FIELD(VBLEthernetFrameEx, mFrameChecksum),   BLFX_FIELD(VBLEthernetFrameEx, mDir),
    BLFX_FIELD(VBLEthernetFrameEx, mFrameLength),     BLFX_FIELD(VBLEthernetFrameEx, mFrameHandle),
    BLFX_FIELD(VBLEthernetFrameEx, mReserved),        BLFX_FIELD(VBLEthernetFrameEx, mFrameData),
};
static_assert(rows_match(layouts::ethernet_frame_ex, ethernet_frame_ex_fields));
constexpr std::size_t ethernet_frame_ex_pointers[] = {offsetof(VBLEthernetFrameEx, mFrameData)};
static_assert(parts_match(layouts::ethernet_frame_ex_parts, ethernet_frame_ex_pointers));
static_assert(std::is_same_v<VBLEthernetFrameForwarded, VBLEthernetFrameEx>);

constexpr field ethernet_error_ex_fields[] = {
    BLFX_FIELD(VBLEthernetErrorEx, mHeader),          BLFX_FIELD(VBLEthernetErrorEx, mStructLength),
    BLFX_FIELD(VBLEthernetErrorEx, mFlags),           BLFX_FIELD(VBLEthernetErrorEx, mChannel),
    BLFX_FIELD(VBLEthernetErrorEx, mHardwareChannel), BLFX_FIELD(VBLEthernetErrorEx, mFrameDuration),
    BLFX_FIELD(VBLEthernetErrorEx, mFrameChecksum),   BLFX_FIELD(VBLEthernetErrorEx, mDir),
    BLFX_FIELD(VBLEthernetErrorEx, mFrameLength),     BLFX_FIELD(VBLEthernetErrorEx, mFrameHandle),
    BLFX_FIELD(VBLEthernetErrorEx, mError),           BLFX_FIELD(VBLEthernetErrorEx, mFrameData),
};
static_assert(rows_match(layouts::ethernet_error_ex, ethernet_error_ex_fields));
constexpr std::size_t ethernet_error_ex_pointers[] = {offsetof(VBLEthernetErrorEx, mFrameData)};
static_assert(parts_match(layouts::ethernet_error_ex_parts, ethernet_error_ex_pointers));
static_assert(std::is_same_v<VBLEthernetErrorForwarded, VBLEthernetErrorEx>);

// ---------------------------------------------------------------------------
// The FlexRay object structures against src/types/layouts/flexray.inc, by
// position as above. The obsolete types 29, 30 and 45 have no rows (no
// member table, docs/format-notes.md §12.7): only the tests check them.

constexpr field flexray_v6_start_cycle_event_fields[] = {
    BLFX_FIELD(VBLFLEXRAYV6StartCycleEvent, mHeader),
    BLFX_FIELD(VBLFLEXRAYV6StartCycleEvent, mChannel),
    BLFX_FIELD(VBLFLEXRAYV6StartCycleEvent, mDir),
    BLFX_FIELD(VBLFLEXRAYV6StartCycleEvent, mLowTime),
    BLFX_FIELD(VBLFLEXRAYV6StartCycleEvent, mFPGATick),
    BLFX_FIELD(VBLFLEXRAYV6StartCycleEvent, mFPGATickOverflow),
    BLFX_FIELD(VBLFLEXRAYV6StartCycleEvent, mClientIndex),
    BLFX_FIELD(VBLFLEXRAYV6StartCycleEvent, mClusterTime),
    BLFX_FIELD(VBLFLEXRAYV6StartCycleEvent, mDataBytes),
    BLFX_FIELD(VBLFLEXRAYV6StartCycleEvent, mReserved),
};
static_assert(rows_match(layouts::flexray_v6_start_cycle_event, flexray_v6_start_cycle_event_fields));

constexpr field flexray_v6_message_fields[] = {
    BLFX_FIELD(VBLFLEXRAYV6Message, mHeader),           BLFX_FIELD(VBLFLEXRAYV6Message, mChannel),
    BLFX_FIELD(VBLFLEXRAYV6Message, mDir),              BLFX_FIELD(VBLFLEXRAYV6Message, mLowTime),
    BLFX_FIELD(VBLFLEXRAYV6Message, mFPGATick),         BLFX_FIELD(VBLFLEXRAYV6Message, mFPGATickOverflow),
    BLFX_FIELD(VBLFLEXRAYV6Message, mClientIndex),      BLFX_FIELD(VBLFLEXRAYV6Message, mClusterTime),
    BLFX_FIELD(VBLFLEXRAYV6Message, mFrameId),          BLFX_FIELD(VBLFLEXRAYV6Message, mHeaderCRC),
    BLFX_FIELD(VBLFLEXRAYV6Message, mFrameState),       BLFX_FIELD(VBLFLEXRAYV6Message, mLength),
    BLFX_FIELD(VBLFLEXRAYV6Message, mCycle),            BLFX_FIELD(VBLFLEXRAYV6Message, mHeaderBitMask),
    BLFX_FIELD(VBLFLEXRAYV6Message, mReserved1),        BLFX_FIELD(VBLFLEXRAYV6Message, mReserved2),
    BLFX_FIELD(VBLFLEXRAYV6Message, mDataBytes),
};
static_assert(rows_match(layouts::flexray_v6_message, flexray_v6_message_fields));

constexpr field flexray_vfr_receive_msg_fields[] = {
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsg, mHeader),      BLFX_FIELD(VBLFLEXRAYVFrReceiveMsg, mChannel),
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsg, mVersion),     BLFX_FIELD(VBLFLEXRAYVFrReceiveMsg, mChannelMask),
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsg, mDir),         BLFX_FIELD(VBLFLEXRAYVFrReceiveMsg, mClientIndex),
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsg, mClusterNo),   BLFX_FIELD(VBLFLEXRAYVFrReceiveMsg, mFrameId),
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsg, mHeaderCRC1),  BLFX_FIELD(VBLFLEXRAYVFrReceiveMsg, mHeaderCRC2),
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsg, mByteCount),   BLFX_FIELD(VBLFLEXRAYVFrReceiveMsg, mDataCount),
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsg, mCycle),       BLFX_FIELD(VBLFLEXRAYVFrReceiveMsg, mTag),
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsg, mData),        BLFX_FIELD(VBLFLEXRAYVFrReceiveMsg, mFrameFlags),
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsg, mAppParameter), BLFX_FIELD(VBLFLEXRAYVFrReceiveMsg, mDataBytes),
};
static_assert(rows_match(layouts::flexray_vfr_receive_msg, flexray_vfr_receive_msg_fields));

constexpr field flexray_vfr_receive_msg_ex_fields[] = {
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mHeader),       BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mChannel),
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mVersion),      BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mChannelMask),
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mDir),          BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mClientIndex),
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mClusterNo),    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mFrameId),
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mHeaderCRC1),   BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mHeaderCRC2),
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mByteCount),    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mDataCount),
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mCycle),        BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mTag),
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mData),         BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mFrameFlags),
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mAppParameter), BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mFrameCRC),
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mFrameLengthNS), BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mFrameId1),
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mPDUOffset),    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mBlfLogMask),
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mReservedW),    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mReserved),
    BLFX_FIELD(VBLFLEXRAYVFrReceiveMsgEx, mDataBytes),
};
static_assert(rows_match(layouts::flexray_vfr_receive_msg_ex, flexray_vfr_receive_msg_ex_fields));

constexpr field flexray_vfr_start_cycle_fields[] = {
    BLFX_FIELD(VBLFLEXRAYVFrStartCycle, mHeader),     BLFX_FIELD(VBLFLEXRAYVFrStartCycle, mChannel),
    BLFX_FIELD(VBLFLEXRAYVFrStartCycle, mVersion),    BLFX_FIELD(VBLFLEXRAYVFrStartCycle, mChannelMask),
    BLFX_FIELD(VBLFLEXRAYVFrStartCycle, mDir),        BLFX_FIELD(VBLFLEXRAYVFrStartCycle, mCycle),
    BLFX_FIELD(VBLFLEXRAYVFrStartCycle, mClientIndex), BLFX_FIELD(VBLFLEXRAYVFrStartCycle, mClusterNo),
    BLFX_FIELD(VBLFLEXRAYVFrStartCycle, mNmSize),     BLFX_FIELD(VBLFLEXRAYVFrStartCycle, mDataBytes),
    BLFX_FIELD(VBLFLEXRAYVFrStartCycle, mTag),        BLFX_FIELD(VBLFLEXRAYVFrStartCycle, mData),
    BLFX_FIELD(VBLFLEXRAYVFrStartCycle, mReserved),
};
static_assert(rows_match(layouts::flexray_vfr_start_cycle, flexray_vfr_start_cycle_fields));

constexpr field flexray_vfr_status_fields[] = {
    BLFX_FIELD(VBLFLEXRAYVFrStatus, mHeader),      BLFX_FIELD(VBLFLEXRAYVFrStatus, mChannel),
    BLFX_FIELD(VBLFLEXRAYVFrStatus, mVersion),     BLFX_FIELD(VBLFLEXRAYVFrStatus, mChannelMask),
    BLFX_FIELD(VBLFLEXRAYVFrStatus, mCycle),       BLFX_FIELD(VBLFLEXRAYVFrStatus, mClientIndex),
    BLFX_FIELD(VBLFLEXRAYVFrStatus, mClusterNo),   BLFX_FIELD(VBLFLEXRAYVFrStatus, mWus),
    BLFX_FIELD(VBLFLEXRAYVFrStatus, mCcSyncState), BLFX_FIELD(VBLFLEXRAYVFrStatus, mTag),
    BLFX_FIELD(VBLFLEXRAYVFrStatus, mData),        BLFX_FIELD(VBLFLEXRAYVFrStatus, mReserved),
};
static_assert(rows_match(layouts::flexray_vfr_status, flexray_vfr_status_fields));

constexpr field flexray_vfr_error_fields[] = {
    BLFX_FIELD(VBLFLEXRAYVFrError, mHeader),      BLFX_FIELD(VBLFLEXRAYVFrError, mChannel),
    BLFX_FIELD(VBLFLEXRAYVFrError, mVersion),     BLFX_FIELD(VBLFLEXRAYVFrError, mChannelMask),
    BLFX_FIELD(VBLFLEXRAYVFrError, mCycle),       BLFX_FIELD(VBLFLEXRAYVFrError, mClientIndex),
    BLFX_FIELD(VBLFLEXRAYVFrError, mClusterNo),   BLFX_FIELD(VBLFLEXRAYVFrError, mTag),
    BLFX_FIELD(VBLFLEXRAYVFrError, mData),        BLFX_FIELD(VBLFLEXRAYVFrError, mReserved),
};
static_assert(rows_match(layouts::flexray_vfr_error, flexray_vfr_error_fields));

// ---------------------------------------------------------------------------
// The LIN object structures against src/types/layouts/lin.inc, by position as
// above (the rows keep the document's spellings: mReserved twice in types 58
// and 60, mNumberOrRespBytes in 88 and 105). The rows hold each of the four
// common event structures (LIN §3.1.4 to §3.1.7) as one member, as the
// structures do; their own rows check their members.

constexpr field lin_bus_event_fields[] = {
    BLFX_FIELD(VBLLINBusEvent, mSOF),
    BLFX_FIELD(VBLLINBusEvent, mEventBaudrate),
    BLFX_FIELD(VBLLINBusEvent, mChannel),
    BLFX_FIELD(VBLLINBusEvent, mReserved),
};
static_assert(rows_match(layouts::lin_bus_event, lin_bus_event_fields));
static_assert(sizeof(VBLLINBusEvent) == 16);

constexpr field lin_synch_field_event_fields[] = {
    BLFX_FIELD(VBLLINSynchFieldEvent, mLinBusEvent),
    BLFX_FIELD(VBLLINSynchFieldEvent, mSynchBreakLength),
    BLFX_FIELD(VBLLINSynchFieldEvent, mSynchDelLength),
};
static_assert(rows_match(layouts::lin_synch_field_event, lin_synch_field_event_fields));
static_assert(sizeof(VBLLINSynchFieldEvent) == 32);

constexpr field lin_message_descriptor_fields[] = {
    BLFX_FIELD(VBLLINMessageDescriptor, mLinSynchFieldEvent),
    BLFX_FIELD(VBLLINMessageDescriptor, mSupplierID),
    BLFX_FIELD(VBLLINMessageDescriptor, mMessageID),
    BLFX_FIELD(VBLLINMessageDescriptor, mNAD),
    BLFX_FIELD(VBLLINMessageDescriptor, mID),
    BLFX_FIELD(VBLLINMessageDescriptor, mDLC),
    BLFX_FIELD(VBLLINMessageDescriptor, mChecksumModel),
};
static_assert(rows_match(layouts::lin_message_descriptor, lin_message_descriptor_fields));
static_assert(sizeof(VBLLINMessageDescriptor) == 40);

constexpr field lin_databyte_timestamp_event_fields[] = {
    BLFX_FIELD(VBLLINDatabyteTimestampEvent, mLinMsgDescrEvent),
    BLFX_FIELD(VBLLINDatabyteTimestampEvent, mDatabyteTimestamps),
};
static_assert(rows_match(layouts::lin_databyte_timestamp_event, lin_databyte_timestamp_event_fields));
static_assert(sizeof(VBLLINDatabyteTimestampEvent) == 112);

constexpr field lin_message_fields[] = {
    BLFX_FIELD(VBLLINMessage, mHeader),
    BLFX_FIELD(VBLLINMessage, mChannel),
    BLFX_FIELD(VBLLINMessage, mID),
    BLFX_FIELD(VBLLINMessage, mDLC),
    BLFX_FIELD(VBLLINMessage, mData),
    BLFX_FIELD(VBLLINMessage, mFSMId),
    BLFX_FIELD(VBLLINMessage, mFSMState),
    BLFX_FIELD(VBLLINMessage, mHeaderTime),
    BLFX_FIELD(VBLLINMessage, mFullTime),
    BLFX_FIELD(VBLLINMessage, mCRC),
    BLFX_FIELD(VBLLINMessage, mDir),
    BLFX_FIELD(VBLLINMessage, mReserved),
};
static_assert(rows_match(layouts::lin_message, lin_message_fields));

constexpr field lin_crc_error_fields[] = {
    BLFX_FIELD(VBLLINCRCError, mHeader),
    BLFX_FIELD(VBLLINCRCError, mChannel),
    BLFX_FIELD(VBLLINCRCError, mID),
    BLFX_FIELD(VBLLINCRCError, mDLC),
    BLFX_FIELD(VBLLINCRCError, mData),
    BLFX_FIELD(VBLLINCRCError, mFSMId),
    BLFX_FIELD(VBLLINCRCError, mFSMState),
    BLFX_FIELD(VBLLINCRCError, mHeaderTime),
    BLFX_FIELD(VBLLINCRCError, mFullTime),
    BLFX_FIELD(VBLLINCRCError, mCRC),
    BLFX_FIELD(VBLLINCRCError, mDir),
    BLFX_FIELD(VBLLINCRCError, mReserved),
};
static_assert(rows_match(layouts::lin_crc_error, lin_crc_error_fields));

constexpr field lin_receive_error_fields[] = {
    BLFX_FIELD(VBLLINReceiveError, mHeader),
    BLFX_FIELD(VBLLINReceiveError, mChannel),
    BLFX_FIELD(VBLLINReceiveError, mID),
    BLFX_FIELD(VBLLINReceiveError, mDLC),
    BLFX_FIELD(VBLLINReceiveError, mFSMId),
    BLFX_FIELD(VBLLINReceiveError, mFSMState),
    BLFX_FIELD(VBLLINReceiveError, mHeaderTime),
    BLFX_FIELD(VBLLINReceiveError, mFullTime),
    BLFX_FIELD(VBLLINReceiveError, mStateReason),
    BLFX_FIELD(VBLLINReceiveError, mOffendingByte),
    BLFX_FIELD(VBLLINReceiveError, mShortError),
    BLFX_FIELD(VBLLINReceiveError, mTimeoutDuringDlcDetection),
};
static_assert(rows_match(layouts::lin_receive_error, lin_receive_error_fields));

constexpr field lin_send_error_fields[] = {
    BLFX_FIELD(VBLLINSendError, mHeader),
    BLFX_FIELD(VBLLINSendError, mChannel),
    BLFX_FIELD(VBLLINSendError, mID),
    BLFX_FIELD(VBLLINSendError, mDLC),
    BLFX_FIELD(VBLLINSendError, mFSMId),
    BLFX_FIELD(VBLLINSendError, mFSMState),
    BLFX_FIELD(VBLLINSendError, mHeaderTime),
    BLFX_FIELD(VBLLINSendError, mFullTime),
};
static_assert(rows_match(layouts::lin_send_error, lin_send_error_fields));

constexpr field lin_sync_error_fields[] = {
    BLFX_FIELD(VBLLINSyncError, mHeader),
    BLFX_FIELD(VBLLINSyncError, mChannel),
    BLFX_FIELD(VBLLINSyncError, mDummy),
    BLFX_FIELD(VBLLINSyncError, mTimeDiff),
};
static_assert(rows_match(layouts::lin_sync_error, lin_sync_error_fields));

constexpr field lin_wakeup_event_fields[] = {
    BLFX_FIELD(VBLLINWakeupEvent, mHeader),
    BLFX_FIELD(VBLLINWakeupEvent, mChannel),
    BLFX_FIELD(VBLLINWakeupEvent, mSignal),
    BLFX_FIELD(VBLLINWakeupEvent, mExternal),
};
static_assert(rows_match(layouts::lin_wakeup_event, lin_wakeup_event_fields));

constexpr field lin_spike_event_fields[] = {
    BLFX_FIELD(VBLLINSpikeEvent, mHeader),
    BLFX_FIELD(VBLLINSpikeEvent, mChannel),
    BLFX_FIELD(VBLLINSpikeEvent, mWidth),
};
static_assert(rows_match(layouts::lin_spike_event, lin_spike_event_fields));

constexpr field lin_long_dom_signal_event_fields[] = {
    BLFX_FIELD(VBLLINLongDomSignalEvent, mHeader),
    BLFX_FIELD(VBLLINLongDomSignalEvent, mLinBusEvent),
    BLFX_FIELD(VBLLINLongDomSignalEvent, mType),
    BLFX_FIELD(VBLLINLongDomSignalEvent, mReserved),
};
static_assert(rows_match(layouts::lin_long_dom_signal_event, lin_long_dom_signal_event_fields));

constexpr field lin_statistic_event_fields[] = {
    BLFX_FIELD(VBLLINStatisticEvent, mHeader),
    BLFX_FIELD(VBLLINStatisticEvent, mChannel),
    BLFX_FIELD(VBLLINStatisticEvent, mBusLoad),
    BLFX_FIELD(VBLLINStatisticEvent, mBurstsTotal),
    BLFX_FIELD(VBLLINStatisticEvent, mBurstsOverrun),
    BLFX_FIELD(VBLLINStatisticEvent, mFramesSent),
    BLFX_FIELD(VBLLINStatisticEvent, mFramesReceived),
    BLFX_FIELD(VBLLINStatisticEvent, mFramesUnanswered),
};
static_assert(rows_match(layouts::lin_statistic_event, lin_statistic_event_fields));

constexpr field lin_message2_fields[] = {
    BLFX_FIELD(VBLLINMessage2, mHeader),
    BLFX_FIELD(VBLLINMessage2, mLinTimestampEvent),
    BLFX_FIELD(VBLLINMessage2, mData),
    BLFX_FIELD(VBLLINMessage2, mCRC),
    BLFX_FIELD(VBLLINMessage2, mDir),
    BLFX_FIELD(VBLLINMessage2, mSimulated),
    BLFX_FIELD(VBLLINMessage2, mIsETF),
    BLFX_FIELD(VBLLINMessage2, mETFAssocIndex),
    BLFX_FIELD(VBLLINMessage2, mETFAssocETFId),
    BLFX_FIELD(VBLLINMessage2, mFSMId),
    BLFX_FIELD(VBLLINMessage2, mFSMState),
    BLFX_FIELD(VBLLINMessage2, mReserved),
    BLFX_FIELD(VBLLINMessage2, mRespBaudrate),
    BLFX_FIELD(VBLLINMessage2, mExactHeaderBaudrate),
    BLFX_FIELD(VBLLINMessage2, mEarlyStopbitOffset),
    BLFX_FIELD(VBLLINMessage2, mEarlyStopbitOffsetResponse),
};
static_assert(rows_match(layouts::lin_message2, lin_message2_fields));

constexpr field lin_crc_error2_fields[] = {
    BLFX_FIELD(VBLLINCRCError2, mHeader),
    BLFX_FIELD(VBLLINCRCError2, mLinTimestampEvent),
    BLFX_FIELD(VBLLINCRCError2, mData),
    BLFX_FIELD(VBLLINCRCError2, mCRC),
    BLFX_FIELD(VBLLINCRCError2, mDir),
    BLFX_FIELD(VBLLINCRCError2, mFSMId),
    BLFX_FIELD(VBLLINCRCError2, mFSMState),
    BLFX_FIELD(VBLLINCRCError2, mSimulated),
    BLFX_FIELD(VBLLINCRCError2, mReserved),
    BLFX_FIELD(VBLLINCRCError2, mRespBaudrate),
    BLFX_FIELD(VBLLINCRCError2, mReserved2),
    BLFX_FIELD(VBLLINCRCError2, mExactHeaderBaudrate),
    BLFX_FIELD(VBLLINCRCError2, mEarlyStopbitOffset),
    BLFX_FIELD(VBLLINCRCError2, mEarlyStopbitOffsetResponse),
};
static_assert(rows_match(layouts::lin_crc_error2, lin_crc_error2_fields));

constexpr field lin_receive_error2_fields[] = {
    BLFX_FIELD(VBLLINReceiveError2, mHeader),
    BLFX_FIELD(VBLLINReceiveError2, mLinTimestampEvent),
    BLFX_FIELD(VBLLINReceiveError2, mData),
    BLFX_FIELD(VBLLINReceiveError2, mFSMId),
    BLFX_FIELD(VBLLINReceiveError2, mFSMState),
    BLFX_FIELD(VBLLINReceiveError2, mStateReason),
    BLFX_FIELD(VBLLINReceiveError2, mOffendingByte),
    BLFX_FIELD(VBLLINReceiveError2, mShortError),
    BLFX_FIELD(VBLLINReceiveError2, mTimeoutDuringDlcDetection),
    BLFX_FIELD(VBLLINReceiveError2, mIsETF),
    BLFX_FIELD(VBLLINReceiveError2, mHasDatabytes),
    BLFX_FIELD(VBLLINReceiveError2, mRespBaudrate),
    BLFX_FIELD(VBLLINReceiveError2, mReserved),
    BLFX_FIELD(VBLLINReceiveError2, mExactHeaderBaudrate),
    BLFX_FIELD(VBLLINReceiveError2, mEarlyStopbitOffset),
    BLFX_FIELD(VBLLINReceiveError2, mEarlyStopbitOffsetResponse),
};
static_assert(rows_match(layouts::lin_receive_error2, lin_receive_error2_fields));

constexpr field lin_send_error2_fields[] = {
    BLFX_FIELD(VBLLINSendError2, mHeader),
    BLFX_FIELD(VBLLINSendError2, mLinMsgDescrEvent),
    BLFX_FIELD(VBLLINSendError2, mEOH),
    BLFX_FIELD(VBLLINSendError2, mIsETF),
    BLFX_FIELD(VBLLINSendError2, mFSMId),
    BLFX_FIELD(VBLLINSendError2, mFSMState),
    BLFX_FIELD(VBLLINSendError2, mReserved),
    BLFX_FIELD(VBLLINSendError2, mReserved2),
    BLFX_FIELD(VBLLINSendError2, mExactHeaderBaudrate),
    BLFX_FIELD(VBLLINSendError2, mEarlyStopbitOffset),
};
static_assert(rows_match(layouts::lin_send_error2, lin_send_error2_fields));

constexpr field lin_sync_error2_fields[] = {
    BLFX_FIELD(VBLLINSyncError2, mHeader),
    BLFX_FIELD(VBLLINSyncError2, mLinSynchFieldEvent),
    BLFX_FIELD(VBLLINSyncError2, mTimeDiff),
};
static_assert(rows_match(layouts::lin_sync_error2, lin_sync_error2_fields));

constexpr field lin_wakeup_event2_fields[] = {
    BLFX_FIELD(VBLLINWakeupEvent2, mHeader),
    BLFX_FIELD(VBLLINWakeupEvent2, mLinBusEvent),
    BLFX_FIELD(VBLLINWakeupEvent2, mLengthInfo),
    BLFX_FIELD(VBLLINWakeupEvent2, mSignal),
    BLFX_FIELD(VBLLINWakeupEvent2, mExternal),
    BLFX_FIELD(VBLLINWakeupEvent2, mReserved),
};
static_assert(rows_match(layouts::lin_wakeup_event2, lin_wakeup_event2_fields));

constexpr field lin_spike_event2_fields[] = {
    BLFX_FIELD(VBLLINSpikeEvent2, mHeader),
    BLFX_FIELD(VBLLINSpikeEvent2, mLinBusEvent),
    BLFX_FIELD(VBLLINSpikeEvent2, mWidth),
    BLFX_FIELD(VBLLINSpikeEvent2, mInternal),
    BLFX_FIELD(VBLLINSpikeEvent2, mReserved),
};
static_assert(rows_match(layouts::lin_spike_event2, lin_spike_event2_fields));

constexpr field lin_long_dom_signal_event2_fields[] = {
    BLFX_FIELD(VBLLINLongDomSignalEvent2, mHeader),
    BLFX_FIELD(VBLLINLongDomSignalEvent2, mLinBusEvent),
    BLFX_FIELD(VBLLINLongDomSignalEvent2, mType),
    BLFX_FIELD(VBLLINLongDomSignalEvent2, mReserved),
    BLFX_FIELD(VBLLINLongDomSignalEvent2, mLength),
};
static_assert(rows_match(layouts::lin_long_dom_signal_event2, lin_long_dom_signal_event2_fields));

constexpr field lin_dlc_info_fields[] = {
    BLFX_FIELD(VBLLINDLCInfo, mHeader),
    BLFX_FIELD(VBLLINDLCInfo, mChannel),
    BLFX_FIELD(VBLLINDLCInfo, mID),
    BLFX_FIELD(VBLLINDLCInfo, mDLC),
};
static_assert(rows_match(layouts::lin_dlc_info, lin_dlc_info_fields));

constexpr field lin_checksum_info_fields[] = {
    BLFX_FIELD(VBLLINChecksumInfo, mHeader),
    BLFX_FIELD(VBLLINChecksumInfo, mChannel),
    BLFX_FIELD(VBLLINChecksumInfo, mID),
    BLFX_FIELD(VBLLINChecksumInfo, mChecksumModel),
};
static_assert(rows_match(layouts::lin_checksum_info, lin_checksum_info_fields));

constexpr field lin_slave_timeout_fields[] = {
    BLFX_FIELD(VBLLINSlaveTimeout, mHeader),
    BLFX_FIELD(VBLLINSlaveTimeout, mChannel),
    BLFX_FIELD(VBLLINSlaveTimeout, mSlaveID),
    BLFX_FIELD(VBLLINSlaveTimeout, mStateID),
    BLFX_FIELD(VBLLINSlaveTimeout, mFollowStateID),
};
static_assert(rows_match(layouts::lin_slave_timeout, lin_slave_timeout_fields));

constexpr field lin_scheduler_mode_change_fields[] = {
    BLFX_FIELD(VBLLINSchedulerModeChange, mHeader),
    BLFX_FIELD(VBLLINSchedulerModeChange, mChannel),
    BLFX_FIELD(VBLLINSchedulerModeChange, mOldMode),
    BLFX_FIELD(VBLLINSchedulerModeChange, mNewMode),
    BLFX_FIELD(VBLLINSchedulerModeChange, mOldSlot),
    BLFX_FIELD(VBLLINSchedulerModeChange, mNewSlot),
    BLFX_FIELD(VBLLINSchedulerModeChange, mFirstEventAfterWakeUp),
};
static_assert(rows_match(layouts::lin_scheduler_mode_change, lin_scheduler_mode_change_fields));

constexpr field lin_baudrate_event_fields[] = {
    BLFX_FIELD(VBLLINBaudrateEvent, mHeader),
    BLFX_FIELD(VBLLINBaudrateEvent, mChannel),
    BLFX_FIELD(VBLLINBaudrateEvent, mDummy),
    BLFX_FIELD(VBLLINBaudrateEvent, mBaudrate),
};
static_assert(rows_match(layouts::lin_baudrate_event, lin_baudrate_event_fields));

constexpr field lin_sleep_mode_event_fields[] = {
    BLFX_FIELD(VBLLINSleepModeEvent, mHeader),
    BLFX_FIELD(VBLLINSleepModeEvent, mChannel),
    BLFX_FIELD(VBLLINSleepModeEvent, mReason),
    BLFX_FIELD(VBLLINSleepModeEvent, mFlags),
};
static_assert(rows_match(layouts::lin_sleep_mode_event, lin_sleep_mode_event_fields));

constexpr field lin_unexpected_wakeup_fields[] = {
    BLFX_FIELD(VBLLINUnexpectedWakeup, mHeader),
    BLFX_FIELD(VBLLINUnexpectedWakeup, mLinBusEvent),
    BLFX_FIELD(VBLLINUnexpectedWakeup, mWidth),
    BLFX_FIELD(VBLLINUnexpectedWakeup, mSignal),
    BLFX_FIELD(VBLLINUnexpectedWakeup, mReserved),
};
static_assert(rows_match(layouts::lin_unexpected_wakeup, lin_unexpected_wakeup_fields));

constexpr field lin_short_or_slow_response_fields[] = {
    BLFX_FIELD(VBLLINShortOrSlowResponse, mHeader),
    BLFX_FIELD(VBLLINShortOrSlowResponse, mLinTimestampEvent),
    BLFX_FIELD(VBLLINShortOrSlowResponse, mNumberOfRespBytes),
    BLFX_FIELD(VBLLINShortOrSlowResponse, mRespBytes),
    BLFX_FIELD(VBLLINShortOrSlowResponse, mSlowResponse),
    BLFX_FIELD(VBLLINShortOrSlowResponse, mInterruptedByBreak),
    BLFX_FIELD(VBLLINShortOrSlowResponse, mReserved),
};
static_assert(rows_match(layouts::lin_short_or_slow_response, lin_short_or_slow_response_fields));

constexpr field lin_disturbance_event_fields[] = {
    BLFX_FIELD(VBLLINDisturbanceEvent, mHeader),
    BLFX_FIELD(VBLLINDisturbanceEvent, mChannel),
    BLFX_FIELD(VBLLINDisturbanceEvent, mID),
    BLFX_FIELD(VBLLINDisturbanceEvent, mDisturbingFrameID),
    BLFX_FIELD(VBLLINDisturbanceEvent, mDisturbanceType),
    BLFX_FIELD(VBLLINDisturbanceEvent, mByteIndex),
    BLFX_FIELD(VBLLINDisturbanceEvent, mBitIndex),
    BLFX_FIELD(VBLLINDisturbanceEvent, mBitOffsetInSixteenthBits),
    BLFX_FIELD(VBLLINDisturbanceEvent, mDisturbanceLengthInSixteenthBits),
};
static_assert(rows_match(layouts::lin_disturbance_event, lin_disturbance_event_fields));

constexpr field lin_short_or_slow_response2_fields[] = {
    BLFX_FIELD(VBLLINShortOrSlowResponse2, mHeader),
    BLFX_FIELD(VBLLINShortOrSlowResponse2, mLinTimestampEvent),
    BLFX_FIELD(VBLLINShortOrSlowResponse2, mNumberOfRespBytes),
    BLFX_FIELD(VBLLINShortOrSlowResponse2, mRespBytes),
    BLFX_FIELD(VBLLINShortOrSlowResponse2, mSlowResponse),
    BLFX_FIELD(VBLLINShortOrSlowResponse2, mInterruptedByBreak),
    BLFX_FIELD(VBLLINShortOrSlowResponse2, mReserved),
    BLFX_FIELD(VBLLINShortOrSlowResponse2, mExactHeaderBaudrate),
    BLFX_FIELD(VBLLINShortOrSlowResponse2, mEarlyStopbitOffset),
};
static_assert(rows_match(layouts::lin_short_or_slow_response2, lin_short_or_slow_response2_fields));

// ---------------------------------------------------------------------------
// The MOST object structures against src/types/layouts/most.inc, by position
// as above: as many listed members as rows (a member the lists leave out is
// caught by the layout tests' member counts), each at its row's 64-bit
// offset and width, a pointer exactly where the row is a pointer row, and
// each variable part's pointer. The rows name each member the document does
// not list reserved_<offset>; the header names them mDummy1 and so on, as the
// interface does. Type 32 has no rows (no member table, docs/format-notes.md
// §12.7): only the tests check it.

constexpr field most_spy_fields[] = {
    BLFX_FIELD(VBLMOSTSpy, mHeader),
    BLFX_FIELD(VBLMOSTSpy, mChannel),
    BLFX_FIELD(VBLMOSTSpy, mDir),
    BLFX_FIELD(VBLMOSTSpy, mDummy1),
    BLFX_FIELD(VBLMOSTSpy, mSourceAdr),
    BLFX_FIELD(VBLMOSTSpy, mDestAdr),
    BLFX_FIELD(VBLMOSTSpy, mMsg),
    BLFX_FIELD(VBLMOSTSpy, mDummy2),
    BLFX_FIELD(VBLMOSTSpy, mRTyp),
    BLFX_FIELD(VBLMOSTSpy, mRTypAdr),
    BLFX_FIELD(VBLMOSTSpy, mState),
    BLFX_FIELD(VBLMOSTSpy, mDummy3),
    BLFX_FIELD(VBLMOSTSpy, mAckNack),
    BLFX_FIELD(VBLMOSTSpy, mCRC),
};
static_assert(rows_match(layouts::most_spy, most_spy_fields));

constexpr field most_ctrl_fields[] = {
    BLFX_FIELD(VBLMOSTCtrl, mHeader),
    BLFX_FIELD(VBLMOSTCtrl, mChannel),
    BLFX_FIELD(VBLMOSTCtrl, mDir),
    BLFX_FIELD(VBLMOSTCtrl, mDummy1),
    BLFX_FIELD(VBLMOSTCtrl, mSourceAdr),
    BLFX_FIELD(VBLMOSTCtrl, mDestAdr),
    BLFX_FIELD(VBLMOSTCtrl, mMsg),
    BLFX_FIELD(VBLMOSTCtrl, mDummy2),
    BLFX_FIELD(VBLMOSTCtrl, mRTyp),
    BLFX_FIELD(VBLMOSTCtrl, mRTypAdr),
    BLFX_FIELD(VBLMOSTCtrl, mState),
    BLFX_FIELD(VBLMOSTCtrl, mDummy3H),
    BLFX_FIELD(VBLMOSTCtrl, mAckNack),
};
static_assert(rows_match(layouts::most_ctrl, most_ctrl_fields));

constexpr field most_light_lock_fields[] = {
    BLFX_FIELD(VBLMOSTLightLock, mHeader),
    BLFX_FIELD(VBLMOSTLightLock, mChannel),
    BLFX_FIELD(VBLMOSTLightLock, mState),
};
static_assert(rows_match(layouts::most_light_lock, most_light_lock_fields));

constexpr field most_statistic_fields[] = {
    BLFX_FIELD(VBLMOSTStatistic, mHeader),
    BLFX_FIELD(VBLMOSTStatistic, mChannel),
    BLFX_FIELD(VBLMOSTStatistic, mPktCnt),
    BLFX_FIELD(VBLMOSTStatistic, mFrmCnt),
    BLFX_FIELD(VBLMOSTStatistic, mLightCnt),
    BLFX_FIELD(VBLMOSTStatistic, mBufferLevel),
};
static_assert(rows_match(layouts::most_statistic, most_statistic_fields));

constexpr field most_hw_mode_fields[] = {
    BLFX_FIELD(VBLMOSTHWMode, mHeader),
    BLFX_FIELD(VBLMOSTHWMode, mChannel),
    BLFX_FIELD(VBLMOSTHWMode, mDummy1),
    BLFX_FIELD(VBLMOSTHWMode, mHWMode),
    BLFX_FIELD(VBLMOSTHWMode, mHWModeMask),
};
static_assert(rows_match(layouts::most_hw_mode, most_hw_mode_fields));

constexpr field most_reg_fields[] = {
    BLFX_FIELD(VBLMOSTReg, mHeader),
    BLFX_FIELD(VBLMOSTReg, mChannel),
    BLFX_FIELD(VBLMOSTReg, mSubType),
    BLFX_FIELD(VBLMOSTReg, mDummy1),
    BLFX_FIELD(VBLMOSTReg, mHandle),
    BLFX_FIELD(VBLMOSTReg, mOffset),
    BLFX_FIELD(VBLMOSTReg, mChip),
    BLFX_FIELD(VBLMOSTReg, mRegDataLen),
    BLFX_FIELD(VBLMOSTReg, mRegData),
};
static_assert(rows_match(layouts::most_reg, most_reg_fields));

constexpr field most_gen_reg_fields[] = {
    BLFX_FIELD(VBLMOSTGenReg, mHeader),
    BLFX_FIELD(VBLMOSTGenReg, mChannel),
    BLFX_FIELD(VBLMOSTGenReg, mSubType),
    BLFX_FIELD(VBLMOSTGenReg, mDummy1),
    BLFX_FIELD(VBLMOSTGenReg, mHandle),
    BLFX_FIELD(VBLMOSTGenReg, mRegId),
    BLFX_FIELD(VBLMOSTGenReg, mDummy2),
    BLFX_FIELD(VBLMOSTGenReg, mDummy3),
    BLFX_FIELD(VBLMOSTGenReg, mRegValue),
};
static_assert(rows_match(layouts::most_gen_reg, most_gen_reg_fields));

constexpr field most_net_state_fields[] = {
    BLFX_FIELD(VBLMOSTNetState, mHeader),
    BLFX_FIELD(VBLMOSTNetState, mChannel),
    BLFX_FIELD(VBLMOSTNetState, mStateNew),
    BLFX_FIELD(VBLMOSTNetState, mStateOld),
    BLFX_FIELD(VBLMOSTNetState, mDummy1),
};
static_assert(rows_match(layouts::most_net_state, most_net_state_fields));

constexpr field most_data_lost_fields[] = {
    BLFX_FIELD(VBLMOSTDataLost, mHeader),
    BLFX_FIELD(VBLMOSTDataLost, mChannel),
    BLFX_FIELD(VBLMOSTDataLost, mDummy1),
    BLFX_FIELD(VBLMOSTDataLost, mInfo),
    BLFX_FIELD(VBLMOSTDataLost, mLostMsgsCtrl),
    BLFX_FIELD(VBLMOSTDataLost, mLostMsgsAsync),
    BLFX_FIELD(VBLMOSTDataLost, mLastGoodTimeStampNS),
    BLFX_FIELD(VBLMOSTDataLost, mNextGoodTimeStampNS),
};
static_assert(rows_match(layouts::most_data_lost, most_data_lost_fields));

constexpr field most_trigger_fields[] = {
    BLFX_FIELD(VBLMOSTTrigger, mHeader),
    BLFX_FIELD(VBLMOSTTrigger, mChannel),
    BLFX_FIELD(VBLMOSTTrigger, mDummy1),
    BLFX_FIELD(VBLMOSTTrigger, mMode),
    BLFX_FIELD(VBLMOSTTrigger, mHW),
    BLFX_FIELD(VBLMOSTTrigger, mPreviousTriggerValue),
    BLFX_FIELD(VBLMOSTTrigger, mCurrentTriggerValue),
};
static_assert(rows_match(layouts::most_trigger, most_trigger_fields));

constexpr field most_statistic_ex_fields[] = {
    BLFX_FIELD(VBLMOSTStatisticEx, mHeader),
    BLFX_FIELD(VBLMOSTStatisticEx, mChannel),
    BLFX_FIELD(VBLMOSTStatisticEx, mDummy1),
    BLFX_FIELD(VBLMOSTStatisticEx, mCodingErrors),
    BLFX_FIELD(VBLMOSTStatisticEx, mFrameCounter),
};
static_assert(rows_match(layouts::most_statistic_ex, most_statistic_ex_fields));

constexpr field most_tx_light_fields[] = {
    BLFX_FIELD(VBLMOSTTxLight, mHeader),
    BLFX_FIELD(VBLMOSTTxLight, mChannel),
    BLFX_FIELD(VBLMOSTTxLight, mState),
};
static_assert(rows_match(layouts::most_tx_light, most_tx_light_fields));

constexpr field most_stress_fields[] = {
    BLFX_FIELD(VBLMOSTStress, mHeader),
    BLFX_FIELD(VBLMOSTStress, mChannel),
    BLFX_FIELD(VBLMOSTStress, mState),
    BLFX_FIELD(VBLMOSTStress, mMode),
    BLFX_FIELD(VBLMOSTStress, mDummy1),
};
static_assert(rows_match(layouts::most_stress, most_stress_fields));

constexpr field most_system_event_fields[] = {
    BLFX_FIELD(VBLMOSTSystemEvent, mHeader),
    BLFX_FIELD(VBLMOSTSystemEvent, mChannel),
    BLFX_FIELD(VBLMOSTSystemEvent, mId),
    BLFX_FIELD(VBLMOSTSystemEvent, mValue),
    BLFX_FIELD(VBLMOSTSystemEvent, mValueOld),
};
static_assert(rows_match(layouts::most_system_event, most_system_event_fields));

constexpr field most_ecl_fields[] = {
    BLFX_FIELD(VBLMOSTEcl, mHeader),
    BLFX_FIELD(VBLMOSTEcl, mChannel),
    BLFX_FIELD(VBLMOSTEcl, mMode),
    BLFX_FIELD(VBLMOSTEcl, mEclState),
    BLFX_FIELD(VBLMOSTEcl, mDummy2),
};
static_assert(rows_match(layouts::most_ecl, most_ecl_fields));

// The variable-length objects: also each part's pointer.

// Type 32 has no typed form; its rows serve the C interface's write.
constexpr field most_pkt_fields[] = {
    BLFX_FIELD(VBLMOSTPkt, mHeader),
    BLFX_FIELD(VBLMOSTPkt, mChannel),
    BLFX_FIELD(VBLMOSTPkt, mDir),
    BLFX_FIELD(VBLMOSTPkt, mDummy1),
    BLFX_FIELD(VBLMOSTPkt, mSourceAdr),
    BLFX_FIELD(VBLMOSTPkt, mDestAdr),
    BLFX_FIELD(VBLMOSTPkt, mArbitration),
    BLFX_FIELD(VBLMOSTPkt, mTimeRes),
    BLFX_FIELD(VBLMOSTPkt, mQuadsToFollow),
    BLFX_FIELD(VBLMOSTPkt, mCRC),
    BLFX_FIELD(VBLMOSTPkt, mPriority),
    BLFX_FIELD(VBLMOSTPkt, mTransferType),
    BLFX_FIELD(VBLMOSTPkt, mState),
    BLFX_FIELD(VBLMOSTPkt, mPktDataLength),
    BLFX_FIELD(VBLMOSTPkt, mPktData),
};
static_assert(rows_match(layouts::most_pkt, most_pkt_fields));
constexpr std::size_t most_pkt_pointers[] = {offsetof(VBLMOSTPkt, mPktData)};
static_assert(parts_match(layouts::most_pkt_parts, most_pkt_pointers));

constexpr field most_pkt2_fields[] = {
    BLFX_FIELD(VBLMOSTPkt2, mHeader),
    BLFX_FIELD(VBLMOSTPkt2, mChannel),
    BLFX_FIELD(VBLMOSTPkt2, mDir),
    BLFX_FIELD(VBLMOSTPkt2, mDummy1),
    BLFX_FIELD(VBLMOSTPkt2, mSourceAdr),
    BLFX_FIELD(VBLMOSTPkt2, mDestAdr),
    BLFX_FIELD(VBLMOSTPkt2, mArbitration),
    BLFX_FIELD(VBLMOSTPkt2, mTimeRes),
    BLFX_FIELD(VBLMOSTPkt2, mQuadsToFollow),
    BLFX_FIELD(VBLMOSTPkt2, mCRC),
    BLFX_FIELD(VBLMOSTPkt2, mPriority),
    BLFX_FIELD(VBLMOSTPkt2, mTransferType),
    BLFX_FIELD(VBLMOSTPkt2, mState),
    BLFX_FIELD(VBLMOSTPkt2, mPktDataLength),
    BLFX_FIELD(VBLMOSTPkt2, mPktData),
};
static_assert(rows_match(layouts::most_pkt2, most_pkt2_fields));
constexpr std::size_t most_pkt2_pointers[] = {offsetof(VBLMOSTPkt2, mPktData)};
static_assert(parts_match(layouts::most_pkt2_parts, most_pkt2_pointers));

constexpr field most_alloc_tab_fields[] = {
    BLFX_FIELD(VBLMOSTAllocTab, mHeader),
    BLFX_FIELD(VBLMOSTAllocTab, mChannel),
    BLFX_FIELD(VBLMOSTAllocTab, mLength),
    BLFX_FIELD(VBLMOSTAllocTab, mTableData),
};
static_assert(rows_match(layouts::most_alloc_tab, most_alloc_tab_fields));
constexpr std::size_t most_alloc_tab_pointers[] = {offsetof(VBLMOSTAllocTab, mTableData)};
static_assert(parts_match(layouts::most_alloc_tab_parts, most_alloc_tab_pointers));

constexpr field most150_message_fields[] = {
    BLFX_FIELD(VBLMOST150Message, mHeader),
    BLFX_FIELD(VBLMOST150Message, mChannel),
    BLFX_FIELD(VBLMOST150Message, mDir),
    BLFX_FIELD(VBLMOST150Message, mDummy1),
    BLFX_FIELD(VBLMOST150Message, mSourceAdr),
    BLFX_FIELD(VBLMOST150Message, mDestAdr),
    BLFX_FIELD(VBLMOST150Message, mTransferType),
    BLFX_FIELD(VBLMOST150Message, mState),
    BLFX_FIELD(VBLMOST150Message, mAckNack),
    BLFX_FIELD(VBLMOST150Message, mDummy2),
    BLFX_FIELD(VBLMOST150Message, mCRC),
    BLFX_FIELD(VBLMOST150Message, mPAck),
    BLFX_FIELD(VBLMOST150Message, mCAck),
    BLFX_FIELD(VBLMOST150Message, mPriority),
    BLFX_FIELD(VBLMOST150Message, mPIndex),
    BLFX_FIELD(VBLMOST150Message, mMsgLen),
    BLFX_FIELD(VBLMOST150Message, mMsg),
};
static_assert(rows_match(layouts::most150_message, most150_message_fields));
constexpr std::size_t most150_message_pointers[] = {offsetof(VBLMOST150Message, mMsg)};
static_assert(parts_match(layouts::most150_message_parts, most150_message_pointers));

constexpr field most150_pkt_fields[] = {
    BLFX_FIELD(VBLMOST150Pkt, mHeader),
    BLFX_FIELD(VBLMOST150Pkt, mChannel),
    BLFX_FIELD(VBLMOST150Pkt, mDir),
    BLFX_FIELD(VBLMOST150Pkt, mDummy1),
    BLFX_FIELD(VBLMOST150Pkt, mSourceAdr),
    BLFX_FIELD(VBLMOST150Pkt, mDestAdr),
    BLFX_FIELD(VBLMOST150Pkt, mTransferType),
    BLFX_FIELD(VBLMOST150Pkt, mState),
    BLFX_FIELD(VBLMOST150Pkt, mAckNack),
    BLFX_FIELD(VBLMOST150Pkt, mDummy2),
    BLFX_FIELD(VBLMOST150Pkt, mCRC),
    BLFX_FIELD(VBLMOST150Pkt, mPAck),
    BLFX_FIELD(VBLMOST150Pkt, mCAck),
    BLFX_FIELD(VBLMOST150Pkt, mPriority),
    BLFX_FIELD(VBLMOST150Pkt, mPIndex),
    BLFX_FIELD(VBLMOST150Pkt, mPktDataLength),
    BLFX_FIELD(VBLMOST150Pkt, mPktData),
};
static_assert(rows_match(layouts::most150_pkt, most150_pkt_fields));
constexpr std::size_t most150_pkt_pointers[] = {offsetof(VBLMOST150Pkt, mPktData)};
static_assert(parts_match(layouts::most150_pkt_parts, most150_pkt_pointers));

constexpr field most_ethernet_pkt_fields[] = {
    BLFX_FIELD(VBLMOSTEthernetPkt, mHeader),
    BLFX_FIELD(VBLMOSTEthernetPkt, mChannel),
    BLFX_FIELD(VBLMOSTEthernetPkt, mDir),
    BLFX_FIELD(VBLMOSTEthernetPkt, mDummy1),
    BLFX_FIELD(VBLMOSTEthernetPkt, mSourceMacAdr),
    BLFX_FIELD(VBLMOSTEthernetPkt, mDestMacAdr),
    BLFX_FIELD(VBLMOSTEthernetPkt, mTransferType),
    BLFX_FIELD(VBLMOSTEthernetPkt, mState),
    BLFX_FIELD(VBLMOSTEthernetPkt, mAckNack),
    BLFX_FIELD(VBLMOSTEthernetPkt, mDummy2),
    BLFX_FIELD(VBLMOSTEthernetPkt, mCRC),
    BLFX_FIELD(VBLMOSTEthernetPkt, mPAck),
    BLFX_FIELD(VBLMOSTEthernetPkt, mCAck),
    BLFX_FIELD(VBLMOSTEthernetPkt, mDummy3),
    BLFX_FIELD(VBLMOSTEthernetPkt, mPktDataLength),
    BLFX_FIELD(VBLMOSTEthernetPkt, mPktData),
};
static_assert(rows_match(layouts::most_ethernet_pkt, most_ethernet_pkt_fields));
constexpr std::size_t most_ethernet_pkt_pointers[] = {offsetof(VBLMOSTEthernetPkt, mPktData)};
static_assert(parts_match(layouts::most_ethernet_pkt_parts, most_ethernet_pkt_pointers));

constexpr field most150_message_fragment_fields[] = {
    BLFX_FIELD(VBLMOST150MessageFragment, mHeader),
    BLFX_FIELD(VBLMOST150MessageFragment, mChannel),
    BLFX_FIELD(VBLMOST150MessageFragment, mDummy1),
    BLFX_FIELD(VBLMOST150MessageFragment, mAckNack),
    BLFX_FIELD(VBLMOST150MessageFragment, mValidMask),
    BLFX_FIELD(VBLMOST150MessageFragment, mSourceAdr),
    BLFX_FIELD(VBLMOST150MessageFragment, mDestAdr),
    BLFX_FIELD(VBLMOST150MessageFragment, mPAck),
    BLFX_FIELD(VBLMOST150MessageFragment, mCAck),
    BLFX_FIELD(VBLMOST150MessageFragment, mPriority),
    BLFX_FIELD(VBLMOST150MessageFragment, mPIndex),
    BLFX_FIELD(VBLMOST150MessageFragment, mCRC),
    BLFX_FIELD(VBLMOST150MessageFragment, mDataLen),
    BLFX_FIELD(VBLMOST150MessageFragment, mDataLenAnnounced),
    BLFX_FIELD(VBLMOST150MessageFragment, mFirstDataLen),
    BLFX_FIELD(VBLMOST150MessageFragment, mFirstData),
};
static_assert(rows_match(layouts::most150_message_fragment, most150_message_fragment_fields));
constexpr std::size_t most150_message_fragment_pointers[] = {offsetof(VBLMOST150MessageFragment, mFirstData)};
static_assert(parts_match(layouts::most150_message_fragment_parts, most150_message_fragment_pointers));

constexpr field most150_pkt_fragment_fields[] = {
    BLFX_FIELD(VBLMOST150PktFragment, mHeader),
    BLFX_FIELD(VBLMOST150PktFragment, mChannel),
    BLFX_FIELD(VBLMOST150PktFragment, mDummy1),
    BLFX_FIELD(VBLMOST150PktFragment, mAckNack),
    BLFX_FIELD(VBLMOST150PktFragment, mValidMask),
    BLFX_FIELD(VBLMOST150PktFragment, mSourceAdr),
    BLFX_FIELD(VBLMOST150PktFragment, mDestAdr),
    BLFX_FIELD(VBLMOST150PktFragment, mPAck),
    BLFX_FIELD(VBLMOST150PktFragment, mCAck),
    BLFX_FIELD(VBLMOST150PktFragment, mPriority),
    BLFX_FIELD(VBLMOST150PktFragment, mPIndex),
    BLFX_FIELD(VBLMOST150PktFragment, mCRC),
    BLFX_FIELD(VBLMOST150PktFragment, mDataLen),
    BLFX_FIELD(VBLMOST150PktFragment, mDataLenAnnounced),
    BLFX_FIELD(VBLMOST150PktFragment, mFirstDataLen),
    BLFX_FIELD(VBLMOST150PktFragment, mFirstData),
};
static_assert(rows_match(layouts::most150_pkt_fragment, most150_pkt_fragment_fields));
constexpr std::size_t most150_pkt_fragment_pointers[] = {offsetof(VBLMOST150PktFragment, mFirstData)};
static_assert(parts_match(layouts::most150_pkt_fragment_parts, most150_pkt_fragment_pointers));

constexpr field most_ethernet_pkt_fragment_fields[] = {
    BLFX_FIELD(VBLMOSTEthernetPktFragment, mHeader),
    BLFX_FIELD(VBLMOSTEthernetPktFragment, mChannel),
    BLFX_FIELD(VBLMOSTEthernetPktFragment, mDummy1),
    BLFX_FIELD(VBLMOSTEthernetPktFragment, mAckNack),
    BLFX_FIELD(VBLMOSTEthernetPktFragment, mValidMask),
    BLFX_FIELD(VBLMOSTEthernetPktFragment, mSourceMacAdr),
    BLFX_FIELD(VBLMOSTEthernetPktFragment, mDestMacAdr),
    BLFX_FIELD(VBLMOSTEthernetPktFragment, mPAck),
    BLFX_FIELD(VBLMOSTEthernetPktFragment, mCAck),
    BLFX_FIELD(VBLMOSTEthernetPktFragment, mDummy2),
    BLFX_FIELD(VBLMOSTEthernetPktFragment, mCRC),
    BLFX_FIELD(VBLMOSTEthernetPktFragment, mDataLen),
    BLFX_FIELD(VBLMOSTEthernetPktFragment, mDataLenAnnounced),
    BLFX_FIELD(VBLMOSTEthernetPktFragment, mFirstDataLen),
    BLFX_FIELD(VBLMOSTEthernetPktFragment, mFirstData),
};
static_assert(rows_match(layouts::most_ethernet_pkt_fragment, most_ethernet_pkt_fragment_fields));
constexpr std::size_t most_ethernet_pkt_fragment_pointers[] = {offsetof(VBLMOSTEthernetPktFragment, mFirstData)};
static_assert(parts_match(layouts::most_ethernet_pkt_fragment_parts, most_ethernet_pkt_fragment_pointers));

constexpr field most150_alloc_tab_fields[] = {
    BLFX_FIELD(VBLMOST150AllocTab, mHeader),
    BLFX_FIELD(VBLMOST150AllocTab, mChannel),
    BLFX_FIELD(VBLMOST150AllocTab, mEventModeFlags),
    BLFX_FIELD(VBLMOST150AllocTab, mFreeBytes),
    BLFX_FIELD(VBLMOST150AllocTab, mLength),
    BLFX_FIELD(VBLMOST150AllocTab, mTableData),
};
static_assert(rows_match(layouts::most150_alloc_tab, most150_alloc_tab_fields));
constexpr std::size_t most150_alloc_tab_pointers[] = {offsetof(VBLMOST150AllocTab, mTableData)};
static_assert(parts_match(layouts::most150_alloc_tab_parts, most150_alloc_tab_pointers));

constexpr field most50_message_fields[] = {
    BLFX_FIELD(VBLMOST50Message, mHeader),
    BLFX_FIELD(VBLMOST50Message, mChannel),
    BLFX_FIELD(VBLMOST50Message, mDir),
    BLFX_FIELD(VBLMOST50Message, mDummy1),
    BLFX_FIELD(VBLMOST50Message, mSourceAdr),
    BLFX_FIELD(VBLMOST50Message, mDestAdr),
    BLFX_FIELD(VBLMOST50Message, mTransferType),
    BLFX_FIELD(VBLMOST50Message, mState),
    BLFX_FIELD(VBLMOST50Message, mAckNack),
    BLFX_FIELD(VBLMOST50Message, mDummy2),
    BLFX_FIELD(VBLMOST50Message, mCRC),
    BLFX_FIELD(VBLMOST50Message, mDummy3),
    BLFX_FIELD(VBLMOST50Message, mDummy4),
    BLFX_FIELD(VBLMOST50Message, mPriority),
    BLFX_FIELD(VBLMOST50Message, mDummy5),
    BLFX_FIELD(VBLMOST50Message, mMsgLen),
    BLFX_FIELD(VBLMOST50Message, mMsg),
};
static_assert(rows_match(layouts::most50_message, most50_message_fields));
constexpr std::size_t most50_message_pointers[] = {offsetof(VBLMOST50Message, mMsg)};
static_assert(parts_match(layouts::most50_message_parts, most50_message_pointers));

constexpr field most50_pkt_fields[] = {
    BLFX_FIELD(VBLMOST50Pkt, mHeader),
    BLFX_FIELD(VBLMOST50Pkt, mChannel),
    BLFX_FIELD(VBLMOST50Pkt, mDir),
    BLFX_FIELD(VBLMOST50Pkt, mDummy1),
    BLFX_FIELD(VBLMOST50Pkt, mSourceAdr),
    BLFX_FIELD(VBLMOST50Pkt, mDestAdr),
    BLFX_FIELD(VBLMOST50Pkt, mTransferType),
    BLFX_FIELD(VBLMOST50Pkt, mState),
    BLFX_FIELD(VBLMOST50Pkt, mAckNack),
    BLFX_FIELD(VBLMOST50Pkt, mDummy2),
    BLFX_FIELD(VBLMOST50Pkt, mCRC),
    BLFX_FIELD(VBLMOST50Pkt, mDummy3),
    BLFX_FIELD(VBLMOST50Pkt, mDummy4),
    BLFX_FIELD(VBLMOST50Pkt, mPriority),
    BLFX_FIELD(VBLMOST50Pkt, mDummy5),
    BLFX_FIELD(VBLMOST50Pkt, mPktDataLength),
    BLFX_FIELD(VBLMOST50Pkt, mPktData),
};
static_assert(rows_match(layouts::most50_pkt, most50_pkt_fields));
constexpr std::size_t most50_pkt_pointers[] = {offsetof(VBLMOST50Pkt, mPktData)};
static_assert(parts_match(layouts::most50_pkt_parts, most50_pkt_pointers));

// ---------------------------------------------------------------------------
// The TPDiag object structure against src/types/layouts/tpdiag.inc, by
// position as above (as many listed members as rows), and its three
// qualifier pointers in the parts' order.

constexpr field diag_request_interpretation_fields[] = {
    BLFX_FIELD(VBLDiagRequestInterpretation, mHeader),
    BLFX_FIELD(VBLDiagRequestInterpretation, mDiagDescriptionHandle),
    BLFX_FIELD(VBLDiagRequestInterpretation, mDiagVariantHandle),
    BLFX_FIELD(VBLDiagRequestInterpretation, mDiagServiceHandle),
    BLFX_FIELD(VBLDiagRequestInterpretation, mEcuQualifierLength),
    BLFX_FIELD(VBLDiagRequestInterpretation, mVariantQualifierLength),
    BLFX_FIELD(VBLDiagRequestInterpretation, mServiceQualifierLength),
    BLFX_FIELD(VBLDiagRequestInterpretation, mEcuQualifier),
    BLFX_FIELD(VBLDiagRequestInterpretation, mVariantQualifier),
    BLFX_FIELD(VBLDiagRequestInterpretation, mServiceQualifier),
};
static_assert(rows_match(layouts::diag_request_interpretation, diag_request_interpretation_fields));
constexpr std::size_t diag_request_interpretation_pointers[] = {
    offsetof(VBLDiagRequestInterpretation, mEcuQualifier),
    offsetof(VBLDiagRequestInterpretation, mVariantQualifier),
    offsetof(VBLDiagRequestInterpretation, mServiceQualifier)};
static_assert(parts_match(layouts::diag_request_interpretation_parts, diag_request_interpretation_pointers));
#undef BLFX_FIELD

}  // namespace
}  // namespace blfx::detail
