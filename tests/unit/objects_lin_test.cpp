// The LIN objects without versioned layouts (types 11 to 16, 18 to 21, 42,
// 43, 54, 62 to 64, 75, 87, 89; LIN §3.2.1 to §3.2.9, §3.8 to §3.13, §3.15
// to §3.17, §3.19) through the public API, with the shared checks of
// fixed_object_checks.hpp: typed encode against byte images written here by
// hand from the measured offsets (docs/format-notes.md §11, §12.4), decode of
// those images, short objects cut at every member boundary, byte identity of
// a decode then encode at every object size, visit() dispatch and round trips
// through the writer and the reader. Then the per-type rules: the common bus
// event (LIN §3.1.4) at its measured offsets inside each object holding it,
// the frame length of types 11 and 12 kept as found and flagged above the
// 8-byte data array, type 54's double and its gaps, an in-place encode, and
// every LIN object of the document dispatched to a typed struct (the
// versioned ones are tested in objects_lin_versioned_test.cpp).
#include "fixed_object_checks.hpp"

#include <blfx/objects/lin.hpp>

#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using namespace blfx_fixed_checks;

// The bus event (LIN §3.1.4) as member k's pattern: start of frame (8 bytes)
// at +0, baud rate (4) at +8, channel (2) at +12, reserved (2) at +14.
blfx::lin_bus_event bus_event_pattern(unsigned k) {
  blfx::lin_bus_event e;
  e.sof = pat<std::uint64_t>(k, 0);
  e.event_baudrate = pat<std::uint32_t>(k, 8);
  e.channel = pat<std::uint16_t>(k, 12);
  e.reserved = {pattern_byte(k, 14), pattern_byte(k, 15)};
  return e;
}

template <std::size_t N>
std::array<std::byte, N> pat_bytes_from(unsigned k, std::size_t first) {
  std::array<std::byte, N> a{};
  for (std::size_t i = 0; i < N; ++i) {
    a[i] = pattern_byte(k, first + i);
  }
  return a;
}

// ---------------------------------------------------------------------------
// One case per type: its number, structure size, member offsets and widths
// (by hand, format-notes §12.4), the struct holding each member's pattern,
// and the struct's members as a tuple in order.

// Types 11 and 12 share one layout (LIN §3.2.1, §3.2.2): 52..55 tail padding.
// The frame length's pattern, 0x30, is above 8 (format-notes §12.4).
template <class T, std::uint32_t Number>
struct message_like_case {
  using type = T;
  static constexpr std::uint32_t number = Number;
  static constexpr std::size_t size = 56;
  static constexpr object_flags hand_image_anomalies = object_flags::exceeds_documented_max;
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 1}, {35, 1}, {36, 8}, {44, 1}, {45, 1}, {46, 1}, {47, 1}, {48, 2}, {50, 1}, {51, 1}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.id = pat<std::uint8_t>(2);
    s.dlc = pat<std::uint8_t>(3);
    s.data = pat_bytes<8>(4);
    s.fsm_id = pat<std::uint8_t>(5);
    s.fsm_state = pat<std::uint8_t>(6);
    s.header_time = pat<std::uint8_t>(7);
    s.full_time = pat<std::uint8_t>(8);
    s.crc = pat<std::uint16_t>(9);
    s.dir = pat<std::uint8_t>(10);
    s.reserved = pat<std::uint8_t>(11);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.id, s.dlc, s.data, s.fsm_id, s.fsm_state, s.header_time, s.full_time, s.crc, s.dir,
                    s.reserved);
  }
};

using message_case = message_like_case<blfx::lin_message, 11>;
using crc_error_case = message_like_case<blfx::lin_crc_error, 12>;

