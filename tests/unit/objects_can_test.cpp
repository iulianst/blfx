// The fixed-size CAN objects (types 1 to 5, 31, 44, 73, 74, 86, 129;
// CAN_and_General §3.2.1, §3.3, §3.5, §3.6, §3.8 to §3.13, §3.20) through the
// public API: typed encode against byte images written here by hand from the
// measured offsets (docs/format-notes.md §12.1), decode of those images,
// short objects cut at every member boundary, byte identity of a decode then
// encode at every object size (format-notes §11's trailing rule: tail
// padding and short objects kept, interior gaps zero), in-place encoding,
// and round trips through the writer and the reader.
//
// In every image member k (1 = the first member after the header) holds the
// bytes 0x10*k, 0x10*k + 1, ... so a member read at a wrong offset or width
// shows. The offsets below are written from the format notes, not taken
// from blfx's layout tables.
#include "writer_helpers.hpp"

#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/objects/can.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>
#include <blfx/visit.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using blfx::object_flags;

// The header values every image carries (a version-1 header): flags 2,
// client index 0x0102, object version 0x0304, timestamp 0x1122334455667788.
constexpr std::uint32_t hdr_flags = 2;
constexpr std::uint16_t hdr_client = 0x0102;
constexpr std::uint16_t hdr_version = 0x0304;
constexpr std::uint64_t hdr_timestamp = 0x1122334455667788;

void put(std::vector<std::byte>& v, std::size_t at, std::uint64_t value, std::size_t width) {
  for (std::size_t i = 0; i < width; ++i) {
    v.at(at + i) = static_cast<std::byte>((value >> (8 * i)) & 0xFF);
  }
}

// A member's offset and width in the image.
struct member_spec {
  std::size_t offset;
  std::size_t width;
};

// The object of `type` and `size` bytes: its header, then member k's
// pattern bytes at members[k - 1].
std::vector<std::byte> image(std::uint32_t type, std::size_t size, const std::vector<member_spec>& members) {
  std::vector<std::byte> v(size, std::byte{0});
  put(v, 0, 0x4A424F4C, 4);  // "LOBJ"
  put(v, 4, 32, 2);
  put(v, 6, 1, 2);
  put(v, 8, size, 4);
  put(v, 12, type, 4);
  put(v, 16, hdr_flags, 4);
  put(v, 20, hdr_client, 2);
  put(v, 22, hdr_version, 2);
  put(v, 24, hdr_timestamp, 8);
  for (std::size_t k = 1; k <= members.size(); ++k) {
    const member_spec& m = members[k - 1];
    for (std::size_t i = 0; i < m.width; ++i) {
      v.at(m.offset + i) = static_cast<std::byte>(0x10 * k + i);
    }
  }
  return v;
}

// `v` cut to `n` bytes, its size field saying n.
std::vector<std::byte> cut(std::vector<std::byte> v, std::size_t n) {
  v.resize(n);
  put(v, 8, n, 4);
  return v;
}

// Member k's pattern as a little-endian value of type T.
template <class T>
T pat(unsigned k) {
  std::uint64_t v = 0;
  for (unsigned i = 0; i < sizeof(T); ++i) {
    v |= std::uint64_t{(0x10 * k + i) & 0xFF} << (8 * i);
  }
  return static_cast<T>(v);
}

template <std::size_t N>
std::array<std::byte, N> pat_bytes(unsigned k) {
  std::array<std::byte, N> a{};
  for (std::size_t i = 0; i < N; ++i) {
    a[i] = static_cast<std::byte>(0x10 * k + i);
  }
  return a;
}

blfx::object_header header_value() {
  blfx::object_header h;
  h.flags = hdr_flags;
  h.client_index_or_static_size = hdr_client;
  h.object_version = hdr_version;
  h.timestamp = hdr_timestamp;
  return h;
}

blfx::object_view view_of(const std::vector<std::byte>& bytes) {
  auto v = blfx::object_view::from_bytes(bytes);
  if (!v) {
    throw std::runtime_error(v.error().message);
  }
  return v.value();
}

std::vector<std::byte> bytes_of(std::span<const std::byte> s) { return {s.begin(), s.end()}; }

// The encoder's output, written into a buffer filled with 0xFF first, so a
// byte the encoder should zero (a gap, an absent member, the widening) and
// leaves alone shows.
template <class T>
std::vector<std::byte> encode(const T& s) {
  auto size = s.encoded_size(blfx::encode_options{});
  if (!size) {
    throw std::runtime_error(size.error().message);
  }
  std::vector<std::byte> out(static_cast<std::size_t>(size.value()), std::byte{0xFF});
  auto e = s.encode_to(out, blfx::encode_options{});
  if (!e) {
    throw std::runtime_error(e.error().message);
  }
  return out;
}

template <class T>
T decode_ok(const std::vector<std::byte>& bytes) {
  auto d = blfx::decode<T>(view_of(bytes));
  if (!d) {
    throw std::runtime_error(d.error().message);
  }
  return std::move(d).value();
}

// The same, from `bytes` inside a larger buffer.
template <class T>
T decode_span(std::span<const std::byte> bytes) {
  auto v = blfx::object_view::from_bytes(bytes);
  if (!v) {
    throw std::runtime_error(v.error().message);
  }
  auto d = blfx::decode<T>(v.value());
  if (!d) {
    throw std::runtime_error(d.error().message);
  }
  return std::move(d).value();
}

template <class Tuple>
std::vector<bool> presence(const Tuple& t) {
  return std::apply([](const auto&... m) { return std::vector<bool>{m.has_value()...}; }, t);
}

// ---------------------------------------------------------------------------
// One case per type: its number, structure size, member offsets and widths
// (by hand, format-notes §12.1), the struct holding each member's pattern,
// and the struct's members as a tuple in order.

