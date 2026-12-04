// The variable-length objects of the MOST document (types 33, 69, 76 to 81,
// 83 to 85; MOST §3.7, §3.16, §3.18 to §3.23, §3.25 to §3.27) through the
// public API, with the shared checks of variable_object_checks.hpp: typed
// encode against byte images written here by hand from the measured 32-bit
// offsets and the fixed part's end (docs/format-notes.md §11, §12.5), all
// with the 40-byte version-2 header; decode of those images, short objects
// cut at every member boundary, byte identity around the fixed part's end
// (no typed form below 40 bytes), visit() dispatch, the header checks (a
// version-1 header field, a non-zero reserved byte +21) and round trips
// through the writer and the reader. Then the per-type rules: the stated
// maxima, type 83's 4-byte records, the raw u64 MAC addresses of types 78
// and 81, and type 32, which has no typed form and keeps its inner pad.
#include "variable_object_checks.hpp"

#include <blfx/objects/most.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <tuple>
#include <type_traits>
#include <vector>

namespace {

using namespace blfx_variable_checks;
using blfx_fixed_checks::pat;

std::span<const std::byte> span_of(const std::vector<std::byte>& v) { return {v.data(), v.size()}; }

// ---------------------------------------------------------------------------
// One case per struct: its number, the version-2 header, where its fixed
// part ends, its members' offsets and widths (by hand, format-notes §12.5; a
// length member names its part), how many gap, pointer-slot and tail-padding
// bytes the fixed part holds, the struct holding each member's pattern and
// the part, and its members, length member and part as tuples.

struct pkt2_case {
  using type = blfx::most_pkt2;
  static constexpr std::uint32_t number = 33;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 72;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 8;  // 55, 61..63 alignment, 68..71 the pointer slot
  static std::vector<var_member> members() {
    return {{40, 2}, {42, 1}, {43, 1}, {44, 4}, {48, 4}, {52, 1}, {53, 1}, {54, 1}, {56, 2}, {58, 1}, {59, 1},
            {60, 1}, {64, 4, 0}};
  }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<pkt2_case>();
    s.channel = pat<std::uint16_t>(1);
    s.dir = pat<std::uint8_t>(2);
    s.reserved_43 = pat<std::uint8_t>(3);
    s.source_adr = pat<std::uint32_t>(4);
    s.dest_adr = pat<std::uint32_t>(5);
    s.arbitration = pat<std::uint8_t>(6);
    s.time_res = pat<std::uint8_t>(7);
    s.quads_to_follow = pat<std::uint8_t>(8);
    s.crc = pat<std::uint16_t>(9);
    s.priority = pat<std::uint8_t>(10);
    s.transfer_type = pat<std::uint8_t>(11);
    s.state = pat<std::uint8_t>(12);
    s.pkt_data_length = static_cast<std::uint32_t>(p[0].size());
    s.pkt_data = span_of(p[0]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.dir, s.reserved_43, s.source_adr, s.dest_adr, s.arbitration, s.time_res,
                    s.quads_to_follow, s.crc, s.priority, s.transfer_type, s.state, s.pkt_data_length);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.pkt_data_length);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.pkt_data);
  }
};

struct alloc_tab_case {
  using type = blfx::most_alloc_tab;
  static constexpr std::uint32_t number = 69;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 48;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 4;  // 44..47, the pointer slot
  static std::vector<var_member> members() { return {{40, 2}, {42, 2, 0}}; }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<alloc_tab_case>();
    s.channel = pat<std::uint16_t>(1);
    s.length = static_cast<std::uint16_t>(p[0].size());
    s.table_data = span_of(p[0]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.length);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.length);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.table_data);
  }
};

