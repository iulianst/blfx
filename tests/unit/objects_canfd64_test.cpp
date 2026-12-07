// The CAN FD 64 objects, types 101 (CAN_and_General §3.4) and 104 (§3.7),
// through the public API (docs/format-notes.md §13): typed encode in the
// full and compact forms against byte images written here by hand from the
// measured offsets, decode of those images and of every size and offset
// combination real logs hold, short objects cut at every member boundary,
// the trailing rule, the data gap (kept by the full form, flagged where no
// form keeps it, refused in the output only where the full form writes it
// back), a dangling offset, in-place encoding, and round trips
// through the writer and the reader. Every check runs for both types. Byte images use
// the helpers of fixed_object_checks.hpp: member k holds pattern_byte(k, i);
// data byte i is 0x40 + 3i; the extension block is E1 E2 E3 E4 F1 F2 F3 F4.
#include "fixed_object_checks.hpp"

#include <blfx/objects/can.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using namespace blfx_fixed_checks;
using blfx::fd64_form;

// ---------------------------------------------------------------------------
// One case per type, by hand from format-notes §13: number, fixed part (where
// the data starts), the C structure's size (the full form), member offsets
// and widths, where the valid data bytes and the extension data offset
// members are, and the struct with each member's pattern.

struct message_case {
  using type = blfx::can_fd_message64;
  static constexpr std::uint32_t number = 101;
  static constexpr std::size_t fixed = 72;
  static constexpr std::size_t full = 144;
  static constexpr std::size_t valid_at = 34;
  static constexpr std::size_t offset_at = 67;
  // FDF: bit 12 of the flags member at 44 (§3.4), so bit 4 of byte 45.
  static constexpr std::size_t fdf_byte = 45;
  static constexpr std::uint8_t fdf_mask = 0x10;
  static bool fdf(const type& s) { return s.flags && (*s.flags & 0x1000u) != 0; }
  static std::vector<member_spec> members() {
    return {{32, 1}, {33, 1}, {34, 1}, {35, 1}, {36, 4}, {40, 4}, {44, 4}, {48, 4},
            {52, 4}, {56, 4}, {60, 4}, {64, 2}, {66, 1}, {67, 1}, {68, 4}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint8_t>(1);
    s.dlc = pat<std::uint8_t>(2);
    s.valid_data_bytes = pat<std::uint8_t>(3);
    s.tx_count = pat<std::uint8_t>(4);
    s.id = pat<std::uint32_t>(5);
    s.frame_length = pat<std::uint32_t>(6);
    s.flags = pat<std::uint32_t>(7);
    s.btr_cfg_arb = pat<std::uint32_t>(8);
    s.btr_cfg_data = pat<std::uint32_t>(9);
    s.time_offset_brs_ns = pat<std::uint32_t>(10);
    s.time_offset_crc_del_ns = pat<std::uint32_t>(11);
    s.bit_count = pat<std::uint16_t>(12);
    s.dir = pat<std::uint8_t>(13);
    s.ext_data_offset = pat<std::uint8_t>(14);
    s.crc = pat<std::uint32_t>(15);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.dlc, s.valid_data_bytes, s.tx_count, s.id, s.frame_length, s.flags, s.btr_cfg_arb,
                    s.btr_cfg_data, s.time_offset_brs_ns, s.time_offset_crc_del_ns, s.bit_count, s.dir,
                    s.ext_data_offset, s.crc);
  }
};

struct error_frame_case {
  using type = blfx::can_fd_error_frame64;
  static constexpr std::uint32_t number = 104;
  static constexpr std::size_t fixed = 76;
  static constexpr std::size_t full = 152;
  static constexpr std::size_t valid_at = 34;
  static constexpr std::size_t offset_at = 42;
  // FDF: bit 0 of the extended flags member at 40 (§3.7).
  static constexpr std::size_t fdf_byte = 40;
  static constexpr std::uint8_t fdf_mask = 0x01;
  static bool fdf(const type& s) { return s.ext_flags && (*s.ext_flags & 0x0001u) != 0; }
  static std::vector<member_spec> members() {
    return {{32, 1}, {33, 1}, {34, 1}, {35, 1}, {36, 2}, {38, 2}, {40, 2}, {42, 1}, {43, 1},
            {44, 4}, {48, 4}, {52, 4}, {56, 4}, {60, 4}, {64, 4}, {68, 4}, {72, 2}, {74, 2}};
  }
  static type value() {
    type s;
    s.header = header_value();
    s.channel = pat<std::uint8_t>(1);
    s.dlc = pat<std::uint8_t>(2);
    s.valid_data_bytes = pat<std::uint8_t>(3);
    s.ecc = pat<std::uint8_t>(4);
    s.flags = pat<std::uint16_t>(5);
    s.error_code_ext = pat<std::uint16_t>(6);
    s.ext_flags = pat<std::uint16_t>(7);
    s.ext_data_offset = pat<std::uint8_t>(8);
    s.reserved1 = pat<std::uint8_t>(9);
    s.id = pat<std::uint32_t>(10);
    s.frame_length = pat<std::uint32_t>(11);
    s.btr_cfg_arb = pat<std::uint32_t>(12);
    s.btr_cfg_data = pat<std::uint32_t>(13);
    s.time_offset_brs_ns = pat<std::uint32_t>(14);
    s.time_offset_crc_del_ns = pat<std::uint32_t>(15);
    s.crc = pat<std::uint32_t>(16);
    s.error_position = pat<std::uint16_t>(17);
    s.reserved2 = pat<std::uint16_t>(18);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.dlc, s.valid_data_bytes, s.ecc, s.flags, s.error_code_ext, s.ext_flags,
                    s.ext_data_offset, s.reserved1, s.id, s.frame_length, s.btr_cfg_arb, s.btr_cfg_data,
                    s.time_offset_brs_ns, s.time_offset_crc_del_ns, s.crc, s.error_position, s.reserved2);
  }
};

// ---------------------------------------------------------------------------
// Images and values.

constexpr std::byte data_byte(std::size_t i) { return static_cast<std::byte>((0x40 + 3 * i) & 0xFF); }

inline std::vector<std::byte> data_of(std::size_t n) {
  std::vector<std::byte> d(n);
  for (std::size_t i = 0; i < n; ++i) {
    d[i] = data_byte(i);
  }
  return d;
}

constexpr blfx::can_fd_ext_frame_data ext_value{0xE4E3E2E1u, 0xF4F3F2F1u};
constexpr std::array<std::uint8_t, 8> ext_bytes{0xE1, 0xE2, 0xE3, 0xE4, 0xF1, 0xF2, 0xF3, 0xF4};

