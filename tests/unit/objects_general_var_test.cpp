// The variable-length general objects (types 6 to 9, 65, 72, 92, 93, 96, 97,
// 128; CAN_and_General §3.14, §3.15, §3.17, §3.19, §3.21 to §3.24) through the
// public API, with the shared checks of variable_object_checks.hpp: typed
// encode against byte images written here by hand from the measured 32-bit
// offsets and the fixed part's end (docs/format-notes.md §11, §12.1), decode
// of those images, short objects cut at every member boundary, byte
// identity around the fixed part's end, visit() dispatch and round trips
// through the writer and the reader. Then the per-type rules: the four
// environment variable numbers, the object sizes for 3-, 5- and 7-byte
// parts, the system variable's element widths, the application text's
// channel information bits, the stated maxima, the 2-byte lengths, the
// trigger condition's static size, and in-place encoding.
#include "variable_object_checks.hpp"

#include <blfx/objects/general.hpp>

#include <gtest/gtest.h>

#include <algorithm>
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

using namespace blfx_variable_checks;
using blfx_fixed_checks::pat;
using blfx_fixed_checks::pat_bytes;

std::span<const std::byte> span_of(const std::vector<std::byte>& v) { return {v.data(), v.size()}; }

// ---------------------------------------------------------------------------
// One case per struct: its number, where its fixed part ends, its members'
// offsets and widths (by hand, format-notes §12.1; a length member names its
// part), how many gap and pointer-slot bytes the fixed part holds, the
// struct holding each member's pattern and the parts, and its members,
// length members and parts as tuples.

struct env_var_case {
  using type = blfx::environment_variable;
  static constexpr std::uint32_t number = 8;  // a string variable
  static constexpr std::size_t start = 48;
  static constexpr std::size_t part_count = 2;
  static constexpr std::size_t gap_bytes = 8;  // 40..47, the two pointer slots
  static std::vector<var_member> members() { return {{32, 4, 0}, {36, 4, 1}}; }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<env_var_case>();
    s.kind = blfx::object_type::env_string;
    s.name_length = static_cast<std::uint32_t>(p[0].size());
    s.data_length = static_cast<std::uint32_t>(p[1].size());
    s.name = span_of(p[0]);
    s.data = span_of(p[1]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.name_length, s.data_length);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.name_length, s.data_length);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.name, s.data);
  }
};

struct app_text_case {
  using type = blfx::app_text;
  static constexpr std::uint32_t number = 65;
  static constexpr std::size_t start = 48;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 4;  // 44..47, the pointer slot
  static std::vector<var_member> members() { return {{32, 4}, {36, 4}, {40, 4, 0}}; }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<app_text_case>();
    s.source = pat<std::uint32_t>(1);
    s.reserved = pat<std::uint32_t>(2);
    s.text_length = static_cast<std::uint32_t>(p[0].size());
    s.text = span_of(p[0]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.source, s.reserved, s.text_length);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.text_length);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.text);
  }
};

struct sys_var_case {
  using type = blfx::system_variable;
  static constexpr std::uint32_t number = 72;
  static constexpr std::size_t start = 64;
  static constexpr std::size_t part_count = 2;
  static constexpr std::size_t gap_bytes = 8;  // 56..63, the two pointer slots
  static std::vector<var_member> members() { return {{32, 4}, {36, 4}, {40, 8}, {48, 4, 0}, {52, 4, 1}}; }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<sys_var_case>();
    s.variable_type = pat<std::uint32_t>(1);
    s.representation = pat<std::uint32_t>(2);
    s.reserved = std::array<std::uint32_t, 2>{pat<std::uint32_t>(3, 0), pat<std::uint32_t>(3, 4)};
    s.name_length = static_cast<std::uint32_t>(p[0].size());
    s.data_length = static_cast<std::uint32_t>(p[1].size());
    s.name = span_of(p[0]);
    s.data = span_of(p[1]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.variable_type, s.representation, s.reserved, s.name_length, s.data_length);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.name_length, s.data_length);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.name, s.data);
  }
};

struct event_comment_case {
  using type = blfx::event_comment;
  static constexpr std::uint32_t number = 92;
  static constexpr std::size_t start = 48;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 8;  // 40..43 the pointer slot, 44..47 tail padding
  static std::vector<var_member> members() { return {{32, 4}, {36, 4, 0}}; }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<event_comment_case>();
    s.commented_event_type = pat<std::uint32_t>(1);
    s.text_length = static_cast<std::uint32_t>(p[0].size());
    s.text = span_of(p[0]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.commented_event_type, s.text_length);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.text_length);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.text);
  }
};

