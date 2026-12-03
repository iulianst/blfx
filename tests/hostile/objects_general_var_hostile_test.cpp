// Hostile length members of the variable-length general objects (types 6
// to 9, 65, 72, 92, 93, 96, 97, 128; CAN_and_General §3.14, §3.15, §3.17,
// §3.19, §3.21 to §3.24; docs/format-notes.md §11), through the public API.
// A length member is a file field: the parts it describes are taken only
// when the object holds its whole fixed part, and only when the fixed
// part's end plus every length, summed in 64 bits, stays inside the object;
// otherwise the typed decode fails with corrupt_object and visit() passes
// the object on opaque, flagged typed_decode_failed. An object whose size
// field puts its end inside the fixed part has no parts, whatever its
// length members say. Nothing is allocated from a length (the parts are
// views into the object), so an all-ones length cannot make a decode
// allocate 4 GiB.
#include <blfx/object.hpp>
#include <blfx/objects/general.hpp>
#include <blfx/visit.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace {

using blfx::errc;
using blfx::object_flags;

struct length_member {
  std::size_t offset;
  std::size_t width;  // 2 or 4
};

void put(std::vector<std::byte>& v, std::size_t at, std::uint64_t value, std::size_t width) {
  for (std::size_t i = 0; i < width; ++i) {
    v.at(at + i) = static_cast<std::byte>((value >> (8 * i)) & 0xFF);
  }
}

// An object of `osz` bytes of type C::number: its header, every byte after
// it 0x5C, then the length members given (as many as fit in osz).
template <class C>
std::vector<std::byte> object(std::size_t osz, const std::vector<std::uint64_t>& lengths) {
  std::vector<std::byte> v(osz, std::byte{0x5C});
  put(v, 0, 0x4A424F4C, 4);
  put(v, 4, 32, 2);
  put(v, 6, C::header_version, 2);
  put(v, 8, osz, 4);
  put(v, 12, C::number, 4);
  put(v, 16, 2, 4);
  put(v, 20, 12, 2);
  put(v, 22, 0, 2);
  put(v, 24, 1000, 8);
  const auto ms = C::lengths();
  for (std::size_t j = 0; j < ms.size() && j < lengths.size(); ++j) {
    if (ms[j].offset + ms[j].width <= osz) {
      put(v, ms[j].offset, lengths[j], ms[j].width);
    }
  }
  return v;
}

blfx::object_view view_of(const std::vector<std::byte>& bytes) {
  auto v = blfx::object_view::from_bytes(bytes);
  if (!v) {
    throw std::runtime_error(v.error().message);
  }
  return v.value();
}

// The typed decode fails with corrupt_object, and visit() passes the object
// on as itself, flagged typed_decode_failed (and not typed_unavailable).
template <class C>
void expect_refused(const std::vector<std::byte>& bytes, const char* what) {
  auto d = blfx::decode<typename C::type>(view_of(bytes));
  ASSERT_FALSE(d.has_value()) << what;
  EXPECT_EQ(d.error().code, errc::corrupt_object) << what;
  const auto flags = blfx::visit(view_of(bytes), [](const auto& x) -> std::optional<object_flags> {
    if constexpr (std::is_same_v<std::decay_t<decltype(x)>, blfx::object_view>) {
      return x.anomalies();
    } else {
      return std::nullopt;
    }
  });
  ASSERT_TRUE(flags.has_value()) << what;
  EXPECT_TRUE(blfx::has(*flags, object_flags::typed_decode_failed)) << what;
  EXPECT_FALSE(blfx::has(*flags, object_flags::typed_unavailable)) << what;
}

template <class C>
std::uint64_t all_ones(std::size_t j) {
  return C::lengths()[j].width == 2 ? 0xFFFFu : 0xFFFFFFFFu;
}