struct receive_error_case {
  using type = blfx::lin_receive_error;
  static constexpr std::uint32_t number = 14;
  static constexpr std::size_t size = 48;  // 44..47 tail padding
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 1}, {35, 1}, {36, 1}, {37, 1}, {38, 1}, {39, 1}, {40, 1}, {41, 1}, {42, 1}, {43, 1}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.id = pat<std::uint8_t>(2);
    s.dlc = pat<std::uint8_t>(3);
    s.fsm_id = pat<std::uint8_t>(4);
    s.fsm_state = pat<std::uint8_t>(5);
    s.header_time = pat<std::uint8_t>(6);
    s.full_time = pat<std::uint8_t>(7);
    s.state_reason = pat<std::uint8_t>(8);
    s.offending_byte = pat<std::uint8_t>(9);
    s.short_error = pat<std::uint8_t>(10);
    s.timeout_during_dlc_detection = pat<std::uint8_t>(11);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.id, s.dlc, s.fsm_id, s.fsm_state, s.header_time, s.full_time, s.state_reason,
                    s.offending_byte, s.short_error, s.timeout_during_dlc_detection);
  }
};

struct send_error_case {
  using type = blfx::lin_send_error;
  static constexpr std::uint32_t number = 15;
  static constexpr std::size_t size = 40;  // no gap
  static std::vector<member_spec> members() { return {{32, 2}, {34, 1}, {35, 1}, {36, 1}, {37, 1}, {38, 1}, {39, 1}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.id = pat<std::uint8_t>(2);
    s.dlc = pat<std::uint8_t>(3);
    s.fsm_id = pat<std::uint8_t>(4);
    s.fsm_state = pat<std::uint8_t>(5);
    s.header_time = pat<std::uint8_t>(6);
    s.full_time = pat<std::uint8_t>(7);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.id, s.dlc, s.fsm_id, s.fsm_state, s.header_time, s.full_time);
  }
};

struct sync_error_case {
  using type = blfx::lin_sync_error;
  static constexpr std::uint32_t number = 18;
  static constexpr std::size_t size = 48;  // 44..47 tail padding; four 2-byte time differences at 36
  static std::vector<member_spec> members() { return {{32, 2}, {34, 2}, {36, 8}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.dummy = pat<std::uint16_t>(2);
    s.time_diff = pat_array<std::uint16_t, 4>(3);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.dummy, s.time_diff);
  }
};

struct wakeup_event_case {
  using type = blfx::lin_wakeup_event;
  static constexpr std::uint32_t number = 21;
  static constexpr std::size_t size = 40;  // 36..39 tail padding
  static std::vector<member_spec> members() { return {{32, 2}, {34, 1}, {35, 1}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.signal = pat<std::uint8_t>(2);
    s.external = pat<std::uint8_t>(3);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.signal, s.external);
  }
};

struct spike_event_case {
  using type = blfx::lin_spike_event;
  static constexpr std::uint32_t number = 43;
  static constexpr std::size_t size = 40;  // 34..35 alignment gap
  static std::vector<member_spec> members() { return {{32, 2}, {36, 4}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.width = pat<std::uint32_t>(2);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.width);
  }
};

struct long_dom_signal_event_case {
  using type = blfx::lin_long_dom_signal_event;
  static constexpr std::uint32_t number = 64;
  static constexpr std::size_t size = 56;  // 52..55 tail padding; the bus event one 16-byte member at 32
  static std::vector<member_spec> members() { return {{32, 16}, {48, 1}, {49, 3}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.lin_bus_event = bus_event_pattern(1);
    s.signal_state = pat<std::uint8_t>(2);
    s.reserved = pat_bytes<3>(3);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.lin_bus_event, s.signal_state, s.reserved);
  }
};

