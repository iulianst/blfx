// The fixed-size objects of the MOST document (types 22 to 25, 34 to 39, 67,
// 68, 70, 82, 95; MOST §3.2 to §3.5, §3.8 to §3.15, §3.17, §3.24, §3.28)
// through the public API, with the shared checks of fixed_object_checks.hpp:
// typed encode against byte images written here by hand from the measured
// offsets (docs/format-notes.md §11, §12.5), decode of those images, short
// objects cut at every member boundary, byte identity of a decode then
// encode at every object size, visit() dispatch and round trips through the
// writer and the reader. Types 22 to 25 carry the 32-byte version-1 header,
// the others the 40-byte version-2 header. Then the per-type rules: the
// members the document does not list, and the documented members they move,
// at their measured offsets; type 35's register data length kept as found
// and flagged above 16; objects whose header is not their type's (a
// version-1 header on a version-2 type and the reverse, a non-zero reserved
// byte in the version-2 header), and the MOST numbers that are typed.
#include "fixed_object_checks.hpp"

#include <blfx/objects/most.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <tuple>
#include <type_traits>
#include <vector>

namespace {

using namespace blfx_fixed_checks;

// ---------------------------------------------------------------------------
// One case per type: its number, structure size, header version, member
// offsets and widths (by hand, format-notes §12.5), the struct holding each
// member's pattern, and the struct's members as a tuple in order.

struct spy_case {
  using type = blfx::most_spy;
  static constexpr std::uint32_t number = 22;
  static constexpr std::size_t size = 72;  // version-1 header; no gap
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 1}, {35, 1}, {36, 4}, {40, 4}, {44, 17}, {61, 1},
            {62, 2}, {64, 1}, {65, 1}, {66, 1}, {67, 1}, {68, 4}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.dir = pat<std::uint8_t>(2);
    s.reserved_35 = pat<std::uint8_t>(3);
    s.source_adr = pat<std::uint32_t>(4);
    s.dest_adr = pat<std::uint32_t>(5);
    s.msg = pat_bytes<17>(6);
    s.reserved_61 = pat<std::uint8_t>(7);
    s.r_typ = pat<std::uint16_t>(8);
    s.r_typ_adr = pat<std::uint8_t>(9);
    s.state = pat<std::uint8_t>(10);
    s.reserved_66 = pat<std::uint8_t>(11);
    s.ack_nack = pat<std::uint8_t>(12);
    s.crc = pat<std::uint32_t>(13);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.dir, s.reserved_35, s.source_adr, s.dest_adr, s.msg, s.reserved_61, s.r_typ,
                    s.r_typ_adr, s.state, s.reserved_66, s.ack_nack, s.crc);
  }
};

struct ctrl_case {
  using type = blfx::most_ctrl;
  static constexpr std::uint32_t number = 23;
  static constexpr std::size_t size = 72;  // version-1 header; 68..71 tail padding
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 1}, {35, 1}, {36, 4}, {40, 4}, {44, 17}, {61, 1}, {62, 2}, {64, 1}, {65, 1}, {66, 1},
            {67, 1}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.dir = pat<std::uint8_t>(2);
    s.reserved_35 = pat<std::uint8_t>(3);
    s.source_adr = pat<std::uint32_t>(4);
    s.dest_adr = pat<std::uint32_t>(5);
    s.msg = pat_bytes<17>(6);
    s.reserved_61 = pat<std::uint8_t>(7);
    s.r_typ = pat<std::uint16_t>(8);
    s.r_typ_adr = pat<std::uint8_t>(9);
    s.state = pat<std::uint8_t>(10);
    s.reserved_66 = pat<std::uint8_t>(11);
    s.ack_nack = pat<std::uint8_t>(12);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.dir, s.reserved_35, s.source_adr, s.dest_adr, s.msg, s.reserved_61, s.r_typ,
                    s.r_typ_adr, s.state, s.reserved_66, s.ack_nack);
  }
};

struct light_lock_case {
  using type = blfx::most_light_lock;
  static constexpr std::uint32_t number = 24;
  static constexpr std::size_t size = 40;  // version-1 header; 36..39 tail padding
  static std::vector<member_spec> members() { return {{32, 2}, {34, 2}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.state = pat<std::int16_t>(2);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.state);
  }
};

