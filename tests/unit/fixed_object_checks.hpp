// The checks every fixed-size typed object's tests share (internal to the
// tests): byte images built by hand from a case's member table, the encode
// and decode of those images, truncation at every member boundary, byte
// identity of a decode then encode at every object size (docs/format-notes.md
// §11's trailing rule), visit() dispatch and a round trip through the writer
// and the reader.
//
// A case C names its struct (`type`), its type `number`, its structure
// `size`, its members' offsets and widths (`members()`, written by hand from
// the format notes, never from blfx's layout tables), the struct holding each
// member's pattern (`value()`) and its members as a tuple (`tie()`). A case
// whose members hold a nested structure with alignment gaps lists those
// bytes in `holes()`: they are zero in the image, and written back as zero
// whenever the member is present.
//
// In every image member k (1 = the first member after the header) holds the
// bytes pattern_byte(k, i) = 0x10*k + i (wrapping at 256), plus 8 for every
// 16 members, so a member read at a wrong offset or width shows and the
// first bytes of no member are zero.
#ifndef BLFX_TESTS_UNIT_FIXED_OBJECT_CHECKS_HPP
#define BLFX_TESTS_UNIT_FIXED_OBJECT_CHECKS_HPP

#include "writer_helpers.hpp"

#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>
#include <blfx/visit.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace blfx_fixed_checks {

using blfx::object_flags;

// The header values every image carries (a version-1 header): flags 2,
// client index 0x0102, object version 0x0304, timestamp 0x1122334455667788.
constexpr std::uint32_t hdr_flags = 2;
constexpr std::uint16_t hdr_client = 0x0102;
constexpr std::uint16_t hdr_version = 0x0304;
constexpr std::uint64_t hdr_timestamp = 0x1122334455667788;

inline void put(std::vector<std::byte>& v, std::size_t at, std::uint64_t value, std::size_t width) {
  for (std::size_t i = 0; i < width; ++i) {
    v.at(at + i) = static_cast<std::byte>((value >> (8 * i)) & 0xFF);
  }
}

// A member's offset and width in the image.
struct member_spec {
  std::size_t offset;
  std::size_t width;
};

// Member k's byte i.
constexpr std::byte pattern_byte(std::size_t k, std::size_t i) {
  return static_cast<std::byte>((0x10 * k + i + 8 * (k / 16)) & 0xFF);
}

// The object of `type` and `size` bytes: its header, then member k's
// pattern bytes at members[k - 1], and zero at the `holes`.
inline std::vector<std::byte> image(std::uint32_t type, std::size_t size, const std::vector<member_spec>& members,
                                    const std::vector<std::size_t>& holes = {}) {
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
      v.at(m.offset + i) = pattern_byte(k, i);
    }
  }
  for (std::size_t h : holes) {
    v.at(h) = std::byte{0};
  }
  return v;
}

// `v` cut to `n` bytes, its size field saying n.
inline std::vector<std::byte> cut(std::vector<std::byte> v, std::size_t n) {
  v.resize(n);
  put(v, 8, n, 4);
  return v;
}

// Member k's pattern from byte `first` on, as a little-endian value of type T
// (a double takes the bit pattern, not the number).
template <class T>
T pat(unsigned k, std::size_t first = 0) {
  std::uint64_t v = 0;
  for (std::size_t i = 0; i < sizeof(T); ++i) {
    v |= std::uint64_t{std::to_integer<std::uint8_t>(pattern_byte(k, first + i))} << (8 * i);
  }
  if constexpr (std::is_floating_point_v<T>) {
    return std::bit_cast<T>(v);
  } else {
    return static_cast<T>(v);
  }
}

template <std::size_t N>
std::array<std::byte, N> pat_bytes(unsigned k) {
  std::array<std::byte, N> a{};
  for (std::size_t i = 0; i < N; ++i) {
    a[i] = pattern_byte(k, i);
  }
  return a;
}

template <std::size_t N>
std::array<char, N> pat_chars(unsigned k) {
  std::array<char, N> a{};
  for (std::size_t i = 0; i < N; ++i) {
    a[i] = static_cast<char>(std::to_integer<unsigned char>(pattern_byte(k, i)));
  }
  return a;
}

// N little-endian values of type T, from member k's pattern.
template <class T, std::size_t N>
std::array<T, N> pat_array(unsigned k) {
  std::array<T, N> a{};
  for (std::size_t j = 0; j < N; ++j) {
    a[j] = pat<T>(k, j * sizeof(T));
  }
  return a;
}