struct can_message_case {
  using type = blfx::can_message;
  static constexpr std::uint32_t number = 1;
  static constexpr std::size_t size = 48;
  static std::vector<member_spec> members() { return {{32, 2}, {34, 1}, {35, 1}, {36, 4}, {40, 8}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.flags = pat<std::uint8_t>(2);
    s.dlc = pat<std::uint8_t>(3);
    s.id = pat<std::uint32_t>(4);
    s.data = pat_bytes<8>(5);
    return s;
  }
  template <class S>
  static auto tie(S& s) { return std::tie(s.channel, s.flags, s.dlc, s.id, s.data); }
};

struct can_error_frame_case {
  using type = blfx::can_error_frame;
  static constexpr std::uint32_t number = 2;
  static constexpr std::size_t size = 40;
  static std::vector<member_spec> members() { return {{32, 2}, {34, 2}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.length = pat<std::uint16_t>(2);
    return s;
  }
  template <class S>
  static auto tie(S& s) { return std::tie(s.channel, s.length); }
};

struct can_overload_frame_case {
  using type = blfx::can_overload_frame;
  static constexpr std::uint32_t number = 3;
  static constexpr std::size_t size = 40;
  static std::vector<member_spec> members() { return {{32, 2}, {34, 2}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.dummy = pat<std::uint16_t>(2);
    return s;
  }
  template <class S>
  static auto tie(S& s) { return std::tie(s.channel, s.dummy); }
};

struct can_driver_statistic_case {
  using type = blfx::can_driver_statistic;
  static constexpr std::uint32_t number = 4;
  static constexpr std::size_t size = 64;
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 2}, {36, 4}, {40, 4}, {44, 4}, {48, 4}, {52, 4}, {56, 4}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.bus_load = pat<std::uint16_t>(2);
    s.standard_data_frames = pat<std::uint32_t>(3);
    s.extended_data_frames = pat<std::uint32_t>(4);
    s.standard_remote_frames = pat<std::uint32_t>(5);
    s.extended_remote_frames = pat<std::uint32_t>(6);
    s.error_frames = pat<std::uint32_t>(7);
    s.overload_frames = pat<std::uint32_t>(8);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.bus_load, s.standard_data_frames, s.extended_data_frames, s.standard_remote_frames,
                    s.extended_remote_frames, s.error_frames, s.overload_frames);
  }
};

struct app_trigger_case {
  using type = blfx::app_trigger;
  static constexpr std::uint32_t number = 5;
  static constexpr std::size_t size = 56;
  static std::vector<member_spec> members() { return {{32, 8}, {40, 8}, {48, 2}, {50, 2}, {52, 4}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.pre_trigger_time = pat<std::uint64_t>(1);
    s.post_trigger_time = pat<std::uint64_t>(2);
    s.channel = pat<std::uint16_t>(3);
    s.flags = pat<std::uint16_t>(4);
    s.app_secific2 = pat<std::uint32_t>(5);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.pre_trigger_time, s.post_trigger_time, s.channel, s.flags, s.app_secific2);
  }
};

struct can_driver_error_case {
  using type = blfx::can_driver_error;
  static constexpr std::uint32_t number = 31;
  static constexpr std::size_t size = 40;
  static std::vector<member_spec> members() { return {{32, 2}, {34, 1}, {35, 1}, {36, 4}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.tx_errors = pat<std::uint8_t>(2);
    s.rx_errors = pat<std::uint8_t>(3);
    s.error_code = pat<std::uint32_t>(4);
    return s;
  }
  template <class S>
  static auto tie(S& s) { return std::tie(s.channel, s.tx_errors, s.rx_errors, s.error_code); }
};

struct can_driver_hw_sync_case {
  using type = blfx::can_driver_hw_sync;
  static constexpr std::uint32_t number = 44;
  static constexpr std::size_t size = 40;
  static std::vector<member_spec> members() { return {{32, 2}, {34, 1}, {35, 1}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.flags = pat<std::uint8_t>(2);
    s.dummy = pat<std::uint8_t>(3);
    return s;
  }
  template <class S>
  static auto tie(S& s) { return std::tie(s.channel, s.flags, s.dummy); }
};

struct can_error_frame_ext_case {
  using type = blfx::can_error_frame_ext;
  static constexpr std::uint32_t number = 73;
  static constexpr std::size_t size = 64;
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 2}, {36, 4}, {40, 1}, {41, 1}, {42, 1}, {43, 1}, {44, 4}, {48, 4}, {52, 2}, {54, 2}, {56, 8}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.length = pat<std::uint16_t>(2);
    s.flags = pat<std::uint32_t>(3);
    s.ecc = pat<std::uint8_t>(4);
    s.position = pat<std::uint8_t>(5);
    s.dlc = pat<std::uint8_t>(6);
    s.reserved1 = pat<std::uint8_t>(7);
    s.frame_length_in_ns = pat<std::uint32_t>(8);
    s.id = pat<std::uint32_t>(9);
    s.flags_ext = pat<std::uint16_t>(10);
    s.reserved2 = pat<std::uint16_t>(11);
    s.data = pat_bytes<8>(12);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.length, s.flags, s.ecc, s.position, s.dlc, s.reserved1, s.frame_length_in_ns, s.id,
                    s.flags_ext, s.reserved2, s.data);
  }
};

