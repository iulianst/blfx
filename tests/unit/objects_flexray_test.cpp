// The objects of the FlexRay document (types 40, 41, 47 to 50, 66; FlexRay
// §3.5 to §3.11) through the public API, with the shared checks of
// fixed_object_checks.hpp: typed encode against byte images written here by
// hand from the measured offsets (docs/format-notes.md §11, §12.3), decode of
// those images, short objects cut at every member boundary, byte identity of
// a decode then encode at every object size, visit() dispatch and round trips
// through the writer and the reader. Then the per-type rules: type 48's
// reserved array of sixteen 2-byte values (element 0 the symbol type), the
// byte and data counts kept as found without cutting the payload and flagged
// exceeds_documented_max above the document's maxima, and the obsolete types
// 29, 30 and 45, which stay opaque.
#include "fixed_object_checks.hpp"

#include <blfx/objects/flexray.hpp>

#include <gtest/gtest.h>

#include <array>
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

// ---------------------------------------------------------------------------
// One case per type: its number, structure size, member offsets and widths
// (by hand, format-notes §12.3), the struct holding each member's pattern,
// and the struct's members as a tuple in order.

struct v6_start_cycle_event_case {
  using type = blfx::flexray_v6_start_cycle_event;
  static constexpr std::uint32_t number = 40;
  static constexpr std::size_t size = 56;  // no gap
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 1}, {35, 1}, {36, 4}, {40, 4}, {44, 4}, {48, 4}, {52, 2}, {54, 2}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.dir = pat<std::uint8_t>(2);
    s.low_time = pat<std::uint8_t>(3);
    s.fpga_tick = pat<std::uint32_t>(4);
    s.fpga_tick_overflow = pat<std::uint32_t>(5);
    s.client_index = pat<std::uint32_t>(6);
    s.cluster_time = pat<std::uint32_t>(7);
    s.data_bytes = pat_bytes<2>(8);
    s.reserved = pat<std::uint16_t>(9);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.dir, s.low_time, s.fpga_tick, s.fpga_tick_overflow, s.client_index, s.cluster_time,
                    s.data_bytes, s.reserved);
  }
};

struct v6_message_case {
  using type = blfx::flexray_v6_message;
  static constexpr std::uint32_t number = 41;
  static constexpr std::size_t size = 128;  // no gap
  // The length's pattern, 0xB0, is above 64 (FlexRay §3.6; format-notes §12.3).
  static constexpr object_flags hand_image_anomalies = object_flags::exceeds_documented_max;
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 1}, {35, 1}, {36, 4}, {40, 4}, {44, 4}, {48, 4}, {52, 2},
            {54, 2}, {56, 2}, {58, 1}, {59, 1}, {60, 1}, {61, 1}, {62, 2}, {64, 64}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.dir = pat<std::uint8_t>(2);
    s.low_time = pat<std::uint8_t>(3);
    s.fpga_tick = pat<std::uint32_t>(4);
    s.fpga_tick_overflow = pat<std::uint32_t>(5);
    s.client_index = pat<std::uint32_t>(6);
    s.cluster_time = pat<std::uint32_t>(7);
    s.frame_id = pat<std::uint16_t>(8);
    s.header_crc = pat<std::uint16_t>(9);
    s.frame_state = pat<std::uint16_t>(10);
    s.length = pat<std::uint8_t>(11);
    s.cycle = pat<std::uint8_t>(12);
    s.header_bit_mask = pat<std::uint8_t>(13);
    s.reserved1 = pat<std::uint8_t>(14);
    s.reserved2 = pat<std::uint16_t>(15);
    s.data_bytes = pat_bytes<64>(16);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.dir, s.low_time, s.fpga_tick, s.fpga_tick_overflow, s.client_index, s.cluster_time,
                    s.frame_id, s.header_crc, s.frame_state, s.length, s.cycle, s.header_bit_mask, s.reserved1,
                    s.reserved2, s.data_bytes);
  }
};