struct wlan_frame_case {
  using type = blfx::wlan_frame;
  static constexpr std::uint32_t number = 93;
  static constexpr std::size_t start = 48;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 4;  // 44..47, the pointer slot
  static std::vector<var_member> members() {
    return {{32, 2}, {34, 2}, {36, 1}, {37, 1}, {38, 2}, {40, 2}, {42, 2, 0}};
  }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<wlan_frame_case>();
    s.channel = pat<std::uint16_t>(1);
    s.flags = pat<std::uint16_t>(2);
    s.dir = pat<std::uint8_t>(3);
    s.radio_channel = pat<std::uint8_t>(4);
    s.signal_strength = pat<std::int16_t>(5);
    s.signal_quality = pat<std::uint16_t>(6);
    s.frame_length = static_cast<std::uint16_t>(p[0].size());
    s.frame_data = span_of(p[0]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.flags, s.dir, s.radio_channel, s.signal_strength, s.signal_quality, s.frame_length);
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

struct global_marker_case {
  using type = blfx::global_marker;
  static constexpr std::uint32_t number = 96;
  static constexpr std::size_t start = 72;
  static constexpr std::size_t part_count = 3;
  static constexpr std::size_t gap_bytes = 15;  // 45..47 alignment, 60..71 the three pointer slots
  static std::vector<var_member> members() {
    return {{32, 4}, {36, 4}, {40, 4}, {44, 1}, {48, 4, 0}, {52, 4, 1}, {56, 4, 2}};
  }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<global_marker_case>();
    s.commented_event_type = pat<std::uint32_t>(1);
    s.foreground_color = pat<std::uint32_t>(2);
    s.background_color = pat<std::uint32_t>(3);
    s.is_relocatable = pat<std::uint8_t>(4);
    s.group_name_length = static_cast<std::uint32_t>(p[0].size());
    s.marker_name_length = static_cast<std::uint32_t>(p[1].size());
    s.description_length = static_cast<std::uint32_t>(p[2].size());
    s.group_name = span_of(p[0]);
    s.marker_name = span_of(p[1]);
    s.description = span_of(p[2]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.commented_event_type, s.foreground_color, s.background_color, s.is_relocatable,
                    s.group_name_length, s.marker_name_length, s.description_length);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.group_name_length, s.marker_name_length, s.description_length);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.group_name, s.marker_name, s.description);
  }
};

struct afdx_frame_case {
  using type = blfx::afdx_frame;
  static constexpr std::uint32_t number = 97;
  static constexpr std::size_t start = 72;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 9;  // 55, 58..59, 66..67 alignment, 68..71 the pointer slot
  static std::vector<var_member> members() {
    return {{32, 6}, {38, 2}, {40, 6}, {46, 2}, {48, 2}, {50, 2},
            {52, 2}, {54, 1}, {56, 2}, {60, 4}, {64, 2, 0}};
  }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<afdx_frame_case>();
    s.source_address = pat_bytes<6>(1);
    s.channel = pat<std::uint16_t>(2);
    s.destination_address = pat_bytes<6>(3);
    s.dir = pat<std::uint16_t>(4);
    s.ether_type = pat<std::uint16_t>(5);
    s.tpid = pat<std::uint16_t>(6);
    s.tci = pat<std::uint16_t>(7);
    s.eth_channel = pat<std::uint8_t>(8);
    s.afdx_flags = pat<std::uint16_t>(9);
    s.bag_usec = pat<std::uint32_t>(10);
    s.payload_length = static_cast<std::uint16_t>(p[0].size());
    s.payload = span_of(p[0]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.source_address, s.channel, s.destination_address, s.dir, s.ether_type, s.tpid, s.tci,
                    s.eth_channel, s.afdx_flags, s.bag_usec, s.payload_length);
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

struct trigger_condition_case {
  using type = blfx::trigger_condition;
  static constexpr std::uint32_t number = 128;
  static constexpr std::size_t start = 44;
  static constexpr std::size_t part_count = 2;
  static constexpr std::uint16_t header_version = 3;
  static constexpr std::uint16_t word20 = 12;  // the static part's size
  static std::vector<var_member> members() { return {{32, 4}, {36, 4, 0}, {40, 4, 1}}; }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<trigger_condition_case>();
    s.state = pat<std::uint32_t>(1);
    s.trigger_block_name_length = static_cast<std::uint32_t>(p[0].size());
    s.trigger_condition_length = static_cast<std::uint32_t>(p[1].size());
    s.trigger_block_name = span_of(p[0]);
    s.trigger_condition_text = span_of(p[1]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.state, s.trigger_block_name_length, s.trigger_condition_length);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.trigger_block_name_length, s.trigger_condition_length);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.trigger_block_name, s.trigger_condition_text);
  }
};

}  // namespace

