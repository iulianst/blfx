// The objects of the Ethernet document (types 71, 102, 103, 114, 120 to 123,
// 133, 134, 136, 137, 141; Ethernet §3.1 to §3.9 and the 2026 edition's
// §3.10 to §3.13) through the public API, with the shared checks
// of fixed_object_checks.hpp and variable_object_checks.hpp: typed encode
// against byte images written by hand from the measured offsets (here, and
// in expected_images.hpp for the variable-length objects;
// docs/format-notes.md §11, §12.2), decode of those images, short objects
// cut at every member boundary, byte identity of a decode then encode at
// every object size, visit() dispatch and round trips through the writer and
// the reader. Then the per-type rules: the 48- and 56-byte status objects,
// the structure length (30 for 120 to 123, the caller's for 102, 18 by
// default), the shared structs of 120/121 and 122/123, the stated maxima,
// the observed object sizes and in-place encoding.
#include "expected_images.hpp"
#include "variable_object_checks.hpp"

#include <blfx/objects/ethernet.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

// ---------------------------------------------------------------------------
// The fixed-size objects (103, 114, 133): one case per type, its number,
// structure size, member offsets and widths (by hand, format-notes §12.2),
// the struct holding each member's pattern, and its members as a tuple.

namespace eth_fixed {

using namespace blfx_fixed_checks;

struct ethernet_status_case {
  using type = blfx::ethernet_status;
  static constexpr std::uint32_t number = 103;
  static constexpr std::size_t size = 56;
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 2}, {36, 1}, {37, 1}, {38, 1}, {39, 1}, {40, 1}, {41, 1}, {42, 1}, {43, 1}, {44, 4}, {48, 8}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.flags = pat<std::uint16_t>(2);
    s.link_status = pat<std::uint8_t>(3);
    s.ethernet_phy = pat<std::uint8_t>(4);
    s.duplex = pat<std::uint8_t>(5);
    s.mdi = pat<std::uint8_t>(6);
    s.connector = pat<std::uint8_t>(7);
    s.clock_mode = pat<std::uint8_t>(8);
    s.pairs = pat<std::uint8_t>(9);
    s.hardware_channel = pat<std::uint8_t>(10);
    s.bitrate = pat<std::uint32_t>(11);
    s.link_up_duration = pat<std::uint64_t>(12);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.flags, s.link_status, s.ethernet_phy, s.duplex, s.mdi, s.connector, s.clock_mode,
                    s.pairs, s.hardware_channel, s.bitrate, s.link_up_duration);
  }
};

struct ethernet_phy_state_case {
  using type = blfx::ethernet_phy_state;
  static constexpr std::uint32_t number = 133;
  static constexpr std::size_t size = 40;  // 39 tail padding
  static std::vector<member_spec> members() { return {{32, 2}, {34, 2}, {36, 1}, {37, 1}, {38, 1}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.flags = pat<std::uint16_t>(2);
    s.phy_state = pat<std::uint8_t>(3);
    s.phy_event = pat<std::uint8_t>(4);
    s.hardware_channel = pat<std::uint8_t>(5);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.flags, s.phy_state, s.phy_event, s.hardware_channel);
  }
};

struct ethernet_statistic_case {
  using type = blfx::ethernet_statistic;
  static constexpr std::uint32_t number = 114;
  static constexpr std::size_t size = 104;  // 34..39 alignment gap, 100..103 tail padding
  static std::vector<member_spec> members() {
    return {{32, 2}, {40, 8}, {48, 8}, {56, 8}, {64, 8}, {72, 8}, {80, 8}, {88, 8}, {96, 2}, {98, 2}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.rcv_ok_hw = pat<std::uint64_t>(2);
    s.xmit_ok_hw = pat<std::uint64_t>(3);
    s.rcv_error_hw = pat<std::uint64_t>(4);
    s.xmit_error_hw = pat<std::uint64_t>(5);
    s.rcv_bytes_hw = pat<std::uint64_t>(6);
    s.xmit_bytes_hw = pat<std::uint64_t>(7);
    s.rcv_no_buffer_hw = pat<std::uint64_t>(8);
    s.sqi = pat<std::int16_t>(9);
    s.hardware_channel = pat<std::uint16_t>(10);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.rcv_ok_hw, s.xmit_ok_hw, s.rcv_error_hw, s.xmit_error_hw, s.rcv_bytes_hw,
                    s.xmit_bytes_hw, s.rcv_no_buffer_hw, s.sqi, s.hardware_channel);
  }
};

