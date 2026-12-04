// The versioned LIN objects (types 17, 57, 58, 60, 61; LIN §3.3 to §3.6,
// §3.14) and those built on the larger event structures (59, 88, 105; LIN
// §3.7, §3.18, §3.20) through the public API, with the shared checks of
// fixed_object_checks.hpp: typed encode against byte images written here by
// hand from the measured offsets (docs/format-notes.md §11, §12.4), decode of
// those images, short objects cut at every member boundary, byte identity of
// a decode then encode at every object size, visit() dispatch and round trips
// through the writer and the reader. Then the version rules: each older
// version's size decodes with that version's members (and the members its
// tail padding holds), type 17's members follow its object version, a struct
// built in code carries the newest object version, and the stated maxima of
// the frame length and the response byte count.
#include "fixed_object_checks.hpp"

#include <blfx/objects/lin.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <tuple>
#include <vector>

namespace {

using namespace blfx_fixed_checks;

template <std::size_t N>
std::array<std::byte, N> pat_bytes_from(unsigned k, std::size_t first) {
  std::array<std::byte, N> a{};
  for (std::size_t i = 0; i < N; ++i) {
    a[i] = pattern_byte(k, first + i);
  }
  return a;
}

// The event structures (LIN §3.1.4 to §3.1.7) as member k's pattern, by
// their measured offsets relative to the structure (format-notes §12.4): bus
// event start of frame +0 (8), baud rate +8 (4), channel +12 (2), reserved
// +14 (2); synch field event break length +16 (8), delimiter length +24 (8);
// message descriptor supplier ID +32 (2), message ID +34 (2), NAD +36, ID
// +37, frame length +38, checksum model +39; databyte timestamps +40, nine of
// 8 bytes.
blfx::lin_synch_field_event synch_field_pattern(unsigned k) {
  blfx::lin_synch_field_event e;
  e.lin_bus_event.sof = pat<std::uint64_t>(k, 0);
  e.lin_bus_event.event_baudrate = pat<std::uint32_t>(k, 8);
  e.lin_bus_event.channel = pat<std::uint16_t>(k, 12);
  e.lin_bus_event.reserved = pat_bytes_from<2>(k, 14);
  e.synch_break_length = pat<std::uint64_t>(k, 16);
  e.synch_del_length = pat<std::uint64_t>(k, 24);
  return e;
}

blfx::lin_message_descriptor descriptor_pattern(unsigned k) {
  blfx::lin_message_descriptor d;
  d.lin_synch_field_event = synch_field_pattern(k);
  d.supplier_id = pat<std::uint16_t>(k, 32);
  d.message_id = pat<std::uint16_t>(k, 34);
  d.nad = pat<std::uint8_t>(k, 36);
  d.id = pat<std::uint8_t>(k, 37);
  d.dlc = pat<std::uint8_t>(k, 38);
  d.checksum_model = pat<std::uint8_t>(k, 39);
  return d;
}

blfx::lin_databyte_timestamp_event timestamp_event_pattern(unsigned k) {
  blfx::lin_databyte_timestamp_event e;
  e.lin_msg_descr_event = descriptor_pattern(k);
  for (std::size_t j = 0; j < 9; ++j) {
    e.databyte_timestamps[j] = pat<std::uint64_t>(k, 40 + 8 * j);
  }
  return e;
}

// The image's header carries object version hdr_version (0x0304, above
// every version the document names), so type 17's shared checks see all its
// members; its own rule is tested below.

// ---------------------------------------------------------------------------
// One case per type: its number, structure size (the newest version's),
// member offsets and widths (by hand, format-notes §12.4), the struct holding
// each member's pattern, and the struct's members as a tuple in order.

struct scheduler_mode_change_case {
  using type = blfx::lin_scheduler_mode_change;
  static constexpr std::uint32_t number = 17;
  static constexpr std::size_t size = 40;  // 39 tail padding
  static std::vector<member_spec> members() { return {{32, 2}, {34, 1}, {35, 1}, {36, 1}, {37, 1}, {38, 1}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.old_mode = pat<std::uint8_t>(2);
    s.new_mode = pat<std::uint8_t>(3);
    s.old_slot = pat<std::uint8_t>(4);
    s.new_slot = pat<std::uint8_t>(5);
    s.first_event_after_wake_up = pat<std::uint8_t>(6);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.old_mode, s.new_mode, s.old_slot, s.new_slot, s.first_event_after_wake_up);
  }
};

// The descriptor's frame length pattern, byte 38 of member 1 (0x36), is above
// 8 (format-notes §12.4).
struct message2_case {
  using type = blfx::lin_message2;
  static constexpr std::uint32_t number = 57;
  static constexpr std::size_t size = 184;  // no gap
  static constexpr object_flags hand_image_anomalies = object_flags::exceeds_documented_max;
  static std::vector<member_spec> members() {
    return {{32, 112}, {144, 8}, {152, 2}, {154, 1}, {155, 1}, {156, 1}, {157, 1}, {158, 1},
            {159, 1},  {160, 1}, {161, 3}, {164, 4}, {168, 8}, {176, 4}, {180, 4}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.lin_timestamp_event = timestamp_event_pattern(1);
    s.data = pat_bytes<8>(2);
    s.crc = pat<std::uint16_t>(3);
    s.dir = pat<std::uint8_t>(4);
    s.simulated = pat<std::uint8_t>(5);
    s.is_etf = pat<std::uint8_t>(6);
    s.etf_assoc_index = pat<std::uint8_t>(7);
    s.etf_assoc_etf_id = pat<std::uint8_t>(8);
    s.fsm_id = pat<std::uint8_t>(9);
    s.fsm_state = pat<std::uint8_t>(10);
    s.reserved = pat_bytes<3>(11);
    s.resp_baudrate = pat<std::uint32_t>(12);
    s.exact_header_baudrate = pat<double>(13);
    s.early_stopbit_offset = pat<std::uint32_t>(14);
    s.early_stopbit_offset_response = pat<std::uint32_t>(15);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.lin_timestamp_event, s.data, s.crc, s.dir, s.simulated, s.is_etf, s.etf_assoc_index,
                    s.etf_assoc_etf_id, s.fsm_id, s.fsm_state, s.reserved, s.resp_baudrate, s.exact_header_baudrate,
                    s.early_stopbit_offset, s.early_stopbit_offset_response);
  }
};

struct send_error2_case {
  using type = blfx::lin_send_error2;
  static constexpr std::uint32_t number = 58;
  static constexpr std::size_t size = 104;  // 100..103 tail padding
  static std::vector<member_spec> members() {
    return {{32, 40}, {72, 8}, {80, 1}, {81, 1}, {82, 1}, {83, 1}, {84, 4}, {88, 8}, {96, 4}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.lin_msg_descr_event = descriptor_pattern(1);
    s.eoh = pat<std::uint64_t>(2);
    s.is_etf = pat<std::uint8_t>(3);
    s.fsm_id = pat<std::uint8_t>(4);
    s.fsm_state = pat<std::uint8_t>(5);
    s.reserved = pat<std::uint8_t>(6);
    s.reserved2 = pat_bytes<4>(7);
    s.exact_header_baudrate = pat<double>(8);
    s.early_stopbit_offset = pat<std::uint32_t>(9);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.lin_msg_descr_event, s.eoh, s.is_etf, s.fsm_id, s.fsm_state, s.reserved, s.reserved2,
                    s.exact_header_baudrate, s.early_stopbit_offset);
  }
};

struct sync_error2_case {
  using type = blfx::lin_sync_error2;
  static constexpr std::uint32_t number = 59;
  static constexpr std::size_t size = 72;  // no gap
  static std::vector<member_spec> members() { return {{32, 32}, {64, 8}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.lin_synch_field_event = synch_field_pattern(1);
    s.time_diff = pat_array<std::uint16_t, 4>(2);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.lin_synch_field_event, s.time_diff);
  }
};

struct crc_error2_case {
  using type = blfx::lin_crc_error2;
  static constexpr std::uint32_t number = 60;
  static constexpr std::size_t size = 184;  // no gap
  static constexpr object_flags hand_image_anomalies = object_flags::exceeds_documented_max;
  static std::vector<member_spec> members() {
    return {{32, 112}, {144, 8}, {152, 2}, {154, 1}, {155, 1}, {156, 1}, {157, 1},
            {158, 2},  {160, 4}, {164, 4}, {168, 8}, {176, 4}, {180, 4}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.lin_timestamp_event = timestamp_event_pattern(1);
    s.data = pat_bytes<8>(2);
    s.crc = pat<std::uint16_t>(3);
    s.dir = pat<std::uint8_t>(4);
    s.fsm_id = pat<std::uint8_t>(5);
    s.fsm_state = pat<std::uint8_t>(6);
    s.simulated = pat<std::uint8_t>(7);
    s.reserved = pat_bytes<2>(8);
    s.resp_baudrate = pat<std::uint32_t>(9);
    s.reserved2 = pat_bytes<4>(10);
    s.exact_header_baudrate = pat<double>(11);
    s.early_stopbit_offset = pat<std::uint32_t>(12);
    s.early_stopbit_offset_response = pat<std::uint32_t>(13);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.lin_timestamp_event, s.data, s.crc, s.dir, s.fsm_id, s.fsm_state, s.simulated, s.reserved,
                    s.resp_baudrate, s.reserved2, s.exact_header_baudrate, s.early_stopbit_offset,
                    s.early_stopbit_offset_response);
  }
};

struct receive_error2_case {
  using type = blfx::lin_receive_error2;
  static constexpr std::uint32_t number = 61;
  static constexpr std::size_t size = 184;  // no gap
  static constexpr object_flags hand_image_anomalies = object_flags::exceeds_documented_max;
  static std::vector<member_spec> members() {
    return {{32, 112}, {144, 8}, {152, 1}, {153, 1}, {154, 1}, {155, 1}, {156, 1}, {157, 1},
            {158, 1},  {159, 1}, {160, 4}, {164, 4}, {168, 8}, {176, 4}, {180, 4}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.lin_timestamp_event = timestamp_event_pattern(1);
    s.data = pat_bytes<8>(2);
    s.fsm_id = pat<std::uint8_t>(3);
    s.fsm_state = pat<std::uint8_t>(4);
    s.state_reason = pat<std::uint8_t>(5);
    s.offending_byte = pat<std::uint8_t>(6);
    s.short_error = pat<std::uint8_t>(7);
    s.timeout_during_dlc_detection = pat<std::uint8_t>(8);
    s.is_etf = pat<std::uint8_t>(9);
    s.has_databytes = pat<std::uint8_t>(10);
    s.resp_baudrate = pat<std::uint32_t>(11);
    s.reserved = pat_bytes<4>(12);
    s.exact_header_baudrate = pat<double>(13);
    s.early_stopbit_offset = pat<std::uint32_t>(14);
    s.early_stopbit_offset_response = pat<std::uint32_t>(15);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.lin_timestamp_event, s.data, s.fsm_id, s.fsm_state, s.state_reason, s.offending_byte,
                    s.short_error, s.timeout_during_dlc_detection, s.is_etf, s.has_databytes, s.resp_baudrate,
                    s.reserved, s.exact_header_baudrate, s.early_stopbit_offset, s.early_stopbit_offset_response);
  }
};

// Types 88 and 105: the response byte count's pattern (0x23222120) is above
// 9 (format-notes §12.4).
struct short_or_slow_response_case {
  using type = blfx::lin_short_or_slow_response;
  static constexpr std::uint32_t number = 88;
  static constexpr std::size_t size = 160;  // no gap
  static constexpr object_flags hand_image_anomalies = object_flags::exceeds_documented_max;
  static std::vector<member_spec> members() { return {{32, 112}, {144, 4}, {148, 9}, {157, 1}, {158, 1}, {159, 1}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.lin_timestamp_event = timestamp_event_pattern(1);
    s.number_or_resp_bytes = pat<std::uint32_t>(2);
    s.resp_bytes = pat_bytes<9>(3);
    s.slow_response = pat<std::uint8_t>(4);
    s.interrupted_by_break = pat<std::uint8_t>(5);
    s.reserved = pat_bytes<1>(6);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.lin_timestamp_event, s.number_or_resp_bytes, s.resp_bytes, s.slow_response,
                    s.interrupted_by_break, s.reserved);
  }
};

struct short_or_slow_response2_case {
  using type = blfx::lin_short_or_slow_response2;
  static constexpr std::uint32_t number = 105;
  static constexpr std::size_t size = 176;  // 172..175 tail padding
  static constexpr object_flags hand_image_anomalies = object_flags::exceeds_documented_max;
  static std::vector<member_spec> members() {
    return {{32, 112}, {144, 4}, {148, 9}, {157, 1}, {158, 1}, {159, 1}, {160, 8}, {168, 4}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.lin_timestamp_event = timestamp_event_pattern(1);
    s.number_or_resp_bytes = pat<std::uint32_t>(2);
    s.resp_bytes = pat_bytes<9>(3);
    s.slow_response = pat<std::uint8_t>(4);
    s.interrupted_by_break = pat<std::uint8_t>(5);
    s.reserved = pat_bytes<1>(6);
    s.exact_header_baudrate = pat<double>(7);
    s.early_stopbit_offset = pat<std::uint32_t>(8);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.lin_timestamp_event, s.number_or_resp_bytes, s.resp_bytes, s.slow_response,
                    s.interrupted_by_break, s.reserved, s.exact_header_baudrate, s.early_stopbit_offset);
  }
};

}  // namespace