BLFX_VARIABLE_TESTS(EnvVar, env_var_case)
BLFX_VARIABLE_TESTS(AppText, app_text_case)
BLFX_VARIABLE_TESTS(SysVar, sys_var_case)
BLFX_VARIABLE_TESTS(EventComment, event_comment_case)
BLFX_VARIABLE_TESTS(WlanFrame, wlan_frame_case)
BLFX_VARIABLE_TESTS(GlobalMarker, global_marker_case)
BLFX_VARIABLE_TESTS(AfdxFrame, afdx_frame_case)
BLFX_VARIABLE_TESTS(TriggerCondition, trigger_condition_case)

// Type 128's fixed part has no gap byte.
BLFX_VARIABLE_GAP_TEST(EnvVar, env_var_case)
BLFX_VARIABLE_GAP_TEST(AppText, app_text_case)
BLFX_VARIABLE_GAP_TEST(SysVar, sys_var_case)
BLFX_VARIABLE_GAP_TEST(EventComment, event_comment_case)
BLFX_VARIABLE_GAP_TEST(WlanFrame, wlan_frame_case)
BLFX_VARIABLE_GAP_TEST(GlobalMarker, global_marker_case)
BLFX_VARIABLE_GAP_TEST(AfdxFrame, afdx_frame_case)

namespace {

template <class T>
T decode_bytes(const std::vector<std::byte>& b) {
  return blfx_fixed_checks::decode_ok<T>(b);
}

std::uint32_t size_field(const std::vector<std::byte>& b) {
  return static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(b.at(8)) |
                                    (std::to_integer<std::uint32_t>(b.at(9)) << 8) |
                                    (std::to_integer<std::uint32_t>(b.at(10)) << 16) |
                                    (std::to_integer<std::uint32_t>(b.at(11)) << 24));
}

std::uint32_t type_field(const std::vector<std::byte>& b) {
  return static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(b.at(12)) |
                                    (std::to_integer<std::uint32_t>(b.at(13)) << 8));
}

}  // namespace

// ---------------------------------------------------------------------------
// Types 6 to 9 (CAN_and_General §3.14): one struct; the number is the kind.

TEST(EnvVar, KindFromNumber) {
  const auto parts = make_parts({3, 5});
  for (std::uint32_t n : {6u, 7u, 8u, 9u}) {
    const auto bytes = var_image<env_var_case>(parts, {}, n);
    const auto s = decode_bytes<blfx::environment_variable>(bytes);
    EXPECT_EQ(static_cast<std::uint32_t>(s.kind), n);
    EXPECT_EQ(encode(s), bytes) << n;
    const bool typed = blfx::visit(view_of(bytes), [](const auto& x) -> bool {
      return std::is_same_v<std::decay_t<decltype(x)>, blfx::environment_variable>;
    });
    EXPECT_TRUE(typed) << n;
  }
  auto s = env_var_case::value(parts);
  s.kind = blfx::object_type::env_data;
  EXPECT_EQ(type_field(encode(s)), 9u);
  s.kind = blfx::object_type::app_trigger;  // 5: not an environment variable
  auto size = s.encoded_size(blfx::encode_options{});
  ASSERT_FALSE(size.has_value());
  EXPECT_EQ(size.error().code, blfx::errc::invalid_object);
  auto other = blfx::decode<blfx::environment_variable>(view_of(var_image<app_text_case>(make_parts({3}))));
  ASSERT_FALSE(other.has_value());
  EXPECT_EQ(other.error().code, blfx::errc::invalid_argument);
}