struct vfr_receive_msg_case {
  using type = blfx::flexray_vfr_receive_msg;
  static constexpr std::uint32_t number = 50;
  // 39 and 59 alignment gaps, 330..335 tail padding; direction and cycle one
  // byte wide.
  static constexpr std::size_t size = 336;
  // The data count's pattern, 0xB1B0, is above 254 (FlexRay §3.7).
  static constexpr object_flags hand_image_anomalies = object_flags::exceeds_documented_max;
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 2}, {36, 2}, {38, 1}, {40, 4}, {44, 4}, {48, 2}, {50, 2}, {52, 2},
            {54, 2}, {56, 2}, {58, 1}, {60, 4}, {64, 4}, {68, 4}, {72, 4}, {76, 254}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.version = pat<std::uint16_t>(2);
    s.channel_mask = pat<std::uint16_t>(3);
    s.dir = pat<std::uint8_t>(4);
    s.client_index = pat<std::uint32_t>(5);
    s.cluster_no = pat<std::uint32_t>(6);
    s.frame_id = pat<std::uint16_t>(7);
    s.header_crc1 = pat<std::uint16_t>(8);
    s.header_crc2 = pat<std::uint16_t>(9);
    s.byte_count = pat<std::uint16_t>(10);
    s.data_count = pat<std::uint16_t>(11);
    s.cycle = pat<std::uint8_t>(12);
    s.tag = pat<std::uint32_t>(13);
    s.data = pat<std::uint32_t>(14);
    s.frame_flags = pat<std::uint32_t>(15);
    s.app_parameter = pat<std::uint32_t>(16);
    s.data_bytes = pat_bytes<254>(17);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.version, s.channel_mask, s.dir, s.client_index, s.cluster_no, s.frame_id,
                    s.header_crc1, s.header_crc2, s.byte_count, s.data_count, s.cycle, s.tag, s.data, s.frame_flags,
                    s.app_parameter, s.data_bytes);
  }
};

struct vfr_receive_msg_ex_case {
  using type = blfx::flexray_vfr_receive_msg_ex;
  static constexpr std::uint32_t number = 66;
  // No interior gap, 370..375 tail padding; direction and cycle two bytes
  // wide.
  static constexpr std::size_t size = 376;
  // The data count's pattern, 0xB1B0, is above 254 (FlexRay §3.8).
  static constexpr object_flags hand_image_anomalies = object_flags::exceeds_documented_max;
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 2}, {36, 2}, {38, 2}, {40, 4}, {44, 4}, {48, 2}, {50, 2},
            {52, 2}, {54, 2}, {56, 2}, {58, 2}, {60, 4}, {64, 4}, {68, 4}, {72, 4},
            {76, 4}, {80, 4}, {84, 2}, {86, 2}, {88, 2}, {90, 2}, {92, 24}, {116, 254}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.version = pat<std::uint16_t>(2);
    s.channel_mask = pat<std::uint16_t>(3);
    s.dir = pat<std::uint16_t>(4);
    s.client_index = pat<std::uint32_t>(5);
    s.cluster_no = pat<std::uint32_t>(6);
    s.frame_id = pat<std::uint16_t>(7);
    s.header_crc1 = pat<std::uint16_t>(8);
    s.header_crc2 = pat<std::uint16_t>(9);
    s.byte_count = pat<std::uint16_t>(10);
    s.data_count = pat<std::uint16_t>(11);
    s.cycle = pat<std::uint16_t>(12);
    s.tag = pat<std::uint32_t>(13);
    s.data = pat<std::uint32_t>(14);
    s.frame_flags = pat<std::uint32_t>(15);
    s.app_parameter = pat<std::uint32_t>(16);
    s.frame_crc = pat<std::uint32_t>(17);
    s.frame_length_ns = pat<std::uint32_t>(18);
    s.frame_id1 = pat<std::uint16_t>(19);
    s.pdu_offset = pat<std::uint16_t>(20);
    s.blf_log_mask = pat<std::uint16_t>(21);
    s.reserved_w = pat<std::uint16_t>(22);
    s.reserved = pat_array<std::uint32_t, 6>(23);
    s.data_bytes = pat_bytes<254>(24);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.version, s.channel_mask, s.dir, s.client_index, s.cluster_no, s.frame_id,
                    s.header_crc1, s.header_crc2, s.byte_count, s.data_count, s.cycle, s.tag, s.data, s.frame_flags,
                    s.app_parameter, s.frame_crc, s.frame_length_ns, s.frame_id1, s.pdu_offset, s.blf_log_mask,
                    s.reserved_w, s.reserved, s.data_bytes);
  }
};

