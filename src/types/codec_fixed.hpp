// The codec every fixed-size and variable-length typed struct shares
// (internal): decode, encoded size and encode by the struct's layout rows
// (layouts/*.inc), with the trailing rule of docs/format-notes.md §11. The
// fixed-size codec comes first; the variable-length one (further down) adds
// the variable parts to the same member machinery.
//
// Every member is read at its row's disk offset, only when the object holds
// all its bytes (codec_common's member rule). The trailing bytes run from the
// end of the last present member (the header's end when none is present) to
// osz, so tail padding and an object's partial last member are kept. The
// header is the one the type table names for the type: 32 bytes, or 40 for
// the version-2 header (row 0 is as wide). An
// alignment gap between two present members, or inside a present nested
// member, is not kept: it is written as zero. Encoding writes the decoded
// extent (last present member plus trailing), widened to the whole structure
// only when every member is present and the object was not decoded short
// (fixed_part_short).
//
// A codec source binds each struct to its rows with BLFX_FIXED_BINDING (row
// 0 is the header, then one row per member, in order), binds each nested
// structure a member holds with a nested_binding specialisation (rows
// relative to the nested structure, its size), and defines the struct's
// functions with BLFX_FIXED_CODEC. The rows are checked against the members
// at compile time inside decode_fixed, fixed_size and encode_fixed.
#ifndef BLFX_SRC_TYPES_CODEC_FIXED_HPP
#define BLFX_SRC_TYPES_CODEC_FIXED_HPP

#include "../result_util.hpp"
#include "codec_common.hpp"
#include "layout.hpp"
#include "type_rows.inc"
#include "wide.hpp"

#include <blfx/endian.hpp>
#include <blfx/error.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/wide_text.hpp>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iterator>
#include <optional>
#include <string>
#include <span>
#include <tuple>
#include <type_traits>
#include <utility>

