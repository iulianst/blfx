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
#include <string_view>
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
  S s;
  auto begun = begin_decode(view, struct_row<S>, s.header);
  if (!begun) {
    return error_result<S>(std::move(begun).error());
  }
  const typed_object& t = begun.value();
  read_members<S>(s, t);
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
  std::uint64_t data_size = 0;  // the data's size; its bytes are at data_at
  bool ext = false;          // the block is written (at ext_at)
  std::uint64_t ext_at = 0;
  bool gap = false;          // data_gap is written, right after the data (full form only)
  std::uint8_t offset = 0;   // the extension data offset written
  std::uint64_t tail_at = 0; // where the trailing bytes go; emit_fd64() writes every byte before it
  std::uint64_t osz = 0;
  // The struct's spans as planned: the encode reads these, never the
  // struct's spans again, so a span changed after planning (a provider's
  // code runs in between) cannot move a write past osz. The members' values,
  // and which optional members are present, are read from the struct at the
  // encode; blfx/options.hpp forbids changing the struct during
  // encode_with(). The data is kept as a pointer apart from its size, read
  // as two values: a caller sets it just before the write, and the encode
  // does not reload those stores as one 16-byte copy.
  const std::byte* data_at = nullptr;
  std::span<const std::byte> data_gap;  // when gap
  std::span<const std::byte> trailing;

  [[nodiscard]] std::span<const std::byte> data() const noexcept {
    return {data_at, static_cast<std::size_t>(data_size)};
  }
};

template <class S>
[[nodiscard]] bool plan_fd64(const S& s, const encode_options& options, fd64_plan& p, result<void>& refusal) {
  constexpr std::uint64_t fixed = S::disk_fixed_size;
  p.trailing = s.trailing;
  const std::uint64_t tail = p.trailing.size();
  // The form is checked first, as variable_size() checks its options: an
  // unknown one is refused whatever the struct holds.
  if (options.can_fd_form != fd64_form::full && options.can_fd_form != fd64_form::compact) {
    return refuse(refusal, encode_error(errc::invalid_argument, "unknown CAN FD 64 form ",
                                        static_cast<int>(options.can_fd_form), ""));
  }
  if (has(s.anomalies, object_flags::fixed_part_short)) {
    if (s.data || s.data_gap || s.ext_frame_data) {
      return refuse(refusal, encode_error(errc::invalid_object,
                                          "a CAN FD 64 struct flagged fixed_part_short holds data, a data gap or an "
                                          "extension block (clear the flag to write them)"));
    }
    const std::uint64_t end = extent_of(s).end;
    if (short_reaches_fixed_part(end, p.trailing.size(), S::disk_fixed_size)) {
      return refuse(refusal, encode_error(errc::invalid_object, short_reaches_fixed_part_message));
    }
    const std::optional<std::uint64_t> size = sum_object_size(end, tail);
    if (!size) {
      return refuse(refusal, object_size_error());
    }
    p.short_form = true;
    p.tail_at = end;
    p.osz = *size;
    return true;
  }
  if (s.data) {
    p.data_at = s.data->data();
    p.data_size = s.data->size();
  }
  if (p.data_size > max_data) {
    return refuse(refusal, encode_error(errc::invalid_object, "CAN FD 64 data of ", p.data_size,
                                        " bytes: the valid data bytes member allows at most 64"));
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
        if (p.gap) {
          p.data_gap = *s.data_gap;
        }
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
      return refuse(refusal, encode_error(errc::invalid_argument, "unknown CAN FD 64 form ",
                                          static_cast<int>(options.can_fd_form), ""));
  }
  const std::optional<std::uint64_t> size = sum_object_size(p.tail_at, tail);
  if (!size) {
    return refuse(refusal, object_size_error());
  }
  p.osz = std::max(*size, at_least);
  return true;
}