struct message150_case {
  using type = blfx::most150_message;
  static constexpr std::uint32_t number = 76;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 72;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 4;  // 68..71, the pointer slot
  static std::vector<var_member> members() {
    return {{40, 2}, {42, 1}, {43, 1}, {44, 4}, {48, 4}, {52, 1}, {53, 1}, {54, 1}, {55, 1}, {56, 4}, {60, 1},
            {61, 1}, {62, 1}, {63, 1}, {64, 4, 0}};
  }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<message150_case>();
    s.channel = pat<std::uint16_t>(1);
    s.dir = pat<std::uint8_t>(2);
    s.reserved_43 = pat<std::uint8_t>(3);
    s.source_adr = pat<std::uint32_t>(4);
    s.dest_adr = pat<std::uint32_t>(5);
    s.transfer_type = pat<std::uint8_t>(6);
    s.state = pat<std::uint8_t>(7);
    s.ack_nack = pat<std::uint8_t>(8);
    s.reserved_55 = pat<std::uint8_t>(9);
    s.crc = pat<std::uint32_t>(10);
    s.p_ack = pat<std::uint8_t>(11);
    s.c_ack = pat<std::uint8_t>(12);
    s.priority = pat<std::uint8_t>(13);
    s.p_index = pat<std::uint8_t>(14);
    s.msg_len = static_cast<std::uint32_t>(p[0].size());
    s.msg = span_of(p[0]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.dir, s.reserved_43, s.source_adr, s.dest_adr, s.transfer_type, s.state, s.ack_nack,
                    s.reserved_55, s.crc, s.p_ack, s.c_ack, s.priority, s.p_index, s.msg_len);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.msg_len);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.msg);
  }
};

struct pkt150_case {
  using type = blfx::most150_pkt;
  static constexpr std::uint32_t number = 77;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 72;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 4;  // 68..71, the pointer slot
  static std::vector<var_member> members() {
    return {{40, 2}, {42, 1}, {43, 1}, {44, 4}, {48, 4}, {52, 1}, {53, 1}, {54, 1}, {55, 1}, {56, 4}, {60, 1},
            {61, 1}, {62, 1}, {63, 1}, {64, 4, 0}};
  }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<pkt150_case>();
    s.channel = pat<std::uint16_t>(1);
    s.dir = pat<std::uint8_t>(2);
    s.reserved_43 = pat<std::uint8_t>(3);
    s.source_adr = pat<std::uint32_t>(4);
    s.dest_adr = pat<std::uint32_t>(5);
    s.transfer_type = pat<std::uint8_t>(6);
    s.state = pat<std::uint8_t>(7);
    s.ack_nack = pat<std::uint8_t>(8);
    s.reserved_55 = pat<std::uint8_t>(9);
    s.crc = pat<std::uint32_t>(10);
    s.p_ack = pat<std::uint8_t>(11);
    s.c_ack = pat<std::uint8_t>(12);
    s.priority = pat<std::uint8_t>(13);
    s.p_index = pat<std::uint8_t>(14);
    s.pkt_data_length = static_cast<std::uint32_t>(p[0].size());
    s.pkt_data = span_of(p[0]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.dir, s.reserved_43, s.source_adr, s.dest_adr, s.transfer_type, s.state, s.ack_nack,
                    s.reserved_55, s.crc, s.p_ack, s.c_ack, s.priority, s.p_index, s.pkt_data_length);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.pkt_data_length);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.pkt_data);
  }
};

struct ethernet_pkt_case {
  using type = blfx::most_ethernet_pkt;
  static constexpr std::uint32_t number = 78;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 88;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 12;  // 44..47 alignment, 80..83 the pointer slot, 84..87 tail padding
  static std::vector<var_member> members() {
    return {{40, 2}, {42, 1}, {43, 1}, {48, 8}, {56, 8}, {64, 1}, {65, 1}, {66, 1}, {67, 1}, {68, 4}, {72, 1},
            {73, 1}, {74, 2}, {76, 4, 0}};
  }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<ethernet_pkt_case>();
    s.channel = pat<std::uint16_t>(1);
    s.dir = pat<std::uint8_t>(2);
    s.reserved_43 = pat<std::uint8_t>(3);
    s.source_mac_adr = pat<std::uint64_t>(4);
    s.dest_mac_adr = pat<std::uint64_t>(5);
    s.transfer_type = pat<std::uint8_t>(6);
    s.state = pat<std::uint8_t>(7);
    s.ack_nack = pat<std::uint8_t>(8);
    s.reserved_67 = pat<std::uint8_t>(9);
    s.crc = pat<std::uint32_t>(10);
    s.p_ack = pat<std::uint8_t>(11);
    s.c_ack = pat<std::uint8_t>(12);
    s.reserved_74 = pat<std::uint16_t>(13);
    s.pkt_data_length = static_cast<std::uint32_t>(p[0].size());
    s.pkt_data = span_of(p[0]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.dir, s.reserved_43, s.source_mac_adr, s.dest_mac_adr, s.transfer_type, s.state,
                    s.ack_nack, s.reserved_67, s.crc, s.p_ack, s.c_ack, s.reserved_74, s.pkt_data_length);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.pkt_data_length);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.pkt_data);
  }
};

