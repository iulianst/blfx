// The fixed-size general, AFDX and A429 objects (types 46, 94, 98, 106 to
// 113, 125 to 127 and 138; CAN_and_General §3.16, §3.18, §3.25 to §3.33,
// §3.35 to §3.37, and the 2026 edition's §3.41 and §3.42) through the public
// API, with the shared checks of
// fixed_object_checks.hpp: typed encode against byte images written here by
// hand from the measured offsets (docs/format-notes.md §12.1), decode of
// those images, short objects cut at every member boundary, byte identity of
// a decode then encode at every object size (format-notes §11), visit()
// dispatch and round trips through the writer and the reader. Then the
// per-type rules: fixed text members, type 113's and type 126's measured
// layouts, the GPS values stored as found, and type 106's nested line
// status with its alignment gap.
#include "fixed_object_checks.hpp"

#include <blfx/objects/general.hpp>

#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using namespace blfx_fixed_checks;

// ---------------------------------------------------------------------------
// One case per type: its number, structure size, member offsets and widths
// (by hand, format-notes §12.1), the struct holding each member's pattern,
// and the struct's members as a tuple in order.

struct gps_event_case {
  using type = blfx::gps_event;
  static constexpr std::uint32_t number = 46;
  static constexpr std::size_t size = 80;
  static std::vector<member_spec> members() {
    return {{32, 4}, {36, 2}, {38, 2}, {40, 8}, {48, 8}, {56, 8}, {64, 8}, {72, 8}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.flags = pat<std::uint32_t>(1);
    s.channel = pat<std::uint16_t>(2);
    s.reserved = pat<std::uint16_t>(3);
    s.latitude = pat<double>(4);
    s.longitude = pat<double>(5);
    s.altitude = pat<double>(6);
    s.speed = pat<double>(7);
    s.course = pat<double>(8);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.flags, s.channel, s.reserved, s.latitude, s.longitude, s.altitude, s.speed, s.course);
  }
};

struct wlan_statistic_case {
  using type = blfx::wlan_statistic;
  static constexpr std::uint32_t number = 94;
  static constexpr std::size_t size = 64;
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 2}, {36, 4}, {40, 4}, {44, 4}, {48, 4}, {52, 4}, {56, 4}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.flags = pat<std::uint16_t>(2);
    s.rx_packet_count = pat<std::uint32_t>(3);
    s.rx_byte_count = pat<std::uint32_t>(4);
    s.tx_packet_count = pat<std::uint32_t>(5);
    s.tx_byte_count = pat<std::uint32_t>(6);
    s.collision_count = pat<std::uint32_t>(7);
    s.error_count = pat<std::uint32_t>(8);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.flags, s.rx_packet_count, s.rx_byte_count, s.tx_packet_count, s.tx_byte_count,
                    s.collision_count, s.error_count);
  }
};

struct afdx_statistic_case {
  using type = blfx::afdx_statistic;
  static constexpr std::uint32_t number = 98;
  static constexpr std::size_t size = 88;
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 2}, {36, 4}, {40, 4}, {44, 4}, {48, 4}, {52, 4}, {56, 4},
            {60, 4}, {64, 4}, {68, 4}, {72, 4}, {76, 4}, {80, 4}, {84, 4}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.flags = pat<std::uint16_t>(2);
    s.rx_packet_count = pat<std::uint32_t>(3);
    s.rx_byte_count = pat<std::uint32_t>(4);
    s.tx_packet_count = pat<std::uint32_t>(5);
    s.tx_byte_count = pat<std::uint32_t>(6);
    s.collision_count = pat<std::uint32_t>(7);
    s.error_count = pat<std::uint32_t>(8);
    s.stat_dropped_redundant_packet_count = pat<std::uint32_t>(9);
    s.stat_dropped_redundant_error_count = pat<std::uint32_t>(10);
    s.stat_dropped_integrity_error_count = pat<std::uint32_t>(11);
    s.stat_avrg_period_msec = pat<std::uint32_t>(12);
    s.stat_avrg_jitter_mysec = pat<std::uint32_t>(13);
    s.vl_id = pat<std::uint32_t>(14);
    s.stat_duration = pat<std::uint32_t>(15);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.flags, s.rx_packet_count, s.rx_byte_count, s.tx_packet_count, s.tx_byte_count,
                    s.collision_count, s.error_count, s.stat_dropped_redundant_packet_count,
                    s.stat_dropped_redundant_error_count, s.stat_dropped_integrity_error_count,
                    s.stat_avrg_period_msec, s.stat_avrg_jitter_mysec, s.vl_id, s.stat_duration);
  }
};

