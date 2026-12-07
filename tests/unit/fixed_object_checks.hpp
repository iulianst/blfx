// The checks every fixed-size typed object's tests share (internal to the
// tests): byte images built by hand from a case's member table, the encode
// and decode of those images, truncation at every member boundary, byte
// identity of a decode then encode at every object size (docs/format-notes.md
// §11's trailing rule), the re-encode into a span of exactly the object's
// size (and the refusal of one byte less), visit() dispatch and a round trip
// through the writer and the reader.
//
// A case C names its struct (`type`), its type `number`, its structure
// `size`, its header version (`header_version`: 1 unless the case says 2,
// the 40-byte header of the MOST objects, format-notes §6, §9), its
// members' offsets and widths (`members()`, written by hand from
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

// The header values every image carries: flags 2, object version 0x0304,
// timestamp 0x1122334455667788; a version-1 header has client index
// 0x0102, a version-2 header timestamp status 0x23 (bits 0, 1 and 5, MOST
// §3.1.3), a zero reserved byte at +21 and original timestamp
// 0x99AABBCCDDEEFF00.
constexpr std::uint32_t hdr_flags = 2;
constexpr std::uint16_t hdr_client = 0x0102;
constexpr std::uint16_t hdr_version = 0x0304;
constexpr std::uint64_t hdr_timestamp = 0x1122334455667788;
constexpr std::uint8_t hdr2_status = 0x23;
constexpr std::uint64_t hdr2_original = 0x99AABBCCDDEEFF00;

// The header size of a header version: 40 for version 2, else 32.
constexpr std::size_t header_size_of_version(std::uint16_t header_version) {
  return header_version == 2 ? 40 : 32;
}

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