struct can_driver_error_ext_case {
  using type = blfx::can_driver_error_ext;
  static constexpr std::uint32_t number = 74;
  static constexpr std::size_t size = 64;
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 1}, {35, 1}, {36, 4}, {40, 4}, {44, 1}, {45, 1}, {46, 2}, {48, 16}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.tx_errors = pat<std::uint8_t>(2);
    s.rx_errors = pat<std::uint8_t>(3);
    s.error_code = pat<std::uint32_t>(4);
    s.flags = pat<std::uint32_t>(5);
    s.state = pat<std::uint8_t>(6);
    s.reserved1 = pat<std::uint8_t>(7);
    s.reserved2 = pat<std::uint16_t>(8);
    // Member 9's bytes 0x90..0x9F as four little-endian u32.
    s.reserved3 = std::array<std::uint32_t, 4>{0x93929190u, 0x97969594u, 0x9B9A9998u, 0x9F9E9D9Cu};
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.tx_errors, s.rx_errors, s.error_code, s.flags, s.state, s.reserved1, s.reserved2,
                    s.reserved3);
  }
};

struct can_message2_case {
  using type = blfx::can_message2;
  static constexpr std::uint32_t number = 86;
  static constexpr std::size_t size = 56;
  static std::vector<member_spec> members() {
    return {{32, 2}, {34, 1}, {35, 1}, {36, 4}, {40, 8}, {48, 4}, {52, 1}, {53, 1}, {54, 2}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.flags = pat<std::uint8_t>(2);
    s.dlc = pat<std::uint8_t>(3);
    s.id = pat<std::uint32_t>(4);
    s.data = pat_bytes<8>(5);
    s.frame_length = pat<std::uint32_t>(6);
    s.bit_count = pat<std::uint8_t>(7);
    s.reserved1 = pat<std::uint8_t>(8);
    s.reserved2 = pat<std::uint16_t>(9);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.flags, s.dlc, s.id, s.data, s.frame_length, s.bit_count, s.reserved1, s.reserved2);
  }
};

struct can_settings_changed_case {
  using type = blfx::can_settings_changed;
  static constexpr std::uint32_t number = 129;
  static constexpr std::size_t size = 48;
  // 35 is an alignment gap; the bit timings are one 8-byte member at 36.
  static std::vector<member_spec> members() { return {{32, 2}, {34, 1}, {36, 8}}; }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint16_t>(1);
    s.change_type = pat<std::uint8_t>(2);
    // Member 3's bytes 0x30..0x37: arbitration timing first, then data.
    s.bit_timings = blfx::can_fd_ext_frame_data{0x33323130u, 0x37363534u};
    return s;
  }
  template <class S>
  static auto tie(S& s) { return std::tie(s.channel, s.change_type, s.bit_timings); }
};

// ---------------------------------------------------------------------------

template <class C>
void expect_header(const blfx::object_header& h, std::size_t size) {
  EXPECT_EQ(h.signature, 0x4A424F4Cu);
  EXPECT_EQ(h.header_size, 32u);
  EXPECT_EQ(h.header_version, 1u);
  EXPECT_EQ(h.object_size, size);
  EXPECT_EQ(h.object_type_raw, C::number);
  EXPECT_EQ(h.flags, hdr_flags);
  EXPECT_EQ(h.client_index_or_static_size, hdr_client);
  EXPECT_EQ(h.object_version, hdr_version);
  EXPECT_EQ(h.timestamp, hdr_timestamp);
}

// Where member k ends (k = 0: the header's end, 32).
template <class C>
std::size_t end_of(std::size_t k) {
  if (k == 0) {
    return 32;
  }
  const member_spec m = C::members()[k - 1];
  return m.offset + m.width;
}

// (a) The struct with distinct member values encodes to the hand image: the
// whole structure, tail padding and gaps zero.
template <class C>
void check_encode() {
  EXPECT_EQ(static_cast<std::uint32_t>(C::type::type), C::number);
  EXPECT_EQ(C::type::disk_fixed_size, C::size);
  EXPECT_EQ(encode(C::value()), image(C::number, C::size, C::members()));
}

// (b) The hand image decodes to every member's value, its tail padding (zero
// in the image) as trailing, no anomaly, and re-encodes to itself.
template <class C>
void check_decode() {
  const auto bytes = image(C::number, C::size, C::members());
  const auto s = decode_ok<typename C::type>(bytes);
  expect_header<C>(s.header, C::size);
  const auto expected = C::value();
  EXPECT_TRUE(C::tie(s) == C::tie(expected));
  EXPECT_EQ(presence(C::tie(s)), std::vector<bool>(C::members().size(), true));
  const std::size_t last_end = end_of<C>(C::members().size());
  EXPECT_EQ(s.trailing.size(), C::size - last_end);
  EXPECT_EQ(bytes_of(s.trailing), std::vector<std::byte>(C::size - last_end, std::byte{0}));
  EXPECT_EQ(s.anomalies, object_flags::none);
  EXPECT_EQ(encode(s), bytes);
}

// (c) The image cut at each member's start: that member and the later ones
// absent, the earlier ones present with their values, and the bytes from the
// previous member's end to the cut as trailing; cut one byte short of a
// member's end: that member absent, its first bytes trailing. Every cut
// object is flagged fixed_part_short. Cut at the header's end: none present.
template <class C>
void check_truncation() {
  const auto full = image(C::number, C::size, C::members());
  const auto ms = C::members();
  const auto expected = C::value();
  const auto expected_presence = [&](std::size_t present) {
    std::vector<bool> p(ms.size(), false);
    for (std::size_t j = 0; j < present; ++j) {
      p[j] = true;
    }
    return p;
  };
  for (std::size_t k = 0; k < ms.size(); ++k) {
    const auto at_start = cut(full, ms[k].offset);
    const auto s = decode_ok<typename C::type>(at_start);
    EXPECT_EQ(presence(C::tie(s)), expected_presence(k)) << "cut at " << ms[k].offset;
    EXPECT_EQ(s.trailing.size(), ms[k].offset - end_of<C>(k)) << "cut at " << ms[k].offset;
    EXPECT_TRUE(blfx::has(s.anomalies, object_flags::fixed_part_short)) << "cut at " << ms[k].offset;
    if (ms[k].width > 1) {
      const std::size_t n = ms[k].offset + ms[k].width - 1;
      const auto t = decode_ok<typename C::type>(cut(full, n));
      EXPECT_EQ(presence(C::tie(t)), expected_presence(k)) << "cut at " << n;
      EXPECT_EQ(t.trailing.size(), n - end_of<C>(k)) << "cut at " << n;
    }
  }
  // The earlier members keep their values in a cut object: the last
  // member's start.
  const auto last = decode_ok<typename C::type>(cut(full, ms.back().offset));
  auto want = expected;
  std::get<std::tuple_size_v<decltype(C::tie(want))> - 1>(C::tie(want)).reset();
  EXPECT_TRUE(C::tie(last) == C::tie(want));
  const auto header_only = decode_ok<typename C::type>(cut(full, 32));
  EXPECT_EQ(presence(C::tie(header_only)), expected_presence(0));
  EXPECT_TRUE(header_only.trailing.empty());
}