// The numbers on either side of 6..9: kind 10 (a log container) is refused
// on encode, and objects numbered 5 and 10 are not environment variables.
TEST(EnvVar, KindTenRefusedOnEncode) {
  const auto parts = make_parts({3, 5});
  auto s = env_var_case::value(parts);
  s.kind = blfx::object_type::log_container;
  auto size = s.encoded_size(blfx::encode_options{});
  ASSERT_FALSE(size.has_value());
  EXPECT_EQ(size.error().code, blfx::errc::invalid_object);
}

TEST(EnvVar, NumbersFiveAndTenRefusedOnDecode) {
  const auto parts = make_parts({3, 5});
  for (std::uint32_t n : {5u, 10u}) {
    auto d = blfx::decode<blfx::environment_variable>(view_of(var_image<env_var_case>(parts, {}, n)));
    ASSERT_FALSE(d.has_value()) << n;
    EXPECT_EQ(d.error().code, blfx::errc::invalid_argument) << n;
  }
}

// The sizes the reference library gave these objects for 3-, 5- and 7-byte
// parts (format-notes §12.1): the fixed part plus the parts, no terminator.
TEST(EnvVar, StringObjectSize56) {
  const auto parts = make_parts({3, 5});
  const auto s = env_var_case::value(parts);
  auto size = s.encoded_size(blfx::encode_options{});
  ASSERT_TRUE(size.has_value());
  EXPECT_EQ(size.value(), 56u);
  const auto bytes = encode(s);
  EXPECT_EQ(size_field(bytes), 56u);
  EXPECT_EQ(type_field(bytes), 8u);
}

TEST(SysVar, ObjectSize72) {
  const auto parts = make_parts({3, 5});
  const auto bytes = encode(sys_var_case::value(parts));
  EXPECT_EQ(bytes.size(), 72u);
  EXPECT_EQ(size_field(bytes), 72u);
}

TEST(GlobalMarker, ObjectSize87) {
  const auto parts = make_parts({3, 5, 7});
  const auto bytes = encode(global_marker_case::value(parts));
  EXPECT_EQ(bytes.size(), 87u);
  EXPECT_EQ(size_field(bytes), 87u);
}

// ---------------------------------------------------------------------------
// Type 72 (CAN_and_General §3.15): element widths.

namespace {

blfx::system_variable sys_var_with(std::uint32_t variable_type, std::uint32_t representation,
                                   const std::vector<std::byte>& data, std::vector<std::byte>& storage) {
  blfx::system_variable s;
  s.variable_type = variable_type;
  s.representation = representation;
  s.reserved = std::array<std::uint32_t, 2>{0, 0};
  s.name = std::span<const std::byte>{};
  s.data = span_of(data);
  storage = encode(s);
  return decode_bytes<blfx::system_variable>(storage);
}

std::vector<std::byte> le_bytes(std::uint64_t v, std::size_t width) {
  std::vector<std::byte> b(width);
  for (std::size_t i = 0; i < width; ++i) {
    b[i] = static_cast<std::byte>((v >> (8 * i)) & 0xFF);
  }
  return b;
}

}  // namespace