BLFX_FIXED_TESTS(LinSchedulerModeChange, scheduler_mode_change_case)
BLFX_FIXED_TESTS(LinMessage2, message2_case)
BLFX_FIXED_TESTS(LinSendError2, send_error2_case)
BLFX_FIXED_TESTS(LinSyncError2, sync_error2_case)
BLFX_FIXED_TESTS(LinCrcError2, crc_error2_case)
BLFX_FIXED_TESTS(LinReceiveError2, receive_error2_case)
BLFX_FIXED_TESTS(LinShortOrSlowResponse, short_or_slow_response_case)
BLFX_FIXED_TESTS(LinShortOrSlowResponse2, short_or_slow_response2_case)

// ---------------------------------------------------------------------------
// Versions.

namespace {

// The image of case C cut to `n` bytes, its header's object version `v`.
template <class C>
std::vector<std::byte> version_image(std::size_t n, std::uint16_t v) {
  auto bytes = cut(case_image<C>(), n);
  put(bytes, 22, v, 2);
  return bytes;
}

// The first `present` of `total` members present, the rest absent.
std::vector<bool> first(std::size_t present, std::size_t total) {
  std::vector<bool> p(total, false);
  for (std::size_t i = 0; i < present; ++i) {
    p[i] = true;
  }
  return p;
}

// An object of case C, `n` bytes, object version `v`: the members `want`
// present with their pattern values, the bytes after the last present one
// trailing, fixed_part_short when shorter than the newest structure, and the
// same bytes back from an encode.
template <class C>
void expect_version(std::size_t n, std::uint16_t v, const std::vector<bool>& want) {
  const auto bytes = version_image<C>(n, v);
  const auto s = decode_ok<typename C::type>(bytes);
  EXPECT_EQ(presence(C::tie(s)), want) << C::number << " at " << n << " version " << v;
  std::size_t last_end = 32;
  const auto ms = C::members();
  for (std::size_t k = 0; k < ms.size(); ++k) {
    if (want[k]) {
      last_end = ms[k].offset + ms[k].width;
    }
  }
  EXPECT_EQ(bytes_of(s.trailing), std::vector<std::byte>(bytes.begin() + static_cast<std::ptrdiff_t>(last_end),
                                                         bytes.end()))
      << C::number << " at " << n << " version " << v;
  EXPECT_EQ(blfx::has(s.anomalies, object_flags::fixed_part_short), n < C::size) << C::number << " at " << n;
  // Every present member holds its pattern value.
  auto values = C::value();
  std::size_t k = 0;
  std::apply([&](auto&... e) { ((want[k++] ? void() : e.reset()), ...); }, C::tie(values));
  EXPECT_TRUE(C::tie(s) == C::tie(values)) << C::number << " at " << n << " version " << v;
  EXPECT_EQ(encode(s), bytes) << C::number << " at " << n << " version " << v;
}

}  // namespace

