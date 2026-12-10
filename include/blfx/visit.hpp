/// @file
/// Typed access to objects: blfx::decode<T>() and blfx::visit().
///
/// decode<T>(view) decodes an object into the typed struct T of its type
/// (`blfx/objects/*.hpp`). Its span members (`trailing`, and a variable-length
/// type's parts) point into the view's bytes and are valid exactly as long as
/// they are (blfx/object.hpp); its other members are copies, and a span a
/// member function returns over them (valid_data(), error_text_view())
/// lives only as long as the struct. It
/// fails with errc::invalid_argument for an object of another type, with
/// errc::corrupt_object for an object shorter than its type's header (it has
/// no typed form) or whose variable parts' lengths run past its size; the
/// object itself stays readable as it is. A typed decode never fails
/// because an object is shorter or longer than its type's struct: members it
/// does not hold are absent, bytes past them are kept as `trailing`
/// (docs/format-notes.md §11).
///
/// visit(view, f) calls f with the typed struct when blfx has one for the
/// object's type and the decode succeeds; otherwise it calls f with the
/// object_view itself (an opaque object). When a typed decode was tried and
/// failed, that view's anomalies() carry object_flags::typed_decode_failed,
/// and object_flags::typed_unavailable as well when the object is too short
/// for its type's header.
///
/// Every overload of f must return the same type, ignoring references and
/// cv-qualifiers, and visit returns that type BY VALUE: the typed struct f
/// is given is visit's own temporary, so a reference f returns into it is
/// copied (or moved) out before the struct is destroyed. Nothing that points
/// into the struct may be returned, since it would dangle: a pointer or
/// reference wrapper to the struct or one of its members, or a span over a
/// member, valid_data() of the CAN messages and the `*_view()` texts of the
/// AFDX and A429 error events included (they point into the struct's own
/// arrays). Only a struct's span members (`trailing`, variable parts, the
/// CAN FD 64 data) and
/// the wide_text of a type-118 text point into the view's bytes; they may be
/// returned and stay valid as long as those bytes do. visit() cannot tell the
/// two kinds of span apart, so it does not check the visitor's return type.
#ifndef BLFX_VISIT_HPP
#define BLFX_VISIT_HPP

#include <blfx/error.hpp>
#include <blfx/export.hpp>
#include <blfx/object.hpp>
#include <blfx/object_type.hpp>
#include <blfx/objects/can.hpp>
#include <blfx/objects/ethernet.hpp>
#include <blfx/objects/flexray.hpp>
#include <blfx/objects/general.hpp>
#include <blfx/objects/lin.hpp>
#include <blfx/objects/most.hpp>
#include <blfx/objects/tpdiag.hpp>

#include <concepts>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace blfx {

