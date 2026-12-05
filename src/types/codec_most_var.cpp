// The variable-length objects of the MOST document (types 33, 69, 76 to 81,
// 83 to 85; MOST §3.7, §3.16, §3.18 to §3.23, §3.25 to §3.27): decode and
// encode by the layout rows of layouts/most.inc through the shared codec
// (codec_fixed.hpp; docs/format-notes.md §11, §12.5). All carry the
// version-2 header; the codec takes it from the type table. Type 32 (MOST
// §3.6) has no typed form.
#include "codec_fixed.hpp"
#include "layouts/most.inc"

#include <blfx/objects/most.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <tuple>

namespace blfx {

namespace detail {

BLFX_VARIABLE_BINDING(most_pkt2, most_pkt2, most_pkt2_parts,
                      (s.channel, s.dir, s.reserved_43, s.source_adr, s.dest_adr, s.arbitration, s.time_res,
                       s.quads_to_follow, s.crc, s.priority, s.transfer_type, s.state, s.pkt_data_length),
                      (s.pkt_data));
BLFX_VARIABLE_BINDING(most_alloc_tab, most_alloc_tab, most_alloc_tab_parts, (s.channel, s.length), (s.table_data));
BLFX_VARIABLE_BINDING(most150_message, most150_message, most150_message_parts,
                      (s.channel, s.dir, s.reserved_43, s.source_adr, s.dest_adr, s.transfer_type, s.state,
                       s.ack_nack, s.reserved_55, s.crc, s.p_ack, s.c_ack, s.priority, s.p_index, s.msg_len),
                      (s.msg));
BLFX_VARIABLE_BINDING(most150_pkt, most150_pkt, most150_pkt_parts,
                      (s.channel, s.dir, s.reserved_43, s.source_adr, s.dest_adr, s.transfer_type, s.state,
                       s.ack_nack, s.reserved_55, s.crc, s.p_ack, s.c_ack, s.priority, s.p_index, s.pkt_data_length),
                      (s.pkt_data));
BLFX_VARIABLE_BINDING(most_ethernet_pkt, most_ethernet_pkt, most_ethernet_pkt_parts,
                      (s.channel, s.dir, s.reserved_43, s.source_mac_adr, s.dest_mac_adr, s.transfer_type, s.state,
                       s.ack_nack, s.reserved_67, s.crc, s.p_ack, s.c_ack, s.reserved_74, s.pkt_data_length),
                      (s.pkt_data));
BLFX_VARIABLE_BINDING(most150_message_fragment, most150_message_fragment, most150_message_fragment_parts,
                      (s.channel, s.reserved_42, s.ack_nack, s.valid_mask, s.source_adr, s.dest_adr, s.p_ack, s.c_ack,
                       s.priority, s.p_index, s.crc, s.data_len, s.data_len_announced, s.first_data_len),
                      (s.first_data));
BLFX_VARIABLE_BINDING(most150_pkt_fragment, most150_pkt_fragment, most150_pkt_fragment_parts,
                      (s.channel, s.reserved_42, s.ack_nack, s.valid_mask, s.source_adr, s.dest_adr, s.p_ack, s.c_ack,
                       s.priority, s.p_index, s.crc, s.data_len, s.data_len_announced, s.first_data_len),
                      (s.first_data));
BLFX_VARIABLE_BINDING(most_ethernet_pkt_fragment, most_ethernet_pkt_fragment, most_ethernet_pkt_fragment_parts,
                      (s.channel, s.reserved_42, s.ack_nack, s.valid_mask, s.source_mac_adr, s.dest_mac_adr, s.p_ack,
                       s.c_ack, s.reserved_66, s.crc, s.data_len, s.data_len_announced, s.first_data_len),
                      (s.first_data));
BLFX_VARIABLE_BINDING(most150_alloc_tab, most150_alloc_tab, most150_alloc_tab_parts,
                      (s.channel, s.event_mode_flags, s.free_bytes, s.length), (s.table_data));
BLFX_VARIABLE_BINDING(most50_message, most50_message, most50_message_parts,
                      (s.channel, s.dir, s.reserved_43, s.source_adr, s.dest_adr, s.transfer_type, s.state,
                       s.ack_nack, s.reserved_55, s.crc, s.reserved_60, s.reserved_61, s.priority, s.reserved_63,
                       s.msg_len),
                      (s.msg));
BLFX_VARIABLE_BINDING(most50_pkt, most50_pkt, most50_pkt_parts,
                      (s.channel, s.dir, s.reserved_43, s.source_adr, s.dest_adr, s.transfer_type, s.state,
                       s.ack_nack, s.reserved_55, s.crc, s.reserved_60, s.reserved_61, s.priority, s.reserved_63,
                       s.pkt_data_length),
                      (s.pkt_data));

// Each binding is checked here by name, and again inside decode_variable,
// variable_size and encode_variable.
#define BLFX_ROWS_OK(S) static_assert(variable_rows_ok<S>, "the layout rows of " #S " do not match its members")
BLFX_ROWS_OK(most_pkt2);
BLFX_ROWS_OK(most_alloc_tab);
BLFX_ROWS_OK(most150_message);
BLFX_ROWS_OK(most150_pkt);
BLFX_ROWS_OK(most_ethernet_pkt);
BLFX_ROWS_OK(most150_message_fragment);
BLFX_ROWS_OK(most150_pkt_fragment);
BLFX_ROWS_OK(most_ethernet_pkt_fragment);
BLFX_ROWS_OK(most150_alloc_tab);
BLFX_ROWS_OK(most50_message);
BLFX_ROWS_OK(most50_pkt);
#undef BLFX_ROWS_OK

namespace {

// exceeds_documented_max when a part holds more bytes than the document
// states for it (format-notes §12.5). The part is held whole and its length
// member kept as found.
object_flags above(const std::optional<std::span<const std::byte>>& part, std::uint32_t max) noexcept {
  return part && part->size() > max ? object_flags::exceeds_documented_max : object_flags::none;
}

}  // namespace

// Type 33: the packet data length, at most 1014 bytes (MOST §3.7).
template <>
struct variable_hooks<most_pkt2> {
  static object_flags decode_flags(const most_pkt2& s) noexcept {
    return above(s.pkt_data, most_pkt2::documented_max_pkt_data);
  }
};

// Type 76: the message length, stated as 6 to 51 bytes (MOST §3.18); only
// the maximum is flagged.
template <>
struct variable_hooks<most150_message> {
  static object_flags decode_flags(const most150_message& s) noexcept {
    return above(s.msg, most150_message::documented_max_msg);
  }
};

// Type 77: the packet data holds at most 1524 bytes (MOST §3.19).
template <>
struct variable_hooks<most150_pkt> {
  static object_flags decode_flags(const most150_pkt& s) noexcept {
    return above(s.pkt_data, most150_pkt::documented_max_pkt_data);
  }
};

// Type 78: the packet data holds at most 1506 bytes (MOST §3.20).
template <>
struct variable_hooks<most_ethernet_pkt> {
  static object_flags decode_flags(const most_ethernet_pkt& s) noexcept {
    return above(s.pkt_data, most_ethernet_pkt::documented_max_pkt_data);
  }
};

// Types 79 to 81: the bytes held in mFirstData, at most 1524 (MOST §3.21
// to §3.23).
template <>
struct variable_hooks<most150_message_fragment> {
  static object_flags decode_flags(const most150_message_fragment& s) noexcept {
    return above(s.first_data, most150_message_fragment::documented_max_first_data);
  }
};
template <>
struct variable_hooks<most150_pkt_fragment> {
  static object_flags decode_flags(const most150_pkt_fragment& s) noexcept {
    return above(s.first_data, most150_pkt_fragment::documented_max_first_data);
  }
};
template <>
struct variable_hooks<most_ethernet_pkt_fragment> {
  static object_flags decode_flags(const most_ethernet_pkt_fragment& s) noexcept {
    return above(s.first_data, most_ethernet_pkt_fragment::documented_max_first_data);
  }
};

// Type 83: the table length is required to be a multiple of 4 (MOST §3.25); table
// data that is not a whole number of 4-byte records is malformed, its bytes
// still delivered (format-notes §12.5).
template <>
struct variable_hooks<most150_alloc_tab> {
  static object_flags decode_flags(const most150_alloc_tab& s) noexcept {
    return s.table_data && s.table_data->size() % most150_alloc_tab::table_record_size != 0 ? object_flags::malformed
                                                                                           : object_flags::none;
  }
};

// Type 84: the message length, stated as 5 to 17 bytes (MOST §3.26); only
// the maximum is flagged.
template <>
struct variable_hooks<most50_message> {
  static object_flags decode_flags(const most50_message& s) noexcept {
    return above(s.msg, most50_message::documented_max_msg);
  }
};

// Type 85: the packet data holds at most 1014 bytes (MOST §3.27).
template <>
struct variable_hooks<most50_pkt> {
  static object_flags decode_flags(const most50_pkt& s) noexcept {
    return above(s.pkt_data, most50_pkt::documented_max_pkt_data);
  }
};

}  // namespace detail

BLFX_VARIABLE_CODEC(most_pkt2)                   // type 33 (MOST §3.7)
BLFX_VARIABLE_CODEC(most_alloc_tab)              // type 69 (§3.16)
BLFX_VARIABLE_CODEC(most150_message)             // type 76 (§3.18)
BLFX_VARIABLE_CODEC(most150_pkt)                 // type 77 (§3.19)
BLFX_VARIABLE_CODEC(most_ethernet_pkt)           // type 78 (§3.20)
BLFX_VARIABLE_CODEC(most150_message_fragment)    // type 79 (§3.21)
BLFX_VARIABLE_CODEC(most150_pkt_fragment)        // type 80 (§3.22)
BLFX_VARIABLE_CODEC(most_ethernet_pkt_fragment)  // type 81 (§3.23)
BLFX_VARIABLE_CODEC(most150_alloc_tab)           // type 83 (§3.25)
BLFX_VARIABLE_CODEC(most50_message)              // type 84 (§3.26)
BLFX_VARIABLE_CODEC(most50_pkt)                  // type 85 (§3.27)

}  // namespace blfx
