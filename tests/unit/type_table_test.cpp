// The object type table (docs/format-notes.md §7, §9, §10, §11). The table
// below is written by hand from the format notes and the published
// documents' object list, independently of src/types/type_table.cpp: a
// wrong row there makes a test here fail.
#include "format/inner_padding.hpp"
#include "types/type_table.hpp"

#include <blfx/object_type.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <random>
#include <string_view>
#include <vector>

namespace {

using blfx::object_type;
using blfx::detail::layout_kind;

struct hand_row {
  object_type type;           // the enumerator (its number is checked too)
  std::uint32_t number;
  std::string_view name;      // the documents' object name
  std::uint16_t hv, hs;       // header version and size
  std::uint32_t disk;         // disk fixed size / variable-part start
  std::uint32_t m64, m32;     // C structure sizes
  char pad;                   // 'P' padded, '-' not
  char kind;                  // F fixed, V variable, D CAN FD 64, N no layout, T tail index, C container,
                              // U undocumented (padding only)
  int parts;                  // variable parts
  std::string_view evidence;
};

// clang-format off
const std::vector<hand_row> hand = {
  {object_type::can_message, 1, "VBLCANMessage", 1, 32, 48, 48, 48, '-', 'F', 0, "C"},
  {object_type::can_error_frame, 2, "VBLCANErrorFrame", 1, 32, 40, 40, 40, '-', 'F', 0, "C"},
  {object_type::can_overload_frame, 3, "VBLCANOverloadFrame", 1, 32, 40, 40, 40, '-', 'F', 0, "C"},
  {object_type::can_driver_statistic, 4, "VBLCANDriverStatistic", 1, 32, 64, 64, 64, '-', 'F', 0, "C, L"},
  {object_type::app_trigger, 5, "VBLAppTrigger", 1, 32, 56, 56, 56, '-', 'F', 0, "C"},
  {object_type::env_integer, 6, "VBLEnvironmentVariable", 1, 32, 48, 56, 48, 'P', 'V', 2, "W, R"},
  {object_type::env_double, 7, "VBLEnvironmentVariable", 1, 32, 48, 56, 48, 'P', 'V', 2, "W, R"},
  {object_type::env_string, 8, "VBLEnvironmentVariable", 1, 32, 48, 56, 48, 'P', 'V', 2, "W, R"},
  {object_type::env_data, 9, "VBLEnvironmentVariable", 1, 32, 48, 56, 48, 'P', 'V', 2, "W, R"},
  {object_type::log_container, 10, "", 1, 16, 32, 0, 0, '-', 'C', 0, "W, L"},
  {object_type::lin_message, 11, "VBLLINMessage", 1, 32, 56, 56, 56, '-', 'F', 0, "C"},
  {object_type::lin_crc_error, 12, "VBLLINCRCError", 1, 32, 56, 56, 56, '-', 'F', 0, "C"},
  {object_type::lin_dlc_info, 13, "VBLLINDLCInfo", 1, 32, 40, 40, 40, '-', 'F', 0, "C"},
  {object_type::lin_receive_error, 14, "VBLLINReceiveError", 1, 32, 48, 48, 48, '-', 'F', 0, "C"},
  {object_type::lin_send_error, 15, "VBLLINSendError", 1, 32, 40, 40, 40, '-', 'F', 0, "C"},
  {object_type::lin_slave_timeout, 16, "VBLLINSlaveTimeout", 1, 32, 40, 40, 40, '-', 'F', 0, "C"},
  {object_type::lin_scheduler_mode_change, 17, "VBLLINSchedulerModeChange", 1, 32, 40, 40, 40, '-', 'F', 0, "C"},
  {object_type::lin_sync_error, 18, "VBLLINSyncError", 1, 32, 48, 48, 48, '-', 'F', 0, "C"},
  {object_type::lin_baudrate_event, 19, "VBLLINBaudrateEvent", 1, 32, 40, 40, 40, '-', 'F', 0, "C"},
  {object_type::lin_sleep_mode_event, 20, "VBLLINSleepModeEvent", 1, 32, 40, 40, 40, '-', 'F', 0, "C"},
  {object_type::lin_wakeup_event, 21, "VBLLINWakeupEvent", 1, 32, 40, 40, 40, '-', 'F', 0, "C"},
  {object_type::most_spy, 22, "VBLMOSTSpy", 1, 32, 72, 72, 72, '-', 'F', 0, "C"},
  {object_type::most_ctrl, 23, "VBLMOSTCtrl", 1, 32, 72, 72, 72, '-', 'F', 0, "C"},
  {object_type::most_light_lock, 24, "VBLMOSTLightLock", 1, 32, 40, 40, 40, '-', 'F', 0, "C"},
  {object_type::most_statistic, 25, "VBLMOSTStatistic", 1, 32, 48, 48, 48, '-', 'F', 0, "C"},
  {object_type::flexray_data, 29, "VBLFLEXRAYData", 1, 32, 56, 56, 56, '-', 'N', 0, "C"},
  {object_type::flexray_sync, 30, "VBLFLEXRAYSync", 1, 32, 56, 56, 56, '-', 'N', 0, "C"},
  {object_type::can_driver_error, 31, "VBLCANDriverError", 1, 32, 40, 40, 40, '-', 'F', 0, "C, L"},
  {object_type::most_pkt, 32, "VBLMOSTPkt", 1, 32, 64, 72, 64, 'P', 'N', 1, "W, R"},
  {object_type::most_pkt2, 33, "VBLMOSTPkt2", 2, 40, 72, 80, 72, 'P', 'V', 1, "W, R"},
  {object_type::most_hw_mode, 34, "VBLMOSTHWMode", 2, 40, 48, 48, 48, '-', 'F', 0, "C"},
  {object_type::most_reg, 35, "VBLMOSTReg", 2, 40, 72, 72, 72, '-', 'F', 0, "C"},
  {object_type::most_gen_reg, 36, "VBLMOSTGenReg", 2, 40, 64, 64, 64, '-', 'F', 0, "C"},
  {object_type::most_net_state, 37, "VBLMOSTNetState", 2, 40, 48, 48, 48, '-', 'F', 0, "C"},
  {object_type::most_data_lost, 38, "VBLMOSTDataLost", 2, 40, 72, 72, 72, '-', 'F', 0, "C"},
  {object_type::most_trigger, 39, "VBLMOSTTrigger", 2, 40, 56, 56, 56, '-', 'F', 0, "C"},
  {object_type::flexray_v6_start_cycle_event, 40, "VBLFLEXRAYV6StartCycleEvent", 1, 32, 56, 56, 56, '-', 'F', 0, "C"},
  {object_type::flexray_v6_message, 41, "VBLFLEXRAYV6Message", 1, 32, 128, 128, 128, '-', 'F', 0, "C"},
  {object_type::lin_checksum_info, 42, "VBLLINChecksumInfo", 1, 32, 40, 40, 40, '-', 'F', 0, "C"},
  {object_type::lin_spike_event, 43, "VBLLINSpikeEvent", 1, 32, 40, 40, 40, '-', 'F', 0, "C"},
  {object_type::can_driver_hw_sync, 44, "VBLCANDriverHwSync", 1, 32, 40, 40, 40, '-', 'F', 0, "C"},
  {object_type::flexray_status_event, 45, "VBLFLEXRAYStatusEvent", 1, 32, 80, 80, 80, '-', 'N', 0, "C"},
  {object_type::gps_event, 46, "VBLGPSEvent", 1, 32, 80, 80, 80, '-', 'F', 0, "C"},
  {object_type::flexray_vfr_error, 47, "VBLFLEXRAYVFrError", 1, 32, 72, 72, 72, '-', 'F', 0, "C"},
  {object_type::flexray_vfr_status, 48, "VBLFLEXRAYVFrStatus", 1, 32, 104, 104, 104, '-', 'F', 0, "C"},
  {object_type::flexray_vfr_start_cycle, 49, "VBLFLEXRAYVFrStartCycle", 1, 32, 96, 96, 96, '-', 'F', 0, "C"},
  {object_type::flexray_vfr_receive_msg, 50, "VBLFLEXRAYVFrReceiveMsg", 1, 32, 336, 336, 336, '-', 'F', 0, "C"},
  {object_type::lin_statistic_event, 54, "VBLLINStatisticEvent", 1, 32, 72, 72, 72, '-', 'F', 0, "C"},
  {object_type::lin_message2, 57, "VBLLINMessage2", 1, 32, 184, 184, 184, '-', 'F', 0, "C"},
  {object_type::lin_send_error2, 58, "VBLLINSendError2", 1, 32, 104, 104, 104, '-', 'F', 0, "C"},
  {object_type::lin_sync_error2, 59, "VBLLINSyncError2", 1, 32, 72, 72, 72, '-', 'F', 0, "C"},
  {object_type::lin_crc_error2, 60, "VBLLINCRCError2", 1, 32, 184, 184, 184, '-', 'F', 0, "C"},
  {object_type::lin_receive_error2, 61, "VBLLINReceiveError2", 1, 32, 184, 184, 184, '-', 'F', 0, "C"},
  {object_type::lin_wakeup_event2, 62, "VBLLINWakeupEvent2", 1, 32, 56, 56, 56, '-', 'F', 0, "C"},
  {object_type::lin_spike_event2, 63, "VBLLINSpikeEvent2", 1, 32, 56, 56, 56, '-', 'F', 0, "C"},
  {object_type::lin_long_dom_signal_event, 64, "VBLLINLongDomSignalEvent", 1, 32, 56, 56, 56, '-', 'F', 0, "C"},
  {object_type::app_text, 65, "VBLAppText", 1, 32, 48, 56, 48, 'P', 'V', 1, "W, R, L"},
  {object_type::flexray_vfr_receive_msg_ex, 66, "VBLFLEXRAYVFrReceiveMsgEx", 1, 32, 376, 376, 376, '-', 'F', 0, "C"},
  {object_type::most_statistic_ex, 67, "VBLMOSTStatisticEx", 2, 40, 56, 56, 56, '-', 'F', 0, "C"},
  {object_type::most_tx_light, 68, "VBLMOSTTxLight", 2, 40, 48, 48, 48, '-', 'F', 0, "C"},
  {object_type::most_alloc_tab, 69, "VBLMOSTAllocTab", 2, 40, 48, 56, 48, 'P', 'V', 1, "W, R"},
  {object_type::most_stress, 70, "VBLMOSTStress", 2, 40, 48, 48, 48, '-', 'F', 0, "C"},
  {object_type::ethernet_frame, 71, "VBLEthernetFrame", 1, 32, 64, 64, 64, 'P', 'V', 1, "W, R, L"},
  {object_type::system_variable, 72, "VBLSystemVariable", 1, 32, 64, 72, 64, 'P', 'V', 2, "W, R, L"},
  {object_type::can_error_frame_ext, 73, "VBLCANErrorFrameExt", 1, 32, 64, 64, 64, '-', 'F', 0, "C"},
  {object_type::can_driver_error_ext, 74, "VBLCANDriverErrorExt", 1, 32, 64, 64, 64, '-', 'F', 0, "C"},
  {object_type::lin_long_dom_signal_event2, 75, "VBLLINLongDomSignalEvent2", 1, 32, 64, 64, 64, '-', 'F', 0, "C"},
  {object_type::most150_message, 76, "VBLMOST150Message", 2, 40, 72, 80, 72, 'P', 'V', 1, "W, R"},
  {object_type::most150_pkt, 77, "VBLMOST150Pkt", 2, 40, 72, 80, 72, 'P', 'V', 1, "W, R"},
  {object_type::most_ethernet_pkt, 78, "VBLMOSTEthernetPkt", 2, 40, 88, 88, 88, 'P', 'V', 1, "W, R"},
  {object_type::most150_message_fragment, 79, "VBLMOST150MessageFragment", 2, 40, 80, 88, 80, 'P', 'V', 1, "W, R"},
  {object_type::most150_pkt_fragment, 80, "VBLMOST150PktFragment", 2, 40, 80, 88, 80, 'P', 'V', 1, "W, R"},
  {object_type::most_ethernet_pkt_fragment, 81, "VBLMOSTEthernetPktFragment", 2, 40, 88, 96, 88, 'P', 'V', 1, "W, R"},
  {object_type::most_system_event, 82, "VBLMOSTSystemEvent", 2, 40, 56, 56, 56, '-', 'F', 0, "C"},
  {object_type::most150_alloc_tab, 83, "VBLMOST150AllocTab", 2, 40, 56, 56, 56, 'P', 'V', 1, "W, R"},
  {object_type::most50_message, 84, "VBLMOST50Message", 2, 40, 72, 80, 72, 'P', 'V', 1, "W, R"},
  {object_type::most50_pkt, 85, "VBLMOST50Pkt", 2, 40, 72, 80, 72, 'P', 'V', 1, "W, R"},
  {object_type::can_message2, 86, "VBLCANMessage2", 1, 32, 56, 56, 56, '-', 'F', 0, "C"},
  {object_type::lin_unexpected_wakeup, 87, "VBLLINUnexpectedWakeup", 1, 32, 64, 64, 64, '-', 'F', 0, "C"},
  {object_type::lin_short_or_slow_response, 88, "VBLLINShortOrSlowResponse", 1, 32, 160, 160, 160, '-', 'F', 0, "C"},
  {object_type::lin_disturbance_event, 89, "VBLLINDisturbanceEvent", 1, 32, 56, 56, 56, '-', 'F', 0, "C"},
  {static_cast<object_type>(90), 90, "", 0, 0, 0, 0, 0, 'P', 'U', 0, ""},
  {object_type::event_comment, 92, "VBLEventComment", 1, 32, 48, 48, 48, 'P', 'V', 1, "W, R"},
  {object_type::wlan_frame, 93, "VBLWlanFrame", 1, 32, 48, 56, 48, 'P', 'V', 1, "W, R"},
  {object_type::wlan_statistic, 94, "VBLWlanStatistic", 1, 32, 64, 64, 64, '-', 'F', 0, "C"},
  {object_type::most_ecl, 95, "VBLMOSTEcl", 2, 40, 48, 48, 48, '-', 'F', 0, "C"},
  {object_type::global_marker, 96, "VBLGlobalMarker", 1, 32, 72, 88, 72, 'P', 'V', 3, "W, R"},
  {object_type::afdx_frame, 97, "VBLAfdxFrame", 1, 32, 72, 80, 72, 'P', 'V', 1, "W, R"},
  {object_type::afdx_statistic, 98, "VBLAfdxStatistic", 1, 32, 88, 88, 88, '-', 'F', 0, "C"},
  {object_type::can_fd_message, 100, "VBLCANFDMessage", 1, 32, 120, 120, 120, '-', 'N', 0, "C"},
  {object_type::can_fd_message64, 101, "VBLCANFDMessage64", 1, 32, 72, 144, 144, '-', 'D', 2, "C, L"},
  {object_type::ethernet_rx_error, 102, "VBLEthernetRxError", 1, 32, 52, 64, 56, 'P', 'V', 1, "W, R"},
  {object_type::ethernet_status, 103, "VBLEthernetStatus", 1, 32, 56, 56, 56, '-', 'F', 0, "C, L"},
  {object_type::can_fd_error_frame64, 104, "VBLCANFDErrorFrame64", 1, 32, 76, 152, 152, '-', 'D', 2, "C, L"},
  {object_type::lin_short_or_slow_response2, 105, "VBLLINShortOrSlowResponse2", 1, 32, 176, 176, 176, '-', 'F', 0, "C"},
  {object_type::afdx_status, 106, "VBLAfdxStatus", 1, 32, 72, 72, 72, '-', 'F', 0, "C"},
  {object_type::afdx_bus_statistic, 107, "VBLAfdxBusStatistic", 1, 32, 96, 96, 96, '-', 'F', 0, "C"},
  {object_type::video_sync, 108, "VBLVideoSync", 1, 32, 40, 40, 40, '-', 'F', 0, "C"},
  {object_type::afdx_error_event, 109, "VBLAfdxErrorEvent", 1, 32, 1064, 1064, 1064, '-', 'F', 0, "C"},
  {object_type::a429_error_event, 110, "VBLA429ErrorEvent", 1, 32, 1072, 1072, 1072, '-', 'F', 0, "C"},
  {object_type::a429_status, 111, "VBLA429Status", 1, 32, 56, 56, 56, '-', 'F', 0, "C"},
  {object_type::a429_bus_statistic, 112, "VBLA429BusStatistic", 1, 32, 584, 584, 584, '-', 'F', 0, "C"},
  {object_type::a429_message, 113, "VBLA429Message", 1, 32, 88, 88, 88, '-', 'F', 0, "C"},
  {object_type::ethernet_statistic, 114, "VBLEthernetStatistic", 1, 32, 104, 104, 104, '-', 'F', 0, "C, L"},
  {object_type::tail_index, 115, "", 1, 32, 0, 0, 0, '-', 'T', 0, "library, L"},
  {object_type::test_structure, 118, "VBLTestStructure", 1, 32, 60, 88, 72, '-', 'V', 3, "W, R"},
  {object_type::diag_request_interpretation, 119, "VBLDiagRequestInterpretation", 1, 32, 56, 80, 72, '-', 'V', 3, "W, R, L"},
  {object_type::ethernet_frame_ex, 120, "VBLEthernetFrameEx", 1, 32, 64, 72, 72, '-', 'V', 1, "W, R, L"},
  {object_type::ethernet_frame_forwarded, 121, "VBLEthernetFrameForwarded", 1, 32, 64, 72, 72, '-', 'V', 1, "W, R"},
  {object_type::ethernet_error_ex, 122, "VBLEthernetErrorEx", 1, 32, 64, 72, 72, '-', 'V', 1, "W, R"},
  {object_type::ethernet_error_forwarded, 123, "VBLEthernetErrorForwarded", 1, 32, 64, 72, 72, '-', 'V', 1, "W, R"},
  {object_type::data_lost_begin, 125, "VBLDataLostBegin", 1, 32, 40, 40, 40, '-', 'F', 0, "C, L"},
  {object_type::data_lost_end, 126, "VBLDataLostEnd", 1, 32, 56, 56, 56, '-', 'F', 0, "C, L"},
  {object_type::water_mark_event, 127, "VBLWaterMarkEvent", 1, 32, 40, 40, 40, '-', 'F', 0, "C, L"},
  {object_type::trigger_condition, 128, "VBLTriggerCondition", 3, 32, 44, 64, 56, '-', 'V', 2, "W, R"},
  {object_type::can_settings_changed, 129, "VBLCANSettingsChanged", 1, 32, 48, 48, 48, '-', 'F', 0, "C"},
  {object_type::ethernet_phy_state, 133, "VBLEthernetPhyState", 1, 32, 40, 40, 40, '-', 'F', 0, "C, L"},
  {object_type::macsec_status, 134, "VBLMacsecStatus", 1, 32, 48, 48, 48, '-', 'F', 0, "C"},
  {object_type::ten_base_t1s_status, 136, "VBL10BaseT1SStatus", 1, 32, 40, 40, 40, '-', 'F', 0, "C"},
  {object_type::ten_base_t1s_statistic, 137, "VBL10BaseT1SStatistic", 1, 32, 48, 48, 48, '-', 'F', 0, "C"},
  {object_type::tunnel_protocol_decoder_event, 138, "VBLTunnelProtocolDecoderEvent", 1, 32, 56, 56, 56, '-', 'F', 0, "C"},
  {object_type::can_xl_channel_frame, 139, "VBLCANXLChannelFrame", 3, 32, 136, 144, 144, '-', 'V', 1, "C, W, R"},
  {object_type::can_xl_channel_error_frame, 140, "VBLCANXLChannelErrorFrame", 3, 32, 144, 152, 152, '-', 'V', 1,
   "C, W, R"},
  {object_type::ten_base_t1s_cycle_statistic, 141, "VBL10BaseT1SCycleStatistic", 1, 32, 72, 72, 72, '-', 'F', 0, "C"},
};
// clang-format on

char kind_char(layout_kind k) {
  switch (k) {
    case layout_kind::fixed: return 'F';
    case layout_kind::variable: return 'V';
    case layout_kind::can_fd64: return 'D';
    case layout_kind::no_layout: return 'N';
    case layout_kind::tail_index: return 'T';
    case layout_kind::container: return 'C';
    case layout_kind::undocumented: return 'U';
  }
  return '?';
}

// The padded types of docs/format-notes.md §7, listed again by hand.
const std::vector<std::uint32_t> section7_padded = {6,  7,  8,  9,  32, 33, 65, 69, 71, 72, 76, 77, 78,
                                                    79, 80, 81, 83, 84, 85, 90, 92, 93, 96, 97, 102};

}  // namespace

