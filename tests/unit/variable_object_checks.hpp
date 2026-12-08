// The checks every variable-length typed object's tests share (internal to
// the tests): byte images built by hand from a case's member table and part
// sizes, the encode and decode of those images, truncation at every member
// boundary, byte identity of a decode then encode at every object size
// around the fixed part (docs/format-notes.md §11), the refusal of a short
// struct reaching the fixed part, the re-encode into a span of exactly the
// object's size (and the refusal of one byte less), visit() dispatch, the
// header_mismatch flag and a round trip through the writer and the reader.
//
// A case C names its struct (`type`), its type `number`, where its fixed
// part ends (`start`), its members' offsets and widths in order
// (`members()`, written by hand from the format notes, never from blfx's
// layout tables; a length member names the part it counts), the struct
// holding each member's pattern and the given parts (`value(parts)`), its
// members as a tuple (`tie()`) and its parts as a tuple (`parts()`). A case
// may give the word at +20 of its header (`word20`, the static size of a
// version-3 header) and its header version (`header_version`: 2 is the
// 40-byte header of the MOST objects, with fixed_object_checks.hpp's
// timestamp status, zero reserved byte at +21 and original timestamp, and
// members from 40; format-notes §6, §9). A case may give its own part sizes
// (`part_sizes()`, else 3, 5 and 7) for a type whose parts have a form of
// their own. A case may give the flags its default image raises from its
// member patterns alone (`image_flags`, else none: type 139's relation
// checks read its patterned flags and DLC). A wide-text
// case gives `unit` (bytes per code unit: its length members count units,
// its default parts are 3, 5 and 7 units) and `exact_fit` (its parts end
// exactly at the object's end, never followed by trailing bytes).
//
// In every image member k (1 = the first member after the header) holds the
// bytes pattern_byte(k, i) of fixed_object_checks.hpp, except a length
// member, which holds its part's length, and a member the encoder always
// writes with one value (`written`, the Ethernet structure length), which
// holds that value; part j holds 0xA0 + 0x10 * j + i. Gap and pointer-slot
// bytes of the fixed part are zero.
#ifndef BLFX_TESTS_UNIT_VARIABLE_OBJECT_CHECKS_HPP
#define BLFX_TESTS_UNIT_VARIABLE_OBJECT_CHECKS_HPP

#include "fixed_object_checks.hpp"

#include <blfx/wide_text.hpp>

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