TEST(SysVar, ElementWidths) {
  using sv = blfx::system_variable;
  EXPECT_EQ(sv::element_width(1), 8u);  // double
  EXPECT_EQ(sv::element_width(2), 4u);  // LONG
  EXPECT_EQ(sv::element_width(3), 1u);  // string
  EXPECT_EQ(sv::element_width(4), 8u);  // array of double
  EXPECT_EQ(sv::element_width(5), 4u);  // array of LONG
  EXPECT_EQ(sv::element_width(6), 8u);  // LONGLONG
  EXPECT_EQ(sv::element_width(7), 1u);  // array of bytes
  EXPECT_EQ(sv::element_width(0), 0u);
  EXPECT_EQ(sv::element_width(8), 0u);

  std::vector<std::byte> storage;
  // A double of 8 bytes.
  const auto d = sys_var_with(1, 0, le_bytes(std::bit_cast<std::uint64_t>(4.2), 8), storage);
  EXPECT_EQ(d.anomalies, blfx::object_flags::none);
  EXPECT_EQ(d.element_count(), std::optional<std::uint64_t>{1});
  EXPECT_EQ(d.double_element(0), std::optional<double>{4.2});
  EXPECT_FALSE(d.double_element(1).has_value());
  EXPECT_FALSE(d.signed_element(0).has_value());
  // A LONG of 4 bytes: -2 signed, 0xFFFFFFFE unsigned.
  const auto l = sys_var_with(2, 0, le_bytes(0xFFFFFFFEu, 4), storage);
  EXPECT_EQ(l.anomalies, blfx::object_flags::none);
  EXPECT_EQ(l.element_count(), std::optional<std::uint64_t>{1});
  EXPECT_EQ(l.signed_element(0), std::optional<std::int64_t>{-2});
  EXPECT_EQ(l.unsigned_element(0), std::optional<std::uint64_t>{0xFFFFFFFEu});
  EXPECT_FALSE(l.double_element(0).has_value());
  // A LONGLONG of 8 bytes.
  const auto ll = sys_var_with(6, 1, le_bytes(0x8877665544332211u, 8), storage);
  EXPECT_EQ(ll.anomalies, blfx::object_flags::none);
  EXPECT_EQ(ll.unsigned_element(0), std::optional<std::uint64_t>{0x8877665544332211u});
  EXPECT_EQ(ll.signed_element(0), std::optional<std::int64_t>{static_cast<std::int64_t>(0x8877665544332211u)});
  // An array of three LONGs, 12 bytes.
  std::vector<std::byte> three = le_bytes(1, 4);
  for (std::uint64_t v : {2u, 0x80000000u}) {
    const auto b = le_bytes(v, 4);
    three.insert(three.end(), b.begin(), b.end());
  }
  const auto arr = sys_var_with(5, 0, three, storage);
  EXPECT_EQ(arr.element_count(), std::optional<std::uint64_t>{3});
  EXPECT_EQ(arr.signed_element(2), std::optional<std::int64_t>{-2147483648LL});
  EXPECT_FALSE(arr.signed_element(3).has_value());
  // A LONG with 7 bytes: malformed, the 7 bytes still delivered.
  std::vector<std::byte> seven(7);
  for (std::size_t i = 0; i < 7; ++i) {
    seven[i] = static_cast<std::byte>(0x31 + i);
  }
  const auto bad = sys_var_with(2, 0, seven, storage);
  EXPECT_TRUE(blfx::has(bad.anomalies, blfx::object_flags::malformed));
  ASSERT_TRUE(bad.data.has_value());
  EXPECT_EQ(bytes_of(*bad.data), seven);
  EXPECT_FALSE(bad.element_count().has_value());
  EXPECT_FALSE(bad.signed_element(0).has_value());
  // A double of 7 bytes, and a string and a byte array of 7: only the double
  // is malformed. A type the document does not define is not judged.
  EXPECT_TRUE(blfx::has(sys_var_with(1, 0, seven, storage).anomalies, blfx::object_flags::malformed));
  EXPECT_EQ(sys_var_with(3, 0, seven, storage).anomalies, blfx::object_flags::none);
  EXPECT_EQ(sys_var_with(7, 0, seven, storage).anomalies, blfx::object_flags::none);
  EXPECT_EQ(sys_var_with(9, 0, seven, storage).anomalies, blfx::object_flags::none);
}

// ---------------------------------------------------------------------------
// Type 65 (CAN_and_General §3.21): the channel information of a
// db_channel_info text. Bits 0..7 version, 8..15 channel, 16..23 bus type,
// bit 24 CAN FD (format-notes §12.1).

TEST(AppText, DbChannelInfoBits) {
  blfx::app_text t;
  t.source = blfx::app_text::source_db_channel_info;
  t.reserved = 0x01AB0C07u;
  EXPECT_EQ(t.db_channel_version(), std::optional<std::uint8_t>{0x07});
  EXPECT_EQ(t.db_channel_number(), std::optional<std::uint8_t>{0x0C});
  EXPECT_EQ(t.db_bus_type(), std::optional<std::uint8_t>{0xAB});
  EXPECT_EQ(t.db_channel_is_can_fd(), std::optional<bool>{true});
  // The bus type does not take bit 15 (the channel's top bit).
  t.reserved = 0x00058000u;
  EXPECT_EQ(t.db_channel_number(), std::optional<std::uint8_t>{0x80});
  EXPECT_EQ(t.db_bus_type(), std::optional<std::uint8_t>{0x05});
  EXPECT_EQ(t.db_channel_is_can_fd(), std::optional<bool>{false});
  // Decoded from a file: the raw value is kept as well.
  std::vector<std::byte> text{std::byte{0x61}, std::byte{0x3B}};
  t.reserved = 0x010B0201u;
  t.text = span_of(text);
  const auto bytes = encode(t);
  const auto d = decode_bytes<blfx::app_text>(bytes);
  EXPECT_EQ(d.reserved, std::optional<std::uint32_t>{0x010B0201u});
  EXPECT_EQ(d.db_bus_type(), std::optional<std::uint8_t>{0x0B});
  EXPECT_EQ(d.db_channel_number(), std::optional<std::uint8_t>{0x02});
  // Another source, or no reserved member: no channel information.
  t.source = blfx::app_text::source_measurement_comment;
  EXPECT_FALSE(t.db_bus_type().has_value());
  EXPECT_FALSE(t.db_channel_is_can_fd().has_value());
  t.source = blfx::app_text::source_db_channel_info;
  t.reserved.reset();
  EXPECT_FALSE(t.db_channel_version().has_value());
}