// The 2026 edition's objects (Ethernet §3.10 to §3.13), as measured.
struct macsec_status_case {
  using type = blfx::macsec_status;
  static constexpr std::uint32_t number = 134;
  static constexpr std::size_t size = 48;  // 43 alignment gap
  static std::vector<member_spec> members() { return {{32, 2}, {34, 2}, {36, 1}, {37, 6}, {44, 2}, {46, 1}, {47, 1}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.flags = pat<std::uint16_t>(2);
    s.link_status = pat<std::uint8_t>(3);
    s.addr = pat_bytes<6>(4);
    s.port = pat<std::uint16_t>(5);
    s.an = pat<std::uint8_t>(6);
    s.hardware_channel = pat<std::uint8_t>(7);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.flags, s.link_status, s.addr, s.port, s.an, s.hardware_channel);
  }
};

struct ten_base_t1s_status_case {
  using type = blfx::ten_base_t1s_status;
  static constexpr std::uint32_t number = 136;
  static constexpr std::size_t size = 40;  // 37..39 tail padding
  static std::vector<member_spec> members() { return {{32, 2}, {34, 2}, {36, 1}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.status_field = pat<std::uint16_t>(2);
    s.hardware_channel = pat<std::uint8_t>(3);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.status_field, s.hardware_channel);
  }
};

struct ten_base_t1s_statistic_case {
  using type = blfx::ten_base_t1s_statistic;
  static constexpr std::uint32_t number = 137;
  static constexpr std::size_t size = 48;  // 34..35 alignment gap, 46..47 tail padding
  static std::vector<member_spec> members() { return {{32, 2}, {36, 4}, {40, 4}, {44, 2}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.remote_jabber_count = pat<std::uint32_t>(2);
    s.corrupted_transmit_count = pat<std::uint32_t>(3);
    s.hardware_channel = pat<std::uint16_t>(4);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.remote_jabber_count, s.corrupted_transmit_count, s.hardware_channel);
  }
};

struct ten_base_t1s_cycle_statistic_case {
  using type = blfx::ten_base_t1s_cycle_statistic;
  static constexpr std::uint32_t number = 141;
  static constexpr std::size_t size = 72;  // 34..39 alignment gap, 66..71 tail padding
  static std::vector<member_spec> members() {
    return {{32, 2}, {40, 8}, {48, 2}, {50, 2}, {52, 4}, {56, 4}, {60, 4}, {64, 2}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.cycle_counter = pat<std::uint64_t>(2);
    s.observed_empty_cycles = pat<std::uint16_t>(3);
    s.observed_cycles = pat<std::uint16_t>(4);
    s.curr_shortest_cycle_time = pat<std::uint32_t>(5);
    s.curr_longest_cycle_time = pat<std::uint32_t>(6);
    s.flags = pat<std::uint32_t>(7);
    s.hardware_channel = pat<std::uint16_t>(8);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.cycle_counter, s.observed_empty_cycles, s.observed_cycles,
                    s.curr_shortest_cycle_time, s.curr_longest_cycle_time, s.flags, s.hardware_channel);
  }
};

