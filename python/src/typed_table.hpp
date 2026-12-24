// Written by python/make_typed.py from blfx's public headers; do not edit.
#ifndef BLFX_PYTHON_TYPED_TABLE_HPP
#define BLFX_PYTHON_TYPED_TABLE_HPP

#include "fields.hpp"

namespace blfx_py {

template <>
struct record<blfx::system_time> {
  static constexpr const char* name = "blfx.SystemTime";
  static constexpr auto members = std::tuple{
      member<&blfx::system_time::year>{"year"},
      member<&blfx::system_time::month>{"month"},
      member<&blfx::system_time::day_of_week>{"day_of_week"},
      member<&blfx::system_time::day>{"day"},
      member<&blfx::system_time::hour>{"hour"},
      member<&blfx::system_time::minute>{"minute"},
      member<&blfx::system_time::second>{"second"},
      member<&blfx::system_time::millisecond>{"millisecond"},
  };
};

template <>
struct record<blfx::time_zone_info> {
  static constexpr const char* name = "blfx.TimeZoneInfo";
  static constexpr auto members = std::tuple{
      member<&blfx::time_zone_info::utc_offset_minutes>{"utc_offset_minutes"},
      member<&blfx::time_zone_info::daylight_saving>{"daylight_saving"},
  };
};

template <>
struct record<blfx::object_header> {
  static constexpr const char* name = "blfx.ObjectHeader";
  static constexpr auto members = std::tuple{
      member<&blfx::object_header::signature>{"signature"},
      member<&blfx::object_header::header_size>{"header_size"},
      member<&blfx::object_header::header_version>{"header_version"},
      member<&blfx::object_header::object_size>{"object_size"},
      member<&blfx::object_header::object_type_raw>{"object_type_raw"},
      member<&blfx::object_header::flags>{"flags"},
      member<&blfx::object_header::client_index_or_static_size>{"client_index_or_static_size"},
      member<&blfx::object_header::timestamp_status>{"timestamp_status"},
      member<&blfx::object_header::object_version>{"object_version"},
      member<&blfx::object_header::timestamp>{"timestamp"},
      member<&blfx::object_header::original_timestamp>{"original_timestamp"},
      member<[](const blfx::object_header& s) { return s.timestamp_ns(); }>{"timestamp_ns"},
  };
};

template <>
struct record<blfx::file_info> {
  static constexpr const char* name = "blfx.FileInfo";
  static constexpr auto members = std::tuple{
      member<&blfx::file_info::header_length>{"header_length"},
      member<&blfx::file_info::version_field>{"version_field"},
      member<&blfx::file_info::application_id>{"application_id"},
      member<&blfx::file_info::compression_level>{"compression_level"},
      member<&blfx::file_info::application_major>{"application_major"},
      member<&blfx::file_info::application_minor>{"application_minor"},
      member<&blfx::file_info::application_build>{"application_build"},
      member<&blfx::file_info::file_length>{"file_length"},
      member<&blfx::file_info::uncompressed_size>{"uncompressed_size"},
      member<&blfx::file_info::object_count>{"object_count"},
      member<&blfx::file_info::measurement_start>{"measurement_start"},
      member<&blfx::file_info::last_object_time>{"last_object_time"},
      member<&blfx::file_info::tail_offset>{"tail_offset"},
      member<&blfx::file_info::tail_length>{"tail_length"},
      member<&blfx::file_info::final_length>{"final_length"},
      member<&blfx::file_info::actual_file_size>{"actual_file_size"},
      member<&blfx::file_info::closed>{"closed"},
      member<&blfx::file_info::tail>{"tail"},
      member<&blfx::file_info::tail_check_offset>{"tail_check_offset"},
      member<&blfx::file_info::objects_read>{"objects_read"},
      member<&blfx::file_info::measurement_start_ns>{"measurement_start_ns"},
      member<&blfx::file_info::last_object_time_ns>{"last_object_time_ns"},
      member<&blfx::file_info::time_zone_flags>{"time_zone_flags"},
      member<&blfx::file_info::utc_offset_minutes>{"utc_offset_minutes"},
      member<&blfx::file_info::time_zone>{"time_zone"},
  };
};

template <>
struct record<blfx::can_fd_ext_frame_data> {
  static constexpr const char* name = "blfx.CanFdExtFrameData";
  static constexpr auto members = std::tuple{
      member<&blfx::can_fd_ext_frame_data::btr_ext_arb>{"btr_ext_arb"},
      member<&blfx::can_fd_ext_frame_data::btr_ext_data>{"btr_ext_data"},
  };
};

template <>
struct record<blfx::can_xl_bit_timing_data> {
  static constexpr const char* name = "blfx.CanXlBitTimingData";
  static constexpr auto members = std::tuple{
      member<&blfx::can_xl_bit_timing_data::bit_timing_configuration>{"bit_timing_configuration"},
      member<&blfx::can_xl_bit_timing_data::hardware_channel_settings>{"hardware_channel_settings"},
  };
};

template <>
struct record<blfx::afdx_line_status> {
  static constexpr const char* name = "blfx.AfdxLineStatus";
  static constexpr auto members = std::tuple{
      member<&blfx::afdx_line_status::flags>{"flags"},
      member<&blfx::afdx_line_status::link_status>{"link_status"},
      member<&blfx::afdx_line_status::ethernet_phy>{"ethernet_phy"},
      member<&blfx::afdx_line_status::duplex>{"duplex"},
      member<&blfx::afdx_line_status::mdi>{"mdi"},
      member<&blfx::afdx_line_status::connector>{"connector"},
      member<&blfx::afdx_line_status::clock_mode>{"clock_mode"},
      member<&blfx::afdx_line_status::pairs>{"pairs"},
      member<&blfx::afdx_line_status::reserved>{"reserved"},
      member<&blfx::afdx_line_status::bitrate>{"bitrate"},
  };
};

template <>
struct record<blfx::lin_bus_event> {
  static constexpr const char* name = "blfx.LinBusEvent";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_bus_event::sof>{"sof"},
      member<&blfx::lin_bus_event::event_baudrate>{"event_baudrate"},
      member<&blfx::lin_bus_event::channel>{"channel"},
      member<&blfx::lin_bus_event::reserved>{"reserved"},
  };
};

template <>
struct record<blfx::lin_synch_field_event> {
  static constexpr const char* name = "blfx.LinSynchFieldEvent";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_synch_field_event::lin_bus_event>{"lin_bus_event"},
      member<&blfx::lin_synch_field_event::synch_break_length>{"synch_break_length"},
      member<&blfx::lin_synch_field_event::synch_del_length>{"synch_del_length"},
  };
};

template <>
struct record<blfx::lin_message_descriptor> {
  static constexpr const char* name = "blfx.LinMessageDescriptor";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_message_descriptor::lin_synch_field_event>{"lin_synch_field_event"},
      member<&blfx::lin_message_descriptor::supplier_id>{"supplier_id"},
      member<&blfx::lin_message_descriptor::message_id>{"message_id"},
      member<&blfx::lin_message_descriptor::nad>{"nad"},
      member<&blfx::lin_message_descriptor::id>{"id"},
      member<&blfx::lin_message_descriptor::dlc>{"dlc"},
      member<&blfx::lin_message_descriptor::checksum_model>{"checksum_model"},
  };
};

template <>
struct record<blfx::lin_databyte_timestamp_event> {
  static constexpr const char* name = "blfx.LinDatabyteTimestampEvent";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_databyte_timestamp_event::lin_msg_descr_event>{"lin_msg_descr_event"},
      member<&blfx::lin_databyte_timestamp_event::databyte_timestamps>{"databyte_timestamps"},
  };
};

template <>
struct typed<blfx::can_message> {
  static constexpr const char* name = "blfx.CanMessage";
  static constexpr auto members = std::tuple{
      member<&blfx::can_message::channel>{"channel"},
      member<&blfx::can_message::flags>{"flags"},
      member<&blfx::can_message::dlc>{"dlc"},
      member<&blfx::can_message::id>{"id"},
      member<&blfx::can_message::data>{"data"},
      member<&blfx::can_message::trailing>{"trailing"},
      helper<[](const blfx::can_message& s) { return s.valid_data(); }>{"valid_data"},
  };
};

