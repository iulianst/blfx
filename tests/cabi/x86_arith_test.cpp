// Object sizes in the C interface's read are computed in 64 bits, never in
// std::size_t, which is 32 bits on 32-bit Windows (internal API: a static
// blfx only; docs/format-notes.md sections 18 and 20). An object's length
// members are 32-bit file fields: summed in 32 bits, lengths whose true sum
// passes 2^32 can wrap to exactly the bytes the object holds after its fixed
// part. The object check must refuse such an object on every target.
#include "cabi/memory_form.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <vector>

namespace {

using blfx::detail::cabi::check_object;
using blfx::detail::cabi::find_memory_layout;

void put_u32(std::vector<std::byte>& v, std::size_t at, std::uint32_t x) {
  for (std::size_t i = 0; i < 4; ++i) {
    v.at(at + i) = static_cast<std::byte>((x >> (8 * i)) & 0xFF);
  }
}

struct wrapping_case {
  std::uint32_t type;
  std::uint32_t start;                     // the fixed part on disk (CAN_and_General §3.14, §3.23, §3.34)
  std::initializer_list<std::size_t> at;   // the length members' offsets
  std::initializer_list<std::uint32_t> lengths;
  std::size_t after;                       // the bytes after the fixed part: the lengths' sum modulo 2^32
};

TEST(X86Arith, LengthSumNoWrap) {
  const wrapping_case cases[] = {
      // Environment variable: 0xFFFFFFFF + 2 = 2^32 + 1, 1 in 32 bits.
      {6, 48, {32, 36}, {0xFFFFFFFFu, 2u}, 1},
      // Global marker: 0xFFFFFFFF + 0xFFFFFFFF + 3 = 2^33 + 1, 1 in 32 bits.
      {96, 72, {48, 52, 56}, {0xFFFFFFFFu, 0xFFFFFFFFu, 3u}, 1},
      // Test structure (2-byte text): 2^31 + 2^31 + 1 = 2^32 + 1 units, 1 in
      // 32 bits, which 2 bytes after the fixed part would fit.
      {118, 60, {48, 52, 56}, {0x80000000u, 0x80000000u, 1u}, 2},
  };
  for (const wrapping_case& c : cases) {
    SCOPED_TRACE(c.type);
    const auto* layout = find_memory_layout(c.type);
    ASSERT_NE(layout, nullptr);
    ASSERT_EQ(layout->start, c.start);
    std::vector<std::byte> object(c.start + c.after, std::byte{0x41});
    auto length = c.lengths.begin();
    for (const std::size_t at : c.at) {
      put_u32(object, at, *length++);
    }
    EXPECT_FALSE(check_object(*layout, std::span<const std::byte>(object)).has_value());
  }
}

}  // namespace