struct afdx_status_case {
  using type = blfx::afdx_status;
  static constexpr std::uint32_t number = 106;
  static constexpr std::size_t size = 72;
  // 34..35 is an alignment gap; each line status is one 16-byte member, its
  // bytes 10..11 an alignment gap (46..47, 62..63 in the object).
  static std::vector<member_spec> members() { return {{32, 2}, {36, 16}, {52, 16}}; }
  static std::vector<std::size_t> holes() { return {46, 47, 62, 63}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    // Member 2's bytes 0x20..0x2F, 0x2A and 0x2B being the gap; member 3's
    // 0x30..0x3F, 0x3A and 0x3B the gap.
    s.status_a = blfx::afdx_line_status{0x2120, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2F2E2D2Cu};
    s.status_b = blfx::afdx_line_status{0x3130, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3F3E3D3Cu};
    return s;
  }
  template <class S>
  static auto tie(S& s) { return std::tie(s.channel, s.status_a, s.status_b); }
};

struct afdx_bus_statistic_case {
  using type = blfx::afdx_bus_statistic;
  static constexpr std::uint32_t number = 107;
  static constexpr std::size_t size = 96;
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 2}, {36, 4}, {40, 4}, {44, 4}, {48, 4}, {52, 4}, {56, 4}, {60, 4},
            {64, 4}, {68, 4}, {72, 4}, {76, 4}, {80, 4}, {84, 1}, {85, 1}, {86, 2}, {88, 2}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.flags = pat<std::uint16_t>(2);
    s.stat_duration = pat<std::uint32_t>(3);
    s.stat_rx_packet_count_hw = pat<std::uint32_t>(4);
    s.stat_tx_packet_count_hw = pat<std::uint32_t>(5);
    s.stat_rx_error_count_hw = pat<std::uint32_t>(6);
    s.stat_tx_error_count_hw = pat<std::uint32_t>(7);
    s.stat_rx_bytes_hw = pat<std::uint32_t>(8);
    s.stat_tx_bytes_hw = pat<std::uint32_t>(9);
    s.stat_rx_packet_count = pat<std::uint32_t>(10);
    s.stat_tx_packet_count = pat<std::uint32_t>(11);
    s.stat_dropped_packet_count = pat<std::uint32_t>(12);
    s.stat_invalid_packet_count = pat<std::uint32_t>(13);
    s.stat_lost_packet_count = pat<std::uint32_t>(14);
    s.line = pat<std::uint8_t>(15);
    s.link_status = pat<std::uint8_t>(16);  // 0x08
    s.link_speed = pat<std::uint16_t>(17);  // 0x1918
    s.link_lost = pat<std::uint16_t>(18);   // 0x2928
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.flags, s.stat_duration, s.stat_rx_packet_count_hw, s.stat_tx_packet_count_hw,
                    s.stat_rx_error_count_hw, s.stat_tx_error_count_hw, s.stat_rx_bytes_hw, s.stat_tx_bytes_hw,
                    s.stat_rx_packet_count, s.stat_tx_packet_count, s.stat_dropped_packet_count,
                    s.stat_invalid_packet_count, s.stat_lost_packet_count, s.line, s.link_status, s.link_speed,
                    s.link_lost);
  }
};

struct afdx_error_event_case {
  using type = blfx::afdx_error_event;
  static constexpr std::uint32_t number = 109;
  static constexpr std::size_t size = 1064;
  static std::vector<member_spec> members() { return {{32, 2}, {34, 2}, {36, 4}, {40, 512}, {552, 512}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.error_level = pat<std::uint16_t>(2);
    s.source_identifier = pat<std::uint32_t>(3);
    s.error_text = pat_chars<512>(4);
    s.error_attributes = pat_chars<512>(5);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.error_level, s.source_identifier, s.error_text, s.error_attributes);
  }
};

