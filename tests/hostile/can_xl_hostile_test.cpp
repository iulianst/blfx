// Hostile inputs of the CAN XL objects (types 139 and 140; CAN_and_General
// §3.39, §3.40, 2026 edition; docs/format-notes.md §9, §11), through the
// public API: the shared length-member checks of variable_hostile_checks.hpp
// (a data length past the object is corrupt_object and nothing past the
// object is read; an object ending inside its fixed part has no data), then
// the header's own fields: a header version other than 3 is decoded by the
// type's header and flagged header_mismatch; the static size at +20 is
// reported as found and never used to find the data; bytes after the data
// are trailing bytes, written back; data above 2048 bytes is decoded and
// flagged exceeds_documented_max.
#include "variable_hostile_checks.hpp"

#include <blfx/objects/can.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace {

using namespace blfx_variable_hostile;

struct can_xl_frame {
  using type = blfx::can_xl_channel_frame;
  static constexpr std::uint32_t number = 139;
  static constexpr std::uint16_t header_version = 3;
  static constexpr std::size_t start = 136;
  static std::vector<length_member> lengths() { return {{52, 2}}; }
  static bool any_part(const type& s) { return s.data.has_value(); }
  static std::vector<std::size_t> gaps() { return {35, 42, 43, 49, 59, 65, 66, 67}; }
};
struct can_xl_error_frame {
  using type = blfx::can_xl_channel_error_frame;
  static constexpr std::uint32_t number = 140;
  static constexpr std::uint16_t header_version = 3;
  static constexpr std::size_t start = 144;
  static std::vector<length_member> lengths() { return {{60, 2}}; }
  static bool any_part(const type& s) { return s.data.has_value(); }
  static std::vector<std::size_t> gaps() { return {33, 34, 35, 67, 78, 79, 92, 93, 94, 95}; }
};

}  // namespace

BLFX_VARIABLE_HOSTILE_TESTS(CanXlFrameHostile, can_xl_frame)
BLFX_VARIABLE_HOSTILE_TESTS(CanXlErrorFrameHostile, can_xl_error_frame)

