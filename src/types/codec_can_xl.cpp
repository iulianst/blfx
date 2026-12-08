// The CAN XL objects of the CAN_and_General document (§3.39, §3.40, 2026
// edition): decode and encode by the layout rows of layouts/can_general.inc
// through the shared variable-length codec (codec_fixed.hpp;
// docs/format-notes.md §11, §12.1), with the version-3 header's static size
// written as each struct's static_part_size, and the relation checks of
// type 139 (object.hpp, frame_inconsistent).
#include "codec_fixed.hpp"
#include "layouts/can_general.inc"

#include <blfx/objects/can.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <tuple>

namespace blfx {

namespace detail {

// Two u64, at 0 and 8.
template <>
struct nested_binding<can_xl_bit_timing_data> {
  static constexpr const auto& rows = layouts::can_xl_bit_timing_data;
  static constexpr std::uint32_t size = 16;
  template <class X>
  static auto members(X& s) noexcept {
    return std::tie(s.bit_timing_configuration, s.hardware_channel_settings);
  }
};

BLFX_VARIABLE_BINDING(can_xl_channel_frame, can_xl_channel_frame, can_xl_channel_frame_parts,
                      (s.channel, s.tx_count, s.dir, s.frame_length, s.bit_count, s.id, s.sdt, s.dlc, s.data_length,
                       s.sbc, s.pcrc, s.vcid, s.af, s.stuff_count, s.fcrc, s.time_offset_brs_ns,
                       s.time_offset_crc_del_ns, s.flags, s.reserved, s.arbitration_data, s.fd_phase_data,
                       s.xl_phase_data),
                      (s.data));
BLFX_VARIABLE_BINDING(can_xl_channel_error_frame, can_xl_channel_error_frame, can_xl_channel_error_frame_parts,
                      (s.channel, s.validity_flags, s.error_code, s.error_position, s.message_flags, s.frame_length,
                       s.id, s.ads, s.sdt, s.dlc, s.data_length, s.sbc, s.pcrc, s.vcid, s.af, s.fcrc, s.fcp, s.das,
                       s.time_offset_arb2data_ns, s.time_offset_data2arb_ns, s.reserved, s.arbitration_data,
                       s.fd_phase_data, s.xl_phase_data),
                      (s.data));

static_assert(variable_rows_ok<can_xl_channel_frame>, "the layout rows of can_xl_channel_frame do not match");
static_assert(variable_rows_ok<can_xl_channel_error_frame>,
              "the layout rows of can_xl_channel_error_frame do not match");

static_assert(static_size_matches_row<can_xl_channel_frame>(), "type 139's static size does not match its row");
static_assert(static_size_matches_row<can_xl_channel_error_frame>(), "type 140's static size does not match its row");

// exceeds_documented_max when the data holds more than the documents'
// 2048 bytes (§3.39, §3.40: "The maximum value is 2048").
inline object_flags data_above_max(const std::optional<std::span<const std::byte>>& data) noexcept {
  return data && data->size() > 2048 ? object_flags::exceeds_documented_max : object_flags::none;
}

// The data length §3.39's DLC table gives a CAN (fd false) or CAN FD (fd
// true) frame of DLC 0 to 15.
constexpr std::uint32_t can_table_length(std::uint32_t dlc, bool fd) noexcept {
  constexpr std::array<std::uint32_t, 7> fd_lengths{12, 16, 20, 24, 32, 48, 64};  // DLC 9 to 15
  if (dlc <= 8) {
    return dlc;
  }
  return fd ? fd_lengths[dlc - 9] : 8;
}

// Type 139: the data maximum, then the relations of object.hpp's
// frame_inconsistent, when the flags, the DLC and the data length are all
// present. The remote bit is read first: a remote frame follows the remote
// rules alone, whatever its other bits say.
template <>
struct variable_hooks<can_xl_channel_frame> {
  static object_flags decode_flags(const can_xl_channel_frame& s) noexcept {
    using S = can_xl_channel_frame;
    object_flags f = data_above_max(s.data);
    if (!s.flags || !s.dlc || !s.data_length) {
      return f;
    }
    const std::uint32_t bits = *s.flags;
    const std::uint32_t dlc = *s.dlc;
    const std::uint32_t length = *s.data_length;
    if ((bits & S::flag_remote) != 0) {
      if (dlc > S::documented_max_dlc) {
        f = f | object_flags::exceeds_documented_max;
      }
      if (length != 0 || (bits & (S::flag_fdf | S::flag_xlf)) != 0) {
        f = f | object_flags::frame_inconsistent;
      }
    } else if ((bits & S::flag_xlf) != 0) {
      if (dlc > S::documented_max_xl_dlc) {
        f = f | object_flags::exceeds_documented_max;
      }
      if (length != dlc + 1) {  // std::uint32_t: DLC 0xFFFF asks for 65536
        f = f | object_flags::frame_inconsistent;
      }
    } else if (dlc > S::documented_max_dlc) {
      f = f | object_flags::exceeds_documented_max;
    } else if (length != can_table_length(dlc, (bits & S::flag_fdf) != 0)) {
      f = f | object_flags::frame_inconsistent;
    }
    return f;
  }
};

// Type 140: the data maximum only (its data length depends on the error's
// position, §3.40).
template <>
struct variable_hooks<can_xl_channel_error_frame> {
  static object_flags decode_flags(const can_xl_channel_error_frame& s) noexcept { return data_above_max(s.data); }
};

}  // namespace detail

BLFX_VARIABLE_CODEC(can_xl_channel_frame)        // type 139 (CAN_and_General §3.39; version-3 header)
BLFX_VARIABLE_CODEC(can_xl_channel_error_frame)  // type 140 (§3.40; version-3 header)

}  // namespace blfx