struct a429_error_event_case {
  using type = blfx::a429_error_event;
  static constexpr std::uint32_t number = 110;
  static constexpr std::size_t size = 1072;
  static std::vector<member_spec> members() { return {{32, 2}, {34, 2}, {36, 4}, {40, 4}, {44, 512}, {556, 512}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.error_type = pat<std::uint16_t>(2);
    s.source_identifier = pat<std::uint32_t>(3);
    s.err_reason = pat<std::uint32_t>(4);
    s.error_text = pat_chars<512>(5);
    s.error_attributes = pat_chars<512>(6);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.error_type, s.source_identifier, s.err_reason, s.error_text, s.error_attributes);
  }
};

struct a429_status_case {
  using type = blfx::a429_status;
  static constexpr std::uint32_t number = 111;
  static constexpr std::size_t size = 56;
  // 35 and 38..39 are alignment gaps.
  static std::vector<member_spec> members() { return {{32, 2}, {34, 1}, {36, 2}, {40, 4}, {44, 4}, {48, 4}, {52, 4}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.dir = pat<std::uint8_t>(2);
    s.parity = pat<std::uint16_t>(3);
    s.min_gap = pat<std::uint32_t>(4);
    s.bitrate = pat<std::uint32_t>(5);
    s.min_bitrate = pat<std::uint32_t>(6);
    s.max_bitrate = pat<std::uint32_t>(7);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.dir, s.parity, s.min_gap, s.bitrate, s.min_bitrate, s.max_bitrate);
  }
};

struct a429_bus_statistic_case {
  using type = blfx::a429_bus_statistic;
  static constexpr std::uint32_t number = 112;
  static constexpr std::size_t size = 584;
  // 35 is an alignment gap; the label counts are one 512-byte member (256
  // u16) at 72.
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 1}, {36, 4}, {40, 4}, {44, 4}, {48, 4}, {52, 2}, {54, 2}, {56, 2},
            {58, 2}, {60, 2}, {62, 2}, {64, 2}, {66, 2}, {68, 2}, {70, 2}, {72, 512}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.dir = pat<std::uint8_t>(2);
    s.busload = pat<std::uint32_t>(3);
    s.data_total = pat<std::uint32_t>(4);
    s.error_total = pat<std::uint32_t>(5);
    s.bitrate = pat<std::uint32_t>(6);
    s.parity_errors = pat<std::uint16_t>(7);
    s.bitrate_errors = pat<std::uint16_t>(8);
    s.gap_errors = pat<std::uint16_t>(9);
    s.line_errors = pat<std::uint16_t>(10);
    s.format_errors = pat<std::uint16_t>(11);
    s.duty_factor_errors = pat<std::uint16_t>(12);
    s.word_len_errors = pat<std::uint16_t>(13);
    s.coding_errors = pat<std::uint16_t>(14);
    s.idle_errors = pat<std::uint16_t>(15);
    s.level_errors = pat<std::uint16_t>(16);
    s.label_count = pat_array<std::uint16_t, 256>(17);  // element 0: bytes 0x18, 0x19
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.dir, s.busload, s.data_total, s.error_total, s.bitrate, s.parity_errors,
                    s.bitrate_errors, s.gap_errors, s.line_errors, s.format_errors, s.duty_factor_errors,
                    s.word_len_errors, s.coding_errors, s.idle_errors, s.level_errors, s.label_count);
  }
};

