// The object of the TPDiag document (type 119; TPDiag §3.1) through the
// public API, with the shared checks of variable_object_checks.hpp: typed
// encode against byte images written here by hand from the measured 32-bit
// offsets and the fixed part's end (docs/format-notes.md §11, §12.6), decode
// of those images, short objects cut at every member boundary, byte identity
// around the fixed part's end, visit() dispatch, the header check and round
// trips through the writer and the reader. Then the qualifiers' order.
#include "variable_object_checks.hpp"

#include <blfx/objects/tpdiag.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <tuple>
#include <vector>

namespace {

using namespace blfx_variable_checks;
using blfx_fixed_checks::pat;

std::span<const std::byte> span_of(const std::vector<std::byte>& v) { return {v.data(), v.size()}; }

// Type 119: version-1 header, fixed part 56 bytes with no gap (the 32-bit
// structure up to its first pointer), three qualifiers (format-notes §12.6).
struct diag_case {
  using type = blfx::diag_request_interpretation;
  static constexpr std::uint32_t number = 119;
  static constexpr std::size_t start = 56;
  static constexpr std::size_t part_count = 3;
  static std::vector<var_member> members() {
    return {{32, 4}, {36, 4}, {40, 4}, {44, 4, 0}, {48, 4, 1}, {52, 4, 2}};
  }
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<diag_case>();
    s.diag_description_handle = pat<std::uint32_t>(1);
    s.diag_variant_handle = pat<std::uint32_t>(2);
    s.diag_service_handle = pat<std::uint32_t>(3);
    s.ecu_qualifier_length = static_cast<std::uint32_t>(p[0].size());
    s.variant_qualifier_length = static_cast<std::uint32_t>(p[1].size());
    s.service_qualifier_length = static_cast<std::uint32_t>(p[2].size());
    s.ecu_qualifier = span_of(p[0]);
    s.variant_qualifier = span_of(p[1]);
    s.service_qualifier = span_of(p[2]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.diag_description_handle, s.diag_variant_handle, s.diag_service_handle, s.ecu_qualifier_length,
                    s.variant_qualifier_length, s.service_qualifier_length);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.ecu_qualifier_length, s.variant_qualifier_length, s.service_qualifier_length);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.ecu_qualifier, s.variant_qualifier, s.service_qualifier);
  }
};

std::vector<std::byte> text(std::string_view t) {
  std::vector<std::byte> v;
  for (const char c : t) {
    v.push_back(static_cast<std::byte>(c));
  }
  return v;
}

}  // namespace

BLFX_VARIABLE_TESTS(DiagRequest, diag_case)

// The three qualifiers follow the fixed part back to back in the document's
// order (ECU, variant, service; TPDiag §3.1), without terminators, each
// length member "without terminating null". The image is written here byte
// by byte: 56 + 3 + 7 + 4 = 70 bytes. The three lengths differ, so any two
// length members swapped in the layout fail this test.
TEST(DiagRequest, ThreeQualifiersInOrder) {
  const auto ecu = text("ECU");
  const auto variant = text("VARIANT");
  const auto service = text("SERV");
  std::vector<std::byte> image(70, std::byte{0});
  put(image, 0, 0x4A424F4C, 4);  // "LOBJ"
  put(image, 4, 32, 2);
  put(image, 6, 1, 2);
  put(image, 8, 70, 4);
  put(image, 12, 119, 4);
  put(image, 16, 2, 4);
  put(image, 24, 1000, 8);
  put(image, 32, 0x11, 4);  // description handle
  put(image, 36, 0x22, 4);  // variant handle
  put(image, 40, 0x33, 4);  // service handle
  put(image, 44, 3, 4);
  put(image, 48, 7, 4);
  put(image, 52, 4, 4);
  const std::string_view chars = "ECUVARIANTSERV";
  for (std::size_t i = 0; i < chars.size(); ++i) {
    image[56 + i] = static_cast<std::byte>(chars[i]);
  }
  blfx::diag_request_interpretation s;
  s.header.flags = 2;
  s.header.timestamp = 1000;
  s.diag_description_handle = 0x11;
  s.diag_variant_handle = 0x22;
  s.diag_service_handle = 0x33;
  s.ecu_qualifier = span_of(ecu);
  s.variant_qualifier = span_of(variant);
  s.service_qualifier = span_of(service);
  EXPECT_EQ(encode(s), image);
  const auto d = decode_ok<blfx::diag_request_interpretation>(image);
  ASSERT_TRUE(d.ecu_qualifier && d.variant_qualifier && d.service_qualifier);
  EXPECT_EQ(bytes_of(*d.ecu_qualifier), ecu);
  EXPECT_EQ(bytes_of(*d.variant_qualifier), variant);
  EXPECT_EQ(bytes_of(*d.service_qualifier), service);
  EXPECT_EQ(d.ecu_qualifier_length, std::optional<std::uint32_t>{3});
  EXPECT_EQ(d.variant_qualifier_length, std::optional<std::uint32_t>{7});
  EXPECT_EQ(d.service_qualifier_length, std::optional<std::uint32_t>{4});
  EXPECT_TRUE(d.trailing.empty());
  EXPECT_EQ(d.anomalies, blfx::object_flags::none);
  // Each qualifier's bytes are exactly its own: the ECU qualifier ends where
  // the variant qualifier starts, with no terminator between them.
  EXPECT_EQ(d.ecu_qualifier->data() + 3, d.variant_qualifier->data());
  EXPECT_EQ(d.variant_qualifier->data() + 7, d.service_qualifier->data());
}