// Each version of each versioned object, at the size natural alignment gives
// its member table (LIN §3.3.1 to §3.6.2, §3.14.1 to §3.14.3; format-notes
// §12.4), decodes with exactly that version's members, plus a newer member
// lying in the older version's tail padding where the size cannot tell the
// versions apart: type 57's response baud rate at 168 (versions 1 and 2 both
// 168 bytes, object version 0), type 58's second reserved member at 88,
// type 60's second reserved member and type 61's reserved member at 168.
// Type 17 is 40 bytes in all three versions and follows the object version.
// The object versions are those the document gives: 0 before the "current
// object version" notes, 1 for the newest of 57, 58, 60, 61, and 1 and 2 for
// type 17's versions 2 and 3.
TEST(LinVersioned, EachVersionSize) {
  // Type 57 (15 members): version 1 (168) holds 11 members, to the reserved
  // bytes at 161; the response baud rate at 164 lies in its tail padding.
  // Version 2 (168): 12 members. Version 3 (184): all.
  expect_version<message2_case>(168, 0, first(12, 15));
  expect_version<message2_case>(184, 1, first(15, 15));
  // Type 60 (13 members): version 1 (160) to the reserved bytes at 158 (8
  // members); version 2 (168) adds the response baud rate at 160, and the
  // second reserved member at 164, a version 3 member, lies in its tail
  // padding; version 3 (184): all.
  expect_version<crc_error2_case>(160, 0, first(8, 13));
  expect_version<crc_error2_case>(168, 0, first(10, 13));
  expect_version<crc_error2_case>(184, 1, first(13, 13));
  // Type 61 (15 members): version 1 (160) to the data-bytes flag at 159 (10
  // members); version 2 (168) adds the response baud rate at 160, and the
  // reserved member at 164 (version 3) lies in its tail padding; version 3
  // (184): all.
  expect_version<receive_error2_case>(160, 0, first(10, 15));
  expect_version<receive_error2_case>(168, 0, first(12, 15));
  expect_version<receive_error2_case>(184, 1, first(15, 15));
  // Type 58 (9 members): version 1 (88) to the reserved byte at 83 (6
  // members), the second reserved member at 84 (version 2) in its tail
  // padding; version 2 (104): all, 100..103 trailing.
  expect_version<send_error2_case>(88, 0, first(7, 9));
  expect_version<send_error2_case>(104, 1, first(9, 9));
  // Type 17 (6 members), 40 bytes: object version 0 (version 1) the channel
  // and the modes; 1 (version 2) the slots too; 2 (version 3) all.
  expect_version<scheduler_mode_change_case>(40, 0, first(3, 6));
  expect_version<scheduler_mode_change_case>(40, 1, first(5, 6));
  expect_version<scheduler_mode_change_case>(40, 2, first(6, 6));
}