namespace blfx::detail {

// ---------------------------------------------------------------------------
// Member value types and their disk forms.

// A nested structure held by a member (specialised by the codec source that
// uses it): `rows` (offsets relative to the structure, one per member, in
// order), `size` (the structure's size, tail padding included) and
// members(s), a tuple of references to its members in row order.
template <class T>
struct nested_binding;

template <class T>
concept nested_value = requires {
  { nested_binding<T>::size } -> std::convertible_to<std::uint32_t>;
};

template <class T>
struct array_traits : std::false_type {};
template <class E, std::size_t N>
struct array_traits<std::array<E, N>> : std::true_type {
  using element = E;
  static constexpr std::size_t count = N;
};

// An array of single bytes (raw bytes or text), copied as it is.
template <class T>
concept byte_array_value =
    array_traits<T>::value && (std::is_same_v<typename array_traits<T>::element, std::byte> ||
                               std::is_same_v<typename array_traits<T>::element, char>);

// An array of little-endian values (four u32, 256 u16, ...).
template <class T>
concept le_array_value = array_traits<T>::value && !byte_array_value<T> && le_value<typename array_traits<T>::element>;

template <class T>
consteval std::uint32_t disk_width();

template <class T>
consteval bool nested_rows_check();

template <class T>
consteval std::uint32_t disk_width() {
  if constexpr (le_value<T>) {
    return sizeof(T);
  } else if constexpr (byte_array_value<T>) {
    return static_cast<std::uint32_t>(array_traits<T>::count);
  } else if constexpr (le_array_value<T>) {
    return static_cast<std::uint32_t>(array_traits<T>::count * sizeof(typename array_traits<T>::element));
  } else {
    static_assert(nested_value<T>, "a member type without a disk codec");
    static_assert(nested_rows_check<T>(), "the rows of a nested structure do not match its members");
    return nested_binding<T>::size;
  }
}

template <class T>
using nested_tuple = decltype(nested_binding<T>::members(std::declval<T&>()));

template <class T, std::size_t I>
using nested_member_value = std::remove_cvref_t<std::tuple_element_t<I, nested_tuple<T>>>;

// A nested structure's rows: one per member, each as wide as the member,
// ascending without overlap, inside the structure, and (nested structures
// holding no pointers) equal 64-bit and 32-bit offsets.
template <class T, std::size_t... I>
consteval bool nested_rows_check_impl(std::index_sequence<I...>) {
  constexpr const auto& rows = nested_binding<T>::rows;
  bool ok = std::size(rows) == sizeof...(I) && ((rows[I].size == disk_width<nested_member_value<T, I>>()) && ...);
  for (std::size_t i = 0; i < std::size(rows); ++i) {
    ok = ok && rows[i].size != 0 && rows[i].mem64_offset == rows[i].disk_offset &&
         rows[i].mem32_offset == rows[i].disk_offset &&
         (i == 0 || rows[i].disk_offset >= std::uint64_t{rows[i - 1].disk_offset} + rows[i - 1].size);
  }
  const member_row& last = rows[std::size(rows) - 1];
  return ok && std::uint64_t{last.disk_offset} + last.size <= nested_binding<T>::size;
}

template <class T>
consteval bool nested_rows_check() {
  return nested_rows_check_impl<T>(std::make_index_sequence<std::tuple_size_v<nested_tuple<T>>>{});
}

// Stores into `out` the value of type T held by `b`, which is exactly
// disk_width<T>() bytes (member_bytes() gave it). A double's bytes are
// copied into `out` with memcpy, never through a function that returns a
// double by value (load_le<T>(...).value_or is one, as is std::bit_cast in
// a Debug build): on 32-bit Windows such a return goes through the x87
// register stack, which sets a signalling NaN's quiet bit, so the bits
// found would not be the bits kept. A double inside an optional or a
// structure is returned through memory and keeps its bits
// (docs/format-notes.md section 20).
template <class T>
void read_value_into(T& out, std::span<const std::byte> b) noexcept {
  if constexpr (std::is_same_v<T, double>) {
    if (b.size() >= sizeof(T)) {
      std::memcpy(&out, b.data(), sizeof(T));
    }
  } else if constexpr (le_value<T>) {
    out = load_le<T>(b, 0).value_or(T{});
  } else if constexpr (byte_array_value<T>) {
    if (b.size() >= out.size()) {
      std::memcpy(out.data(), b.data(), out.size());
    }
  } else if constexpr (le_array_value<T>) {
    using E = typename array_traits<T>::element;
    for (std::size_t i = 0; i < out.size(); ++i) {
      const std::uint64_t at = std::uint64_t{i} * sizeof(E);
      if (at <= b.size() && b.size() - at >= sizeof(E)) {
        read_value_into(out[i], b.subspan(static_cast<std::size_t>(at), sizeof(E)));
      }
    }
  } else {
    static_assert(disk_width<T>() != 0);
    std::apply(
        [b](auto&... m) {
          std::size_t i = 0;
          ((read_value_into(m, b.subspan(nested_binding<T>::rows[i].disk_offset, nested_binding<T>::rows[i].size)),
            ++i),
           ...);
        },
        nested_binding<T>::members(out));
  }
}

// The value of type T held by `b` (as read_value_into). Not for a double:
// returned by value, its bits may change on 32-bit Windows.
template <class T>
T read_value(std::span<const std::byte> b) noexcept {
  static_assert(!std::is_same_v<T, double>, "read a double with read_value_into");
  T v{};
  read_value_into(v, b);
  return v;
}

// Writes `v` at `offset` (inside `o`, checked by the caller; a store that
// did not fit would write nothing). A nested structure's gaps are left as they
// are (the caller zeroed them).
template <class T>
void write_value(std::span<std::byte> o, std::uint64_t offset, const T& v) noexcept {
  if constexpr (le_value<T>) {
    (void)store_le<T>(o, offset, v);
  } else if constexpr (byte_array_value<T>) {
    if (le_range_fits(o.size(), offset, sizeof v)) {  // a constant size: no call
      std::memcpy(o.data() + offset, v.data(), sizeof v);
    }
  } else if constexpr (le_array_value<T>) {
    using E = typename array_traits<T>::element;
    for (std::size_t i = 0; i < v.size(); ++i) {
      (void)store_le<E>(o, offset + std::uint64_t{i} * sizeof(E), v[i]);
    }
  } else {
    static_assert(disk_width<T>() != 0);
    std::apply(
        [o, offset](const auto&... m) {
          std::size_t i = 0;
          ((write_value(o, offset + nested_binding<T>::rows[i].disk_offset, m), ++i), ...);
        },
        nested_binding<T>::members(v));
  }
}

// ---------------------------------------------------------------------------
// Each struct's rows and its members, in row order (row 0 is the header).

template <class S>
struct binding;

#define BLFX_FIXED_BINDING(S, ROWS, ...)                                \
  template <>                                                           \
  struct binding<S> {                                                   \
    static constexpr const auto& rows = ::blfx::detail::layouts::ROWS; \
    template <class X>                                                  \
    static auto members(X& s) noexcept {                                \
      return std::tie(__VA_ARGS__);                                     \
    }                                                                   \
  }

template <class S>
using member_tuple = decltype(binding<S>::members(std::declval<S&>()));

template <class S, std::size_t I>
using member_value = typename std::remove_cvref_t<std::tuple_element_t<I, member_tuple<S>>>::value_type;

// The compile-time checks of a fixed-size struct's rows (blfx's own tables,
// never file data): row 0 is the header at 0, 32 bytes (versions 1 and 3) or
// 40 (version 2; row_of_struct() checks it against the type table); one row
// per struct member, each as wide as the member's value type; the rows ascend
// without overlapping and end inside the structure; no pointer slot (so
// member I is row I + 1, as read_members() takes it); and, these structures holding no pointers, the 64-bit and 32-bit offsets
// equal the disk offset.
template <class S, std::size_t... I>
consteval bool rows_check(std::index_sequence<I...>) {
  constexpr const auto& rows = binding<S>::rows;
  // One expression, no constant `if` (MSVC's C4127).
  bool ok = std::size(rows) == sizeof...(I) + 1 && rows[0].disk_offset == 0 &&
            (rows[0].size == 32 || rows[0].size == 40) &&
            ((rows[I + 1].size == disk_width<member_value<S, I>>()) && ...);
  for (std::size_t i = 0; i < std::size(rows); ++i) {
    ok = ok && rows[i].size != 0 && rows[i].kind != member_kind::pointer &&
         rows[i].mem64_offset == rows[i].disk_offset && rows[i].mem32_offset == rows[i].disk_offset &&
         (i == 0 || rows[i].disk_offset >= std::uint64_t{rows[i - 1].disk_offset} + rows[i - 1].size);
  }
  const member_row& last = rows[std::size(rows) - 1];
  return ok && std::uint64_t{last.disk_offset} + last.size <= S::disk_fixed_size;
}

template <class S>
inline constexpr bool rows_ok = rows_check<S>(std::make_index_sequence<std::tuple_size_v<member_tuple<S>>>{});

// The type table's row of S's own type, taken at compile time: no search of
// the table on a decode or an encode. The header row (row 0) of S must be as
// wide as the header that row names: 32 bytes, or 40 for the version-2
// header of the MOST objects (docs/format-notes.md §9, §12.5). The decoder
// reads the table's header and the members after it, and the encoder writes
// the table's header into the bytes before the first member, so a row of
// another width does not compile.
template <class S>
consteval type_row row_of_struct() {
  constexpr std::size_t at = type_rows_data::index_of(static_cast<std::uint32_t>(S::type));
  static_assert(at < type_rows_data::rows.size(), "a typed struct's type has no row in the type table");
  static_assert(binding<S>::rows[0].size == type_rows_data::rows[at].header_size,
                "a typed struct's header row is not as wide as its type's header");
  return type_rows_data::rows[at];
}
template <class S>
inline constexpr type_row struct_row = row_of_struct<S>();

// The row of `type`, S's own or another number S is shared by.
template <class S>
const type_row& struct_row_of(object_type type) noexcept {
  return type == S::type ? struct_row<S> : typed_row_of(type);
}

// Where member I's row is: the I-th row after the header that is not a
// pointer slot (a fixed-size struct has none, so row I + 1).
template <class S>
consteval std::array<std::size_t, std::tuple_size_v<member_tuple<S>>> member_row_indices() {
  constexpr const auto& rows = binding<S>::rows;
  std::array<std::size_t, std::tuple_size_v<member_tuple<S>>> at{};
  std::size_t n = 0;
  for (std::size_t i = 1; i < std::size(rows) && n < at.size(); ++i) {
    if (rows[i].kind != member_kind::pointer) {
      at[n++] = i;
    }
  }
  return at;
}

// Member I's row as constants of a type: MSVC loads a member_row's values
// from the table at run time, so no size check against them is decided at
// compile time.
template <class S, std::size_t I>
struct member_place {
  static constexpr std::uint32_t disk_offset = binding<S>::rows[member_row_indices<S>()[I]].disk_offset;
  static constexpr std::uint32_t size = binding<S>::rows[member_row_indices<S>()[I]].size;
};

// Calls f(member, place) for every member, in row order: `place` is the
// member's member_place.
template <class S, class X, class F, std::size_t... I>
void each_member_impl(X& s, F&& f, std::index_sequence<I...>) {
  auto m = binding<S>::members(s);
  (f(std::get<I>(m), member_place<S, I>{}), ...);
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
  constexpr std::uint32_t header_end = binding<S>::rows[0].size;
  member_extent e{header_end, true};
  each_member<S>(s, [&e](const auto& m, auto r) {
    if (m.has_value()) {
      e.end = std::max<std::uint64_t>(e.end, std::uint64_t{r.disk_offset} + r.size);
    } else {
      e.all_present = false;
    }
  });
  return e;
}

// True when a variable-length struct flagged fixed_part_short would be
// written at or past its fixed part's size (`fixed`): its extent (`end`,
// the last present member's end) plus its trailing bytes reach it. A reader
// would then take it as a whole fixed part and read its length members as
// parts, not the short object the flag says it is, so plan_variable()
// refuses such a struct with errc::invalid_object (format-notes §11). A
// decoded short object always ends below `fixed`, so it is never refused.
// (A fixed-size type has no such check: any object from its header size
// up (32 bytes, or 40 for a version-2 header) decodes, so a short struct
// written past its structure's size reads back well-formed, as
// format-notes §11 describes.)
inline bool short_reaches_fixed_part(std::uint64_t end, std::size_t trailing, std::uint32_t fixed) noexcept {
  return end >= fixed || trailing >= fixed - end;
}

inline constexpr const char* short_reaches_fixed_part_message =
    "a struct flagged fixed_part_short reaches its fixed part's size (last present member plus trailing "
    "bytes): it would be read back as a whole fixed part with parts, not a short object";

// The member of value type T at `offset`, present only when all its bytes
// lie inside the object.
template <class T>
std::optional<T> read_member(const typed_object& t, std::uint32_t offset) noexcept {
  const auto b = member_bytes(t, offset, disk_width<T>());
  if (!b) {
    return std::nullopt;
  }
  std::optional<T> v{std::in_place};
  read_value_into(*v, *b);
  return v;
}

// Every member of S, each read on its own: present only when the object
// holds all its bytes. The path of an object shorter than S's fixed part.
template <class S>
void read_members_each(S& s, const typed_object& t) noexcept {
  each_member<S>(s, [&t](auto& m, auto r) {
    m = read_member<typename std::remove_cvref_t<decltype(m)>::value_type>(t, r.disk_offset);
  });
}

// Every member of S. An object that holds S's whole fixed part
// (S::disk_fixed_size bytes; t.bytes is the object's own osz bytes) holds
// every member whole: each member row lies inside the fixed part, which
// rows_ok, variable_rows_ok and fd64_rows_ok prove at compile time in the
// decode that calls this (rows ascending, each ending at or before
// S::disk_fixed_size). So that one size check bounds every member, and each
// is read in place, with read_value_into as the per-member path reads it
// (a double copied with memcpy). A shorter object takes the per-member path.
template <class S>
void read_members(S& s, const typed_object& t) noexcept {
  if (t.bytes.size() >= S::disk_fixed_size) {
    const std::byte* const base = t.bytes.data();
    each_member<S>(s, [base](auto& m, auto r) {
      using V = typename std::remove_cvref_t<decltype(m)>::value_type;
      m.emplace();
      read_value_into(*m, std::span<const std::byte>{base + r.disk_offset, std::size_t{disk_width<V>()}});
    });
  } else {
    read_members_each(s, t);
  }
}

// Per-type additions to the fixed-size codec, specialised by a codec source
// before its BLFX_FIXED_CODEC: flags a decode raises from the decoded values
// (a stated maximum exceeded), as variable_hooks does for the variable-length
// codec below. Called for every decoded struct, short ones included; a
// specialisation judges only the members that are present.
//
// A specialisation may also define
//   static void members_by_version(S&) noexcept;
// which decode_fixed() calls after reading the members and before taking the
// trailing bytes: it empties the members the object holds but its header's
// object version says it does not have (type 17, whose versions all have
// one size; format-notes §12.4). Their bytes then become trailing bytes, as
// those of any absent last member do, so the object still re-encodes byte
// for byte. It may only empty members, never fill one, and only the last
// members: a member it empties before one that stays present would be
// written back as zero.
template <class S>
struct fixed_hooks {
  static object_flags decode_flags(const S&) noexcept { return object_flags::none; }
};

// The decode every fixed-size struct shares: the header its type carries
// (32 bytes, or 40 for version 2; an object shorter than it has no typed
// form), every member the object holds whole (less those its type's
// fixed_hooks drops by object version), the bytes from the last present
// member's end to osz as trailing, fixed_part_short when the object is
// shorter than its structure, and the flags of the type's fixed_hooks.
template <class S>
result<S> decode_fixed(const object_view& view) {
  static_assert(rows_ok<S>, "the layout rows of this struct do not match its members");
  S s;
  auto begun = begin_decode(view, struct_row<S>, s.header);
  if (!begun) {
    return error_result<S>(std::move(begun).error());
  }
  const typed_object& t = begun.value();
  read_members<S>(s, t);
  if constexpr (requires { fixed_hooks<S>::members_by_version(s); }) {
    fixed_hooks<S>::members_by_version(s);
  }
  s.trailing = trailing_after(t, extent_of(s).end);
  s.anomalies = t.anomalies;
  if (t.bytes.size() < S::disk_fixed_size) {
    s.anomalies = s.anomalies | object_flags::fixed_part_short;
  }
  s.anomalies = s.anomalies | fixed_hooks<S>::decode_flags(s);
  return s;
}

// What a fixed-size struct is written as: its size, its members' extent
// and its trailing bytes, taken once. encoded_size(), encode_to() and
// encode_with() take them from plan_fixed(), and emit_fixed() writes with the
// very values it checked the output's size against: the planned size,
// extent and trailing span, never the struct's span again (encode_with()
// runs a provider's code in between). The members' values, and which
// optional members are present, are read from the struct at the encode;
// blfx/options.hpp forbids changing the struct during encode_with().
struct fixed_plan {
  std::uint64_t size = 0;
  member_extent extent;
  std::span<const std::byte> trailing;
};

// The decoded extent (last present member, then trailing), widened to the
// whole structure only when every member is present and the struct was not
// decoded from a short object.
template <class S>
[[nodiscard]] bool plan_fixed(const S& s, fixed_plan& p, result<void>& refusal) {
  static_assert(rows_ok<S>, "the layout rows of this struct do not match its members");
  // Worked on locals and stored field by field: a whole-struct copy right
  // after extent_of() returns would reload its two stores as one 16-byte
  // load (as in writer.cpp's take_target).
  const member_extent e = extent_of(s);
  const std::span<const std::byte> trailing = s.trailing;
  const std::optional<std::uint64_t> size = sum_object_size(e.end, trailing.size());
  if (!size) {
    return refuse(refusal, object_size_error());
  }
  std::uint64_t planned = *size;
  if (e.all_present && !has(s.anomalies, object_flags::fixed_part_short)) {
    planned = std::max<std::uint64_t>(planned, S::disk_fixed_size);
  }
  p.size = planned;
  p.extent.end = e.end;
  p.extent.all_present = e.all_present;
  p.trailing = trailing;
  return true;
}

template <class S>
result<std::uint64_t> fixed_size(const S& s) {
  static_assert(rows_ok<S>, "the layout rows of this struct do not match its members");
  fixed_plan p;
  result<void> refusal;
  if (!plan_fixed(s, p, refusal)) {
    return error_result<std::uint64_t>(std::move(refusal).error());
  }
  return p.size;
}

// The encode every fixed-size struct shares, with the plan plan_fixed()
// made. The trailing bytes are moved into place first, with memmove: `out`
// may be the very buffer they point into (an in-place re-encode). Then the
// header (which zeroes everything before the trailing bytes, so absent
// members and gaps are zero), the present members, and zeros in any
// widening after the trailing bytes. A member is written only when present,
// so none ever lands on the trailing bytes.
template <class S>
[[nodiscard]] bool emit_fixed(const S& s, const fixed_plan& p, std::span<std::byte> out, result<void>& refusal) {
  if (std::uint64_t{out.size()} < p.size) {
    return refuse(refusal, output_room_error(out.size(), p.size));
  }
  const auto osz = static_cast<std::uint32_t>(p.size);
  const std::span<std::byte> o = out.first(osz);
  const auto end = static_cast<std::size_t>(p.extent.end);  // <= osz, and >= the header's size
  const std::size_t tail = p.trailing.size();                // end + tail <= osz
  if (tail == 0 && osz == S::disk_fixed_size) {
    // The whole structure and nothing after it, as nearly every object is:
    // what the steps below write, into a span whose size is a constant.
    // `out` has room for osz bytes, which are these, so each
    // store's own check against that constant is decided at compile time.
    const std::span<std::byte> whole{out.data(), std::size_t{S::disk_fixed_size}};
    std::fill(whole.begin(), whole.end(), std::byte{0});
    store_header(whole, struct_row<S>, static_cast<std::uint32_t>(S::type), osz, s.header);
    each_member<S>(s, [whole](const auto& m, auto r) {
      if (m.has_value()) {
        write_value(whole, r.disk_offset, *m);
      }
    });
    return true;
  }
  if (tail != 0) {
    std::memmove(o.data() + end, p.trailing.data(), tail);
  }
  write_header(o.first(end), struct_row<S>, static_cast<std::uint32_t>(S::type), osz, s.header);
  std::fill(o.begin() + static_cast<std::ptrdiff_t>(end + tail), o.end(), std::byte{0});
  each_member<S>(s, [o](const auto& m, auto r) {
    if (m.has_value()) {
      write_value(o, r.disk_offset, *m);
    }
  });
  return true;
}

template <class S>
result<void> encode_fixed(const S& s, std::span<std::byte> out) {
  static_assert(rows_ok<S>, "the layout rows of this struct do not match its members");
  fixed_plan p;
  result<void> refusal;
  if (plan_fixed(s, p, refusal)) {
    (void)emit_fixed(s, p, out, refusal);
  }
  return refusal;
}

// encode_with(): the plan, one request for exactly its size, the encode.
template <class S>
result<void> encode_fixed_with(const S& s, const output_provider& output) {
  static_assert(rows_ok<S>, "the layout rows of this struct do not match its members");
  fixed_plan p;
  result<void> refusal;
  if (plan_fixed(s, p, refusal)) {
    encode_into_output(output, p.size, refusal,
                       [&](std::span<std::byte> out, result<void>& why) { return emit_fixed(s, p, out, why); });
  }
  return refusal;
}

// ---------------------------------------------------------------------------
// Variable-length structs: a fixed part, then variable parts back to back
// (docs/format-notes.md §11).
//
// The struct's rows hold the header, its members and the pointer slots of
// the C structure (kind pointer, 4 bytes: the 32-bit structure's slot); the
// disk offset of every row is the 32-bit structure's. Its part rows pair each
// part with its length member and its pointer slots. A codec source binds it
// with BLFX_VARIABLE_BINDING(S, ROWS, PART_ROWS, (members...), (parts...)),
// members as std::optional values and parts as
// std::optional<std::span<const std::byte>>, each list in row order, and
// defines its functions with BLFX_VARIABLE_CODEC.
//
// Decoding: the members by the member rule, then the parts through
// take_parts() (the lengths summed in 64 bits and checked against osz before
// a part is sliced). An object shorter than its fixed part has no parts, is
// flagged fixed_part_short, its length members are not used for anything,
// and its trailing bytes run from the last present member's end, as for a
// fixed-size struct. Otherwise the trailing bytes are those after the last
// part.
//
// Encoding: a struct flagged fixed_part_short is written as it was decoded
// (header, present members, trailing; no parts, and holding one is
// errc::invalid_object, as is one whose last present member's end plus its
// trailing bytes reaches the fixed part's size, which a reader would take
// as a whole fixed part with parts). Any other struct is written as its
// whole fixed part (gaps, pointer slots and absent members zero), each
// length member from its part's size (never from the struct's own length
// member; an absent part is empty), the parts back to back, then the
// trailing bytes. The
// trailing bytes are moved first, so they may lie in the output (an in-place
// encode); a part lying in the output is errc::invalid_argument, refused
// before anything is written.
//
// Wide-text parts (type 118; format-notes §14): parts bound as
// std::optional<wide_text> instead, with 4-byte length members counting
// code units. Decoding takes them through take_wide_parts(), which reads
// their width (2 or 4) from the object's size, exact fit required, so a
// decoded object has no trailing bytes unless it is short. Encoding writes
// each text at encode_options::wide_char_width (2 or 4, else
// errc::invalid_argument): copied unit for unit at its own width, converted
// otherwise (a unit that is no valid character is errc::invalid_object),
// each length member the units written; a struct not flagged
// fixed_part_short that holds trailing bytes is errc::invalid_object. Both
// refusals come from plan_variable(), before anything is written.

#define BLFX_VARIABLE_BINDING(S, ROWS, PART_ROWS, MEMBERS, PARTS)                   \
  template <>                                                                       \
  struct binding<S> {                                                               \
    static constexpr const auto& rows = ::blfx::detail::layouts::ROWS;              \
    static constexpr const auto& parts = ::blfx::detail::layouts::PART_ROWS;        \
    template <class X>                                                              \
    static auto members(X& s) noexcept {                                            \
      return std::tie MEMBERS;                                                      \
    }                                                                               \
    template <class X>                                                              \
    static auto variable(X& s) noexcept {                                           \
      return std::tie PARTS;                                                        \
    }                                                                               \
  }

template <class S>
using part_tuple = decltype(binding<S>::variable(std::declval<S&>()));

template <class S>
inline constexpr std::size_t part_count = std::tuple_size_v<part_tuple<S>>;

template <class S, std::size_t I>
using part_value = std::remove_cvref_t<std::tuple_element_t<I, part_tuple<S>>>;

// A part's C++ form: bytes (a span into the object), or a wide text whose
// unit width the object's size decides (docs/format-notes.md §14).
template <class P>
inline constexpr bool byte_part = std::is_same_v<P, std::optional<std::span<const std::byte>>>;
template <class P>
inline constexpr bool wide_part = std::is_same_v<P, std::optional<wide_text>>;

// A struct whose parts are all wide texts (else all are bytes: the rows
// check refuses a mix).
template <class S>
inline constexpr bool wide_parts = wide_part<part_value<S, 0>>;

// The compile-time checks of a variable-length struct's rows (blfx's own
// tables, never file data): row 0 is the header at 0, 32 bytes (versions 1
// and 3) or 40 (version 2; row_of_struct() checks it against the type
// table); every row's
// disk offset is its 32-bit offset, the rows ascend without overlapping;
// one member row per struct member, each as wide as the member's value type
// and ending inside the fixed part; a member before the first pointer slot
// has the same 64-bit offset; one 4-byte pointer row per part, in part
// order, matching the part row's pointer offsets; each part's length member
// a member row of the part row's width (2 or 4 bytes, unit 1) inside the
// fixed part; and every part an optional span, or every part an optional
// wide text with a 4-byte length member (it counts code units, of a width
// the object decides, so the row's unit stays 1). The unit is pinned to 1
// because the encoder does not support a unit above 1: it writes each
// length member as the part's byte or code-unit count, never divided by
// the row's unit (decoding alone still multiplies by it).
template <class S, std::size_t... I, std::size_t... P>
consteval bool variable_rows_check(std::index_sequence<I...>, std::index_sequence<P...>) {
  constexpr const auto& rows = binding<S>::rows;
  constexpr const auto& parts = binding<S>::parts;
  constexpr auto at = member_row_indices<S>();
  bool ok = rows[0].disk_offset == 0 && (rows[0].size == 32 || rows[0].size == 40) &&
            std::size(parts) == sizeof...(P) &&
            sizeof...(P) <= max_variable_parts &&
            ((rows[at[I]].kind != member_kind::pointer &&
              rows[at[I]].size == disk_width<member_value<S, I>>()) && ...) &&
            ((byte_part<part_value<S, P>> && ...) || (wide_part<part_value<S, P>> && ...));
  std::size_t members = 0;
  std::size_t pointers = 0;
  for (std::size_t i = 1; i < std::size(rows); ++i) {
    const member_row& r = rows[i];
    ok = ok && r.size != 0 && r.disk_offset == r.mem32_offset &&
         r.disk_offset >= std::uint64_t{rows[i - 1].disk_offset} + rows[i - 1].size;
    if (r.kind == member_kind::pointer) {
      ok = ok && r.size == 4 && pointers < std::size(parts) &&
           parts[pointers].pointer_mem32_offset == r.mem32_offset &&
           parts[pointers].pointer_mem64_offset == r.mem64_offset;
      ++pointers;
    } else {
      ok = ok && std::uint64_t{r.disk_offset} + r.size <= S::disk_fixed_size &&
           (pointers != 0 || r.mem64_offset == r.disk_offset);
      ++members;
    }
  }
  ok = ok && members == sizeof...(I) && pointers == std::size(parts);
  for (const variable_part_row& p : parts) {
    bool paired = false;
    for (std::size_t i = 1; i < std::size(rows); ++i) {
      paired = paired || (rows[i].kind != member_kind::pointer && rows[i].disk_offset == p.length_disk_offset &&
                          rows[i].size == p.length_width);
    }
    ok = ok && paired && p.unit == 1 && (p.length_width == 2 || p.length_width == 4) &&
         (!wide_parts<S> || p.length_width == 4) &&
         std::uint64_t{p.length_disk_offset} + p.length_width <= S::disk_fixed_size;
  }
  return ok;
}

template <class S>
inline constexpr bool variable_rows_ok =
    variable_rows_check<S>(std::make_index_sequence<std::tuple_size_v<member_tuple<S>>>{},
                           std::make_index_sequence<part_count<S>>{});

// Per-type additions to a variable-length codec, specialised by a codec
// source: flags a decode raises from the decoded values (a stated maximum
// exceeded, a part of the wrong form). A specialisation may also define
//   static void encode_fixed_values(const S&, std::span<std::byte> out, bool short_form) noexcept;
// which encode_variable() calls after the members are written (before the
// parts), for a member the type always writes with one value whatever the
// struct holds (the Ethernet structure length, format-notes §12.2). It may
// write only inside the bytes of a member the encode writes: in the short
// form (short_form true) only a present member's, since the trailing bytes
// follow the last present member.
template <class S>
struct variable_hooks {
  static object_flags decode_flags(const S&) noexcept { return object_flags::none; }
};

// The type number a struct decodes `number` as: `number` itself when the
// struct is shared by several numbers and accepts it, else its own type.
template <class S>
constexpr object_type decode_type(std::uint32_t number) noexcept {
  if constexpr (requires { S::accepts_type(number); }) {
    if (S::accepts_type(number)) {
      return static_cast<object_type>(number);
    }
  }
  return S::type;
}

// The type number a struct is written as: a shared struct's `kind`, which
// must be one of its numbers, else its own type.
template <class S>
[[nodiscard]] bool encode_type(const S& s, object_type& type, result<void>& refusal) {
  if constexpr (requires { s.kind; }) {
    if (!S::accepts_type(static_cast<std::uint32_t>(s.kind))) {
      return refuse(refusal,
                    fail(errc::invalid_object, "the struct's kind " +
                                               std::to_string(static_cast<std::uint32_t>(s.kind)) +
                                               " is not one of the type numbers it is written as"));
    }
    type = s.kind;
  } else {
    type = S::type;
  }
  return true;
}

// Each part as the encoder sees it: its source bytes and their unit width
// (1 for a byte part; an absent part is empty), and whether any is present.
template <class S>
struct part_sources {
  std::array<std::span<const std::byte>, part_count<S>> bytes{};
  std::array<int, part_count<S>> widths{};
  bool any_present = false;
};

template <class S>
part_sources<S> sources_of(const S& s) noexcept {
  part_sources<S> p;
  std::apply(
      [&p](const auto&... part) {
        std::size_t i = 0;
        (([&p, &i](const auto& one) {
           using P = std::remove_cvref_t<decltype(one)>;
           if constexpr (wide_part<P>) {
             p.bytes[i] = one ? one->bytes() : std::span<const std::byte>{};
             p.widths[i] = one ? one->width() : 2;
           } else {
             p.bytes[i] = one.value_or(std::span<const std::byte>{});
             p.widths[i] = 1;
           }
           p.any_present = p.any_present || one.has_value();
           ++i;
         }(part)),
         ...);
      },
      binding<S>::variable(s));
  return p;
}

// What each part writes (codec_common's part_plan): a byte part its bytes;
// a wide part its units at the width the options ask for, copied as they
// are at its own width, converted otherwise, where a unit that is not a
// valid character is errc::invalid_object (format-notes §14). The width
// written is 2 or 4 (plan_variable() checked it first).
template <class S>
[[nodiscard]] bool plan_parts(const part_sources<S>& p, const encode_options& options,
                              std::array<part_plan, part_count<S>>& plans, result<void>& refusal) {
  for (std::size_t i = 0; i < part_count<S>; ++i) {
    part_plan& plan = plans[i];
    plan.source = p.bytes[i];
    plan.source_width = p.widths[i];
    if (p.widths[i] == 1) {
      plan.width = 1;
      plan.units = p.bytes[i].size();
      continue;
    }
    plan.width = options.wide_char_width;
    if (plan.width == plan.source_width) {
      plan.units = p.bytes[i].size() / static_cast<std::size_t>(plan.width);
      continue;
    }
    const auto units = count_valid(wide_units{p.bytes[i], plan.source_width}, plan.width);
    if (!units) {
      return refuse(refusal,
                    fail(errc::invalid_object, "wide text part " + std::string(binding<S>::parts[i].name) +
                                               " holds an unpaired surrogate or a value that is no character, and "
                                               "cannot be converted from " + std::to_string(plan.source_width) +
                                               " to " + std::to_string(plan.width) + " bytes per character"));
    }
    plan.units = *units;
  }
  return true;
}

template <class S>
result<S> decode_variable(const object_view& view) {
  static_assert(variable_rows_ok<S>, "the layout rows of this struct do not match its members and parts");
  S s;
  auto begun = begin_decode(view, struct_row_of<S>(decode_type<S>(view.type())), s.header);
  if (!begun) {
    return error_result<S>(std::move(begun).error());
  }
  const typed_object& t = begun.value();
  if constexpr (requires { s.kind; }) {
    s.kind = static_cast<object_type>(view.type());  // begin_decode checked it is one of S's numbers
  }
  read_members<S>(s, t);
  const std::span<const variable_part_row> rows{binding<S>::parts};
  auto taken = wide_parts<S> ? take_wide_parts(t, S::disk_fixed_size, rows) : take_parts(t, S::disk_fixed_size, rows);
  if (!taken) {
    return error_result<S>(std::move(taken).error());
  }
  const variable_parts& p = taken.value();
  if (has(p.anomalies, object_flags::fixed_part_short)) {
    s.trailing = trailing_after(t, extent_of(s).end);
  } else {
    std::apply(
        [&p](auto&... part) {
          std::size_t i = 0;
          (([&p, &i](auto& one) {
             using P = std::remove_cvref_t<decltype(one)>;
             if constexpr (wide_part<P>) {
               // take_wide_parts() sliced the part at whole units of its width.
               auto text = wide_text::from_bytes(*p.parts[i], p.unit_width);
               if (!text) {
                 internal_error("a wide part is not a whole number of its units");
               }
               one = text.value();
             } else {
               one = p.parts[i];
             }
             ++i;
           }(part)),
           ...);
        },
        binding<S>::variable(s));
    s.trailing = p.trailing;
  }
  s.anomalies = t.anomalies | p.anomalies | variable_hooks<S>::decode_flags(s);
  return s;
}

// What a variable-length struct is written as, computed once: its size, its
// type number, its form (short_form: flagged fixed_part_short, so written to
// its decoded extent without parts), where that extent or the fixed part
// ends (`start`), its parts' sources and what each part writes.
// encoded_size(), encode_to() and encode_with() take them from
// plan_variable(), and the encode writes with the very values it checked the
// output's size against: the planned lengths, offsets and spans. The
// members' values, and which optional members are present, are read from the
// struct at the encode; blfx/options.hpp forbids changing the struct during
// encode_with(). plan_variable() fills the caller's plan and returns only
// success or an error, so its refusals share one result type in every
// struct's code.
template <class S>
struct variable_plan {
  std::uint64_t size = 0;
  object_type type{};
  bool short_form = false;
  std::uint64_t start = 0;
  part_sources<S> sources;
  std::array<part_plan, part_count<S>> parts{};
  std::span<const std::byte> trailing;
};

template <class S>
[[nodiscard]] bool plan_variable(const S& s, const encode_options& options, variable_plan<S>& v,
                                 result<void>& refusal) {
  static_assert(variable_rows_ok<S>, "the layout rows of this struct do not match its members and parts");
  if (!encode_type(s, v.type, refusal)) {
    return false;
  }
  v.sources = sources_of(s);
  v.trailing = s.trailing;
  const part_sources<S>& p = v.sources;
  if constexpr (wide_parts<S>) {
    // Checked first, so that a short struct is refused the same way.
    if (options.wide_char_width != 2 && options.wide_char_width != 4) {
      return refuse(refusal,
                    fail(errc::invalid_argument, "wide character width " + std::to_string(options.wide_char_width) +
                                                 " is not 2 or 4"));
    }
  }
  if (has(s.anomalies, object_flags::fixed_part_short)) {
    if (p.any_present) {
      return refuse(refusal,
                    fail(errc::invalid_object, "a struct flagged fixed_part_short holds a variable part (clear the "
                                               "flag to write its fixed part and parts)"));
    }
    const std::uint64_t end = extent_of(s).end;
    if (short_reaches_fixed_part(end, v.trailing.size(), S::disk_fixed_size)) {
      return refuse(refusal, fail(errc::invalid_object, short_reaches_fixed_part_message));
    }
    const std::optional<std::uint64_t> size = sum_object_size(end, v.trailing.size());
    if (!size) {
      return refuse(refusal, object_size_error());
    }
    v.size = *size;
    v.short_form = true;
    v.start = end;
    return true;
  }
  if constexpr (wide_parts<S>) {
    // A reader derives the width from the object's size, which must end
    // exactly at the last part (format-notes §14).
    if (!v.trailing.empty()) {
      return refuse(refusal,
                    fail(errc::invalid_object, "an object of wide-text parts cannot hold trailing bytes after them: "
                                               "its width is read from its size"));
    }
  }
  if (!plan_parts<S>(p, options, v.parts, refusal)) {
    return false;
  }
  if (const std::span<const variable_part_row> rows{binding<S>::parts}; !length_widths_fit(rows, v.parts)) {
    return refuse(refusal, check_length_widths(rows, v.parts));
  }
  std::array<std::uint64_t, part_count<S> + 1> sizes{};
  for (std::size_t i = 0; i < part_count<S>; ++i) {
    // At most 2^32 - 1 units (checked above) of at most 4 bytes.
    sizes[i] = v.parts[i].units * static_cast<std::uint64_t>(v.parts[i].width);
  }
  sizes[part_count<S>] = v.trailing.size();
  const std::optional<std::uint64_t> size = sum_object_size(S::disk_fixed_size, sizes);
  if (!size) {
    return refuse(refusal, object_size_error());
  }
  v.size = *size;
  v.start = S::disk_fixed_size;
  return true;
}

template <class S>
result<std::uint64_t> variable_size(const S& s, const encode_options& options) {
  static_assert(variable_rows_ok<S>, "the layout rows of this struct do not match its members and parts");
  variable_plan<S> v;
  result<void> refusal;
  if (!plan_variable(s, options, v, refusal)) {
    return error_result<std::uint64_t>(std::move(refusal).error());
  }
  return v.size;
}

// True when `a` and `b` share a byte (std::less: a total order on pointers).
inline bool overlaps(std::span<const std::byte> a, std::span<const std::byte> b) noexcept {
  if (a.empty() || b.empty()) {
    return false;
  }
  const std::less<const std::byte*> before;
  return before(a.data(), b.data() + b.size()) && before(b.data(), a.data() + a.size());
}

// The encode every variable-length struct shares, with the plan
// plan_variable() made.
// A version-3 struct's static size, which emit_variable() writes at +20, is
// its type row's fixed part less the 32-byte header: the value the C
// interface writes from the row (src/cabi/memory_form.cpp). Each codec of a
// version-3 type asserts it, so the row and the struct cannot drift apart.
template <class S>
constexpr bool static_size_matches_row() {
  const std::size_t i = type_rows_data::index_of(static_cast<std::uint32_t>(S::type));
  return i < type_rows_data::rows.size() && type_rows_data::rows[i].header_version == 3 &&
         type_rows_data::rows[i].disk_fixed_size == S::disk_fixed_size &&
         std::uint32_t{S::static_part_size} + 32 == type_rows_data::rows[i].disk_fixed_size;
}

template <class S>
[[nodiscard]] bool emit_variable(const S& s, const variable_plan<S>& v, std::span<std::byte> out,
                                 result<void>& refusal) {
  if (std::uint64_t{out.size()} < v.size) {
    return refuse(refusal, output_room_error(out.size(), v.size));
  }
  const auto osz = static_cast<std::uint32_t>(v.size);
  const std::span<std::byte> o = out.first(osz);
  for (const std::span<const std::byte> part : v.sources.bytes) {
    if (overlaps(part, o)) {
      return refuse(refusal,
                    fail(errc::invalid_argument, "a variable part lies in the output buffer (only the trailing "
                                                 "bytes may)"));
    }
  }
  const bool short_form = v.short_form;
  // Short form: the decoded extent (<= osz, >= the header's 32 or 40 bytes).
  // Otherwise the fixed part, then the parts; plan_variable() checked their
  // sum fits osz.
  const std::uint64_t start = v.start;
  std::uint64_t tail_at = start;
  if (!short_form) {
    for (const part_plan& plan : v.parts) {
      tail_at += plan.units * static_cast<std::uint64_t>(plan.width);
    }
  }
  if (!v.trailing.empty()) {
    std::memmove(o.data() + tail_at, v.trailing.data(), v.trailing.size());
  }
  object_header h = s.header;
  if constexpr (requires { S::static_part_size; }) {
    h.client_index_or_static_size = S::static_part_size;
  }
  const auto members_into = [&s](auto into) {
    each_member<S>(s, [into](const auto& m, auto r) {
      if (m.has_value()) {
        write_value(into, r.disk_offset, *m);
      }
    });
  };
  if (!short_form) {
    // The whole fixed part: a span of constant size inside `o` (`start` is
    // that size), so that each store's check is decided at compile time.
    const std::span<std::byte> head{o.data(), std::size_t{S::disk_fixed_size}};
    std::fill(head.begin(), head.end(), std::byte{0});
    store_header(head, struct_row_of<S>(v.type), static_cast<std::uint32_t>(v.type), osz, h);
    members_into(head);
  } else {
    write_header(o.first(static_cast<std::size_t>(start)), struct_row_of<S>(v.type),
                 static_cast<std::uint32_t>(v.type), osz, h);
    members_into(o);
  }
  if constexpr (requires { variable_hooks<S>::encode_fixed_values(s, o, short_form); }) {
    variable_hooks<S>::encode_fixed_values(s, o, short_form);
  }
  if (!short_form) {
    write_parts(o, start, std::span<const variable_part_row>{binding<S>::parts}, v.parts);
  }
  return true;
}

template <class S>
result<void> encode_variable(const S& s, std::span<std::byte> out, const encode_options& options) {
  static_assert(variable_rows_ok<S>, "the layout rows of this struct do not match its members and parts");
  variable_plan<S> v;
  result<void> refusal;
  if (plan_variable(s, options, v, refusal)) {
    (void)emit_variable(s, v, out, refusal);
  }
  return refusal;
}

// encode_with(): the plan, one request for exactly its size, the encode.
template <class S>
result<void> encode_variable_with(const S& s, const encode_options& options, const output_provider& output) {
  static_assert(variable_rows_ok<S>, "the layout rows of this struct do not match its members and parts");
  variable_plan<S> v;
  result<void> refusal;
  if (plan_variable(s, options, v, refusal)) {
    encode_into_output(output, v.size, refusal,
                       [&](std::span<std::byte> out, result<void>& why) { return emit_variable(s, v, out, why); });
  }
  return refusal;
}

// ---------------------------------------------------------------------------
// The encode of the object nearly every write makes, for the types logs are
// full of: its size known at compile time, built in the writer's own room
// with nothing to refuse. It writes what the encode above writes, byte for
// byte, but each byte once: no plan is kept, the first 16 bytes are one
// constant, and only the gaps between the members are zeroed.

// An object of S of Size bytes starts with these: its base header.
template <class S, std::uint32_t Size>
consteval std::array<std::byte, 16> make_base_header() {
  std::array<std::byte, 16> b{};
  const auto put = [&b](std::size_t at, std::uint32_t v, std::size_t width) {
    for (std::size_t i = 0; i < width; ++i) {
      b[at + i] = static_cast<std::byte>((v >> (8 * i)) & 0xFFu);
    }
  };
  put(0, 0x4A424F4Cu, 4);  // "LOBJ"
  put(4, struct_row<S>.header_size, 2);
  put(6, struct_row<S>.header_version, 2);
  put(8, Size, 4);
  put(12, static_cast<std::uint32_t>(S::type), 4);
  return b;
}
template <class S, std::uint32_t Size>
inline constexpr std::array<std::byte, 16> base_header = make_base_header<S, Size>();

// Whether write_value() of a T writes every one of its bytes: no gap in a
// nested structure, nor in one nested in it, nor at its end.
template <class T>
consteval bool writes_every_byte();
template <class T, std::size_t... I>
consteval bool nested_writes_every_byte(std::index_sequence<I...>) {
  return (std::uint64_t{nested_binding<T>::rows[I].size} + ... + 0u) == nested_binding<T>::size &&
         (writes_every_byte<nested_member_value<T, I>>() && ...);
}
template <class T>
consteval bool writes_every_byte() {
  if constexpr (le_value<T> || byte_array_value<T> || le_array_value<T>) {
    return true;
  } else {
    return nested_writes_every_byte<T>(std::make_index_sequence<std::tuple_size_v<nested_tuple<T>>>{});
  }
}

// Member I's bytes and the gap before it: the gap zero, the member's value,
// or zeros when it is absent. With Present the caller has found every member
// present, and that is not asked again.
template <class S, bool Present, std::size_t I, class M>
void store_member(std::span<std::byte> out, const M& m) noexcept {
  using place = member_place<S, I>;
  static_assert(writes_every_byte<typename M::value_type>(), "a nested structure with a gap has to be zeroed first");
  constexpr std::size_t before = [] {
    if constexpr (I == 0) {
      return std::size_t{binding<S>::rows[0].size};
    } else {
      return std::size_t{member_place<S, I - 1>::disk_offset} + member_place<S, I - 1>::size;
    }
  }();
  static_assert(before <= place::disk_offset, "the rows ascend (rows_check)");
  if constexpr (before != place::disk_offset) {
    std::memset(out.data() + before, 0, place::disk_offset - before);
  }
  if constexpr (Present) {
    write_value(out, place::disk_offset, *m);
  } else if (m.has_value()) {
    write_value(out, place::disk_offset, *m);
  } else {
    std::memset(out.data() + place::disk_offset, 0, place::size);
  }
}

// The object's bytes up to End, the end of S's fixed part: the header (32
// bytes), the members, and zeros in the gaps and after the last member.
// `out` holds at least End bytes, End being a constant no smaller than the
// last member's end (checked here).
template <class S, bool Present, std::uint32_t Size, std::size_t End, std::size_t... I>
void store_fixed_part(const S& s, std::span<std::byte> out, std::index_sequence<I...>) noexcept {
  constexpr type_row row = struct_row<S>;
  static_assert(row.header_size == 32 && row.header_version != 2, "the 32-byte header of versions 1 and 3");
  using last = member_place<S, sizeof...(I) - 1>;
  constexpr std::size_t members_end = std::size_t{last::disk_offset} + last::size;
  static_assert(members_end <= End && End <= Size);
  const std::span<std::byte> part{out.data(), End};
  std::memcpy(part.data(), base_header<S, Size>.data(), base_header<S, Size>.size());
  (void)store_le<std::uint32_t>(part, 16, s.header.flags);
  (void)store_le<std::uint16_t>(part, 20, s.header.client_index_or_static_size);
  (void)store_le<std::uint16_t>(part, 22, s.header.object_version);
  (void)store_le<std::uint64_t>(part, 24, s.header.timestamp);
  const auto m = binding<S>::members(s);
  (store_member<S, Present, I>(part, std::get<I>(m)), ...);
  if constexpr (members_end != End) {
    std::memset(part.data() + members_end, 0, End - members_end);
  }
}

// Whether every member is present (short-circuit, in row order).
template <class S>
[[nodiscard]] bool all_members_present(const S& s) noexcept {
  return std::apply([](const auto&... m) { return (m.has_value() && ...); }, binding<S>::members(s));
}

template <class S>
BLFX_CODEC_FLATTEN BLFX_CODEC_RARE result<void> encode_fixed_any_with(const S& s, const output_provider& output) {
  return encode_fixed_with(s, output);
}

// encode_fixed_with() for a type logs are full of. Every member present,
// nothing after them and no short object is what plan_fixed() gives the
// whole structure's size for, and emit_fixed() then refuses nothing.
template <class S>
result<void> encode_fixed_hot_with(const S& s, const output_provider& output) {
  static_assert(rows_ok<S>, "the layout rows of this struct do not match its members");
  constexpr std::uint32_t size = S::disk_fixed_size;
  if (all_members_present(s) && s.trailing.empty() && !has(s.anomalies, object_flags::fixed_part_short)) {
    if (writer_output* const writer = writer_room_for(output, size); writer != nullptr) {
      store_fixed_part<S, true, size, size>(s, take_writer_room<size>(*writer),
                                            std::make_index_sequence<std::tuple_size_v<member_tuple<S>>>{});
      result<void> made;  // not `return {}`, which zeroes the whole result first
      return made;
    }
  }
  return encode_fixed_any_with(s, output);
}

}  // namespace blfx::detail