// The object of `osz` bytes (at least the fixed part): header, member
// patterns, the valid data bytes member `valid`, the offset member `offset`,
// data bytes 0..min(valid, 64) - 1 at the fixed part's end as far as the
// object holds them, and (when `block`) the extension block at `offset`.
// Every other byte is zero.
template <class C>
std::vector<std::byte> fd_image(std::size_t osz, std::size_t valid, std::size_t offset, bool block = true) {
  auto v = image(C::number, osz, C::members());
  put(v, C::valid_at, valid, 1);
  put(v, C::offset_at, offset, 1);
  for (std::size_t i = 0; i < std::min<std::size_t>(valid, 64) && C::fixed + i < osz; ++i) {
    v.at(C::fixed + i) = data_byte(i);
  }
  if (block) {
    for (std::size_t i = 0; i < 8; ++i) {
      v.at(offset + i) = static_cast<std::byte>(ext_bytes[i]);
    }
  }
  return v;
}

// The struct with the member patterns, the valid data bytes and offset
// members as given, and no data or block.
template <class C>
typename C::type with_members(std::size_t valid, std::size_t offset) {
  auto s = C::value();
  s.valid_data_bytes = static_cast<std::uint8_t>(valid);
  s.ext_data_offset = static_cast<std::uint8_t>(offset);
  return s;
}

// `n` bytes of `v` from `at`.
inline std::vector<std::byte> sub(const std::vector<std::byte>& v, std::size_t at, std::size_t n) {
  return bytes_of(std::span<const std::byte>(v).subspan(at, n));
}

template <class T>
std::vector<std::byte> encode_as(const T& s, fd64_form form) {
  blfx::encode_options o;
  o.can_fd_form = form;
  auto size = s.encoded_size(o);
  if (!size) {
    throw std::runtime_error(size.error().message);
  }
  std::vector<std::byte> out(static_cast<std::size_t>(size.value()), std::byte{0xFF});
  auto e = s.encode_to(out, o);
  if (!e) {
    throw std::runtime_error(e.error().message);
  }
  return out;
}

template <class T>
std::optional<std::vector<std::byte>> data_bytes(const T& s) {
  if (!s.data) {
    return std::nullopt;
  }
  return bytes_of(*s.data);
}

// The decoded struct's fields beyond the members.
template <class C>
void expect_decoded(const typename C::type& s, std::optional<std::size_t> data, bool ext, std::size_t trailing,
                    object_flags flags, const char* what) {
  if (data) {
    EXPECT_EQ(data_bytes(s), std::optional{data_of(*data)}) << what;
  } else {
    EXPECT_FALSE(s.data.has_value()) << what;
  }
  if (ext) {
    EXPECT_EQ(s.ext_frame_data, std::optional{ext_value}) << what;
  } else {
    EXPECT_FALSE(s.ext_frame_data.has_value()) << what;
  }
  EXPECT_EQ(s.trailing.size(), trailing) << what;
  EXPECT_EQ(s.anomalies, flags) << what;
}

// ---------------------------------------------------------------------------
// Shared checks.

// (a) Default encode (the full form): the struct with 8 data bytes and an
// extension block is the whole structure, data zero-filled to 64, the block
// at the fixed part + 64 and the offset naming it; the struct's own valid
// data bytes and offset members (patterns) are not written.
template <class C>
void check_encode() {
  EXPECT_EQ(static_cast<std::uint32_t>(C::type::type), C::number);
  EXPECT_EQ(C::type::disk_fixed_size, C::fixed);
  const auto d = data_of(8);
  auto s = C::value();
  s.data = d;
  s.ext_frame_data = ext_value;
  EXPECT_EQ(encode(s), fd_image<C>(C::full, 8, C::fixed + 64));
}

// (b) The full-form image decodes to every member, 8 data bytes, the block,
// the structure's tail padding (104: 148..151) as trailing, no anomaly, and
// re-encodes to itself.
template <class C>
void check_decode() {
  const auto bytes = fd_image<C>(C::full, 8, C::fixed + 64);
  const auto s = decode_ok<typename C::type>(bytes);
  expect_header<C>(s.header, C::full);
  auto want = with_members<C>(8, C::fixed + 64);
  EXPECT_TRUE(C::tie(s) == C::tie(want));
  EXPECT_EQ(presence(C::tie(s)), std::vector<bool>(C::members().size(), true));
  expect_decoded<C>(s, 8, true, C::full - (C::fixed + 72), object_flags::none, "full image");
  EXPECT_EQ(bytes_of(s.trailing), std::vector<std::byte>(C::full - (C::fixed + 72), std::byte{0}));
  EXPECT_EQ(encode(s), bytes);
}

// (c) The image cut at each member's start, and one byte short of each
// member's end and of the fixed part: the members it holds whole present,
// no data, no block (whatever the valid data bytes and offset members say:
// the offset names 40, inside every cut object from 48 bytes on),
// fixed_part_short, trailing from the last present member's end; each
// re-encodes to itself.
template <class C>
void check_truncation() {
  const auto full = fd_image<C>(C::full, 64, 40, false);
  const auto ms = C::members();
  std::vector<std::size_t> cuts{32, C::fixed - 1};
  for (const member_spec& m : ms) {
    cuts.push_back(m.offset);
    cuts.push_back(m.offset + m.width - 1);
  }
  for (std::size_t n : cuts) {
    const auto in = cut(full, n);
    const auto s = decode_ok<typename C::type>(in);
    std::vector<bool> want;
    std::size_t last_end = 32;
    for (const member_spec& m : ms) {
      want.push_back(m.offset + m.width <= n);
      if (m.offset + m.width <= n) {
        last_end = m.offset + m.width;
      }
    }
    EXPECT_EQ(presence(C::tie(s)), want) << "cut at " << n;
    EXPECT_FALSE(s.data.has_value()) << "cut at " << n;
    EXPECT_FALSE(s.ext_frame_data.has_value()) << "cut at " << n;
    EXPECT_EQ(s.trailing.size(), n - last_end) << "cut at " << n;
    EXPECT_EQ(s.anomalies, object_flags::fixed_part_short) << "cut at " << n;
    EXPECT_EQ(encode(s), in) << "cut at " << n;
    EXPECT_EQ(encode_as(s, fd64_form::compact), in) << "cut at " << n;
  }
  // The earlier members keep their values: cut at the last member's start.
  const auto last_in = cut(full, ms.back().offset);
  const auto last = decode_ok<typename C::type>(last_in);
  auto want = with_members<C>(64, 40);
  std::get<std::tuple_size_v<decltype(C::tie(want))> - 1>(C::tie(want)).reset();
  EXPECT_TRUE(C::tie(last) == C::tie(want));
}

