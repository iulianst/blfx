// Hostile length members of the variable-length MOST objects (types 33, 69,
// 76 to 81, 83 to 85; MOST §3.7, §3.16, §3.18 to §3.23, §3.25 to §3.27) and
// of the TPDiag object (type 119; TPDiag §3.1), through the public API, with
// the shared checks of variable_hostile_checks.hpp (docs/format-notes.md
// §11, §12.5, §12.6). Nothing is allocated from a length (the parts are
// views into the object), so an all-ones length cannot make a decode
// allocate 4 GiB. The MOST objects carry the 40-byte version-2 header, so an
// object inside their fixed part is checked from 40 bytes on.
#include "variable_hostile_checks.hpp"

#include <blfx/objects/most.hpp>
#include <blfx/objects/tpdiag.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <vector>

namespace {

using namespace blfx_variable_hostile;

// ---------------------------------------------------------------------------
// The cases: number, header version, where the fixed part ends, and the
// length members in part order (by hand, format-notes §12.5, §12.6).

struct most_pkt2 {
  using type = blfx::most_pkt2;
  static constexpr std::uint32_t number = 33;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 72;
  static std::vector<length_member> lengths() { return {{64, 4}}; }
  static bool any_part(const type& s) { return s.pkt_data.has_value(); }
};
struct most_alloc_tab {
  using type = blfx::most_alloc_tab;
  static constexpr std::uint32_t number = 69;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 48;
  static std::vector<length_member> lengths() { return {{42, 2}}; }
  static bool any_part(const type& s) { return s.table_data.has_value(); }
};
struct most150_message {
  using type = blfx::most150_message;
  static constexpr std::uint32_t number = 76;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 72;
  static std::vector<length_member> lengths() { return {{64, 4}}; }
  static bool any_part(const type& s) { return s.msg.has_value(); }
};
struct most150_pkt {
  using type = blfx::most150_pkt;
  static constexpr std::uint32_t number = 77;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 72;
  static std::vector<length_member> lengths() { return {{64, 4}}; }
  static bool any_part(const type& s) { return s.pkt_data.has_value(); }
};
struct most_ethernet_pkt {
  using type = blfx::most_ethernet_pkt;
  static constexpr std::uint32_t number = 78;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 88;
  static std::vector<length_member> lengths() { return {{76, 4}}; }
  static bool any_part(const type& s) { return s.pkt_data.has_value(); }
};
struct most150_message_fragment {
  using type = blfx::most150_message_fragment;
  static constexpr std::uint32_t number = 79;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 80;
  static std::vector<length_member> lengths() { return {{72, 4}}; }
  static bool any_part(const type& s) { return s.first_data.has_value(); }
};
struct most150_pkt_fragment {
  using type = blfx::most150_pkt_fragment;
  static constexpr std::uint32_t number = 80;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 80;
  static std::vector<length_member> lengths() { return {{72, 4}}; }
  static bool any_part(const type& s) { return s.first_data.has_value(); }
};
struct most_ethernet_pkt_fragment {
  using type = blfx::most_ethernet_pkt_fragment;
  static constexpr std::uint32_t number = 81;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 88;
  static std::vector<length_member> lengths() { return {{80, 4}}; }
  static bool any_part(const type& s) { return s.first_data.has_value(); }
};
struct most150_alloc_tab {
  using type = blfx::most150_alloc_tab;
  static constexpr std::uint32_t number = 83;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 56;
  static std::vector<length_member> lengths() { return {{46, 2}}; }
  static bool any_part(const type& s) { return s.table_data.has_value(); }
};
struct most50_message {
  using type = blfx::most50_message;
  static constexpr std::uint32_t number = 84;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 72;
  static std::vector<length_member> lengths() { return {{64, 4}}; }
  static bool any_part(const type& s) { return s.msg.has_value(); }
};
struct most50_pkt {
  using type = blfx::most50_pkt;
  static constexpr std::uint32_t number = 85;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 72;
  static std::vector<length_member> lengths() { return {{64, 4}}; }
  static bool any_part(const type& s) { return s.pkt_data.has_value(); }
};
struct diag_request {
  using type = blfx::diag_request_interpretation;
  static constexpr std::uint32_t number = 119;
  static constexpr std::uint16_t header_version = 1;
  static constexpr std::size_t start = 56;
  static std::vector<length_member> lengths() { return {{44, 4}, {48, 4}, {52, 4}}; }
  static bool any_part(const type& s) { return s.ecu_qualifier || s.variant_qualifier || s.service_qualifier; }
};

}  // namespace

BLFX_VARIABLE_HOSTILE_TESTS(MostPkt2Hostile, most_pkt2)
BLFX_VARIABLE_HOSTILE_TESTS(MostAllocTabHostile, most_alloc_tab)
BLFX_VARIABLE_HOSTILE_TESTS(Most150MessageHostile, most150_message)
BLFX_VARIABLE_HOSTILE_TESTS(Most150PktHostile, most150_pkt)
BLFX_VARIABLE_HOSTILE_TESTS(MostEthernetPktHostile, most_ethernet_pkt)
BLFX_VARIABLE_HOSTILE_TESTS(Most150MessageFragmentHostile, most150_message_fragment)
BLFX_VARIABLE_HOSTILE_TESTS(Most150PktFragmentHostile, most150_pkt_fragment)
BLFX_VARIABLE_HOSTILE_TESTS(MostEthernetPktFragmentHostile, most_ethernet_pkt_fragment)
BLFX_VARIABLE_HOSTILE_TESTS(Most150AllocTabHostile, most150_alloc_tab)
BLFX_VARIABLE_HOSTILE_TESTS(Most50MessageHostile, most50_message)
BLFX_VARIABLE_HOSTILE_TESTS(Most50PktHostile, most50_pkt)
BLFX_VARIABLE_HOSTILE_TESTS(DiagRequestHostile, diag_request)

TEST(DiagRequestHostile, LengthMembersSumPast4GiB) { check_sum_past_4gib<diag_request>(); }

// A version-2 object of 32 to 39 bytes is shorter than its header: no typed
// form at all (corrupt_object; visit() passes it on opaque, flagged
// typed_unavailable), whatever its body holds.
TEST(MostVarHostile, ObjectShorterThanVersion2HeaderHasNoTypedForm) {
  for (std::size_t osz = 32; osz < 40; ++osz) {
    const auto bytes = object<most_pkt2>(osz, {0xFFFFFFFFu});
    auto d = blfx::decode<blfx::most_pkt2>(view_of(bytes));
    ASSERT_FALSE(d.has_value()) << osz;
    EXPECT_EQ(d.error().code, errc::corrupt_object) << osz;
    const auto flags = blfx::visit(view_of(bytes), [](const auto& x) -> object_flags {
      if constexpr (std::is_same_v<std::decay_t<decltype(x)>, blfx::object_view>) {
        return x.anomalies();
      } else {
        return object_flags::none;
      }
    });
    EXPECT_TRUE(blfx::has(flags, object_flags::typed_unavailable)) << osz;
  }
}