// (d) Byte identity at every size from 0 to the structure's size plus 8,
// every byte after the base header non-zero. The expected image is worked
// from the rule (format-notes §11), with the member table above: below 16
// bytes there is no object, below 32 no typed form; from 32 on the decode
// then encode gives the input back, except that a byte in no member that
// lies before a present member (an interior alignment gap: only type 129's
// byte 35) comes back as zero. The members present are those the object
// holds whole, trailing runs from the last present member's end, and an
// object shorter than its structure is flagged fixed_part_short.
template <class C>
void check_every_size() {
  const auto ms = C::members();
  for (std::size_t osz = 0; osz <= C::size + 8; ++osz) {
    std::vector<std::byte> in(osz);
    for (std::size_t i = 0; i < osz; ++i) {
      in[i] = static_cast<std::byte>(0x80 | ((i * 37 + 11) & 0x7F));
    }
    if (osz >= 16) {
      put(in, 0, 0x4A424F4C, 4);
      put(in, 4, 32, 2);
      put(in, 6, 1, 2);
      put(in, 8, osz, 4);
      put(in, 12, C::number, 4);
    }
    auto v = blfx::object_view::from_bytes(in);
    if (osz < 16) {
      EXPECT_FALSE(v.has_value()) << osz;
      continue;
    }
    ASSERT_TRUE(v.has_value()) << osz;
    auto d = blfx::decode<typename C::type>(v.value());
    if (osz < 32) {
      ASSERT_FALSE(d.has_value()) << osz;
      EXPECT_EQ(d.error().code, blfx::errc::corrupt_object) << osz;
      continue;
    }
    ASSERT_TRUE(d.has_value()) << osz;
    const auto& s = d.value();
    std::vector<bool> want_present;
    std::size_t last_end = 32;
    for (const member_spec& m : ms) {
      const bool held = m.offset + m.width <= osz;
      want_present.push_back(held);
      if (held) {
        last_end = m.offset + m.width;
      }
    }
    EXPECT_EQ(presence(C::tie(s)), want_present) << osz;
    EXPECT_EQ(s.trailing.size(), osz - last_end) << osz;
    EXPECT_EQ(blfx::has(s.anomalies, object_flags::fixed_part_short), osz < C::size) << osz;
    auto want = in;
    for (std::size_t g = 32; g < last_end; ++g) {
      bool in_member = false;
      for (const member_spec& m : ms) {
        in_member = in_member || (g >= m.offset && g < m.offset + m.width);
      }
      if (!in_member) {
        want[g] = std::byte{0};
      }
    }
    EXPECT_EQ(encode(s), want) << osz;
  }
}

// (e) Written twice through the writer at compression levels 0 and 6, read
// back through the reader: each object is the hand image and decodes to the
// struct's values.
template <class C>
void check_roundtrip() {
  const auto expected_bytes = image(C::number, C::size, C::members());
  for (int level : {0, 6}) {
    blfx::writer_options o;
    o.compression_level = level;
    auto sw = blfx::test::make_sink_writer(o);
    for (int i = 0; i < 2; ++i) {
      auto w = sw->write(C::value());
      ASSERT_TRUE(w.has_value()) << w.error().message;
    }
    ASSERT_TRUE(sw->close().has_value());
    auto r = blfx::reader::open(blfx::make_memory_source(sw.bytes()));
    ASSERT_TRUE(r.has_value()) << r.error().message;
    for (int i = 0; i < 2; ++i) {
      auto n = r.value().next();
      ASSERT_TRUE(n.has_value() && n.value().has_value()) << "level " << level;
      EXPECT_EQ(bytes_of(n.value()->bytes()), expected_bytes) << "level " << level;
      auto d = blfx::decode<typename C::type>(*n.value());
      ASSERT_TRUE(d.has_value());
      const auto want = C::value();
      EXPECT_TRUE(C::tie(d.value()) == C::tie(want));
    }
    auto end = r.value().next();
    ASSERT_TRUE(end.has_value());
    EXPECT_FALSE(end.value().has_value());
  }
}

// visit() hands the object to the visitor as this case's struct.
template <class C>
void check_visit() {
  const auto bytes = image(C::number, C::size, C::members());
  const bool typed = blfx::visit(view_of(bytes), [](const auto& x) -> bool {
    return std::is_same_v<std::decay_t<decltype(x)>, typename C::type>;
  });
  EXPECT_TRUE(typed);
}

#define BLFX_CAN_FIXED_TESTS(Suite, Case)                                  \
  TEST(Suite, EncodeMatchesHandImage) { check_encode<Case>(); }            \
  TEST(Suite, DecodeHandImage) { check_decode<Case>(); }                   \
  TEST(Suite, TruncatedAtEachMemberBoundary) { check_truncation<Case>(); } \
  TEST(Suite, ByteIdentityAtEverySize) { check_every_size<Case>(); }       \
  TEST(Suite, VisitTyped) { check_visit<Case>(); }                         \
  TEST(RoundTrip, Suite) { check_roundtrip<Case>(); }