// Type 17's members by object version, not by size (LIN §3.14: version 2 is
// object version 1 and adds the slots, version 3 is object version 2 and
// adds the first-event flag; all three are 40 bytes). Every size from 32 to
// 48 bytes, at object versions 0 to 3, with non-zero bytes everywhere: a
// member is present when the object holds it whole AND its object version
// has it; the bytes after the last present member are trailing; and a
// decode then encode gives the object back byte for byte (type 17 has no
// alignment gap).
TEST(LinSchedulerModeChange, MembersByObjectVersion) {
  const auto ms = scheduler_mode_change_case::members();
  // The first object version holding each member: 0 for the channel and
  // modes, 1 for the slots, 2 for the first-event flag.
  const std::array<std::uint16_t, 6> since{0, 0, 0, 1, 1, 2};
  for (std::uint16_t v = 0; v <= 3; ++v) {
    for (std::size_t osz = 32; osz <= 48; ++osz) {
      std::vector<std::byte> in(osz);
      for (std::size_t i = 0; i < osz; ++i) {
        in[i] = static_cast<std::byte>(0x80 | ((i * 37 + 11) & 0x7F));
      }
      put(in, 0, 0x4A424F4C, 4);
      put(in, 4, 32, 2);
      put(in, 6, 1, 2);
      put(in, 8, osz, 4);
      put(in, 12, 17, 4);
      put(in, 22, v, 2);
      const auto s = decode_ok<blfx::lin_scheduler_mode_change>(in);
      EXPECT_EQ(s.header.object_version, v);
      std::vector<bool> want;
      std::size_t last_end = 32;
      for (std::size_t k = 0; k < ms.size(); ++k) {
        const bool present = ms[k].offset + ms[k].width <= osz && v >= since[k];
        want.push_back(present);
        if (present) {
          last_end = ms[k].offset + ms[k].width;
        }
      }
      EXPECT_EQ(presence(scheduler_mode_change_case::tie(s)), want) << "version " << v << " size " << osz;
      EXPECT_EQ(bytes_of(s.trailing),
                std::vector<std::byte>(in.begin() + static_cast<std::ptrdiff_t>(last_end), in.end()))
          << "version " << v << " size " << osz;
      EXPECT_EQ(blfx::has(s.anomalies, object_flags::fixed_part_short), osz < 40) << osz;
      EXPECT_EQ(encode(s), in) << "version " << v << " size " << osz;
    }
  }

  // A version-0 object's slot and flag bytes are trailing, with their
  // values: 36, 37, 38 and the padding 39.
  auto bytes = version_image<scheduler_mode_change_case>(40, 0);
  put(bytes, 39, 0xEE, 1);
  const auto s0 = decode_ok<blfx::lin_scheduler_mode_change>(bytes);
  EXPECT_EQ(s0.new_mode, std::optional<std::uint8_t>{pat<std::uint8_t>(3)});
  EXPECT_EQ(bytes_of(s0.trailing), (std::vector<std::byte>{pattern_byte(4, 0), pattern_byte(5, 0),
                                                           pattern_byte(6, 0), std::byte{0xEE}}));
  EXPECT_EQ(encode(s0), bytes);

  // A struct built with object version 0 and the slots set writes them where
  // they belong; a reader of that version takes them as trailing bytes.
  auto built = scheduler_mode_change_case::value();
  built.header.object_version = 0;
  const auto written = encode(built);
  EXPECT_EQ(written, version_image<scheduler_mode_change_case>(40, 0));
  const auto back = decode_ok<blfx::lin_scheduler_mode_change>(written);
  EXPECT_FALSE(back.old_slot.has_value());
  EXPECT_EQ(back.trailing.size(), 4u);
  EXPECT_EQ(encode(back), written);
}

