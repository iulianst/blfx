/// @file
/// Host byte order and bounds-checked little-endian loads and stores.
///
/// blfx reads and writes BLF's little-endian fields in place, so it supports
/// little-endian hosts only. Every load and store takes a 64-bit offset (BLF
/// sizes and offsets are 64-bit, and std::size_t is 32-bit on the experimental
/// 32-bit Windows target) and checks it against the span before touching a
/// byte: an offset that would run past the end, wrap around or lie beyond the
/// span gives an empty result and reads or writes nothing.
#ifndef BLFX_ENDIAN_HPP
#define BLFX_ENDIAN_HPP

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <type_traits>

static_assert(std::endian::native == std::endian::little, "blfx supports little-endian hosts only");

namespace blfx {

namespace detail {
// The value types the byte helpers load and store.
template <class T>
concept le_value = std::is_same_v<T, std::uint8_t> || std::is_same_v<T, std::uint16_t> ||
                   std::is_same_v<T, std::uint32_t> || std::is_same_v<T, std::uint64_t> ||
                   std::is_same_v<T, std::int8_t> || std::is_same_v<T, std::int16_t> ||
                   std::is_same_v<T, std::int32_t> || std::is_same_v<T, std::int64_t> ||
                   std::is_same_v<T, double>;

// True when [offset, offset + width) lies inside a buffer of `size` bytes.
// Compared without forming offset + width, which could wrap.
constexpr bool le_range_fits(std::uint64_t size, std::uint64_t offset, std::uint64_t width) noexcept {
  return offset <= size && size - offset >= width;
}
}  // namespace detail

/// The little-endian value of type T at `offset` in `bytes`, or empty when
/// sizeof(T) bytes do not lie inside the span there.
///
/// A double keeps every bit found, a signalling NaN's included: at run time
/// its bytes are copied into the returned optional, never returned from a
/// function as a double. On 32-bit Windows (x86) a function returning a
/// double by value returns it on the x87 register stack, and loading a
/// signalling NaN there sets its quiet bit (0x7FF0000000000001 becomes
/// 0x7FF8000000000001); std::bit_cast is such a function in a Debug build.
/// The optional itself is returned through memory. A caller that takes the
/// double out and passes it through its own function returning a double by
/// value on x86 (value_or is one) may see the quiet bit set; read
/// `std::bit_cast<std::uint64_t>(*v)` or memcpy from `&*v` to keep the bits.
template <detail::le_value T>
[[nodiscard]] constexpr std::optional<T> load_le(std::span<const std::byte> bytes,
                                                 std::uint64_t offset) noexcept {
  if (!detail::le_range_fits(bytes.size(), offset, sizeof(T))) {
    return std::nullopt;
  }
  const auto start = static_cast<std::size_t>(offset);  // offset <= bytes.size() here
#if defined(_MSC_VER) && !defined(__clang__)
  // MSVC assembles the byte loop below with one store per byte into the
  // local array and then reads the array back whole, so every load stalls
  // on store forwarding. At run time it copies the sizeof(T) bytes, all
  // inside the span (checked above), in one block instead, which it makes a
  // single load. GCC and Clang already make the loop a single load and keep
  // it. A double still goes into the optional's storage (see above).
  // Both bodies give the same result for every input; under MSVC the double
  // block after the loop below is never reached.
  if (!std::is_constant_evaluated()) {
    if constexpr (std::is_floating_point_v<T>) {
      std::optional<T> v{std::in_place};
      std::memcpy(&*v, bytes.data() + start, sizeof(T));
      return v;
    } else {
      T v;
      std::memcpy(&v, bytes.data() + start, sizeof(T));
      return v;
    }
  }
#endif
  std::array<std::byte, sizeof(T)> raw{};
  for (std::size_t i = 0; i < sizeof(T); ++i) {
    raw[i] = bytes[start + i];
  }
  if constexpr (std::is_floating_point_v<T>) {
    if (!std::is_constant_evaluated()) {
      std::optional<T> v{std::in_place};
      std::memcpy(&*v, raw.data(), sizeof(T));
      return v;
    }
  }
  return std::bit_cast<T>(raw);
}

/// Writes `value` little-endian at `offset` in `out`. Returns false and writes
/// nothing when sizeof(T) bytes do not lie inside the span there. T is always
/// named by the caller (`store_le<std::uint32_t>(...)`), never deduced from the
/// value: a deduced `long` would be 8 bytes on Linux and not a store_le type
/// at all on Windows.
template <detail::le_value T>
[[nodiscard]] constexpr bool store_le(std::span<std::byte> out, std::uint64_t offset,
                                      std::type_identity_t<T> value) noexcept {
  if (!detail::le_range_fits(out.size(), offset, sizeof(T))) {
    return false;
  }
  const auto start = static_cast<std::size_t>(offset);  // offset <= out.size() here
#if defined(_MSC_VER) && !defined(__clang__)
  // MSVC makes the loop below one store per byte, and a later load of the
  // whole value then stalls on store forwarding (see load_le above): one
  // block copy at run time, sizeof(T) bytes inside the span (checked above).
  if (!std::is_constant_evaluated()) {
    std::memcpy(out.data() + start, &value, sizeof(T));
    return true;
  }
#endif
  const auto raw = std::bit_cast<std::array<std::byte, sizeof(T)>>(value);
  for (std::size_t i = 0; i < sizeof(T); ++i) {
    out[start + i] = raw[i];
  }
  return true;
}

}  // namespace blfx

#endif