struct vfr_start_cycle_case {
  using type = blfx::flexray_vfr_start_cycle;
  static constexpr std::uint32_t number = 49;
  static constexpr std::size_t size = 96;  // 62..63 alignment gap, 90..95 tail padding
  // The NM size's pattern, 0x8180, is above 12 (FlexRay §3.9.2).
  static constexpr object_flags hand_image_anomalies = object_flags::exceeds_documented_max;
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 2}, {36, 2}, {38, 1}, {39, 1}, {40, 4}, {44, 4}, {48, 2}, {50, 12}, {64, 4}, {68, 20},
            {88, 2}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.version = pat<std::uint16_t>(2);
    s.channel_mask = pat<std::uint16_t>(3);
    s.dir = pat<std::uint8_t>(4);
    s.cycle = pat<std::uint8_t>(5);
    s.client_index = pat<std::uint32_t>(6);
    s.cluster_no = pat<std::uint32_t>(7);
    s.nm_size = pat<std::uint16_t>(8);
    s.data_bytes = pat_bytes<12>(9);
    s.tag = pat<std::uint32_t>(10);
    s.data = pat_array<std::uint32_t, 5>(11);
    s.reserved = pat<std::uint16_t>(12);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.version, s.channel_mask, s.dir, s.cycle, s.client_index, s.cluster_no, s.nm_size,
                    s.data_bytes, s.tag, s.data, s.reserved);
  }
};

struct vfr_status_case {
  using type = blfx::flexray_vfr_status;
  static constexpr std::uint32_t number = 48;
  // 39 alignment gap, 100..103 tail padding; the reserved array is one
  // 32-byte member at 68.
  static constexpr std::size_t size = 104;
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 2}, {36, 2}, {38, 1}, {40, 4}, {44, 4}, {48, 4}, {52, 4}, {56, 4}, {60, 8}, {68, 32}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.version = pat<std::uint16_t>(2);
    s.channel_mask = pat<std::uint16_t>(3);
    s.cycle = pat<std::uint8_t>(4);
    s.client_index = pat<std::uint32_t>(5);
    s.cluster_no = pat<std::uint32_t>(6);
    s.wus = pat<std::uint32_t>(7);
    s.cc_sync_state = pat<std::uint32_t>(8);
    s.tag = pat<std::uint32_t>(9);
    s.data = pat_array<std::uint32_t, 2>(10);
    s.reserved = pat_array<std::uint16_t, 16>(11);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.version, s.channel_mask, s.cycle, s.client_index, s.cluster_no, s.wus,
                    s.cc_sync_state, s.tag, s.data, s.reserved);
  }
};

struct vfr_error_case {
  using type = blfx::flexray_vfr_error;
  static constexpr std::uint32_t number = 47;
  static constexpr std::size_t size = 72;  // 39 alignment gap, 70..71 tail padding
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 2}, {36, 2}, {38, 1}, {40, 4}, {44, 4}, {48, 4}, {52, 16}, {68, 2}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.version = pat<std::uint16_t>(2);
    s.channel_mask = pat<std::uint16_t>(3);
    s.cycle = pat<std::uint8_t>(4);
    s.client_index = pat<std::uint32_t>(5);
    s.cluster_no = pat<std::uint32_t>(6);
    s.tag = pat<std::uint32_t>(7);
    s.data = pat_array<std::uint32_t, 4>(8);
    s.reserved = pat<std::uint16_t>(9);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.version, s.channel_mask, s.cycle, s.client_index, s.cluster_no, s.tag, s.data,
                    s.reserved);
  }
};

}  // namespace