BLFX_FIXED_TESTS(EthernetStatus, ethernet_status_case)
BLFX_FIXED_TESTS(EthernetPhyState, ethernet_phy_state_case)
BLFX_FIXED_TESTS(EthernetStatistic, ethernet_statistic_case)
BLFX_FIXED_TESTS(MacsecStatus, macsec_status_case)
BLFX_FIXED_TESTS(TenBaseT1SStatus, ten_base_t1s_status_case)
BLFX_FIXED_TESTS(TenBaseT1SStatistic, ten_base_t1s_statistic_case)
BLFX_FIXED_TESTS(TenBaseT1SCycleStatistic, ten_base_t1s_cycle_statistic_case)

// Type 137's hardware channel is 2 bytes wide at 44, as measured (the
// document prints uint8_t): 0x1234 comes back whole, not cut to 0x34, and
// the tail padding after it (46..47) stays trailing.
TEST(TenBaseT1SStatistic, HardwareChannelU16At44) {
  auto bytes = case_image<ten_base_t1s_statistic_case>();
  put(bytes, 44, 0x1234, 2);
  const auto s = decode_ok<blfx::ten_base_t1s_statistic>(bytes);
  EXPECT_EQ(s.hardware_channel, std::optional<std::uint16_t>{0x1234});
  EXPECT_EQ(s.trailing.size(), 2u);
  EXPECT_EQ(encode(s), bytes);
  auto built = ten_base_t1s_statistic_case::value();
  built.hardware_channel = std::uint16_t{0x1234};
  const auto written = encode(built);
  ASSERT_EQ(written.size(), 48u);
  EXPECT_EQ(written[44], std::byte{0x34});
  EXPECT_EQ(written[45], std::byte{0x12});
}

// Flag and status bits the documents mark reserved or do not list are kept
// as found: the MACsec valid-field bits 5 to 15 (Ethernet §3.10), the
// 10BASE-T1S status bits 9 to 15 (§3.11) and every bit of the cycle
// statistic's flags (§3.13).
TEST(MacsecStatus, UnlistedFlagBitsKept) {
  auto bytes = case_image<macsec_status_case>();
  put(bytes, 34, 0xFFE0, 2);
  const auto s = decode_ok<blfx::macsec_status>(bytes);
  EXPECT_EQ(s.flags, std::optional<std::uint16_t>{0xFFE0});
  EXPECT_EQ(encode(s), bytes);
}

TEST(TenBaseT1SStatus, ReservedStatusBitsKept) {
  auto bytes = case_image<ten_base_t1s_status_case>();
  put(bytes, 34, 0xFE00, 2);
  const auto s = decode_ok<blfx::ten_base_t1s_status>(bytes);
  EXPECT_EQ(s.status_field, std::optional<std::uint16_t>{0xFE00});
  EXPECT_EQ(encode(s), bytes);
}

TEST(TenBaseT1SCycleStatistic, EveryFlagBitKept) {
  auto bytes = case_image<ten_base_t1s_cycle_statistic_case>();
  put(bytes, 60, 0xFFFFFFFFu, 4);
  const auto s = decode_ok<blfx::ten_base_t1s_cycle_statistic>(bytes);
  EXPECT_EQ(s.flags, std::optional<std::uint32_t>{0xFFFFFFFFu});
  EXPECT_EQ(encode(s), bytes);
}

// Type 103 before revision 1.5 of the document (Ethernet §3.2) is 48 bytes:
// every member up to the bit rate, no link-up duration. It decodes with that
// member absent and nothing trailing, flagged fixed_part_short (shorter than
// the 56-byte structure), and re-encodes as the same 48 bytes; a struct
// built without the duration encodes as that 48-byte form. The 56-byte
// object holds every member.
TEST(EthernetStatus, Version48And56) {
  const auto full = case_image<ethernet_status_case>();
  ASSERT_EQ(full.size(), 56u);
  const auto old = cut(full, 48);

  const auto s48 = decode_ok<blfx::ethernet_status>(old);
  EXPECT_EQ(s48.header.object_size, 48u);
  auto want48 = ethernet_status_case::value();
  want48.link_up_duration.reset();
  EXPECT_TRUE(ethernet_status_case::tie(s48) == ethernet_status_case::tie(want48));
  EXPECT_FALSE(s48.link_up_duration.has_value());
  EXPECT_TRUE(s48.trailing.empty());
  EXPECT_EQ(s48.anomalies, object_flags::fixed_part_short);
  EXPECT_EQ(encode(s48), old);
  EXPECT_EQ(encode(want48), old);

  const auto s56 = decode_ok<blfx::ethernet_status>(full);
  EXPECT_EQ(s56.link_up_duration, std::optional<std::uint64_t>{pat<std::uint64_t>(12)});
  EXPECT_EQ(s56.anomalies, object_flags::none);
  EXPECT_TRUE(s56.trailing.empty());
  EXPECT_EQ(encode(s56), full);
}

}  // namespace eth_fixed

