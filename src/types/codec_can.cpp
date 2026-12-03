// The fixed-size CAN objects of the CAN_and_General document (§3.2.1, §3.3,
// §3.5, §3.6, §3.8 to §3.13, §3.20): decode and encode by the layout rows of
// layouts/can_general.inc (docs/format-notes.md §11, §12.1).
//
// Every member is read at its row's disk offset, only when the object holds
// all its bytes (codec_common's member rule). The trailing bytes run from the
// end of the last present member (the header's end when none is present) to
// osz, so tail padding and an object's partial last member are kept. An
// alignment gap between two present members is not kept: it is written as
// zero. Encoding writes the decoded extent (last present member plus
// trailing), widened to the whole structure only when every member is
// present and the object was not decoded short (fixed_part_short).
#include "codec_common.hpp"
#include "layouts/can_general.inc"
#include "type_table.hpp"

#include <blfx/endian.hpp>
#include <blfx/objects/can.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <tuple>
#include <type_traits>
#include <utility>

namespace blfx {

namespace detail {

namespace {

namespace L = layouts;

[[noreturn]] void row_invariant_failed(const char* what) noexcept {
  std::fputs("blfx: internal error: ", stderr);
  std::fputs(what, stderr);
  std::fputc('\n', stderr);
  std::fflush(stderr);
  std::abort();
}

// The type table's row of a type blfx has a codec for (the table is a run-time
// span, so this one check stays a run-time abort).
const type_row& row_of(object_type type) noexcept {
  const type_row* row = find_type(static_cast<std::uint32_t>(type));
  if (row == nullptr) {
    row_invariant_failed("a typed struct's type has no row in the type table");
  }
  return *row;
}

// ---------------------------------------------------------------------------
// Member value types and their disk widths.

template <class T>
struct is_byte_array : std::false_type {};
template <std::size_t N>
struct is_byte_array<std::array<std::byte, N>> : std::true_type {};

using u32x4 = std::array<std::uint32_t, 4>;

template <class T>
consteval std::uint32_t disk_width() {
  if constexpr (le_value<T>) {
    return sizeof(T);
  } else if constexpr (is_byte_array<T>::value) {
    return static_cast<std::uint32_t>(std::tuple_size_v<T>);
  } else if constexpr (std::is_same_v<T, u32x4>) {
    return 16;
  } else {
    static_assert(std::is_same_v<T, can_fd_ext_frame_data>, "a member type without a disk codec");
    return 8;
  }
}

// The extended bit timing block's own rows: two u32, at 0 and 4.
static_assert(std::size(L::can_fd_ext_frame_data) == 2 && L::can_fd_ext_frame_data[0].disk_offset == 0 &&
                  L::can_fd_ext_frame_data[0].size == 4 && L::can_fd_ext_frame_data[1].disk_offset == 4 &&
                  L::can_fd_ext_frame_data[1].size == 4,
              "the CAN FD extended bit timing rows are two u32 at 0 and 4");

// The member of value type T at `offset`, present only when all its bytes
// lie inside the object.
template <class T>
std::optional<T> read_member(const typed_object& t, std::uint32_t offset) noexcept {
  constexpr std::uint32_t width = disk_width<T>();
  if constexpr (le_value<T>) {
    return member<T>(t, offset);
  } else {
    const auto b = member_bytes(t, offset, width);
    if (!b) {
      return std::nullopt;
    }
    if constexpr (is_byte_array<T>::value) {
      T a{};
      std::copy(b->begin(), b->end(), a.begin());
      return a;
    } else if constexpr (std::is_same_v<T, u32x4>) {
      T a{};
      for (std::size_t i = 0; i < a.size(); ++i) {
        a[i] = load_le<std::uint32_t>(*b, 4 * i).value_or(0);
      }
      return a;
    } else {
      return can_fd_ext_frame_data{load_le<std::uint32_t>(*b, L::can_fd_ext_frame_data[0].disk_offset).value_or(0),
                                   load_le<std::uint32_t>(*b, L::can_fd_ext_frame_data[1].disk_offset).value_or(0)};
    }
  }
}

// Writes `v` at `offset` (inside `o`: check_output first; a store that did
// not fit would write nothing).
template <class T>
void write_member(std::span<std::byte> o, std::uint32_t offset, const T& v) noexcept {
  if constexpr (le_value<T>) {
    (void)store_le<T>(o, offset, v);
  } else if constexpr (is_byte_array<T>::value) {
    put_bytes(o, offset, std::span<const std::byte>(v));
  } else if constexpr (std::is_same_v<T, u32x4>) {
    for (std::size_t i = 0; i < v.size(); ++i) {
      (void)store_le<std::uint32_t>(o, std::uint64_t{offset} + 4 * i, v[i]);
    }
  } else {
    (void)store_le<std::uint32_t>(o, std::uint64_t{offset} + L::can_fd_ext_frame_data[0].disk_offset, v.btr_ext_arb);
    (void)store_le<std::uint32_t>(o, std::uint64_t{offset} + L::can_fd_ext_frame_data[1].disk_offset, v.btr_ext_data);
  }
}

// ---------------------------------------------------------------------------
// Each struct's rows and its members, in row order (row 0 is the header).

template <class S>
struct binding;

#define BLFX_CAN_BINDING(S, ROWS, ...)            \
  template <>                                     \
  struct binding<S> {                             \
    static constexpr const auto& rows = L::ROWS;  \
    template <class X>                            \
    static auto members(X& s) noexcept {          \
      return std::tie(__VA_ARGS__);               \
    }                                             \
  }

BLFX_CAN_BINDING(can_message, can_message, s.channel, s.flags, s.dlc, s.id, s.data);
BLFX_CAN_BINDING(can_error_frame, can_error_frame, s.channel, s.length);
BLFX_CAN_BINDING(can_overload_frame, can_overload_frame, s.channel, s.dummy);
BLFX_CAN_BINDING(can_driver_statistic, can_driver_statistic, s.channel, s.bus_load, s.standard_data_frames,
                 s.extended_data_frames, s.standard_remote_frames, s.extended_remote_frames, s.error_frames,
                 s.overload_frames);
BLFX_CAN_BINDING(app_trigger, app_trigger, s.pre_trigger_time, s.post_trigger_time, s.channel, s.flags,
                 s.app_secific2);
BLFX_CAN_BINDING(can_driver_error, can_driver_error, s.channel, s.tx_errors, s.rx_errors, s.error_code);
BLFX_CAN_BINDING(can_driver_hw_sync, can_driver_hw_sync, s.channel, s.flags, s.dummy);
BLFX_CAN_BINDING(can_error_frame_ext, can_error_frame_ext, s.channel, s.length, s.flags, s.ecc, s.position, s.dlc,
                 s.reserved1, s.frame_length_in_ns, s.id, s.flags_ext, s.reserved2, s.data);
BLFX_CAN_BINDING(can_driver_error_ext, can_driver_error_ext, s.channel, s.tx_errors, s.rx_errors, s.error_code,
                 s.flags, s.state, s.reserved1, s.reserved2, s.reserved3);
BLFX_CAN_BINDING(can_message2, can_message2, s.channel, s.flags, s.dlc, s.id, s.data, s.frame_length, s.bit_count,
                 s.reserved1, s.reserved2);
BLFX_CAN_BINDING(can_settings_changed, can_settings_changed, s.channel, s.change_type, s.bit_timings);

#undef BLFX_CAN_BINDING

template <class S>
using member_tuple = decltype(binding<S>::members(std::declval<S&>()));

template <class S, std::size_t I>
using member_value = typename std::remove_cvref_t<std::tuple_element_t<I, member_tuple<S>>>::value_type;

// The compile-time checks of a fixed-size struct's rows (blfx's own tables,
// never file data): row 0 is the 32-byte header at 0; one row per struct
// member, each as wide as the member's value type; the rows ascend without
// overlapping and end inside the structure; and, these structures holding
// no pointers, the 64-bit and 32-bit offsets equal the disk offset.
template <class S, std::size_t... I>
consteval bool rows_check(std::index_sequence<I...>) {
  constexpr const auto& rows = binding<S>::rows;
  // One expression, no constant `if` (MSVC's C4127).
  bool ok = std::size(rows) == sizeof...(I) + 1 && rows[0].disk_offset == 0 && rows[0].size == 32 &&
            ((rows[I + 1].size == disk_width<member_value<S, I>>()) && ...);
  for (std::size_t i = 0; i < std::size(rows); ++i) {
    ok = ok && rows[i].size != 0 && rows[i].mem64_offset == rows[i].disk_offset &&
         rows[i].mem32_offset == rows[i].disk_offset &&
         (i == 0 || rows[i].disk_offset >= std::uint64_t{rows[i - 1].disk_offset} + rows[i - 1].size);
  }
  const member_row& last = rows[std::size(rows) - 1];
  return ok && std::uint64_t{last.disk_offset} + last.size <= S::disk_fixed_size;
}

template <class S>
inline constexpr bool rows_ok = rows_check<S>(std::make_index_sequence<std::tuple_size_v<member_tuple<S>>>{});

// Each binding is checked here by name, and again inside decode_fixed,
// fixed_size and encode_fixed, so a binding used by a codec is checked even
// when it is missing from this list.

#define BLFX_CAN_ROWS_OK(S) static_assert(rows_ok<S>, "the layout rows of " #S " do not match its members")
BLFX_CAN_ROWS_OK(can_message);
BLFX_CAN_ROWS_OK(can_error_frame);
BLFX_CAN_ROWS_OK(can_overload_frame);
BLFX_CAN_ROWS_OK(can_driver_statistic);
BLFX_CAN_ROWS_OK(app_trigger);
BLFX_CAN_ROWS_OK(can_driver_error);
BLFX_CAN_ROWS_OK(can_driver_hw_sync);
BLFX_CAN_ROWS_OK(can_error_frame_ext);
BLFX_CAN_ROWS_OK(can_driver_error_ext);
BLFX_CAN_ROWS_OK(can_message2);
BLFX_CAN_ROWS_OK(can_settings_changed);
#undef BLFX_CAN_ROWS_OK

// Calls f(member, row) for every member, in row order.
template <class S, class X, class F, std::size_t... I>
void each_member_impl(X& s, F&& f, std::index_sequence<I...>) {
  auto m = binding<S>::members(s);
  (f(std::get<I>(m), binding<S>::rows[I + 1]), ...);
}

template <class S, class X, class F>
void each_member(X& s, F&& f) {
  each_member_impl<S>(s, std::forward<F>(f), std::make_index_sequence<std::tuple_size_v<member_tuple<S>>>{});
}

// Where the present members end (the header's end when none is present),
// and whether every member is present.
struct member_extent {
  std::uint64_t end = 0;
  bool all_present = true;
};

template <class S>
member_extent extent_of(const S& s) noexcept {
  member_extent e{binding<S>::rows[0].size, true};
  each_member<S>(s, [&e](const auto& m, const member_row& r) {
    if (m.has_value()) {
      e.end = std::max<std::uint64_t>(e.end, std::uint64_t{r.disk_offset} + r.size);
    } else {
      e.all_present = false;
    }
  });
  return e;
}

// The decode every fixed-size struct shares: the header its type carries,
// every member the object holds whole, the bytes from the last present
// member's end to osz as trailing, and fixed_part_short when the object is
// shorter than its structure.
template <class S>
result<S> decode_fixed(const object_view& view) {
  static_assert(rows_ok<S>, "the layout rows of this struct do not match its members");
  auto begun = begin_decode(view, row_of(S::type));
  if (!begun) {
    return error_result<S>(std::move(begun).error());
  }
  const typed_object& t = begun.value();
  S s;
  s.header = t.header;
  each_member<S>(s, [&t](auto& m, const member_row& r) {
    m = read_member<typename std::remove_cvref_t<decltype(m)>::value_type>(t, r.disk_offset);
  });
  s.trailing = trailing_after(t, extent_of(s).end);
  s.anomalies = t.anomalies;
  if (t.bytes.size() < S::disk_fixed_size) {
    s.anomalies = s.anomalies | object_flags::fixed_part_short;
  }
  return s;
}

// The decoded extent (last present member, then trailing), widened to the
// whole structure only when every member is present and the struct was not
// decoded from a short object.
template <class S>
result<std::uint64_t> fixed_size(const S& s) {
  static_assert(rows_ok<S>, "the layout rows of this struct do not match its members");
  const member_extent e = extent_of(s);
  const std::array<std::uint64_t, 1> sizes{s.trailing.size()};
  auto size = encoded_object_size(e.end, sizes);
  if (!size) {
    return size;
  }
  if (e.all_present && !has(s.anomalies, object_flags::fixed_part_short)) {
    return std::max<std::uint64_t>(size.value(), S::disk_fixed_size);
  }
  return size;
}

// The encode every fixed-size struct shares. The trailing bytes are moved
// into place first, with memmove: `out` may be the very buffer they point
// into (an in-place re-encode). Then the header (which zeroes everything
// before the trailing bytes, so absent members and gaps are zero), the
// present members, and zeros in any widening after the trailing bytes. A
// member is written only when present, so none ever lands on the trailing
// bytes.
template <class S>
result<void> encode_fixed(const S& s, std::span<std::byte> out) {
  static_assert(rows_ok<S>, "the layout rows of this struct do not match its members");
  auto size = fixed_size(s);
  if (!size) {
    return error_result<void>(std::move(size).error());
  }
  auto room = check_output(out, size.value());
  if (!room) {
    return room;
  }
  const auto osz = static_cast<std::uint32_t>(size.value());
  const std::span<std::byte> o = out.first(osz);
  const auto end = static_cast<std::size_t>(extent_of(s).end);  // <= osz, and >= 32
  const std::size_t tail = s.trailing.size();                    // end + tail <= osz
  if (tail != 0) {
    std::memmove(o.data() + end, s.trailing.data(), tail);
  }
  write_header(o.first(end), row_of(S::type), static_cast<std::uint32_t>(S::type), osz, s.header);
  std::fill(o.begin() + static_cast<std::ptrdiff_t>(end + tail), o.end(), std::byte{0});
  each_member<S>(s, [o](const auto& m, const member_row& r) {
    if (m.has_value()) {
      write_member(o, r.disk_offset, *m);
    }
  });
  return {};
}

}  // namespace

}  // namespace detail

#define BLFX_CAN_CODEC(S)                                                                                           \
  result<S> S::decode(object_view view) { return detail::decode_fixed<S>(view); }                                  \
  result<std::uint64_t> S::encoded_size(const encode_options&) const { return detail::fixed_size(*this); }        \
  result<void> S::encode_to(std::span<std::byte> out, const encode_options&) const {                              \
    return detail::encode_fixed(*this, out);                                                                       \
  }

BLFX_CAN_CODEC(can_message)           // type 1 (CAN_and_General §3.2.1)
BLFX_CAN_CODEC(can_error_frame)       // type 2 (§3.5)
BLFX_CAN_CODEC(can_overload_frame)    // type 3 (§3.8)
BLFX_CAN_CODEC(can_driver_statistic)  // type 4 (§3.9)
BLFX_CAN_CODEC(app_trigger)           // type 5 (§3.20; 8-byte trigger times, format-notes §12.1)
BLFX_CAN_CODEC(can_driver_error)      // type 31 (§3.10)
BLFX_CAN_CODEC(can_driver_hw_sync)    // type 44 (§3.12)
BLFX_CAN_CODEC(can_error_frame_ext)   // type 73 (§3.6)
BLFX_CAN_CODEC(can_driver_error_ext)  // type 74 (§3.11)
BLFX_CAN_CODEC(can_message2)          // type 86 (§3.3)
BLFX_CAN_CODEC(can_settings_changed)  // type 129 (§3.13)

#undef BLFX_CAN_CODEC

}  // namespace blfx