struct a429_message_case {
  using type = blfx::a429_message;
  static constexpr std::uint32_t number = 113;
  static constexpr std::size_t size = 88;
  // As measured: an unlisted byte at 39, the frame gap 8 bytes wide at 56;
  // 50..55 and 70..71 alignment gaps, 84..87 tail padding.
  static std::vector<member_spec> members() {
    return {{32, 4}, {36, 2}, {38, 1}, {39, 1}, {40, 4}, {44, 4}, {48, 2},
            {56, 8}, {64, 4}, {68, 2}, {72, 4}, {76, 4}, {80, 4}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.a429_data = pat_bytes<4>(1);
    s.channel = pat<std::uint16_t>(2);
    s.dir = pat<std::uint8_t>(3);
    s.reserved_39 = pat<std::uint8_t>(4);
    s.bitrate = pat<std::uint32_t>(5);
    s.err_reason = pat<std::int32_t>(6);
    s.err_position = pat<std::uint16_t>(7);
    s.frame_gap = pat<std::uint64_t>(8);
    s.frame_length = pat<std::uint32_t>(9);
    s.msg_ctrl = pat<std::uint16_t>(10);
    s.cycle_time = pat<std::uint32_t>(11);
    s.error = pat<std::uint32_t>(12);
    s.bit_len_of_last_bit = pat<std::uint32_t>(13);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.a429_data, s.channel, s.dir, s.reserved_39, s.bitrate, s.err_reason, s.err_position,
                    s.frame_gap, s.frame_length, s.msg_ctrl, s.cycle_time, s.error, s.bit_len_of_last_bit);
  }
};

