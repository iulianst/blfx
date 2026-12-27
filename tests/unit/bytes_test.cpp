// Little-endian loads and stores with bounds checks (blfx/endian.hpp).
#include <blfx/endian.hpp>

#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

namespace {

template <std::size_t N>
std::array<std::byte, N> bytes_of(const std::array<unsigned, N>& values) {
  std::array<std::byte, N> out{};
  for (std::size_t i = 0; i < N; ++i) {
    out[i] = static_cast<std::byte>(values[i]);
  }
  return out;
}

// Whether store_le can be called without naming T, deducing it from the
// value. It must not: `long` is 64-bit on Linux and 32-bit on Windows (and a
// distinct type from int32_t there), so a deduced call would store a
// different width, or not compile, depending on the platform.
template <class V>
concept store_le_deduces = requires(std::span<std::byte> s, V v) { blfx::store_le(s, 0, v); };

}  // namespace

static_assert(!store_le_deduces<std::uint32_t>);
static_assert(!store_le_deduces<long>);
static_assert(!store_le_deduces<long long>);

// load_le stays usable in constant expressions (its run-time path copies
// with memcpy, which a constant expression cannot call), each width and a
// double included, and still refuses a range past the end there.
namespace {
constexpr std::array<std::byte, 9> constant_bytes{std::byte{0x01}, std::byte{0x02}, std::byte{0x03},
                                                  std::byte{0x04}, std::byte{0x05}, std::byte{0x06},
                                                  std::byte{0x07}, std::byte{0xF0}, std::byte{0x3F}};
constexpr std::span<const std::byte> constant_span{constant_bytes};
}  // namespace
static_assert(blfx::load_le<std::uint8_t>(constant_span, 8) == std::uint8_t{0x3F});
static_assert(blfx::load_le<std::uint16_t>(constant_span, 1) == std::uint16_t{0x0302});
static_assert(blfx::load_le<std::int32_t>(constant_span, 3) == std::int32_t{0x07060504});
static_assert(blfx::load_le<std::uint64_t>(constant_span, 1) == std::uint64_t{0x3FF0070605040302});
static_assert(std::bit_cast<std::uint64_t>(*blfx::load_le<double>(constant_span, 1)) == 0x3FF0070605040302u);
static_assert(!blfx::load_le<std::uint64_t>(constant_span, 2).has_value());

// Bytes 01 02 .. 08 read as each width: the first byte is the least significant.
TEST(Bytes, LoadEachWidthLittleEndian) {
  const auto buf = bytes_of<8>({0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08});
  const std::span<const std::byte> s{buf};
  EXPECT_EQ(blfx::load_le<std::uint8_t>(s, 0), std::uint8_t{0x01});
  EXPECT_EQ(blfx::load_le<std::uint16_t>(s, 0), std::uint16_t{0x0201});
  EXPECT_EQ(blfx::load_le<std::uint16_t>(s, 6), std::uint16_t{0x0807});
  EXPECT_EQ(blfx::load_le<std::uint32_t>(s, 0), std::uint32_t{0x04030201});
  EXPECT_EQ(blfx::load_le<std::uint32_t>(s, 4), std::uint32_t{0x08070605});
  EXPECT_EQ(blfx::load_le<std::uint64_t>(s, 0), std::uint64_t{0x0807060504030201});

  // Signed widths: two's complement of the same bytes.
  const auto neg = bytes_of<8>({0xFE, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF});
  const std::span<const std::byte> n{neg};
  EXPECT_EQ(blfx::load_le<std::int8_t>(n, 0), std::int8_t{-2});
  EXPECT_EQ(blfx::load_le<std::int16_t>(n, 0), std::int16_t{-2});
  EXPECT_EQ(blfx::load_le<std::int32_t>(n, 0), std::int32_t{-2});
  EXPECT_EQ(blfx::load_le<std::int64_t>(n, 0), std::int64_t{-2});
  EXPECT_EQ(blfx::load_le<std::int16_t>(s, 0), std::int16_t{0x0201});

  // IEEE 754 binary64 1.0 is 0x3FF0000000000000; -2.5 is 0xC004000000000000.
  const auto one = bytes_of<8>({0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF0, 0x3F});
  EXPECT_EQ(blfx::load_le<double>(std::span<const std::byte>{one}, 0), 1.0);
  const auto minus = bytes_of<8>({0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0xC0});
  EXPECT_EQ(blfx::load_le<double>(std::span<const std::byte>{minus}, 0), -2.5);
}

// Loads at every offset, aligned or not, read the same bytes as a byte-wise
// assembly would (the run-time path copies the bytes as one block).
TEST(Bytes, LoadAtUnalignedOffsets) {
  std::array<std::byte, 24> buf{};
  for (std::size_t i = 0; i < buf.size(); ++i) {
    buf[i] = static_cast<std::byte>(0x10 + i * 7);
  }
  const std::span<const std::byte> s{buf};
  for (std::size_t at = 0; at + 8 <= buf.size(); ++at) {
    std::uint64_t want = 0;
    for (std::size_t k = 0; k < 8; ++k) {
      want |= std::uint64_t{std::to_integer<std::uint8_t>(buf[at + k])} << (8 * k);
    }
    EXPECT_EQ(blfx::load_le<std::uint64_t>(s, at), want) << at;
    EXPECT_EQ(blfx::load_le<std::uint32_t>(s, at), static_cast<std::uint32_t>(want)) << at;
    EXPECT_EQ(blfx::load_le<std::uint16_t>(s, at), static_cast<std::uint16_t>(want)) << at;
    EXPECT_EQ(blfx::load_le<std::int64_t>(s, at), static_cast<std::int64_t>(want)) << at;
    EXPECT_EQ(blfx::load_le<std::int32_t>(s, at), static_cast<std::int32_t>(static_cast<std::uint32_t>(want))) << at;
    EXPECT_EQ(blfx::load_le<std::int16_t>(s, at), static_cast<std::int16_t>(static_cast<std::uint16_t>(want))) << at;
    const auto d = blfx::load_le<double>(s, at);
    ASSERT_TRUE(d.has_value()) << at;
    EXPECT_EQ(std::bit_cast<std::uint64_t>(*d), want) << at;
  }
}

