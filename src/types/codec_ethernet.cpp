// The objects of the Ethernet document (§3.1 to §3.9, and §3.10 to §3.13 of
// the 2026 edition): decode and encode by
// the layout rows of layouts/ethernet.inc through the shared codecs
// (codec_fixed.hpp; docs/format-notes.md §11, §12.2).
#include "codec_fixed.hpp"
#include "layouts/ethernet.inc"

#include <blfx/endian.hpp>
#include <blfx/objects/ethernet.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <tuple>
#include <type_traits>

namespace blfx {

namespace detail {

BLFX_FIXED_BINDING(ethernet_status, ethernet_status, s.channel, s.flags, s.link_status, s.ethernet_phy, s.duplex,
                   s.mdi, s.connector, s.clock_mode, s.pairs, s.hardware_channel, s.bitrate, s.link_up_duration);
BLFX_FIXED_BINDING(ethernet_phy_state, ethernet_phy_state, s.channel, s.flags, s.phy_state, s.phy_event,
                   s.hardware_channel);
BLFX_FIXED_BINDING(ethernet_statistic, ethernet_statistic, s.channel, s.rcv_ok_hw, s.xmit_ok_hw, s.rcv_error_hw,
                   s.xmit_error_hw, s.rcv_bytes_hw, s.xmit_bytes_hw, s.rcv_no_buffer_hw, s.sqi, s.hardware_channel);
BLFX_FIXED_BINDING(macsec_status, macsec_status, s.channel, s.flags, s.link_status, s.addr, s.port, s.an,
                   s.hardware_channel);
BLFX_FIXED_BINDING(ten_base_t1s_status, ten_base_t1s_status, s.channel, s.status_field, s.hardware_channel);
BLFX_FIXED_BINDING(ten_base_t1s_statistic, ten_base_t1s_statistic, s.channel, s.remote_jabber_count,
                   s.corrupted_transmit_count, s.hardware_channel);
BLFX_FIXED_BINDING(ten_base_t1s_cycle_statistic, ten_base_t1s_cycle_statistic, s.channel, s.cycle_counter,
                   s.observed_empty_cycles, s.observed_cycles, s.curr_shortest_cycle_time, s.curr_longest_cycle_time,
                   s.flags, s.hardware_channel);

BLFX_VARIABLE_BINDING(ethernet_frame, ethernet_frame, ethernet_frame_parts,
                      (s.source_address, s.channel, s.destination_address, s.dir, s.ether_type, s.tpid, s.tci,
                       s.payload_length),
                      (s.payload));
BLFX_VARIABLE_BINDING(ethernet_rx_error, ethernet_rx_error, ethernet_rx_error_parts,
                      (s.struct_length, s.channel, s.dir, s.hardware_channel, s.fcs, s.frame_data_length,
                       s.reserved_46, s.error),
                      (s.frame_data));
BLFX_VARIABLE_BINDING(ethernet_frame_ex, ethernet_frame_ex, ethernet_frame_ex_parts,
                      (s.struct_length, s.flags, s.channel, s.hardware_channel, s.frame_duration, s.frame_checksum,
                       s.dir, s.frame_length, s.frame_handle, s.reserved),
                      (s.frame_data));
BLFX_VARIABLE_BINDING(ethernet_error_ex, ethernet_error_ex, ethernet_error_ex_parts,
                      (s.struct_length, s.flags, s.channel, s.hardware_channel, s.frame_duration, s.frame_checksum,
                       s.dir, s.frame_length, s.frame_handle, s.error),
                      (s.frame_data));

// Each binding is checked here by name, and again inside the codecs.
static_assert(rows_ok<ethernet_status>, "the layout rows of ethernet_status do not match its members");
static_assert(rows_ok<ethernet_phy_state>, "the layout rows of ethernet_phy_state do not match its members");
static_assert(rows_ok<ethernet_statistic>, "the layout rows of ethernet_statistic do not match its members");
static_assert(rows_ok<macsec_status>, "the layout rows of macsec_status do not match its members");
static_assert(rows_ok<ten_base_t1s_status>, "the layout rows of ten_base_t1s_status do not match its members");
static_assert(rows_ok<ten_base_t1s_statistic>, "the layout rows of ten_base_t1s_statistic do not match its members");
static_assert(rows_ok<ten_base_t1s_cycle_statistic>,
              "the layout rows of ten_base_t1s_cycle_statistic do not match its members");
static_assert(variable_rows_ok<ethernet_frame>, "the layout rows of ethernet_frame do not match its members");
static_assert(variable_rows_ok<ethernet_rx_error>, "the layout rows of ethernet_rx_error do not match its members");
static_assert(variable_rows_ok<ethernet_frame_ex>, "the layout rows of ethernet_frame_ex do not match its members");
static_assert(variable_rows_ok<ethernet_error_ex>, "the layout rows of ethernet_error_ex do not match its members");

namespace {

// exceeds_documented_max when a part holds more bytes than the document
// allows.
object_flags above(const std::optional<std::span<const std::byte>>& part, std::uint32_t max) noexcept {
  return part && part->size() > max ? object_flags::exceeds_documented_max : object_flags::none;
}

// The structure length at +32 of types 120 to 123: written as 30 whatever the
// struct holds (format-notes §12.2), wherever the member's bytes are written:
// always in the whole fixed part, in the short form only when the member is
// present (the trailing bytes then start after it, never at +32).
template <class S>
void write_struct_length(const S& s, std::span<std::byte> out, bool short_form) noexcept {
  if (!short_form || s.struct_length.has_value()) {
    (void)store_le<std::uint16_t>(out, 32, S::written_struct_length);
  }
}

}  // namespace

// Type 71: at most 1582 payload bytes (Ethernet §3.1).
template <>
struct variable_hooks<ethernet_frame> {
  static object_flags decode_flags(const ethernet_frame& s) noexcept {
    return above(s.payload, ethernet_frame::documented_max_payload);
  }
};

// Types 120 to 123: at most 1612 frame bytes (Ethernet §3.6 to §3.9), and the
// structure length written as 30.
template <>
struct variable_hooks<ethernet_frame_ex> {
  static object_flags decode_flags(const ethernet_frame_ex& s) noexcept {
    return above(s.frame_data, ethernet_frame_ex::documented_max_frame);
  }
  static void encode_fixed_values(const ethernet_frame_ex& s, std::span<std::byte> out, bool short_form) noexcept {
    write_struct_length(s, out, short_form);
  }
};

template <>
struct variable_hooks<ethernet_error_ex> {
  static object_flags decode_flags(const ethernet_error_ex& s) noexcept {
    return above(s.frame_data, ethernet_error_ex::documented_max_frame);
  }
  static void encode_fixed_values(const ethernet_error_ex& s, std::span<std::byte> out, bool short_form) noexcept {
    write_struct_length(s, out, short_form);
  }
};

// encode_variable() calls encode_fixed_values only when the call it makes
// compiles (a requires guard), so a hook whose signature drifted would be
// skipped silently and the structure length left as the struct holds it.
// Check here that each hook has the documented signature and is callable
// with exactly the arguments encode_variable() passes (a const struct, a
// const span over the output, a const bool).
template <class S>
inline constexpr bool fixed_values_hook_ok =
    requires(const S& s, const std::span<std::byte> o, const bool short_form) {
      variable_hooks<S>::encode_fixed_values(s, o, short_form);
    } && std::is_same_v<decltype(&variable_hooks<S>::encode_fixed_values),
                        void (*)(const S&, std::span<std::byte>, bool) noexcept>;
static_assert(fixed_values_hook_ok<ethernet_frame_ex>,
              "variable_hooks<ethernet_frame_ex>::encode_fixed_values does not match the call encode_variable() makes");
static_assert(fixed_values_hook_ok<ethernet_error_ex>,
              "variable_hooks<ethernet_error_ex>::encode_fixed_values does not match the call encode_variable() makes");

}  // namespace detail

BLFX_FIXED_CODEC(ethernet_status)        // type 103 (Ethernet §3.2; 48- and 56-byte objects)
BLFX_FIXED_CODEC(ethernet_phy_state)     // type 133 (§3.3)
BLFX_FIXED_CODEC(ethernet_statistic)     // type 114 (§3.4)
BLFX_FIXED_CODEC(macsec_status)          // type 134 (§3.10, 2026 edition)
BLFX_FIXED_CODEC(ten_base_t1s_status)    // type 136 (§3.11, 2026 edition)
BLFX_FIXED_CODEC(ten_base_t1s_statistic)  // type 137 (§3.12, 2026 edition; 2-byte hardware channel)
BLFX_FIXED_CODEC(ten_base_t1s_cycle_statistic)  // type 141 (§3.13, 2026 edition)
BLFX_VARIABLE_CODEC_HOT(ethernet_frame)      // type 71 (§3.1)
BLFX_VARIABLE_CODEC(ethernet_rx_error)   // type 102 (§3.5; unlisted member at 46)
BLFX_VARIABLE_CODEC_HOT(ethernet_frame_ex)   // types 120, 121 (§3.6, §3.7)
BLFX_VARIABLE_CODEC(ethernet_error_ex)   // types 122, 123 (§3.8, §3.9)

}  // namespace blfx
