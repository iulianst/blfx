// Hostile fields of the variable-length Ethernet objects (types 71, 102, 120
// to 123; Ethernet §3.1, §3.5 to §3.9; docs/format-notes.md §11, §12.2),
// through the public API. The frame length members are file fields: checked
// with the shared checks of variable_hostile_checks.hpp (all ones, one byte
// past the object's end, an object ending inside the fixed part). The
// structure length at +32 is a file field too: whatever it holds, it is
// reported and never used to locate the frame or anything else. On write,
// each frame length member is 2 bytes wide, so a frame of 65536 bytes is
// refused.
#include "variable_hostile_checks.hpp"

#include <blfx/objects/ethernet.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <tuple>
#include <vector>

namespace {

using namespace blfx_variable_hostile;

// ---------------------------------------------------------------------------
// The cases: number, header version, where the fixed part ends, and the
// frame length member (by hand, format-notes §12.2).

struct ethernet_frame {
  using type = blfx::ethernet_frame;
  static constexpr std::uint32_t number = 71;
  static constexpr std::uint16_t header_version = 1;
  static constexpr std::size_t start = 64;
  static std::vector<length_member> lengths() { return {{54, 2}}; }
  static bool any_part(const type& s) { return s.payload.has_value(); }
};
struct ethernet_rx_error {
  using type = blfx::ethernet_rx_error;
  static constexpr std::uint32_t number = 102;
  static constexpr std::uint16_t header_version = 1;
  static constexpr std::size_t start = 52;
  static std::vector<length_member> lengths() { return {{44, 2}}; }
  static bool any_part(const type& s) { return s.frame_data.has_value(); }
};
template <class T, std::uint32_t Number>
struct frame_ex {
  using type = T;
  static constexpr std::uint32_t number = Number;
  static constexpr std::uint16_t header_version = 1;
  static constexpr std::size_t start = 64;
  static std::vector<length_member> lengths() { return {{54, 2}}; }
  static bool any_part(const type& s) { return s.frame_data.has_value(); }
};
using frame_ex_120 = frame_ex<blfx::ethernet_frame_ex, 120>;
using frame_ex_121 = frame_ex<blfx::ethernet_frame_ex, 121>;
using error_ex_122 = frame_ex<blfx::ethernet_error_ex, 122>;
using error_ex_123 = frame_ex<blfx::ethernet_error_ex, 123>;

std::vector<std::byte> bytes_of(std::span<const std::byte> s) { return {s.begin(), s.end()}; }

// An object of the case's type with a 5-byte frame (0xA0..0xA4) and 3
// trailing bytes (0x5C), whose structure length at +32 holds `found`: the
// typed decode gives the same frame and trailing bytes and no anomaly for
// every value (0, an in-range value that would move the frame if it were
// used, the value blfx writes, 0xFFFF), and reports the value as found.
template <class C>
void check_struct_length_not_used(std::uint16_t written) {
  const std::size_t osz = C::start + 5 + 3;
  for (const std::uint16_t found : {std::uint16_t{0}, std::uint16_t{10}, written, std::uint16_t{0xFFFF}}) {
    auto in = object<C>(osz, {5});
    for (std::size_t i = 0; i < 5; ++i) {
      in[C::start + i] = static_cast<std::byte>(0xA0 + i);
    }
    put(in, 32, found, 2);
    auto d = blfx::decode<typename C::type>(view_of(in));
    ASSERT_TRUE(d.has_value()) << found << ": " << d.error().message;
    const auto& s = d.value();
    EXPECT_EQ(s.struct_length, std::optional<std::uint16_t>{found});
    ASSERT_TRUE(s.frame_data.has_value()) << found;
    EXPECT_EQ(bytes_of(*s.frame_data),
              (std::vector<std::byte>{std::byte{0xA0}, std::byte{0xA1}, std::byte{0xA2}, std::byte{0xA3},
                                      std::byte{0xA4}}))
        << found;
    EXPECT_EQ(bytes_of(s.trailing), std::vector<std::byte>(3, std::byte{0x5C})) << found;
    EXPECT_EQ(s.anomalies, object_flags::none) << found;
  }
}

// A frame span of 65536 bytes does not fit the 2-byte length member: refused
// by encoded_size() and encode_to() with invalid_object, nothing written;
// 65535 bytes fit.
template <class T>
void check_frame_above_length_width(std::optional<std::span<const std::byte>> T::*part) {
  std::vector<std::byte> big(65536, std::byte{0x33});
  T s;
  s.*part = std::span<const std::byte>{big.data(), big.size()};
  auto size = s.encoded_size(blfx::encode_options{});
  ASSERT_FALSE(size.has_value());
  EXPECT_EQ(size.error().code, errc::invalid_object);
  std::vector<std::byte> out(70000, std::byte{0xEE});
  const auto before = out;
  auto e = s.encode_to(out, blfx::encode_options{});
  ASSERT_FALSE(e.has_value());
  EXPECT_EQ(e.error().code, errc::invalid_object);
  EXPECT_EQ(out, before);
  s.*part = std::span<const std::byte>{big.data(), 65535};
  auto fits = s.encoded_size(blfx::encode_options{});
  ASSERT_TRUE(fits.has_value()) << fits.error().message;
  EXPECT_EQ(fits.value(), T::disk_fixed_size + 65535u);
}

}  // namespace

BLFX_VARIABLE_HOSTILE_TESTS(EthernetFrameHostile, ethernet_frame)
BLFX_VARIABLE_HOSTILE_TESTS(EthernetRxErrorHostile, ethernet_rx_error)
BLFX_VARIABLE_HOSTILE_TESTS(EthernetFrameExHostile, frame_ex_120)
BLFX_VARIABLE_HOSTILE_TESTS(EthernetFrameForwardedHostile, frame_ex_121)
BLFX_VARIABLE_HOSTILE_TESTS(EthernetErrorExHostile, error_ex_122)
BLFX_VARIABLE_HOSTILE_TESTS(EthernetErrorForwardedHostile, error_ex_123)

TEST(EthernetRxErrorHostile, StructLengthNotUsedOnRead) { check_struct_length_not_used<ethernet_rx_error>(18); }
TEST(EthernetFrameExHostile, StructLengthNotUsedOnRead) { check_struct_length_not_used<frame_ex_120>(30); }
TEST(EthernetFrameForwardedHostile, StructLengthNotUsedOnRead) { check_struct_length_not_used<frame_ex_121>(30); }
TEST(EthernetErrorExHostile, StructLengthNotUsedOnRead) { check_struct_length_not_used<error_ex_122>(30); }
TEST(EthernetErrorForwardedHostile, StructLengthNotUsedOnRead) { check_struct_length_not_used<error_ex_123>(30); }

TEST(EthernetFrameHostile, PayloadLengthAboveWidthRefusedOnWrite) {
  check_frame_above_length_width<blfx::ethernet_frame>(&blfx::ethernet_frame::payload);
}
TEST(EthernetRxErrorHostile, FrameDataLengthAboveWidthRefusedOnWrite) {
  check_frame_above_length_width<blfx::ethernet_rx_error>(&blfx::ethernet_rx_error::frame_data);
}
TEST(EthernetFrameExHostile, FrameLengthAboveWidthRefusedOnWrite) {
  check_frame_above_length_width<blfx::ethernet_frame_ex>(&blfx::ethernet_frame_ex::frame_data);
}
TEST(EthernetErrorExHostile, FrameLengthAboveWidthRefusedOnWrite) {
  check_frame_above_length_width<blfx::ethernet_error_ex>(&blfx::ethernet_error_ex::frame_data);
}