// A signalling NaN's bits (0x7FF0000000000001) come back as found: a load
// that returned the double by value would pass it through the x87 register
// stack on 32-bit Windows, which sets the quiet bit (0x7FF8000000000001).
TEST(Bytes, LoadDoubleKeepsSignallingNanBits) {
  const auto snan = bytes_of<8>({0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF0, 0x7F});
  const auto v = blfx::load_le<double>(std::span<const std::byte>{snan}, 0);
  ASSERT_TRUE(v.has_value());
  EXPECT_EQ(std::bit_cast<std::uint64_t>(*v), 0x7FF0000000000001u);
}

TEST(Bytes, StoreEachWidthLittleEndian) {
  std::array<std::byte, 8> buf{};
  const std::span<std::byte> s{buf};
  ASSERT_TRUE(blfx::store_le<std::uint64_t>(s, 0, 0x0807060504030201u));
  EXPECT_EQ(buf, (bytes_of<8>({0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08})));
  ASSERT_TRUE(blfx::store_le<std::uint32_t>(s, 4, 0xA1B2C3D4u));
  EXPECT_EQ(buf, (bytes_of<8>({0x01, 0x02, 0x03, 0x04, 0xD4, 0xC3, 0xB2, 0xA1})));
  ASSERT_TRUE(blfx::store_le<std::uint16_t>(s, 1, std::uint16_t{0xBEEF}));
  EXPECT_EQ(buf, (bytes_of<8>({0x01, 0xEF, 0xBE, 0x04, 0xD4, 0xC3, 0xB2, 0xA1})));
  ASSERT_TRUE(blfx::store_le<std::uint8_t>(s, 7, std::uint8_t{0x5A}));
  EXPECT_EQ(buf[7], std::byte{0x5A});
  ASSERT_TRUE(blfx::store_le<std::int16_t>(s, 0, std::int16_t{-2}));
  EXPECT_EQ(buf[0], std::byte{0xFE});
  EXPECT_EQ(buf[1], std::byte{0xFF});
  ASSERT_TRUE(blfx::store_le<double>(s, 0, 1.0));
  EXPECT_EQ(buf, (bytes_of<8>({0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF0, 0x3F})));
}

// The last byte of a field must lie inside the span: a field ending one byte
// past the end is refused, and a refused store writes nothing.
TEST(Bytes, LoadFailsAtSizeMinusOne) {
  const auto buf = bytes_of<8>({0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08});
  const std::span<const std::byte> s{buf};
  EXPECT_TRUE(blfx::load_le<std::uint64_t>(s, 0).has_value());
  EXPECT_FALSE(blfx::load_le<std::uint64_t>(s, 1).has_value());
  EXPECT_TRUE(blfx::load_le<std::uint32_t>(s, 4).has_value());
  EXPECT_FALSE(blfx::load_le<std::uint32_t>(s, 5).has_value());
  EXPECT_TRUE(blfx::load_le<std::uint16_t>(s, 6).has_value());
  EXPECT_FALSE(blfx::load_le<std::uint16_t>(s, 7).has_value());
  EXPECT_TRUE(blfx::load_le<std::uint8_t>(s, 7).has_value());
  EXPECT_FALSE(blfx::load_le<std::uint8_t>(s, 8).has_value());
  EXPECT_FALSE(blfx::load_le<std::uint8_t>(s, 9).has_value());
  EXPECT_FALSE(blfx::load_le<std::uint8_t>(std::span<const std::byte>{}, 0).has_value());

  std::array<std::byte, 8> out{};
  out.fill(std::byte{0xCC});
  const auto before = out;
  EXPECT_FALSE(blfx::store_le<std::uint64_t>(std::span<std::byte>{out}, 1, 0u));
  EXPECT_FALSE(blfx::store_le<std::uint16_t>(std::span<std::byte>{out}, 7, std::uint16_t{0}));
  EXPECT_FALSE(blfx::store_le<std::uint8_t>(std::span<std::byte>{out}, 8, std::uint8_t{0}));
  EXPECT_EQ(out, before);
}

// An offset near 2^64 must not wrap around to a small one. The span is the
// middle of a larger array, so a wrapped read or write lands in memory the
// test owns and the assertion, not a crash, shows it.
TEST(Bytes, OffsetNearU64MaxDoesNotWrap) {
  std::array<std::byte, 32> backing{};
  backing.fill(std::byte{0x11});
  const std::span<std::byte> mid = std::span<std::byte>{backing}.subspan(16, 8);
  const std::uint64_t near_max = ~std::uint64_t{0} - 3;  // 2^64 - 4
  EXPECT_FALSE(blfx::load_le<std::uint64_t>(std::span<const std::byte>{mid}, near_max).has_value());
  EXPECT_FALSE(blfx::load_le<std::uint32_t>(std::span<const std::byte>{mid}, ~std::uint64_t{0}).has_value());
  EXPECT_FALSE(blfx::store_le<std::uint64_t>(mid, near_max, 0u));
  for (const std::byte b : backing) {
    EXPECT_EQ(b, std::byte{0x11});
  }
}