struct statistic_case {
  using type = blfx::most_statistic;
  static constexpr std::uint32_t number = 25;
  static constexpr std::size_t size = 48;  // version-1 header; no gap
  static std::vector<member_spec> members() { return {{32, 2}, {34, 2}, {36, 4}, {40, 4}, {44, 4}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.pkt_cnt = pat<std::uint16_t>(2);
    s.frm_cnt = pat<std::int32_t>(3);
    s.light_cnt = pat<std::int32_t>(4);
    s.buffer_level = pat<std::int32_t>(5);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.pkt_cnt, s.frm_cnt, s.light_cnt, s.buffer_level);
  }
};

struct hw_mode_case {
  using type = blfx::most_hw_mode;
  static constexpr std::uint32_t number = 34;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t size = 48;  // no gap
  static std::vector<member_spec> members() { return {{40, 2}, {42, 2}, {44, 2}, {46, 2}}; }
  static type value() {
    type s;
    s.header = header_value(2);
    s.channel = pat<std::uint16_t>(1);
    s.reserved_42 = pat<std::uint16_t>(2);
    s.hw_mode = pat<std::uint16_t>(3);
    s.hw_mode_mask = pat<std::uint16_t>(4);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.reserved_42, s.hw_mode, s.hw_mode_mask);
  }
};

struct reg_case {
  using type = blfx::most_reg;
  static constexpr std::uint32_t number = 35;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t size = 72;  // no gap
  // The register data length's pattern, 0x7170, is above 16 (MOST §3.9;
  // format-notes §12.5).
  static constexpr object_flags hand_image_anomalies = object_flags::exceeds_documented_max;
  static std::vector<member_spec> members() {
    return {{40, 2}, {42, 1}, {43, 1}, {44, 4}, {48, 4}, {52, 2}, {54, 2}, {56, 16}};
  }
  static type value() {
    type s;
    s.header = header_value(2);
    s.channel = pat<std::uint16_t>(1);
    s.sub_type = pat<std::uint8_t>(2);
    s.reserved_43 = pat<std::uint8_t>(3);
    s.handle = pat<std::uint32_t>(4);
    s.offset = pat<std::uint32_t>(5);
    s.chip = pat<std::uint16_t>(6);
    s.reg_data_len = pat<std::uint16_t>(7);
    s.reg_data = pat_bytes<16>(8);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.sub_type, s.reserved_43, s.handle, s.offset, s.chip, s.reg_data_len, s.reg_data);
  }
};

struct gen_reg_case {
  using type = blfx::most_gen_reg;
  static constexpr std::uint32_t number = 36;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t size = 64;  // no gap
  static std::vector<member_spec> members() {
    return {{40, 2}, {42, 1}, {43, 1}, {44, 4}, {48, 2}, {50, 2}, {52, 4}, {56, 8}};
  }
  static type value() {
    type s;
    s.header = header_value(2);
    s.channel = pat<std::uint16_t>(1);
    s.sub_type = pat<std::uint8_t>(2);
    s.reserved_43 = pat<std::uint8_t>(3);
    s.handle = pat<std::uint32_t>(4);
    s.reg_id = pat<std::uint16_t>(5);
    s.reserved_50 = pat<std::uint16_t>(6);
    s.reserved_52 = pat<std::uint32_t>(7);
    s.reg_value = pat<std::uint64_t>(8);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.sub_type, s.reserved_43, s.handle, s.reg_id, s.reserved_50, s.reserved_52,
                    s.reg_value);
  }
};

struct net_state_case {
  using type = blfx::most_net_state;
  static constexpr std::uint32_t number = 37;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t size = 48;  // no gap
  static std::vector<member_spec> members() { return {{40, 2}, {42, 2}, {44, 2}, {46, 2}}; }
  static type value() {
    type s;
    s.header = header_value(2);
    s.channel = pat<std::uint16_t>(1);
    s.state_new = pat<std::uint16_t>(2);
    s.state_old = pat<std::uint16_t>(3);
    s.reserved_46 = pat<std::uint16_t>(4);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.state_new, s.state_old, s.reserved_46);
  }
};