namespace detail {

template <class... Ts>
struct type_list {};

// Whether the typed struct T decodes objects of type number n: its own
// accepts_type() when it has one (a struct shared by several numbers),
// else its `type`.
template <class T>
constexpr bool accepts_type(std::uint32_t n) noexcept {
  if constexpr (requires {
                  { T::accepts_type(n) } -> std::convertible_to<bool>;
                }) {
    return T::accepts_type(n);
  } else {
    return n == static_cast<std::uint32_t>(T::type);
  }
}

// `view` as visit() passes on an object whose typed decode failed, for
// whatever reason: flagged typed_decode_failed, and typed_unavailable as
// well when it is shorter than its type's header.
BLFX_API object_view opaque_fallback(const object_view& view);

// What visit() returns for a visitor F: the visitor's result on an
// object_view, by value (references and cv-qualifiers removed).
template <class F>
using visit_result_t = std::remove_cvref_t<std::invoke_result_t<F, const object_view&>>;

template <class R, class F, class Arg>
R visit_call(F&& f, Arg&& arg) {
  using own = std::remove_cvref_t<std::invoke_result_t<F, Arg>>;
  static_assert(std::is_same_v<own, R>, "every overload of a blfx::visit() visitor must return the same type");
  if constexpr (std::is_void_v<R>) {
    std::forward<F>(f)(std::forward<Arg>(arg));
  } else {
    // Copied or moved out here, before the struct the visitor saw is
    // destroyed.
    return R(std::forward<F>(f)(std::forward<Arg>(arg)));
  }
}

template <class R, class F>
R visit_list(type_list<>, const object_view& view, F&& f) {
  return visit_call<R>(std::forward<F>(f), view);
}

template <class R, class T, class... Rest, class F>
R visit_list(type_list<T, Rest...>, const object_view& view, F&& f) {
  if (accepts_type<T>(view.type())) {
    auto decoded = T::decode(view);
    if (decoded.has_value()) {
      return visit_call<R>(std::forward<F>(f), std::move(decoded).value());
    }
    return visit_call<R>(std::forward<F>(f), opaque_fallback(view));
  }
  return visit_list<R>(type_list<Rest...>{}, view, std::forward<F>(f));
}

// The typed structs visit() dispatches to.
using typed_structs =
    type_list<can_message, can_error_frame, can_overload_frame, can_driver_statistic, app_trigger, can_driver_error,
              can_driver_hw_sync, can_error_frame_ext, can_driver_error_ext, can_message2, can_settings_changed,
              can_fd_message64, can_fd_error_frame64, can_xl_channel_frame, can_xl_channel_error_frame,
              gps_event, wlan_statistic, afdx_statistic, afdx_status, afdx_bus_statistic, afdx_error_event,
              a429_error_event, a429_status, a429_bus_statistic, a429_message, data_lost_begin, data_lost_end,
              water_mark_event, tunnel_protocol_decoder_event, video_sync, environment_variable, app_text,
              system_variable, event_comment, wlan_frame,
              global_marker, afdx_frame, trigger_condition, test_structure, ethernet_status, ethernet_phy_state,
              ethernet_statistic, macsec_status, ten_base_t1s_status, ten_base_t1s_statistic,
              ten_base_t1s_cycle_statistic, ethernet_frame, ethernet_rx_error, ethernet_frame_ex, ethernet_error_ex,
              flexray_v6_start_cycle_event, flexray_v6_message, flexray_vfr_receive_msg,
              flexray_vfr_receive_msg_ex, flexray_vfr_start_cycle, flexray_vfr_status, flexray_vfr_error,
              lin_message, lin_crc_error, lin_receive_error, lin_send_error, lin_sync_error, lin_wakeup_event,
              lin_spike_event, lin_long_dom_signal_event, lin_statistic_event, lin_wakeup_event2, lin_spike_event2,
              lin_long_dom_signal_event2, lin_dlc_info, lin_checksum_info, lin_slave_timeout, lin_baudrate_event,
              lin_sleep_mode_event, lin_unexpected_wakeup, lin_disturbance_event, lin_sync_error2,
              lin_short_or_slow_response, lin_short_or_slow_response2, lin_scheduler_mode_change, lin_message2,
              lin_send_error2, lin_crc_error2, lin_receive_error2, most_spy, most_ctrl, most_light_lock,
              most_statistic, most_hw_mode, most_reg, most_gen_reg, most_net_state, most_data_lost, most_trigger,
              most_statistic_ex, most_tx_light, most_stress, most_system_event, most_ecl, most_pkt2,
              most_alloc_tab, most150_message, most150_pkt, most_ethernet_pkt, most150_message_fragment,
              most150_pkt_fragment, most_ethernet_pkt_fragment, most150_alloc_tab, most50_message, most50_pkt,
              diag_request_interpretation>;

// visit() over the typed structs Ts only.
template <class... Ts, class F>
decltype(auto) visit_as(const object_view& view, F&& f) {
  return visit_list<visit_result_t<F>>(type_list<Ts...>{}, view, std::forward<F>(f));
}

}  // namespace detail

/// Decodes `view` into T, the typed struct of its type (see
/// blfx/visit.hpp).
template <class T>
result<T> decode(object_view view) {
  return T::decode(view);
}

/// Calls `f` with the typed struct of `view`, or with the view itself (see
/// blfx/visit.hpp).
template <class F>
decltype(auto) visit(object_view view, F&& f) {
  return detail::visit_list<detail::visit_result_t<F>>(detail::typed_structs{}, view, std::forward<F>(f));
}

}  // namespace blfx

#endif