BLFX_FIXED_TESTS(FlexrayV6StartCycleEvent, v6_start_cycle_event_case)
BLFX_FIXED_TESTS(FlexrayV6Message, v6_message_case)
BLFX_FIXED_TESTS(FlexrayVFrReceiveMsg, vfr_receive_msg_case)
BLFX_FIXED_TESTS(FlexrayVFrReceiveMsgEx, vfr_receive_msg_ex_case)
BLFX_FIXED_TESTS(FlexrayVFrStartCycle, vfr_start_cycle_case)
BLFX_FIXED_TESTS(FlexrayVFrStatus, vfr_status_case)
BLFX_FIXED_TESTS(FlexrayVFrError, vfr_error_case)

// ---------------------------------------------------------------------------
// Per-type rules.

namespace {

// A payload member's value (one name, so a comparison fits in one macro
// argument).
template <std::size_t N>
using payload = std::optional<std::array<std::byte, N>>;

// The 2-byte little-endian value at `at`.
std::uint16_t u16_at(const std::vector<std::byte>& v, std::size_t at) {
  return static_cast<std::uint16_t>(std::to_integer<unsigned>(v.at(at)) |
                                    (std::to_integer<unsigned>(v.at(at + 1)) << 8));
}

}  // namespace

// Type 48's reserved member (FlexRay §3.10.2 prints mReserved[0], the symbol
// type, and mReserved[15]) is one array of sixteen 2-byte values, 32 bytes at
// 68 (format-notes §12.3): element 0 is bytes 68..69, element 15 bytes
// 98..99. An object holding only part of it (70 or 99 bytes) has the whole
// array absent and those bytes trailing; at 100 bytes it is present.
TEST(FlexrayVFrStatus, ReservedArray) {
  auto full = case_image<vfr_status_case>();
  put(full, 68, 4, 2);  // symbol type 4 (FlexRay §3.10.2)
  const auto s = decode_ok<blfx::flexray_vfr_status>(full);
  ASSERT_TRUE(s.reserved.has_value());
  EXPECT_EQ(s.reserved->at(0), 4u);
  for (std::size_t j = 1; j < 16; ++j) {
    EXPECT_EQ(s.reserved->at(j), u16_at(full, 68 + 2 * j)) << j;
  }
  EXPECT_EQ(s.reserved->at(15), pat<std::uint16_t>(11, 30));
  EXPECT_EQ(s.trailing.size(), 4u);  // 100..103 tail padding
  EXPECT_EQ(encode(s), full);

  for (const std::size_t n : {std::size_t{68}, std::size_t{70}, std::size_t{99}}) {
    const auto part = cut(full, n);
    const auto t = decode_ok<blfx::flexray_vfr_status>(part);
    EXPECT_FALSE(t.reserved.has_value()) << n;
    EXPECT_TRUE(t.data.has_value()) << n;
    EXPECT_EQ(bytes_of(t.trailing), std::vector<std::byte>(part.begin() + 68, part.end())) << n;
    EXPECT_TRUE(blfx::has(t.anomalies, object_flags::fixed_part_short)) << n;
    EXPECT_EQ(encode(t), part) << n;
  }
  const auto t100 = decode_ok<blfx::flexray_vfr_status>(cut(full, 100));
  ASSERT_TRUE(t100.reserved.has_value());
  EXPECT_EQ(t100.reserved->at(0), 4u);
  EXPECT_TRUE(t100.trailing.empty());

  // A struct built with a symbol type writes it at 68, the other elements
  // after it.
  auto built = vfr_status_case::value();
  built.reserved->at(0) = 3;
  auto want = case_image<vfr_status_case>();
  put(want, 68, 3, 2);
  EXPECT_EQ(encode(built), want);
}

// The byte and data counts (and type 41's length, type 49's NM size) are
// reported as found and cut nothing: the payload array is held whole and the
// object comes back byte for byte, whether the count is below the array or
// far above it. A count above the maximum the document states flags
// exceeds_documented_max, one at it does not (format-notes §12.3): the data
// count of types 50 and 66 above 254 bytes stored in the 254-byte array
// (FlexRay §3.7, §3.8), type 41's length above 64 (§3.6, its 64-byte array,
// unit not stated), type 49's NM size above 12 (§3.9.2, the NM vector's
// largest length). The byte count is never flagged: it is the frame's payload
// length, which may exceed what the array holds (§3.7, §3.8). The byte and
// data counts differ in every case, so a decode that swapped them fails.

