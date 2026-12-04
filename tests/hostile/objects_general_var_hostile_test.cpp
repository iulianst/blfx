// Hostile length members of the variable-length general objects (types 6
// to 9, 65, 72, 92, 93, 96, 97, 128; CAN_and_General §3.14, §3.15, §3.17,
// §3.19, §3.21 to §3.24; docs/format-notes.md §11), through the public API,
// with the shared checks of variable_hostile_checks.hpp. Nothing is
// allocated from a length (the parts are views into the object), so an
// all-ones length cannot make a decode allocate 4 GiB.
#include "variable_hostile_checks.hpp"

#include <blfx/objects/general.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using namespace blfx_variable_hostile;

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