struct message150_fragment_case {
  using type = blfx::most150_message_fragment;
  static constexpr std::uint32_t number = 79;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 80;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 4;  // 76..79, the pointer slot
  static std::vector<var_member> members() {
    return {{40, 2}, {42, 1}, {43, 1}, {44, 4}, {48, 4}, {52, 4}, {56, 1}, {57, 1}, {58, 1}, {59, 1}, {60, 4},
            {64, 4}, {68, 4}, {72, 4, 0}};
  }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<message150_fragment_case>();
    s.channel = pat<std::uint16_t>(1);
    s.reserved_42 = pat<std::uint8_t>(2);
    s.ack_nack = pat<std::uint8_t>(3);
    s.valid_mask = pat<std::uint32_t>(4);
    s.source_adr = pat<std::uint32_t>(5);
    s.dest_adr = pat<std::uint32_t>(6);
    s.p_ack = pat<std::uint8_t>(7);
    s.c_ack = pat<std::uint8_t>(8);
    s.priority = pat<std::uint8_t>(9);
    s.p_index = pat<std::uint8_t>(10);
    s.crc = pat<std::uint32_t>(11);
    s.data_len = pat<std::uint32_t>(12);
    s.data_len_announced = pat<std::uint32_t>(13);
    s.first_data_len = static_cast<std::uint32_t>(p[0].size());
    s.first_data = span_of(p[0]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.reserved_42, s.ack_nack, s.valid_mask, s.source_adr, s.dest_adr, s.p_ack, s.c_ack,
                    s.priority, s.p_index, s.crc, s.data_len, s.data_len_announced, s.first_data_len);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.first_data_len);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.first_data);
  }
};

struct pkt150_fragment_case {
  using type = blfx::most150_pkt_fragment;
  static constexpr std::uint32_t number = 80;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 80;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 4;  // 76..79, the pointer slot
  static std::vector<var_member> members() {
    return {{40, 2}, {42, 1}, {43, 1}, {44, 4}, {48, 4}, {52, 4}, {56, 1}, {57, 1}, {58, 1}, {59, 1}, {60, 4},
            {64, 4}, {68, 4}, {72, 4, 0}};
  }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<pkt150_fragment_case>();
    s.channel = pat<std::uint16_t>(1);
    s.reserved_42 = pat<std::uint8_t>(2);
    s.ack_nack = pat<std::uint8_t>(3);
    s.valid_mask = pat<std::uint32_t>(4);
    s.source_adr = pat<std::uint32_t>(5);
    s.dest_adr = pat<std::uint32_t>(6);
    s.p_ack = pat<std::uint8_t>(7);
    s.c_ack = pat<std::uint8_t>(8);
    s.priority = pat<std::uint8_t>(9);
    s.p_index = pat<std::uint8_t>(10);
    s.crc = pat<std::uint32_t>(11);
    s.data_len = pat<std::uint32_t>(12);
    s.data_len_announced = pat<std::uint32_t>(13);
    s.first_data_len = static_cast<std::uint32_t>(p[0].size());
    s.first_data = span_of(p[0]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.reserved_42, s.ack_nack, s.valid_mask, s.source_adr, s.dest_adr, s.p_ack, s.c_ack,
                    s.priority, s.p_index, s.crc, s.data_len, s.data_len_announced, s.first_data_len);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.first_data_len);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.first_data);
  }
};

