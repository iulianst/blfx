// The member read every typed decode shares (codec_fixed.hpp): an object
// holding the whole fixed part reads every member in place after one size
// check; a shorter one reads each member only when it holds all its bytes.
// Driven through a synthetic struct bound here, whose rows cover every
// member form (u8, u16, u32, u64, a double, a byte array, an array of u16
// and a nested structure with a gap), once ending exactly at its fixed size
// and once with tail padding. At every object size from 0 to the fixed size
// plus 8, each object an exact-size buffer of its own, both paths are
// compared with each other and with the hand table below: a member is
// present exactly when offset + width <= size, and holds the little-endian
// value of its bytes. The decode of every real typed struct at every size
// is checked against its own hand table in the objects_*_test.cpp suites.
#include "types/codec_common.hpp"
#include "types/codec_fixed.hpp"
#include "types/layout.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <tuple>
#include <vector>

namespace {

struct inner {
  std::uint8_t x = 0;
  std::uint32_t y = 0;
};

template <std::uint32_t Fixed>
struct probe {
  static constexpr std::uint32_t disk_fixed_size = Fixed;
  std::optional<std::uint8_t> a;
  std::optional<std::uint16_t> b;
  std::optional<std::uint32_t> c;
  std::optional<double> d;
  std::optional<std::array<std::byte, 3>> e;
  std::optional<std::array<std::uint16_t, 2>> f;
  std::optional<inner> g;
  std::optional<std::uint64_t> h;
};

using exact = probe<72>;   // the last member ends at the fixed size
using padded = probe<80>;  // eight bytes of tail padding

using mk = blfx::detail::member_kind;

inline constexpr blfx::detail::member_row inner_rows[] = {
    {"x", 0, 1, mk::u8, 0, 0},
    {"y", 4, 4, mk::u32, 4, 4},
};

inline constexpr blfx::detail::member_row probe_rows[] = {
    {"header", 0, 32, mk::bytes, 0, 0},  //
    {"a", 32, 1, mk::u8, 32, 32},        // gap at 33
    {"b", 34, 2, mk::u16, 34, 34},       //
    {"c", 36, 4, mk::u32, 36, 36},       //
    {"d", 40, 8, mk::f64, 40, 40},       //
    {"e", 48, 3, mk::bytes, 48, 48},     // gap at 51
    {"f", 52, 4, mk::bytes, 52, 52},     //
    {"g", 56, 8, mk::bytes, 56, 56},     // gap at 57..59 inside
    {"h", 64, 8, mk::u64, 64, 64},       // ends at 72
};

// The hand table: each member's offset and width, in member order.
struct spec {
  std::size_t offset;
  std::size_t width;
};
constexpr std::array<spec, 8> hand{{{32, 1}, {34, 2}, {36, 4}, {40, 8}, {48, 3}, {52, 4}, {56, 8}, {64, 8}}};

}  // namespace

namespace blfx::detail {

template <>
struct nested_binding<inner> {
  static constexpr const auto& rows = inner_rows;
  static constexpr std::uint32_t size = 8;
  template <class X>
  static auto members(X& s) noexcept {
    return std::tie(s.x, s.y);
  }
};

template <std::uint32_t Fixed>
struct binding<probe<Fixed>> {
  static constexpr const auto& rows = probe_rows;
  template <class X>
  static auto members(X& s) noexcept {
    return std::tie(s.a, s.b, s.c, s.d, s.e, s.f, s.g, s.h);
  }
};

}  // namespace blfx::detail