// (d) Every size from the header's end to the full structure plus 8, every
// byte after the base header non-zero where no rule fixes it:
// - below the fixed part: decoded short and re-encoded byte for byte;
// - from the fixed part plus 8 up to the fixed part plus 72: the compact
//   form (valid data bytes = osz - fixed - 8, the block right after the
//   data, the offset naming it): decoded with every byte accounted for and
//   re-encoded byte for byte under compact;
// - from the fixed part to the fixed part plus 7: data filling the object,
//   offset 0, no block: re-encoded under compact with a zero block added
//   after the data (the compact form always holds one).
template <class C>
void check_every_size() {
  for (std::size_t osz = 32; osz <= C::full + 8; ++osz) {
    std::vector<std::byte> in(osz);
    for (std::size_t i = 0; i < osz; ++i) {
      in[i] = static_cast<std::byte>(0x80 | ((i * 37 + 11) & 0x7F));
    }
    put(in, 0, 0x4A424F4C, 4);
    put(in, 4, 32, 2);
    put(in, 6, 1, 2);
    put(in, 8, osz, 4);
    put(in, 12, C::number, 4);
    if (osz < C::fixed) {
      const auto s = decode_ok<typename C::type>(in);
      EXPECT_TRUE(blfx::has(s.anomalies, object_flags::fixed_part_short)) << osz;
      EXPECT_FALSE(s.data.has_value()) << osz;
      EXPECT_FALSE(s.ext_frame_data.has_value()) << osz;
      EXPECT_EQ(encode(s), in) << osz;
      continue;
    }
    if (osz < C::fixed + 8) {
      const std::size_t valid = osz - C::fixed;
      put(in, C::valid_at, valid, 1);
      put(in, C::offset_at, 0, 1);
      const auto s = decode_ok<typename C::type>(in);
      ASSERT_EQ(s.data.has_value(), true) << osz;
      EXPECT_EQ(bytes_of(*s.data), sub(in, C::fixed, osz - C::fixed)) << osz;
      EXPECT_FALSE(s.ext_frame_data.has_value()) << osz;
      EXPECT_TRUE(s.trailing.empty()) << osz;
      EXPECT_EQ(s.anomalies, object_flags::none) << osz;
      auto want = in;
      want.resize(osz + 8, std::byte{0});
      put(want, 8, osz + 8, 4);
      put(want, C::offset_at, osz, 1);
      EXPECT_EQ(encode_as(s, fd64_form::compact), want) << osz;
      continue;
    }
    if (osz > C::fixed + 72) {
      continue;  // past the compact form of 64 data bytes
    }
    const std::size_t valid = osz - C::fixed - 8;
    put(in, C::valid_at, valid, 1);
    put(in, C::offset_at, C::fixed + valid, 1);
    const auto s = decode_ok<typename C::type>(in);
    ASSERT_TRUE(s.data.has_value()) << osz;
    EXPECT_EQ(bytes_of(*s.data), sub(in, C::fixed, valid)) << osz;
    ASSERT_TRUE(s.ext_frame_data.has_value()) << osz;
    EXPECT_TRUE(s.trailing.empty()) << osz;
    EXPECT_EQ(s.anomalies, object_flags::none) << osz;
    EXPECT_EQ(encode_as(s, fd64_form::compact), in) << osz;
  }
}

// The struct's own valid data bytes and offset members are not written:
// they come from the data's size and the form.
template <class C>
void check_members_from_data() {
  const auto d = data_of(12);
  for (std::uint8_t v : {std::uint8_t{0}, std::uint8_t{0x33}, std::uint8_t{0xFF}}) {
    auto s = C::value();
    s.data = d;
    s.ext_frame_data = ext_value;
    s.valid_data_bytes = v;
    s.ext_data_offset = v;
    EXPECT_EQ(encode_as(s, fd64_form::full), fd_image<C>(C::full, 12, C::fixed + 64)) << int{v};
    EXPECT_EQ(encode_as(s, fd64_form::compact), fd_image<C>(C::fixed + 12 + 8, 12, C::fixed + 12)) << int{v};
    s.valid_data_bytes.reset();
    s.ext_data_offset.reset();
    EXPECT_EQ(encode_as(s, fd64_form::compact), fd_image<C>(C::fixed + 12 + 8, 12, C::fixed + 12)) << "absent";
  }
}

// Absent data is written as no data bytes; a struct flagged
// fixed_part_short (one that would otherwise be written as it was decoded)
// that holds data, a data gap or a block is refused.
template <class C>
void check_absent_data() {
  const auto s = C::value();
  EXPECT_EQ(encode_as(s, fd64_form::full), fd_image<C>(C::full, 0, 0, false));
  EXPECT_EQ(encode_as(s, fd64_form::compact), fd_image<C>(C::fixed + 8, 0, C::fixed, false));
  // A short struct that would be written as it is (it ends below the fixed
  // part), given data or a block.
  const auto short_in = cut(fd_image<C>(C::full, 0, 0, false), C::fixed - 8);
  const auto short_s = decode_ok<typename C::type>(short_in);
  ASSERT_EQ(encode(short_s), short_in);
  const auto d = data_of(3);
  auto with_data = short_s;
  with_data.data = d;
  auto with_block = short_s;
  with_block.ext_frame_data = ext_value;
  auto with_gap = short_s;
  with_gap.data_gap = d;
  for (const auto* x : {&with_data, &with_block, &with_gap}) {
    for (fd64_form f : {fd64_form::full, fd64_form::compact}) {
      blfx::encode_options o;
      o.can_fd_form = f;
      auto size = x->encoded_size(o);
      ASSERT_FALSE(size.has_value());
      EXPECT_EQ(size.error().code, blfx::errc::invalid_object);
    }
  }
}