struct ethernet_pkt_fragment_case {
  using type = blfx::most_ethernet_pkt_fragment;
  static constexpr std::uint32_t number = 81;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 88;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 4;  // 84..87, the pointer slot
  static std::vector<var_member> members() {
    return {{40, 2}, {42, 1}, {43, 1}, {44, 4}, {48, 8}, {56, 8}, {64, 1}, {65, 1}, {66, 2}, {68, 4}, {72, 4},
            {76, 4}, {80, 4, 0}};
  }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<ethernet_pkt_fragment_case>();
    s.channel = pat<std::uint16_t>(1);
    s.reserved_42 = pat<std::uint8_t>(2);
    s.ack_nack = pat<std::uint8_t>(3);
    s.valid_mask = pat<std::uint32_t>(4);
    s.source_mac_adr = pat<std::uint64_t>(5);
    s.dest_mac_adr = pat<std::uint64_t>(6);
    s.p_ack = pat<std::uint8_t>(7);
    s.c_ack = pat<std::uint8_t>(8);
    s.reserved_66 = pat<std::uint16_t>(9);
    s.crc = pat<std::uint32_t>(10);
    s.data_len = pat<std::uint32_t>(11);
    s.data_len_announced = pat<std::uint32_t>(12);
    s.first_data_len = static_cast<std::uint32_t>(p[0].size());
    s.first_data = span_of(p[0]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.reserved_42, s.ack_nack, s.valid_mask, s.source_mac_adr, s.dest_mac_adr, s.p_ack,
                    s.c_ack, s.reserved_66, s.crc, s.data_len, s.data_len_announced, s.first_data_len);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.first_data_len);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.first_data);
  }
};

struct alloc_tab150_case {
  using type = blfx::most150_alloc_tab;
  static constexpr std::uint32_t number = 83;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 56;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 8;  // 48..51 the pointer slot, 52..55 tail padding
  // Whole 4-byte records (MOST §3.25), so the hand image is not malformed.
  static std::vector<std::size_t> part_sizes() { return {8}; }
  static std::vector<var_member> members() { return {{40, 2}, {42, 2}, {44, 2}, {46, 2, 0}}; }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<alloc_tab150_case>();
    s.channel = pat<std::uint16_t>(1);
    s.event_mode_flags = pat<std::uint16_t>(2);
    s.free_bytes = pat<std::uint16_t>(3);
    s.length = static_cast<std::uint16_t>(p[0].size());
    s.table_data = span_of(p[0]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.event_mode_flags, s.free_bytes, s.length);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.length);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.table_data);
  }
};

struct message50_case {
  using type = blfx::most50_message;
  static constexpr std::uint32_t number = 84;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 72;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 4;  // 68..71, the pointer slot
  static std::vector<var_member> members() {
    return {{40, 2}, {42, 1}, {43, 1}, {44, 4}, {48, 4}, {52, 1}, {53, 1}, {54, 1}, {55, 1}, {56, 4}, {60, 1},
            {61, 1}, {62, 1}, {63, 1}, {64, 4, 0}};
  }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<message50_case>();
    s.channel = pat<std::uint16_t>(1);
    s.dir = pat<std::uint8_t>(2);
    s.reserved_43 = pat<std::uint8_t>(3);
    s.source_adr = pat<std::uint32_t>(4);
    s.dest_adr = pat<std::uint32_t>(5);
    s.transfer_type = pat<std::uint8_t>(6);
    s.state = pat<std::uint8_t>(7);
    s.ack_nack = pat<std::uint8_t>(8);
    s.reserved_55 = pat<std::uint8_t>(9);
    s.crc = pat<std::uint32_t>(10);
    s.reserved_60 = pat<std::uint8_t>(11);
    s.reserved_61 = pat<std::uint8_t>(12);
    s.priority = pat<std::uint8_t>(13);
    s.reserved_63 = pat<std::uint8_t>(14);
    s.msg_len = static_cast<std::uint32_t>(p[0].size());
    s.msg = span_of(p[0]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.dir, s.reserved_43, s.source_adr, s.dest_adr, s.transfer_type, s.state, s.ack_nack,
                    s.reserved_55, s.crc, s.reserved_60, s.reserved_61, s.priority, s.reserved_63, s.msg_len);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.msg_len);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.msg);
  }
};