// ---------------------------------------------------------------------------
// The variable-length objects (71, 102, 120 to 123): one case per struct (per
// number for the two shared structs), its image's description
// (expected_images.hpp: its number, where its fixed part ends, its members'
// offsets and widths by hand, format-notes §12.2, a length member naming its
// part, the structure length of 120 to 123 holding 30, the value the
// encoder writes, how many gap and pointer-slot bytes the fixed part
// holds), and its members, length members and parts as tuples.

namespace eth_var {

using namespace blfx_variable_checks;
using blfx_fixed_checks::pat;
using blfx_fixed_checks::pat_bytes;

std::span<const std::byte> span_of(const std::vector<std::byte>& v) { return {v.data(), v.size()}; }

struct ethernet_frame_case : blfx_expected_images::ethernet_frame_image {
  using type = blfx::ethernet_frame;
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<ethernet_frame_case>();
    s.source_address = pat_bytes<6>(1);
    s.channel = pat<std::uint16_t>(2);
    s.destination_address = pat_bytes<6>(3);
    s.dir = pat<std::uint16_t>(4);
    s.ether_type = pat<std::uint16_t>(5);
    s.tpid = pat<std::uint16_t>(6);
    s.tci = pat<std::uint16_t>(7);
    s.payload_length = static_cast<std::uint16_t>(p[0].size());
    s.payload = span_of(p[0]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.source_address, s.channel, s.destination_address, s.dir, s.ether_type, s.tpid, s.tci,
                    s.payload_length);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.payload_length);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.payload);
  }
};

struct ethernet_rx_error_case : blfx_expected_images::ethernet_rx_error_image {
  using type = blfx::ethernet_rx_error;
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<ethernet_rx_error_case>();
    s.struct_length = pat<std::uint16_t>(1);
    s.channel = pat<std::uint16_t>(2);
    s.dir = pat<std::uint16_t>(3);
    s.hardware_channel = pat<std::uint16_t>(4);
    s.fcs = pat<std::uint32_t>(5);
    s.frame_data_length = static_cast<std::uint16_t>(p[0].size());
    s.reserved_46 = pat<std::uint16_t>(7);
    s.error = pat<std::uint32_t>(8);
    s.frame_data = span_of(p[0]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.struct_length, s.channel, s.dir, s.hardware_channel, s.fcs, s.frame_data_length, s.reserved_46,
                    s.error);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.frame_data_length);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.frame_data);
  }
};