// A struct built in code carries the newest object version the document
// names (LIN §3.3.3, §3.4.3, §3.5.3, §3.6.2: "The current object version
// ... is 1"; §3.14.3: "... is 2"), which the encoder writes at +22; the
// objects without versions (59, 88, 105) carry 0. A decoded object keeps
// its own version (the shared checks' 0x0304 comes back as found).
TEST(LinVersioned, DefaultObjectVersion) {
  EXPECT_EQ(blfx::lin_scheduler_mode_change{}.header.object_version, 2u);
  EXPECT_EQ(blfx::lin_message2{}.header.object_version, 1u);
  EXPECT_EQ(blfx::lin_send_error2{}.header.object_version, 1u);
  EXPECT_EQ(blfx::lin_crc_error2{}.header.object_version, 1u);
  EXPECT_EQ(blfx::lin_receive_error2{}.header.object_version, 1u);
  EXPECT_EQ(blfx::lin_sync_error2{}.header.object_version, 0u);
  EXPECT_EQ(blfx::lin_short_or_slow_response{}.header.object_version, 0u);
  EXPECT_EQ(blfx::lin_short_or_slow_response2{}.header.object_version, 0u);

  // A type 17 built with its members and the default header: 40 bytes,
  // object version 2 at +22, read back with every member.
  blfx::lin_scheduler_mode_change s;
  s.channel = 3;
  s.old_mode = 1;
  s.new_mode = 2;
  s.old_slot = 4;
  s.new_slot = 5;
  s.first_event_after_wake_up = 1;
  const auto bytes = encode(s);
  ASSERT_EQ(bytes.size(), 40u);
  EXPECT_EQ(bytes[22], std::byte{2});
  EXPECT_EQ(bytes[23], std::byte{0});
  const auto back = decode_ok<blfx::lin_scheduler_mode_change>(bytes);
  EXPECT_EQ(back.first_event_after_wake_up, std::optional<std::uint8_t>{1});

  // A type 57 built with no member set: the object version 1 at +22.
  const auto m = encode(blfx::lin_message2{});
  ASSERT_GE(m.size(), 24u);
  EXPECT_EQ(m[22], std::byte{1});
  EXPECT_EQ(m[23], std::byte{0});
}

