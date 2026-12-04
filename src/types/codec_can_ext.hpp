// The CAN FD extended bit timing block as a nested structure of the shared
// codec (internal): type 129 holds it as a member, the CAN FD 64 objects
// (types 101, 104) as their extension block (CAN_and_General §3.4, the text
// after the member table; docs/format-notes.md §12.1, §13). One binding,
// included by every codec that reads or writes the block.
#ifndef BLFX_SRC_TYPES_CODEC_CAN_EXT_HPP
#define BLFX_SRC_TYPES_CODEC_CAN_EXT_HPP

#include "codec_fixed.hpp"
#include "layouts/can_general.inc"

#include <blfx/objects/can.hpp>

#include <cstdint>
#include <tuple>

namespace blfx::detail {

// Two u32, at 0 and 4.
template <>
struct nested_binding<can_fd_ext_frame_data> {
  static constexpr const auto& rows = layouts::can_fd_ext_frame_data;
  static constexpr std::uint32_t size = 8;
  template <class X>
  static auto members(X& s) noexcept {
    return std::tie(s.btr_ext_arb, s.btr_ext_data);
  }
};

}  // namespace blfx::detail

#endif