struct statistic_event_case {
  using type = blfx::lin_statistic_event;
  static constexpr std::uint32_t number = 54;
  static constexpr std::size_t size = 72;  // 34..39 alignment gap, 68..71 tail padding
  static std::vector<member_spec> members() { return {{32, 2}, {40, 8}, {48, 4}, {52, 4}, {56, 4}, {60, 4}, {64, 4}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.bus_load = pat<double>(2);
    s.bursts_total = pat<std::uint32_t>(3);
    s.bursts_overrun = pat<std::uint32_t>(4);
    s.frames_sent = pat<std::uint32_t>(5);
    s.frames_received = pat<std::uint32_t>(6);
    s.frames_unanswered = pat<std::uint32_t>(7);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.bus_load, s.bursts_total, s.bursts_overrun, s.frames_sent, s.frames_received,
                    s.frames_unanswered);
  }
};

struct wakeup_event2_case {
  using type = blfx::lin_wakeup_event2;
  static constexpr std::uint32_t number = 62;
  static constexpr std::size_t size = 56;  // 52..55 tail padding
  static std::vector<member_spec> members() { return {{32, 16}, {48, 1}, {49, 1}, {50, 1}, {51, 1}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.lin_bus_event = bus_event_pattern(1);
    s.length_info = pat<std::uint8_t>(2);
    s.signal = pat<std::uint8_t>(3);
    s.external = pat<std::uint8_t>(4);
    s.reserved = pat<std::uint8_t>(5);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.lin_bus_event, s.length_info, s.signal, s.external, s.reserved);
  }
};

struct spike_event2_case {
  using type = blfx::lin_spike_event2;
  static constexpr std::uint32_t number = 63;
  static constexpr std::size_t size = 56;  // no gap
  static std::vector<member_spec> members() { return {{32, 16}, {48, 4}, {52, 1}, {53, 3}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.lin_bus_event = bus_event_pattern(1);
    s.width = pat<std::uint32_t>(2);
    s.internal = pat<std::uint8_t>(3);
    s.reserved = pat_bytes<3>(4);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.lin_bus_event, s.width, s.internal, s.reserved);
  }
};

struct long_dom_signal_event2_case {
  using type = blfx::lin_long_dom_signal_event2;
  static constexpr std::uint32_t number = 75;
  static constexpr std::size_t size = 64;  // no gap
  static std::vector<member_spec> members() { return {{32, 16}, {48, 1}, {49, 7}, {56, 8}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.lin_bus_event = bus_event_pattern(1);
    s.signal_state = pat<std::uint8_t>(2);
    s.reserved = pat_bytes<7>(3);
    s.length = pat<std::uint64_t>(4);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.lin_bus_event, s.signal_state, s.reserved, s.length);
  }
};

struct dlc_info_case {
  using type = blfx::lin_dlc_info;
  static constexpr std::uint32_t number = 13;
  static constexpr std::size_t size = 40;  // 36..39 tail padding
  static std::vector<member_spec> members() { return {{32, 2}, {34, 1}, {35, 1}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.id = pat<std::uint8_t>(2);
    s.dlc = pat<std::uint8_t>(3);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.id, s.dlc);
  }
};

struct checksum_info_case {
  using type = blfx::lin_checksum_info;
  static constexpr std::uint32_t number = 42;
  static constexpr std::size_t size = 40;  // 36..39 tail padding
  static std::vector<member_spec> members() { return {{32, 2}, {34, 1}, {35, 1}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.id = pat<std::uint8_t>(2);
    s.checksum_model = pat<std::uint8_t>(3);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.id, s.checksum_model);
  }
};

struct slave_timeout_case {
  using type = blfx::lin_slave_timeout;
  static constexpr std::uint32_t number = 16;
  static constexpr std::size_t size = 40;  // no gap
  static std::vector<member_spec> members() { return {{32, 2}, {34, 1}, {35, 1}, {36, 4}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.slave_id = pat<std::uint8_t>(2);
    s.state_id = pat<std::uint8_t>(3);
    s.follow_state_id = pat<std::uint32_t>(4);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.slave_id, s.state_id, s.follow_state_id);
  }
};