// Define S::decode, S::encoded_size, S::encode_to and S::encode_with (in
// namespace blfx) through the shared codec: BLFX_VARIABLE_CODEC for a
// variable-length struct, BLFX_FIXED_CODEC for a fixed-size one; _HOT for the
// types logs are full of, whose decode and encode_with are made in one
// function (BLFX_CODEC_FLATTEN).
#define BLFX_VARIABLE_CODEC_AS(S, HOW)                                                                                 \
  HOW result<S> S::decode(object_view view) { return detail::decode_variable<S>(view); }                               \
  result<std::uint64_t> S::encoded_size(const encode_options& options) const {                                         \
    return detail::variable_size(*this, options);                                                                      \
  }                                                                                                                    \
  result<void> S::encode_to(std::span<std::byte> out, const encode_options& options) const {                           \
    return detail::encode_variable(*this, out, options);                                                               \
  }                                                                                                                    \
  HOW result<void> S::encode_with(const encode_options& options, const output_provider& output) const {                \
    return detail::encode_variable_with(*this, options, output);                                                       \
  }
#define BLFX_VARIABLE_CODEC(S) BLFX_VARIABLE_CODEC_AS(S, )
#define BLFX_VARIABLE_CODEC_HOT(S) BLFX_VARIABLE_CODEC_AS(S, BLFX_CODEC_FLATTEN)

#define BLFX_FIXED_CODEC_AS(S, HOW, WITH)                                                                              \
  HOW result<S> S::decode(object_view view) { return detail::decode_fixed<S>(view); }                                  \
  result<std::uint64_t> S::encoded_size(const encode_options&) const { return detail::fixed_size(*this); }             \
  result<void> S::encode_to(std::span<std::byte> out, const encode_options&) const {                                   \
    return detail::encode_fixed(*this, out);                                                                           \
  }                                                                                                                    \
  HOW result<void> S::encode_with(const encode_options&, const output_provider& output) const {                        \
    return detail::WITH(*this, output);                                                                                \
  }
#define BLFX_FIXED_CODEC(S) BLFX_FIXED_CODEC_AS(S, , encode_fixed_with)
#define BLFX_FIXED_CODEC_HOT(S) BLFX_FIXED_CODEC_AS(S, BLFX_CODEC_FLATTEN, encode_fixed_hot_with)

#endif