struct data_lost_case {
  using type = blfx::most_data_lost;
  static constexpr std::uint32_t number = 38;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t size = 72;  // no gap
  static std::vector<member_spec> members() { return {{40, 2}, {42, 2}, {44, 4}, {48, 4}, {52, 4}, {56, 8}, {64, 8}}; }
  static type value() {
    type s;
    s.header = header_value(2);
    s.channel = pat<std::uint16_t>(1);
    s.reserved_42 = pat<std::uint16_t>(2);
    s.info = pat<std::uint32_t>(3);
    s.lost_msgs_ctrl = pat<std::uint32_t>(4);
    s.lost_msgs_async = pat<std::uint32_t>(5);
    s.last_good_time_stamp_ns = pat<std::uint64_t>(6);
    s.next_good_time_stamp_ns = pat<std::uint64_t>(7);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.reserved_42, s.info, s.lost_msgs_ctrl, s.lost_msgs_async, s.last_good_time_stamp_ns,
                    s.next_good_time_stamp_ns);
  }
};

struct trigger_case {
  using type = blfx::most_trigger;
  static constexpr std::uint32_t number = 39;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t size = 56;  // no gap
  static std::vector<member_spec> members() { return {{40, 2}, {42, 2}, {44, 2}, {46, 2}, {48, 4}, {52, 4}}; }
  static type value() {
    type s;
    s.header = header_value(2);
    s.channel = pat<std::uint16_t>(1);
    s.reserved_42 = pat<std::uint16_t>(2);
    s.mode = pat<std::uint16_t>(3);
    s.hw = pat<std::uint16_t>(4);
    s.previous_trigger_value = pat<std::uint32_t>(5);
    s.current_trigger_value = pat<std::uint32_t>(6);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.reserved_42, s.mode, s.hw, s.previous_trigger_value, s.current_trigger_value);
  }
};

struct statistic_ex_case {
  using type = blfx::most_statistic_ex;
  static constexpr std::uint32_t number = 67;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t size = 56;  // 52..55 tail padding
  static std::vector<member_spec> members() { return {{40, 2}, {42, 2}, {44, 4}, {48, 4}}; }
  static type value() {
    type s;
    s.header = header_value(2);
    s.channel = pat<std::uint16_t>(1);
    s.reserved_42 = pat<std::uint16_t>(2);
    s.coding_errors = pat<std::uint32_t>(3);
    s.frame_counter = pat<std::uint32_t>(4);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.reserved_42, s.coding_errors, s.frame_counter);
  }
};

struct tx_light_case {
  using type = blfx::most_tx_light;
  static constexpr std::uint32_t number = 68;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t size = 48;  // 44..47 tail padding
  static std::vector<member_spec> members() { return {{40, 2}, {42, 2}}; }
  static type value() {
    type s;
    s.header = header_value(2);
    s.channel = pat<std::uint16_t>(1);
    s.state = pat<std::uint16_t>(2);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.state);
  }
};

struct stress_case {
  using type = blfx::most_stress;
  static constexpr std::uint32_t number = 70;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t size = 48;  // no gap
  static std::vector<member_spec> members() { return {{40, 2}, {42, 2}, {44, 2}, {46, 2}}; }
  static type value() {
    type s;
    s.header = header_value(2);
    s.channel = pat<std::uint16_t>(1);
    s.state = pat<std::uint16_t>(2);
    s.mode = pat<std::uint16_t>(3);
    s.reserved_46 = pat<std::uint16_t>(4);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.state, s.mode, s.reserved_46);
  }
};

struct system_event_case {
  using type = blfx::most_system_event;
  static constexpr std::uint32_t number = 82;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t size = 56;  // 52..55 tail padding
  static std::vector<member_spec> members() { return {{40, 2}, {42, 2}, {44, 4}, {48, 4}}; }
  static type value() {
    type s;
    s.header = header_value(2);
    s.channel = pat<std::uint16_t>(1);
    s.id = pat<std::uint16_t>(2);
    s.value = pat<std::uint32_t>(3);
    s.value_old = pat<std::uint32_t>(4);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.id, s.value, s.value_old);
  }
};