struct pkt50_case {
  using type = blfx::most50_pkt;
  static constexpr std::uint32_t number = 85;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 72;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 4;  // 68..71, the pointer slot
  static std::vector<var_member> members() {
    return {{40, 2}, {42, 1}, {43, 1}, {44, 4}, {48, 4}, {52, 1}, {53, 1}, {54, 1}, {55, 1}, {56, 4}, {60, 1},
            {61, 1}, {62, 1}, {63, 1}, {64, 4, 0}};
  }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<pkt50_case>();
    s.channel = pat<std::uint16_t>(1);
    s.dir = pat<std::uint8_t>(2);
    s.reserved_43 = pat<std::uint8_t>(3);
    s.source_adr = pat<std::uint32_t>(4);
    s.dest_adr = pat<std::uint32_t>(5);
    s.transfer_type = pat<std::uint8_t>(6);
    s.state = pat<std::uint8_t>(7);
    s.ack_nack = pat<std::uint8_t>(8);
    s.reserved_55 = pat<std::uint8_t>(9);
    s.crc = pat<std::uint32_t>(10);
    s.reserved_60 = pat<std::uint8_t>(11);
    s.reserved_61 = pat<std::uint8_t>(12);
    s.priority = pat<std::uint8_t>(13);
    s.reserved_63 = pat<std::uint8_t>(14);
    s.pkt_data_length = static_cast<std::uint32_t>(p[0].size());
    s.pkt_data = span_of(p[0]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.dir, s.reserved_43, s.source_adr, s.dest_adr, s.transfer_type, s.state, s.ack_nack,
                    s.reserved_55, s.crc, s.reserved_60, s.reserved_61, s.priority, s.reserved_63,
                    s.pkt_data_length);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.pkt_data_length);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.pkt_data);
  }
};

}  // namespace

BLFX_VARIABLE_TESTS(MostPkt2, pkt2_case)
BLFX_VARIABLE_TESTS(MostAllocTab, alloc_tab_case)
BLFX_VARIABLE_TESTS(Most150Message, message150_case)
BLFX_VARIABLE_TESTS(Most150Pkt, pkt150_case)
BLFX_VARIABLE_TESTS(MostEthernetPkt, ethernet_pkt_case)
BLFX_VARIABLE_TESTS(Most150MessageFragment, message150_fragment_case)
BLFX_VARIABLE_TESTS(Most150PktFragment, pkt150_fragment_case)
BLFX_VARIABLE_TESTS(MostEthernetPktFragment, ethernet_pkt_fragment_case)
BLFX_VARIABLE_TESTS(Most150AllocTab, alloc_tab150_case)
BLFX_VARIABLE_TESTS(Most50Message, message50_case)
BLFX_VARIABLE_TESTS(Most50Pkt, pkt50_case)

BLFX_VARIABLE_GAP_TEST(MostPkt2, pkt2_case)
BLFX_VARIABLE_GAP_TEST(MostAllocTab, alloc_tab_case)
BLFX_VARIABLE_GAP_TEST(Most150Message, message150_case)
BLFX_VARIABLE_GAP_TEST(Most150Pkt, pkt150_case)
BLFX_VARIABLE_GAP_TEST(MostEthernetPkt, ethernet_pkt_case)
BLFX_VARIABLE_GAP_TEST(Most150MessageFragment, message150_fragment_case)
BLFX_VARIABLE_GAP_TEST(Most150PktFragment, pkt150_fragment_case)
BLFX_VARIABLE_GAP_TEST(MostEthernetPktFragment, ethernet_pkt_fragment_case)
BLFX_VARIABLE_GAP_TEST(Most150AllocTab, alloc_tab150_case)
BLFX_VARIABLE_GAP_TEST(Most50Message, message50_case)
BLFX_VARIABLE_GAP_TEST(Most50Pkt, pkt50_case)

namespace {

// ---------------------------------------------------------------------------
// Stated maxima (format-notes §12.5): a part of `max` bytes decodes with no
// flag; one of max + 1 is still written (the encode is the hand image), and
// decodes flagged exceeds_documented_max with the part whole and its length
// member as found.
template <class C>
void check_stated_max(std::size_t max) {
  for (const std::size_t n : {max, max + 1}) {
    const auto parts = make_parts({n});
    const auto bytes = encode(C::value(parts));
    EXPECT_EQ(bytes, var_image<C>(parts)) << n;
    const auto d = decode_ok<typename C::type>(bytes);
    EXPECT_EQ(blfx::has(d.anomalies, object_flags::exceeds_documented_max), n > max) << n;
    EXPECT_EQ(parts_of<C>(d), want_parts<C>(parts)) << n;
    auto length = C::lengths(d);
    ASSERT_TRUE(std::get<0>(length).has_value()) << n;
    EXPECT_EQ(std::uint64_t{*std::get<0>(length)}, n) << n;
  }
}

}  // namespace