struct baudrate_event_case {
  using type = blfx::lin_baudrate_event;
  static constexpr std::uint32_t number = 19;
  static constexpr std::size_t size = 40;  // no gap
  static std::vector<member_spec> members() { return {{32, 2}, {34, 2}, {36, 4}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.dummy = pat<std::uint16_t>(2);
    s.baudrate = pat<std::int32_t>(3);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.dummy, s.baudrate);
  }
};

struct sleep_mode_event_case {
  using type = blfx::lin_sleep_mode_event;
  static constexpr std::uint32_t number = 20;
  static constexpr std::size_t size = 40;  // 36..39 tail padding
  static std::vector<member_spec> members() { return {{32, 2}, {34, 1}, {35, 1}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.reason = pat<std::uint8_t>(2);
    s.flags = pat<std::uint8_t>(3);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.reason, s.flags);
  }
};

struct unexpected_wakeup_case {
  using type = blfx::lin_unexpected_wakeup;
  static constexpr std::uint32_t number = 87;
  static constexpr std::size_t size = 64;  // no gap
  static std::vector<member_spec> members() { return {{32, 16}, {48, 8}, {56, 1}, {57, 7}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.lin_bus_event = bus_event_pattern(1);
    s.width = pat<std::uint64_t>(2);
    s.signal = pat<std::uint8_t>(3);
    s.reserved = pat_bytes<7>(4);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.lin_bus_event, s.width, s.signal, s.reserved);
  }
};

struct disturbance_event_case {
  using type = blfx::lin_disturbance_event;
  static constexpr std::uint32_t number = 89;
  static constexpr std::size_t size = 56;  // no gap
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 1}, {35, 1}, {36, 4}, {40, 4}, {44, 4}, {48, 4}, {52, 4}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.id = pat<std::uint8_t>(2);
    s.disturbing_frame_id = pat<std::uint8_t>(3);
    s.disturbance_type = pat<std::uint32_t>(4);
    s.byte_index = pat<std::uint32_t>(5);
    s.bit_index = pat<std::uint32_t>(6);
    s.bit_offset_in_sixteenth_bits = pat<std::uint32_t>(7);
    s.disturbance_length_in_sixteenth_bits = pat<std::uint32_t>(8);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.id, s.disturbing_frame_id, s.disturbance_type, s.byte_index, s.bit_index,
                    s.bit_offset_in_sixteenth_bits, s.disturbance_length_in_sixteenth_bits);
  }
};

}  // namespace

BLFX_FIXED_TESTS(LinMessage, message_case)
BLFX_FIXED_TESTS(LinCrcError, crc_error_case)
BLFX_FIXED_TESTS(LinReceiveError, receive_error_case)
BLFX_FIXED_TESTS(LinSendError, send_error_case)
BLFX_FIXED_TESTS(LinSyncError, sync_error_case)
BLFX_FIXED_TESTS(LinWakeupEvent, wakeup_event_case)
BLFX_FIXED_TESTS(LinSpikeEvent, spike_event_case)
BLFX_FIXED_TESTS(LinLongDomSignalEvent, long_dom_signal_event_case)
BLFX_FIXED_TESTS(LinStatisticEvent, statistic_event_case)
BLFX_FIXED_TESTS(LinWakeupEvent2, wakeup_event2_case)
BLFX_FIXED_TESTS(LinSpikeEvent2, spike_event2_case)
BLFX_FIXED_TESTS(LinLongDomSignalEvent2, long_dom_signal_event2_case)
BLFX_FIXED_TESTS(LinDlcInfo, dlc_info_case)
BLFX_FIXED_TESTS(LinChecksumInfo, checksum_info_case)
BLFX_FIXED_TESTS(LinSlaveTimeout, slave_timeout_case)
BLFX_FIXED_TESTS(LinBaudrateEvent, baudrate_event_case)
BLFX_FIXED_TESTS(LinSleepModeEvent, sleep_mode_event_case)
BLFX_FIXED_TESTS(LinUnexpectedWakeup, unexpected_wakeup_case)
BLFX_FIXED_TESTS(LinDisturbanceEvent, disturbance_event_case)