BLFX_CAN_FIXED_TESTS(CanMessage, can_message_case)
BLFX_CAN_FIXED_TESTS(CanErrorFrame, can_error_frame_case)
BLFX_CAN_FIXED_TESTS(CanOverloadFrame, can_overload_frame_case)
BLFX_CAN_FIXED_TESTS(CanDriverStatistic, can_driver_statistic_case)
BLFX_CAN_FIXED_TESTS(AppTrigger, app_trigger_case)
BLFX_CAN_FIXED_TESTS(CanDriverError, can_driver_error_case)
BLFX_CAN_FIXED_TESTS(CanDriverHwSync, can_driver_hw_sync_case)
BLFX_CAN_FIXED_TESTS(CanErrorFrameExt, can_error_frame_ext_case)
BLFX_CAN_FIXED_TESTS(CanDriverErrorExt, can_driver_error_ext_case)
BLFX_CAN_FIXED_TESTS(CanMessage2, can_message2_case)
BLFX_CAN_FIXED_TESTS(CanSettingsChanged, can_settings_changed_case)

// ---------------------------------------------------------------------------
// Per-type rules.

// A DLC of 15 is a file value: it is kept as stored, the data member stays
// its 8 bytes, and valid_data() gives min(DLC, 8) of them.
TEST(CanMessage, Dlc15ValidData8) {
  auto bytes = image(1, 48, can_message_case::members());
  put(bytes, 35, 15, 1);
  const auto s = decode_ok<blfx::can_message>(bytes);
  ASSERT_EQ(s.dlc, std::optional<std::uint8_t>{15});
  ASSERT_TRUE(s.data.has_value());
  EXPECT_EQ(s.valid_data().size(), 8u);
  EXPECT_EQ(s.valid_data().data(), s.data->data());
  EXPECT_EQ(encode(s), bytes);
  auto three = s;
  three.dlc = 3;
  EXPECT_EQ(three.valid_data().size(), 3u);
  auto none = s;
  none.data.reset();
  EXPECT_TRUE(none.valid_data().empty());

  auto bytes2 = image(86, 56, can_message2_case::members());
  put(bytes2, 35, 15, 1);
  const auto m2 = decode_ok<blfx::can_message2>(bytes2);
  EXPECT_EQ(m2.dlc, std::optional<std::uint8_t>{15});
  EXPECT_EQ(m2.valid_data().size(), 8u);
  EXPECT_EQ(encode(m2), bytes2);
}

// valid_data() points into the struct, so it is not offered on a temporary.
template <class T>
concept valid_data_on_rvalue = requires { std::declval<const T>().valid_data(); };
template <class T>
concept valid_data_on_lvalue = requires(const T& t) { t.valid_data(); };
static_assert(!valid_data_on_rvalue<blfx::can_message>);
static_assert(!valid_data_on_rvalue<blfx::can_message2>);
static_assert(valid_data_on_lvalue<blfx::can_message> && valid_data_on_lvalue<blfx::can_message2>);

// An object of a typed CAN type shorter than its 32-byte header (16 and 31
// bytes) has no typed form: decode<T> fails with corrupt_object and visit()
// passes the view on, flagged typed_unavailable and typed_decode_failed.
TEST(CanMessage, ShorterThanHeaderOpaque) {
  for (std::size_t n : {std::size_t{16}, std::size_t{31}}) {
    const auto bytes = cut(image(1, 48, can_message_case::members()), n);
    auto d = blfx::decode<blfx::can_message>(view_of(bytes));
    ASSERT_FALSE(d.has_value());
    EXPECT_EQ(d.error().code, blfx::errc::corrupt_object);
    const auto flags = blfx::visit(view_of(bytes), [](const auto& x) -> std::optional<object_flags> {
      if constexpr (std::is_same_v<std::decay_t<decltype(x)>, blfx::object_view>) {
        return x.anomalies();
      } else {
        return std::nullopt;
      }
    });
    ASSERT_TRUE(flags.has_value()) << n;
    EXPECT_TRUE(blfx::has(*flags, object_flags::typed_unavailable)) << n;
    EXPECT_TRUE(blfx::has(*flags, object_flags::typed_decode_failed)) << n;
  }
}

// Each flag bit alone (CAN_and_General §3.1.1's bit table: RTR 7, WU 6,
// NERR 5, DIR 0-3), and the composing helper against the reference
// library's measured results for its composing line ((1,1,1,1) gives 0xE1;
// all arguments 0xFF give 0xEF).
TEST(CanMessage, FlagBits) {
  struct flag_case {
    std::uint8_t byte;
    bool rtr, wu, nerr;
    std::uint8_t dir;
  };
  const flag_case cases[] = {
      {0x80, true, false, false, 0}, {0x40, false, true, false, 0}, {0x20, false, false, true, 0},
      {0x01, false, false, false, 1}, {0x0F, false, false, false, 15}, {0x10, false, false, false, 0},
  };
  for (const flag_case& c : cases) {
    auto bytes = image(1, 48, can_message_case::members());
    put(bytes, 34, c.byte, 1);
    const auto s = decode_ok<blfx::can_message>(bytes);
    ASSERT_EQ(s.flags, std::optional<std::uint8_t>{c.byte});
    EXPECT_EQ(blfx::can_flag_rtr(*s.flags), c.rtr) << int{c.byte};
    EXPECT_EQ(blfx::can_flag_wu(*s.flags), c.wu) << int{c.byte};
    EXPECT_EQ(blfx::can_flag_nerr(*s.flags), c.nerr) << int{c.byte};
    EXPECT_EQ(blfx::can_flag_dir(*s.flags), c.dir) << int{c.byte};
  }
  EXPECT_EQ(blfx::can_flags(1, true, true, true), 0xE1);
  EXPECT_EQ(blfx::can_flags(0xFF, true, true, true), 0xEF);
  EXPECT_EQ(blfx::can_flags(1, true), 0x81);
  EXPECT_EQ(blfx::can_flags(0, false, true), 0x40);
  EXPECT_EQ(blfx::can_flags(0, false, false, true), 0x20);
}