inline blfx::object_header header_value() {
  blfx::object_header h;
  h.flags = hdr_flags;
  h.client_index_or_static_size = hdr_client;
  h.object_version = hdr_version;
  h.timestamp = hdr_timestamp;
  return h;
}

inline blfx::object_view view_of(const std::vector<std::byte>& bytes) {
  auto v = blfx::object_view::from_bytes(bytes);
  if (!v) {
    throw std::runtime_error(v.error().message);
  }
  return v.value();
}

inline std::vector<std::byte> bytes_of(std::span<const std::byte> s) { return {s.begin(), s.end()}; }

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

// A case's hole bytes (none unless it lists them).
template <class C>
std::vector<std::size_t> holes_of() {
  if constexpr (requires { C::holes(); }) {
    return C::holes();
  } else {
    return {};
  }
}

template <class C>
std::vector<std::byte> case_image(std::size_t size = C::size) {
  return image(C::number, size, C::members(), holes_of<C>());
}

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
  EXPECT_EQ(encode(C::value()), case_image<C>());
}

// The anomalies the hand image decodes with: none, unless the case names
// them in `hand_image_anomalies` (a member pattern above a stated maximum).
template <class C>
constexpr object_flags hand_image_anomalies() {
  if constexpr (requires { C::hand_image_anomalies; }) {
    return C::hand_image_anomalies;
  } else {
    return object_flags::none;
  }
}

// (b) The hand image decodes to every member's value, its tail padding (zero
// in the image) as trailing, no anomaly but the case's own, and re-encodes to
// itself.
template <class C>
void check_decode() {
  const auto bytes = case_image<C>();
  const auto s = decode_ok<typename C::type>(bytes);
  expect_header<C>(s.header, C::size);
  const auto expected = C::value();
  EXPECT_TRUE(C::tie(s) == C::tie(expected));
  EXPECT_EQ(presence(C::tie(s)), std::vector<bool>(C::members().size(), true));
  const std::size_t last_end = end_of<C>(C::members().size());
  EXPECT_EQ(s.trailing.size(), C::size - last_end);
  EXPECT_EQ(bytes_of(s.trailing), std::vector<std::byte>(C::size - last_end, std::byte{0}));
  EXPECT_EQ(s.anomalies, hand_image_anomalies<C>());
  EXPECT_EQ(encode(s), bytes);
}

// (c) The image cut at each member's start: that member and the later ones
// absent, the earlier ones present with their values, and the bytes from the
// previous member's end to the cut as trailing; cut one byte short of a
// member's end: that member absent, its first bytes trailing. Every cut
// object is flagged fixed_part_short. Cut at the header's end: none present.
template <class C>
void check_truncation() {
  const auto full = case_image<C>();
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
// lies before a present member (an interior alignment gap, such as type
// 129's byte 35), or is a hole inside a present member, comes back as zero. The members present are those the object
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
    const auto holes = holes_of<C>();
    for (std::size_t g = 32; g < last_end; ++g) {
      bool in_member = false;
      for (const member_spec& m : ms) {
        in_member = in_member || (g >= m.offset && g < m.offset + m.width);
      }
      if (!in_member || std::find(holes.begin(), holes.end(), g) != holes.end()) {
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
  const auto expected_bytes = case_image<C>();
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
  const auto bytes = case_image<C>();
  const bool typed = blfx::visit(view_of(bytes), [](const auto& x) -> bool {
    return std::is_same_v<std::decay_t<decltype(x)>, typename C::type>;
  });
  EXPECT_TRUE(typed);
}

#define BLFX_FIXED_TESTS(Suite, Case)                                      \
  TEST(Suite, EncodeMatchesHandImage) { check_encode<Case>(); }            \
  TEST(Suite, DecodeHandImage) { check_decode<Case>(); }                   \
  TEST(Suite, TruncatedAtEachMemberBoundary) { check_truncation<Case>(); } \
  TEST(Suite, ByteIdentityAtEverySize) { check_every_size<Case>(); }       \
  TEST(Suite, VisitTyped) { check_visit<Case>(); }                         \
  TEST(RoundTrip, Suite) { check_roundtrip<Case>(); }

}  // namespace blfx_fixed_checks

#endif