// Types 120 to 123: the frame-ex structure (120, 121) holds the reserved
// member at 60, the error-ex structure (122, 123) the error code there.
template <class T, std::uint32_t Number>
struct frame_ex_case : blfx_expected_images::frame_ex_image<Number> {
  using type = T;
  static auto& last(type& s) {
    if constexpr (std::is_same_v<T, blfx::ethernet_frame_ex>) {
      return s.reserved;
    } else {
      return s.error;
    }
  }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<frame_ex_case>();
    s.kind = static_cast<blfx::object_type>(Number);
    s.struct_length = 30;
    s.flags = pat<std::uint16_t>(2);
    s.channel = pat<std::uint16_t>(3);
    s.hardware_channel = pat<std::uint16_t>(4);
    s.frame_duration = pat<std::uint64_t>(5);
    s.frame_checksum = pat<std::uint32_t>(6);
    s.dir = pat<std::uint16_t>(7);
    s.frame_length = static_cast<std::uint16_t>(p[0].size());
    s.frame_handle = pat<std::uint32_t>(9);
    last(s) = pat<std::uint32_t>(10);
    s.frame_data = span_of(p[0]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    if constexpr (std::is_same_v<std::remove_cv_t<S>, blfx::ethernet_frame_ex>) {
      return std::tie(s.struct_length, s.flags, s.channel, s.hardware_channel, s.frame_duration, s.frame_checksum,
                      s.dir, s.frame_length, s.frame_handle, s.reserved);
    } else {
      return std::tie(s.struct_length, s.flags, s.channel, s.hardware_channel, s.frame_duration, s.frame_checksum,
                      s.dir, s.frame_length, s.frame_handle, s.error);
    }
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.frame_length);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.frame_data);
  }
};

using frame_ex_120 = frame_ex_case<blfx::ethernet_frame_ex, 120>;
using frame_ex_121 = frame_ex_case<blfx::ethernet_frame_ex, 121>;
using error_ex_122 = frame_ex_case<blfx::ethernet_error_ex, 122>;
using error_ex_123 = frame_ex_case<blfx::ethernet_error_ex, 123>;

BLFX_VARIABLE_TESTS(EthernetFrame, ethernet_frame_case)
BLFX_VARIABLE_TESTS(EthernetRxError, ethernet_rx_error_case)
BLFX_VARIABLE_TESTS(EthernetFrameEx, frame_ex_120)
BLFX_VARIABLE_TESTS(EthernetFrameForwarded, frame_ex_121)
BLFX_VARIABLE_TESTS(EthernetErrorEx, error_ex_122)
BLFX_VARIABLE_TESTS(EthernetErrorForwarded, error_ex_123)

// Only type 71's fixed part holds gap or pointer-slot bytes.
BLFX_VARIABLE_GAP_TEST(EthernetFrame, ethernet_frame_case)

template <class T>
T decode_bytes(const std::vector<std::byte>& b) {
  return blfx_fixed_checks::decode_ok<T>(b);
}

std::uint16_t u16_at(const std::vector<std::byte>& b, std::size_t at) {
  return static_cast<std::uint16_t>(std::to_integer<unsigned>(b.at(at)) |
                                    (std::to_integer<unsigned>(b.at(at + 1)) << 8));
}

// ---------------------------------------------------------------------------
// Object sizes (format-notes §11, §12.2): a 5-byte payload or frame makes a
// 69-byte type 71 (fixed part 64, the whole 32-bit structure) and a 69-byte
// type 120 (fixed part 64, not the 72-byte structure), as observed; and, by
// the same rule (not observed), a 57-byte type 102 (fixed part 52).

TEST(EthernetFrame, Payload5Osz69) {
  const auto five = make_parts({5});
  EXPECT_EQ(encode(ethernet_frame_case::value(five)).size(), 69u);
}

TEST(EthernetFrameEx, Frame5Osz69) {
  const auto five = make_parts({5});
  const auto bytes = encode(frame_ex_120::value(five));
  EXPECT_EQ(bytes.size(), 69u);
  EXPECT_EQ(u16_at(bytes, 32), 30u);
  EXPECT_EQ(u16_at(bytes, 54), 5u);
}

TEST(EthernetRxError, Frame5Osz57) {
  const auto five = make_parts({5});
  EXPECT_EQ(encode(ethernet_rx_error_case::value(five)).size(), 57u);
}

// ---------------------------------------------------------------------------
// The structure length at +32 (Ethernet §3.5 to §3.9; format-notes §12.2).