namespace {

struct count_case {
  std::uint16_t byte_count;
  std::uint16_t data_count;
  bool flagged;
};

constexpr std::array<count_case, 6> receive_counts{{
    {5, 3, false},
    {0xFFFF, 254, false},  // byte count far above the array: not flagged
    {254, 253, false},
    {7, 255, true},
    {255, 0xFFFF, true},
    {0, 0x1234, true},
}};

template <class C, unsigned DataPattern>
void check_receive_counts() {
  using S = typename C::type;
  for (const count_case& c : receive_counts) {
    auto bytes = case_image<C>();
    put(bytes, 54, c.byte_count, 2);
    put(bytes, 56, c.data_count, 2);
    const auto s = decode_ok<S>(bytes);
    EXPECT_EQ(s.byte_count, std::optional<std::uint16_t>{c.byte_count}) << c.data_count;
    EXPECT_EQ(s.data_count, std::optional<std::uint16_t>{c.data_count}) << c.data_count;
    EXPECT_EQ(s.data_bytes, (payload<254>{pat_bytes<254>(DataPattern)})) << c.data_count;
    EXPECT_EQ(s.anomalies, c.flagged ? object_flags::exceeds_documented_max : object_flags::none) << c.data_count;
    EXPECT_EQ(encode(s), bytes) << c.data_count;
  }
  // A short object holding the data count is judged by it as well; one cut
  // before it holds no count and is not.
  auto bytes = case_image<C>();
  put(bytes, 54, 9, 2);
  put(bytes, 56, 255, 2);
  const auto held = cut(bytes, 58);
  const auto s = decode_ok<S>(held);
  EXPECT_EQ(s.data_count, std::optional<std::uint16_t>{255});
  EXPECT_EQ(s.anomalies, object_flags::fixed_part_short | object_flags::exceeds_documented_max);
  EXPECT_EQ(encode(s), held);
  const auto t = decode_ok<S>(cut(bytes, 57));
  EXPECT_FALSE(t.data_count.has_value());
  EXPECT_EQ(t.anomalies, object_flags::fixed_part_short);
}

}  // namespace

TEST(FlexrayVFrReceiveMsg, CountsKeptDataCountFlaggedAbove254) {
  check_receive_counts<vfr_receive_msg_case, 17>();
}

TEST(FlexrayVFrReceiveMsgEx, CountsKeptDataCountFlaggedAbove254) {
  check_receive_counts<vfr_receive_msg_ex_case, 24>();
}

TEST(FlexrayV6Message, LengthKeptFlaggedAbove64) {
  struct length_case {
    std::uint8_t length;
    bool flagged;
  };
  constexpr std::array<length_case, 5> lengths{{{3, false}, {32, false}, {64, false}, {65, true}, {0xFF, true}}};
  for (const auto& [length, flagged] : lengths) {
    auto bytes = case_image<v6_message_case>();
    put(bytes, 58, length, 1);
    const auto s = decode_ok<blfx::flexray_v6_message>(bytes);
    EXPECT_EQ(s.length, std::optional<std::uint8_t>{length});
    EXPECT_EQ(s.data_bytes, (payload<64>{pat_bytes<64>(16)})) << int{length};
    EXPECT_EQ(s.anomalies, flagged ? object_flags::exceeds_documented_max : object_flags::none) << int{length};
    EXPECT_EQ(encode(s), bytes) << int{length};
  }
  // A short object holding the length (58, one byte) is judged by it as
  // well; one cut before it holds no length and is not.
  auto bytes = case_image<v6_message_case>();
  put(bytes, 58, 65, 1);
  const auto held = cut(bytes, 59);
  const auto s = decode_ok<blfx::flexray_v6_message>(held);
  EXPECT_EQ(s.length, std::optional<std::uint8_t>{65});
  EXPECT_EQ(s.anomalies, object_flags::fixed_part_short | object_flags::exceeds_documented_max);
  EXPECT_EQ(encode(s), held);
  const auto t = decode_ok<blfx::flexray_v6_message>(cut(bytes, 58));
  EXPECT_FALSE(t.length.has_value());
  EXPECT_EQ(t.anomalies, object_flags::fixed_part_short);
}