// Every length member all ones, in an object 16 bytes longer than its
// fixed part.
template <class C>
void check_all_ones() {
  std::vector<std::uint64_t> lengths;
  for (std::size_t j = 0; j < C::lengths().size(); ++j) {
    lengths.push_back(all_ones<C>(j));
  }
  expect_refused<C>(object<C>(C::start + 16, lengths), "all ones");
  // Each one alone, the others zero.
  for (std::size_t j = 0; j < C::lengths().size(); ++j) {
    std::vector<std::uint64_t> one(C::lengths().size(), 0);
    one[j] = all_ones<C>(j);
    expect_refused<C>(object<C>(C::start + 16, one), "one all ones");
  }
}

// Lengths that together run one byte past the object's end, while each
// alone fits: each part in turn one byte longer than the room left.
template <class C>
void check_one_past_end() {
  constexpr std::size_t room = 16;
  const std::size_t n = C::lengths().size();
  for (std::size_t j = 0; j < n; ++j) {
    std::vector<std::uint64_t> lengths(n, 0);
    lengths[0] = room;  // fills the object exactly
    lengths[j] += 1;
    expect_refused<C>(object<C>(C::start + room, lengths), "one past");
  }
  // The exact fill decodes: the first part takes every byte.
  std::vector<std::uint64_t> exact(n, 0);
  exact[0] = room;
  auto d = blfx::decode<typename C::type>(view_of(object<C>(C::start + room, exact)));
  ASSERT_TRUE(d.has_value()) << d.error().message;
  EXPECT_TRUE(d.value().trailing.empty());
}

// Two 4-byte lengths whose 32-bit sum wraps (0xFFFFFFFF + 1 = 0,
// 0x80000000 + 0x80000000 = 0): summed in 64 bits they pass the object.
template <class C>
void check_sum_past_4gib() {
  ASSERT_GE(C::lengths().size(), 2u);
  for (const auto& pair : {std::vector<std::uint64_t>{0xFFFFFFFFu, 1}, std::vector<std::uint64_t>{1, 0xFFFFFFFFu},
                           std::vector<std::uint64_t>{0x80000000u, 0x80000000u}}) {
    std::vector<std::uint64_t> lengths(C::lengths().size(), 0);
    lengths[0] = pair[0];
    lengths[1] = pair[1];
    expect_refused<C>(object<C>(C::start + 16, lengths), "sum past 2^32");
  }
}

// An object whose size field puts its end inside the fixed part (from the
// header's end to one byte short of the fixed part): no parts, flagged
// fixed_part_short, its length members (all ones where it holds them) not
// used, and no error.
template <class C>
void check_osz_inside_fixed_part() {
  std::vector<std::uint64_t> lengths;
  for (std::size_t j = 0; j < C::lengths().size(); ++j) {
    lengths.push_back(all_ones<C>(j));
  }
  for (std::size_t osz = 32; osz < C::start; ++osz) {
    const auto bytes = object<C>(osz, lengths);
    auto d = blfx::decode<typename C::type>(view_of(bytes));
    ASSERT_TRUE(d.has_value()) << osz << ": " << d.error().message;
    EXPECT_TRUE(blfx::has(d.value().anomalies, object_flags::fixed_part_short)) << osz;
    EXPECT_FALSE(C::any_part(d.value())) << osz;
    EXPECT_LE(d.value().trailing.size(), osz - 32) << osz;
  }
}

// ---------------------------------------------------------------------------
// The cases: number, header version, where the fixed part ends, and the
// length members in part order (by hand, format-notes §12.1).