template <class S>
result<std::uint64_t> fd64_size(const S& s, const encode_options& options) {
  static_assert(fd64_rows_ok<S>, "the layout rows of this struct do not match its members");
  fd64_plan p;
  result<void> refusal;
  if (!plan_fd64(s, options, p, refusal)) {
    return error_result<std::uint64_t>(std::move(refusal).error());
  }
  return p.osz;
}

// The disk offset of the member row named `name` (S's own rows; a name that
// is not there does not compile).
template <class S>
consteval std::uint32_t member_offset(std::string_view name) {
  for (const member_row& r : binding<S>::rows) {
    if (r.name == name) {
      return r.disk_offset;
    }
  }
  throw "no member row of that name";
}

// The trailing bytes are moved into place first, with memmove (`out` may be
// the very buffer they point into); then the fixed part is zeroed with the
// header and its members are written, then the data, the data gap (full
// form, when it fits) or zeros up to the block, and the block, none of which
// reaches the trailing bytes; then everything after those up to osz is
// zeroed. So every byte of the object is written, whatever `out` held: the
// writer hands over room it has not zeroed (encode_into_output()). Every refusal
// comes before the first write: the data may not lie in `out`, in either
// form, nor the data gap when it is written (p.gap: the full form, the
// block present, the gap filling the rest of the 64 bytes). A gap that is
// not written (compact, another size, no block) may lie in `out`: it is
// never read, so "copy the data out, then encode in place" works.
template <class S>
[[nodiscard]] bool emit_fd64(const S& s, const fd64_plan& p, std::span<std::byte> out, result<void>& refusal) {
  if (std::uint64_t{out.size()} < p.osz) {
    return refuse(refusal, output_room_error(out.size(), p.osz));
  }
  const std::span<std::byte> o = out.first(static_cast<std::size_t>(p.osz));
  if (overlaps(p.data(), o)) {
    return refuse(refusal, encode_error(errc::invalid_argument,
                                        "the CAN FD 64 data lies in the output buffer (only the trailing bytes may)"));
  }
  if (overlaps(p.data_gap, o)) {  // empty unless p.gap
    return refuse(refusal, encode_error(errc::invalid_argument,
                                        "the CAN FD 64 data gap lies in the output buffer and the full form writes "
                                        "it back (only the trailing bytes may lie there)"));
  }
  const auto tail_at = static_cast<std::size_t>(p.tail_at);  // >= 32, and tail_at + trailing <= osz
  const std::size_t tail = p.trailing.size();
  if (tail != 0) {
    std::memmove(o.data() + tail_at, p.trailing.data(), tail);
  }
  const auto osz = static_cast<std::uint32_t>(p.osz);
  if (p.short_form) {
    write_header(o.first(tail_at), struct_row<S>, static_cast<std::uint32_t>(S::type), osz, s.header);
    each_member<S>(s, [o](const auto& m, auto r) {
      if (m.has_value()) {
        write_value(o, r.disk_offset, *m);
      }
    });
    return true;  // osz is tail_at + tail (plan_fd64())
  }
  // The fixed part, a span of constant size inside `o` (osz >= fixed), so
  // that each store's check is decided at compile time.
  constexpr std::size_t fixed = S::disk_fixed_size;
  const std::span<std::byte> head{o.data(), fixed};
  std::fill(head.begin(), head.end(), std::byte{0});
  store_header(head, struct_row<S>, static_cast<std::uint32_t>(S::type), osz, s.header);
  each_member<S>(s, [head](const auto& m, auto r) {
    if (m.has_value()) {
      write_value(head, r.disk_offset, *m);
    }
  });
  // Both written from the plan, over whatever the struct holds.
  write_value(head, member_offset<S>("mValidDataBytes"), static_cast<std::uint8_t>(p.data_size));  // <= 64
  write_value(head, member_offset<S>("mExtDataOffset"), p.offset);
  std::size_t at = fixed;  // where the next byte goes
  if (p.data_size == max_data && o.size() - at >= max_data) {
    // A full frame, as most are: a copy of constant size, made in place.
    std::memcpy(o.data() + at, p.data_at, static_cast<std::size_t>(max_data));
    at += static_cast<std::size_t>(max_data);
  } else if (p.data_size != 0) {
    put_bytes(o, at, p.data());
    at += static_cast<std::size_t>(p.data_size);
  }
  if (p.gap) {
    put_bytes(o, at, p.data_gap);
    at += p.data_gap.size();
  }
  if (p.ext) {
    const auto ext_at = static_cast<std::size_t>(p.ext_at);  // >= at (plan_fd64())
    std::fill(o.begin() + static_cast<std::ptrdiff_t>(at), o.begin() + static_cast<std::ptrdiff_t>(ext_at),
              std::byte{0});
    write_value(o, ext_at, s.ext_frame_data.value_or(can_fd_ext_frame_data{}));
    at = ext_at + static_cast<std::size_t>(ext_size);
  }
  if (at != tail_at) {
    internal_error("a CAN FD 64 object's parts do not end where its trailing bytes start");
  }
  const std::span<std::byte> rest = o.subspan(tail_at + tail);
  if (rest.size() == sizeof(std::uint64_t)) {
    // What the full form has left after a full frame: zeroed in place.
    std::memset(rest.data(), 0, sizeof(std::uint64_t));
  } else {
    std::fill(rest.begin(), rest.end(), std::byte{0});
  }
  return true;
}