namespace {

// 120 to 123: written as 30 whatever the struct holds (a value, another
// value, or none).
template <class C>
void check_struct_length_30_written() {
  const auto parts = make_parts({3});
  const auto want = var_image<C>(parts);
  for (const std::optional<std::uint16_t> held :
       {std::optional<std::uint16_t>{}, std::optional<std::uint16_t>{0}, std::optional<std::uint16_t>{99},
        std::optional<std::uint16_t>{0xFFFF}}) {
    auto s = C::value(parts);
    s.struct_length = held;
    const auto bytes = encode(s);
    EXPECT_EQ(u16_at(bytes, 32), 30u);
    EXPECT_EQ(bytes, want);
  }
}

// A decoded object whose +32 holds another value (0, 10, 0x1234, 0xFFFF):
// the value is reported as found, nothing else changes, and the re-encode
// gives the object back with 30 there and every other byte as it was. The
// same for a short object (cut at 40) that holds the member.
template <class C>
void check_decoded_struct_length_reencoded_as_30() {
  const std::vector<std::byte> tail{std::byte{0x61}, std::byte{0x62}, std::byte{0x63}};
  const auto want = var_image<C>(make_parts({5}), tail);
  for (const std::uint16_t found :
       {std::uint16_t{0}, std::uint16_t{10}, std::uint16_t{0x1234}, std::uint16_t{0xFFFF}}) {
    auto in = want;
    put(in, 32, found, 2);
    const auto s = decode_bytes<typename C::type>(in);
    EXPECT_EQ(s.struct_length, std::optional<std::uint16_t>{found});
    EXPECT_EQ(s.anomalies, object_flags::none);
    EXPECT_EQ(s.trailing.size(), 3u);
    EXPECT_EQ(encode(s), want) << found;

    const auto short_in = cut(in, 40);
    const auto t = decode_bytes<typename C::type>(short_in);
    EXPECT_EQ(t.struct_length, std::optional<std::uint16_t>{found});
    auto short_want = short_in;
    put(short_want, 32, 30, 2);
    EXPECT_EQ(encode(t), short_want) << found;
  }
}

// A short struct without the structure length is not given 30 at +32:
// - a decoded 33-byte object (one trailing byte at +32) comes back as it was;
// - a struct flagged fixed_part_short with no member and 4 trailing bytes is
//   written with those bytes at +32;
// - a decoded 40-byte object whose structure length is then emptied is
//   written with zero there (an absent member before a present one).
template <class C>
void check_short_without_struct_length_keeps_trailing() {
  auto in = cut(var_image<C>(make_parts({3})), 33);
  in[32] = std::byte{0x5A};
  const auto s = decode_bytes<typename C::type>(in);
  EXPECT_FALSE(s.struct_length.has_value());
  ASSERT_EQ(s.trailing.size(), 1u);
  EXPECT_EQ(encode(s), in);

  const std::vector<std::byte> four{std::byte{0x5A}, std::byte{0x5B}, std::byte{0x5C}, std::byte{0x5D}};
  typename C::type built;
  built.kind = static_cast<blfx::object_type>(C::number);
  built.anomalies = object_flags::fixed_part_short;
  built.trailing = span_of(four);
  const auto b = encode(built);
  ASSERT_EQ(b.size(), 36u);
  EXPECT_EQ(std::vector<std::byte>(b.begin() + 32, b.end()), four);

  auto forty = decode_bytes<typename C::type>(cut(var_image<C>(make_parts({3})), 40));
  ASSERT_TRUE(forty.struct_length.has_value());
  forty.struct_length.reset();
  const auto f = encode(forty);
  ASSERT_EQ(f.size(), 40u);
  EXPECT_EQ(u16_at(f, 32), 0u);
}

}  // namespace

TEST(EthernetFrameEx, StructLength30Written) { check_struct_length_30_written<frame_ex_120>(); }
TEST(EthernetFrameForwarded, StructLength30Written) { check_struct_length_30_written<frame_ex_121>(); }
TEST(EthernetErrorEx, StructLength30Written) { check_struct_length_30_written<error_ex_122>(); }
TEST(EthernetErrorForwarded, StructLength30Written) { check_struct_length_30_written<error_ex_123>(); }