// ---------------------------------------------------------------------------
// Per-type rules.

namespace {

// The bus event every bus-event object holds at 32 (LIN §3.1.4; format-notes
// §12.4), with values written byte by byte here: start of frame
// 0x0807060504030201 at 32..39, baud rate 19200 (0x00004B00) at 40..43,
// channel 0x0A09 at 44..45, reserved 0xEE 0xEF at 46..47.
void put_bus_event(std::vector<std::byte>& v) {
  const std::uint8_t b[16] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
                              0x00, 0x4B, 0x00, 0x00, 0x09, 0x0A, 0xEE, 0xEF};
  for (std::size_t i = 0; i < 16; ++i) {
    put(v, 32 + i, b[i], 1);
  }
}

blfx::lin_bus_event bus_event_value() {
  blfx::lin_bus_event e;
  e.sof = 0x0807060504030201u;
  e.event_baudrate = 19200;
  e.channel = 0x0A09;
  e.reserved = {std::byte{0xEE}, std::byte{0xEF}};
  return e;
}

template <class C>
void check_bus_event_at_32() {
  using S = typename C::type;
  auto bytes = case_image<C>();
  put_bus_event(bytes);
  const auto s = decode_ok<S>(bytes);
  ASSERT_TRUE(s.lin_bus_event.has_value()) << C::number;
  EXPECT_EQ(s.lin_bus_event->sof, 0x0807060504030201u) << C::number;
  EXPECT_EQ(s.lin_bus_event->event_baudrate, 19200u) << C::number;
  EXPECT_EQ(s.lin_bus_event->channel, 0x0A09u) << C::number;
  EXPECT_EQ(s.lin_bus_event->reserved, (std::array<std::byte, 2>{std::byte{0xEE}, std::byte{0xEF}})) << C::number;
  EXPECT_EQ(encode(s), bytes) << C::number;

  // A struct built with those values writes them at those offsets.
  auto built = C::value();
  built.lin_bus_event = bus_event_value();
  EXPECT_EQ(encode(built), bytes) << C::number;

  // Cut inside the bus event (47 bytes): it is absent, its 15 bytes trailing.
  const auto part = cut(bytes, 47);
  const auto t = decode_ok<S>(part);
  EXPECT_FALSE(t.lin_bus_event.has_value()) << C::number;
  EXPECT_EQ(bytes_of(t.trailing), std::vector<std::byte>(part.begin() + 32, part.end())) << C::number;
  EXPECT_EQ(encode(t), part) << C::number;
}

}  // namespace

// The bus event (LIN §3.1.4) is one 16-byte member at 32 in each of the five
// objects holding it (types 62, 63, 64, 75, 87), its members at their
// measured offsets: start of frame +0 (8 bytes), baud rate +8 (4), channel
// +12 (2), reserved +14 (2). The deeper structures (§3.1.5 to §3.1.7), held
// only by the versioned objects, are checked at their offsets by the layout
// test (lin_layout_rows_test.cpp).
TEST(LinHelpers, NestedOffsets) {
  check_bus_event_at_32<wakeup_event2_case>();
  check_bus_event_at_32<spike_event2_case>();
  check_bus_event_at_32<long_dom_signal_event_case>();
  check_bus_event_at_32<long_dom_signal_event2_case>();
  check_bus_event_at_32<unexpected_wakeup_case>();
}