namespace blfx_variable_checks {

using blfx::object_flags;
using blfx_fixed_checks::bytes_of;
using blfx_fixed_checks::decode_ok;
using blfx_fixed_checks::encode;
using blfx_fixed_checks::hdr_client;
using blfx_fixed_checks::hdr_flags;
using blfx_fixed_checks::hdr_timestamp;
using blfx_fixed_checks::hdr_version;
using blfx_fixed_checks::hdr2_original;
using blfx_fixed_checks::hdr2_status;
using blfx_fixed_checks::header_size_of_version;
using blfx_fixed_checks::pattern_byte;
using blfx_fixed_checks::presence;
using blfx_fixed_checks::put;
using blfx_fixed_checks::view_of;

// A fixed member: offset, width, for a length member the part it counts,
// and for a member the encoder writes with one value whatever the struct
// holds, that value (else -1).
struct var_member {
  std::size_t offset;
  std::size_t width;
  int part = -1;
  std::int64_t written = -1;
};

using part_bytes = std::vector<std::vector<std::byte>>;

// Part j's byte i.
constexpr std::byte part_byte(std::size_t j, std::size_t i) { return static_cast<std::byte>((0xA0 + 0x10 * j + i) & 0xFF); }

// Parts of the given sizes, each with its pattern.
inline part_bytes make_parts(const std::vector<std::size_t>& sizes) {
  part_bytes p;
  for (std::size_t j = 0; j < sizes.size(); ++j) {
    std::vector<std::byte> b(sizes[j]);
    for (std::size_t i = 0; i < sizes[j]; ++i) {
      b[i] = part_byte(j, i);
    }
    p.push_back(std::move(b));
  }
  return p;
}

// The default part sizes: 3, 5 and 7 bytes, as many as the type has parts.
inline std::vector<std::size_t> default_sizes(std::size_t parts) {
  std::vector<std::size_t> s{3, 5, 7};
  s.resize(parts);
  return s;
}

template <class C>
constexpr std::uint16_t header_version_of() {
  if constexpr (requires { C::header_version; }) {
    return C::header_version;
  } else {
    return 1;
  }
}

// The flags a decode of the case's default image raises (see above).
template <class C>
constexpr object_flags image_flags_of() {
  if constexpr (requires { C::image_flags; }) {
    return C::image_flags;
  } else {
    return object_flags::none;
  }
}

// The header's size: 40 for version 2, else 32.
template <class C>
constexpr std::size_t header_size_of() {
  return header_size_of_version(header_version_of<C>());
}

template <class C>
constexpr std::uint16_t word20_of() {
  if constexpr (requires { C::word20; }) {
    return C::word20;
  } else {
    return hdr_client;
  }
}

// Bytes per length unit: 1, or a wide-text case's `unit` (its length
// members count code units of that many bytes).
template <class C>
constexpr std::size_t unit_of() {
  if constexpr (requires { C::unit; }) {
    return C::unit;
  } else {
    return 1;
  }
}

// A case whose parts must end exactly at the object's end (wide text: the
// width is read from the size), so a decoded object never has trailing
// bytes after its parts.
template <class C>
constexpr bool exact_fit_of() {
  if constexpr (requires { C::exact_fit; }) {
    return C::exact_fit;
  } else {
    return false;
  }
}

// The default parts: the case's part_sizes(), else 3, 5 and 7 units (bytes,
// or code units of the case's unit), as many as the type has parts, each
// with its pattern.
template <class C>
part_bytes default_parts() {
  if constexpr (requires { C::part_sizes(); }) {
    return make_parts(C::part_sizes());
  } else {
    auto sizes = default_sizes(C::part_count);
    for (auto& s : sizes) {
      s *= unit_of<C>();
    }
    return make_parts(sizes);
  }
}

// A part's bytes: a byte part's span, a wide part's units.
inline std::vector<std::byte> part_bytes_of(std::span<const std::byte> p) { return bytes_of(p); }
inline std::vector<std::byte> part_bytes_of(const blfx::wide_text& p) { return bytes_of(p.bytes()); }

template <class C>
blfx::object_header header_value() {
  blfx::object_header h;
  h.flags = hdr_flags;
  if constexpr (header_version_of<C>() == 2) {
    h.timestamp_status = hdr2_status;
    h.original_timestamp = hdr2_original;
  } else {
    h.client_index_or_static_size = word20_of<C>();
  }
  h.object_version = hdr_version;
  h.timestamp = hdr_timestamp;
  return h;
}

// The object: header, member patterns, length members holding the parts'
// lengths (in the case's units), zero gaps, the parts back to back from
// `start`, then `trailing`.
template <class C>
std::vector<std::byte> var_image(const part_bytes& parts, const std::vector<std::byte>& trailing = {},
                                 std::uint32_t number = C::number) {
  std::size_t size = C::start;
  for (const auto& p : parts) {
    size += p.size();
  }
  size += trailing.size();
  std::vector<std::byte> v(size, std::byte{0});
  put(v, 0, 0x4A424F4C, 4);  // "LOBJ"
  put(v, 4, header_size_of<C>(), 2);
  put(v, 6, header_version_of<C>(), 2);
  put(v, 8, size, 4);
  put(v, 12, number, 4);
  put(v, 16, hdr_flags, 4);
  if (header_version_of<C>() == 2) {
    put(v, 20, hdr2_status, 1);  // +21, the reserved byte, stays zero
  } else {
    put(v, 20, word20_of<C>(), 2);
  }
  put(v, 22, hdr_version, 2);
  put(v, 24, hdr_timestamp, 8);
  if (header_version_of<C>() == 2) {
    put(v, 32, hdr2_original, 8);
  }
  const auto ms = C::members();
  for (std::size_t k = 1; k <= ms.size(); ++k) {
    const var_member& m = ms[k - 1];
    if (m.part >= 0) {
      put(v, m.offset, parts.at(static_cast<std::size_t>(m.part)).size() / unit_of<C>(), m.width);
    } else if (m.written >= 0) {
      put(v, m.offset, static_cast<std::uint64_t>(m.written), m.width);
    } else {
      for (std::size_t i = 0; i < m.width; ++i) {
        v.at(m.offset + i) = pattern_byte(k, i);
      }
    }
  }
  std::size_t at = C::start;
  for (const auto& p : parts) {
    for (std::byte b : p) {
      v.at(at++) = b;
    }
  }
  for (std::byte b : trailing) {
    v.at(at++) = b;
  }
  return v;
}

template <class C>
std::vector<std::byte> default_image() {
  return var_image<C>(default_parts<C>());
}

// `v` cut to `n` bytes, its size field saying n.
inline std::vector<std::byte> cut(std::vector<std::byte> v, std::size_t n) {
  v.resize(n);
  put(v, 8, n, 4);
  return v;
}

template <class C>
std::size_t end_of(std::size_t k) {
  if (k == 0) {
    return header_size_of<C>();
  }
  const var_member m = C::members()[k - 1];
  return m.offset + m.width;
}

// The parts of a decoded struct as byte vectors (an absent part: nullopt).
template <class C, class S>
std::vector<std::optional<std::vector<std::byte>>> parts_of(const S& s) {
  return std::apply(
      [](const auto&... p) {
        return std::vector<std::optional<std::vector<std::byte>>>{
            (p ? std::optional<std::vector<std::byte>>{part_bytes_of(*p)} : std::nullopt)...};
      },
      C::parts(s));
}

template <class C>
std::vector<std::optional<std::vector<std::byte>>> want_parts(const part_bytes& parts) {
  std::vector<std::optional<std::vector<std::byte>>> w;
  for (const auto& p : parts) {
    w.emplace_back(p);
  }
  return w;
}

template <class C>
std::vector<std::optional<std::vector<std::byte>>> no_parts() {
  return std::vector<std::optional<std::vector<std::byte>>>(C::part_count);
}

// (a) The struct with distinct member values and parts of 3, 5 and 7 bytes
// encodes to the hand image.
template <class C>
void check_encode() {
  EXPECT_EQ(C::type::disk_fixed_size, C::start);
  const auto parts = default_parts<C>();
  EXPECT_EQ(encode(C::value(parts)), var_image<C>(parts));
}

// (b) The hand image decodes to every member's value and every part, no
// trailing bytes, no anomaly, and re-encodes to itself.
template <class C>
void check_decode() {
  const auto parts = default_parts<C>();
  const auto bytes = var_image<C>(parts);
  const auto s = decode_ok<typename C::type>(bytes);
  EXPECT_EQ(s.header.object_size, bytes.size());
  EXPECT_EQ(s.header.object_type_raw, C::number);
  EXPECT_EQ(s.header.header_size, header_size_of<C>());
  EXPECT_EQ(s.header.header_version, header_version_of<C>());
  EXPECT_EQ(s.header.flags, hdr_flags);
  if (header_version_of<C>() == 2) {
    EXPECT_EQ(s.header.timestamp_status, hdr2_status);
    EXPECT_EQ(s.header.client_index_or_static_size, 0u);
    EXPECT_EQ(s.header.original_timestamp, std::optional<std::uint64_t>{hdr2_original});
  } else {
    EXPECT_EQ(s.header.client_index_or_static_size, word20_of<C>());
    EXPECT_EQ(s.header.timestamp_status, 0u);
    EXPECT_EQ(s.header.original_timestamp, std::nullopt);
  }
  EXPECT_EQ(s.header.object_version, hdr_version);
  EXPECT_EQ(s.header.timestamp, hdr_timestamp);
  const auto expected = C::value(parts);
  EXPECT_TRUE(C::tie(s) == C::tie(expected));
  EXPECT_EQ(presence(C::tie(s)), std::vector<bool>(C::members().size(), true));
  EXPECT_EQ(parts_of<C>(s), want_parts<C>(parts));
  EXPECT_TRUE(s.trailing.empty());
  EXPECT_EQ(s.anomalies, image_flags_of<C>());
  EXPECT_EQ(encode(s), bytes);
}

// (c) The image cut at each member's start: that member and later ones
// absent, earlier ones present, no parts, the bytes from the previous
// member's end to the cut as trailing, fixed_part_short; cut one byte short
// of the fixed part: every member it holds whole present, no parts; and
// each of these re-encodes to itself. Cut at the fixed part's end, or one
// byte short of the whole object, the lengths run past it: corrupt_object.
template <class C>
void check_truncation() {
  const auto full = default_image<C>();
  const auto ms = C::members();
  const auto prefix = [&](std::size_t present) {
    std::vector<bool> p(ms.size(), false);
    for (std::size_t j = 0; j < present; ++j) {
      p[j] = true;
    }
    return p;
  };
  for (std::size_t k = 0; k < ms.size(); ++k) {
    const auto in = cut(full, ms[k].offset);
    const auto s = decode_ok<typename C::type>(in);
    EXPECT_EQ(presence(C::tie(s)), prefix(k)) << "cut at " << ms[k].offset;
    EXPECT_EQ(parts_of<C>(s), no_parts<C>()) << "cut at " << ms[k].offset;
    EXPECT_EQ(s.trailing.size(), ms[k].offset - end_of<C>(k)) << "cut at " << ms[k].offset;
    EXPECT_TRUE(blfx::has(s.anomalies, object_flags::fixed_part_short)) << "cut at " << ms[k].offset;
    EXPECT_EQ(encode(s), in) << "cut at " << ms[k].offset;
  }
  // One byte short of the fixed part: the members it holds whole present
  // (all of them unless the last ends at the fixed part's end).
  const auto almost = cut(full, C::start - 1);
  const auto s = decode_ok<typename C::type>(almost);
  const std::size_t held = end_of<C>(ms.size()) <= C::start - 1 ? ms.size() : ms.size() - 1;
  EXPECT_EQ(presence(C::tie(s)), prefix(held));
  EXPECT_EQ(parts_of<C>(s), no_parts<C>());
  EXPECT_EQ(s.trailing.size(), C::start - 1 - end_of<C>(held));
  EXPECT_TRUE(blfx::has(s.anomalies, object_flags::fixed_part_short));
  EXPECT_EQ(encode(s), almost);
  for (std::size_t n : {std::size_t{C::start}, full.size() - 1}) {
    auto d = blfx::decode<typename C::type>(view_of(cut(full, n)));
    ASSERT_FALSE(d.has_value()) << "cut at " << n;
    EXPECT_EQ(d.error().code, blfx::errc::corrupt_object) << "cut at " << n;
  }
}

// (d) Byte identity at every size from 32 to the fixed part's end plus 12,
// every byte after the base header non-zero except where noted. Below the
// header's size (40 for version 2) there is no typed form (corrupt_object);
// a version-2 header's reserved byte (+21) is never zero here, so the struct
// is flagged header_mismatch and the byte comes back as zero (a version-1 or
// version-3 struct is never flagged). Below the
// fixed part's end the length members hold whatever the fill gives (they
// are not used): the decode then encode gives the input back, except that a
// byte in no member before a present member comes back as zero. From the
// fixed part's end on, the length members say parts of 1, 2, 3, ... units
// while they fit (the rest of the object is trailing, non-zero; an
// exact-fit case's last part takes the rest, and a size no whole number of
// units fills is corrupt_object): the gap and
// pointer-slot bytes of the fixed part come back as zero, everything else as
// it was. A member the encoder writes with one value comes back with that
// value wherever its bytes are written: always from the fixed part's end on,
// below it when the object holds the member.
template <class C>
void check_every_size() {
  const auto ms = C::members();
  for (std::size_t osz = 32; osz <= C::start + 12; ++osz) {
    std::vector<std::byte> in(osz);
    for (std::size_t i = 0; i < osz; ++i) {
      in[i] = static_cast<std::byte>(0x80 | ((i * 37 + 11) & 0x7F));
    }
    put(in, 0, 0x4A424F4C, 4);
    put(in, 4, header_size_of<C>(), 2);
    put(in, 6, header_version_of<C>(), 2);
    put(in, 8, osz, 4);
    put(in, 12, C::number, 4);
    if constexpr (requires { C::word20; }) {
      put(in, 20, C::word20, 2);
    }
    if (osz < header_size_of<C>()) {
      auto none = blfx::decode<typename C::type>(view_of(in));
      ASSERT_FALSE(none.has_value()) << osz;
      EXPECT_EQ(none.error().code, blfx::errc::corrupt_object) << osz;
      continue;
    }
    // Lengths in units; `lengths` in bytes.
    constexpr std::size_t unit = unit_of<C>();
    std::vector<std::size_t> lengths(C::part_count, 0);
    if (osz >= C::start) {
      if (exact_fit_of<C>() && (osz - C::start) % unit != 0) {
        // No whole number of units fills the object: no width fits.
        auto bad = blfx::decode<typename C::type>(view_of(in));
        ASSERT_FALSE(bad.has_value()) << osz;
        EXPECT_EQ(bad.error().code, blfx::errc::corrupt_object) << osz;
        continue;
      }
      std::size_t room = (osz - C::start) / unit;
      for (std::size_t j = 0; j < lengths.size(); ++j) {
        // An exact-fit case's last part takes the rest: no trailing bytes.
        lengths[j] = exact_fit_of<C>() && j + 1 == lengths.size() ? room : std::min(room, j + 1);
        room -= lengths[j];
      }
      for (const var_member& m : ms) {
        if (m.part >= 0) {
          put(in, m.offset, lengths[static_cast<std::size_t>(m.part)], m.width);
        }
      }
      for (auto& l : lengths) {
        l *= unit;
      }
    }
    auto d = blfx::decode<typename C::type>(view_of(in));
    ASSERT_TRUE(d.has_value()) << osz << ": " << d.error().message;
    const auto& s = d.value();
    const bool v2 = header_version_of<C>() == 2;
    EXPECT_EQ(blfx::has(s.anomalies, object_flags::header_mismatch), v2) << osz;
    std::vector<bool> want_present;
    std::size_t last_end = header_size_of<C>();
    for (const var_member& m : ms) {
      const bool held = m.offset + m.width <= osz;
      want_present.push_back(held);
      if (held) {
        last_end = m.offset + m.width;
      }
    }
    EXPECT_EQ(presence(C::tie(s)), want_present) << osz;
    EXPECT_EQ(blfx::has(s.anomalies, object_flags::fixed_part_short), osz < C::start) << osz;
    auto want = in;
    if (v2) {
      want[21] = std::byte{0};
    }
    // Zeroed: bytes in no member before the last present member's end, and
    // from the fixed part's end on every non-member byte of the fixed part.
    const std::size_t zero_to = osz >= C::start ? C::start : last_end;
    for (std::size_t g = header_size_of<C>(); g < zero_to; ++g) {
      bool in_member = false;
      for (const var_member& m : ms) {
        in_member = in_member || (g >= m.offset && g < m.offset + m.width);
      }
      if (!in_member) {
        want[g] = std::byte{0};
      }
    }
    for (const var_member& m : ms) {
      if (m.written >= 0 && (osz >= C::start || m.offset + m.width <= osz)) {
        put(want, m.offset, static_cast<std::uint64_t>(m.written), m.width);
      }
    }
    if (osz >= C::start) {
      std::size_t sum = 0;
      for (std::size_t l : lengths) {
        sum += l;
      }
      EXPECT_EQ(s.trailing.size(), osz - C::start - sum) << osz;
      std::size_t at = C::start;
      const auto got = parts_of<C>(s);
      for (std::size_t j = 0; j < lengths.size(); ++j) {
        ASSERT_TRUE(got[j].has_value()) << osz;
        EXPECT_EQ(*got[j], std::vector<std::byte>(in.begin() + static_cast<std::ptrdiff_t>(at),
                                                  in.begin() + static_cast<std::ptrdiff_t>(at + lengths[j])))
            << osz;
        at += lengths[j];
      }
    } else {
      EXPECT_EQ(s.trailing.size(), osz - last_end) << osz;
      EXPECT_EQ(parts_of<C>(s), no_parts<C>()) << osz;
    }
    EXPECT_EQ(encode(s), want) << osz;
  }
}

// (e) Written twice through the writer at compression levels 0 and 6, read
// back through the reader: each object is the hand image and decodes to the
// struct's values and parts.
template <class C>
void check_roundtrip() {
  const auto parts = default_parts<C>();
  const auto expected_bytes = var_image<C>(parts);
  for (int level : {0, 6}) {
    blfx::writer_options o;
    o.compression_level = level;
    auto sw = blfx::test::make_sink_writer(o);
    for (int i = 0; i < 2; ++i) {
      auto w = sw->write(C::value(parts));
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
      const auto want = C::value(parts);
      EXPECT_TRUE(C::tie(d.value()) == C::tie(want));
      EXPECT_EQ(parts_of<C>(d.value()), want_parts<C>(parts));
    }
    auto end = r.value().next();
    ASSERT_TRUE(end.has_value());
    EXPECT_FALSE(end.value().has_value());
  }
}

// (f) fixed_object_checks.hpp's expect_exact_reencode on the hand image
// (fixed part and parts) and on the image cut one byte short of the fixed
// part (the short form: no parts); a wide-text case written at its own
// unit's width.
template <class C>
void check_exact_span() {
  blfx::encode_options o;
  if constexpr (requires { C::unit; }) {
    o.wide_char_width = static_cast<int>(C::unit);
  }
  const auto full = default_image<C>();
  blfx_fixed_checks::expect_exact_reencode<typename C::type>(full, o);
  blfx_fixed_checks::expect_exact_reencode<typename C::type>(cut(full, C::start - 1), o);
}

template <class C>
void check_visit() {
  const auto bytes = default_image<C>();
  const bool typed = blfx::visit(view_of(bytes), [](const auto& x) -> bool {
    return std::is_same_v<std::decay_t<decltype(x)>, typename C::type>;
  });
  EXPECT_TRUE(typed);
}

// An object whose header-version field (+6) names another header than its
// type's (2 for a version-1 or version-3 type, 1 for a version-2 type): the
// type's header is decoded anyway, the field is reported as found, the
// members and parts are as usual, and the object is flagged header_mismatch
// and nothing else (format-notes §9). The encoder writes the type's version
// back. A version-2 type's object whose reserved byte (+21) is not zero is
// flagged header_mismatch too, and the encoder writes the byte as zero.
template <class C>
void check_header_mismatch() {
  const auto parts = default_parts<C>();
  const auto canonical = var_image<C>(parts);
  const bool v2 = header_version_of<C>() == 2;
  auto in = canonical;
  const std::uint16_t other = v2 ? 1 : 2;
  put(in, 6, other, 2);
  const auto s = decode_ok<typename C::type>(in);
  EXPECT_EQ(s.anomalies, object_flags::header_mismatch | image_flags_of<C>());
  EXPECT_EQ(s.header.header_version, other);
  if (v2) {
    EXPECT_EQ(s.header.timestamp_status, hdr2_status);
    EXPECT_EQ(s.header.original_timestamp, std::optional<std::uint64_t>{hdr2_original});
  } else {
    EXPECT_EQ(s.header.client_index_or_static_size, word20_of<C>());
  }
  EXPECT_EQ(s.header.timestamp, hdr_timestamp);
  const auto expected = C::value(parts);
  EXPECT_TRUE(C::tie(s) == C::tie(expected));
  EXPECT_EQ(parts_of<C>(s), want_parts<C>(parts));
  EXPECT_TRUE(s.trailing.empty());
  EXPECT_EQ(encode(s), canonical);
  if (v2) {
    for (const std::uint8_t reserved : {std::uint8_t{1}, std::uint8_t{0x80}, std::uint8_t{0xFF}}) {
      auto dirty = canonical;
      put(dirty, 21, reserved, 1);
      const auto r = decode_ok<typename C::type>(dirty);
      EXPECT_EQ(r.anomalies, object_flags::header_mismatch) << int{reserved};
      EXPECT_EQ(r.header.header_version, 2u);
      EXPECT_TRUE(C::tie(r) == C::tie(expected)) << int{reserved};
      EXPECT_EQ(parts_of<C>(r), want_parts<C>(parts)) << int{reserved};
      EXPECT_EQ(encode(r), canonical) << int{reserved};
    }
  }
}

// The struct's own length members are ignored on encode: each is written
// from its part's size.
template <class C>
void check_lengths_from_parts() {
  const auto parts = default_parts<C>();
  auto s = C::value(parts);
  std::apply([](auto&... m) { ((m = static_cast<typename std::remove_cvref_t<decltype(m)>::value_type>(0x1234)), ...); },
             C::lengths(s));
  EXPECT_EQ(encode(s), var_image<C>(parts));
}

// A struct with no parts (not flagged short) is its whole fixed part with
// every length zero; flagged fixed_part_short and holding a part, it is
// refused: a struct with every member, and a decoded short object (cut one
// byte short of the fixed part, so it does not reach it) given the parts.
template <class C>
void check_absent_parts() {
  const auto parts = default_parts<C>();
  auto s = C::value(parts);
  std::apply([](auto&... p) { (p.reset(), ...); }, C::parts(s));
  EXPECT_EQ(encode(s), var_image<C>(make_parts(std::vector<std::size_t>(C::part_count, 0))));
  auto flagged = C::value(parts);
  flagged.anomalies = object_flags::fixed_part_short;
  auto size = flagged.encoded_size(blfx::encode_options{});
  ASSERT_FALSE(size.has_value());
  EXPECT_EQ(size.error().code, blfx::errc::invalid_object);
  auto short_one = decode_ok<typename C::type>(cut(default_image<C>(), C::start - 1));
  ASSERT_TRUE(blfx::has(short_one.anomalies, object_flags::fixed_part_short));
  const auto full = C::value(parts);
  C::parts(short_one) = C::parts(full);
  auto short_size = short_one.encoded_size(blfx::encode_options{});
  ASSERT_FALSE(short_size.has_value());
  EXPECT_EQ(short_size.error().code, blfx::errc::invalid_object);
}

// A struct flagged fixed_part_short is written short, so it must end below
// the fixed part (format-notes §11). The boundary pair: the image cut one
// byte short of the fixed part decodes short (last present member's end
// plus trailing bytes = fixed part - 1) and re-encodes to itself; with one
// more trailing byte it would reach the fixed part (a reader would take its
// length members as parts), so encoded_size() and encode_to() refuse it
// with invalid_object and nothing is written.
template <class C>
void check_short_reaching_fixed_part() {
  const auto almost = cut(default_image<C>(), C::start - 1);
  const auto s = decode_ok<typename C::type>(almost);
  ASSERT_TRUE(blfx::has(s.anomalies, object_flags::fixed_part_short));
  EXPECT_EQ(encode(s), almost);
  auto tail = bytes_of(s.trailing);
  tail.push_back(std::byte{0x5A});
  auto over = s;
  over.trailing = tail;
  auto size = over.encoded_size(blfx::encode_options{});
  ASSERT_FALSE(size.has_value());
  EXPECT_EQ(size.error().code, blfx::errc::invalid_object);
  std::vector<std::byte> out(C::start + 16, std::byte{0xEE});
  const auto before = out;
  auto e = over.encode_to(out, blfx::encode_options{});
  ASSERT_FALSE(e.has_value());
  EXPECT_EQ(e.error().code, blfx::errc::invalid_object);
  EXPECT_EQ(out, before);
}

// Non-zero gap and pointer-slot bytes decode as usual and re-encode as zero
// (format-notes §11: the canonical form).
template <class C>
void check_nonzero_gaps() {
  const auto parts = default_parts<C>();
  const auto canonical = var_image<C>(parts);
  auto dirty = canonical;
  const auto ms = C::members();
  std::size_t dirtied = 0;
  for (std::size_t g = header_size_of<C>(); g < C::start; ++g) {
    bool in_member = false;
    for (const var_member& m : ms) {
      in_member = in_member || (g >= m.offset && g < m.offset + m.width);
    }
    if (!in_member) {
      dirty[g] = std::byte{0xEE};
      ++dirtied;
    }
  }
  const auto s = decode_ok<typename C::type>(dirty);
  const auto expected = C::value(parts);
  EXPECT_TRUE(C::tie(s) == C::tie(expected));
  EXPECT_EQ(parts_of<C>(s), want_parts<C>(parts));
  EXPECT_EQ(encode(s), canonical);
  EXPECT_EQ(dirtied, C::gap_bytes);
}

#define BLFX_VARIABLE_TESTS(Suite, Case)                                      \
  TEST(Suite, EncodeMatchesHandImage) { check_encode<Case>(); }               \
  TEST(Suite, DecodeHandImage) { check_decode<Case>(); }                      \
  TEST(Suite, TruncatedAtEachMemberBoundary) { check_truncation<Case>(); }    \
  TEST(Suite, ByteIdentityAtEverySize) { check_every_size<Case>(); }          \
  TEST(Suite, ExactSpanReEncode) { check_exact_span<Case>(); }                \
  TEST(Suite, VisitTyped) { check_visit<Case>(); }                            \
  TEST(Suite, LengthMembersWrittenFromParts) { check_lengths_from_parts<Case>(); } \
  TEST(Suite, AbsentPartsWrittenEmpty) { check_absent_parts<Case>(); }        \
  TEST(Suite, HeaderVersionMismatchFlagged) { check_header_mismatch<Case>(); } \
  TEST(Suite, ShortStructReachingFixedPartRefused) { check_short_reaching_fixed_part<Case>(); } \
  TEST(RoundTrip, Suite) { check_roundtrip<Case>(); }

// For a type whose fixed part holds gap or pointer-slot bytes.
#define BLFX_VARIABLE_GAP_TEST(Suite, Case) \
  TEST(Suite, NonZeroGapsReEncodeAsZero) { check_nonzero_gaps<Case>(); }

}  // namespace blfx_variable_checks

#endif