struct ecl_case {
  using type = blfx::most_ecl;
  static constexpr std::uint32_t number = 95;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t size = 48;  // no gap
  static std::vector<member_spec> members() { return {{40, 2}, {42, 2}, {44, 2}, {46, 2}}; }
  static type value() {
    type s;
    s.header = header_value(2);
    s.channel = pat<std::uint16_t>(1);
    s.mode = pat<std::uint16_t>(2);
    s.ecl_state = pat<std::uint16_t>(3);
    s.reserved_46 = pat<std::uint16_t>(4);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.mode, s.ecl_state, s.reserved_46);
  }
};

}  // namespace

BLFX_FIXED_TESTS(MostSpy, spy_case)
BLFX_FIXED_TESTS(MostCtrl, ctrl_case)
BLFX_FIXED_TESTS(MostLightLock, light_lock_case)
BLFX_FIXED_TESTS(MostStatistic, statistic_case)
BLFX_FIXED_TESTS(MostHwMode, hw_mode_case)
BLFX_FIXED_TESTS(MostReg, reg_case)
BLFX_FIXED_TESTS(MostGenReg, gen_reg_case)
BLFX_FIXED_TESTS(MostNetState, net_state_case)
BLFX_FIXED_TESTS(MostDataLost, data_lost_case)
BLFX_FIXED_TESTS(MostTrigger, trigger_case)
BLFX_FIXED_TESTS(MostStatisticEx, statistic_ex_case)
BLFX_FIXED_TESTS(MostTxLight, tx_light_case)
BLFX_FIXED_TESTS(MostStress, stress_case)
BLFX_FIXED_TESTS(MostSystemEvent, system_event_case)
BLFX_FIXED_TESTS(MostEcl, ecl_case)

// ---------------------------------------------------------------------------
// Per-type rules.

// The members the document does not list move documented members away from
// a natural reading of the document's tables (format-notes §12.5). Each
// moved member is read and written at its measured offset, the unlisted
// member at the offset a natural reading gives the documented one: the
// acknowledge code of types 22 and 23 at 67 (natural reading 66), type 34's
// mode and mask at 44 and 46 (42 and 44), type 39's mode and hardware at 44
// and 46 (42 and 44), and type 82's identifier, 2 bytes at 42 where the
// document prints 1. Each value below differs from its neighbours, so a
// member read at the natural offset or width shows.
TEST(MostFillers, MeasuredOffsets) {
  {
    auto bytes = case_image<spy_case>();
    put(bytes, 66, 0xA5, 1);
    put(bytes, 67, 0x5A, 1);
    const auto s = decode_ok<blfx::most_spy>(bytes);
    EXPECT_EQ(s.reserved_66, std::optional<std::uint8_t>{0xA5});
    EXPECT_EQ(s.ack_nack, std::optional<std::uint8_t>{0x5A});
    EXPECT_EQ(encode(s), bytes);
  }
  {
    auto bytes = case_image<ctrl_case>();
    put(bytes, 66, 0xA6, 1);
    put(bytes, 67, 0x6A, 1);
    const auto s = decode_ok<blfx::most_ctrl>(bytes);
    EXPECT_EQ(s.reserved_66, std::optional<std::uint8_t>{0xA6});
    EXPECT_EQ(s.ack_nack, std::optional<std::uint8_t>{0x6A});
    // A struct built with only an acknowledge code writes it at 67.
    blfx::most_ctrl built;
    built.header = header_value();
    built.channel = 1;
    built.dir = 0;
    built.reserved_35 = 0;
    built.source_adr = 0;
    built.dest_adr = 0;
    built.msg = std::array<std::byte, 17>{};
    built.reserved_61 = 0;
    built.r_typ = 0;
    built.r_typ_adr = 0;
    built.state = 0;
    built.reserved_66 = 0;
    built.ack_nack = 0x6A;
    const auto out = encode(built);
    ASSERT_EQ(out.size(), 72u);
    EXPECT_EQ(out[66], std::byte{0});
    EXPECT_EQ(out[67], std::byte{0x6A});
  }
  {
    auto bytes = case_image<hw_mode_case>();
    put(bytes, 42, 0x1111, 2);
    put(bytes, 44, 0x2222, 2);
    put(bytes, 46, 0x3333, 2);
    const auto s = decode_ok<blfx::most_hw_mode>(bytes);
    EXPECT_EQ(s.reserved_42, std::optional<std::uint16_t>{0x1111});
    EXPECT_EQ(s.hw_mode, std::optional<std::uint16_t>{0x2222});
    EXPECT_EQ(s.hw_mode_mask, std::optional<std::uint16_t>{0x3333});
    EXPECT_EQ(encode(s), bytes);
  }
  {
    auto bytes = case_image<trigger_case>();
    put(bytes, 42, 0x4444, 2);
    put(bytes, 44, 0x0002, 2);  // synchronization slave (MOST §3.13)
    put(bytes, 46, 0x0004, 2);  // VN2600/VN2610
    const auto s = decode_ok<blfx::most_trigger>(bytes);
    EXPECT_EQ(s.reserved_42, std::optional<std::uint16_t>{0x4444});
    EXPECT_EQ(s.mode, std::optional<std::uint16_t>{2});
    EXPECT_EQ(s.hw, std::optional<std::uint16_t>{4});
    EXPECT_EQ(encode(s), bytes);
  }
  {
    auto bytes = case_image<system_event_case>();
    put(bytes, 42, 0x0302, 2);  // a 1-byte reading would give 2 (Shutdown Flag)
    const auto s = decode_ok<blfx::most_system_event>(bytes);
    EXPECT_EQ(s.id, std::optional<std::uint16_t>{0x0302});
    EXPECT_EQ(s.value, std::optional<std::uint32_t>{pat<std::uint32_t>(3)});
    EXPECT_EQ(encode(s), bytes);
    // An object cut inside the identifier (43 bytes) holds no identifier.
    const auto short43 = cut(bytes, 43);
    const auto t = decode_ok<blfx::most_system_event>(short43);
    EXPECT_FALSE(t.id.has_value());
    EXPECT_EQ(bytes_of(t.trailing), std::vector<std::byte>{std::byte{0x02}});
  }
}

