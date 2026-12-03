// The codec every fixed-size typed struct shares (internal): decode, encoded
// size and encode by the struct's layout rows (layouts/*.inc), with the
// trailing rule of docs/format-notes.md §11.
//
// Every member is read at its row's disk offset, only when the object holds
// all its bytes (codec_common's member rule). The trailing bytes run from the
// end of the last present member (the header's end when none is present) to
// osz, so tail padding and an object's partial last member are kept. An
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

#include "codec_common.hpp"
#include "layout.hpp"

#include <blfx/endian.hpp>
#include <blfx/error.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <optional>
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

// The value of type T held by `b`, which is exactly disk_width<T>() bytes
// (member_bytes() gave it).
template <class T>
T read_value(std::span<const std::byte> b) noexcept {
  if constexpr (le_value<T>) {
    return load_le<T>(b, 0).value_or(T{});
  } else if constexpr (byte_array_value<T>) {
    T a{};
    if (b.size() >= a.size()) {
      std::memcpy(a.data(), b.data(), a.size());
    }
    return a;
  } else if constexpr (le_array_value<T>) {
    using E = typename array_traits<T>::element;
    T a{};
    for (std::size_t i = 0; i < a.size(); ++i) {
      a[i] = load_le<E>(b, std::uint64_t{i} * sizeof(E)).value_or(E{});
    }
    return a;
  } else {
    static_assert(disk_width<T>() != 0);
    T v{};
    std::apply(
        [b](auto&... m) {
          std::size_t i = 0;
          ((m = read_value<std::remove_cvref_t<decltype(m)>>(
                b.subspan(nested_binding<T>::rows[i].disk_offset, nested_binding<T>::rows[i].size)),
            ++i),
           ...);
        },
        nested_binding<T>::members(v));
    return v;
  }
}

// Writes `v` at `offset` (inside `o`: check_output first; a store that did
// not fit would write nothing). A nested structure's gaps are left as they
// are (the caller zeroed them).
template <class T>
void write_value(std::span<std::byte> o, std::uint64_t offset, const T& v) noexcept {
  if constexpr (le_value<T>) {
    (void)store_le<T>(o, offset, v);
  } else if constexpr (byte_array_value<T>) {
    put_bytes(o, offset, std::as_bytes(std::span(v)));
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

// The member of value type T at `offset`, present only when all its bytes
// lie inside the object.
template <class T>
std::optional<T> read_member(const typed_object& t, std::uint32_t offset) noexcept {
  const auto b = member_bytes(t, offset, disk_width<T>());
  if (!b) {
    return std::nullopt;
  }
  return read_value<T>(*b);
}

// The decode every fixed-size struct shares: the header its type carries,
// every member the object holds whole, the bytes from the last present
// member's end to osz as trailing, and fixed_part_short when the object is
// shorter than its structure.
template <class S>
result<S> decode_fixed(const object_view& view) {
  static_assert(rows_ok<S>, "the layout rows of this struct do not match its members");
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
  write_header(o.first(end), typed_row_of(S::type), static_cast<std::uint32_t>(S::type), osz, s.header);
  std::fill(o.begin() + static_cast<std::ptrdiff_t>(end + tail), o.end(), std::byte{0});
  each_member<S>(s, [o](const auto& m, const member_row& r) {
    if (m.has_value()) {
      write_value(o, r.disk_offset, *m);
    }
  });
  return {};
}

}  // namespace blfx::detail

// Defines S::decode, S::encoded_size and S::encode_to (in namespace blfx)
// through the shared codec.
#define BLFX_FIXED_CODEC(S)                                                                                         \
  result<S> S::decode(object_view view) { return detail::decode_fixed<S>(view); }                                  \
  result<std::uint64_t> S::encoded_size(const encode_options&) const { return detail::fixed_size(*this); }        \
  result<void> S::encode_to(std::span<std::byte> out, const encode_options&) const {                              \
    return detail::encode_fixed(*this, out);                                                                       \
  }

#endif
