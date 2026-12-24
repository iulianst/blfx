// Which member of each frame type is its id, flag word and payload: the
// facts a Table offers under one name for every type. A function that returns
// nothing (void) for a struct says that the type has no such fact.
#ifndef BLFX_PYTHON_FACTS_HPP
#define BLFX_PYTHON_FACTS_HPP

#include "fields.hpp"

#include <algorithm>
#include <array>
#include <span>

namespace blfx_py {

template <class T, class... Ts>
inline constexpr bool is_one_of = (std::is_same_v<T, Ts> || ...);

template <class T>
std::optional<std::uint32_t> as_number(const std::optional<T>& value) noexcept {
  return value ? std::optional<std::uint32_t>(*value) : std::nullopt;
}

// The identifier of the frame.
template <class T>
auto id_of(const T& s) noexcept {
  if constexpr (is_one_of<T, blfx::can_message, blfx::can_message2, blfx::can_error_frame_ext, blfx::can_fd_message64,
                          blfx::can_fd_error_frame64, blfx::can_xl_channel_frame, blfx::can_xl_channel_error_frame,
                          blfx::lin_message, blfx::lin_crc_error, blfx::lin_receive_error, blfx::lin_send_error,
                          blfx::lin_dlc_info, blfx::lin_checksum_info, blfx::lin_disturbance_event>) {
    return as_number(s.id);
  } else if constexpr (is_one_of<T, blfx::flexray_v6_message, blfx::flexray_vfr_receive_msg,
                                 blfx::flexray_vfr_receive_msg_ex>) {
    return as_number(s.frame_id);
  } else if constexpr (is_one_of<T, blfx::lin_message2, blfx::lin_crc_error2, blfx::lin_receive_error2,
                                 blfx::lin_short_or_slow_response, blfx::lin_short_or_slow_response2>) {
    const auto& event = s.lin_timestamp_event;
    return event ? std::optional<std::uint32_t>(event->lin_msg_descr_event.id) : std::nullopt;
  } else if constexpr (is_one_of<T, blfx::lin_send_error2>) {
    const auto& event = s.lin_msg_descr_event;
    return event ? std::optional<std::uint32_t>(event->id) : std::nullopt;
  }
}

// The frame's flag word; what its bits mean is the type's own.
template <class T>
auto flags_of(const T& s) noexcept {
  if constexpr (is_one_of<T, blfx::can_message, blfx::can_message2, blfx::can_error_frame_ext, blfx::can_fd_message64,
                          blfx::can_fd_error_frame64, blfx::can_xl_channel_frame, blfx::ethernet_frame_ex,
                          blfx::ethernet_error_ex, blfx::wlan_frame>) {
    return as_number(s.flags);
  } else if constexpr (is_one_of<T, blfx::can_xl_channel_error_frame>) {
    return as_number(s.message_flags);
  } else if constexpr (is_one_of<T, blfx::flexray_vfr_receive_msg, blfx::flexray_vfr_receive_msg_ex>) {
    return as_number(s.frame_flags);
  } else if constexpr (is_one_of<T, blfx::afdx_frame>) {
    return as_number(s.afdx_flags);
  }
}

// The first `count` bytes of an array member, never more than it has.
template <std::size_t N, class Count>
std::optional<std::span<const std::byte>> first_bytes(const std::optional<std::array<std::byte, N>>& data,
                                                      const std::optional<Count>& count) noexcept {
  if (!data || !count) {
    return std::nullopt;
  }
  return std::span<const std::byte>(*data).first(std::min<std::size_t>(*count, N));
}

// The frame's data bytes the object holds. They lie in the struct or in the
// object's bytes. Types that hold data without a payload here: FlexRay 41,
// whose document does not say whether its length counts bytes or words
// (docs/format-notes.md, FlexRay); error frames and responses whose data may
// be only partly on the bus (CAN 73, LIN 61, 88, 105); MOST 22 and 23, whose
// array has no length; MOST fragments, which are not a whole frame's. The one
// word of A429 113 is the frame itself, not data in one.
template <class T>
auto payload_of(const T& s) noexcept {
  if constexpr (is_one_of<T, blfx::can_message, blfx::can_message2>) {
    // A remote frame carries no data, whatever its DLC and data array say.
    return s.flags && blfx::can_flag_rtr(*s.flags) ? std::optional(std::span<const std::byte>())
                                                   : first_bytes(s.data, s.dlc);
  } else if constexpr (is_one_of<T, blfx::lin_message, blfx::lin_crc_error>) {
    return first_bytes(s.data, s.dlc);
  } else if constexpr (is_one_of<T, blfx::lin_message2, blfx::lin_crc_error2>) {
    const auto& event = s.lin_timestamp_event;
    return first_bytes(s.data, event ? std::optional(event->lin_msg_descr_event.dlc) : std::nullopt);
  } else if constexpr (is_one_of<T, blfx::flexray_vfr_receive_msg, blfx::flexray_vfr_receive_msg_ex>) {
    return first_bytes(s.data_bytes, s.data_count);
  } else if constexpr (is_one_of<T, blfx::can_fd_message64, blfx::can_fd_error_frame64, blfx::can_xl_channel_frame,
                                 blfx::can_xl_channel_error_frame>) {
    return s.data;
  } else if constexpr (is_one_of<T, blfx::ethernet_frame, blfx::afdx_frame>) {
    return s.payload;
  } else if constexpr (is_one_of<T, blfx::ethernet_rx_error, blfx::ethernet_frame_ex, blfx::ethernet_error_ex,
                                 blfx::wlan_frame>) {
    return s.frame_data;
  } else if constexpr (is_one_of<T, blfx::most_pkt2, blfx::most150_pkt, blfx::most_ethernet_pkt, blfx::most50_pkt>) {
    return s.pkt_data;
  } else if constexpr (is_one_of<T, blfx::most150_message, blfx::most50_message>) {
    return s.msg;
  }
}

template <class T>
inline constexpr bool has_id = !std::is_void_v<decltype(id_of(std::declval<const T&>()))>;
template <class T>
inline constexpr bool has_flags = !std::is_void_v<decltype(flags_of(std::declval<const T&>()))>;
template <class T>
inline constexpr bool has_payload = !std::is_void_v<decltype(payload_of(std::declval<const T&>()))>;

}  // namespace blfx_py

#endif