// What an encode writes for a struct built with the newer members left
// empty: the extent rule (format-notes §11), which is not always an older
// version's size. Type 57 with the version 3 members empty is version 2's
// 168 bytes; with the response baud rate empty too it ends at 164, not
// version 1's 168.
TEST(LinVersioned, BuiltOlderFormsByExtent) {
  auto s = message2_case::value();
  s.exact_header_baudrate.reset();
  s.early_stopbit_offset.reset();
  s.early_stopbit_offset_response.reset();
  EXPECT_EQ(encode(s), cut(case_image<message2_case>(), 168));
  s.resp_baudrate.reset();
  EXPECT_EQ(encode(s), cut(case_image<message2_case>(), 164));
}

// ---------------------------------------------------------------------------
// Stated maxima (format-notes §12.4).

namespace {

// Types 57, 60 and 61: the message descriptor's frame length (byte 70: the
// timestamp event at 32, its descriptor's "Frame length" at +38) beside the
// object's 8-byte data array is reported as found and cuts nothing; above 8
// it flags exceeds_documented_max. The timestamp event is one member: an
// object holding all of it (144 bytes) is judged, one cut inside it (143) is
// not.
template <class C>
void check_descriptor_dlc() {
  using S = typename C::type;
  struct dlc_case {
    std::uint8_t dlc;
    bool flagged;
  };
  constexpr std::array<dlc_case, 6> dlcs{{{0, false}, {3, false}, {8, false}, {9, true}, {15, true}, {0xFF, true}}};
  for (const auto& [dlc, flagged] : dlcs) {
    auto bytes = case_image<C>();
    put(bytes, 70, dlc, 1);
    const auto s = decode_ok<S>(bytes);
    ASSERT_TRUE(s.lin_timestamp_event.has_value());
    EXPECT_EQ(s.lin_timestamp_event->lin_msg_descr_event.dlc, dlc);
    EXPECT_EQ(s.data, (std::optional<std::array<std::byte, 8>>{pat_bytes<8>(2)})) << int{dlc};
    EXPECT_EQ(s.anomalies, flagged ? object_flags::exceeds_documented_max : object_flags::none) << int{dlc};
    EXPECT_EQ(encode(s), bytes) << int{dlc};
  }
  auto bytes = case_image<C>();
  put(bytes, 70, 9, 1);
  const auto held = cut(bytes, 144);
  const auto s = decode_ok<S>(held);
  ASSERT_TRUE(s.lin_timestamp_event.has_value());
  EXPECT_FALSE(s.data.has_value());
  EXPECT_EQ(s.anomalies, object_flags::fixed_part_short | object_flags::exceeds_documented_max);
  EXPECT_EQ(encode(s), held);
  const auto t = decode_ok<S>(cut(bytes, 143));
  EXPECT_FALSE(t.lin_timestamp_event.has_value());
  EXPECT_EQ(t.anomalies, object_flags::fixed_part_short);

  // Accepted on write: a built struct with a frame length of 200 is written
  // as it is.
  auto built = C::value();
  built.lin_timestamp_event->lin_msg_descr_event.dlc = 200;
  auto want = case_image<C>();
  put(want, 70, 200, 1);
  EXPECT_EQ(encode(built), want);
}

// Types 88 and 105: the response byte count (144, 4 bytes) beside the 9-byte
// response array is reported as found and cuts nothing; above 9 it flags
// exceeds_documented_max. A short object holding the count (148 bytes) is
// judged by it; one cut inside it (147) is not.
template <class C>
void check_resp_bytes() {
  using S = typename C::type;
  struct count_case {
    std::uint32_t count;
    bool flagged;
  };
  constexpr std::array<count_case, 6> counts{
      {{0, false}, {8, false}, {9, false}, {10, true}, {256, true}, {0xFFFFFFFF, true}}};
  for (const auto& [count, flagged] : counts) {
    auto bytes = case_image<C>();
    put(bytes, 70, 0, 1);  // the descriptor's frame length, not judged here
    put(bytes, 144, count, 4);
    const auto s = decode_ok<S>(bytes);
    EXPECT_EQ(s.number_or_resp_bytes, std::optional<std::uint32_t>{count});
    EXPECT_EQ(s.resp_bytes, (std::optional<std::array<std::byte, 9>>{pat_bytes<9>(3)})) << count;
    EXPECT_EQ(s.anomalies, flagged ? object_flags::exceeds_documented_max : object_flags::none) << count;
    EXPECT_EQ(encode(s), bytes) << count;
  }
  auto bytes = case_image<C>();
  put(bytes, 144, 10, 4);
  const auto held = cut(bytes, 148);
  const auto s = decode_ok<S>(held);
  EXPECT_EQ(s.number_or_resp_bytes, std::optional<std::uint32_t>{10});
  EXPECT_FALSE(s.resp_bytes.has_value());
  EXPECT_EQ(s.anomalies, object_flags::fixed_part_short | object_flags::exceeds_documented_max);
  EXPECT_EQ(encode(s), held);
  const auto t = decode_ok<S>(cut(bytes, 147));
  EXPECT_FALSE(t.number_or_resp_bytes.has_value());
  EXPECT_EQ(t.anomalies, object_flags::fixed_part_short);

  auto built = C::value();
  built.number_or_resp_bytes = 1000;
  auto want = case_image<C>();
  put(want, 144, 1000, 4);
  EXPECT_EQ(encode(built), want);
}

}  // namespace