// ---------------------------------------------------------------------------
// Stated maxima (CAN_and_General §3.17: 2342 WLAN frame bytes; §3.24: 1500
// AFDX, 1582 raw Ethernet payload bytes): flagged on read, accepted on
// write.

TEST(WlanFrame, AboveMaxFlaggedAccepted) {
  for (std::size_t n : {std::size_t{2342}, std::size_t{2343}}) {
    std::vector<std::byte> frame(n, std::byte{0x5A});
    blfx::wlan_frame w;
    w.frame_data = span_of(frame);
    const auto bytes = encode(w);  // accepted on write
    EXPECT_EQ(bytes.size(), 48 + n);
    const auto d = decode_bytes<blfx::wlan_frame>(bytes);
    EXPECT_EQ(d.frame_length, std::optional<std::uint16_t>{static_cast<std::uint16_t>(n)});
    EXPECT_EQ(blfx::has(d.anomalies, blfx::object_flags::exceeds_documented_max), n > 2342) << n;
    ASSERT_TRUE(d.frame_data.has_value());
    EXPECT_EQ(d.frame_data->size(), n);
  }
}

TEST(AfdxFrame, AboveMaxFlaggedAccepted) {
  for (std::size_t n : {std::size_t{1500}, std::size_t{1582}, std::size_t{1583}}) {
    std::vector<std::byte> payload(n, std::byte{0x5A});
    blfx::afdx_frame a;
    a.payload = span_of(payload);
    const auto d = decode_bytes<blfx::afdx_frame>(encode(a));
    EXPECT_EQ(blfx::has(d.anomalies, blfx::object_flags::exceeds_documented_max), n > 1582) << n;
  }
}

// A 2-byte length member holds at most 65535: a longer part is refused on
// encode (the struct's spans decide the length members).
TEST(WlanFrame, PartAboveLengthWidthRefused) {
  std::vector<std::byte> big(65536);
  blfx::wlan_frame w;
  w.frame_data = span_of(big);
  auto size = w.encoded_size(blfx::encode_options{});
  ASSERT_FALSE(size.has_value());
  EXPECT_EQ(size.error().code, blfx::errc::invalid_object);
  w.frame_data = std::span<const std::byte>{big.data(), 65535};
  EXPECT_EQ(w.encoded_size(blfx::encode_options{}).value(), 48u + 65535u);
}

TEST(AfdxFrame, PartAboveLengthWidthRefused) {
  std::vector<std::byte> big(65536);
  blfx::afdx_frame a;
  a.payload = span_of(big);
  std::vector<std::byte> out(80000);
  auto e = a.encode_to(out, blfx::encode_options{});
  ASSERT_FALSE(e.has_value());
  EXPECT_EQ(e.error().code, blfx::errc::invalid_object);
}

// A struct flagged fixed_part_short is written short (format-notes §11): an
// event comment with its two members (to 40), text_length 100 and 20
// trailing bytes would be a 60-byte object, past the 48-byte fixed part,
// whose text runs past its end; it is refused and nothing is written.
TEST(EventComment, ShortStructWithTextLengthRefused) {
  const std::vector<std::byte> twenty(20, std::byte{0x41});
  blfx::event_comment c;
  c.commented_event_type = 1;
  c.text_length = 100;
  c.anomalies = blfx::object_flags::fixed_part_short;
  c.trailing = span_of(twenty);
  auto size = c.encoded_size(blfx::encode_options{});
  ASSERT_FALSE(size.has_value());
  EXPECT_EQ(size.error().code, blfx::errc::invalid_object);
  std::vector<std::byte> out(80, std::byte{0xEE});
  const auto before = out;
  auto e = c.encode_to(out, blfx::encode_options{});
  ASSERT_FALSE(e.has_value());
  EXPECT_EQ(e.error().code, blfx::errc::invalid_object);
  EXPECT_EQ(out, before);
}