struct data_lost_begin_case {
  using type = blfx::data_lost_begin;
  static constexpr std::uint32_t number = 125;
  static constexpr std::size_t size = 40;
  static std::vector<member_spec> members() { return {{32, 4}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.queue_identifier = pat<std::uint32_t>(1);
    return s;
  }
  template <class S>
  static auto tie(S& s) { return std::tie(s.queue_identifier); }
};

struct data_lost_end_case {
  using type = blfx::data_lost_end;
  static constexpr std::uint32_t number = 126;
  static constexpr std::size_t size = 56;
  // 36..39 is an alignment gap, 52..55 tail padding.
  static std::vector<member_spec> members() { return {{32, 4}, {40, 8}, {48, 4}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.queue_identifier = pat<std::uint32_t>(1);
    s.first_object_lost_time_stamp = pat<std::uint64_t>(2);
    s.number_of_lost_events = pat<std::uint32_t>(3);
    return s;
  }
  template <class S>
  static auto tie(S& s) { return std::tie(s.queue_identifier, s.first_object_lost_time_stamp, s.number_of_lost_events); }
};

struct water_mark_event_case {
  using type = blfx::water_mark_event;
  static constexpr std::uint32_t number = 127;
  static constexpr std::size_t size = 40;
  static std::vector<member_spec> members() { return {{32, 4}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.queue_state = pat<std::uint32_t>(1);
    return s;
  }
  template <class S>
  static auto tie(S& s) { return std::tie(s.queue_state); }
};

// The 2026 edition's objects (CAN_and_General §3.41, §3.42), as measured.
struct tunnel_protocol_decoder_event_case {
  using type = blfx::tunnel_protocol_decoder_event;
  static constexpr std::uint32_t number = 138;
  static constexpr std::size_t size = 56;  // 52..55 tail padding
  static std::vector<member_spec> members() { return {{32, 4}, {36, 4}, {40, 4}, {44, 4}, {48, 4}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.decoder_type = pat<std::uint32_t>(1);
    s.event_type = pat<std::uint32_t>(2);
    s.device_id = pat<std::uint32_t>(3);
    s.stream_id = pat<std::uint32_t>(4);
    s.interface_id = pat<std::uint32_t>(5);
    return s;
  }
  template <class S>
  static auto tie(S& s) { return std::tie(s.decoder_type, s.event_type, s.device_id, s.stream_id, s.interface_id); }
};

struct video_sync_case {
  using type = blfx::video_sync;
  static constexpr std::uint32_t number = 108;
  static constexpr std::size_t size = 40;
  static std::vector<member_spec> members() { return {{32, 8}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.frame_number = pat<std::uint64_t>(1);
    return s;
  }
  template <class S>
  static auto tie(S& s) { return std::tie(s.frame_number); }
};

BLFX_FIXED_TESTS(GpsEvent, gps_event_case)
BLFX_FIXED_TESTS(WlanStatistic, wlan_statistic_case)
BLFX_FIXED_TESTS(AfdxStatistic, afdx_statistic_case)
BLFX_FIXED_TESTS(AfdxStatus, afdx_status_case)
BLFX_FIXED_TESTS(AfdxBusStatistic, afdx_bus_statistic_case)
BLFX_FIXED_TESTS(AfdxErrorEvent, afdx_error_event_case)
BLFX_FIXED_TESTS(A429ErrorEvent, a429_error_event_case)
BLFX_FIXED_TESTS(A429Status, a429_status_case)
BLFX_FIXED_TESTS(A429BusStatistic, a429_bus_statistic_case)
BLFX_FIXED_TESTS(A429Message, a429_message_case)
BLFX_FIXED_TESTS(DataLostBegin, data_lost_begin_case)
BLFX_FIXED_TESTS(DataLostEnd, data_lost_end_case)
BLFX_FIXED_TESTS(WaterMarkEvent, water_mark_event_case)
BLFX_FIXED_TESTS(TunnelProtocolDecoderEvent, tunnel_protocol_decoder_event_case)
BLFX_FIXED_TESTS(VideoSync, video_sync_case)

// ---------------------------------------------------------------------------
// Per-type rules.

// Fills [at, at + n) with `value`.
void fill(std::vector<std::byte>& v, std::size_t at, std::size_t n, std::uint8_t value) {
  for (std::size_t i = 0; i < n; ++i) {
    put(v, at + i, value, 1);
  }
}

// A text member holding no NUL, followed in the object by further non-zero
// member bytes: its view is exactly the member's 512 bytes, never running on
// into the next member (or, for the last member, past the struct's array).
TEST(AfdxErrorEvent, TextWithoutNul) {
  auto bytes = case_image<afdx_error_event_case>();
  fill(bytes, 40, 512, 'A');
  fill(bytes, 552, 512, 'B');
  const auto s = decode_ok<blfx::afdx_error_event>(bytes);
  EXPECT_EQ(s.error_text_view().size(), 512u);
  EXPECT_EQ(s.error_text_view(), std::string(512, 'A'));
  EXPECT_EQ(s.error_text_view().data(), s.error_text->data());
  EXPECT_EQ(s.error_attributes_view().size(), 512u);
  EXPECT_EQ(s.error_attributes_view(), std::string(512, 'B'));
  EXPECT_EQ(encode(s), bytes);
}

TEST(A429ErrorEvent, TextWithoutNul) {
  auto bytes = case_image<a429_error_event_case>();
  fill(bytes, 44, 512, 'C');
  fill(bytes, 556, 512, 'D');
  const auto s = decode_ok<blfx::a429_error_event>(bytes);
  EXPECT_EQ(s.error_text_view(), std::string(512, 'C'));
  EXPECT_EQ(s.error_attributes_view(), std::string(512, 'D'));
  EXPECT_EQ(encode(s), bytes);
}

// The view stops at the first NUL; the raw bytes after it are kept in the
// member and written back. An absent member gives an empty view.
TEST(AfdxErrorEvent, TextStopsAtFirstNul) {
  auto bytes = case_image<afdx_error_event_case>();
  const std::string_view text = "link lost";
  for (std::size_t i = 0; i < text.size(); ++i) {
    put(bytes, 40 + i, static_cast<unsigned char>(text[i]), 1);
  }
  put(bytes, 40 + text.size(), 0, 1);  // then the pattern bytes again, up to 551
  put(bytes, 552, 0, 1);               // an empty attribute text
  const auto s = decode_ok<blfx::afdx_error_event>(bytes);
  EXPECT_EQ(s.error_text_view(), text);
  EXPECT_EQ((*s.error_text)[text.size() + 1], static_cast<char>(std::to_integer<unsigned char>(bytes[50])));
  EXPECT_TRUE(s.error_attributes_view().empty());
  EXPECT_EQ(encode(s), bytes);

  const auto cut_text = decode_ok<blfx::afdx_error_event>(cut(bytes, 551));
  EXPECT_FALSE(cut_text.error_text.has_value());
  EXPECT_TRUE(cut_text.error_text_view().empty());
}

// The views point into the struct, so they are not offered on a temporary.
template <class T>
concept text_view_on_rvalue = requires {
  std::declval<const T>().error_text_view();
} || requires { std::declval<const T>().error_attributes_view(); };
template <class T>
concept text_view_on_lvalue = requires(const T& t) {
  t.error_text_view();
  t.error_attributes_view();
};
static_assert(!text_view_on_rvalue<blfx::afdx_error_event>);
static_assert(!text_view_on_rvalue<blfx::a429_error_event>);
static_assert(text_view_on_lvalue<blfx::afdx_error_event> && text_view_on_lvalue<blfx::a429_error_event>);

// Type 113 as measured, not as the document's table reads: the byte at 39
// (in no documented member) is its own member and kept; the error reason is
// signed; the frame gap is 8 bytes wide at 56 (its high half set here); the
// object is 88 bytes.
TEST(A429Message, MeasuredLayout) {
  auto bytes = case_image<a429_message_case>();
  put(bytes, 39, 0xA5, 1);
  put(bytes, 44, 0xFFFFFFFE, 4);
  put(bytes, 56, 0x8877665544332211u, 8);
  put(bytes, 64, 0x0BADF00D, 4);
  const auto s = decode_ok<blfx::a429_message>(bytes);
  EXPECT_EQ(blfx::a429_message::disk_fixed_size, 88u);
  EXPECT_EQ(s.dir, std::optional<std::uint8_t>{0x30});
  EXPECT_EQ(s.reserved_39, std::optional<std::uint8_t>{0xA5});
  EXPECT_EQ(s.bitrate, std::optional<std::uint32_t>{0x53525150u});
  EXPECT_EQ(s.err_reason, std::optional<std::int32_t>{-2});
  EXPECT_EQ(s.err_position, std::optional<std::uint16_t>{0x7170});
  EXPECT_EQ(s.frame_gap, std::optional<std::uint64_t>{0x8877665544332211u});
  EXPECT_EQ(s.frame_length, std::optional<std::uint32_t>{0x0BADF00Du});
  EXPECT_EQ(s.bit_len_of_last_bit, std::optional<std::uint32_t>{0xD3D2D1D0u});
  EXPECT_EQ(s.trailing.size(), 4u);
  EXPECT_EQ(encode(s), bytes);
}

// Type 126's first lost object's time stamp is 8 bytes wide at 40 (as the
// 2026 edition prints it; the 2021 edition printed 4 bytes): a value with its
// high half set; the event count follows at 48.
TEST(DataLostEnd, U64At40) {
  auto bytes = case_image<data_lost_end_case>();
  put(bytes, 40, 0xFEDCBA9876543210u, 8);
  const auto s = decode_ok<blfx::data_lost_end>(bytes);
  EXPECT_EQ(blfx::data_lost_end::disk_fixed_size, 56u);
  EXPECT_EQ(s.first_object_lost_time_stamp, std::optional<std::uint64_t>{0xFEDCBA9876543210u});
  EXPECT_EQ(s.number_of_lost_events, std::optional<std::uint32_t>{0x33323130u});
  EXPECT_EQ(encode(s), bytes);
}

// Type 108's frame number is 8 bytes wide at 32 (CAN_and_General §3.42): a
// value with its high half set comes back whole.
TEST(VideoSync, U64At32) {
  auto bytes = case_image<video_sync_case>();
  put(bytes, 32, 0x8877665544332211u, 8);
  const auto s = decode_ok<blfx::video_sync>(bytes);
  EXPECT_EQ(s.frame_number, std::optional<std::uint64_t>{0x8877665544332211u});
  EXPECT_TRUE(s.trailing.empty());
  EXPECT_EQ(encode(s), bytes);
}

// Type 138's tail padding (52..55) is kept as found, as trailing bytes.
TEST(TunnelProtocolDecoderEvent, TailPaddingKept) {
  auto bytes = case_image<tunnel_protocol_decoder_event_case>();
  fill(bytes, 52, 4, 0xA5);
  const auto s = decode_ok<blfx::tunnel_protocol_decoder_event>(bytes);
  EXPECT_EQ(s.interface_id, std::optional<std::uint32_t>{pat<std::uint32_t>(5)});
  ASSERT_EQ(s.trailing.size(), 4u);
  EXPECT_EQ(encode(s), bytes);
}

// The GPS values are stored as found: a latitude of 150 (outside the
// conventional -90..90, inside the document's -180..180) and a longitude of
// -170 (outside the document's -90..90) decode and encode unchanged; so does
// a signalling NaN's bit pattern in the speed.
TEST(GpsEvent, ValuesStoredAsFound) {
  auto bytes = case_image<gps_event_case>();
  put(bytes, 40, std::bit_cast<std::uint64_t>(150.0), 8);
  put(bytes, 48, std::bit_cast<std::uint64_t>(-170.0), 8);
  put(bytes, 64, 0x7FF0000000000001u, 8);
  const auto s = decode_ok<blfx::gps_event>(bytes);
  EXPECT_EQ(s.latitude, std::optional<double>{150.0});
  EXPECT_EQ(s.longitude, std::optional<double>{-170.0});
  ASSERT_TRUE(s.speed.has_value());
  EXPECT_EQ(std::bit_cast<std::uint64_t>(*s.speed), 0x7FF0000000000001u);
  EXPECT_EQ(encode(s), bytes);
}

// Type 106: non-zero bytes in the gap after the channel (34..35) and in each
// line status's gap (46..47, 62..63) come back as zero, its tail padding
// (68..71) as found; each line status keeps its members.
TEST(AfdxStatus, NestedGapsZeroedTailPaddingKept) {
  auto bytes = case_image<afdx_status_case>();
  const std::size_t gaps[] = {34, 35, 46, 47, 62, 63};
  for (std::size_t g : gaps) {
    put(bytes, g, 0xAA, 1);
  }
  fill(bytes, 68, 4, 0xBB);
  const auto s = decode_ok<blfx::afdx_status>(bytes);
  EXPECT_EQ(s.status_a, afdx_status_case::value().status_a);
  EXPECT_EQ(s.status_b, afdx_status_case::value().status_b);
  ASSERT_TRUE(s.status_a.has_value());
  EXPECT_EQ(s.status_a->bitrate, 0x2F2E2D2Cu);
  EXPECT_EQ(bytes_of(s.trailing), std::vector<std::byte>(4, std::byte{0xBB}));
  auto expected = bytes;
  for (std::size_t g : gaps) {
    put(expected, g, 0, 1);
  }
  EXPECT_EQ(encode(s), expected);
}

// Type 106 cut at 60, inside line B: line A is present (its gap 46..47 comes
// back as zero), line B is absent, and its first 8 bytes (52..59, gap
// position 62 not reached) are trailing, kept as found.
TEST(AfdxStatus, CutInsideSecondLine) {
  auto full = case_image<afdx_status_case>();
  put(full, 46, 0xAA, 1);
  const auto bytes = cut(full, 60);
  const auto s = decode_ok<blfx::afdx_status>(bytes);
  EXPECT_TRUE(s.status_a.has_value());
  EXPECT_FALSE(s.status_b.has_value());
  EXPECT_EQ(s.trailing.size(), 8u);
  EXPECT_TRUE(blfx::has(s.anomalies, object_flags::fixed_part_short));
  auto expected = bytes;
  put(expected, 46, 0, 1);
  EXPECT_EQ(encode(s), expected);
}

// Encoding into the very buffer the struct was decoded from: a 1066-byte
// type 109 (two bytes past its structure) comes back unchanged.
TEST(AfdxErrorEvent, InPlaceEncode) {
  auto original = case_image<afdx_error_event_case>(1066);
  put(original, 1064, 0xEE, 1);
  put(original, 1065, 0xEF, 1);
  auto buffer = original;
  const auto s = decode_ok<blfx::afdx_error_event>(buffer);
  ASSERT_EQ(s.trailing.size(), 2u);
  ASSERT_TRUE(s.encode_to(buffer, blfx::encode_options{}).has_value());
  EXPECT_EQ(buffer, original);
}

}  // namespace