// "Length of variable data in bytes (1014 max)" (MOST §3.7).
TEST(MostPkt2, PacketDataAbove1014Flagged) { check_stated_max<pkt2_case>(1014); }
// "Length of variable data in bytes (6…51)" (MOST §3.18): only the maximum.
TEST(Most150Message, MessageAbove51Flagged) { check_stated_max<message150_case>(51); }
// "(1524 max)" (MOST §3.19).
TEST(Most150Pkt, PacketDataAbove1524Flagged) { check_stated_max<pkt150_case>(1524); }
// "(1506 max)" (MOST §3.20).
TEST(MostEthernetPkt, PacketDataAbove1506Flagged) { check_stated_max<ethernet_pkt_case>(1506); }
// "Number of bytes stored in mFirstData (1524 max)" (MOST §3.21 to §3.23).
TEST(Most150MessageFragment, FirstDataAbove1524Flagged) { check_stated_max<message150_fragment_case>(1524); }
TEST(Most150PktFragment, FirstDataAbove1524Flagged) { check_stated_max<pkt150_fragment_case>(1524); }
TEST(MostEthernetPktFragment, FirstDataAbove1524Flagged) { check_stated_max<ethernet_pkt_fragment_case>(1524); }
// "Length of variable data in bytes (5…17)" (MOST §3.26): only the maximum.
TEST(Most50Message, MessageAbove17Flagged) { check_stated_max<message50_case>(17); }
// "(1014 max)" (MOST §3.27).
TEST(Most50Pkt, PacketDataAbove1014Flagged) { check_stated_max<pkt50_case>(1014); }

// Below the stated minimum of types 76 (6) and 84 (5) nothing is flagged:
// no flag says "below its minimum", and the part is delivered as it is.
TEST(Most150Message, MessageBelowMinimumNotFlagged) {
  for (const std::size_t n : {std::size_t{0}, std::size_t{5}}) {
    const auto d = decode_ok<blfx::most150_message>(var_image<message150_case>(make_parts({n})));
    EXPECT_EQ(d.anomalies, object_flags::none) << n;
  }
  const auto d = decode_ok<blfx::most50_message>(var_image<message50_case>(make_parts({4})));
  EXPECT_EQ(d.anomalies, object_flags::none);
}

// Type 69 states no maximum and no record size ("usually 60 bytes", MOST
// §3.16): any table length is unflagged.
TEST(MostAllocTab, AnyTableLengthUnflagged) {
  for (const std::size_t n : {std::size_t{0}, std::size_t{1}, std::size_t{60}, std::size_t{61}, std::size_t{5000}}) {
    const auto d = decode_ok<blfx::most_alloc_tab>(var_image<alloc_tab_case>(make_parts({n})));
    EXPECT_EQ(d.anomalies, object_flags::none) << n;
  }
}

// Type 83's length "must be a multiple of 4" (MOST §3.25): table data that is
// not a whole number of 4-byte records decodes flagged malformed, its bytes
// whole and its length member as found, and such a struct is still written.
TEST(Most150AllocTab, TableDataNotWholeRecordsMalformed) {
  for (std::size_t n = 0; n <= 13; ++n) {
    const auto parts = make_parts({n});
    const auto bytes = encode(alloc_tab150_case::value(parts));
    EXPECT_EQ(bytes, var_image<alloc_tab150_case>(parts)) << n;
    const auto d = decode_ok<blfx::most150_alloc_tab>(bytes);
    EXPECT_EQ(d.anomalies, n % 4 == 0 ? object_flags::none : object_flags::malformed) << n;
    ASSERT_TRUE(d.table_data.has_value()) << n;
    EXPECT_EQ(d.table_data->size(), n);
    EXPECT_EQ(d.length, std::optional<std::uint16_t>{static_cast<std::uint16_t>(n)});
  }
}