// The trigger times are 8 bytes wide, at 32 and 40 (as measured; the
// document prints 4-byte members): values with their high halves set.
TEST(AppTrigger, U64Times) {
  auto bytes = image(5, 56, app_trigger_case::members());
  put(bytes, 32, 0x0123456789ABCDEFu, 8);
  put(bytes, 40, 0xFEDCBA9876543210u, 8);
  const auto s = decode_ok<blfx::app_trigger>(bytes);
  EXPECT_EQ(s.pre_trigger_time, std::optional<std::uint64_t>{0x0123456789ABCDEFu});
  EXPECT_EQ(s.post_trigger_time, std::optional<std::uint64_t>{0xFEDCBA9876543210u});
  EXPECT_EQ(s.channel, std::optional<std::uint16_t>{0x3130});
  EXPECT_EQ(encode(s), bytes);
}

// The change type's -1 ("invalid") is the 8-bit value 0xFF.
TEST(CanSettingsChanged, ChangeTypeInvalid) {
  EXPECT_EQ(blfx::can_settings_changed::change_type_invalid, 0xFF);
  auto bytes = image(129, 48, can_settings_changed_case::members());
  put(bytes, 34, 0xFF, 1);
  const auto s = decode_ok<blfx::can_settings_changed>(bytes);
  EXPECT_EQ(s.change_type, std::optional<std::uint8_t>{blfx::can_settings_changed::change_type_invalid});
}

// An object longer than its structure (a 57-byte type 86, as the reference
// library reads back): the byte past the structure is trailing and the
// re-encode gives the 57 bytes back.
TEST(CanMessage2, TrailingKeptAndReEncoded) {
  auto bytes = image(86, 57, can_message2_case::members());
  put(bytes, 56, 0xEE, 1);
  const auto s = decode_ok<blfx::can_message2>(bytes);
  ASSERT_EQ(s.trailing.size(), 1u);
  EXPECT_EQ(s.trailing[0], std::byte{0xEE});
  EXPECT_EQ(presence(can_message2_case::tie(s)), std::vector<bool>(9, true));
  EXPECT_EQ(encode(s), bytes);
}

// An older, shorter object (a 40-byte type 86): its members past 40 are
// absent, it is flagged fixed_part_short, and the encoder writes it back at
// its own 40 bytes, adding nothing.
TEST(CanMessage2, ShortObjectReEncodesAsIs) {
  const auto short40 = cut(image(86, 56, can_message2_case::members()), 40);
  const auto s = decode_ok<blfx::can_message2>(short40);
  EXPECT_FALSE(s.data.has_value());
  EXPECT_TRUE(s.id.has_value());
  EXPECT_TRUE(s.trailing.empty());
  EXPECT_TRUE(blfx::has(s.anomalies, object_flags::fixed_part_short));
  EXPECT_EQ(encode(s), short40);
}

// Non-zero bytes in the structure's tail padding (type 2: 36..39) are
// trailing: the re-encode writes them back.
TEST(CanErrorFrame, NonZeroTailPaddingKept) {
  auto bytes = image(2, 40, can_error_frame_case::members());
  for (std::size_t i = 36; i < 40; ++i) {
    put(bytes, i, 0xAA, 1);
  }
  const auto s = decode_ok<blfx::can_error_frame>(bytes);
  EXPECT_EQ(bytes_of(s.trailing), std::vector<std::byte>(4, std::byte{0xAA}));
  EXPECT_EQ(s.anomalies, object_flags::none);
  EXPECT_EQ(encode(s), bytes);
}

// A type 2 cut inside its tail padding (38 bytes): every member is present,
// 36..37 are trailing and the object is flagged fixed_part_short, so it is
// written back at 38 bytes. The same struct without the flag (as a struct
// built in code would be) is widened with zeros to the 40-byte structure.
TEST(CanErrorFrame, CutInsideTailPadding) {
  auto full = image(2, 40, can_error_frame_case::members());
  put(full, 36, 0xAA, 1);
  put(full, 37, 0xBB, 1);
  const auto bytes = cut(full, 38);
  const auto s = decode_ok<blfx::can_error_frame>(bytes);
  EXPECT_EQ(presence(can_error_frame_case::tie(s)), std::vector<bool>(2, true));
  EXPECT_EQ(s.trailing.size(), 2u);
  EXPECT_TRUE(blfx::has(s.anomalies, object_flags::fixed_part_short));
  EXPECT_EQ(encode(s), bytes);

  auto unflagged = s;
  unflagged.anomalies = object_flags::none;
  auto widened = bytes;
  widened.resize(40, std::byte{0});
  put(widened, 8, 40, 4);
  EXPECT_EQ(encode(unflagged), widened);
}

// Type 129: a non-zero byte in the alignment gap at 35 lies between two
// present members (change type at 34, bit timings at 36) and comes back as
// zero; non-zero tail padding (44..47) is trailing and comes back as found.
TEST(CanSettingsChanged, InteriorGapZeroedTailPaddingKept) {
  auto bytes = image(129, 48, can_settings_changed_case::members());
  put(bytes, 35, 0xAA, 1);
  for (std::size_t i = 44; i < 48; ++i) {
    put(bytes, i, 0xBB, 1);
  }
  const auto s = decode_ok<blfx::can_settings_changed>(bytes);
  EXPECT_EQ(bytes_of(s.trailing), std::vector<std::byte>(4, std::byte{0xBB}));
  EXPECT_EQ(s.change_type, std::optional<std::uint8_t>{0x20});
  auto expected = bytes;
  put(expected, 35, 0, 1);
  EXPECT_EQ(encode(s), expected);
}