// Type 35's register data length ("Number of valid bytes in mRegData",
// beside "mRegData[16]", MOST §3.9) is reported as found and cuts nothing:
// the 16-byte array is held whole and the object comes back byte for byte.
// Above 16 it flags exceeds_documented_max, at 16 it does not
// (format-notes §12.5).
TEST(MostReg, RegDataLenKeptFlaggedAbove16) {
  struct length_case {
    std::uint16_t length;
    bool flagged;
  };
  constexpr std::array<length_case, 6> lengths{
      {{0, false}, {5, false}, {16, false}, {17, true}, {0x100, true}, {0xFFFF, true}}};
  for (const auto& [length, flagged] : lengths) {
    auto bytes = case_image<reg_case>();
    put(bytes, 54, length, 2);
    const auto s = decode_ok<blfx::most_reg>(bytes);
    EXPECT_EQ(s.reg_data_len, std::optional<std::uint16_t>{length});
    EXPECT_EQ(s.reg_data, (std::optional<std::array<std::byte, 16>>{pat_bytes<16>(8)})) << length;
    EXPECT_EQ(s.anomalies, flagged ? object_flags::exceeds_documented_max : object_flags::none) << length;
    EXPECT_EQ(encode(s), bytes) << length;
  }
  // A short object holding the length (54, two bytes) is judged by it as
  // well; one cut inside it holds no length and is not.
  auto bytes = case_image<reg_case>();
  put(bytes, 54, 17, 2);
  const auto held = cut(bytes, 56);
  const auto s = decode_ok<blfx::most_reg>(held);
  EXPECT_EQ(s.reg_data_len, std::optional<std::uint16_t>{17});
  EXPECT_FALSE(s.reg_data.has_value());
  EXPECT_EQ(s.anomalies, object_flags::fixed_part_short | object_flags::exceeds_documented_max);
  EXPECT_EQ(encode(s), held);
  const auto t = decode_ok<blfx::most_reg>(cut(bytes, 55));
  EXPECT_FALSE(t.reg_data_len.has_value());
  EXPECT_EQ(t.anomalies, object_flags::fixed_part_short);
}