// ---------------------------------------------------------------------------
// Type 128 (CAN_and_General §3.19): a version-3 header whose +20 is the
// static part's size, 12, which the encoder writes whatever the struct holds.

TEST(TriggerCondition, StaticSizeWritten12) {
  const auto parts = make_parts({3, 5});
  auto s = trigger_condition_case::value(parts);
  s.header.client_index_or_static_size = 7;
  const auto bytes = encode(s);
  EXPECT_EQ(bytes, var_image<trigger_condition_case>(parts));
  EXPECT_EQ(std::to_integer<int>(bytes[6]), 3);   // header version 3
  EXPECT_EQ(std::to_integer<int>(bytes[20]), 12);
  EXPECT_EQ(std::to_integer<int>(bytes[21]), 0);
  // Decoded as found.
  auto odd = bytes;
  odd[20] = std::byte{7};
  EXPECT_EQ(decode_bytes<blfx::trigger_condition>(odd).header.client_index_or_static_size, 7u);
}

// A decode then encode of an object whose +20 says 7 (zero gaps, two parts,
// trailing bytes) gives it back with +20 = 12 and every other byte as it was:
// the one exception to byte identity of a canonical object.
TEST(TriggerCondition, DecodedStaticSizeReEncodedAs12) {
  const std::vector<std::byte> tail{std::byte{0x61}, std::byte{0x62}};
  const auto want = var_image<trigger_condition_case>(make_parts({3, 5}), tail);
  auto in = want;
  put(in, 20, 7, 2);
  const auto s = decode_bytes<blfx::trigger_condition>(in);
  EXPECT_EQ(s.header.client_index_or_static_size, 7u);
  EXPECT_EQ(s.anomalies, blfx::object_flags::none);
  EXPECT_EQ(s.trailing.size(), 2u);
  EXPECT_EQ(encode(s), want);
}

// ---------------------------------------------------------------------------
// In-place encoding: the trailing bytes may lie in the output (they are moved
// first); a part lying there is refused before anything is written.

TEST(GlobalMarker, InPlaceShortObject) {
  // A 50-byte object: members to 45, bytes 45..49 trailing. Re-encoded into
  // its own buffer shifted by +1 and -1.
  const auto full = default_image<global_marker_case>();
  const auto in = cut(full, 50);
  for (int shift : {1, -1}) {
    std::vector<std::byte> buf(60, std::byte{0});
    const std::size_t from = 4;
    std::copy(in.begin(), in.end(), buf.begin() + static_cast<std::ptrdiff_t>(from));
    const auto s = blfx_fixed_checks::decode_span<blfx::global_marker>(
        std::span<const std::byte>{buf.data() + from, in.size()});
    const std::size_t to = static_cast<std::size_t>(static_cast<int>(from) + shift);
    ASSERT_TRUE(s.encode_to(std::span<std::byte>{buf.data() + to, in.size()}, blfx::encode_options{}).has_value());
    EXPECT_EQ(std::vector<std::byte>(buf.begin() + static_cast<std::ptrdiff_t>(to),
                                     buf.begin() + static_cast<std::ptrdiff_t>(to + in.size())),
              in)
        << shift;
  }
}

// The full form: a decoded marker with 4 trailing bytes, its three parts
// replaced by longer ones from elsewhere, re-encoded into its own buffer.
// The parts are written where the old trailing bytes lay, so those must be
// moved before the parts are copied.
TEST(GlobalMarker, InPlaceTrailingUnderLongerParts) {
  const std::vector<std::byte> tail{std::byte{0x71}, std::byte{0x72}, std::byte{0x73}, std::byte{0x74}};
  const auto in = var_image<global_marker_case>(make_parts({3, 5, 7}), tail);
  const auto longer = make_parts({9, 10, 11});
  const auto want = var_image<global_marker_case>(longer, tail);
  std::vector<std::byte> buf(want.size(), std::byte{0});
  std::copy(in.begin(), in.end(), buf.begin());
  auto s = blfx_fixed_checks::decode_span<blfx::global_marker>(std::span<const std::byte>{buf.data(), in.size()});
  ASSERT_EQ(s.trailing.size(), 4u);
  s.group_name = span_of(longer[0]);
  s.marker_name = span_of(longer[1]);
  s.description = span_of(longer[2]);
  ASSERT_TRUE(s.encode_to(buf, blfx::encode_options{}).has_value());
  EXPECT_EQ(buf, want);
}