namespace {

namespace d = blfx::detail;

static_assert(d::rows_ok<exact>);
static_assert(d::rows_ok<padded>);

// Byte i of every image: distinct from its neighbours, never zero.
std::byte image_byte(std::size_t i) { return static_cast<std::byte>(0x80 | ((i * 37 + 11) & 0x7F)); }

std::uint64_t le(std::size_t offset, std::size_t width) {
  std::uint64_t v = 0;
  for (std::size_t i = 0; i < width; ++i) {
    v |= std::uint64_t{std::to_integer<std::uint8_t>(image_byte(offset + i))} << (8 * i);
  }
  return v;
}

std::array<bool, 8> presence(const auto& s) {
  return {s.a.has_value(), s.b.has_value(), s.c.has_value(), s.d.has_value(),
          s.e.has_value(), s.f.has_value(), s.g.has_value(), s.h.has_value()};
}

std::uint64_t bits(double v) {
  std::uint64_t u = 0;
  std::memcpy(&u, &v, sizeof u);
  return u;
}

// Each present member holds the little-endian value of its bytes.
void expect_values(const auto& s, std::size_t osz) {
  if (s.a) {
    EXPECT_EQ(*s.a, le(32, 1)) << osz;
  }
  if (s.b) {
    EXPECT_EQ(*s.b, le(34, 2)) << osz;
  }
  if (s.c) {
    EXPECT_EQ(*s.c, le(36, 4)) << osz;
  }
  if (s.d) {
    EXPECT_EQ(bits(*s.d), le(40, 8)) << osz;
  }
  if (s.e) {
    for (std::size_t i = 0; i < 3; ++i) {
      EXPECT_EQ((*s.e)[i], image_byte(48 + i)) << osz;
    }
  }
  if (s.f) {
    EXPECT_EQ((*s.f)[0], le(52, 2)) << osz;
    EXPECT_EQ((*s.f)[1], le(54, 2)) << osz;
  }
  if (s.g) {
    EXPECT_EQ(s.g->x, le(56, 1)) << osz;
    EXPECT_EQ(s.g->y, le(60, 4)) << osz;
  }
  if (s.h) {
    EXPECT_EQ(*s.h, le(64, 8)) << osz;
  }
}

void expect_same(const auto& x, const auto& y, std::size_t osz) {
  EXPECT_EQ(x.a, y.a) << osz;
  EXPECT_EQ(x.b, y.b) << osz;
  EXPECT_EQ(x.c, y.c) << osz;
  EXPECT_EQ(x.d.has_value(), y.d.has_value()) << osz;
  if (x.d && y.d) {
    EXPECT_EQ(bits(*x.d), bits(*y.d)) << osz;
  }
  EXPECT_EQ(x.e, y.e) << osz;
  EXPECT_EQ(x.f, y.f) << osz;
  EXPECT_EQ(x.g.has_value(), y.g.has_value()) << osz;
  if (x.g && y.g) {
    EXPECT_EQ(x.g->x, y.g->x) << osz;
    EXPECT_EQ(x.g->y, y.g->y) << osz;
  }
  EXPECT_EQ(x.h, y.h) << osz;
}

template <class S>
void check_every_size() {
  for (std::size_t osz = 0; osz <= S::disk_fixed_size + 8; ++osz) {
    // An exact-size buffer of its own, so a read past its end is a read
    // past the allocation (a sanitizer build reports it).
    std::vector<std::byte> bytes(osz);
    for (std::size_t i = 0; i < osz; ++i) {
      bytes[i] = image_byte(i);
    }
    d::typed_object t;
    t.bytes = std::span<const std::byte>{bytes.data(), bytes.size()};
    S fast;
    d::read_members(fast, t);
    S each;
    d::read_members_each(each, t);

    std::array<bool, 8> want{};
    for (std::size_t k = 0; k < hand.size(); ++k) {
      want[k] = hand[k].offset + hand[k].width <= osz;
    }
    EXPECT_EQ(presence(fast), want) << osz;
    EXPECT_EQ(presence(each), want) << osz;
    expect_values(fast, osz);
    expect_values(each, osz);
    expect_same(fast, each, osz);
  }
}

TEST(ReadMembers, EndingAtTheFixedSizeEverySize) { check_every_size<exact>(); }

TEST(ReadMembers, TailPaddedEverySize) { check_every_size<padded>(); }

}  // namespace