// ---------------------------------------------------------------------------
// Objects whose header is not their type's (docs/format-notes.md §9, §11).
// A typed decode reads the header the type table names whatever the
// object's header-version field says, flags header_mismatch, and a typed
// encode writes the type's own header: the header size and version fields
// and the version-2 reserved byte (+21) are the only bytes that change.

namespace {

// `v` with the header fields a typed encode of a `header_version` type
// writes: header size and version, and for version 2 a zero reserved byte.
std::vector<std::byte> with_type_header(std::vector<std::byte> v, std::uint16_t header_version) {
  put(v, 4, header_version == 2 ? 40 : 32, 2);
  put(v, 6, header_version, 2);
  if (header_version == 2) {
    put(v, 21, 0, 1);
  }
  return v;
}

}  // namespace

// A version-2 type (34) whose object carries a version-1 header: the 40-byte
// header is decoded all the same (+20 the timestamp status, +21 the reserved
// byte, which here is the client index's high byte, +32 the original
// timestamp), the members follow at 40, the struct is flagged
// header_mismatch, and the re-encode differs only in the header size,
// version and reserved byte.
TEST(MostHeaderHostile, Version1HeaderOnVersion2Type) {
  auto bytes = case_image<hw_mode_case>();
  put(bytes, 4, 32, 2);
  put(bytes, 6, 1, 2);
  put(bytes, 20, 0x0305, 2);  // version 1: client index 0x0305
  const auto s = decode_ok<blfx::most_hw_mode>(bytes);
  EXPECT_EQ(s.anomalies, object_flags::header_mismatch);
  EXPECT_EQ(s.header.header_version, 1u);
  EXPECT_EQ(s.header.header_size, 32u);
  EXPECT_EQ(s.header.timestamp_status, 0x05u);
  EXPECT_EQ(s.header.original_timestamp, std::optional<std::uint64_t>{hdr2_original});
  EXPECT_EQ(s.header.timestamp, hdr_timestamp);
  const auto expected = hw_mode_case::value();
  EXPECT_TRUE(hw_mode_case::tie(s) == hw_mode_case::tie(expected));
  EXPECT_EQ(encode(s), with_type_header(bytes, 2));

  // Such an object of 32 to 39 bytes is shorter than the type's header: no
  // typed form (corrupt_object; visit() passes it on opaque, flagged
  // typed_unavailable).
  const auto short36 = cut(bytes, 36);
  auto d = blfx::decode<blfx::most_hw_mode>(view_of(short36));
  ASSERT_FALSE(d.has_value());
  EXPECT_EQ(d.error().code, blfx::errc::corrupt_object);
  const bool unavailable = blfx::visit(view_of(short36), [](const auto& x) -> bool {
    if constexpr (std::is_same_v<std::decay_t<decltype(x)>, blfx::object_view>) {
      return blfx::has(x.anomalies(), object_flags::typed_unavailable);
    } else {
      return false;
    }
  });
  EXPECT_TRUE(unavailable);
}

// A version-1 type (22) whose object carries a version-2 header: the 32-byte
// header is decoded (+20 the client index), the members follow at 32, the
// struct is flagged header_mismatch, and the re-encode differs only in the
// header size and version fields.
TEST(MostHeaderHostile, Version2HeaderOnVersion1Type) {
  auto bytes = case_image<spy_case>();
  put(bytes, 4, 40, 2);
  put(bytes, 6, 2, 2);
  const auto s = decode_ok<blfx::most_spy>(bytes);
  EXPECT_EQ(s.anomalies, object_flags::header_mismatch);
  EXPECT_EQ(s.header.header_version, 2u);
  EXPECT_EQ(s.header.client_index_or_static_size, hdr_client);
  EXPECT_EQ(s.header.original_timestamp, std::nullopt);
  const auto expected = spy_case::value();
  EXPECT_TRUE(spy_case::tie(s) == spy_case::tie(expected));
  EXPECT_EQ(encode(s), with_type_header(bytes, 1));
}