TEST(EthernetFrameEx, DecodedStructLengthReEncodedAs30) {
  check_decoded_struct_length_reencoded_as_30<frame_ex_120>();
}
TEST(EthernetFrameForwarded, DecodedStructLengthReEncodedAs30) {
  check_decoded_struct_length_reencoded_as_30<frame_ex_121>();
}
TEST(EthernetErrorEx, DecodedStructLengthReEncodedAs30) {
  check_decoded_struct_length_reencoded_as_30<error_ex_122>();
}
TEST(EthernetErrorForwarded, DecodedStructLengthReEncodedAs30) {
  check_decoded_struct_length_reencoded_as_30<error_ex_123>();
}

TEST(EthernetFrameEx, ShortStructWithoutStructLengthKeepsTrailing) {
  check_short_without_struct_length_keeps_trailing<frame_ex_120>();
}
TEST(EthernetErrorEx, ShortStructWithoutStructLengthKeepsTrailing) {
  check_short_without_struct_length_keeps_trailing<error_ex_122>();
}

// Type 102: the caller's value is written, 18 unless set; an explicit 0 is
// written as 0 (not taken as unset); an emptied member is written as zero,
// like any absent member; a decoded value comes back as it was.
TEST(EthernetRxError, StructLengthDefault18) {
  const auto parts = make_parts({3});
  blfx::ethernet_rx_error fresh;
  EXPECT_EQ(fresh.struct_length, std::optional<std::uint16_t>{18});
  fresh.frame_data = span_of(parts[0]);
  const auto bytes = encode(fresh);
  ASSERT_EQ(bytes.size(), 55u);
  EXPECT_EQ(u16_at(bytes, 32), 18u);
  EXPECT_EQ(u16_at(bytes, 44), 3u);

  for (const std::optional<std::uint16_t> held :
       {std::optional<std::uint16_t>{0}, std::optional<std::uint16_t>{28}, std::optional<std::uint16_t>{99},
        std::optional<std::uint16_t>{0xFFFF}, std::optional<std::uint16_t>{}}) {
    auto s = ethernet_rx_error_case::value(parts);
    s.struct_length = held;
    EXPECT_EQ(u16_at(encode(s), 32), held.value_or(0));
  }

  auto in = var_image<ethernet_rx_error_case>(parts);
  put(in, 32, 0xFFFF, 2);
  const auto d = decode_bytes<blfx::ethernet_rx_error>(in);
  EXPECT_EQ(d.struct_length, std::optional<std::uint16_t>{0xFFFF});
  EXPECT_EQ(encode(d), in);
}

// ---------------------------------------------------------------------------
// Types 120/121 and 122/123 share a struct each: `kind` is the number the
// object carries and the number written; a number of the other pair is
// refused.

namespace {

template <class T>
void check_kind(std::uint32_t own, std::uint32_t forwarded, std::uint32_t other) {
  using fwd_case = frame_ex_case<T, 0>;
  for (std::uint32_t n : {own, forwarded}) {
    auto bytes = var_image<fwd_case>(make_parts({3}), {}, n);
    const auto s = decode_bytes<T>(bytes);
    EXPECT_EQ(static_cast<std::uint32_t>(s.kind), n);
    EXPECT_EQ(encode(s), bytes) << n;
  }
  auto wrong = blfx::decode<T>(blfx_fixed_checks::view_of(var_image<fwd_case>(make_parts({3}), {}, other)));
  ASSERT_FALSE(wrong.has_value());
  EXPECT_EQ(wrong.error().code, blfx::errc::invalid_argument);
  T s;
  s.kind = static_cast<blfx::object_type>(other);
  auto size = s.encoded_size(blfx::encode_options{});
  ASSERT_FALSE(size.has_value());
  EXPECT_EQ(size.error().code, blfx::errc::invalid_object);
}

}  // namespace

TEST(EthernetFrameEx, KindFromNumber) { check_kind<blfx::ethernet_frame_ex>(120, 121, 122); }
TEST(EthernetErrorEx, KindFromNumber) { check_kind<blfx::ethernet_error_ex>(122, 123, 121); }