template <class S>
result<void> encode_fd64(const S& s, std::span<std::byte> out, const encode_options& options) {
  static_assert(fd64_rows_ok<S>, "the layout rows of this struct do not match its members");
  fd64_plan p;
  result<void> refusal;
  if (plan_fd64(s, options, p, refusal)) {
    (void)emit_fd64(s, p, out, refusal);
  }
  return refusal;
}

// encode_with(): the plan, one request for exactly its size, the encode.
template <class S>
result<void> encode_fd64_with(const S& s, const encode_options& options, const output_provider& output) {
  static_assert(fd64_rows_ok<S>, "the layout rows of this struct do not match its members");
  fd64_plan p;
  result<void> refusal;
  if (plan_fd64(s, options, p, refusal)) {
    encode_into_output(output, p.osz, refusal,
                       [&](std::span<std::byte> out, result<void>& why) { return emit_fd64(s, p, out, why); });
  }
  return refusal;
}

template <class S>
BLFX_CODEC_FLATTEN BLFX_CODEC_RARE result<void> encode_fd64_any_with(const S& s, const encode_options& options,
                                                                     const output_provider& output) {
  return encode_fd64_with(s, options, output);
}

// The bytes of a whole structure in the full form, of a message with `n` <= 64
// data bytes at `data` (outside `out`) and with an extension block or none
// (Block; the block's values are zeros when the struct holds none, as the
// compact form writes them).
template <class S, bool Block>
void store_fd64_whole(const S& s, std::span<std::byte> out, const std::byte* data, std::size_t n) noexcept {
  constexpr std::uint32_t size = fd64_structure<S>::size;
  constexpr std::size_t fixed = S::disk_fixed_size;
  constexpr auto data_room = static_cast<std::size_t>(max_data);
  constexpr std::size_t block_at = fixed + data_room;
  store_fixed_part<S, false, size, fixed>(s, out, std::make_index_sequence<std::tuple_size_v<member_tuple<S>>>{});
  // Both from what is written here, over whatever the struct holds.
  write_value(out, member_offset<S>("mValidDataBytes"), static_cast<std::uint8_t>(n));  // <= 64
  write_value(out, member_offset<S>("mExtDataOffset"),
              static_cast<std::uint8_t>(Block ? block_at : 0));  // <= 255 (rows check)
  if (n == data_room) {  // a full frame, as most are: a copy of constant size
    std::memcpy(out.data() + fixed, data, data_room);
  } else {
    std::memset(out.data() + fixed, 0, data_room);
    if (n != 0) {
      std::memcpy(out.data() + fixed, data, n);
    }
  }
  constexpr std::size_t end = Block ? block_at + static_cast<std::size_t>(ext_size) : block_at;
  static_assert(end <= size);
  if constexpr (Block) {
    write_value(out, block_at, s.ext_frame_data.value_or(can_fd_ext_frame_data{}));
  }
  if constexpr (end != size) {
    std::memset(out.data() + end, 0, size - end);
  }
}