// The version-2 header's reserved byte (+21; "Reserved, must be 0", MOST
// §3.1.3) has no field in the header struct and a typed encode writes it as
// zero, so a non-zero one flags header_mismatch, for every version-2 type
// (format-notes §9, §11); the object is otherwise decoded as it is and comes
// back with that byte zero. A zero byte flags nothing.
TEST(MostHeaderHostile, Version2ReservedByteFlagged) {
  auto bytes = case_image<statistic_ex_case>();
  EXPECT_EQ(decode_ok<blfx::most_statistic_ex>(bytes).anomalies, object_flags::none);
  for (const std::uint8_t reserved : {std::uint8_t{1}, std::uint8_t{0x80}, std::uint8_t{0xFF}}) {
    put(bytes, 21, reserved, 1);
    const auto s = decode_ok<blfx::most_statistic_ex>(bytes);
    EXPECT_EQ(s.anomalies, object_flags::header_mismatch) << int{reserved};
    EXPECT_EQ(s.header.header_version, 2u);
    EXPECT_EQ(s.header.timestamp_status, hdr2_status);
    EXPECT_EQ(s.header.object_version, hdr_version);
    const auto expected = statistic_ex_case::value();
    EXPECT_TRUE(statistic_ex_case::tie(s) == statistic_ex_case::tie(expected));
    EXPECT_EQ(encode(s), with_type_header(bytes, 2)) << int{reserved};
  }
  // A short version-2 object (header only) is flagged the same way.
  const auto s40 = decode_ok<blfx::most_statistic_ex>(cut(bytes, 40));
  EXPECT_EQ(s40.anomalies, object_flags::header_mismatch | object_flags::fixed_part_short);
  // A version-1 type's bytes 20..21 are its client index: never flagged.
  auto v1 = case_image<light_lock_case>();
  put(v1, 21, 0xFF, 1);
  EXPECT_EQ(decode_ok<blfx::most_light_lock>(v1).anomalies, object_flags::none);
}

// ---------------------------------------------------------------------------
// The fixed-size MOST numbers each have one typed struct, which visit()
// hands over; so do the variable-length ones (types 33, 69, 76 to 81, 83 to
// 85), but not type 32, which stays opaque (MOST §3.6).

namespace {

template <class... Ts>
int structs_accepting(blfx::detail::type_list<Ts...>, std::uint32_t n) {
  return (int{blfx::detail::accepts_type<Ts>(n)} + ...);
}

}  // namespace

TEST(MostTypes, EveryTypeTypedButType32) {
  struct most_type {
    std::uint32_t number;
    std::uint32_t size;
    std::uint16_t header_version;
  };
  for (const most_type o :
       {most_type{22, 72, 1}, most_type{23, 72, 1}, most_type{24, 40, 1}, most_type{25, 48, 1},
        most_type{34, 48, 2}, most_type{35, 72, 2}, most_type{36, 64, 2}, most_type{37, 48, 2},
        most_type{38, 72, 2}, most_type{39, 56, 2}, most_type{67, 56, 2}, most_type{68, 48, 2},
        most_type{70, 48, 2}, most_type{82, 56, 2}, most_type{95, 48, 2}}) {
    EXPECT_EQ(structs_accepting(blfx::detail::typed_structs{}, o.number), 1) << o.number;
    blfx::test::object_options h;
    h.header_version = o.header_version;
    h.header_size = o.header_version == 2 ? 40 : 32;
    const auto bytes = blfx::test::make_object(o.number, o.size, o.number, h);
    const bool typed = blfx::visit(view_of(bytes), [](const auto& x) -> bool {
      return !std::is_same_v<std::decay_t<decltype(x)>, blfx::object_view>;
    });
    EXPECT_TRUE(typed) << o.number;
  }
  // The variable-length types have one struct each (objects_most_var_test.cpp
  // decodes them); type 32 has none (format-notes §12.5).
  for (const std::uint32_t n : {33u, 69u, 76u, 77u, 78u, 79u, 80u, 81u, 83u, 84u, 85u}) {
    EXPECT_EQ(structs_accepting(blfx::detail::typed_structs{}, n), 1) << n;
  }
  EXPECT_EQ(structs_accepting(blfx::detail::typed_structs{}, 32), 0);
}