// ---------------------------------------------------------------------------
// Stated maxima (Ethernet §3.1: 1582 payload bytes; §3.6 to §3.9: 1612 frame
// bytes; §3.5 states none): flagged on read, accepted on write.

namespace {

template <class T>
void check_frame_max(std::size_t max, std::optional<std::span<const std::byte>> T::*part) {
  for (std::size_t n : {max, max + 1}) {
    std::vector<std::byte> frame(n, std::byte{0x5A});
    T s;
    s.*part = span_of(frame);
    const auto bytes = encode(s);  // accepted on write
    EXPECT_EQ(bytes.size(), T::disk_fixed_size + n);
    const auto d = decode_bytes<T>(bytes);
    ASSERT_TRUE((d.*part).has_value());
    EXPECT_EQ((d.*part)->size(), n);
    EXPECT_EQ(blfx::has(d.anomalies, object_flags::exceeds_documented_max), n > max) << n;
  }
}

}  // namespace

TEST(EthernetFrame, AboveMaxFlaggedAccepted) {
  check_frame_max<blfx::ethernet_frame>(1582, &blfx::ethernet_frame::payload);
}
TEST(EthernetFrameEx, AboveMaxFlaggedAccepted) {
  check_frame_max<blfx::ethernet_frame_ex>(1612, &blfx::ethernet_frame_ex::frame_data);
}
TEST(EthernetErrorEx, AboveMaxFlaggedAccepted) {
  check_frame_max<blfx::ethernet_error_ex>(1612, &blfx::ethernet_error_ex::frame_data);
}

TEST(EthernetRxError, NoStatedMaximum) {
  std::vector<std::byte> frame(5000, std::byte{0x5A});
  blfx::ethernet_rx_error s;
  s.frame_data = span_of(frame);
  const auto d = decode_bytes<blfx::ethernet_rx_error>(encode(s));
  EXPECT_EQ(d.anomalies, object_flags::none);
}

// ---------------------------------------------------------------------------
// In-place encoding: the trailing bytes may lie in the output (moved first);
// the frame lying there is refused before anything is written.

TEST(EthernetFrameEx, InPlaceShortObject) {
  // A 50-byte object: members to 48, bytes 48..49 trailing, +32 holding 7.
  auto in = cut(default_image<frame_ex_120>(), 50);
  put(in, 32, 7, 2);
  auto want = in;
  put(want, 32, 30, 2);
  for (int shift : {1, -1}) {
    std::vector<std::byte> buf(60, std::byte{0});
    const std::size_t from = 4;
    std::copy(in.begin(), in.end(), buf.begin() + static_cast<std::ptrdiff_t>(from));
    const auto s = blfx_fixed_checks::decode_span<blfx::ethernet_frame_ex>(
        std::span<const std::byte>{buf.data() + from, in.size()});
    const std::size_t to = static_cast<std::size_t>(static_cast<int>(from) + shift);
    ASSERT_TRUE(s.encode_to(std::span<std::byte>{buf.data() + to, in.size()}, blfx::encode_options{}).has_value());
    EXPECT_EQ(std::vector<std::byte>(buf.begin() + static_cast<std::ptrdiff_t>(to),
                                     buf.begin() + static_cast<std::ptrdiff_t>(to + in.size())),
              want)
        << shift;
  }
}

TEST(EthernetFrameEx, InPlaceWithFrameRefused) {
  auto bytes = default_image<frame_ex_120>();
  const auto before = bytes;
  const auto s = decode_bytes<blfx::ethernet_frame_ex>(bytes);
  auto e = s.encode_to(bytes, blfx::encode_options{});
  ASSERT_FALSE(e.has_value());
  EXPECT_EQ(e.error().code, blfx::errc::invalid_argument);
  EXPECT_EQ(bytes, before);  // nothing written
}

}  // namespace eth_var