// The frame length of types 11 and 12 is reported as found and cuts
// nothing: the 8-byte data array is held whole and the object comes back
// byte for byte. A frame length above 8, the data array's size (LIN §3.2.1,
// §3.2.2), flags exceeds_documented_max; 8 and below do not (format-notes
// §12.4). A short object holding the frame length (35, one byte) is judged
// by it; one cut before it is not.
namespace {

template <class C>
void check_dlc() {
  using S = typename C::type;
  struct dlc_case {
    std::uint8_t dlc;
    bool flagged;
  };
  constexpr std::array<dlc_case, 6> dlcs{{{0, false}, {3, false}, {8, false}, {9, true}, {15, true}, {0xFF, true}}};
  for (const auto& [dlc, flagged] : dlcs) {
    auto bytes = case_image<C>();
    put(bytes, 35, dlc, 1);
    const auto s = decode_ok<S>(bytes);
    EXPECT_EQ(s.dlc, std::optional<std::uint8_t>{dlc});
    EXPECT_EQ(s.data, (std::optional<std::array<std::byte, 8>>{pat_bytes<8>(4)})) << int{dlc};
    EXPECT_EQ(s.anomalies, flagged ? object_flags::exceeds_documented_max : object_flags::none) << int{dlc};
    EXPECT_EQ(encode(s), bytes) << int{dlc};
  }
  auto bytes = case_image<C>();
  put(bytes, 35, 9, 1);
  const auto held = cut(bytes, 36);
  const auto s = decode_ok<S>(held);
  EXPECT_EQ(s.dlc, std::optional<std::uint8_t>{9});
  EXPECT_FALSE(s.data.has_value());
  EXPECT_EQ(s.anomalies, object_flags::fixed_part_short | object_flags::exceeds_documented_max);
  EXPECT_EQ(encode(s), held);
  const auto t = decode_ok<S>(cut(bytes, 35));
  EXPECT_FALSE(t.dlc.has_value());
  EXPECT_EQ(t.anomalies, object_flags::fixed_part_short);

  // Accepted on write: a built struct with a frame length of 200 is written
  // as it is.
  auto built = C::value();
  built.dlc = 200;
  auto want = case_image<C>();
  put(want, 35, 200, 1);
  EXPECT_EQ(encode(built), want);
}

}  // namespace

TEST(LinMessage, DlcKeptFlaggedAbove8) { check_dlc<message_case>(); }

TEST(LinCrcError, DlcKeptFlaggedAbove8) { check_dlc<crc_error_case>(); }

// The frame length of types 13, 14 and 15 has no data array beside it and no
// stated maximum: any value is kept and nothing is flagged (format-notes
// §12.4).
TEST(LinDlcInfo, DlcNotFlagged) {
  auto bytes = case_image<dlc_info_case>();
  put(bytes, 35, 0xFF, 1);
  EXPECT_EQ(decode_ok<blfx::lin_dlc_info>(bytes).anomalies, object_flags::none);
  bytes = case_image<receive_error_case>();
  put(bytes, 35, 0xFF, 1);
  EXPECT_EQ(decode_ok<blfx::lin_receive_error>(bytes).anomalies, object_flags::none);
  bytes = case_image<send_error_case>();
  put(bytes, 35, 0xFF, 1);
  EXPECT_EQ(decode_ok<blfx::lin_send_error>(bytes).anomalies, object_flags::none);
}

// Type 54: the bus load is an 8-byte double at 40 (12.5 is 0x4029000000000000);
// non-zero bytes in the alignment gap 34..39 come back as zero, the tail
// padding 68..71 as found.
TEST(LinStatisticEvent, BusLoadDoubleAndGaps) {
  auto bytes = case_image<statistic_event_case>();
  put(bytes, 40, 0x4029000000000000u, 8);
  for (std::size_t g = 34; g < 40; ++g) {
    put(bytes, g, 0xAA, 1);
  }
  for (std::size_t g = 68; g < 72; ++g) {
    put(bytes, g, 0xBB, 1);
  }
  const auto s = decode_ok<blfx::lin_statistic_event>(bytes);
  EXPECT_EQ(s.bus_load, std::optional<double>{12.5});
  EXPECT_EQ(bytes_of(s.trailing), std::vector<std::byte>(4, std::byte{0xBB}));
  auto want = bytes;
  for (std::size_t g = 34; g < 40; ++g) {
    put(want, g, 0, 1);
  }
  EXPECT_EQ(encode(s), want);
}