// A struct flagged fixed_part_short is written short, so it must end below
// the fixed part. The image cut one byte short of the fixed part re-encodes
// to itself; with one more trailing byte it would reach the fixed part (a
// reader would take its valid data bytes and offset members), so it is
// refused with invalid_object and nothing is written.
template <class C>
void check_short_reaching_fixed_part() {
  const auto almost = cut(fd_image<C>(C::full, 64, 40, false), C::fixed - 1);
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
  std::vector<std::byte> out(C::full + 16, std::byte{0xEE});
  const auto before = out;
  auto e = over.encode_to(out, blfx::encode_options{});
  ASSERT_FALSE(e.has_value());
  EXPECT_EQ(e.error().code, blfx::errc::invalid_object);
  EXPECT_EQ(out, before);
}

// An object whose header-version field says 2: decoded with the type's
// header, flagged header_mismatch and nothing else, written back with
// version 1.
template <class C>
void check_header_mismatch() {
  const auto canonical = fd_image<C>(C::full, 8, C::fixed + 64);
  auto in = canonical;
  put(in, 6, 2, 2);
  const auto s = decode_ok<typename C::type>(in);
  EXPECT_EQ(s.anomalies, object_flags::header_mismatch);
  EXPECT_EQ(s.header.header_version, 2u);
  EXPECT_EQ(encode(s), canonical);
}

template <class C>
void check_visit() {
  const auto bytes = fd_image<C>(C::full, 8, C::fixed + 64);
  const bool typed = blfx::visit(view_of(bytes), [](const auto& x) -> bool {
    return std::is_same_v<std::decay_t<decltype(x)>, typename C::type>;
  });
  EXPECT_TRUE(typed);
}

// In place: a compact object with 5 trailing bytes, decoded from a buffer
// and its data copied out, is encoded into the same buffer, at the same
// place and shifted by 1, 3 and 7 bytes either way (the trailing bytes
// overlap their destination): the image each time. With its data still in
// the buffer it is refused with invalid_argument and nothing is written. A
// full-form object without a block (its trailing bytes right after the
// data) likewise, at the same place and shifted by 5 bytes either way.
template <class C>
void check_in_place() {
  auto image_bytes = fd_image<C>(C::fixed + 12 + 8 + 5, 12, C::fixed + 12);
  for (std::size_t i = 0; i < 5; ++i) {
    image_bytes[C::fixed + 20 + i] = static_cast<std::byte>(0x5A + i);
  }
  put(image_bytes, 8, image_bytes.size(), 4);
  const std::size_t osz = image_bytes.size();
  blfx::encode_options compact;
  compact.can_fd_form = fd64_form::compact;
  for (int shift : {0, 1, 3, 7, -1, -3, -7}) {
    std::vector<std::byte> buf(osz + 16, std::byte{0xEE});
    const std::size_t from = 8;
    std::copy(image_bytes.begin(), image_bytes.end(), buf.begin() + static_cast<std::ptrdiff_t>(from));
    auto s = decode_span<typename C::type>(std::span<const std::byte>(buf).subspan(from, osz));
    ASSERT_EQ(s.trailing.size(), 5u);
    const auto own = bytes_of(*s.data);
    s.data = own;
    const std::size_t to = static_cast<std::size_t>(static_cast<std::ptrdiff_t>(from) + shift);
    auto e = s.encode_to(std::span<std::byte>(buf).subspan(to, osz), compact);
    ASSERT_TRUE(e.has_value()) << e.error().message;
    EXPECT_EQ(sub(buf, to, osz), image_bytes)
        << "shift " << shift;
  }
  // The full form without a block: everything after the 8 data bytes is
  // trailing, written back right after the data, in place.
  {
    auto full = fd_image<C>(C::full, 8, 0, false);
    for (std::size_t i = C::fixed + 8; i < C::full; ++i) {
      full[i] = static_cast<std::byte>(0x90 + (i & 0x3F));
    }
    for (int shift : {0, 5, -5}) {
      std::vector<std::byte> buf(C::full + 16, std::byte{0xEE});
      const std::size_t from = 8;
      std::copy(full.begin(), full.end(), buf.begin() + static_cast<std::ptrdiff_t>(from));
      auto s = decode_span<typename C::type>(std::span<const std::byte>(buf).subspan(from, C::full));
      ASSERT_EQ(s.trailing.size(), C::full - C::fixed - 8);
      const auto own = bytes_of(*s.data);
      s.data = own;
      const std::size_t to = static_cast<std::size_t>(static_cast<std::ptrdiff_t>(from) + shift);
      auto e = s.encode_to(std::span<std::byte>(buf).subspan(to, C::full), blfx::encode_options{});
      ASSERT_TRUE(e.has_value()) << e.error().message;
      EXPECT_EQ(sub(buf, to, C::full), full) << "full, shift " << shift;
    }
  }
  for (fd64_form f : {fd64_form::full, fd64_form::compact}) {
    blfx::encode_options o;
    o.can_fd_form = f;
    std::vector<std::byte> big(C::full + 16);
    std::copy(image_bytes.begin(), image_bytes.end(), big.begin());
    const auto before = big;
    const auto t = decode_span<typename C::type>(std::span<const std::byte>(big).first(osz));
    auto e = t.encode_to(big, o);
    ASSERT_FALSE(e.has_value());
    EXPECT_EQ(e.error().code, blfx::errc::invalid_argument);
    EXPECT_EQ(big, before);
  }
}

// Written twice through the writer at compression levels 0 and 6, in the
// writer's default form (full) and in the compact form, read back: each
// object is the hand image and decodes to the struct's values.
template <class C>
void check_roundtrip(fd64_form form) {
  const auto d = data_of(12);
  auto value = C::value();
  value.data = d;
  value.ext_frame_data = ext_value;
  const auto expected_bytes = form == fd64_form::full ? fd_image<C>(C::full, 12, C::fixed + 64)
                                                      : fd_image<C>(C::fixed + 20, 12, C::fixed + 12);
  for (int level : {0, 6}) {
    blfx::writer_options o;
    o.compression_level = level;
    if (form == fd64_form::compact) {
      o.can_fd_form = fd64_form::compact;
    }
    auto sw = blfx::test::make_sink_writer(o);
    for (int i = 0; i < 2; ++i) {
      auto w = sw->write(value);
      ASSERT_TRUE(w.has_value()) << w.error().message;
    }
    ASSERT_TRUE(sw->close().has_value());
    auto r = blfx::reader::open(blfx::make_memory_source(sw.bytes()));
    ASSERT_TRUE(r.has_value()) << r.error().message;
    for (int i = 0; i < 2; ++i) {
      auto n = r.value().next();
      ASSERT_TRUE(n.has_value() && n.value().has_value()) << "level " << level;
      EXPECT_EQ(bytes_of(n.value()->bytes()), expected_bytes) << "level " << level;
      auto got = blfx::decode<typename C::type>(*n.value());
      ASSERT_TRUE(got.has_value());
      const auto offset = form == fd64_form::full ? C::fixed + 64 : C::fixed + 12;
      auto want = with_members<C>(12, offset);
      EXPECT_TRUE(C::tie(got.value()) == C::tie(want));
      EXPECT_EQ(data_bytes(got.value()), std::optional{d});
      EXPECT_EQ(got.value().ext_frame_data, std::optional{ext_value});
    }
    auto end = r.value().next();
    ASSERT_TRUE(end.has_value());
    EXPECT_FALSE(end.value().has_value());
  }
}