namespace {

template <class S>
S decoded(const std::vector<std::byte>& bytes) {
  auto d = blfx::decode<S>(view_of(bytes));
  if (!d) {
    throw std::runtime_error(d.error().message);
  }
  return std::move(d).value();
}

template <class S>
std::vector<std::byte> encoded(const S& s) {
  auto size = s.encoded_size(blfx::encode_options{});
  if (!size) {
    throw std::runtime_error(size.error().message);
  }
  std::vector<std::byte> out(static_cast<std::size_t>(size.value()));
  if (auto e = s.encode_to(out, blfx::encode_options{}); !e) {
    throw std::runtime_error(e.error().message);
  }
  return out;
}

// An object of C with `length` data bytes 0xD0.. and `tail` trailing bytes
// 0x7E, its data length member saying `length`, +20 the static size, its
// gaps zero (as an encode writes them); a type-139 object a CAN XL frame
// (flags bit 22) of DLC length - 1, so no relation is broken.
template <class C>
std::vector<std::byte> with_data(std::size_t length, std::size_t tail = 0) {
  auto o = object<C>(C::start + length + tail, {length});
  put(o, 20, C::start - 32, 2);
  for (const std::size_t g : C::gaps()) {
    o[g] = std::byte{0};
  }
  if (C::number == 139) {
    put(o, 80, 1u << 22, 4);
    put(o, 50, length - 1, 2);
  }
  for (std::size_t i = 0; i < length; ++i) {
    o[C::start + i] = static_cast<std::byte>(0xD0 + (i & 0x0F));
  }
  for (std::size_t i = 0; i < tail; ++i) {
    o[C::start + length + i] = std::byte{0x7E};
  }
  return o;
}

template <class C>
void check_header_version() {
  using S = typename C::type;
  const auto good = with_data<C>(5);
  for (const std::uint16_t version : {std::uint16_t{1}, std::uint16_t{2}}) {
    SCOPED_TRACE(version);
    auto in = good;
    put(in, 6, version, 2);
    const auto s = decoded<S>(in);
    EXPECT_EQ(s.anomalies, blfx::object_flags::header_mismatch);
    EXPECT_EQ(s.header.header_version, version);
    EXPECT_EQ(s.header.header_size, 32u);
    ASSERT_TRUE(s.data.has_value());
    EXPECT_EQ(s.data->size(), 5u);
    EXPECT_EQ(encoded(s), good);  // written back as version 3
  }
}

// An object one byte short of its fixed part: short, no data, whatever its
// data length says.
template <class C>
void check_one_short() {
  using S = typename C::type;
  auto in = object<C>(C::start - 1, {0});
  if (C::number == 139) {
    put(in, 80, 0, 4);  // a CAN frame of DLC 0, no relation broken
    put(in, 50, 0, 2);
  }
  const auto s = decoded<S>(in);
  EXPECT_EQ(s.anomalies, blfx::object_flags::fixed_part_short);
  EXPECT_FALSE(s.data.has_value());
}

// The static size field at +20 as found (0, 100, 0xFFFF, and one more than
// the real size), never used: the data starts at the fixed part's end.
template <class C>
void check_static_size_field() {
  using S = typename C::type;
  for (const std::uint16_t field : {std::uint16_t{0}, std::uint16_t{100}, std::uint16_t{0xFFFF},
                                    static_cast<std::uint16_t>(C::start - 31)}) {
    SCOPED_TRACE(field);
    auto in = with_data<C>(5, 3);
    put(in, 20, field, 2);
    const auto s = decoded<S>(in);
    EXPECT_EQ(s.header.client_index_or_static_size, field);
    EXPECT_EQ(s.anomalies, blfx::object_flags::none);
    ASSERT_TRUE(s.data.has_value());
    ASSERT_EQ(s.data->size(), 5u);
    EXPECT_EQ(std::to_integer<int>((*s.data)[0]), 0xD0);
    EXPECT_EQ(s.trailing.size(), 3u);
  }
}

// Bytes after the data are trailing bytes, written back after it.
template <class C>
void check_trailing() {
  using S = typename C::type;
  const auto in = with_data<C>(5, 7);
  const auto s = decoded<S>(in);
  EXPECT_EQ(s.trailing.size(), 7u);
  EXPECT_EQ(encoded(s), in);
}

// Data of 2049 bytes: decoded whole, flagged above the documented maximum;
// 2048 is not.
template <class C>
void check_above_max() {
  using S = typename C::type;
  const auto at_max = decoded<S>(with_data<C>(2048));
  EXPECT_FALSE(blfx::has(at_max.anomalies, blfx::object_flags::exceeds_documented_max));
  const auto above = decoded<S>(with_data<C>(2049));
  EXPECT_TRUE(blfx::has(above.anomalies, blfx::object_flags::exceeds_documented_max));
  ASSERT_TRUE(above.data.has_value());
  EXPECT_EQ(above.data->size(), 2049u);
}

}  // namespace

TEST(CanXlFrameHostile, HeaderVersionOtherThan3) { check_header_version<can_xl_frame>(); }
TEST(CanXlErrorFrameHostile, HeaderVersionOtherThan3) { check_header_version<can_xl_error_frame>(); }
TEST(CanXlFrameHostile, OneByteShortOfFixedPart) { check_one_short<can_xl_frame>(); }
TEST(CanXlErrorFrameHostile, OneByteShortOfFixedPart) { check_one_short<can_xl_error_frame>(); }
TEST(CanXlFrameHostile, StaticSizeFieldNotUsed) { check_static_size_field<can_xl_frame>(); }
TEST(CanXlErrorFrameHostile, StaticSizeFieldNotUsed) { check_static_size_field<can_xl_error_frame>(); }
TEST(CanXlFrameHostile, TrailingBytesKept) { check_trailing<can_xl_frame>(); }
TEST(CanXlErrorFrameHostile, TrailingBytesKept) { check_trailing<can_xl_error_frame>(); }
TEST(CanXlFrameHostile, DataAboveDocumentedMaximum) { check_above_max<can_xl_frame>(); }
TEST(CanXlErrorFrameHostile, DataAboveDocumentedMaximum) { check_above_max<can_xl_error_frame>(); }