// Every row of the library's table equals the hand table, and neither has a
// row the other lacks.
TEST(TypeTable, EveryRowMatchesHandTable) {
  const auto rows = blfx::detail::type_rows();
  ASSERT_EQ(rows.size(), hand.size());
  for (std::size_t i = 0; i < hand.size(); ++i) {
    const hand_row& h = hand[i];
    SCOPED_TRACE(h.number);
    EXPECT_EQ(static_cast<std::uint32_t>(h.type), h.number);
    const blfx::detail::type_row* r = blfx::detail::find_type(h.number);
    ASSERT_NE(r, nullptr);
    EXPECT_EQ(r, &rows[i]);  // sorted by number, as the hand table
    EXPECT_EQ(r->number, h.number);
    EXPECT_EQ(r->pdf_name, h.name);
    EXPECT_EQ(r->header_version, h.hv);
    EXPECT_EQ(r->header_size, h.hs);
    EXPECT_EQ(r->disk_fixed_size, h.disk);
    EXPECT_EQ(r->mem64_size, h.m64);
    EXPECT_EQ(r->mem32_size, h.m32);
    EXPECT_EQ(r->padded, h.pad == 'P');
    EXPECT_EQ(kind_char(r->kind), h.kind);
    EXPECT_EQ(r->variable_parts, h.parts);
    EXPECT_EQ(r->evidence, h.evidence);
  }
}

