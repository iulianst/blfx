// The four common LIN event structures as nested structures of the shared
// codec (internal): the bus event (LIN §3.1.4), the synch field event
// (§3.1.5), the message descriptor (§3.1.6) and the databyte timestamp
// event (§3.1.7), each nesting the one before it at its start
// (docs/format-notes.md §12.4). One binding each, included by every codec
// that reads or writes them; the rows of each are checked against its
// members here, whether or not an object of this build holds it.
#ifndef BLFX_SRC_TYPES_CODEC_LIN_HELPERS_HPP
#define BLFX_SRC_TYPES_CODEC_LIN_HELPERS_HPP

#include "codec_fixed.hpp"
#include "layouts/lin.inc"

#include <blfx/objects/lin.hpp>

#include <cstdint>
#include <tuple>

namespace blfx::detail {

template <>
struct nested_binding<lin_bus_event> {
  static constexpr const auto& rows = layouts::lin_bus_event;
  static constexpr std::uint32_t size = 16;
  template <class X>
  static auto members(X& s) noexcept {
    return std::tie(s.sof, s.event_baudrate, s.channel, s.reserved);
  }
};

template <>
struct nested_binding<lin_synch_field_event> {
  static constexpr const auto& rows = layouts::lin_synch_field_event;
  static constexpr std::uint32_t size = 32;
  template <class X>
  static auto members(X& s) noexcept {
    return std::tie(s.lin_bus_event, s.synch_break_length, s.synch_del_length);
  }
};

template <>
struct nested_binding<lin_message_descriptor> {
  static constexpr const auto& rows = layouts::lin_message_descriptor;
  static constexpr std::uint32_t size = 40;
  template <class X>
  static auto members(X& s) noexcept {
    return std::tie(s.lin_synch_field_event, s.supplier_id, s.message_id, s.nad, s.id, s.dlc, s.checksum_model);
  }
};

template <>
struct nested_binding<lin_databyte_timestamp_event> {
  static constexpr const auto& rows = layouts::lin_databyte_timestamp_event;
  static constexpr std::uint32_t size = 112;
  template <class X>
  static auto members(X& s) noexcept {
    return std::tie(s.lin_msg_descr_event, s.databyte_timestamps);
  }
};

// Each binding checked by name (rows as wide as the members, ascending,
// inside the structure), and its disk width the measured size.
#define BLFX_NESTED_OK(T, N)                                                                     \
  static_assert(nested_rows_check<T>(), "the rows of " #T " do not match its members");        \
  static_assert(disk_width<T>() == (N), "the disk width of " #T " is not its measured size")
BLFX_NESTED_OK(lin_bus_event, 16);
BLFX_NESTED_OK(lin_synch_field_event, 32);
BLFX_NESTED_OK(lin_message_descriptor, 40);
BLFX_NESTED_OK(lin_databyte_timestamp_event, 112);
#undef BLFX_NESTED_OK

}  // namespace blfx::detail

#endif