// expect_exact_reencode (fixed_object_checks.hpp) on the full-form hand
// image and on that image cut one byte short of the fixed part (the short
// form).
template <class C>
void check_exact_span() {
  const auto full = fd_image<C>(C::full, 8, C::fixed + 64);
  expect_exact_reencode<typename C::type>(full);
  expect_exact_reencode<typename C::type>(cut(full, C::fixed - 1));
}

#define BLFX_FD64_TESTS(Suite, Case)                                                              \
  TEST(Suite, EncodeMatchesHandImage) { check_encode<Case>(); }                                   \
  TEST(Suite, DecodeHandImage) { check_decode<Case>(); }                                          \
  TEST(Suite, TruncatedAtEachMemberBoundary) { check_truncation<Case>(); }                        \
  TEST(Suite, ByteIdentityAtEverySize) { check_every_size<Case>(); }                              \
  TEST(Suite, ExactSpanReEncode) { check_exact_span<Case>(); }                                    \
  TEST(Suite, LengthMembersWrittenFromData) { check_members_from_data<Case>(); }                  \
  TEST(Suite, AbsentDataWrittenEmpty) { check_absent_data<Case>(); }                              \
  TEST(Suite, ShortStructReachingFixedPartRefused) { check_short_reaching_fixed_part<Case>(); }   \
  TEST(Suite, HeaderVersionMismatchFlagged) { check_header_mismatch<Case>(); }                    \
  TEST(Suite, VisitTyped) { check_visit<Case>(); }                                                \
  TEST(Suite, InPlaceEncode) { check_in_place<Case>(); }                                          \
  TEST(RoundTrip, Suite) { check_roundtrip<Case>(fd64_form::full); }                              \
  TEST(RoundTrip, Suite##Compact) { check_roundtrip<Case>(fd64_form::compact); }

BLFX_FD64_TESTS(CanFdMessage64, message_case)
BLFX_FD64_TESTS(CanFdErrorFrame64, error_frame_case)

// ---------------------------------------------------------------------------
// The forms and the observed objects (format-notes §13).

// A type-101 object with 8 data bytes and its extension block at 80, 88
// bytes long: the block is read from 80, where the offset points (measured
// from the object's start), not from the structure's own place (136, past
// this object's end).
TEST(CanFd64, AbiExample) {
  const auto in = fd_image<message_case>(88, 8, 80);
  const auto s = decode_ok<blfx::can_fd_message64>(in);
  expect_decoded<message_case>(s, 8, true, 0, object_flags::none, "abi example");
  EXPECT_EQ(s.ext_data_offset, std::optional<std::uint8_t>{80});
  EXPECT_EQ(encode_as(s, fd64_form::compact), in);
}

// Every (object size, DLC, valid data bytes, offset) combination real logs
// hold, built by hand: the block right after the data, the offset naming
// it, FDF set (101: flags bit 12, §3.4; 104: extended flags bit 0, §3.7).
// Each decodes with the data, the block, FDF, no data gap, no trailing
// bytes and no anomaly, and re-encodes under compact byte for byte.
template <class C>
void check_observed(std::size_t osz, std::uint8_t dlc, std::size_t valid, std::size_t offset) {
  auto in = fd_image<C>(osz, valid, offset);
  put(in, 33, dlc, 1);
  in[C::fdf_byte] |= static_cast<std::byte>(C::fdf_mask);
  const auto s = decode_ok<typename C::type>(in);
  const std::string what = "osz " + std::to_string(osz);
  expect_decoded<C>(s, valid, true, 0, object_flags::none, what.c_str());
  EXPECT_EQ(s.dlc, std::optional<std::uint8_t>{dlc}) << what;
  EXPECT_TRUE(C::fdf(s)) << what;
  EXPECT_FALSE(s.data_gap.has_value()) << what;
  EXPECT_EQ(encode_as(s, fd64_form::compact), in) << what;
}

TEST(CanFd64, ObservedTuples) {
  // Type 101.
  check_observed<message_case>(84, 4, 4, 76);
  check_observed<message_case>(88, 8, 8, 80);
  check_observed<message_case>(92, 9, 12, 84);
  check_observed<message_case>(96, 10, 16, 88);
  check_observed<message_case>(104, 12, 24, 96);
  check_observed<message_case>(144, 15, 64, 136);
  // Type 104.
  check_observed<error_frame_case>(84, 0, 0, 76);
  check_observed<error_frame_case>(92, 8, 8, 84);
  check_observed<error_frame_case>(96, 9, 12, 88);
  check_observed<error_frame_case>(108, 12, 24, 100);
  check_observed<error_frame_case>(148, 15, 64, 140);
}

// The full form, byte by byte: 144 / 152 bytes; with a block, the block at
// 136 / 140 and the offset 136 / 140; without, the offset 0 and zeros there.
// Data of 3 bytes, the rest of the 64 zero.
template <class C>
void check_full_form() {
  const auto d = data_of(3);
  auto s = C::value();
  s.data = d;
  s.ext_frame_data = ext_value;
  auto with_block = fd_image<C>(C::full, 3, C::fixed + 64);
  EXPECT_EQ(with_block.size(), C::full);
  EXPECT_EQ(std::to_integer<int>(with_block[C::offset_at]), static_cast<int>(C::fixed + 64));
  EXPECT_EQ(encode_as(s, fd64_form::full), with_block);
  s.ext_frame_data.reset();
  auto without = fd_image<C>(C::full, 3, 0, false);
  EXPECT_EQ(encode_as(s, fd64_form::full), without);
  // Both decode back as written, and re-encode to themselves.
  const auto a = decode_ok<typename C::type>(with_block);
  expect_decoded<C>(a, 3, true, C::full - (C::fixed + 72), object_flags::none, "full with block");
  EXPECT_EQ(encode_as(a, fd64_form::full), with_block);
  const auto b = decode_ok<typename C::type>(without);
  expect_decoded<C>(b, 3, false, C::full - (C::fixed + 3), object_flags::none, "full without block");
  EXPECT_EQ(encode_as(b, fd64_form::full), without);
}

TEST(CanFd64, FullFormBytes) {
  check_full_form<message_case>();
  check_full_form<error_frame_case>();
}

// The compact form, byte by byte: the data (12 bytes), the block right after
// it (zeros without one), the offset naming it, nothing else.
template <class C>
void check_compact_form() {
  const auto d = data_of(12);
  auto s = C::value();
  s.data = d;
  s.ext_frame_data = ext_value;
  const auto with_block = fd_image<C>(C::fixed + 20, 12, C::fixed + 12);
  EXPECT_EQ(encode_as(s, fd64_form::compact), with_block);
  s.ext_frame_data.reset();
  const auto zero_block = fd_image<C>(C::fixed + 20, 12, C::fixed + 12, false);
  EXPECT_EQ(encode_as(s, fd64_form::compact), zero_block);
  const auto b = decode_ok<typename C::type>(zero_block);
  ASSERT_TRUE(b.ext_frame_data.has_value());
  EXPECT_EQ(*b.ext_frame_data, blfx::can_fd_ext_frame_data{});
  // 64 data bytes: the compact form is the full form's size and layout
  // (type 104 without its tail padding).
  const auto d64 = data_of(64);
  s.data = d64;
  s.ext_frame_data = ext_value;
  EXPECT_EQ(encode_as(s, fd64_form::compact), fd_image<C>(C::fixed + 72, 64, C::fixed + 64));
}

TEST(CanFd64, CompactFormBytes) {
  check_compact_form<message_case>();
  check_compact_form<error_frame_case>();
}

// A full-form object with offset 0 and non-zero bytes after the data (the
// structure's unused data bytes and its block, which the reference library
// writes and reads back as they are): no block, every byte after the data
// is trailing, and the full form gives the object back byte for byte.
template <class C>
void check_offset_zero_keeps_bytes() {
  auto in = fd_image<C>(C::full, 8, 0, false);
  for (std::size_t i = C::fixed + 8; i < C::full; ++i) {
    in[i] = static_cast<std::byte>(0x90 + (i & 0x3F));
  }
  const auto s = decode_ok<typename C::type>(in);
  expect_decoded<C>(s, 8, false, C::full - (C::fixed + 8), object_flags::none, "offset 0");
  EXPECT_EQ(encode_as(s, fd64_form::full), in);
}

TEST(CanFd64, OffsetZeroFullFormKeepsEveryByte) {
  check_offset_zero_keeps_bytes<message_case>();
  check_offset_zero_keeps_bytes<error_frame_case>();
}

// The image `base` with byte `value` from the data's end (the fixed part +
// `valid`) up to `offset`: a data gap before the block.
template <class C>
std::vector<std::byte> with_gap(std::vector<std::byte> base, std::size_t valid, std::size_t offset,
                                std::byte value) {
  for (std::size_t i = C::fixed + valid; i < offset; ++i) {
    base[i] = value;
  }
  return base;
}

// A full-structure object (144 / 152 bytes, 8 data bytes, the block at the
// fixed part + 64) with 0xAA in the structure's unused data bytes: the data
// gap is those 56 bytes, nothing is flagged, and the full form gives the
// object back byte for byte. The compact form writes no gap: the data, the
// block right after it, the trailing bytes.
template <class C>
void check_gap_kept() {
  const auto in = with_gap<C>(fd_image<C>(C::full, 8, C::fixed + 64), 8, C::fixed + 64, std::byte{0xAA});
  const auto s = decode_ok<typename C::type>(in);
  expect_decoded<C>(s, 8, true, C::full - (C::fixed + 72), object_flags::none, "gap kept");
  ASSERT_TRUE(s.data_gap.has_value());
  EXPECT_EQ(bytes_of(*s.data_gap), std::vector<std::byte>(56, std::byte{0xAA}));
  EXPECT_EQ(encode_as(s, fd64_form::full), in);
  // Under compact: the data, the block, the trailing bytes (104: the
  // structure's 4 bytes of tail padding).
  EXPECT_EQ(encode_as(s, fd64_form::compact), fd_image<C>(C::fixed + 16 + (C::full - C::fixed - 72), 8, C::fixed + 8));
}

TEST(CanFd64, GapBeforeFullFormBlockKept) {
  check_gap_kept<message_case>();
  check_gap_kept<error_frame_case>();
}

// A data gap before a block that is not at the fixed part + 64: 8 data
// bytes, then 0xAA up to the block at 200 (osz 208), or up to the block at
// the fixed part + 16 (osz fixed + 24). The gap is decoded and the object
// flagged data_gap_dropped; the full form writes zeros there (the block at
// the fixed part + 64) and the compact form leaves it out. The same objects
// with a zero gap are not flagged.
template <class C>
void check_gap_dropped() {
  for (const auto& [osz, offset] : {std::pair<std::size_t, std::size_t>{208, 200},
                                    std::pair<std::size_t, std::size_t>{C::fixed + 24, C::fixed + 16}}) {
    const std::string what = "offset " + std::to_string(offset);
    const auto zero = fd_image<C>(osz, 8, offset);
    const auto dirty = with_gap<C>(zero, 8, offset, std::byte{0xAA});
    const auto s = decode_ok<typename C::type>(dirty);
    expect_decoded<C>(s, 8, true, 0, object_flags::data_gap_dropped, what.c_str());
    ASSERT_TRUE(s.data_gap.has_value()) << what;
    EXPECT_EQ(bytes_of(*s.data_gap), std::vector<std::byte>(offset - C::fixed - 8, std::byte{0xAA})) << what;
    EXPECT_EQ(encode_as(s, fd64_form::full), fd_image<C>(C::full, 8, C::fixed + 64)) << what;
    EXPECT_EQ(encode_as(s, fd64_form::compact), fd_image<C>(C::fixed + 16, 8, C::fixed + 8)) << what;
    const auto z = decode_ok<typename C::type>(zero);
    expect_decoded<C>(z, 8, true, 0, object_flags::none, what.c_str());
    ASSERT_TRUE(z.data_gap.has_value()) << what;
    EXPECT_EQ(bytes_of(*z.data_gap), std::vector<std::byte>(offset - C::fixed - 8, std::byte{0})) << what;
    EXPECT_EQ(encode_as(z, fd64_form::full), fd_image<C>(C::full, 8, C::fixed + 64)) << what;
  }
}

TEST(CanFd64, GapBeforeOtherBlockFlagged) {
  check_gap_dropped<message_case>();
  check_gap_dropped<error_frame_case>();
}

// The data gap lying in the output buffer, as after a decode in place: the
// full-structure object with a 0xAA gap, its data copied out, encoded under
// the full form (which writes the gap back) into the buffer it was decoded
// from (in place and shifted by 5 bytes either way) is refused with
// invalid_argument and nothing is written. With the gap copied out too, it
// is written: the object back.
template <class C>
void check_gap_in_output() {
  const auto in = with_gap<C>(fd_image<C>(C::full, 8, C::fixed + 64), 8, C::fixed + 64, std::byte{0xAA});
  for (int shift : {0, 5, -5}) {
    std::vector<std::byte> buf(C::full + 16, std::byte{0xEE});
    const std::size_t from = 8;
    std::copy(in.begin(), in.end(), buf.begin() + static_cast<std::ptrdiff_t>(from));
    auto s = decode_span<typename C::type>(std::span<const std::byte>(buf).subspan(from, C::full));
    ASSERT_TRUE(s.data_gap.has_value());
    const auto own = bytes_of(*s.data);
    s.data = own;
    const std::size_t to = static_cast<std::size_t>(static_cast<std::ptrdiff_t>(from) + shift);
    const auto before = buf;
    auto refused = s.encode_to(std::span<std::byte>(buf).subspan(to, C::full), blfx::encode_options{});
    ASSERT_FALSE(refused.has_value()) << "shift " << shift;
    EXPECT_EQ(refused.error().code, blfx::errc::invalid_argument) << "shift " << shift;
    EXPECT_EQ(buf, before) << "shift " << shift;
    const auto own_gap = bytes_of(*s.data_gap);
    s.data_gap = own_gap;
    auto e = s.encode_to(std::span<std::byte>(buf).subspan(to, C::full), blfx::encode_options{});
    ASSERT_TRUE(e.has_value()) << e.error().message;
    EXPECT_EQ(sub(buf, to, C::full), in) << "shift " << shift;
  }
}

TEST(CanFd64, GapInOutputRefused) {
  check_gap_in_output<message_case>();
  check_gap_in_output<error_frame_case>();
}

// One in-place encode: `in` copied into a buffer at 8, decoded there (its
// data copied out when `own_data`), encoded under `form` into the same
// buffer shifted by `shift`, into a span of the structure's size. Returns
// the encode's result, the buffer before the encode and the buffer after.
struct in_place_run {
  blfx::result<void> result;
  std::vector<std::byte> before;
  std::vector<std::byte> after;
  std::size_t to = 0;
};

template <class C>
in_place_run encode_in_place(const std::vector<std::byte>& in, int shift, fd64_form form, bool own_data) {
  std::vector<std::byte> buf(C::full + 16, std::byte{0xEE});
  const std::size_t from = 8;
  std::copy(in.begin(), in.end(), buf.begin() + static_cast<std::ptrdiff_t>(from));
  auto s = decode_span<typename C::type>(std::span<const std::byte>(buf).subspan(from, in.size()));
  std::vector<std::byte> own;
  if (own_data && s.data) {
    own = bytes_of(*s.data);
    s.data = own;
  }
  const std::size_t to = static_cast<std::size_t>(static_cast<std::ptrdiff_t>(from) + shift);
  blfx::encode_options o;
  o.can_fd_form = form;
  in_place_run run{blfx::result<void>{}, buf, {}, to};
  run.result = s.encode_to(std::span<std::byte>(buf).subspan(to, C::full), o);
  run.after = std::move(buf);
  return run;
}

// A data gap lying in the output buffer that the encode does not write
// back is no reason to refuse ("copy the data out, then encode in place"):
// - the full-structure object with a 0xAA gap, its data copied out, in the
//   compact form (which never writes the gap): the compact image;
// - a full-structure object with no data (valid data bytes 0) and its block
//   at the fixed part + 64, a 64-byte zero gap, in the compact form: the
//   compact image; in the full form the gap fills the data array exactly,
//   so the full form writes it back and it stays invalid_argument, nothing
//   written;
// - 8 data bytes (copied out), the block at the fixed part + 24 (a 16-byte
//   zero gap that no form writes back), the object the fixed part + 32
//   long: the full-structure image in the full form, the compact image in
//   the compact form.
// In place and shifted by 5 bytes either way; the buffer past the image is
// untouched.
template <class C>
void check_gap_in_output_unwritten() {
  const auto expect_written = [](const in_place_run& run, const std::vector<std::byte>& image, const char* what,
                                 int shift) {
    ASSERT_TRUE(run.result.has_value()) << what << ", shift " << shift << ": " << run.result.error().message;
    EXPECT_EQ(sub(run.after, run.to, image.size()), image) << what << ", shift " << shift;
    const std::size_t end = run.to + image.size();
    EXPECT_EQ(sub(run.after, end, run.after.size() - end), sub(run.before, end, run.before.size() - end))
        << what << ", shift " << shift;
    EXPECT_EQ(sub(run.after, 0, run.to), sub(run.before, 0, run.to)) << what << ", shift " << shift;
  };
  const std::size_t tail = C::full - C::fixed - 72;  // the structure's tail padding (104: 4)
  for (int shift : {0, 5, -5}) {
    const auto dirty = with_gap<C>(fd_image<C>(C::full, 8, C::fixed + 64), 8, C::fixed + 64, std::byte{0xAA});
    expect_written(encode_in_place<C>(dirty, shift, fd64_form::compact, true),
                   fd_image<C>(C::fixed + 16 + tail, 8, C::fixed + 8), "0xAA gap, compact", shift);

    const auto empty = fd_image<C>(C::full, 0, C::fixed + 64);
    expect_written(encode_in_place<C>(empty, shift, fd64_form::compact, false),
                   fd_image<C>(C::fixed + 8 + tail, 0, C::fixed), "no data, compact", shift);
    const auto refused = encode_in_place<C>(empty, shift, fd64_form::full, false);
    ASSERT_FALSE(refused.result.has_value()) << "no data, full, shift " << shift;
    EXPECT_EQ(refused.result.error().code, blfx::errc::invalid_argument) << "no data, full, shift " << shift;
    EXPECT_EQ(refused.after, refused.before) << "no data, full, shift " << shift;

    const auto other = fd_image<C>(C::fixed + 32, 8, C::fixed + 24);
    expect_written(encode_in_place<C>(other, shift, fd64_form::full, true), fd_image<C>(C::full, 8, C::fixed + 64),
                   "block at F + 24, full", shift);
    expect_written(encode_in_place<C>(other, shift, fd64_form::compact, true),
                   fd_image<C>(C::fixed + 16, 8, C::fixed + 8), "block at F + 24, compact", shift);
  }
}

TEST(CanFdMessage64, GapInOutputNotWritten) { check_gap_in_output_unwritten<message_case>(); }
TEST(CanFdErrorFrame64, GapInOutputNotWritten) { check_gap_in_output_unwritten<error_frame_case>(); }

// A dangling offset: 8 data bytes, the offset 250 (its block would end past
// the 144-byte object), bytes 0x90.. after the data. No block, nothing
// flagged, everything after the data trailing. Written in the form asked
// for: the full form writes the offset 0 and the trailing bytes right after
// the data (the object back with the offset 0, widened to the structure for
// 104); the compact form writes a zero block right after the data, the
// offset naming it, then the trailing bytes.
template <class C>
void check_dangling_offset() {
  auto in = fd_image<C>(144, 8, 250, false);
  for (std::size_t i = C::fixed + 8; i < 144; ++i) {
    in[i] = static_cast<std::byte>(0x90 + (i & 0x3F));
  }
  const std::size_t trailing = 144 - C::fixed - 8;
  const auto s = decode_ok<typename C::type>(in);
  expect_decoded<C>(s, 8, false, trailing, object_flags::none, "dangling offset");
  EXPECT_EQ(bytes_of(s.trailing), sub(in, C::fixed + 8, trailing));
  EXPECT_FALSE(s.data_gap.has_value());
  EXPECT_EQ(s.ext_data_offset, std::optional<std::uint8_t>{250});

  auto full = in;
  put(full, C::offset_at, 0, 1);
  if (full.size() < C::full) {
    full.resize(C::full, std::byte{0});
    put(full, 8, C::full, 4);
  }
  EXPECT_EQ(encode_as(s, fd64_form::full), full);

  auto compact = fd_image<C>(C::fixed + 16 + trailing, 8, C::fixed + 8, false);
  std::copy(s.trailing.begin(), s.trailing.end(), compact.begin() + static_cast<std::ptrdiff_t>(C::fixed + 16));
  EXPECT_EQ(encode_as(s, fd64_form::compact), compact);
}

TEST(CanFd64, DanglingOffsetRewritten) {
  check_dangling_offset<message_case>();
  check_dangling_offset<error_frame_case>();
}

// Bytes after the block are trailing: written after the block in both
// forms (in the full form after the block at the fixed part + 64, then
// widened to the structure when shorter).
template <class C>
void check_trailing_after_block() {
  auto in = fd_image<C>(C::fixed + 12 + 8 + 5, 12, C::fixed + 12);
  for (std::size_t i = 0; i < 5; ++i) {
    in[C::fixed + 20 + i] = static_cast<std::byte>(0x5A + i);
  }
  const auto s = decode_ok<typename C::type>(in);
  expect_decoded<C>(s, 12, true, 5, object_flags::none, "trailing after block");
  EXPECT_EQ(encode_as(s, fd64_form::compact), in);
  auto full = fd_image<C>(C::fixed + 72 + 5, 12, C::fixed + 64);
  for (std::size_t i = 0; i < 5; ++i) {
    full[C::fixed + 72 + i] = static_cast<std::byte>(0x5A + i);
  }
  if (full.size() < C::full) {
    full.resize(C::full, std::byte{0});
    put(full, 8, C::full, 4);
  }
  EXPECT_EQ(encode_as(s, fd64_form::full), full);
}

TEST(CanFd64, TrailingAfterBlock) {
  check_trailing_after_block<message_case>();
  check_trailing_after_block<error_frame_case>();
}

// A block that starts 4 bytes before the data's end: read there, flagged
// ext_overlaps, and the trailing bytes start at the block's end.
template <class C>
void check_straddling_block() {
  const std::size_t offset = C::fixed + 8 - 4;
  auto in = fd_image<C>(C::fixed + 8 + 4 + 3, 8, offset, false);
  for (std::size_t i = 0; i < 8; ++i) {
    in[offset + i] = static_cast<std::byte>(ext_bytes[i]);
  }
  for (std::size_t i = 0; i < 3; ++i) {
    in[C::fixed + 12 + i] = std::byte{0x77};
  }
  const auto s = decode_ok<typename C::type>(in);
  EXPECT_EQ(s.ext_frame_data, std::optional{ext_value});
  EXPECT_EQ(s.anomalies, object_flags::ext_overlaps);
  ASSERT_TRUE(s.data.has_value());
  EXPECT_EQ(bytes_of(*s.data), sub(in, C::fixed, 8));
  EXPECT_EQ(bytes_of(s.trailing), std::vector<std::byte>(3, std::byte{0x77}));
}

TEST(CanFd64, BlockStraddlingDataEnd) {
  check_straddling_block<message_case>();
  check_straddling_block<error_frame_case>();
}

// A form value outside the enumeration is invalid_argument, from
// encoded_size() and encode_to() (nothing written), for a struct of the
// whole fixed part and for a short one (flagged fixed_part_short, which no
// form changes): the form is checked first.
template <class C>
void check_unknown_form() {
  const auto short_s = decode_ok<typename C::type>(cut(fd_image<C>(C::full, 0, 0, false), C::fixed - 8));
  ASSERT_TRUE(blfx::has(short_s.anomalies, object_flags::fixed_part_short));
  ASSERT_TRUE(short_s.encoded_size(blfx::encode_options{}).has_value());
  blfx::encode_options o;
  o.can_fd_form = static_cast<fd64_form>(7);
  for (const auto& s : {C::value(), short_s}) {
    auto size = s.encoded_size(o);
    ASSERT_FALSE(size.has_value());
    EXPECT_EQ(size.error().code, blfx::errc::invalid_argument);
    std::vector<std::byte> out(C::full + 16, std::byte{0xEE});
    const auto before = out;
    auto e = s.encode_to(out, o);
    ASSERT_FALSE(e.has_value());
    EXPECT_EQ(e.error().code, blfx::errc::invalid_argument);
    EXPECT_EQ(out, before);
  }
}

TEST(CanFd64, UnknownFormRefused) {
  check_unknown_form<message_case>();
  check_unknown_form<error_frame_case>();
}

}  // namespace