// Numbers without a row: none of the documents' gaps, nor 135 or anything
// past 141.
TEST(TypeTable, NoRowForOtherNumbers) {
  for (std::uint32_t n : {0u, 26u, 27u, 28u, 51u, 52u, 53u, 55u, 56u, 91u, 99u, 116u, 117u, 124u, 130u, 131u, 132u,
                          135u, 142u, 200u, 0xFFFFFFFFu}) {
    SCOPED_TRACE(n);
    EXPECT_EQ(blfx::detail::find_type(n), nullptr);
  }
}

// find_type() returns the same row as a plain search of every row, for
// every number below 1024, the edges of the index and of 32 bits, and
// 10000 random 32-bit numbers (fixed seed): a type number read from a file
// can be any of them.
TEST(TypeTable, LookupEqualsLinearSearch) {
  const auto rows = blfx::detail::type_rows();
  const auto linear = [&rows](std::uint32_t n) -> const blfx::detail::type_row* {
    for (const blfx::detail::type_row& r : rows) {
      if (r.number == n) {
        return &r;
      }
    }
    return nullptr;
  };
  std::vector<std::uint32_t> numbers;
  for (std::uint32_t n = 0; n < 1024; ++n) {
    numbers.push_back(n);
  }
  for (std::uint32_t n : {255u, 256u, 257u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFEu, 0xFFFFFFFFu}) {
    numbers.push_back(n);
  }
  std::mt19937 random(20261207u);
  for (int i = 0; i < 10000; ++i) {
    numbers.push_back(static_cast<std::uint32_t>(random()));
  }
  std::size_t found_below_1024 = 0;
  for (std::size_t i = 0; i < numbers.size(); ++i) {
    const std::uint32_t n = numbers[i];
    const blfx::detail::type_row* expected = linear(n);
    const blfx::detail::type_row* got = blfx::detail::find_type(n);
    if (got != expected) {
      ADD_FAILURE() << "type number " << n;
    }
    found_below_1024 += i < 1024 && got != nullptr ? 1 : 0;
  }
  // Every row has its number below 1024, so each was found there once.
  EXPECT_EQ(found_below_1024, rows.size());
}

