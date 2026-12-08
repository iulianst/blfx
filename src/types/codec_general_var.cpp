// The variable-length general objects of the CAN_and_General document
// (§3.14, §3.15, §3.17, §3.19, §3.21 to §3.24): decode and encode by the
// layout rows of layouts/can_general.inc through the shared codec
// (codec_fixed.hpp; docs/format-notes.md §11, §12.1).
#include "codec_fixed.hpp"
#include "layouts/can_general.inc"

#include <blfx/endian.hpp>
#include <blfx/objects/general.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <tuple>

namespace blfx {

namespace detail {

BLFX_VARIABLE_BINDING(environment_variable, environment_variable, environment_variable_parts,
                      (s.name_length, s.data_length), (s.name, s.data));
BLFX_VARIABLE_BINDING(app_text, app_text, app_text_parts, (s.source, s.reserved, s.text_length), (s.text));
BLFX_VARIABLE_BINDING(system_variable, system_variable, system_variable_parts,
                      (s.variable_type, s.representation, s.reserved, s.name_length, s.data_length),
                      (s.name, s.data));
BLFX_VARIABLE_BINDING(event_comment, event_comment, event_comment_parts, (s.commented_event_type, s.text_length),
                      (s.text));
BLFX_VARIABLE_BINDING(wlan_frame, wlan_frame, wlan_frame_parts,
                      (s.channel, s.flags, s.dir, s.radio_channel, s.signal_strength, s.signal_quality,
                       s.frame_length),
                      (s.frame_data));
BLFX_VARIABLE_BINDING(global_marker, global_marker, global_marker_parts,
                      (s.commented_event_type, s.foreground_color, s.background_color, s.is_relocatable,
                       s.group_name_length, s.marker_name_length, s.description_length),
                      (s.group_name, s.marker_name, s.description));
BLFX_VARIABLE_BINDING(afdx_frame, afdx_frame, afdx_frame_parts,
                      (s.source_address, s.channel, s.destination_address, s.dir, s.ether_type, s.tpid, s.tci,
                       s.eth_channel, s.afdx_flags, s.bag_usec, s.payload_length),
                      (s.payload));
BLFX_VARIABLE_BINDING(trigger_condition, trigger_condition, trigger_condition_parts,
                      (s.state, s.trigger_block_name_length, s.trigger_condition_length),
                      (s.trigger_block_name, s.trigger_condition_text));

// Each binding is checked here by name, and again inside decode_variable,
// variable_size and encode_variable.
#define BLFX_ROWS_OK(S) static_assert(variable_rows_ok<S>, "the layout rows of " #S " do not match its members")
BLFX_ROWS_OK(environment_variable);
BLFX_ROWS_OK(app_text);
BLFX_ROWS_OK(system_variable);
BLFX_ROWS_OK(event_comment);
BLFX_ROWS_OK(wlan_frame);
BLFX_ROWS_OK(global_marker);
BLFX_ROWS_OK(afdx_frame);
BLFX_ROWS_OK(trigger_condition);
#undef BLFX_ROWS_OK
static_assert(static_size_matches_row<trigger_condition>(), "type 128's static size does not match its row");

// exceeds_documented_max when a part holds more bytes than the document
// allows (format-notes §12.1).
inline object_flags above(const std::optional<std::span<const std::byte>>& part, std::uint32_t max) noexcept {
  return part && part->size() > max ? object_flags::exceeds_documented_max : object_flags::none;
}

// Type 93: at most 2342 frame bytes (CAN_and_General §3.17).
template <>
struct variable_hooks<wlan_frame> {
  static object_flags decode_flags(const wlan_frame& s) noexcept {
    return above(s.frame_data, wlan_frame::documented_max_frame);
  }
};

// Type 97: at most 1500 payload bytes for AFDX, 1582 for raw Ethernet
// (CAN_and_General §3.24); only the larger is flagged.
template <>
struct variable_hooks<afdx_frame> {
  static object_flags decode_flags(const afdx_frame& s) noexcept {
    return above(s.payload, afdx_frame::documented_max_payload);
  }
};

// Type 72: data that is not a whole number of its elements is malformed
// (CAN_and_General §3.15; format-notes §12.1). A type of unknown width is
// not judged.
template <>
struct variable_hooks<system_variable> {
  static object_flags decode_flags(const system_variable& s) noexcept {
    if (!s.data || !s.variable_type) {
      return object_flags::none;
    }
    const std::uint32_t width = system_variable::element_width(*s.variable_type);
    return width != 0 && s.data->size() % width != 0 ? object_flags::malformed : object_flags::none;
  }
};

}  // namespace detail

BLFX_VARIABLE_CODEC(environment_variable)  // types 6 to 9 (CAN_and_General §3.14)
BLFX_VARIABLE_CODEC(app_text)              // type 65 (§3.21)
BLFX_VARIABLE_CODEC(system_variable)       // type 72 (§3.15)
BLFX_VARIABLE_CODEC(event_comment)         // type 92 (§3.22)
BLFX_VARIABLE_CODEC(wlan_frame)            // type 93 (§3.17)
BLFX_VARIABLE_CODEC(global_marker)         // type 96 (§3.23)
BLFX_VARIABLE_CODEC(afdx_frame)            // type 97 (§3.24)
BLFX_VARIABLE_CODEC(trigger_condition)     // type 128 (§3.19; version-3 header)

// ---------------------------------------------------------------------------
// Type 72's element helpers (CAN_and_General §3.15).

std::optional<std::uint64_t> system_variable::element_count() const noexcept {
  if (!variable_type || !data) {
    return std::nullopt;
  }
  const std::uint32_t width = element_width(*variable_type);
  if (width == 0 || data->size() % width != 0) {
    return std::nullopt;
  }
  return std::uint64_t{data->size()} / width;
}

namespace {

// Element `index` of width `width` as little-endian bits, when the data is
// a whole number of elements and holds that one (the multiplication cannot
// overflow: index < count, and count * width is the data's size).
std::optional<std::uint64_t> element_bits(const system_variable& s, std::uint64_t index, std::uint32_t width) {
  const auto count = s.element_count();
  if (!count || index >= *count) {
    return std::nullopt;
  }
  const std::uint64_t at = index * width;
  if (width == 8) {
    return load_le<std::uint64_t>(*s.data, at);
  }
  const auto v = load_le<std::uint32_t>(*s.data, at);
  return v ? std::optional<std::uint64_t>{*v} : std::nullopt;
}

bool is_long(std::uint32_t t) noexcept {
  return t == system_variable::type_long || t == system_variable::type_long_array;
}

}  // namespace

std::optional<double> system_variable::double_element(std::uint64_t index) const noexcept {
  if (!variable_type || (*variable_type != type_double && *variable_type != type_double_array)) {
    return std::nullopt;
  }
  const auto bits = element_bits(*this, index, 8);
  if (!bits) {
    return std::nullopt;
  }
  // The bits are copied into the optional in place, never returned from a
  // function as a double (std::bit_cast is one in a Debug build): on 32-bit
  // Windows that passes through the x87 register stack and sets a signalling
  // NaN's quiet bit (docs/format-notes.md section 20).
  std::optional<double> v{std::in_place};
  std::memcpy(&*v, &*bits, sizeof(double));
  return v;
}

std::optional<std::int64_t> system_variable::signed_element(std::uint64_t index) const noexcept {
  if (!variable_type || (!is_long(*variable_type) && *variable_type != type_longlong)) {
    return std::nullopt;
  }
  const std::uint32_t width = element_width(*variable_type);
  const auto bits = element_bits(*this, index, width);
  if (!bits) {
    return std::nullopt;
  }
  if (width == 4) {
    return std::int64_t{static_cast<std::int32_t>(static_cast<std::uint32_t>(*bits))};
  }
  return static_cast<std::int64_t>(*bits);
}

std::optional<std::uint64_t> system_variable::unsigned_element(std::uint64_t index) const noexcept {
  if (!variable_type || (!is_long(*variable_type) && *variable_type != type_longlong)) {
    return std::nullopt;
  }
  return element_bits(*this, index, element_width(*variable_type));
}

}  // namespace blfx