TEST(LinMessage2, DescriptorDlcKeptFlaggedAbove8) { check_descriptor_dlc<message2_case>(); }

TEST(LinCrcError2, DescriptorDlcKeptFlaggedAbove8) { check_descriptor_dlc<crc_error2_case>(); }

TEST(LinReceiveError2, DescriptorDlcKeptFlaggedAbove8) { check_descriptor_dlc<receive_error2_case>(); }

TEST(LinShortOrSlowResponse, RespBytesKeptFlaggedAbove9) { check_resp_bytes<short_or_slow_response_case>(); }

TEST(LinShortOrSlowResponse2, RespBytesKeptFlaggedAbove9) { check_resp_bytes<short_or_slow_response2_case>(); }

// The message descriptor's frame length of types 58, 88 and 105 has no data
// array of its own beside it (58 holds no data; 88 and 105 hold the response
// bytes, counted by their own member): any value is kept and nothing is
// flagged.
TEST(LinVersioned, DescriptorDlcNotFlagged) {
  auto bytes = case_image<send_error2_case>();
  put(bytes, 70, 0xFF, 1);
  EXPECT_EQ(decode_ok<blfx::lin_send_error2>(bytes).anomalies, object_flags::none);
  bytes = case_image<short_or_slow_response_case>();
  put(bytes, 70, 0xFF, 1);
  put(bytes, 144, 9, 4);
  EXPECT_EQ(decode_ok<blfx::lin_short_or_slow_response>(bytes).anomalies, object_flags::none);
  bytes = case_image<short_or_slow_response2_case>();
  put(bytes, 70, 0xFF, 1);
  put(bytes, 144, 9, 4);
  EXPECT_EQ(decode_ok<blfx::lin_short_or_slow_response2>(bytes).anomalies, object_flags::none);
}