// The object of `type` and `size` bytes: its header (version 1, or 2 when
// `header_version` says so), then member k's pattern bytes at
// members[k - 1], and zero at the `holes`.
inline std::vector<std::byte> image(std::uint32_t type, std::size_t size, const std::vector<member_spec>& members,
                                    const std::vector<std::size_t>& holes = {}, std::uint16_t header_version = 1) {
  std::vector<std::byte> v(size, std::byte{0});
  put(v, 0, 0x4A424F4C, 4);  // "LOBJ"
  put(v, 4, header_size_of_version(header_version), 2);
  put(v, 6, header_version, 2);
  put(v, 8, size, 4);
  put(v, 12, type, 4);
  put(v, 16, hdr_flags, 4);
  if (header_version == 2) {
    put(v, 20, hdr2_status, 1);  // +21, the reserved byte, stays zero
  } else {
    put(v, 20, hdr_client, 2);
  }
  put(v, 22, hdr_version, 2);
  put(v, 24, hdr_timestamp, 8);
  if (header_version == 2) {
    put(v, 32, hdr2_original, 8);
  }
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

inline blfx::object_header header_value(std::uint16_t header_version = 1) {
  blfx::object_header h;
  h.flags = hdr_flags;
  if (header_version == 2) {
    h.timestamp_status = hdr2_status;
    h.original_timestamp = hdr2_original;
  } else {
    h.client_index_or_static_size = hdr_client;
  }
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

// A case's header version (1 unless it names one) and header size.
template <class C>
constexpr std::uint16_t header_version_of() {
  if constexpr (requires { C::header_version; }) {
    return C::header_version;
  } else {
    return 1;
  }
}

template <class C>
constexpr std::size_t header_size_of() {
  return header_size_of_version(header_version_of<C>());
}

template <class C>
std::vector<std::byte> case_image(std::size_t size = C::size) {
  return image(C::number, size, C::members(), holes_of<C>(), header_version_of<C>());
}

template <class C>
void expect_header(const blfx::object_header& h, std::size_t size) {
  EXPECT_EQ(h.signature, 0x4A424F4Cu);
  EXPECT_EQ(h.header_size, header_size_of<C>());
  EXPECT_EQ(h.header_version, header_version_of<C>());
  EXPECT_EQ(h.object_size, size);
  EXPECT_EQ(h.object_type_raw, C::number);
  EXPECT_EQ(h.flags, hdr_flags);
  if (header_version_of<C>() == 2) {
    EXPECT_EQ(h.timestamp_status, hdr2_status);
    EXPECT_EQ(h.client_index_or_static_size, 0u);
    EXPECT_EQ(h.original_timestamp, std::optional<std::uint64_t>{hdr2_original});
  } else {
    EXPECT_EQ(h.client_index_or_static_size, hdr_client);
    EXPECT_EQ(h.timestamp_status, 0u);
    EXPECT_EQ(h.original_timestamp, std::nullopt);
  }
  EXPECT_EQ(h.object_version, hdr_version);
  EXPECT_EQ(h.timestamp, hdr_timestamp);
}

// Where member k ends (k = 0: the header's end, 32 or 40).
template <class C>
std::size_t end_of(std::size_t k) {
  if (k == 0) {
    return header_size_of<C>();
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
// object is flagged fixed_part_short. Cut at the header's end (32 or 40):
// none present.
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
  const auto header_only = decode_ok<typename C::type>(cut(full, header_size_of<C>()));
  EXPECT_EQ(presence(C::tie(header_only)), expected_presence(0));
  EXPECT_TRUE(header_only.trailing.empty());
}

// (d) Byte identity at every size from 0 to the structure's size plus 8,
// every byte after the base header non-zero. The expected image is worked
// from the rule (format-notes §11), with the member table above: below 16
// bytes there is no object, below the header's size (32, or 40 for
// version 2) no typed form; from there on the decode then encode gives the
// input back, except that a byte in no member that lies before a present
// member (an interior alignment gap, such as type 129's byte 35), or is a
// hole inside a present member, comes back as zero, and so does the
// version-2 header's reserved byte (+21), which is never zero here, so the
// version-2 struct is flagged header_mismatch (a version-1 one never is).
// The members present are those the object holds whole, trailing runs from
// the last present member's end, and an object shorter than its structure
// is flagged fixed_part_short.
template <class C>
void check_every_size() {
  const auto ms = C::members();
  const std::size_t header_size = header_size_of<C>();
  const bool v2 = header_version_of<C>() == 2;
  for (std::size_t osz = 0; osz <= C::size + 8; ++osz) {
    std::vector<std::byte> in(osz);
    for (std::size_t i = 0; i < osz; ++i) {
      in[i] = static_cast<std::byte>(0x80 | ((i * 37 + 11) & 0x7F));
    }
    if (osz >= 16) {
      put(in, 0, 0x4A424F4C, 4);
      put(in, 4, header_size, 2);
      put(in, 6, header_version_of<C>(), 2);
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
    if (osz < header_size) {
      ASSERT_FALSE(d.has_value()) << osz;
      EXPECT_EQ(d.error().code, blfx::errc::corrupt_object) << osz;
      continue;
    }
    ASSERT_TRUE(d.has_value()) << osz;
    const auto& s = d.value();
    EXPECT_EQ(blfx::has(s.anomalies, object_flags::header_mismatch), v2) << osz;
    std::vector<bool> want_present;
    std::size_t last_end = header_size;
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
    if (v2) {
      want[21] = std::byte{0};
    }
    const auto holes = holes_of<C>();
    for (std::size_t g = header_size; g < last_end; ++g) {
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

// The decode of an image built by hand (never by the encoder) re-encodes to
// it byte for byte into a span of exactly encoded_size() bytes, that size
// being the image's; into a span one byte shorter the encode is refused with
// invalid_argument and writes nothing. The size an encode checks its output
// against and the layout it then writes (members' extent, each part's width
// and units) must be the same computation, or the bytes differ.
template <class T>
void expect_exact_reencode(const std::vector<std::byte>& bytes, const blfx::encode_options& options = {}) {
  const auto s = decode_ok<T>(bytes);
  auto size = s.encoded_size(options);
  ASSERT_TRUE(size.has_value()) << size.error().message;
  ASSERT_EQ(size.value(), bytes.size());
  std::vector<std::byte> out(bytes.size(), std::byte{0xFF});
  auto e = s.encode_to(out, options);
  ASSERT_TRUE(e.has_value()) << e.error().message;
  EXPECT_EQ(out, bytes);
  std::vector<std::byte> short_out(bytes.size() - 1, std::byte{0xEE});
  const auto before = short_out;
  auto refused = s.encode_to(short_out, options);
  ASSERT_FALSE(refused.has_value());
  EXPECT_EQ(refused.error().code, blfx::errc::invalid_argument);
  EXPECT_EQ(short_out, before);
}

// (f) expect_exact_reencode on the hand image (every member present, widened
// to the structure), on the hand image followed by 8 non-zero bytes (they
// are trailing bytes and must come back where they were, after the last
// member), and on the image cut one byte short of each member's end (a
// short object whose trailing bytes are that member's first pattern bytes;
// a 1-byte member: cut at its start).
template <class C>
void check_exact_span() {
  const auto full = case_image<C>();
  expect_exact_reencode<typename C::type>(full);
  auto longer = full;
  for (std::size_t i = 0; i < 8; ++i) {
    longer.push_back(static_cast<std::byte>(0xC1 + i));
  }
  put(longer, 8, longer.size(), 4);
  expect_exact_reencode<typename C::type>(longer);
  for (const member_spec& m : C::members()) {
    const std::size_t n = m.offset + m.width - 1;
    SCOPED_TRACE(n);
    expect_exact_reencode<typename C::type>(cut(full, n));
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
  TEST(Suite, ExactSpanReEncode) { check_exact_span<Case>(); }             \
  TEST(Suite, VisitTyped) { check_visit<Case>(); }                         \
  TEST(RoundTrip, Suite) { check_roundtrip<Case>(); }

}  // namespace blfx_fixed_checks

#endif