TEST(FlexrayVFrStartCycle, NmSizeKeptFlaggedAbove12) {
  struct size_case {
    std::uint16_t size;
    bool flagged;
  };
  constexpr std::array<size_case, 5> sizes{{{3, false}, {12, false}, {13, true}, {0x100, true}, {0xFFFF, true}}};
  for (const auto& [size, flagged] : sizes) {
    auto bytes = case_image<vfr_start_cycle_case>();
    put(bytes, 48, size, 2);
    const auto s = decode_ok<blfx::flexray_vfr_start_cycle>(bytes);
    EXPECT_EQ(s.nm_size, std::optional<std::uint16_t>{size});
    EXPECT_EQ(s.data_bytes, (payload<12>{pat_bytes<12>(9)})) << size;
    EXPECT_EQ(s.anomalies, flagged ? object_flags::exceeds_documented_max : object_flags::none) << size;
    EXPECT_EQ(encode(s), bytes) << size;
  }
  // A short object holding the NM size (48, two bytes) is judged by it as
  // well; one cut before its end holds no NM size and is not.
  auto bytes = case_image<vfr_start_cycle_case>();
  put(bytes, 48, 13, 2);
  const auto held = cut(bytes, 50);
  const auto s = decode_ok<blfx::flexray_vfr_start_cycle>(held);
  EXPECT_EQ(s.nm_size, std::optional<std::uint16_t>{13});
  EXPECT_EQ(s.anomalies, object_flags::fixed_part_short | object_flags::exceeds_documented_max);
  EXPECT_EQ(encode(s), held);
  const auto t = decode_ok<blfx::flexray_vfr_start_cycle>(cut(bytes, 49));
  EXPECT_FALSE(t.nm_size.has_value());
  EXPECT_EQ(t.anomalies, object_flags::fixed_part_short);
}

// ---------------------------------------------------------------------------
// The obsolete types 29, 30 and 45 (FlexRay §3.4) have no layout in the
// document: no typed struct accepts them, visit() hands each to the visitor
// as the object_view itself, without typed_decode_failed, and the writer
// writes it back byte for byte.

namespace {

template <class... Ts>
bool any_struct_accepts(blfx::detail::type_list<Ts...>, std::uint32_t n) {
  return (blfx::detail::accepts_type<Ts>(n) || ...);
}

}  // namespace

TEST(FlexrayOpaque, Types29_30_45StayOpaque) {
  struct obsolete {
    std::uint32_t number;
    std::uint32_t size;
  };
  for (const obsolete o : {obsolete{29, 56}, obsolete{30, 56}, obsolete{45, 80}}) {
    EXPECT_FALSE(any_struct_accepts(blfx::detail::typed_structs{}, o.number)) << o.number;
    const auto bytes = blfx::test::make_object(o.number, o.size, o.number);
    const auto view = view_of(bytes);
    const bool opaque = blfx::visit(view, [](const auto& x) -> bool {
      if constexpr (std::is_same_v<std::decay_t<decltype(x)>, blfx::object_view>) {
        return !blfx::has(x.anomalies(), object_flags::typed_decode_failed) &&
               !blfx::has(x.anomalies(), object_flags::typed_unavailable);
      } else {
        return false;
      }
    });
    EXPECT_TRUE(opaque) << o.number;

    auto sw = blfx::test::make_sink_writer();
    ASSERT_TRUE(sw->write(view).has_value()) << o.number;
    ASSERT_TRUE(sw->close().has_value()) << o.number;
    auto r = blfx::reader::open(blfx::make_memory_source(sw.bytes()));
    ASSERT_TRUE(r.has_value()) << r.error().message;
    auto n = r.value().next();
    ASSERT_TRUE(n.has_value() && n.value().has_value()) << o.number;
    EXPECT_EQ(bytes_of(n.value()->bytes()), bytes) << o.number;
  }
}