// The padded column is exactly the list of format-notes §7, and the inner
// padding the reader and writer use follows it, for every number up to 1000.
TEST(TypeTable, PaddedColumnEqualsFormatNotesList) {
  for (std::uint32_t n = 0; n <= 1000; ++n) {
    SCOPED_TRACE(n);
    const bool listed = std::find(section7_padded.begin(), section7_padded.end(), n) != section7_padded.end();
    const blfx::detail::type_row* r = blfx::detail::find_type(n);
    EXPECT_EQ(r != nullptr && r->padded, listed);
    EXPECT_EQ(blfx::detail::is_padded_type(n), listed);
  }
}

// name(): the documents' object name; "" for 10, 115 and unknown numbers.
TEST(TypeTable, Names) {
  for (const hand_row& h : hand) {
    SCOPED_TRACE(h.number);
    EXPECT_EQ(blfx::name(h.type), h.name);
  }
  EXPECT_EQ(blfx::name(object_type::can_message2), "VBLCANMessage2");
  EXPECT_EQ(blfx::name(object_type::env_data), "VBLEnvironmentVariable");
  EXPECT_EQ(blfx::name(object_type::ethernet_error_forwarded), "VBLEthernetErrorForwarded");
  EXPECT_EQ(blfx::name(object_type::log_container), "");
  EXPECT_EQ(blfx::name(object_type::tail_index), "");
  EXPECT_EQ(blfx::name(static_cast<object_type>(200)), "");
  EXPECT_EQ(blfx::name(static_cast<object_type>(0xFFFFFFFFu)), "");
}