// encode_fd64_with() for the type logs are full of. The full form of a
// message with data and no trailing bytes is the whole structure
// (plan_fd64()), whatever its data count and with or without an extension
// block, and so is the compact form of a full frame, whose block follows the
// 64 data bytes too. emit_fd64() refuses these only for data, or a data gap
// it writes, lying in the room. Such data is left to it here, like
// everything else: a gap that may be written, and the other compact objects,
// whose size is not a constant.
template <class S>
result<void> encode_fd64_hot_with(const S& s, const encode_options& options, const output_provider& output) {
  static_assert(fd64_rows_ok<S>, "the layout rows of this struct do not match its members");
  constexpr std::uint32_t size = fd64_structure<S>::size;
  constexpr auto data_room = static_cast<std::size_t>(max_data);
  constexpr bool compact_is_whole = S::disk_fixed_size + data_room + static_cast<std::size_t>(ext_size) == size;
  if (s.data.has_value() && s.trailing.empty() && !has(s.anomalies, object_flags::fixed_part_short)) {
    // Each read once, as two values (fd64_plan::data_at).
    const std::byte* const data = s.data->data();
    const std::size_t n = s.data->size();
    const bool full = options.can_fd_form == fd64_form::full;
    const bool no_block = full && !s.ext_frame_data.has_value();
    const bool whole =
        no_block || (n == data_room ? full || (compact_is_whole && options.can_fd_form == fd64_form::compact)
                                    : full && !s.data_gap.has_value());
    writer_output* const writer = writer_room_for(output, size);
    if (n <= data_room && whole && writer != nullptr && !overlaps({data, n}, {writer->at, size})) {
      const std::span<std::byte> out = take_writer_room<size>(*writer);
      if (no_block) {
        store_fd64_whole<S, false>(s, out, data, n);
      } else {
        store_fd64_whole<S, true>(s, out, data, n);
      }
      result<void> made;  // not `return {}`, which zeroes the whole result first
      return made;
    }
  }
  return encode_fd64_any_with(s, options, output);
}

}  // namespace

}  // namespace detail

#define BLFX_FD64_CODEC_AS(S, HOW, WITH)                                                                               \
  HOW result<S> S::decode(object_view view) { return detail::decode_fd64<S>(view); }                                   \
  result<std::uint64_t> S::encoded_size(const encode_options& options) const {                                         \
    return detail::fd64_size(*this, options);                                                                          \
  }                                                                                                                    \
  result<void> S::encode_to(std::span<std::byte> out, const encode_options& options) const {                           \
    return detail::encode_fd64(*this, out, options);                                                                   \
  }                                                                                                                    \
  HOW result<void> S::encode_with(const encode_options& options, const output_provider& output) const {                \
    return detail::WITH(*this, options, output);                                                                       \
  }
#define BLFX_FD64_CODEC(S) BLFX_FD64_CODEC_AS(S, , encode_fd64_with)
#define BLFX_FD64_CODEC_HOT(S) BLFX_FD64_CODEC_AS(S, BLFX_CODEC_FLATTEN, encode_fd64_hot_with)

BLFX_FD64_CODEC_HOT(can_fd_message64)  // type 101 (CAN_and_General §3.4)
BLFX_FD64_CODEC(can_fd_error_frame64)  // type 104 (§3.7)

#undef BLFX_FD64_CODEC_HOT
#undef BLFX_FD64_CODEC
#undef BLFX_FD64_CODEC_AS

}  // namespace blfx