TEST(GlobalMarker, InPlaceWithPartsRefused) {
  auto bytes = default_image<global_marker_case>();
  const auto before = bytes;
  const auto s = decode_bytes<blfx::global_marker>(bytes);
  auto e = s.encode_to(bytes, blfx::encode_options{});
  ASSERT_FALSE(e.has_value());
  EXPECT_EQ(e.error().code, blfx::errc::invalid_argument);
  EXPECT_EQ(bytes, before);  // nothing written
}

namespace {

// A marker whose parts are the default 3-, 5- and 7-byte parts held in
// `storage`, except part `inside`, which is a copy of its bytes placed in the
// output buffer `out` (at +80, inside the 87 bytes the object takes). The
// encode is refused (invalid_argument) and `out` is left as it was.
void check_one_part_inside(std::size_t inside) {
  const auto storage = make_parts({3, 5, 7});
  auto s = global_marker_case::value(storage);
  std::vector<std::byte> out(100);
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = static_cast<std::byte>(0x40 | (i & 0x3F));
  }
  const std::size_t at = 80;
  std::copy(storage[inside].begin(), storage[inside].end(), out.begin() + static_cast<std::ptrdiff_t>(at));
  const std::span<const std::byte> in_out{out.data() + at, storage[inside].size()};
  (inside == 1 ? s.marker_name : s.description) = in_out;
  const auto before = out;
  auto e = s.encode_to(out, blfx::encode_options{});
  ASSERT_FALSE(e.has_value()) << "part " << inside;
  EXPECT_EQ(e.error().code, blfx::errc::invalid_argument) << "part " << inside;
  EXPECT_EQ(out, before) << "part " << inside;  // nothing written
}

// One buffer laid out as [3 bytes][out: the 87-byte object][7 bytes], the
// first part in the bytes just before `out` or the third in those just after
// it (a span sharing an end address with `out` but no byte): accepted, the
// object is the hand image and the bytes around `out` are untouched.
void check_part_adjacent(bool before_out) {
  const auto parts = make_parts({3, 5, 7});
  const auto want = var_image<global_marker_case>(parts);
  ASSERT_EQ(want.size(), 87u);
  std::vector<std::byte> buf(3 + want.size() + 7, std::byte{0x5A});
  std::copy(parts[0].begin(), parts[0].end(), buf.begin());
  std::copy(parts[2].begin(), parts[2].end(), buf.begin() + 3 + static_cast<std::ptrdiff_t>(want.size()));
  const auto around = buf;
  auto s = global_marker_case::value(parts);
  if (before_out) {
    s.group_name = std::span<const std::byte>{buf.data(), 3};
  } else {
    s.description = std::span<const std::byte>{buf.data() + 3 + want.size(), 7};
  }
  const std::span<std::byte> out{buf.data() + 3, want.size()};
  auto e = s.encode_to(out, blfx::encode_options{});
  ASSERT_TRUE(e.has_value()) << e.error().message;
  EXPECT_EQ(std::vector<std::byte>(out.begin(), out.end()), want);
  EXPECT_TRUE(std::equal(buf.begin(), buf.begin() + 3, around.begin()));
  EXPECT_TRUE(std::equal(buf.end() - 7, buf.end(), around.end() - 7));
}

}  // namespace

// Each part is checked, not only the first: the second alone, then the third
// alone, lying in the output buffer is refused.
TEST(GlobalMarker, InPlaceSecondPartAloneRefused) { check_one_part_inside(1); }
TEST(GlobalMarker, InPlaceThirdPartAloneRefused) { check_one_part_inside(2); }

// A part next to the output buffer, sharing no byte with it, is not in it.
TEST(GlobalMarker, PartEndingWhereOutputStartsAccepted) { check_part_adjacent(true); }
TEST(GlobalMarker, PartStartingWhereOutputEndsAccepted) { check_part_adjacent(false); }
