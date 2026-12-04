// The CAN FD 64 objects of the CAN_and_General document: type 101 (§3.4) and
// type 104 (§3.7). Their fixed part is read and written by the shared
// codec's member machinery (codec_fixed.hpp); their data and extension block
// follow the rules of docs/format-notes.md §13, which neither the fixed-size
// nor the variable-length codec covers: the data is as long as a member
// says (at most 64 bytes), and the extension block lies where another
// member points, measured from the object's start.
#include "codec_can_ext.hpp"
#include "codec_fixed.hpp"
#include "layouts/can_general.inc"

#include "../result_util.hpp"

#include <blfx/objects/can.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <type_traits>

namespace blfx {

namespace detail {

BLFX_FIXED_BINDING(can_fd_message64, can_fd_message64, s.channel, s.dlc, s.valid_data_bytes, s.tx_count, s.id,
                   s.frame_length, s.flags, s.btr_cfg_arb, s.btr_cfg_data, s.time_offset_brs_ns,
                   s.time_offset_crc_del_ns, s.bit_count, s.dir, s.ext_data_offset, s.crc);
BLFX_FIXED_BINDING(can_fd_error_frame64, can_fd_error_frame64, s.channel, s.dlc, s.valid_data_bytes, s.ecc, s.flags,
                   s.error_code_ext, s.ext_flags, s.ext_data_offset, s.reserved1, s.id, s.frame_length,
                   s.btr_cfg_arb, s.btr_cfg_data, s.time_offset_brs_ns, s.time_offset_crc_del_ns, s.crc,
                   s.error_position, s.reserved2);

namespace {

// The size of each type's C structure: what the full form writes.
template <class S>
struct fd64_structure;
template <>
struct fd64_structure<can_fd_message64> {
  static constexpr std::uint32_t size = layouts::can_fd_message64_size;
};
template <>
struct fd64_structure<can_fd_error_frame64> {
  static constexpr std::uint32_t size = layouts::can_fd_error_frame64_size;
};

constexpr std::uint64_t max_data = 64;  // the most data bytes the documents allow (§3.4, §3.7)
constexpr std::uint64_t ext_size = 8;   // the extension block, two u32

// The compile-time checks of a CAN FD 64 struct's rows (blfx's own tables,
// never file data): row 0 the 32-byte header at 0; one row per member, each
// as wide as the member's value type, ascending without overlap, inside the
// fixed part, equal 64- and 32-bit offsets; then exactly two rows, the
// 64-byte data array at the fixed part's end and the 8-byte extension block
// right after it; the structure ends after them, within its alignment (8).
// The valid data bytes and extension data offset members are single bytes.
template <class S, std::size_t... I>
consteval bool fd64_rows_check(std::index_sequence<I...>) {
  constexpr const auto& rows = binding<S>::rows;
  constexpr std::size_t n = sizeof...(I);
  constexpr std::uint64_t fixed = S::disk_fixed_size;
  bool ok = std::size(rows) == n + 3 && rows[0].disk_offset == 0 && rows[0].size == 32 &&
            ((rows[I + 1].size == disk_width<member_value<S, I>>()) && ...);
  for (std::size_t i = 0; i < std::size(rows); ++i) {
    ok = ok && rows[i].size != 0 && rows[i].kind != member_kind::pointer &&
         rows[i].mem64_offset == rows[i].disk_offset && rows[i].mem32_offset == rows[i].disk_offset &&
         (i == 0 || rows[i].disk_offset >= std::uint64_t{rows[i - 1].disk_offset} + rows[i - 1].size);
  }
  const member_row& last_member = rows[n];
  const member_row& data = rows[n + 1];
  const member_row& ext = rows[n + 2];
  ok = ok && std::uint64_t{last_member.disk_offset} + last_member.size <= fixed;
  ok = ok && data.disk_offset == fixed && data.size == max_data && data.kind == member_kind::bytes;
  ok = ok && ext.disk_offset == fixed + max_data && ext.size == ext_size && ext.kind == member_kind::bytes;
  const std::uint64_t structure = fd64_structure<S>::size;
  ok = ok && structure >= fixed + max_data + ext_size && structure < fixed + max_data + ext_size + 8;
  // The full form's offset (fixed + 64) fits the 1-byte offset member.
  ok = ok && fixed + max_data <= 0xFF;
  return ok && std::is_same_v<decltype(S::valid_data_bytes), std::optional<std::uint8_t>> &&
         std::is_same_v<decltype(S::ext_data_offset), std::optional<std::uint8_t>> &&
         std::is_same_v<decltype(S::data), std::optional<std::span<const std::byte>>> &&
         std::is_same_v<decltype(S::data_gap), std::optional<std::span<const std::byte>>> &&
         std::is_same_v<decltype(S::ext_frame_data), std::optional<can_fd_ext_frame_data>>;
}

template <class S>
inline constexpr bool fd64_rows_ok = fd64_rows_check<S>(std::make_index_sequence<std::tuple_size_v<member_tuple<S>>>{});

static_assert(fd64_rows_ok<can_fd_message64>, "the layout rows of can_fd_message64 do not match its members");
static_assert(fd64_rows_ok<can_fd_error_frame64>, "the layout rows of can_fd_error_frame64 do not match its members");

template <class S>
result<S> decode_fd64(const object_view& view) {
  static_assert(fd64_rows_ok<S>, "the layout rows of this struct do not match its members");
  auto begun = begin_decode(view, typed_row_of(S::type));
  if (!begun) {
    return error_result<S>(std::move(begun).error());
  }
  const typed_object& t = begun.value();
  S s;
  s.header = t.header;
  each_member<S>(s, [&t](auto& m, const member_row& r) {
    m = read_member<typename std::remove_cvref_t<decltype(m)>::value_type>(t, r.disk_offset);
  });
  s.anomalies = t.anomalies;
  constexpr std::uint64_t fixed = S::disk_fixed_size;
  // Checked before either member is used: below the fixed part neither the
  // valid data bytes nor the offset says anything (format-notes §11, §13).
  if (!holds_fixed_part(t, fixed)) {
    s.trailing = trailing_after(t, extent_of(s).end);
    s.anomalies = s.anomalies | object_flags::fixed_part_short;
    return s;
  }
  // Both members lie inside the fixed part, which the object holds.
  if (!s.valid_data_bytes || !s.ext_data_offset) {
    internal_error("a CAN FD 64 member inside the fixed part could not be read");
  }
  const std::uint64_t osz = t.bytes.size();
  const std::uint64_t valid = *s.valid_data_bytes;
  if (valid > max_data) {
    s.anomalies = s.anomalies | object_flags::exceeds_documented_max;
  }
  const std::uint64_t named = std::min(valid, max_data);
  std::uint64_t held = named;
  if (named > osz - fixed) {  // osz >= fixed (checked above)
    held = osz - fixed;
    s.anomalies = s.anomalies | object_flags::data_truncated;
  }
  const auto data = member_bytes(t, fixed, held);
  if (!data) {
    // Not reachable after the clamp above; an internal error, so that no
    // bounded read can hide a broken clamp.
    internal_error("CAN FD 64 data past the object passed the length clamp");
  }
  s.data = *data;
  std::uint64_t end = fixed + held;
  const std::uint64_t offset = *s.ext_data_offset;
  if (offset != 0 && offset + ext_size <= osz) {  // the offset is one byte: no overflow
    const auto block = member_bytes(t, offset, ext_size);
    if (!block) {
      internal_error("a CAN FD 64 extension block past the object passed the bound check");
    }
    s.ext_frame_data = read_value<can_fd_ext_frame_data>(*block);
    if (offset < fixed + named) {
      s.anomalies = s.anomalies | object_flags::ext_overlaps;
    }
    if (offset > end) {
      // The gap [end, offset): the data is whole here (a cut data would end
      // at osz, past the block's start). Kept as a view; the full form
      // writes it back only where it sits, from the data's end to F + 64,
      // so a gap before a block anywhere else is flagged: no form keeps it.
      const auto gap = member_bytes(t, end, offset - end);
      if (!gap) {
        internal_error("a CAN FD 64 gap past the object passed the bound check");
      }
      s.data_gap = *gap;
      if (offset != fixed + max_data &&
          std::any_of(gap->begin(), gap->end(), [](std::byte b) { return b != std::byte{0}; })) {
        s.anomalies = s.anomalies | object_flags::data_gap_dropped;
      }
    }
    end = std::max(end, offset + ext_size);
  }
  s.trailing = trailing_after(t, end);
  return s;
}

// Where an encode puts everything (format-notes §13). Every position is at
// most osz, which encoded_object_size() bounded by 2^32 - 1.
struct fd64_plan {
  bool short_form = false;
  std::uint64_t data_size = 0;
  bool ext = false;          // the block is written (at ext_at)
  std::uint64_t ext_at = 0;
  bool gap = false;          // data_gap is written, right after the data (full form only)
  std::uint8_t offset = 0;   // the extension data offset written
  std::uint64_t tail_at = 0; // where the trailing bytes go; everything before it is zeroed first
  std::uint64_t osz = 0;
};

template <class S>
result<fd64_plan> plan_fd64(const S& s, const encode_options& options) {
  constexpr std::uint64_t fixed = S::disk_fixed_size;
  const std::array<std::uint64_t, 1> tail{s.trailing.size()};
  fd64_plan p;
  // The form is checked first, as variable_size() checks its options: an
  // unknown one is refused whatever the struct holds.
  if (options.can_fd_form != fd64_form::full && options.can_fd_form != fd64_form::compact) {
    return fail(errc::invalid_argument, "unknown CAN FD 64 form " +
                                            std::to_string(static_cast<int>(options.can_fd_form)));
  }
  if (has(s.anomalies, object_flags::fixed_part_short)) {
    if (s.data || s.data_gap || s.ext_frame_data) {
      return fail(errc::invalid_object, "a CAN FD 64 struct flagged fixed_part_short holds data, a data gap or an "
                                        "extension block (clear the flag to write them)");
    }
    const std::uint64_t end = extent_of(s).end;
    if (short_reaches_fixed_part(end, s.trailing.size(), S::disk_fixed_size)) {
      return fail(errc::invalid_object, short_reaches_fixed_part_message);
    }
    auto size = encoded_object_size(end, tail);
    if (!size) {
      return error_result<fd64_plan>(std::move(size).error());
    }
    p.short_form = true;
    p.tail_at = end;
    p.osz = size.value();
    return p;
  }
  p.data_size = s.data ? s.data->size() : 0;
  if (p.data_size > max_data) {
    return fail(errc::invalid_object, "CAN FD 64 data of " + std::to_string(p.data_size) +
                                          " bytes: the valid data bytes member allows at most 64");
  }
  std::uint64_t at_least = 0;
  switch (options.can_fd_form) {
    case fd64_form::full:
      at_least = fd64_structure<S>::size;
      if (s.ext_frame_data) {
        p.ext = true;
        p.ext_at = fixed + max_data;
        p.offset = static_cast<std::uint8_t>(fixed + max_data);  // <= 255 (rows check)
        p.tail_at = fixed + max_data + ext_size;
        // The gap goes back only when it fills the data array exactly, from
        // the data's end to the block (data_size <= 64, checked above).
        p.gap = s.data_gap && s.data_gap->size() == max_data - p.data_size;
      } else {
        p.offset = 0;
        p.tail_at = fixed + p.data_size;
      }
      break;
    case fd64_form::compact:
      p.ext = true;
      p.ext_at = fixed + p.data_size;
      p.offset = static_cast<std::uint8_t>(fixed + p.data_size);  // <= fixed + 64 <= 255
      p.tail_at = fixed + p.data_size + ext_size;
      break;
    default:
      return fail(errc::invalid_argument, "unknown CAN FD 64 form " +
                                              std::to_string(static_cast<int>(options.can_fd_form)));
  }
  auto size = encoded_object_size(p.tail_at, tail);
  if (!size) {
    return error_result<fd64_plan>(std::move(size).error());
  }
  p.osz = std::max(size.value(), at_least);
  return p;
}

template <class S>
result<std::uint64_t> fd64_size(const S& s, const encode_options& options) {
  static_assert(fd64_rows_ok<S>, "the layout rows of this struct do not match its members");
  auto p = plan_fd64(s, options);
  if (!p) {
    return error_result<std::uint64_t>(std::move(p).error());
  }
  return p.value().osz;
}

// The trailing bytes are moved into place first, with memmove (`out` may be
// the very buffer they point into); then everything before them is zeroed
// with the header, everything after them up to osz is zeroed, and the
// members, the data, the data gap (full form, when it fits) and the block
// are written, none of which reaches the trailing bytes. Every refusal
// comes before the first write: the data may not lie in `out`, in either
// form, nor the data gap when it is written (p.gap: the full form, the
// block present, the gap filling the rest of the 64 bytes). A gap that is
// not written (compact, another size, no block) may lie in `out`: it is
// never read, so "copy the data out, then encode in place" works.
template <class S>
result<void> encode_fd64(const S& s, std::span<std::byte> out, const encode_options& options) {
  static_assert(fd64_rows_ok<S>, "the layout rows of this struct do not match its members");
  auto planned = plan_fd64(s, options);
  if (!planned) {
    return error_result<void>(std::move(planned).error());
  }
  const fd64_plan& p = planned.value();
  auto room = check_output(out, p.osz);
  if (!room) {
    return room;
  }
  const std::span<std::byte> o = out.first(static_cast<std::size_t>(p.osz));
  if (s.data && overlaps(*s.data, o)) {
    return fail(errc::invalid_argument, "the CAN FD 64 data lies in the output buffer (only the trailing bytes may)");
  }
  if (p.gap && overlaps(*s.data_gap, o)) {  // p.gap implies s.data_gap (plan_fd64)
    return fail(errc::invalid_argument,
                "the CAN FD 64 data gap lies in the output buffer and the full form writes it back (only the "
                "trailing bytes may lie there)");
  }
  const auto tail_at = static_cast<std::size_t>(p.tail_at);  // >= 32, and tail_at + trailing <= osz
  const std::size_t tail = s.trailing.size();
  if (tail != 0) {
    std::memmove(o.data() + tail_at, s.trailing.data(), tail);
  }
  write_header(o.first(tail_at), typed_row_of(S::type), static_cast<std::uint32_t>(S::type),
               static_cast<std::uint32_t>(p.osz), s.header);
  std::fill(o.begin() + static_cast<std::ptrdiff_t>(tail_at + tail), o.end(), std::byte{0});
  S w = s;  // members only; its spans are not written through
  if (!p.short_form) {
    w.valid_data_bytes = static_cast<std::uint8_t>(p.data_size);  // <= 64
    w.ext_data_offset = p.offset;
  }
  each_member<S>(w, [o](const auto& m, const member_row& r) {
    if (m.has_value()) {
      write_value(o, r.disk_offset, *m);
    }
  });
  if (!p.short_form) {
    if (s.data) {
      put_bytes(o, S::disk_fixed_size, *s.data);
    }
    if (p.gap) {
      put_bytes(o, S::disk_fixed_size + p.data_size, *s.data_gap);
    }
    if (p.ext) {
      write_value(o, p.ext_at, s.ext_frame_data.value_or(can_fd_ext_frame_data{}));
    }
  }
  return {};
}

}  // namespace

}  // namespace detail

#define BLFX_FD64_CODEC(S)                                                                                         \
  result<S> S::decode(object_view view) { return detail::decode_fd64<S>(view); }                                  \
  result<std::uint64_t> S::encoded_size(const encode_options& options) const {                                    \
    return detail::fd64_size(*this, options);                                                                     \
  }                                                                                                               \
  result<void> S::encode_to(std::span<std::byte> out, const encode_options& options) const {                      \
    return detail::encode_fd64(*this, out, options);                                                              \
  }

BLFX_FD64_CODEC(can_fd_message64)      // type 101 (CAN_and_General §3.4)
BLFX_FD64_CODEC(can_fd_error_frame64)  // type 104 (§3.7)

#undef BLFX_FD64_CODEC

}  // namespace blfx