namespace {

// Types 78 and 81 hold their 48-bit MAC addresses in u64 members (MOST
// §3.20, §3.23): held raw, all 8 bytes, the 2 above the 48 bits included, and
// written back as they were (format-notes §12.5).
template <class C>
void check_mac_raw() {
  const auto parts = make_parts({3});
  auto bytes = var_image<C>(parts);
  put(bytes, 48, 0x8877665544332211u, 8);
  put(bytes, 56, 0xFFEEDDCCBBAA0099u, 8);
  const auto d = decode_ok<typename C::type>(bytes);
  EXPECT_EQ(d.source_mac_adr, std::optional<std::uint64_t>{0x8877665544332211u});
  EXPECT_EQ(d.dest_mac_adr, std::optional<std::uint64_t>{0xFFEEDDCCBBAA0099u});
  EXPECT_EQ(d.anomalies, object_flags::none);
  EXPECT_EQ(encode(d), bytes);
}

}  // namespace

TEST(MostEthernetPkt, MacAddressesRawU64) { check_mac_raw<ethernet_pkt_case>(); }
TEST(MostEthernetPktFragment, MacAddressesRawU64) { check_mac_raw<ethernet_pkt_fragment_case>(); }

// ---------------------------------------------------------------------------
// Type 32 (MOST §3.6: "never and should never be used") has no typed struct:
// visit() hands it over as the object_view itself, not flagged (no typed
// decode was tried), and it is written and read back as its bytes, followed
// by osz mod 4 zero pad bytes, as its type number calls for (format-notes
// §7, §12.5): a 69-byte object (its 64-byte fixed part and 5 data bytes, the
// length at 56) is followed by one pad byte, and the next object starts
// right after it.
TEST(MostPkt, Type32Opaque) {
  auto pkt = blfx::test::make_object(32, 69, 7);
  put(pkt, 56, 5, 4);
  for (std::size_t i = 60; i < 64; ++i) {
    pkt[i] = std::byte{0};  // the 32-bit pointer slot
  }
  const auto next = blfx::test::make_object(1, 48, 9);
  const auto flags = blfx::visit(view_of(pkt), [](const auto& x) -> std::optional<object_flags> {
    if constexpr (std::is_same_v<std::decay_t<decltype(x)>, blfx::object_view>) {
      return x.anomalies();
    } else {
      return std::nullopt;
    }
  });
  ASSERT_TRUE(flags.has_value());
  EXPECT_EQ(*flags, object_flags::none);
  blfx::writer_options o;
  o.compression_level = 0;
  auto sw = blfx::test::make_sink_writer(o);
  ASSERT_TRUE(blfx::test::write_bytes(*sw, pkt).has_value());
  ASSERT_TRUE(blfx::test::write_bytes(*sw, next).has_value());
  ASSERT_TRUE(sw->close().has_value());
  const auto& file = sw.bytes();
  // 144-byte file header, a 32-byte stored container header, then the
  // objects: 69 bytes, one pad byte, then the next object's "LOBJ".
  constexpr std::size_t at = 144 + 32;
  ASSERT_GE(file.size(), at + 69 + 1 + 48);
  EXPECT_EQ(std::vector<std::byte>(file.begin() + at, file.begin() + at + 69), pkt);
  EXPECT_EQ(file[at + 69], std::byte{0});
  EXPECT_EQ(std::vector<std::byte>(file.begin() + at + 70, file.begin() + at + 70 + 48), next);
  auto r = blfx::reader::open(blfx::make_memory_source(file));
  ASSERT_TRUE(r.has_value()) << r.error().message;
  auto first = r.value().next();
  ASSERT_TRUE(first.has_value() && first.value().has_value());
  EXPECT_EQ(bytes_of(first.value()->bytes()), pkt);
  EXPECT_FALSE(blfx::has(first.value()->anomalies(), object_flags::padding_anomaly));
  auto second = r.value().next();
  ASSERT_TRUE(second.has_value() && second.value().has_value());
  EXPECT_EQ(bytes_of(second.value()->bytes()), next);
}