template <>
struct typed<blfx::can_error_frame> {
  static constexpr const char* name = "blfx.CanErrorFrame";
  static constexpr auto members = std::tuple{
      member<&blfx::can_error_frame::channel>{"channel"},
      member<&blfx::can_error_frame::length>{"length"},
      member<&blfx::can_error_frame::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::can_overload_frame> {
  static constexpr const char* name = "blfx.CanOverloadFrame";
  static constexpr auto members = std::tuple{
      member<&blfx::can_overload_frame::channel>{"channel"},
      member<&blfx::can_overload_frame::dummy>{"dummy"},
      member<&blfx::can_overload_frame::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::can_driver_statistic> {
  static constexpr const char* name = "blfx.CanDriverStatistic";
  static constexpr auto members = std::tuple{
      member<&blfx::can_driver_statistic::channel>{"channel"},
      member<&blfx::can_driver_statistic::bus_load>{"bus_load"},
      member<&blfx::can_driver_statistic::standard_data_frames>{"standard_data_frames"},
      member<&blfx::can_driver_statistic::extended_data_frames>{"extended_data_frames"},
      member<&blfx::can_driver_statistic::standard_remote_frames>{"standard_remote_frames"},
      member<&blfx::can_driver_statistic::extended_remote_frames>{"extended_remote_frames"},
      member<&blfx::can_driver_statistic::error_frames>{"error_frames"},
      member<&blfx::can_driver_statistic::overload_frames>{"overload_frames"},
      member<&blfx::can_driver_statistic::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::app_trigger> {
  static constexpr const char* name = "blfx.AppTrigger";
  static constexpr auto members = std::tuple{
      member<&blfx::app_trigger::pre_trigger_time>{"pre_trigger_time"},
      member<&blfx::app_trigger::post_trigger_time>{"post_trigger_time"},
      member<&blfx::app_trigger::channel>{"channel"},
      member<&blfx::app_trigger::flags>{"flags"},
      member<&blfx::app_trigger::app_secific2>{"app_secific2"},
      member<&blfx::app_trigger::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::can_driver_error> {
  static constexpr const char* name = "blfx.CanDriverError";
  static constexpr auto members = std::tuple{
      member<&blfx::can_driver_error::channel>{"channel"},
      member<&blfx::can_driver_error::tx_errors>{"tx_errors"},
      member<&blfx::can_driver_error::rx_errors>{"rx_errors"},
      member<&blfx::can_driver_error::error_code>{"error_code"},
      member<&blfx::can_driver_error::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::can_driver_hw_sync> {
  static constexpr const char* name = "blfx.CanDriverHwSync";
  static constexpr auto members = std::tuple{
      member<&blfx::can_driver_hw_sync::channel>{"channel"},
      member<&blfx::can_driver_hw_sync::flags>{"flags"},
      member<&blfx::can_driver_hw_sync::dummy>{"dummy"},
      member<&blfx::can_driver_hw_sync::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::can_error_frame_ext> {
  static constexpr const char* name = "blfx.CanErrorFrameExt";
  static constexpr auto members = std::tuple{
      member<&blfx::can_error_frame_ext::channel>{"channel"},
      member<&blfx::can_error_frame_ext::length>{"length"},
      member<&blfx::can_error_frame_ext::flags>{"flags"},
      member<&blfx::can_error_frame_ext::ecc>{"ecc"},
      member<&blfx::can_error_frame_ext::position>{"position"},
      member<&blfx::can_error_frame_ext::dlc>{"dlc"},
      member<&blfx::can_error_frame_ext::reserved1>{"reserved1"},
      member<&blfx::can_error_frame_ext::frame_length_in_ns>{"frame_length_in_ns"},
      member<&blfx::can_error_frame_ext::id>{"id"},
      member<&blfx::can_error_frame_ext::flags_ext>{"flags_ext"},
      member<&blfx::can_error_frame_ext::reserved2>{"reserved2"},
      member<&blfx::can_error_frame_ext::data>{"data"},
      member<&blfx::can_error_frame_ext::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::can_driver_error_ext> {
  static constexpr const char* name = "blfx.CanDriverErrorExt";
  static constexpr auto members = std::tuple{
      member<&blfx::can_driver_error_ext::channel>{"channel"},
      member<&blfx::can_driver_error_ext::tx_errors>{"tx_errors"},
      member<&blfx::can_driver_error_ext::rx_errors>{"rx_errors"},
      member<&blfx::can_driver_error_ext::error_code>{"error_code"},
      member<&blfx::can_driver_error_ext::flags>{"flags"},
      member<&blfx::can_driver_error_ext::state>{"state"},
      member<&blfx::can_driver_error_ext::reserved1>{"reserved1"},
      member<&blfx::can_driver_error_ext::reserved2>{"reserved2"},
      member<&blfx::can_driver_error_ext::reserved3>{"reserved3"},
      member<&blfx::can_driver_error_ext::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::can_message2> {
  static constexpr const char* name = "blfx.CanMessage2";
  static constexpr auto members = std::tuple{
      member<&blfx::can_message2::channel>{"channel"},
      member<&blfx::can_message2::flags>{"flags"},
      member<&blfx::can_message2::dlc>{"dlc"},
      member<&blfx::can_message2::id>{"id"},
      member<&blfx::can_message2::data>{"data"},
      member<&blfx::can_message2::frame_length>{"frame_length"},
      member<&blfx::can_message2::bit_count>{"bit_count"},
      member<&blfx::can_message2::reserved1>{"reserved1"},
      member<&blfx::can_message2::reserved2>{"reserved2"},
      member<&blfx::can_message2::trailing>{"trailing"},
      helper<[](const blfx::can_message2& s) { return s.valid_data(); }>{"valid_data"},
  };
};

template <>
struct typed<blfx::can_settings_changed> {
  static constexpr const char* name = "blfx.CanSettingsChanged";
  static constexpr auto members = std::tuple{
      member<&blfx::can_settings_changed::channel>{"channel"},
      member<&blfx::can_settings_changed::change_type>{"change_type"},
      member<&blfx::can_settings_changed::bit_timings>{"bit_timings"},
      member<&blfx::can_settings_changed::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::can_fd_message64> {
  static constexpr const char* name = "blfx.CanFdMessage64";
  static constexpr auto members = std::tuple{
      member<&blfx::can_fd_message64::channel>{"channel"},
      member<&blfx::can_fd_message64::dlc>{"dlc"},
      member<&blfx::can_fd_message64::valid_data_bytes>{"valid_data_bytes"},
      member<&blfx::can_fd_message64::tx_count>{"tx_count"},
      member<&blfx::can_fd_message64::id>{"id"},
      member<&blfx::can_fd_message64::frame_length>{"frame_length"},
      member<&blfx::can_fd_message64::flags>{"flags"},
      member<&blfx::can_fd_message64::btr_cfg_arb>{"btr_cfg_arb"},
      member<&blfx::can_fd_message64::btr_cfg_data>{"btr_cfg_data"},
      member<&blfx::can_fd_message64::time_offset_brs_ns>{"time_offset_brs_ns"},
      member<&blfx::can_fd_message64::time_offset_crc_del_ns>{"time_offset_crc_del_ns"},
      member<&blfx::can_fd_message64::bit_count>{"bit_count"},
      member<&blfx::can_fd_message64::dir>{"dir"},
      member<&blfx::can_fd_message64::ext_data_offset>{"ext_data_offset"},
      member<&blfx::can_fd_message64::crc>{"crc"},
      member<&blfx::can_fd_message64::data>{"data"},
      member<&blfx::can_fd_message64::data_gap>{"data_gap"},
      member<&blfx::can_fd_message64::ext_frame_data>{"ext_frame_data"},
      member<&blfx::can_fd_message64::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::can_fd_error_frame64> {
  static constexpr const char* name = "blfx.CanFdErrorFrame64";
  static constexpr auto members = std::tuple{
      member<&blfx::can_fd_error_frame64::channel>{"channel"},
      member<&blfx::can_fd_error_frame64::dlc>{"dlc"},
      member<&blfx::can_fd_error_frame64::valid_data_bytes>{"valid_data_bytes"},
      member<&blfx::can_fd_error_frame64::ecc>{"ecc"},
      member<&blfx::can_fd_error_frame64::flags>{"flags"},
      member<&blfx::can_fd_error_frame64::error_code_ext>{"error_code_ext"},
      member<&blfx::can_fd_error_frame64::ext_flags>{"ext_flags"},
      member<&blfx::can_fd_error_frame64::ext_data_offset>{"ext_data_offset"},
      member<&blfx::can_fd_error_frame64::reserved1>{"reserved1"},
      member<&blfx::can_fd_error_frame64::id>{"id"},
      member<&blfx::can_fd_error_frame64::frame_length>{"frame_length"},
      member<&blfx::can_fd_error_frame64::btr_cfg_arb>{"btr_cfg_arb"},
      member<&blfx::can_fd_error_frame64::btr_cfg_data>{"btr_cfg_data"},
      member<&blfx::can_fd_error_frame64::time_offset_brs_ns>{"time_offset_brs_ns"},
      member<&blfx::can_fd_error_frame64::time_offset_crc_del_ns>{"time_offset_crc_del_ns"},
      member<&blfx::can_fd_error_frame64::crc>{"crc"},
      member<&blfx::can_fd_error_frame64::error_position>{"error_position"},
      member<&blfx::can_fd_error_frame64::reserved2>{"reserved2"},
      member<&blfx::can_fd_error_frame64::data>{"data"},
      member<&blfx::can_fd_error_frame64::data_gap>{"data_gap"},
      member<&blfx::can_fd_error_frame64::ext_frame_data>{"ext_frame_data"},
      member<&blfx::can_fd_error_frame64::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::can_xl_channel_frame> {
  static constexpr const char* name = "blfx.CanXlChannelFrame";
  static constexpr auto members = std::tuple{
      member<&blfx::can_xl_channel_frame::channel>{"channel"},
      member<&blfx::can_xl_channel_frame::tx_count>{"tx_count"},
      member<&blfx::can_xl_channel_frame::dir>{"dir"},
      member<&blfx::can_xl_channel_frame::frame_length>{"frame_length"},
      member<&blfx::can_xl_channel_frame::bit_count>{"bit_count"},
      member<&blfx::can_xl_channel_frame::id>{"id"},
      member<&blfx::can_xl_channel_frame::sdt>{"sdt"},
      member<&blfx::can_xl_channel_frame::dlc>{"dlc"},
      member<&blfx::can_xl_channel_frame::data_length>{"data_length"},
      member<&blfx::can_xl_channel_frame::sbc>{"sbc"},
      member<&blfx::can_xl_channel_frame::pcrc>{"pcrc"},
      member<&blfx::can_xl_channel_frame::vcid>{"vcid"},
      member<&blfx::can_xl_channel_frame::af>{"af"},
      member<&blfx::can_xl_channel_frame::stuff_count>{"stuff_count"},
      member<&blfx::can_xl_channel_frame::fcrc>{"fcrc"},
      member<&blfx::can_xl_channel_frame::time_offset_brs_ns>{"time_offset_brs_ns"},
      member<&blfx::can_xl_channel_frame::time_offset_crc_del_ns>{"time_offset_crc_del_ns"},
      member<&blfx::can_xl_channel_frame::flags>{"flags"},
      member<&blfx::can_xl_channel_frame::reserved>{"reserved"},
      member<&blfx::can_xl_channel_frame::arbitration_data>{"arbitration_data"},
      member<&blfx::can_xl_channel_frame::fd_phase_data>{"fd_phase_data"},
      member<&blfx::can_xl_channel_frame::xl_phase_data>{"xl_phase_data"},
      member<&blfx::can_xl_channel_frame::data>{"data"},
      member<&blfx::can_xl_channel_frame::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::can_xl_channel_error_frame> {
  static constexpr const char* name = "blfx.CanXlChannelErrorFrame";
  static constexpr auto members = std::tuple{
      member<&blfx::can_xl_channel_error_frame::channel>{"channel"},
      member<&blfx::can_xl_channel_error_frame::validity_flags>{"validity_flags"},
      member<&blfx::can_xl_channel_error_frame::error_code>{"error_code"},
      member<&blfx::can_xl_channel_error_frame::error_position>{"error_position"},
      member<&blfx::can_xl_channel_error_frame::message_flags>{"message_flags"},
      member<&blfx::can_xl_channel_error_frame::frame_length>{"frame_length"},
      member<&blfx::can_xl_channel_error_frame::id>{"id"},
      member<&blfx::can_xl_channel_error_frame::ads>{"ads"},
      member<&blfx::can_xl_channel_error_frame::sdt>{"sdt"},
      member<&blfx::can_xl_channel_error_frame::dlc>{"dlc"},
      member<&blfx::can_xl_channel_error_frame::data_length>{"data_length"},
      member<&blfx::can_xl_channel_error_frame::sbc>{"sbc"},
      member<&blfx::can_xl_channel_error_frame::pcrc>{"pcrc"},
      member<&blfx::can_xl_channel_error_frame::vcid>{"vcid"},
      member<&blfx::can_xl_channel_error_frame::af>{"af"},
      member<&blfx::can_xl_channel_error_frame::fcrc>{"fcrc"},
      member<&blfx::can_xl_channel_error_frame::fcp>{"fcp"},
      member<&blfx::can_xl_channel_error_frame::das>{"das"},
      member<&blfx::can_xl_channel_error_frame::time_offset_arb2data_ns>{"time_offset_arb2data_ns"},
      member<&blfx::can_xl_channel_error_frame::time_offset_data2arb_ns>{"time_offset_data2arb_ns"},
      member<&blfx::can_xl_channel_error_frame::reserved>{"reserved"},
      member<&blfx::can_xl_channel_error_frame::arbitration_data>{"arbitration_data"},
      member<&blfx::can_xl_channel_error_frame::fd_phase_data>{"fd_phase_data"},
      member<&blfx::can_xl_channel_error_frame::xl_phase_data>{"xl_phase_data"},
      member<&blfx::can_xl_channel_error_frame::data>{"data"},
      member<&blfx::can_xl_channel_error_frame::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::gps_event> {
  static constexpr const char* name = "blfx.GpsEvent";
  static constexpr auto members = std::tuple{
      member<&blfx::gps_event::flags>{"flags"},
      member<&blfx::gps_event::channel>{"channel"},
      member<&blfx::gps_event::reserved>{"reserved"},
      member<&blfx::gps_event::latitude>{"latitude"},
      member<&blfx::gps_event::longitude>{"longitude"},
      member<&blfx::gps_event::altitude>{"altitude"},
      member<&blfx::gps_event::speed>{"speed"},
      member<&blfx::gps_event::course>{"course"},
      member<&blfx::gps_event::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::wlan_statistic> {
  static constexpr const char* name = "blfx.WlanStatistic";
  static constexpr auto members = std::tuple{
      member<&blfx::wlan_statistic::channel>{"channel"},
      member<&blfx::wlan_statistic::flags>{"flags"},
      member<&blfx::wlan_statistic::rx_packet_count>{"rx_packet_count"},
      member<&blfx::wlan_statistic::rx_byte_count>{"rx_byte_count"},
      member<&blfx::wlan_statistic::tx_packet_count>{"tx_packet_count"},
      member<&blfx::wlan_statistic::tx_byte_count>{"tx_byte_count"},
      member<&blfx::wlan_statistic::collision_count>{"collision_count"},
      member<&blfx::wlan_statistic::error_count>{"error_count"},
      member<&blfx::wlan_statistic::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::afdx_statistic> {
  static constexpr const char* name = "blfx.AfdxStatistic";
  static constexpr auto members = std::tuple{
      member<&blfx::afdx_statistic::channel>{"channel"},
      member<&blfx::afdx_statistic::flags>{"flags"},
      member<&blfx::afdx_statistic::rx_packet_count>{"rx_packet_count"},
      member<&blfx::afdx_statistic::rx_byte_count>{"rx_byte_count"},
      member<&blfx::afdx_statistic::tx_packet_count>{"tx_packet_count"},
      member<&blfx::afdx_statistic::tx_byte_count>{"tx_byte_count"},
      member<&blfx::afdx_statistic::collision_count>{"collision_count"},
      member<&blfx::afdx_statistic::error_count>{"error_count"},
      member<&blfx::afdx_statistic::stat_dropped_redundant_packet_count>{"stat_dropped_redundant_packet_count"},
      member<&blfx::afdx_statistic::stat_dropped_redundant_error_count>{"stat_dropped_redundant_error_count"},
      member<&blfx::afdx_statistic::stat_dropped_integrity_error_count>{"stat_dropped_integrity_error_count"},
      member<&blfx::afdx_statistic::stat_avrg_period_msec>{"stat_avrg_period_msec"},
      member<&blfx::afdx_statistic::stat_avrg_jitter_mysec>{"stat_avrg_jitter_mysec"},
      member<&blfx::afdx_statistic::vl_id>{"vl_id"},
      member<&blfx::afdx_statistic::stat_duration>{"stat_duration"},
      member<&blfx::afdx_statistic::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::afdx_status> {
  static constexpr const char* name = "blfx.AfdxStatus";
  static constexpr auto members = std::tuple{
      member<&blfx::afdx_status::channel>{"channel"},
      member<&blfx::afdx_status::status_a>{"status_a"},
      member<&blfx::afdx_status::status_b>{"status_b"},
      member<&blfx::afdx_status::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::afdx_bus_statistic> {
  static constexpr const char* name = "blfx.AfdxBusStatistic";
  static constexpr auto members = std::tuple{
      member<&blfx::afdx_bus_statistic::channel>{"channel"},
      member<&blfx::afdx_bus_statistic::flags>{"flags"},
      member<&blfx::afdx_bus_statistic::stat_duration>{"stat_duration"},
      member<&blfx::afdx_bus_statistic::stat_rx_packet_count_hw>{"stat_rx_packet_count_hw"},
      member<&blfx::afdx_bus_statistic::stat_tx_packet_count_hw>{"stat_tx_packet_count_hw"},
      member<&blfx::afdx_bus_statistic::stat_rx_error_count_hw>{"stat_rx_error_count_hw"},
      member<&blfx::afdx_bus_statistic::stat_tx_error_count_hw>{"stat_tx_error_count_hw"},
      member<&blfx::afdx_bus_statistic::stat_rx_bytes_hw>{"stat_rx_bytes_hw"},
      member<&blfx::afdx_bus_statistic::stat_tx_bytes_hw>{"stat_tx_bytes_hw"},
      member<&blfx::afdx_bus_statistic::stat_rx_packet_count>{"stat_rx_packet_count"},
      member<&blfx::afdx_bus_statistic::stat_tx_packet_count>{"stat_tx_packet_count"},
      member<&blfx::afdx_bus_statistic::stat_dropped_packet_count>{"stat_dropped_packet_count"},
      member<&blfx::afdx_bus_statistic::stat_invalid_packet_count>{"stat_invalid_packet_count"},
      member<&blfx::afdx_bus_statistic::stat_lost_packet_count>{"stat_lost_packet_count"},
      member<&blfx::afdx_bus_statistic::line>{"line"},
      member<&blfx::afdx_bus_statistic::link_status>{"link_status"},
      member<&blfx::afdx_bus_statistic::link_speed>{"link_speed"},
      member<&blfx::afdx_bus_statistic::link_lost>{"link_lost"},
      member<&blfx::afdx_bus_statistic::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::afdx_error_event> {
  static constexpr const char* name = "blfx.AfdxErrorEvent";
  static constexpr auto members = std::tuple{
      member<&blfx::afdx_error_event::channel>{"channel"},
      member<&blfx::afdx_error_event::error_level>{"error_level"},
      member<&blfx::afdx_error_event::source_identifier>{"source_identifier"},
      member<&blfx::afdx_error_event::error_text>{"error_text"},
      member<&blfx::afdx_error_event::error_attributes>{"error_attributes"},
      member<&blfx::afdx_error_event::trailing>{"trailing"},
      helper<[](const blfx::afdx_error_event& s) { return s.error_text_view(); }>{"error_text_view"},
      helper<[](const blfx::afdx_error_event& s) { return s.error_attributes_view(); }>{"error_attributes_view"},
  };
};

template <>
struct typed<blfx::a429_error_event> {
  static constexpr const char* name = "blfx.A429ErrorEvent";
  static constexpr auto members = std::tuple{
      member<&blfx::a429_error_event::channel>{"channel"},
      member<&blfx::a429_error_event::error_type>{"error_type"},
      member<&blfx::a429_error_event::source_identifier>{"source_identifier"},
      member<&blfx::a429_error_event::err_reason>{"err_reason"},
      member<&blfx::a429_error_event::error_text>{"error_text"},
      member<&blfx::a429_error_event::error_attributes>{"error_attributes"},
      member<&blfx::a429_error_event::trailing>{"trailing"},
      helper<[](const blfx::a429_error_event& s) { return s.error_text_view(); }>{"error_text_view"},
      helper<[](const blfx::a429_error_event& s) { return s.error_attributes_view(); }>{"error_attributes_view"},
  };
};

template <>
struct typed<blfx::a429_status> {
  static constexpr const char* name = "blfx.A429Status";
  static constexpr auto members = std::tuple{
      member<&blfx::a429_status::channel>{"channel"},
      member<&blfx::a429_status::dir>{"dir"},
      member<&blfx::a429_status::parity>{"parity"},
      member<&blfx::a429_status::min_gap>{"min_gap"},
      member<&blfx::a429_status::bitrate>{"bitrate"},
      member<&blfx::a429_status::min_bitrate>{"min_bitrate"},
      member<&blfx::a429_status::max_bitrate>{"max_bitrate"},
      member<&blfx::a429_status::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::a429_bus_statistic> {
  static constexpr const char* name = "blfx.A429BusStatistic";
  static constexpr auto members = std::tuple{
      member<&blfx::a429_bus_statistic::channel>{"channel"},
      member<&blfx::a429_bus_statistic::dir>{"dir"},
      member<&blfx::a429_bus_statistic::busload>{"busload"},
      member<&blfx::a429_bus_statistic::data_total>{"data_total"},
      member<&blfx::a429_bus_statistic::error_total>{"error_total"},
      member<&blfx::a429_bus_statistic::bitrate>{"bitrate"},
      member<&blfx::a429_bus_statistic::parity_errors>{"parity_errors"},
      member<&blfx::a429_bus_statistic::bitrate_errors>{"bitrate_errors"},
      member<&blfx::a429_bus_statistic::gap_errors>{"gap_errors"},
      member<&blfx::a429_bus_statistic::line_errors>{"line_errors"},
      member<&blfx::a429_bus_statistic::format_errors>{"format_errors"},
      member<&blfx::a429_bus_statistic::duty_factor_errors>{"duty_factor_errors"},
      member<&blfx::a429_bus_statistic::word_len_errors>{"word_len_errors"},
      member<&blfx::a429_bus_statistic::coding_errors>{"coding_errors"},
      member<&blfx::a429_bus_statistic::idle_errors>{"idle_errors"},
      member<&blfx::a429_bus_statistic::level_errors>{"level_errors"},
      member<&blfx::a429_bus_statistic::label_count>{"label_count"},
      member<&blfx::a429_bus_statistic::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::a429_message> {
  static constexpr const char* name = "blfx.A429Message";
  static constexpr auto members = std::tuple{
      member<&blfx::a429_message::a429_data>{"a429_data"},
      member<&blfx::a429_message::channel>{"channel"},
      member<&blfx::a429_message::dir>{"dir"},
      member<&blfx::a429_message::reserved_39>{"reserved_39"},
      member<&blfx::a429_message::bitrate>{"bitrate"},
      member<&blfx::a429_message::err_reason>{"err_reason"},
      member<&blfx::a429_message::err_position>{"err_position"},
      member<&blfx::a429_message::frame_gap>{"frame_gap"},
      member<&blfx::a429_message::frame_length>{"frame_length"},
      member<&blfx::a429_message::msg_ctrl>{"msg_ctrl"},
      member<&blfx::a429_message::cycle_time>{"cycle_time"},
      member<&blfx::a429_message::error>{"error"},
      member<&blfx::a429_message::bit_len_of_last_bit>{"bit_len_of_last_bit"},
      member<&blfx::a429_message::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::data_lost_begin> {
  static constexpr const char* name = "blfx.DataLostBegin";
  static constexpr auto members = std::tuple{
      member<&blfx::data_lost_begin::queue_identifier>{"queue_identifier"},
      member<&blfx::data_lost_begin::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::data_lost_end> {
  static constexpr const char* name = "blfx.DataLostEnd";
  static constexpr auto members = std::tuple{
      member<&blfx::data_lost_end::queue_identifier>{"queue_identifier"},
      member<&blfx::data_lost_end::first_object_lost_time_stamp>{"first_object_lost_time_stamp"},
      member<&blfx::data_lost_end::number_of_lost_events>{"number_of_lost_events"},
      member<&blfx::data_lost_end::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::water_mark_event> {
  static constexpr const char* name = "blfx.WaterMarkEvent";
  static constexpr auto members = std::tuple{
      member<&blfx::water_mark_event::queue_state>{"queue_state"},
      member<&blfx::water_mark_event::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::tunnel_protocol_decoder_event> {
  static constexpr const char* name = "blfx.TunnelProtocolDecoderEvent";
  static constexpr auto members = std::tuple{
      member<&blfx::tunnel_protocol_decoder_event::decoder_type>{"decoder_type"},
      member<&blfx::tunnel_protocol_decoder_event::event_type>{"event_type"},
      member<&blfx::tunnel_protocol_decoder_event::device_id>{"device_id"},
      member<&blfx::tunnel_protocol_decoder_event::stream_id>{"stream_id"},
      member<&blfx::tunnel_protocol_decoder_event::interface_id>{"interface_id"},
      member<&blfx::tunnel_protocol_decoder_event::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::video_sync> {
  static constexpr const char* name = "blfx.VideoSync";
  static constexpr auto members = std::tuple{
      member<&blfx::video_sync::frame_number>{"frame_number"},
      member<&blfx::video_sync::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::environment_variable> {
  static constexpr const char* name = "blfx.EnvironmentVariable";
  static constexpr auto members = std::tuple{
      member<&blfx::environment_variable::name_length>{"name_length"},
      member<&blfx::environment_variable::data_length>{"data_length"},
      member<&blfx::environment_variable::name>{"name"},
      member<&blfx::environment_variable::data>{"data"},
      member<&blfx::environment_variable::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::app_text> {
  static constexpr const char* name = "blfx.AppText";
  static constexpr auto members = std::tuple{
      member<&blfx::app_text::source>{"source"},
      member<&blfx::app_text::reserved>{"reserved"},
      member<&blfx::app_text::text_length>{"text_length"},
      member<&blfx::app_text::text>{"text"},
      member<&blfx::app_text::trailing>{"trailing"},
      helper<[](const blfx::app_text& s) { return s.db_channel_version(); }>{"db_channel_version"},
      helper<[](const blfx::app_text& s) { return s.db_channel_number(); }>{"db_channel_number"},
      helper<[](const blfx::app_text& s) { return s.db_bus_type(); }>{"db_bus_type"},
      helper<[](const blfx::app_text& s) { return s.db_channel_is_can_fd(); }>{"db_channel_is_can_fd"},
  };
};

template <>
struct typed<blfx::system_variable> {
  static constexpr const char* name = "blfx.SystemVariable";
  static constexpr auto members = std::tuple{
      member<&blfx::system_variable::variable_type>{"variable_type"},
      member<&blfx::system_variable::representation>{"representation"},
      member<&blfx::system_variable::reserved>{"reserved"},
      member<&blfx::system_variable::name_length>{"name_length"},
      member<&blfx::system_variable::data_length>{"data_length"},
      member<&blfx::system_variable::name>{"name"},
      member<&blfx::system_variable::data>{"data"},
      member<&blfx::system_variable::trailing>{"trailing"},
      helper<[](const blfx::system_variable& s) { return s.element_count(); }>{"element_count"},
  };
};

template <>
struct typed<blfx::event_comment> {
  static constexpr const char* name = "blfx.EventComment";
  static constexpr auto members = std::tuple{
      member<&blfx::event_comment::commented_event_type>{"commented_event_type"},
      member<&blfx::event_comment::text_length>{"text_length"},
      member<&blfx::event_comment::text>{"text"},
      member<&blfx::event_comment::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::wlan_frame> {
  static constexpr const char* name = "blfx.WlanFrame";
  static constexpr auto members = std::tuple{
      member<&blfx::wlan_frame::channel>{"channel"},
      member<&blfx::wlan_frame::flags>{"flags"},
      member<&blfx::wlan_frame::dir>{"dir"},
      member<&blfx::wlan_frame::radio_channel>{"radio_channel"},
      member<&blfx::wlan_frame::signal_strength>{"signal_strength"},
      member<&blfx::wlan_frame::signal_quality>{"signal_quality"},
      member<&blfx::wlan_frame::frame_length>{"frame_length"},
      member<&blfx::wlan_frame::frame_data>{"frame_data"},
      member<&blfx::wlan_frame::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::global_marker> {
  static constexpr const char* name = "blfx.GlobalMarker";
  static constexpr auto members = std::tuple{
      member<&blfx::global_marker::commented_event_type>{"commented_event_type"},
      member<&blfx::global_marker::foreground_color>{"foreground_color"},
      member<&blfx::global_marker::background_color>{"background_color"},
      member<&blfx::global_marker::is_relocatable>{"is_relocatable"},
      member<&blfx::global_marker::group_name_length>{"group_name_length"},
      member<&blfx::global_marker::marker_name_length>{"marker_name_length"},
      member<&blfx::global_marker::description_length>{"description_length"},
      member<&blfx::global_marker::group_name>{"group_name"},
      member<&blfx::global_marker::marker_name>{"marker_name"},
      member<&blfx::global_marker::description>{"description"},
      member<&blfx::global_marker::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::afdx_frame> {
  static constexpr const char* name = "blfx.AfdxFrame";
  static constexpr auto members = std::tuple{
      member<&blfx::afdx_frame::source_address>{"source_address"},
      member<&blfx::afdx_frame::channel>{"channel"},
      member<&blfx::afdx_frame::destination_address>{"destination_address"},
      member<&blfx::afdx_frame::dir>{"dir"},
      member<&blfx::afdx_frame::ether_type>{"ether_type"},
      member<&blfx::afdx_frame::tpid>{"tpid"},
      member<&blfx::afdx_frame::tci>{"tci"},
      member<&blfx::afdx_frame::eth_channel>{"eth_channel"},
      member<&blfx::afdx_frame::afdx_flags>{"afdx_flags"},
      member<&blfx::afdx_frame::bag_usec>{"bag_usec"},
      member<&blfx::afdx_frame::payload_length>{"payload_length"},
      member<&blfx::afdx_frame::payload>{"payload"},
      member<&blfx::afdx_frame::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::trigger_condition> {
  static constexpr const char* name = "blfx.TriggerCondition";
  static constexpr auto members = std::tuple{
      member<&blfx::trigger_condition::state>{"state"},
      member<&blfx::trigger_condition::trigger_block_name_length>{"trigger_block_name_length"},
      member<&blfx::trigger_condition::trigger_condition_length>{"trigger_condition_length"},
      member<&blfx::trigger_condition::trigger_block_name>{"trigger_block_name"},
      member<&blfx::trigger_condition::trigger_condition_text>{"trigger_condition_text"},
      member<&blfx::trigger_condition::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::test_structure> {
  static constexpr const char* name = "blfx.TestStructure";
  static constexpr auto members = std::tuple{
      member<&blfx::test_structure::executing_object_identity>{"executing_object_identity"},
      member<&blfx::test_structure::element_type>{"element_type"},
      member<&blfx::test_structure::unique_no>{"unique_no"},
      member<&blfx::test_structure::action>{"action"},
      member<&blfx::test_structure::verdict>{"verdict"},
      member<&blfx::test_structure::executing_object_name_length>{"executing_object_name_length"},
      member<&blfx::test_structure::name_length>{"name_length"},
      member<&blfx::test_structure::text_length>{"text_length"},
      member<&blfx::test_structure::executing_object_name>{"executing_object_name"},
      member<&blfx::test_structure::name>{"name"},
      member<&blfx::test_structure::text>{"text"},
      member<&blfx::test_structure::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::ethernet_status> {
  static constexpr const char* name = "blfx.EthernetStatus";
  static constexpr auto members = std::tuple{
      member<&blfx::ethernet_status::channel>{"channel"},
      member<&blfx::ethernet_status::flags>{"flags"},
      member<&blfx::ethernet_status::link_status>{"link_status"},
      member<&blfx::ethernet_status::ethernet_phy>{"ethernet_phy"},
      member<&blfx::ethernet_status::duplex>{"duplex"},
      member<&blfx::ethernet_status::mdi>{"mdi"},
      member<&blfx::ethernet_status::connector>{"connector"},
      member<&blfx::ethernet_status::clock_mode>{"clock_mode"},
      member<&blfx::ethernet_status::pairs>{"pairs"},
      member<&blfx::ethernet_status::hardware_channel>{"hardware_channel"},
      member<&blfx::ethernet_status::bitrate>{"bitrate"},
      member<&blfx::ethernet_status::link_up_duration>{"link_up_duration"},
      member<&blfx::ethernet_status::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::ethernet_phy_state> {
  static constexpr const char* name = "blfx.EthernetPhyState";
  static constexpr auto members = std::tuple{
      member<&blfx::ethernet_phy_state::channel>{"channel"},
      member<&blfx::ethernet_phy_state::flags>{"flags"},
      member<&blfx::ethernet_phy_state::phy_state>{"phy_state"},
      member<&blfx::ethernet_phy_state::phy_event>{"phy_event"},
      member<&blfx::ethernet_phy_state::hardware_channel>{"hardware_channel"},
      member<&blfx::ethernet_phy_state::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::ethernet_statistic> {
  static constexpr const char* name = "blfx.EthernetStatistic";
  static constexpr auto members = std::tuple{
      member<&blfx::ethernet_statistic::channel>{"channel"},
      member<&blfx::ethernet_statistic::rcv_ok_hw>{"rcv_ok_hw"},
      member<&blfx::ethernet_statistic::xmit_ok_hw>{"xmit_ok_hw"},
      member<&blfx::ethernet_statistic::rcv_error_hw>{"rcv_error_hw"},
      member<&blfx::ethernet_statistic::xmit_error_hw>{"xmit_error_hw"},
      member<&blfx::ethernet_statistic::rcv_bytes_hw>{"rcv_bytes_hw"},
      member<&blfx::ethernet_statistic::xmit_bytes_hw>{"xmit_bytes_hw"},
      member<&blfx::ethernet_statistic::rcv_no_buffer_hw>{"rcv_no_buffer_hw"},
      member<&blfx::ethernet_statistic::sqi>{"sqi"},
      member<&blfx::ethernet_statistic::hardware_channel>{"hardware_channel"},
      member<&blfx::ethernet_statistic::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::macsec_status> {
  static constexpr const char* name = "blfx.MacsecStatus";
  static constexpr auto members = std::tuple{
      member<&blfx::macsec_status::channel>{"channel"},
      member<&blfx::macsec_status::flags>{"flags"},
      member<&blfx::macsec_status::link_status>{"link_status"},
      member<&blfx::macsec_status::addr>{"addr"},
      member<&blfx::macsec_status::port>{"port"},
      member<&blfx::macsec_status::an>{"an"},
      member<&blfx::macsec_status::hardware_channel>{"hardware_channel"},
      member<&blfx::macsec_status::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::ten_base_t1s_status> {
  static constexpr const char* name = "blfx.TenBaseT1sStatus";
  static constexpr auto members = std::tuple{
      member<&blfx::ten_base_t1s_status::channel>{"channel"},
      member<&blfx::ten_base_t1s_status::status_field>{"status_field"},
      member<&blfx::ten_base_t1s_status::hardware_channel>{"hardware_channel"},
      member<&blfx::ten_base_t1s_status::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::ten_base_t1s_statistic> {
  static constexpr const char* name = "blfx.TenBaseT1sStatistic";
  static constexpr auto members = std::tuple{
      member<&blfx::ten_base_t1s_statistic::channel>{"channel"},
      member<&blfx::ten_base_t1s_statistic::remote_jabber_count>{"remote_jabber_count"},
      member<&blfx::ten_base_t1s_statistic::corrupted_transmit_count>{"corrupted_transmit_count"},
      member<&blfx::ten_base_t1s_statistic::hardware_channel>{"hardware_channel"},
      member<&blfx::ten_base_t1s_statistic::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::ten_base_t1s_cycle_statistic> {
  static constexpr const char* name = "blfx.TenBaseT1sCycleStatistic";
  static constexpr auto members = std::tuple{
      member<&blfx::ten_base_t1s_cycle_statistic::channel>{"channel"},
      member<&blfx::ten_base_t1s_cycle_statistic::cycle_counter>{"cycle_counter"},
      member<&blfx::ten_base_t1s_cycle_statistic::observed_empty_cycles>{"observed_empty_cycles"},
      member<&blfx::ten_base_t1s_cycle_statistic::observed_cycles>{"observed_cycles"},
      member<&blfx::ten_base_t1s_cycle_statistic::curr_shortest_cycle_time>{"curr_shortest_cycle_time"},
      member<&blfx::ten_base_t1s_cycle_statistic::curr_longest_cycle_time>{"curr_longest_cycle_time"},
      member<&blfx::ten_base_t1s_cycle_statistic::flags>{"flags"},
      member<&blfx::ten_base_t1s_cycle_statistic::hardware_channel>{"hardware_channel"},
      member<&blfx::ten_base_t1s_cycle_statistic::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::ethernet_frame> {
  static constexpr const char* name = "blfx.EthernetFrame";
  static constexpr auto members = std::tuple{
      member<&blfx::ethernet_frame::source_address>{"source_address"},
      member<&blfx::ethernet_frame::channel>{"channel"},
      member<&blfx::ethernet_frame::destination_address>{"destination_address"},
      member<&blfx::ethernet_frame::dir>{"dir"},
      member<&blfx::ethernet_frame::ether_type>{"ether_type"},
      member<&blfx::ethernet_frame::tpid>{"tpid"},
      member<&blfx::ethernet_frame::tci>{"tci"},
      member<&blfx::ethernet_frame::payload_length>{"payload_length"},
      member<&blfx::ethernet_frame::payload>{"payload"},
      member<&blfx::ethernet_frame::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::ethernet_rx_error> {
  static constexpr const char* name = "blfx.EthernetRxError";
  static constexpr auto members = std::tuple{
      member<&blfx::ethernet_rx_error::struct_length>{"struct_length"},
      member<&blfx::ethernet_rx_error::channel>{"channel"},
      member<&blfx::ethernet_rx_error::dir>{"dir"},
      member<&blfx::ethernet_rx_error::hardware_channel>{"hardware_channel"},
      member<&blfx::ethernet_rx_error::fcs>{"fcs"},
      member<&blfx::ethernet_rx_error::frame_data_length>{"frame_data_length"},
      member<&blfx::ethernet_rx_error::reserved_46>{"reserved_46"},
      member<&blfx::ethernet_rx_error::error>{"error"},
      member<&blfx::ethernet_rx_error::frame_data>{"frame_data"},
      member<&blfx::ethernet_rx_error::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::ethernet_frame_ex> {
  static constexpr const char* name = "blfx.EthernetFrameEx";
  static constexpr auto members = std::tuple{
      member<&blfx::ethernet_frame_ex::struct_length>{"struct_length"},
      member<&blfx::ethernet_frame_ex::flags>{"flags"},
      member<&blfx::ethernet_frame_ex::channel>{"channel"},
      member<&blfx::ethernet_frame_ex::hardware_channel>{"hardware_channel"},
      member<&blfx::ethernet_frame_ex::frame_duration>{"frame_duration"},
      member<&blfx::ethernet_frame_ex::frame_checksum>{"frame_checksum"},
      member<&blfx::ethernet_frame_ex::dir>{"dir"},
      member<&blfx::ethernet_frame_ex::frame_length>{"frame_length"},
      member<&blfx::ethernet_frame_ex::frame_handle>{"frame_handle"},
      member<&blfx::ethernet_frame_ex::reserved>{"reserved"},
      member<&blfx::ethernet_frame_ex::frame_data>{"frame_data"},
      member<&blfx::ethernet_frame_ex::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::ethernet_error_ex> {
  static constexpr const char* name = "blfx.EthernetErrorEx";
  static constexpr auto members = std::tuple{
      member<&blfx::ethernet_error_ex::struct_length>{"struct_length"},
      member<&blfx::ethernet_error_ex::flags>{"flags"},
      member<&blfx::ethernet_error_ex::channel>{"channel"},
      member<&blfx::ethernet_error_ex::hardware_channel>{"hardware_channel"},
      member<&blfx::ethernet_error_ex::frame_duration>{"frame_duration"},
      member<&blfx::ethernet_error_ex::frame_checksum>{"frame_checksum"},
      member<&blfx::ethernet_error_ex::dir>{"dir"},
      member<&blfx::ethernet_error_ex::frame_length>{"frame_length"},
      member<&blfx::ethernet_error_ex::frame_handle>{"frame_handle"},
      member<&blfx::ethernet_error_ex::error>{"error"},
      member<&blfx::ethernet_error_ex::frame_data>{"frame_data"},
      member<&blfx::ethernet_error_ex::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::flexray_v6_start_cycle_event> {
  static constexpr const char* name = "blfx.FlexrayV6StartCycleEvent";
  static constexpr auto members = std::tuple{
      member<&blfx::flexray_v6_start_cycle_event::channel>{"channel"},
      member<&blfx::flexray_v6_start_cycle_event::dir>{"dir"},
      member<&blfx::flexray_v6_start_cycle_event::low_time>{"low_time"},
      member<&blfx::flexray_v6_start_cycle_event::fpga_tick>{"fpga_tick"},
      member<&blfx::flexray_v6_start_cycle_event::fpga_tick_overflow>{"fpga_tick_overflow"},
      member<&blfx::flexray_v6_start_cycle_event::client_index>{"client_index"},
      member<&blfx::flexray_v6_start_cycle_event::cluster_time>{"cluster_time"},
      member<&blfx::flexray_v6_start_cycle_event::data_bytes>{"data_bytes"},
      member<&blfx::flexray_v6_start_cycle_event::reserved>{"reserved"},
      member<&blfx::flexray_v6_start_cycle_event::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::flexray_v6_message> {
  static constexpr const char* name = "blfx.FlexrayV6Message";
  static constexpr auto members = std::tuple{
      member<&blfx::flexray_v6_message::channel>{"channel"},
      member<&blfx::flexray_v6_message::dir>{"dir"},
      member<&blfx::flexray_v6_message::low_time>{"low_time"},
      member<&blfx::flexray_v6_message::fpga_tick>{"fpga_tick"},
      member<&blfx::flexray_v6_message::fpga_tick_overflow>{"fpga_tick_overflow"},
      member<&blfx::flexray_v6_message::client_index>{"client_index"},
      member<&blfx::flexray_v6_message::cluster_time>{"cluster_time"},
      member<&blfx::flexray_v6_message::frame_id>{"frame_id"},
      member<&blfx::flexray_v6_message::header_crc>{"header_crc"},
      member<&blfx::flexray_v6_message::frame_state>{"frame_state"},
      member<&blfx::flexray_v6_message::length>{"length"},
      member<&blfx::flexray_v6_message::cycle>{"cycle"},
      member<&blfx::flexray_v6_message::header_bit_mask>{"header_bit_mask"},
      member<&blfx::flexray_v6_message::reserved1>{"reserved1"},
      member<&blfx::flexray_v6_message::reserved2>{"reserved2"},
      member<&blfx::flexray_v6_message::data_bytes>{"data_bytes"},
      member<&blfx::flexray_v6_message::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::flexray_vfr_receive_msg> {
  static constexpr const char* name = "blfx.FlexrayVfrReceiveMsg";
  static constexpr auto members = std::tuple{
      member<&blfx::flexray_vfr_receive_msg::channel>{"channel"},
      member<&blfx::flexray_vfr_receive_msg::version>{"version"},
      member<&blfx::flexray_vfr_receive_msg::channel_mask>{"channel_mask"},
      member<&blfx::flexray_vfr_receive_msg::dir>{"dir"},
      member<&blfx::flexray_vfr_receive_msg::client_index>{"client_index"},
      member<&blfx::flexray_vfr_receive_msg::cluster_no>{"cluster_no"},
      member<&blfx::flexray_vfr_receive_msg::frame_id>{"frame_id"},
      member<&blfx::flexray_vfr_receive_msg::header_crc1>{"header_crc1"},
      member<&blfx::flexray_vfr_receive_msg::header_crc2>{"header_crc2"},
      member<&blfx::flexray_vfr_receive_msg::byte_count>{"byte_count"},
      member<&blfx::flexray_vfr_receive_msg::data_count>{"data_count"},
      member<&blfx::flexray_vfr_receive_msg::cycle>{"cycle"},
      member<&blfx::flexray_vfr_receive_msg::tag>{"tag"},
      member<&blfx::flexray_vfr_receive_msg::data>{"data"},
      member<&blfx::flexray_vfr_receive_msg::frame_flags>{"frame_flags"},
      member<&blfx::flexray_vfr_receive_msg::app_parameter>{"app_parameter"},
      member<&blfx::flexray_vfr_receive_msg::data_bytes>{"data_bytes"},
      member<&blfx::flexray_vfr_receive_msg::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::flexray_vfr_receive_msg_ex> {
  static constexpr const char* name = "blfx.FlexrayVfrReceiveMsgEx";
  static constexpr auto members = std::tuple{
      member<&blfx::flexray_vfr_receive_msg_ex::channel>{"channel"},
      member<&blfx::flexray_vfr_receive_msg_ex::version>{"version"},
      member<&blfx::flexray_vfr_receive_msg_ex::channel_mask>{"channel_mask"},
      member<&blfx::flexray_vfr_receive_msg_ex::dir>{"dir"},
      member<&blfx::flexray_vfr_receive_msg_ex::client_index>{"client_index"},
      member<&blfx::flexray_vfr_receive_msg_ex::cluster_no>{"cluster_no"},
      member<&blfx::flexray_vfr_receive_msg_ex::frame_id>{"frame_id"},
      member<&blfx::flexray_vfr_receive_msg_ex::header_crc1>{"header_crc1"},
      member<&blfx::flexray_vfr_receive_msg_ex::header_crc2>{"header_crc2"},
      member<&blfx::flexray_vfr_receive_msg_ex::byte_count>{"byte_count"},
      member<&blfx::flexray_vfr_receive_msg_ex::data_count>{"data_count"},
      member<&blfx::flexray_vfr_receive_msg_ex::cycle>{"cycle"},
      member<&blfx::flexray_vfr_receive_msg_ex::tag>{"tag"},
      member<&blfx::flexray_vfr_receive_msg_ex::data>{"data"},
      member<&blfx::flexray_vfr_receive_msg_ex::frame_flags>{"frame_flags"},
      member<&blfx::flexray_vfr_receive_msg_ex::app_parameter>{"app_parameter"},
      member<&blfx::flexray_vfr_receive_msg_ex::frame_crc>{"frame_crc"},
      member<&blfx::flexray_vfr_receive_msg_ex::frame_length_ns>{"frame_length_ns"},
      member<&blfx::flexray_vfr_receive_msg_ex::frame_id1>{"frame_id1"},
      member<&blfx::flexray_vfr_receive_msg_ex::pdu_offset>{"pdu_offset"},
      member<&blfx::flexray_vfr_receive_msg_ex::blf_log_mask>{"blf_log_mask"},
      member<&blfx::flexray_vfr_receive_msg_ex::reserved_w>{"reserved_w"},
      member<&blfx::flexray_vfr_receive_msg_ex::reserved>{"reserved"},
      member<&blfx::flexray_vfr_receive_msg_ex::data_bytes>{"data_bytes"},
      member<&blfx::flexray_vfr_receive_msg_ex::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::flexray_vfr_start_cycle> {
  static constexpr const char* name = "blfx.FlexrayVfrStartCycle";
  static constexpr auto members = std::tuple{
      member<&blfx::flexray_vfr_start_cycle::channel>{"channel"},
      member<&blfx::flexray_vfr_start_cycle::version>{"version"},
      member<&blfx::flexray_vfr_start_cycle::channel_mask>{"channel_mask"},
      member<&blfx::flexray_vfr_start_cycle::dir>{"dir"},
      member<&blfx::flexray_vfr_start_cycle::cycle>{"cycle"},
      member<&blfx::flexray_vfr_start_cycle::client_index>{"client_index"},
      member<&blfx::flexray_vfr_start_cycle::cluster_no>{"cluster_no"},
      member<&blfx::flexray_vfr_start_cycle::nm_size>{"nm_size"},
      member<&blfx::flexray_vfr_start_cycle::data_bytes>{"data_bytes"},
      member<&blfx::flexray_vfr_start_cycle::tag>{"tag"},
      member<&blfx::flexray_vfr_start_cycle::data>{"data"},
      member<&blfx::flexray_vfr_start_cycle::reserved>{"reserved"},
      member<&blfx::flexray_vfr_start_cycle::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::flexray_vfr_status> {
  static constexpr const char* name = "blfx.FlexrayVfrStatus";
  static constexpr auto members = std::tuple{
      member<&blfx::flexray_vfr_status::channel>{"channel"},
      member<&blfx::flexray_vfr_status::version>{"version"},
      member<&blfx::flexray_vfr_status::channel_mask>{"channel_mask"},
      member<&blfx::flexray_vfr_status::cycle>{"cycle"},
      member<&blfx::flexray_vfr_status::client_index>{"client_index"},
      member<&blfx::flexray_vfr_status::cluster_no>{"cluster_no"},
      member<&blfx::flexray_vfr_status::wus>{"wus"},
      member<&blfx::flexray_vfr_status::cc_sync_state>{"cc_sync_state"},
      member<&blfx::flexray_vfr_status::tag>{"tag"},
      member<&blfx::flexray_vfr_status::data>{"data"},
      member<&blfx::flexray_vfr_status::reserved>{"reserved"},
      member<&blfx::flexray_vfr_status::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::flexray_vfr_error> {
  static constexpr const char* name = "blfx.FlexrayVfrError";
  static constexpr auto members = std::tuple{
      member<&blfx::flexray_vfr_error::channel>{"channel"},
      member<&blfx::flexray_vfr_error::version>{"version"},
      member<&blfx::flexray_vfr_error::channel_mask>{"channel_mask"},
      member<&blfx::flexray_vfr_error::cycle>{"cycle"},
      member<&blfx::flexray_vfr_error::client_index>{"client_index"},
      member<&blfx::flexray_vfr_error::cluster_no>{"cluster_no"},
      member<&blfx::flexray_vfr_error::tag>{"tag"},
      member<&blfx::flexray_vfr_error::data>{"data"},
      member<&blfx::flexray_vfr_error::reserved>{"reserved"},
      member<&blfx::flexray_vfr_error::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::lin_message> {
  static constexpr const char* name = "blfx.LinMessage";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_message::channel>{"channel"},
      member<&blfx::lin_message::id>{"id"},
      member<&blfx::lin_message::dlc>{"dlc"},
      member<&blfx::lin_message::data>{"data"},
      member<&blfx::lin_message::fsm_id>{"fsm_id"},
      member<&blfx::lin_message::fsm_state>{"fsm_state"},
      member<&blfx::lin_message::header_time>{"header_time"},
      member<&blfx::lin_message::full_time>{"full_time"},
      member<&blfx::lin_message::crc>{"crc"},
      member<&blfx::lin_message::dir>{"dir"},
      member<&blfx::lin_message::reserved>{"reserved"},
      member<&blfx::lin_message::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::lin_crc_error> {
  static constexpr const char* name = "blfx.LinCrcError";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_crc_error::channel>{"channel"},
      member<&blfx::lin_crc_error::id>{"id"},
      member<&blfx::lin_crc_error::dlc>{"dlc"},
      member<&blfx::lin_crc_error::data>{"data"},
      member<&blfx::lin_crc_error::fsm_id>{"fsm_id"},
      member<&blfx::lin_crc_error::fsm_state>{"fsm_state"},
      member<&blfx::lin_crc_error::header_time>{"header_time"},
      member<&blfx::lin_crc_error::full_time>{"full_time"},
      member<&blfx::lin_crc_error::crc>{"crc"},
      member<&blfx::lin_crc_error::dir>{"dir"},
      member<&blfx::lin_crc_error::reserved>{"reserved"},
      member<&blfx::lin_crc_error::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::lin_receive_error> {
  static constexpr const char* name = "blfx.LinReceiveError";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_receive_error::channel>{"channel"},
      member<&blfx::lin_receive_error::id>{"id"},
      member<&blfx::lin_receive_error::dlc>{"dlc"},
      member<&blfx::lin_receive_error::fsm_id>{"fsm_id"},
      member<&blfx::lin_receive_error::fsm_state>{"fsm_state"},
      member<&blfx::lin_receive_error::header_time>{"header_time"},
      member<&blfx::lin_receive_error::full_time>{"full_time"},
      member<&blfx::lin_receive_error::state_reason>{"state_reason"},
      member<&blfx::lin_receive_error::offending_byte>{"offending_byte"},
      member<&blfx::lin_receive_error::short_error>{"short_error"},
      member<&blfx::lin_receive_error::timeout_during_dlc_detection>{"timeout_during_dlc_detection"},
      member<&blfx::lin_receive_error::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::lin_send_error> {
  static constexpr const char* name = "blfx.LinSendError";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_send_error::channel>{"channel"},
      member<&blfx::lin_send_error::id>{"id"},
      member<&blfx::lin_send_error::dlc>{"dlc"},
      member<&blfx::lin_send_error::fsm_id>{"fsm_id"},
      member<&blfx::lin_send_error::fsm_state>{"fsm_state"},
      member<&blfx::lin_send_error::header_time>{"header_time"},
      member<&blfx::lin_send_error::full_time>{"full_time"},
      member<&blfx::lin_send_error::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::lin_sync_error> {
  static constexpr const char* name = "blfx.LinSyncError";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_sync_error::channel>{"channel"},
      member<&blfx::lin_sync_error::dummy>{"dummy"},
      member<&blfx::lin_sync_error::time_diff>{"time_diff"},
      member<&blfx::lin_sync_error::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::lin_wakeup_event> {
  static constexpr const char* name = "blfx.LinWakeupEvent";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_wakeup_event::channel>{"channel"},
      member<&blfx::lin_wakeup_event::signal>{"signal"},
      member<&blfx::lin_wakeup_event::external>{"external"},
      member<&blfx::lin_wakeup_event::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::lin_spike_event> {
  static constexpr const char* name = "blfx.LinSpikeEvent";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_spike_event::channel>{"channel"},
      member<&blfx::lin_spike_event::width>{"width"},
      member<&blfx::lin_spike_event::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::lin_long_dom_signal_event> {
  static constexpr const char* name = "blfx.LinLongDomSignalEvent";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_long_dom_signal_event::lin_bus_event>{"lin_bus_event"},
      member<&blfx::lin_long_dom_signal_event::signal_state>{"signal_state"},
      member<&blfx::lin_long_dom_signal_event::reserved>{"reserved"},
      member<&blfx::lin_long_dom_signal_event::trailing>{"trailing"},
      member<&channel_of<blfx::lin_long_dom_signal_event>>{"channel"},
  };
};

template <>
struct typed<blfx::lin_statistic_event> {
  static constexpr const char* name = "blfx.LinStatisticEvent";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_statistic_event::channel>{"channel"},
      member<&blfx::lin_statistic_event::bus_load>{"bus_load"},
      member<&blfx::lin_statistic_event::bursts_total>{"bursts_total"},
      member<&blfx::lin_statistic_event::bursts_overrun>{"bursts_overrun"},
      member<&blfx::lin_statistic_event::frames_sent>{"frames_sent"},
      member<&blfx::lin_statistic_event::frames_received>{"frames_received"},
      member<&blfx::lin_statistic_event::frames_unanswered>{"frames_unanswered"},
      member<&blfx::lin_statistic_event::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::lin_wakeup_event2> {
  static constexpr const char* name = "blfx.LinWakeupEvent2";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_wakeup_event2::lin_bus_event>{"lin_bus_event"},
      member<&blfx::lin_wakeup_event2::length_info>{"length_info"},
      member<&blfx::lin_wakeup_event2::signal>{"signal"},
      member<&blfx::lin_wakeup_event2::external>{"external"},
      member<&blfx::lin_wakeup_event2::reserved>{"reserved"},
      member<&blfx::lin_wakeup_event2::trailing>{"trailing"},
      member<&channel_of<blfx::lin_wakeup_event2>>{"channel"},
  };
};

template <>
struct typed<blfx::lin_spike_event2> {
  static constexpr const char* name = "blfx.LinSpikeEvent2";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_spike_event2::lin_bus_event>{"lin_bus_event"},
      member<&blfx::lin_spike_event2::width>{"width"},
      member<&blfx::lin_spike_event2::internal>{"internal"},
      member<&blfx::lin_spike_event2::reserved>{"reserved"},
      member<&blfx::lin_spike_event2::trailing>{"trailing"},
      member<&channel_of<blfx::lin_spike_event2>>{"channel"},
  };
};

template <>
struct typed<blfx::lin_long_dom_signal_event2> {
  static constexpr const char* name = "blfx.LinLongDomSignalEvent2";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_long_dom_signal_event2::lin_bus_event>{"lin_bus_event"},
      member<&blfx::lin_long_dom_signal_event2::signal_state>{"signal_state"},
      member<&blfx::lin_long_dom_signal_event2::reserved>{"reserved"},
      member<&blfx::lin_long_dom_signal_event2::length>{"length"},
      member<&blfx::lin_long_dom_signal_event2::trailing>{"trailing"},
      member<&channel_of<blfx::lin_long_dom_signal_event2>>{"channel"},
  };
};

template <>
struct typed<blfx::lin_dlc_info> {
  static constexpr const char* name = "blfx.LinDlcInfo";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_dlc_info::channel>{"channel"},
      member<&blfx::lin_dlc_info::id>{"id"},
      member<&blfx::lin_dlc_info::dlc>{"dlc"},
      member<&blfx::lin_dlc_info::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::lin_checksum_info> {
  static constexpr const char* name = "blfx.LinChecksumInfo";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_checksum_info::channel>{"channel"},
      member<&blfx::lin_checksum_info::id>{"id"},
      member<&blfx::lin_checksum_info::checksum_model>{"checksum_model"},
      member<&blfx::lin_checksum_info::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::lin_slave_timeout> {
  static constexpr const char* name = "blfx.LinSlaveTimeout";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_slave_timeout::channel>{"channel"},
      member<&blfx::lin_slave_timeout::slave_id>{"slave_id"},
      member<&blfx::lin_slave_timeout::state_id>{"state_id"},
      member<&blfx::lin_slave_timeout::follow_state_id>{"follow_state_id"},
      member<&blfx::lin_slave_timeout::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::lin_baudrate_event> {
  static constexpr const char* name = "blfx.LinBaudrateEvent";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_baudrate_event::channel>{"channel"},
      member<&blfx::lin_baudrate_event::dummy>{"dummy"},
      member<&blfx::lin_baudrate_event::baudrate>{"baudrate"},
      member<&blfx::lin_baudrate_event::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::lin_sleep_mode_event> {
  static constexpr const char* name = "blfx.LinSleepModeEvent";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_sleep_mode_event::channel>{"channel"},
      member<&blfx::lin_sleep_mode_event::reason>{"reason"},
      member<&blfx::lin_sleep_mode_event::flags>{"flags"},
      member<&blfx::lin_sleep_mode_event::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::lin_unexpected_wakeup> {
  static constexpr const char* name = "blfx.LinUnexpectedWakeup";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_unexpected_wakeup::lin_bus_event>{"lin_bus_event"},
      member<&blfx::lin_unexpected_wakeup::width>{"width"},
      member<&blfx::lin_unexpected_wakeup::signal>{"signal"},
      member<&blfx::lin_unexpected_wakeup::reserved>{"reserved"},
      member<&blfx::lin_unexpected_wakeup::trailing>{"trailing"},
      member<&channel_of<blfx::lin_unexpected_wakeup>>{"channel"},
  };
};

template <>
struct typed<blfx::lin_disturbance_event> {
  static constexpr const char* name = "blfx.LinDisturbanceEvent";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_disturbance_event::channel>{"channel"},
      member<&blfx::lin_disturbance_event::id>{"id"},
      member<&blfx::lin_disturbance_event::disturbing_frame_id>{"disturbing_frame_id"},
      member<&blfx::lin_disturbance_event::disturbance_type>{"disturbance_type"},
      member<&blfx::lin_disturbance_event::byte_index>{"byte_index"},
      member<&blfx::lin_disturbance_event::bit_index>{"bit_index"},
      member<&blfx::lin_disturbance_event::bit_offset_in_sixteenth_bits>{"bit_offset_in_sixteenth_bits"},
      member<&blfx::lin_disturbance_event::disturbance_length_in_sixteenth_bits>{"disturbance_length_in_sixteenth_bits"},
      member<&blfx::lin_disturbance_event::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::lin_sync_error2> {
  static constexpr const char* name = "blfx.LinSyncError2";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_sync_error2::lin_synch_field_event>{"lin_synch_field_event"},
      member<&blfx::lin_sync_error2::time_diff>{"time_diff"},
      member<&blfx::lin_sync_error2::trailing>{"trailing"},
      member<&channel_of<blfx::lin_sync_error2>>{"channel"},
  };
};

template <>
struct typed<blfx::lin_short_or_slow_response> {
  static constexpr const char* name = "blfx.LinShortOrSlowResponse";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_short_or_slow_response::lin_timestamp_event>{"lin_timestamp_event"},
      member<&blfx::lin_short_or_slow_response::number_or_resp_bytes>{"number_or_resp_bytes"},
      member<&blfx::lin_short_or_slow_response::resp_bytes>{"resp_bytes"},
      member<&blfx::lin_short_or_slow_response::slow_response>{"slow_response"},
      member<&blfx::lin_short_or_slow_response::interrupted_by_break>{"interrupted_by_break"},
      member<&blfx::lin_short_or_slow_response::reserved>{"reserved"},
      member<&blfx::lin_short_or_slow_response::trailing>{"trailing"},
      member<&channel_of<blfx::lin_short_or_slow_response>>{"channel"},
  };
};

template <>
struct typed<blfx::lin_short_or_slow_response2> {
  static constexpr const char* name = "blfx.LinShortOrSlowResponse2";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_short_or_slow_response2::lin_timestamp_event>{"lin_timestamp_event"},
      member<&blfx::lin_short_or_slow_response2::number_or_resp_bytes>{"number_or_resp_bytes"},
      member<&blfx::lin_short_or_slow_response2::resp_bytes>{"resp_bytes"},
      member<&blfx::lin_short_or_slow_response2::slow_response>{"slow_response"},
      member<&blfx::lin_short_or_slow_response2::interrupted_by_break>{"interrupted_by_break"},
      member<&blfx::lin_short_or_slow_response2::reserved>{"reserved"},
      member<&blfx::lin_short_or_slow_response2::exact_header_baudrate>{"exact_header_baudrate"},
      member<&blfx::lin_short_or_slow_response2::early_stopbit_offset>{"early_stopbit_offset"},
      member<&blfx::lin_short_or_slow_response2::trailing>{"trailing"},
      member<&channel_of<blfx::lin_short_or_slow_response2>>{"channel"},
  };
};

template <>
struct typed<blfx::lin_scheduler_mode_change> {
  static constexpr const char* name = "blfx.LinSchedulerModeChange";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_scheduler_mode_change::channel>{"channel"},
      member<&blfx::lin_scheduler_mode_change::old_mode>{"old_mode"},
      member<&blfx::lin_scheduler_mode_change::new_mode>{"new_mode"},
      member<&blfx::lin_scheduler_mode_change::old_slot>{"old_slot"},
      member<&blfx::lin_scheduler_mode_change::new_slot>{"new_slot"},
      member<&blfx::lin_scheduler_mode_change::first_event_after_wake_up>{"first_event_after_wake_up"},
      member<&blfx::lin_scheduler_mode_change::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::lin_message2> {
  static constexpr const char* name = "blfx.LinMessage2";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_message2::lin_timestamp_event>{"lin_timestamp_event"},
      member<&blfx::lin_message2::data>{"data"},
      member<&blfx::lin_message2::crc>{"crc"},
      member<&blfx::lin_message2::dir>{"dir"},
      member<&blfx::lin_message2::simulated>{"simulated"},
      member<&blfx::lin_message2::is_etf>{"is_etf"},
      member<&blfx::lin_message2::etf_assoc_index>{"etf_assoc_index"},
      member<&blfx::lin_message2::etf_assoc_etf_id>{"etf_assoc_etf_id"},
      member<&blfx::lin_message2::fsm_id>{"fsm_id"},
      member<&blfx::lin_message2::fsm_state>{"fsm_state"},
      member<&blfx::lin_message2::reserved>{"reserved"},
      member<&blfx::lin_message2::resp_baudrate>{"resp_baudrate"},
      member<&blfx::lin_message2::exact_header_baudrate>{"exact_header_baudrate"},
      member<&blfx::lin_message2::early_stopbit_offset>{"early_stopbit_offset"},
      member<&blfx::lin_message2::early_stopbit_offset_response>{"early_stopbit_offset_response"},
      member<&blfx::lin_message2::trailing>{"trailing"},
      member<&channel_of<blfx::lin_message2>>{"channel"},
  };
};

template <>
struct typed<blfx::lin_send_error2> {
  static constexpr const char* name = "blfx.LinSendError2";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_send_error2::lin_msg_descr_event>{"lin_msg_descr_event"},
      member<&blfx::lin_send_error2::eoh>{"eoh"},
      member<&blfx::lin_send_error2::is_etf>{"is_etf"},
      member<&blfx::lin_send_error2::fsm_id>{"fsm_id"},
      member<&blfx::lin_send_error2::fsm_state>{"fsm_state"},
      member<&blfx::lin_send_error2::reserved>{"reserved"},
      member<&blfx::lin_send_error2::reserved2>{"reserved2"},
      member<&blfx::lin_send_error2::exact_header_baudrate>{"exact_header_baudrate"},
      member<&blfx::lin_send_error2::early_stopbit_offset>{"early_stopbit_offset"},
      member<&blfx::lin_send_error2::trailing>{"trailing"},
      member<&channel_of<blfx::lin_send_error2>>{"channel"},
  };
};

template <>
struct typed<blfx::lin_crc_error2> {
  static constexpr const char* name = "blfx.LinCrcError2";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_crc_error2::lin_timestamp_event>{"lin_timestamp_event"},
      member<&blfx::lin_crc_error2::data>{"data"},
      member<&blfx::lin_crc_error2::crc>{"crc"},
      member<&blfx::lin_crc_error2::dir>{"dir"},
      member<&blfx::lin_crc_error2::fsm_id>{"fsm_id"},
      member<&blfx::lin_crc_error2::fsm_state>{"fsm_state"},
      member<&blfx::lin_crc_error2::simulated>{"simulated"},
      member<&blfx::lin_crc_error2::reserved>{"reserved"},
      member<&blfx::lin_crc_error2::resp_baudrate>{"resp_baudrate"},
      member<&blfx::lin_crc_error2::reserved2>{"reserved2"},
      member<&blfx::lin_crc_error2::exact_header_baudrate>{"exact_header_baudrate"},
      member<&blfx::lin_crc_error2::early_stopbit_offset>{"early_stopbit_offset"},
      member<&blfx::lin_crc_error2::early_stopbit_offset_response>{"early_stopbit_offset_response"},
      member<&blfx::lin_crc_error2::trailing>{"trailing"},
      member<&channel_of<blfx::lin_crc_error2>>{"channel"},
  };
};

template <>
struct typed<blfx::lin_receive_error2> {
  static constexpr const char* name = "blfx.LinReceiveError2";
  static constexpr auto members = std::tuple{
      member<&blfx::lin_receive_error2::lin_timestamp_event>{"lin_timestamp_event"},
      member<&blfx::lin_receive_error2::data>{"data"},
      member<&blfx::lin_receive_error2::fsm_id>{"fsm_id"},
      member<&blfx::lin_receive_error2::fsm_state>{"fsm_state"},
      member<&blfx::lin_receive_error2::state_reason>{"state_reason"},
      member<&blfx::lin_receive_error2::offending_byte>{"offending_byte"},
      member<&blfx::lin_receive_error2::short_error>{"short_error"},
      member<&blfx::lin_receive_error2::timeout_during_dlc_detection>{"timeout_during_dlc_detection"},
      member<&blfx::lin_receive_error2::is_etf>{"is_etf"},
      member<&blfx::lin_receive_error2::has_databytes>{"has_databytes"},
      member<&blfx::lin_receive_error2::resp_baudrate>{"resp_baudrate"},
      member<&blfx::lin_receive_error2::reserved>{"reserved"},
      member<&blfx::lin_receive_error2::exact_header_baudrate>{"exact_header_baudrate"},
      member<&blfx::lin_receive_error2::early_stopbit_offset>{"early_stopbit_offset"},
      member<&blfx::lin_receive_error2::early_stopbit_offset_response>{"early_stopbit_offset_response"},
      member<&blfx::lin_receive_error2::trailing>{"trailing"},
      member<&channel_of<blfx::lin_receive_error2>>{"channel"},
  };
};

template <>
struct typed<blfx::most_spy> {
  static constexpr const char* name = "blfx.MostSpy";
  static constexpr auto members = std::tuple{
      member<&blfx::most_spy::channel>{"channel"},
      member<&blfx::most_spy::dir>{"dir"},
      member<&blfx::most_spy::reserved_35>{"reserved_35"},
      member<&blfx::most_spy::source_adr>{"source_adr"},
      member<&blfx::most_spy::dest_adr>{"dest_adr"},
      member<&blfx::most_spy::msg>{"msg"},
      member<&blfx::most_spy::reserved_61>{"reserved_61"},
      member<&blfx::most_spy::r_typ>{"r_typ"},
      member<&blfx::most_spy::r_typ_adr>{"r_typ_adr"},
      member<&blfx::most_spy::state>{"state"},
      member<&blfx::most_spy::reserved_66>{"reserved_66"},
      member<&blfx::most_spy::ack_nack>{"ack_nack"},
      member<&blfx::most_spy::crc>{"crc"},
      member<&blfx::most_spy::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most_ctrl> {
  static constexpr const char* name = "blfx.MostCtrl";
  static constexpr auto members = std::tuple{
      member<&blfx::most_ctrl::channel>{"channel"},
      member<&blfx::most_ctrl::dir>{"dir"},
      member<&blfx::most_ctrl::reserved_35>{"reserved_35"},
      member<&blfx::most_ctrl::source_adr>{"source_adr"},
      member<&blfx::most_ctrl::dest_adr>{"dest_adr"},
      member<&blfx::most_ctrl::msg>{"msg"},
      member<&blfx::most_ctrl::reserved_61>{"reserved_61"},
      member<&blfx::most_ctrl::r_typ>{"r_typ"},
      member<&blfx::most_ctrl::r_typ_adr>{"r_typ_adr"},
      member<&blfx::most_ctrl::state>{"state"},
      member<&blfx::most_ctrl::reserved_66>{"reserved_66"},
      member<&blfx::most_ctrl::ack_nack>{"ack_nack"},
      member<&blfx::most_ctrl::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most_light_lock> {
  static constexpr const char* name = "blfx.MostLightLock";
  static constexpr auto members = std::tuple{
      member<&blfx::most_light_lock::channel>{"channel"},
      member<&blfx::most_light_lock::state>{"state"},
      member<&blfx::most_light_lock::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most_statistic> {
  static constexpr const char* name = "blfx.MostStatistic";
  static constexpr auto members = std::tuple{
      member<&blfx::most_statistic::channel>{"channel"},
      member<&blfx::most_statistic::pkt_cnt>{"pkt_cnt"},
      member<&blfx::most_statistic::frm_cnt>{"frm_cnt"},
      member<&blfx::most_statistic::light_cnt>{"light_cnt"},
      member<&blfx::most_statistic::buffer_level>{"buffer_level"},
      member<&blfx::most_statistic::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most_hw_mode> {
  static constexpr const char* name = "blfx.MostHwMode";
  static constexpr auto members = std::tuple{
      member<&blfx::most_hw_mode::channel>{"channel"},
      member<&blfx::most_hw_mode::reserved_42>{"reserved_42"},
      member<&blfx::most_hw_mode::hw_mode>{"hw_mode"},
      member<&blfx::most_hw_mode::hw_mode_mask>{"hw_mode_mask"},
      member<&blfx::most_hw_mode::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most_reg> {
  static constexpr const char* name = "blfx.MostReg";
  static constexpr auto members = std::tuple{
      member<&blfx::most_reg::channel>{"channel"},
      member<&blfx::most_reg::sub_type>{"sub_type"},
      member<&blfx::most_reg::reserved_43>{"reserved_43"},
      member<&blfx::most_reg::handle>{"handle"},
      member<&blfx::most_reg::offset>{"offset"},
      member<&blfx::most_reg::chip>{"chip"},
      member<&blfx::most_reg::reg_data_len>{"reg_data_len"},
      member<&blfx::most_reg::reg_data>{"reg_data"},
      member<&blfx::most_reg::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most_gen_reg> {
  static constexpr const char* name = "blfx.MostGenReg";
  static constexpr auto members = std::tuple{
      member<&blfx::most_gen_reg::channel>{"channel"},
      member<&blfx::most_gen_reg::sub_type>{"sub_type"},
      member<&blfx::most_gen_reg::reserved_43>{"reserved_43"},
      member<&blfx::most_gen_reg::handle>{"handle"},
      member<&blfx::most_gen_reg::reg_id>{"reg_id"},
      member<&blfx::most_gen_reg::reserved_50>{"reserved_50"},
      member<&blfx::most_gen_reg::reserved_52>{"reserved_52"},
      member<&blfx::most_gen_reg::reg_value>{"reg_value"},
      member<&blfx::most_gen_reg::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most_net_state> {
  static constexpr const char* name = "blfx.MostNetState";
  static constexpr auto members = std::tuple{
      member<&blfx::most_net_state::channel>{"channel"},
      member<&blfx::most_net_state::state_new>{"state_new"},
      member<&blfx::most_net_state::state_old>{"state_old"},
      member<&blfx::most_net_state::reserved_46>{"reserved_46"},
      member<&blfx::most_net_state::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most_data_lost> {
  static constexpr const char* name = "blfx.MostDataLost";
  static constexpr auto members = std::tuple{
      member<&blfx::most_data_lost::channel>{"channel"},
      member<&blfx::most_data_lost::reserved_42>{"reserved_42"},
      member<&blfx::most_data_lost::info>{"info"},
      member<&blfx::most_data_lost::lost_msgs_ctrl>{"lost_msgs_ctrl"},
      member<&blfx::most_data_lost::lost_msgs_async>{"lost_msgs_async"},
      member<&blfx::most_data_lost::last_good_time_stamp_ns>{"last_good_time_stamp_ns"},
      member<&blfx::most_data_lost::next_good_time_stamp_ns>{"next_good_time_stamp_ns"},
      member<&blfx::most_data_lost::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most_trigger> {
  static constexpr const char* name = "blfx.MostTrigger";
  static constexpr auto members = std::tuple{
      member<&blfx::most_trigger::channel>{"channel"},
      member<&blfx::most_trigger::reserved_42>{"reserved_42"},
      member<&blfx::most_trigger::mode>{"mode"},
      member<&blfx::most_trigger::hw>{"hw"},
      member<&blfx::most_trigger::previous_trigger_value>{"previous_trigger_value"},
      member<&blfx::most_trigger::current_trigger_value>{"current_trigger_value"},
      member<&blfx::most_trigger::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most_statistic_ex> {
  static constexpr const char* name = "blfx.MostStatisticEx";
  static constexpr auto members = std::tuple{
      member<&blfx::most_statistic_ex::channel>{"channel"},
      member<&blfx::most_statistic_ex::reserved_42>{"reserved_42"},
      member<&blfx::most_statistic_ex::coding_errors>{"coding_errors"},
      member<&blfx::most_statistic_ex::frame_counter>{"frame_counter"},
      member<&blfx::most_statistic_ex::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most_tx_light> {
  static constexpr const char* name = "blfx.MostTxLight";
  static constexpr auto members = std::tuple{
      member<&blfx::most_tx_light::channel>{"channel"},
      member<&blfx::most_tx_light::state>{"state"},
      member<&blfx::most_tx_light::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most_stress> {
  static constexpr const char* name = "blfx.MostStress";
  static constexpr auto members = std::tuple{
      member<&blfx::most_stress::channel>{"channel"},
      member<&blfx::most_stress::state>{"state"},
      member<&blfx::most_stress::mode>{"mode"},
      member<&blfx::most_stress::reserved_46>{"reserved_46"},
      member<&blfx::most_stress::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most_system_event> {
  static constexpr const char* name = "blfx.MostSystemEvent";
  static constexpr auto members = std::tuple{
      member<&blfx::most_system_event::channel>{"channel"},
      member<&blfx::most_system_event::id>{"id"},
      member<&blfx::most_system_event::value>{"value"},
      member<&blfx::most_system_event::value_old>{"value_old"},
      member<&blfx::most_system_event::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most_ecl> {
  static constexpr const char* name = "blfx.MostEcl";
  static constexpr auto members = std::tuple{
      member<&blfx::most_ecl::channel>{"channel"},
      member<&blfx::most_ecl::mode>{"mode"},
      member<&blfx::most_ecl::ecl_state>{"ecl_state"},
      member<&blfx::most_ecl::reserved_46>{"reserved_46"},
      member<&blfx::most_ecl::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most_pkt2> {
  static constexpr const char* name = "blfx.MostPkt2";
  static constexpr auto members = std::tuple{
      member<&blfx::most_pkt2::channel>{"channel"},
      member<&blfx::most_pkt2::dir>{"dir"},
      member<&blfx::most_pkt2::reserved_43>{"reserved_43"},
      member<&blfx::most_pkt2::source_adr>{"source_adr"},
      member<&blfx::most_pkt2::dest_adr>{"dest_adr"},
      member<&blfx::most_pkt2::arbitration>{"arbitration"},
      member<&blfx::most_pkt2::time_res>{"time_res"},
      member<&blfx::most_pkt2::quads_to_follow>{"quads_to_follow"},
      member<&blfx::most_pkt2::crc>{"crc"},
      member<&blfx::most_pkt2::priority>{"priority"},
      member<&blfx::most_pkt2::transfer_type>{"transfer_type"},
      member<&blfx::most_pkt2::state>{"state"},
      member<&blfx::most_pkt2::pkt_data_length>{"pkt_data_length"},
      member<&blfx::most_pkt2::pkt_data>{"pkt_data"},
      member<&blfx::most_pkt2::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most_alloc_tab> {
  static constexpr const char* name = "blfx.MostAllocTab";
  static constexpr auto members = std::tuple{
      member<&blfx::most_alloc_tab::channel>{"channel"},
      member<&blfx::most_alloc_tab::length>{"length"},
      member<&blfx::most_alloc_tab::table_data>{"table_data"},
      member<&blfx::most_alloc_tab::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most150_message> {
  static constexpr const char* name = "blfx.Most150Message";
  static constexpr auto members = std::tuple{
      member<&blfx::most150_message::channel>{"channel"},
      member<&blfx::most150_message::dir>{"dir"},
      member<&blfx::most150_message::reserved_43>{"reserved_43"},
      member<&blfx::most150_message::source_adr>{"source_adr"},
      member<&blfx::most150_message::dest_adr>{"dest_adr"},
      member<&blfx::most150_message::transfer_type>{"transfer_type"},
      member<&blfx::most150_message::state>{"state"},
      member<&blfx::most150_message::ack_nack>{"ack_nack"},
      member<&blfx::most150_message::reserved_55>{"reserved_55"},
      member<&blfx::most150_message::crc>{"crc"},
      member<&blfx::most150_message::p_ack>{"p_ack"},
      member<&blfx::most150_message::c_ack>{"c_ack"},
      member<&blfx::most150_message::priority>{"priority"},
      member<&blfx::most150_message::p_index>{"p_index"},
      member<&blfx::most150_message::msg_len>{"msg_len"},
      member<&blfx::most150_message::msg>{"msg"},
      member<&blfx::most150_message::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most150_pkt> {
  static constexpr const char* name = "blfx.Most150Pkt";
  static constexpr auto members = std::tuple{
      member<&blfx::most150_pkt::channel>{"channel"},
      member<&blfx::most150_pkt::dir>{"dir"},
      member<&blfx::most150_pkt::reserved_43>{"reserved_43"},
      member<&blfx::most150_pkt::source_adr>{"source_adr"},
      member<&blfx::most150_pkt::dest_adr>{"dest_adr"},
      member<&blfx::most150_pkt::transfer_type>{"transfer_type"},
      member<&blfx::most150_pkt::state>{"state"},
      member<&blfx::most150_pkt::ack_nack>{"ack_nack"},
      member<&blfx::most150_pkt::reserved_55>{"reserved_55"},
      member<&blfx::most150_pkt::crc>{"crc"},
      member<&blfx::most150_pkt::p_ack>{"p_ack"},
      member<&blfx::most150_pkt::c_ack>{"c_ack"},
      member<&blfx::most150_pkt::priority>{"priority"},
      member<&blfx::most150_pkt::p_index>{"p_index"},
      member<&blfx::most150_pkt::pkt_data_length>{"pkt_data_length"},
      member<&blfx::most150_pkt::pkt_data>{"pkt_data"},
      member<&blfx::most150_pkt::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most_ethernet_pkt> {
  static constexpr const char* name = "blfx.MostEthernetPkt";
  static constexpr auto members = std::tuple{
      member<&blfx::most_ethernet_pkt::channel>{"channel"},
      member<&blfx::most_ethernet_pkt::dir>{"dir"},
      member<&blfx::most_ethernet_pkt::reserved_43>{"reserved_43"},
      member<&blfx::most_ethernet_pkt::source_mac_adr>{"source_mac_adr"},
      member<&blfx::most_ethernet_pkt::dest_mac_adr>{"dest_mac_adr"},
      member<&blfx::most_ethernet_pkt::transfer_type>{"transfer_type"},
      member<&blfx::most_ethernet_pkt::state>{"state"},
      member<&blfx::most_ethernet_pkt::ack_nack>{"ack_nack"},
      member<&blfx::most_ethernet_pkt::reserved_67>{"reserved_67"},
      member<&blfx::most_ethernet_pkt::crc>{"crc"},
      member<&blfx::most_ethernet_pkt::p_ack>{"p_ack"},
      member<&blfx::most_ethernet_pkt::c_ack>{"c_ack"},
      member<&blfx::most_ethernet_pkt::reserved_74>{"reserved_74"},
      member<&blfx::most_ethernet_pkt::pkt_data_length>{"pkt_data_length"},
      member<&blfx::most_ethernet_pkt::pkt_data>{"pkt_data"},
      member<&blfx::most_ethernet_pkt::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most150_message_fragment> {
  static constexpr const char* name = "blfx.Most150MessageFragment";
  static constexpr auto members = std::tuple{
      member<&blfx::most150_message_fragment::channel>{"channel"},
      member<&blfx::most150_message_fragment::reserved_42>{"reserved_42"},
      member<&blfx::most150_message_fragment::ack_nack>{"ack_nack"},
      member<&blfx::most150_message_fragment::valid_mask>{"valid_mask"},
      member<&blfx::most150_message_fragment::source_adr>{"source_adr"},
      member<&blfx::most150_message_fragment::dest_adr>{"dest_adr"},
      member<&blfx::most150_message_fragment::p_ack>{"p_ack"},
      member<&blfx::most150_message_fragment::c_ack>{"c_ack"},
      member<&blfx::most150_message_fragment::priority>{"priority"},
      member<&blfx::most150_message_fragment::p_index>{"p_index"},
      member<&blfx::most150_message_fragment::crc>{"crc"},
      member<&blfx::most150_message_fragment::data_len>{"data_len"},
      member<&blfx::most150_message_fragment::data_len_announced>{"data_len_announced"},
      member<&blfx::most150_message_fragment::first_data_len>{"first_data_len"},
      member<&blfx::most150_message_fragment::first_data>{"first_data"},
      member<&blfx::most150_message_fragment::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most150_pkt_fragment> {
  static constexpr const char* name = "blfx.Most150PktFragment";
  static constexpr auto members = std::tuple{
      member<&blfx::most150_pkt_fragment::channel>{"channel"},
      member<&blfx::most150_pkt_fragment::reserved_42>{"reserved_42"},
      member<&blfx::most150_pkt_fragment::ack_nack>{"ack_nack"},
      member<&blfx::most150_pkt_fragment::valid_mask>{"valid_mask"},
      member<&blfx::most150_pkt_fragment::source_adr>{"source_adr"},
      member<&blfx::most150_pkt_fragment::dest_adr>{"dest_adr"},
      member<&blfx::most150_pkt_fragment::p_ack>{"p_ack"},
      member<&blfx::most150_pkt_fragment::c_ack>{"c_ack"},
      member<&blfx::most150_pkt_fragment::priority>{"priority"},
      member<&blfx::most150_pkt_fragment::p_index>{"p_index"},
      member<&blfx::most150_pkt_fragment::crc>{"crc"},
      member<&blfx::most150_pkt_fragment::data_len>{"data_len"},
      member<&blfx::most150_pkt_fragment::data_len_announced>{"data_len_announced"},
      member<&blfx::most150_pkt_fragment::first_data_len>{"first_data_len"},
      member<&blfx::most150_pkt_fragment::first_data>{"first_data"},
      member<&blfx::most150_pkt_fragment::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most_ethernet_pkt_fragment> {
  static constexpr const char* name = "blfx.MostEthernetPktFragment";
  static constexpr auto members = std::tuple{
      member<&blfx::most_ethernet_pkt_fragment::channel>{"channel"},
      member<&blfx::most_ethernet_pkt_fragment::reserved_42>{"reserved_42"},
      member<&blfx::most_ethernet_pkt_fragment::ack_nack>{"ack_nack"},
      member<&blfx::most_ethernet_pkt_fragment::valid_mask>{"valid_mask"},
      member<&blfx::most_ethernet_pkt_fragment::source_mac_adr>{"source_mac_adr"},
      member<&blfx::most_ethernet_pkt_fragment::dest_mac_adr>{"dest_mac_adr"},
      member<&blfx::most_ethernet_pkt_fragment::p_ack>{"p_ack"},
      member<&blfx::most_ethernet_pkt_fragment::c_ack>{"c_ack"},
      member<&blfx::most_ethernet_pkt_fragment::reserved_66>{"reserved_66"},
      member<&blfx::most_ethernet_pkt_fragment::crc>{"crc"},
      member<&blfx::most_ethernet_pkt_fragment::data_len>{"data_len"},
      member<&blfx::most_ethernet_pkt_fragment::data_len_announced>{"data_len_announced"},
      member<&blfx::most_ethernet_pkt_fragment::first_data_len>{"first_data_len"},
      member<&blfx::most_ethernet_pkt_fragment::first_data>{"first_data"},
      member<&blfx::most_ethernet_pkt_fragment::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most150_alloc_tab> {
  static constexpr const char* name = "blfx.Most150AllocTab";
  static constexpr auto members = std::tuple{
      member<&blfx::most150_alloc_tab::channel>{"channel"},
      member<&blfx::most150_alloc_tab::event_mode_flags>{"event_mode_flags"},
      member<&blfx::most150_alloc_tab::free_bytes>{"free_bytes"},
      member<&blfx::most150_alloc_tab::length>{"length"},
      member<&blfx::most150_alloc_tab::table_data>{"table_data"},
      member<&blfx::most150_alloc_tab::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most50_message> {
  static constexpr const char* name = "blfx.Most50Message";
  static constexpr auto members = std::tuple{
      member<&blfx::most50_message::channel>{"channel"},
      member<&blfx::most50_message::dir>{"dir"},
      member<&blfx::most50_message::reserved_43>{"reserved_43"},
      member<&blfx::most50_message::source_adr>{"source_adr"},
      member<&blfx::most50_message::dest_adr>{"dest_adr"},
      member<&blfx::most50_message::transfer_type>{"transfer_type"},
      member<&blfx::most50_message::state>{"state"},
      member<&blfx::most50_message::ack_nack>{"ack_nack"},
      member<&blfx::most50_message::reserved_55>{"reserved_55"},
      member<&blfx::most50_message::crc>{"crc"},
      member<&blfx::most50_message::reserved_60>{"reserved_60"},
      member<&blfx::most50_message::reserved_61>{"reserved_61"},
      member<&blfx::most50_message::priority>{"priority"},
      member<&blfx::most50_message::reserved_63>{"reserved_63"},
      member<&blfx::most50_message::msg_len>{"msg_len"},
      member<&blfx::most50_message::msg>{"msg"},
      member<&blfx::most50_message::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::most50_pkt> {
  static constexpr const char* name = "blfx.Most50Pkt";
  static constexpr auto members = std::tuple{
      member<&blfx::most50_pkt::channel>{"channel"},
      member<&blfx::most50_pkt::dir>{"dir"},
      member<&blfx::most50_pkt::reserved_43>{"reserved_43"},
      member<&blfx::most50_pkt::source_adr>{"source_adr"},
      member<&blfx::most50_pkt::dest_adr>{"dest_adr"},
      member<&blfx::most50_pkt::transfer_type>{"transfer_type"},
      member<&blfx::most50_pkt::state>{"state"},
      member<&blfx::most50_pkt::ack_nack>{"ack_nack"},
      member<&blfx::most50_pkt::reserved_55>{"reserved_55"},
      member<&blfx::most50_pkt::crc>{"crc"},
      member<&blfx::most50_pkt::reserved_60>{"reserved_60"},
      member<&blfx::most50_pkt::reserved_61>{"reserved_61"},
      member<&blfx::most50_pkt::priority>{"priority"},
      member<&blfx::most50_pkt::reserved_63>{"reserved_63"},
      member<&blfx::most50_pkt::pkt_data_length>{"pkt_data_length"},
      member<&blfx::most50_pkt::pkt_data>{"pkt_data"},
      member<&blfx::most50_pkt::trailing>{"trailing"},
  };
};

template <>
struct typed<blfx::diag_request_interpretation> {
  static constexpr const char* name = "blfx.DiagRequestInterpretation";
  static constexpr auto members = std::tuple{
      member<&blfx::diag_request_interpretation::diag_description_handle>{"diag_description_handle"},
      member<&blfx::diag_request_interpretation::diag_variant_handle>{"diag_variant_handle"},
      member<&blfx::diag_request_interpretation::diag_service_handle>{"diag_service_handle"},
      member<&blfx::diag_request_interpretation::ecu_qualifier_length>{"ecu_qualifier_length"},
      member<&blfx::diag_request_interpretation::variant_qualifier_length>{"variant_qualifier_length"},
      member<&blfx::diag_request_interpretation::service_qualifier_length>{"service_qualifier_length"},
      member<&blfx::diag_request_interpretation::ecu_qualifier>{"ecu_qualifier"},
      member<&blfx::diag_request_interpretation::variant_qualifier>{"variant_qualifier"},
      member<&blfx::diag_request_interpretation::service_qualifier>{"service_qualifier"},
      member<&blfx::diag_request_interpretation::trailing>{"trailing"},
  };
};

using records = blfx::detail::type_list<
    blfx::system_time,
    blfx::time_zone_info,
    blfx::object_header,
    blfx::file_info,
    blfx::can_fd_ext_frame_data,
    blfx::can_xl_bit_timing_data,
    blfx::afdx_line_status,
    blfx::lin_bus_event,
    blfx::lin_synch_field_event,
    blfx::lin_message_descriptor,
    blfx::lin_databyte_timestamp_event>;

using typed_structs = blfx::detail::type_list<
    blfx::can_message,
    blfx::can_error_frame,
    blfx::can_overload_frame,
    blfx::can_driver_statistic,
    blfx::app_trigger,
    blfx::can_driver_error,
    blfx::can_driver_hw_sync,
    blfx::can_error_frame_ext,
    blfx::can_driver_error_ext,
    blfx::can_message2,
    blfx::can_settings_changed,
    blfx::can_fd_message64,
    blfx::can_fd_error_frame64,
    blfx::can_xl_channel_frame,
    blfx::can_xl_channel_error_frame,
    blfx::gps_event,
    blfx::wlan_statistic,
    blfx::afdx_statistic,
    blfx::afdx_status,
    blfx::afdx_bus_statistic,
    blfx::afdx_error_event,
    blfx::a429_error_event,
    blfx::a429_status,
    blfx::a429_bus_statistic,
    blfx::a429_message,
    blfx::data_lost_begin,
    blfx::data_lost_end,
    blfx::water_mark_event,
    blfx::tunnel_protocol_decoder_event,
    blfx::video_sync,
    blfx::environment_variable,
    blfx::app_text,
    blfx::system_variable,
    blfx::event_comment,
    blfx::wlan_frame,
    blfx::global_marker,
    blfx::afdx_frame,
    blfx::trigger_condition,
    blfx::test_structure,
    blfx::ethernet_status,
    blfx::ethernet_phy_state,
    blfx::ethernet_statistic,
    blfx::macsec_status,
    blfx::ten_base_t1s_status,
    blfx::ten_base_t1s_statistic,
    blfx::ten_base_t1s_cycle_statistic,
    blfx::ethernet_frame,
    blfx::ethernet_rx_error,
    blfx::ethernet_frame_ex,
    blfx::ethernet_error_ex,
    blfx::flexray_v6_start_cycle_event,
    blfx::flexray_v6_message,
    blfx::flexray_vfr_receive_msg,
    blfx::flexray_vfr_receive_msg_ex,
    blfx::flexray_vfr_start_cycle,
    blfx::flexray_vfr_status,
    blfx::flexray_vfr_error,
    blfx::lin_message,
    blfx::lin_crc_error,
    blfx::lin_receive_error,
    blfx::lin_send_error,
    blfx::lin_sync_error,
    blfx::lin_wakeup_event,
    blfx::lin_spike_event,
    blfx::lin_long_dom_signal_event,
    blfx::lin_statistic_event,
    blfx::lin_wakeup_event2,
    blfx::lin_spike_event2,
    blfx::lin_long_dom_signal_event2,
    blfx::lin_dlc_info,
    blfx::lin_checksum_info,
    blfx::lin_slave_timeout,
    blfx::lin_baudrate_event,
    blfx::lin_sleep_mode_event,
    blfx::lin_unexpected_wakeup,
    blfx::lin_disturbance_event,
    blfx::lin_sync_error2,
    blfx::lin_short_or_slow_response,
    blfx::lin_short_or_slow_response2,
    blfx::lin_scheduler_mode_change,
    blfx::lin_message2,
    blfx::lin_send_error2,
    blfx::lin_crc_error2,
    blfx::lin_receive_error2,
    blfx::most_spy,
    blfx::most_ctrl,
    blfx::most_light_lock,
    blfx::most_statistic,
    blfx::most_hw_mode,
    blfx::most_reg,
    blfx::most_gen_reg,
    blfx::most_net_state,
    blfx::most_data_lost,
    blfx::most_trigger,
    blfx::most_statistic_ex,
    blfx::most_tx_light,
    blfx::most_stress,
    blfx::most_system_event,
    blfx::most_ecl,
    blfx::most_pkt2,
    blfx::most_alloc_tab,
    blfx::most150_message,
    blfx::most150_pkt,
    blfx::most_ethernet_pkt,
    blfx::most150_message_fragment,
    blfx::most150_pkt_fragment,
    blfx::most_ethernet_pkt_fragment,
    blfx::most150_alloc_tab,
    blfx::most50_message,
    blfx::most50_pkt,
    blfx::diag_request_interpretation>;

inline constexpr enumerator object_type_values[] = {
    {"CAN_MESSAGE", static_cast<long long>(blfx::object_type::can_message)},
    {"CAN_ERROR_FRAME", static_cast<long long>(blfx::object_type::can_error_frame)},
    {"CAN_OVERLOAD_FRAME", static_cast<long long>(blfx::object_type::can_overload_frame)},
    {"CAN_DRIVER_STATISTIC", static_cast<long long>(blfx::object_type::can_driver_statistic)},
    {"APP_TRIGGER", static_cast<long long>(blfx::object_type::app_trigger)},
    {"ENV_INTEGER", static_cast<long long>(blfx::object_type::env_integer)},
    {"ENV_DOUBLE", static_cast<long long>(blfx::object_type::env_double)},
    {"ENV_STRING", static_cast<long long>(blfx::object_type::env_string)},
    {"ENV_DATA", static_cast<long long>(blfx::object_type::env_data)},
    {"LOG_CONTAINER", static_cast<long long>(blfx::object_type::log_container)},
    {"LIN_MESSAGE", static_cast<long long>(blfx::object_type::lin_message)},
    {"LIN_CRC_ERROR", static_cast<long long>(blfx::object_type::lin_crc_error)},
    {"LIN_DLC_INFO", static_cast<long long>(blfx::object_type::lin_dlc_info)},
    {"LIN_RECEIVE_ERROR", static_cast<long long>(blfx::object_type::lin_receive_error)},
    {"LIN_SEND_ERROR", static_cast<long long>(blfx::object_type::lin_send_error)},
    {"LIN_SLAVE_TIMEOUT", static_cast<long long>(blfx::object_type::lin_slave_timeout)},
    {"LIN_SCHEDULER_MODE_CHANGE", static_cast<long long>(blfx::object_type::lin_scheduler_mode_change)},
    {"LIN_SYNC_ERROR", static_cast<long long>(blfx::object_type::lin_sync_error)},
    {"LIN_BAUDRATE_EVENT", static_cast<long long>(blfx::object_type::lin_baudrate_event)},
    {"LIN_SLEEP_MODE_EVENT", static_cast<long long>(blfx::object_type::lin_sleep_mode_event)},
    {"LIN_WAKEUP_EVENT", static_cast<long long>(blfx::object_type::lin_wakeup_event)},
    {"MOST_SPY", static_cast<long long>(blfx::object_type::most_spy)},
    {"MOST_CTRL", static_cast<long long>(blfx::object_type::most_ctrl)},
    {"MOST_LIGHT_LOCK", static_cast<long long>(blfx::object_type::most_light_lock)},
    {"MOST_STATISTIC", static_cast<long long>(blfx::object_type::most_statistic)},
    {"FLEXRAY_DATA", static_cast<long long>(blfx::object_type::flexray_data)},
    {"FLEXRAY_SYNC", static_cast<long long>(blfx::object_type::flexray_sync)},
    {"CAN_DRIVER_ERROR", static_cast<long long>(blfx::object_type::can_driver_error)},
    {"MOST_PKT", static_cast<long long>(blfx::object_type::most_pkt)},
    {"MOST_PKT2", static_cast<long long>(blfx::object_type::most_pkt2)},
    {"MOST_HW_MODE", static_cast<long long>(blfx::object_type::most_hw_mode)},
    {"MOST_REG", static_cast<long long>(blfx::object_type::most_reg)},
    {"MOST_GEN_REG", static_cast<long long>(blfx::object_type::most_gen_reg)},
    {"MOST_NET_STATE", static_cast<long long>(blfx::object_type::most_net_state)},
    {"MOST_DATA_LOST", static_cast<long long>(blfx::object_type::most_data_lost)},
    {"MOST_TRIGGER", static_cast<long long>(blfx::object_type::most_trigger)},
    {"FLEXRAY_V6_START_CYCLE_EVENT", static_cast<long long>(blfx::object_type::flexray_v6_start_cycle_event)},
    {"FLEXRAY_V6_MESSAGE", static_cast<long long>(blfx::object_type::flexray_v6_message)},
    {"LIN_CHECKSUM_INFO", static_cast<long long>(blfx::object_type::lin_checksum_info)},
    {"LIN_SPIKE_EVENT", static_cast<long long>(blfx::object_type::lin_spike_event)},
    {"CAN_DRIVER_HW_SYNC", static_cast<long long>(blfx::object_type::can_driver_hw_sync)},
    {"FLEXRAY_STATUS_EVENT", static_cast<long long>(blfx::object_type::flexray_status_event)},
    {"GPS_EVENT", static_cast<long long>(blfx::object_type::gps_event)},
    {"FLEXRAY_VFR_ERROR", static_cast<long long>(blfx::object_type::flexray_vfr_error)},
    {"FLEXRAY_VFR_STATUS", static_cast<long long>(blfx::object_type::flexray_vfr_status)},
    {"FLEXRAY_VFR_START_CYCLE", static_cast<long long>(blfx::object_type::flexray_vfr_start_cycle)},
    {"FLEXRAY_VFR_RECEIVE_MSG", static_cast<long long>(blfx::object_type::flexray_vfr_receive_msg)},
    {"LIN_STATISTIC_EVENT", static_cast<long long>(blfx::object_type::lin_statistic_event)},
    {"LIN_MESSAGE2", static_cast<long long>(blfx::object_type::lin_message2)},
    {"LIN_SEND_ERROR2", static_cast<long long>(blfx::object_type::lin_send_error2)},
    {"LIN_SYNC_ERROR2", static_cast<long long>(blfx::object_type::lin_sync_error2)},
    {"LIN_CRC_ERROR2", static_cast<long long>(blfx::object_type::lin_crc_error2)},
    {"LIN_RECEIVE_ERROR2", static_cast<long long>(blfx::object_type::lin_receive_error2)},
    {"LIN_WAKEUP_EVENT2", static_cast<long long>(blfx::object_type::lin_wakeup_event2)},
    {"LIN_SPIKE_EVENT2", static_cast<long long>(blfx::object_type::lin_spike_event2)},
    {"LIN_LONG_DOM_SIGNAL_EVENT", static_cast<long long>(blfx::object_type::lin_long_dom_signal_event)},
    {"APP_TEXT", static_cast<long long>(blfx::object_type::app_text)},
    {"FLEXRAY_VFR_RECEIVE_MSG_EX", static_cast<long long>(blfx::object_type::flexray_vfr_receive_msg_ex)},
    {"MOST_STATISTIC_EX", static_cast<long long>(blfx::object_type::most_statistic_ex)},
    {"MOST_TX_LIGHT", static_cast<long long>(blfx::object_type::most_tx_light)},
    {"MOST_ALLOC_TAB", static_cast<long long>(blfx::object_type::most_alloc_tab)},
    {"MOST_STRESS", static_cast<long long>(blfx::object_type::most_stress)},
    {"ETHERNET_FRAME", static_cast<long long>(blfx::object_type::ethernet_frame)},
    {"SYSTEM_VARIABLE", static_cast<long long>(blfx::object_type::system_variable)},
    {"CAN_ERROR_FRAME_EXT", static_cast<long long>(blfx::object_type::can_error_frame_ext)},
    {"CAN_DRIVER_ERROR_EXT", static_cast<long long>(blfx::object_type::can_driver_error_ext)},
    {"LIN_LONG_DOM_SIGNAL_EVENT2", static_cast<long long>(blfx::object_type::lin_long_dom_signal_event2)},
    {"MOST150_MESSAGE", static_cast<long long>(blfx::object_type::most150_message)},
    {"MOST150_PKT", static_cast<long long>(blfx::object_type::most150_pkt)},
    {"MOST_ETHERNET_PKT", static_cast<long long>(blfx::object_type::most_ethernet_pkt)},
    {"MOST150_MESSAGE_FRAGMENT", static_cast<long long>(blfx::object_type::most150_message_fragment)},
    {"MOST150_PKT_FRAGMENT", static_cast<long long>(blfx::object_type::most150_pkt_fragment)},
    {"MOST_ETHERNET_PKT_FRAGMENT", static_cast<long long>(blfx::object_type::most_ethernet_pkt_fragment)},
    {"MOST_SYSTEM_EVENT", static_cast<long long>(blfx::object_type::most_system_event)},
    {"MOST150_ALLOC_TAB", static_cast<long long>(blfx::object_type::most150_alloc_tab)},
    {"MOST50_MESSAGE", static_cast<long long>(blfx::object_type::most50_message)},
    {"MOST50_PKT", static_cast<long long>(blfx::object_type::most50_pkt)},
    {"CAN_MESSAGE2", static_cast<long long>(blfx::object_type::can_message2)},
    {"LIN_UNEXPECTED_WAKEUP", static_cast<long long>(blfx::object_type::lin_unexpected_wakeup)},
    {"LIN_SHORT_OR_SLOW_RESPONSE", static_cast<long long>(blfx::object_type::lin_short_or_slow_response)},
    {"LIN_DISTURBANCE_EVENT", static_cast<long long>(blfx::object_type::lin_disturbance_event)},
    {"EVENT_COMMENT", static_cast<long long>(blfx::object_type::event_comment)},
    {"WLAN_FRAME", static_cast<long long>(blfx::object_type::wlan_frame)},
    {"WLAN_STATISTIC", static_cast<long long>(blfx::object_type::wlan_statistic)},
    {"MOST_ECL", static_cast<long long>(blfx::object_type::most_ecl)},
    {"GLOBAL_MARKER", static_cast<long long>(blfx::object_type::global_marker)},
    {"AFDX_FRAME", static_cast<long long>(blfx::object_type::afdx_frame)},
    {"AFDX_STATISTIC", static_cast<long long>(blfx::object_type::afdx_statistic)},
    {"CAN_FD_MESSAGE", static_cast<long long>(blfx::object_type::can_fd_message)},
    {"CAN_FD_MESSAGE64", static_cast<long long>(blfx::object_type::can_fd_message64)},
    {"ETHERNET_RX_ERROR", static_cast<long long>(blfx::object_type::ethernet_rx_error)},
    {"ETHERNET_STATUS", static_cast<long long>(blfx::object_type::ethernet_status)},
    {"CAN_FD_ERROR_FRAME64", static_cast<long long>(blfx::object_type::can_fd_error_frame64)},
    {"LIN_SHORT_OR_SLOW_RESPONSE2", static_cast<long long>(blfx::object_type::lin_short_or_slow_response2)},
    {"AFDX_STATUS", static_cast<long long>(blfx::object_type::afdx_status)},
    {"AFDX_BUS_STATISTIC", static_cast<long long>(blfx::object_type::afdx_bus_statistic)},
    {"VIDEO_SYNC", static_cast<long long>(blfx::object_type::video_sync)},
    {"AFDX_ERROR_EVENT", static_cast<long long>(blfx::object_type::afdx_error_event)},
    {"A429_ERROR_EVENT", static_cast<long long>(blfx::object_type::a429_error_event)},
    {"A429_STATUS", static_cast<long long>(blfx::object_type::a429_status)},
    {"A429_BUS_STATISTIC", static_cast<long long>(blfx::object_type::a429_bus_statistic)},
    {"A429_MESSAGE", static_cast<long long>(blfx::object_type::a429_message)},
    {"ETHERNET_STATISTIC", static_cast<long long>(blfx::object_type::ethernet_statistic)},
    {"TAIL_INDEX", static_cast<long long>(blfx::object_type::tail_index)},
    {"TEST_STRUCTURE", static_cast<long long>(blfx::object_type::test_structure)},
    {"DIAG_REQUEST_INTERPRETATION", static_cast<long long>(blfx::object_type::diag_request_interpretation)},
    {"ETHERNET_FRAME_EX", static_cast<long long>(blfx::object_type::ethernet_frame_ex)},
    {"ETHERNET_FRAME_FORWARDED", static_cast<long long>(blfx::object_type::ethernet_frame_forwarded)},
    {"ETHERNET_ERROR_EX", static_cast<long long>(blfx::object_type::ethernet_error_ex)},
    {"ETHERNET_ERROR_FORWARDED", static_cast<long long>(blfx::object_type::ethernet_error_forwarded)},
    {"DATA_LOST_BEGIN", static_cast<long long>(blfx::object_type::data_lost_begin)},
    {"DATA_LOST_END", static_cast<long long>(blfx::object_type::data_lost_end)},
    {"WATER_MARK_EVENT", static_cast<long long>(blfx::object_type::water_mark_event)},
    {"TRIGGER_CONDITION", static_cast<long long>(blfx::object_type::trigger_condition)},
    {"CAN_SETTINGS_CHANGED", static_cast<long long>(blfx::object_type::can_settings_changed)},
    {"ETHERNET_PHY_STATE", static_cast<long long>(blfx::object_type::ethernet_phy_state)},
    {"MACSEC_STATUS", static_cast<long long>(blfx::object_type::macsec_status)},
    {"TEN_BASE_T1S_STATUS", static_cast<long long>(blfx::object_type::ten_base_t1s_status)},
    {"TEN_BASE_T1S_STATISTIC", static_cast<long long>(blfx::object_type::ten_base_t1s_statistic)},
    {"TUNNEL_PROTOCOL_DECODER_EVENT", static_cast<long long>(blfx::object_type::tunnel_protocol_decoder_event)},
    {"CAN_XL_CHANNEL_FRAME", static_cast<long long>(blfx::object_type::can_xl_channel_frame)},
    {"CAN_XL_CHANNEL_ERROR_FRAME", static_cast<long long>(blfx::object_type::can_xl_channel_error_frame)},
    {"TEN_BASE_T1S_CYCLE_STATISTIC", static_cast<long long>(blfx::object_type::ten_base_t1s_cycle_statistic)},
};

inline constexpr enumerator object_flags_values[] = {
    {"NONE", static_cast<long long>(blfx::object_flags::none)},
    {"HEADER_MISMATCH", static_cast<long long>(blfx::object_flags::header_mismatch)},
    {"PADDING_ANOMALY", static_cast<long long>(blfx::object_flags::padding_anomaly)},
    {"TYPED_UNAVAILABLE", static_cast<long long>(blfx::object_flags::typed_unavailable)},
    {"FIXED_PART_SHORT", static_cast<long long>(blfx::object_flags::fixed_part_short)},
    {"DATA_TRUNCATED", static_cast<long long>(blfx::object_flags::data_truncated)},
    {"EXT_OVERLAPS", static_cast<long long>(blfx::object_flags::ext_overlaps)},
    {"EXCEEDS_DOCUMENTED_MAX", static_cast<long long>(blfx::object_flags::exceeds_documented_max)},
    {"MALFORMED", static_cast<long long>(blfx::object_flags::malformed)},
    {"CONTAINER_LENGTH_MISMATCH", static_cast<long long>(blfx::object_flags::container_length_mismatch)},
    {"TYPED_DECODE_FAILED", static_cast<long long>(blfx::object_flags::typed_decode_failed)},
    {"DATA_GAP_DROPPED", static_cast<long long>(blfx::object_flags::data_gap_dropped)},
    {"FRAME_INCONSISTENT", static_cast<long long>(blfx::object_flags::frame_inconsistent)},
};

inline constexpr enumerator errc_values[] = {
    {"NOT_BLF", static_cast<long long>(blfx::errc::not_blf)},
    {"BAD_HEADER", static_cast<long long>(blfx::errc::bad_header)},
    {"IO_ERROR", static_cast<long long>(blfx::errc::io_error)},
    {"TRUNCATED", static_cast<long long>(blfx::errc::truncated)},
    {"CORRUPT_CONTAINER", static_cast<long long>(blfx::errc::corrupt_container)},
    {"UNSUPPORTED_COMPRESSION", static_cast<long long>(blfx::errc::unsupported_compression)},
    {"CORRUPT_OBJECT", static_cast<long long>(blfx::errc::corrupt_object)},
    {"TOO_LARGE", static_cast<long long>(blfx::errc::too_large)},
    {"INVALID_OBJECT", static_cast<long long>(blfx::errc::invalid_object)},
    {"INVALID_ARGUMENT", static_cast<long long>(blfx::errc::invalid_argument)},
    {"INVALID_STATE", static_cast<long long>(blfx::errc::invalid_state)},
    {"NOT_SUPPORTED", static_cast<long long>(blfx::errc::not_supported)},
    {"END_OF_FILE", static_cast<long long>(blfx::errc::end_of_file)},
};

inline constexpr enumerator tail_status_values[] = {
    {"NONE", static_cast<long long>(blfx::tail_status::none)},
    {"VALID", static_cast<long long>(blfx::tail_status::valid)},
    {"FINAL_CONTAINER_MISSING", static_cast<long long>(blfx::tail_status::final_container_missing)},
    {"VERSION_TOO_OLD", static_cast<long long>(blfx::tail_status::version_too_old)},
    {"OFFSET_OUT_OF_RANGE", static_cast<long long>(blfx::tail_status::offset_out_of_range)},
    {"NOT_A_BOUNDARY", static_cast<long long>(blfx::tail_status::not_a_boundary)},
    {"BAD_TAIL_CONTAINER", static_cast<long long>(blfx::tail_status::bad_tail_container)},
    {"BAD_FINAL_CONTAINER", static_cast<long long>(blfx::tail_status::bad_final_container)},
    {"SIZE_MISMATCH", static_cast<long long>(blfx::tail_status::size_mismatch)},
    {"WALK_FAILED", static_cast<long long>(blfx::tail_status::walk_failed)},
};

}  // namespace blfx_py

#endif