struct env_var {
  using type = blfx::environment_variable;
  static constexpr std::uint32_t number = 9;
  static constexpr std::uint16_t header_version = 1;
  static constexpr std::size_t start = 48;
  static std::vector<length_member> lengths() { return {{32, 4}, {36, 4}}; }
  static bool any_part(const type& s) { return s.name || s.data; }
};
struct app_text {
  using type = blfx::app_text;
  static constexpr std::uint32_t number = 65;
  static constexpr std::uint16_t header_version = 1;
  static constexpr std::size_t start = 48;
  static std::vector<length_member> lengths() { return {{40, 4}}; }
  static bool any_part(const type& s) { return s.text.has_value(); }
};
struct sys_var {
  using type = blfx::system_variable;
  static constexpr std::uint32_t number = 72;
  static constexpr std::uint16_t header_version = 1;
  static constexpr std::size_t start = 64;
  static std::vector<length_member> lengths() { return {{48, 4}, {52, 4}}; }
  static bool any_part(const type& s) { return s.name || s.data; }
};
struct event_comment {
  using type = blfx::event_comment;
  static constexpr std::uint32_t number = 92;
  static constexpr std::uint16_t header_version = 1;
  static constexpr std::size_t start = 48;
  static std::vector<length_member> lengths() { return {{36, 4}}; }
  static bool any_part(const type& s) { return s.text.has_value(); }
};
struct wlan_frame {
  using type = blfx::wlan_frame;
  static constexpr std::uint32_t number = 93;
  static constexpr std::uint16_t header_version = 1;
  static constexpr std::size_t start = 48;
  static std::vector<length_member> lengths() { return {{42, 2}}; }
  static bool any_part(const type& s) { return s.frame_data.has_value(); }
};
struct global_marker {
  using type = blfx::global_marker;
  static constexpr std::uint32_t number = 96;
  static constexpr std::uint16_t header_version = 1;
  static constexpr std::size_t start = 72;
  static std::vector<length_member> lengths() { return {{48, 4}, {52, 4}, {56, 4}}; }
  static bool any_part(const type& s) { return s.group_name || s.marker_name || s.description; }
};
struct afdx_frame {
  using type = blfx::afdx_frame;
  static constexpr std::uint32_t number = 97;
  static constexpr std::uint16_t header_version = 1;
  static constexpr std::size_t start = 72;
  static std::vector<length_member> lengths() { return {{64, 2}}; }
  static bool any_part(const type& s) { return s.payload.has_value(); }
};
struct trigger_condition {
  using type = blfx::trigger_condition;
  static constexpr std::uint32_t number = 128;
  static constexpr std::uint16_t header_version = 3;
  static constexpr std::size_t start = 44;
  static std::vector<length_member> lengths() { return {{36, 4}, {40, 4}}; }
  static bool any_part(const type& s) { return s.trigger_block_name || s.trigger_condition_text; }
};

}  // namespace

#define BLFX_VARIABLE_HOSTILE_TESTS(Suite, Case)                                       \
  TEST(Suite, LengthMembersAllOnes) { check_all_ones<Case>(); }                        \
  TEST(Suite, LengthMembersOnePastObjectEnd) { check_one_past_end<Case>(); }           \
  TEST(Suite, ObjectSizeInsideFixedPart) { check_osz_inside_fixed_part<Case>(); }

BLFX_VARIABLE_HOSTILE_TESTS(EnvVarHostile, env_var)
BLFX_VARIABLE_HOSTILE_TESTS(AppTextHostile, app_text)
BLFX_VARIABLE_HOSTILE_TESTS(SysVarHostile, sys_var)
BLFX_VARIABLE_HOSTILE_TESTS(EventCommentHostile, event_comment)
BLFX_VARIABLE_HOSTILE_TESTS(WlanFrameHostile, wlan_frame)
BLFX_VARIABLE_HOSTILE_TESTS(GlobalMarkerHostile, global_marker)
BLFX_VARIABLE_HOSTILE_TESTS(AfdxFrameHostile, afdx_frame)
BLFX_VARIABLE_HOSTILE_TESTS(TriggerConditionHostile, trigger_condition)

TEST(EnvVarHostile, LengthMembersSumPast4GiB) { check_sum_past_4gib<env_var>(); }
TEST(SysVarHostile, LengthMembersSumPast4GiB) { check_sum_past_4gib<sys_var>(); }
TEST(GlobalMarkerHostile, LengthMembersSumPast4GiB) { check_sum_past_4gib<global_marker>(); }
TEST(TriggerConditionHostile, LengthMembersSumPast4GiB) { check_sum_past_4gib<trigger_condition>(); }