// Type 54: a bus load holding a signalling NaN's bits (0x7FF0000000000001)
// decodes to those bits and encodes back unchanged.
TEST(LinStatisticEvent, BusLoadSignallingNanBitsKept) {
  auto bytes = case_image<statistic_event_case>();
  put(bytes, 40, 0x7FF0000000000001u, 8);
  const auto s = decode_ok<blfx::lin_statistic_event>(bytes);
  ASSERT_TRUE(s.bus_load.has_value());
  EXPECT_EQ(std::bit_cast<std::uint64_t>(*s.bus_load), 0x7FF0000000000001u);
  EXPECT_EQ(encode(s), bytes);
}

// Type 43: non-zero bytes in the alignment gap 34..35 come back as zero.
TEST(LinSpikeEvent, GapZeroed) {
  auto bytes = case_image<spike_event_case>();
  put(bytes, 34, 0xAA, 1);
  put(bytes, 35, 0xAB, 1);
  const auto s = decode_ok<blfx::lin_spike_event>(bytes);
  EXPECT_EQ(s.width, std::optional<std::uint32_t>{pat<std::uint32_t>(2)});
  EXPECT_EQ(encode(s), case_image<spike_event_case>());
}

// Encoding into the very buffer the struct was decoded from: a 66-byte type
// 75 (two bytes past its structure) comes back unchanged.
TEST(LinLongDomSignalEvent2, InPlaceEncode) {
  auto original = case_image<long_dom_signal_event2_case>(66);
  put(original, 64, 0xEE, 1);
  put(original, 65, 0xEF, 1);
  auto buffer = original;
  const auto s = decode_ok<blfx::lin_long_dom_signal_event2>(buffer);
  ASSERT_EQ(s.trailing.size(), 2u);
  ASSERT_TRUE(s.encode_to(buffer, blfx::encode_options{}).has_value());
  EXPECT_EQ(buffer, original);
}

// ---------------------------------------------------------------------------
// Every LIN object type the document defines (LIN §3.2 to §3.20) has a typed
// struct, and visit() hands an object of each to the visitor as a typed
// struct, never as the object_view itself.

namespace {

template <class... Ts>
int structs_accepting(blfx::detail::type_list<Ts...>, std::uint32_t n) {
  return (int{blfx::detail::accepts_type<Ts>(n)} + ...);
}

}  // namespace

TEST(LinTypes, EveryDocumentedTypeTyped) {
  struct lin_type {
    std::uint32_t number;
    std::uint32_t size;
  };
  for (const lin_type o :
       {lin_type{11, 56}, lin_type{12, 56}, lin_type{13, 40}, lin_type{14, 48}, lin_type{15, 40}, lin_type{16, 40},
        lin_type{17, 40}, lin_type{18, 48}, lin_type{19, 40}, lin_type{20, 40}, lin_type{21, 40}, lin_type{42, 40},
        lin_type{43, 40}, lin_type{54, 72}, lin_type{57, 184}, lin_type{58, 104}, lin_type{59, 72},
        lin_type{60, 184}, lin_type{61, 184}, lin_type{62, 56}, lin_type{63, 56}, lin_type{64, 56},
        lin_type{75, 64}, lin_type{87, 64}, lin_type{88, 160}, lin_type{89, 56}, lin_type{105, 176}}) {
    EXPECT_EQ(structs_accepting(blfx::detail::typed_structs{}, o.number), 1) << o.number;
    const auto bytes = blfx::test::make_object(o.number, o.size, o.number);
    const bool typed = blfx::visit(view_of(bytes), [](const auto& x) -> bool {
      return !std::is_same_v<std::decay_t<decltype(x)>, blfx::object_view>;
    });
    EXPECT_TRUE(typed) << o.number;
  }
}