// Type 129 cut at 40, inside the bit timings: the gap byte 35 is trailing
// (no present member follows it) and comes back as found.
TEST(CanSettingsChanged, GapByteKeptWhileBitTimingsAbsent) {
  auto full = image(129, 48, can_settings_changed_case::members());
  put(full, 35, 0xAA, 1);
  const auto bytes = cut(full, 40);
  const auto s = decode_ok<blfx::can_settings_changed>(bytes);
  EXPECT_FALSE(s.bit_timings.has_value());
  ASSERT_EQ(s.trailing.size(), 5u);
  EXPECT_EQ(s.trailing[0], std::byte{0xAA});
  EXPECT_EQ(encode(s), bytes);
}

// A struct built in code with its last members left absent (type 86 without
// its two reserved members) is written up to its last present member, the
// bit count at 52: 53 bytes, nothing invented.
TEST(CanMessage2, ConstructedWithoutLastMembersEncodesShort) {
  auto s = can_message2_case::value();
  s.reserved1.reset();
  s.reserved2.reset();
  const auto expected = cut(image(86, 56, can_message2_case::members()), 53);
  EXPECT_EQ(encode(s), expected);
}

// An absent member before a present one (type 1 without its flags), which
// no decode produces, is written as zero; the object keeps its full size.
TEST(CanMessage, AbsentMemberBeforePresentWrittenAsZero) {
  auto s = can_message_case::value();
  s.flags.reset();
  auto expected = image(1, 48, can_message_case::members());
  put(expected, 34, 0, 1);
  EXPECT_EQ(encode(s), expected);
}

// The absent members of a short struct are not written: they would land on
// the trailing bytes, which follow the last present member. A 40-byte type
// 86 given 16 trailing bytes encodes as its 40 bytes then those 16, which
// lie where the absent members belong (40..55): a reader reads them back as
// those members, with no trailing bytes left (format-notes §11).
TEST(CanMessage2, TrailingWrittenWhereAbsentMembersBelong) {
  const auto short40 = cut(image(86, 56, can_message2_case::members()), 40);
  auto s = decode_ok<blfx::can_message2>(short40);
  std::vector<std::byte> extra(16);
  for (std::size_t i = 0; i < extra.size(); ++i) {
    extra[i] = static_cast<std::byte>(0xC0 + i);
  }
  s.trailing = extra;
  auto expected = short40;
  expected.insert(expected.end(), extra.begin(), extra.end());
  put(expected, 8, 56, 4);
  const auto encoded = encode(s);
  EXPECT_EQ(encoded, expected);

  const auto r = decode_ok<blfx::can_message2>(encoded);
  EXPECT_EQ(r.data, (std::array<std::byte, 8>{std::byte{0xC0}, std::byte{0xC1}, std::byte{0xC2}, std::byte{0xC3},
                                               std::byte{0xC4}, std::byte{0xC5}, std::byte{0xC6}, std::byte{0xC7}}));
  EXPECT_EQ(r.frame_length, std::optional<std::uint32_t>{0xCBCAC9C8u});
  EXPECT_EQ(r.bit_count, std::optional<std::uint8_t>{0xCC});
  EXPECT_EQ(r.reserved1, std::optional<std::uint8_t>{0xCD});
  EXPECT_EQ(r.reserved2, std::optional<std::uint16_t>{0xCFCE});
  EXPECT_TRUE(r.trailing.empty());
  EXPECT_FALSE(blfx::has(r.anomalies, object_flags::fixed_part_short));
}

// A struct built in code (no fixed_part_short) with every member present
// and 2 trailing bytes: a type 2's members end at 36, so the trailing bytes
// are written at 36..37, then the object is widened with zeros to its
// 40-byte structure. A reader takes 36..39 as trailing: 4 bytes, not 2.
TEST(CanErrorFrame, ConstructedTrailingStartsAtLastMemberEnd) {
  auto s = can_error_frame_case::value();
  const std::vector<std::byte> extra{std::byte{0xAA}, std::byte{0xBB}};
  s.trailing = extra;
  auto expected = image(2, 40, can_error_frame_case::members());
  put(expected, 36, 0xAA, 1);
  put(expected, 37, 0xBB, 1);
  const auto encoded = encode(s);
  EXPECT_EQ(encoded, expected);
  const auto r = decode_ok<blfx::can_error_frame>(encoded);
  EXPECT_EQ(bytes_of(r.trailing),
            (std::vector<std::byte>{std::byte{0xAA}, std::byte{0xBB}, std::byte{0x00}, std::byte{0x00}}));
}

// Encoding into the very buffer the struct was decoded from (its trailing
// bytes point there): a 57-byte type 86 with one byte past the structure and
// a 44-byte one cut inside its data (trailing 40..43) both come back
// unchanged.
TEST(CanMessage2, InPlaceEncode) {
  auto long57 = image(86, 57, can_message2_case::members());
  put(long57, 56, 0xEE, 1);
  const auto short44 = cut(image(86, 56, can_message2_case::members()), 44);
  for (const auto& original : {long57, short44}) {
    auto buffer = original;
    const auto s = decode_ok<blfx::can_message2>(buffer);
    ASSERT_FALSE(s.trailing.empty());
    auto size = s.encoded_size(blfx::encode_options{});
    ASSERT_TRUE(size.has_value());
    ASSERT_EQ(size.value(), buffer.size());
    ASSERT_TRUE(s.encode_to(buffer, blfx::encode_options{}).has_value());
    EXPECT_EQ(buffer, original) << original.size();
  }
}

// In place over a type 129 whose gap byte 35 is 0xAA and whose tail padding
// is 0xBB: the gap comes back as zero (it lies between two present members),
// the tail padding as found.
TEST(CanSettingsChanged, InPlaceEncodeZeroesGap) {
  auto buffer = image(129, 48, can_settings_changed_case::members());
  put(buffer, 35, 0xAA, 1);
  for (std::size_t i = 44; i < 48; ++i) {
    put(buffer, i, 0xBB, 1);
  }
  auto expected = buffer;
  put(expected, 35, 0, 1);
  const auto s = decode_ok<blfx::can_settings_changed>(buffer);
  ASSERT_TRUE(s.encode_to(buffer, blfx::encode_options{}).has_value());
  EXPECT_EQ(buffer, expected);
}

// In place with the output shifted against the source: a 96-byte type 86
// (40 trailing bytes past its 56-byte structure) sits at offset 50 of a
// buffer of 0x5A, and is encoded at 50 + shift. The trailing source overlaps
// the output's trailing bytes in every case, and for a forward shift it also
// overlaps the output's header and members. The output is the object
// unchanged; the source's bytes outside the output stay as they were, and
// nothing outside the two is touched.
TEST(CanMessage2, InPlaceShiftedOverlap) {
  auto original = image(86, 96, can_message2_case::members());
  for (std::size_t i = 56; i < 96; ++i) {
    put(original, i, 0x80 + i, 1);
  }
  constexpr std::ptrdiff_t at = 50;
  for (const std::ptrdiff_t shift : {-7, -3, -1, 1, 3, 7}) {
    std::vector<std::byte> buffer(200, std::byte{0x5A});
    std::copy(original.begin(), original.end(), buffer.begin() + at);
    auto expected = buffer;
    std::copy(original.begin(), original.end(), expected.begin() + at + shift);

    const auto s = decode_span<blfx::can_message2>(std::span<const std::byte>(buffer).subspan(at, original.size()));
    ASSERT_EQ(s.trailing.size(), 40u);
    const auto out = std::span<std::byte>(buffer).subspan(static_cast<std::size_t>(at + shift), original.size());
    ASSERT_TRUE(s.encode_to(out, blfx::encode_options{}).has_value()) << shift;
    EXPECT_EQ(buffer, expected) << "shift " << shift;
  }
}

// In place after setting an absent member, so the trailing bytes move
// forward: a type 129 cut at 43 has its bit timings (36..43) absent and
// trailing 35..42 (the gap byte, 0xAA here, then 0x30..0x36). Given bit
// timings, it encodes as 52 bytes: the header with size 52, the channel and
// change type, 35 as zero (now a gap between two present members), the bit
// timings at 36..43, the 8 trailing bytes at 44..51. The buffer's bytes from
// 52 on (0x77) are not touched.
TEST(CanSettingsChanged, InPlaceAfterSetAbsentMember) {
  auto full = image(129, 48, can_settings_changed_case::members());
  put(full, 35, 0xAA, 1);
  const auto cut43 = cut(full, 43);
  std::vector<std::byte> buffer(64, std::byte{0x77});
  std::copy(cut43.begin(), cut43.end(), buffer.begin());

  auto s = decode_span<blfx::can_settings_changed>(std::span<const std::byte>(buffer).first(43));
  ASSERT_FALSE(s.bit_timings.has_value());
  ASSERT_EQ(s.trailing.size(), 8u);
  s.bit_timings = blfx::can_fd_ext_frame_data{0x33323130u, 0x37363534u};
  const auto size = s.encoded_size(blfx::encode_options{});
  ASSERT_TRUE(size.has_value());
  EXPECT_EQ(size.value(), 52u);
  ASSERT_TRUE(s.encode_to(buffer, blfx::encode_options{}).has_value());

  auto expected = image(129, 52, can_settings_changed_case::members());  // 35 zero, 36..43 0x30..0x37
  put(expected, 44, 0xAA, 1);
  for (std::size_t i = 45; i < 52; ++i) {
    put(expected, i, 0x30 + (i - 45), 1);
  }
  expected.resize(64, std::byte{0x77});
  EXPECT_EQ(buffer, expected);
}

// In place after resetting the last member, so the trailing bytes move
// back: an 86-byte type 86 (trailing 56..85 = 0xC0..0xDD) without its
// reserved2 (54..55) encodes as 84 bytes, the trailing bytes at 54..83. The
// buffer's last two bytes (84, 85) are not touched. A reader then reads the
// first two trailing bytes as reserved2 (format-notes §11).
TEST(CanMessage2, InPlaceAfterResetLastMember) {
  auto buffer = image(86, 86, can_message2_case::members());
  for (std::size_t i = 56; i < 86; ++i) {
    put(buffer, i, 0xC0 + (i - 56), 1);
  }
  auto s = decode_ok<blfx::can_message2>(buffer);
  ASSERT_EQ(s.trailing.size(), 30u);
  s.reserved2.reset();
  const auto size = s.encoded_size(blfx::encode_options{});
  ASSERT_TRUE(size.has_value());
  EXPECT_EQ(size.value(), 84u);
  ASSERT_TRUE(s.encode_to(buffer, blfx::encode_options{}).has_value());

  auto expected = image(86, 86, can_message2_case::members());
  put(expected, 8, 84, 4);
  for (std::size_t i = 54; i < 84; ++i) {
    put(expected, i, 0xC0 + (i - 54), 1);
  }
  put(expected, 84, 0xDC, 1);
  put(expected, 85, 0xDD, 1);
  EXPECT_EQ(buffer, expected);

  const auto r = decode_span<blfx::can_message2>(std::span<const std::byte>(buffer).first(84));
  EXPECT_EQ(r.reserved2, std::optional<std::uint16_t>{0xC1C0});
  EXPECT_EQ(r.trailing.size(), 28u);
}

}  // namespace
