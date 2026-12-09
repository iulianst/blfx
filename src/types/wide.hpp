// Wide-character text (internal; docs/format-notes.md §14): the one
// converter between 2-byte (UTF-16LE) and 4-byte (UTF-32LE) code units that
// blfx::wide_text's helpers and the typed encoder use, the width test
// of comment-attribute text, and the key that orders attributes by name.
//
// Conversion reads the units left to right. In UTF-16 a high surrogate
// (D800..DBFF) immediately followed, in the same text, by a low surrogate
// (DC00..DFFF) is one character, 0x10000 + ((hi - 0xD800) << 10) +
// (lo - 0xDC00); any other surrogate is invalid and the scan goes on at the
// next unit (so a high surrogate followed by another high surrogate gives
// one invalid unit, and the second is looked at afresh). In UTF-32 a
// surrogate value or a value above 0x10FFFF is invalid. Every other unit is
// a character. Each invalid unit becomes one U+FFFD; a character above
// 0xFFFF is two UTF-16 units (a surrogate pair).
//
// Nothing here allocates or reads past the units given. A count is at most
// the number of units given times 2 (UTF-32 to UTF-16), so it never
// overflows.
#ifndef BLFX_SRC_TYPES_WIDE_HPP
#define BLFX_SRC_TYPES_WIDE_HPP

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace blfx::detail {

// Code units of `width` bytes (2 or 4), little-endian. A width other than 4
// reads as 2; bytes past the last whole unit are not read.
struct wide_units {
  std::span<const std::byte> bytes;
  int width = 2;
};

// The number of `to_width` units (2 or 4) the converted text has, each
// invalid unit counting as one U+FFFD. Equal widths convert too (invalid
// units replaced, so the count is the number of units given).
[[nodiscard]] std::uint64_t count_converted(wide_units in, int to_width) noexcept;

// Writes the converted text into `out` as little-endian `to_width` units and
// returns how many units it wrote: count_converted(in, to_width) when `out`
// holds them all; it stops at the last unit that fits otherwise.
std::uint64_t convert_into(wide_units in, int to_width, std::span<std::byte> out) noexcept;

// The count of count_converted() when the text holds no invalid unit; empty
// when it holds one (an unpaired surrogate in UTF-16; a surrogate value or a
// value above 0x10FFFF in UTF-32). The writer's check before it converts.
[[nodiscard]] std::optional<std::uint64_t> count_valid(wide_units in, int to_width) noexcept;

// The width of a comment attribute's text, `name NUL value NUL` in the
// writing library's wide characters (format-notes §14): 4 when its size is a
// whole, non-zero number of 4-byte units, each at most 0x10FFFF and not a
// surrogate value, of which exactly two are zero, the last unit being one;
// else 2 when its size is a whole, non-zero number of 2-byte units of which
// exactly two are zero, the last being one; else 0 (malformed).
[[nodiscard]] int detect_attribute_width(std::span<const std::byte> text) noexcept;

// The key that orders and merges comment attributes by name, on read and on
// write (docs/format-notes.md §15): the name's UTF-16 code units, compared
// as unsigned 16-bit values, unit by unit, a proper prefix first
// (std::u16string's own order; char16_t is unsigned). `units` are the
// name's bytes at `width`: at width 2 the units as stored, unpaired
// surrogates included; at width 4 each unit up to U+FFFF as itself and each
// unit above it as its surrogate pair, so that one name gives one key at
// either width. Empty (no key) for a width other than 2 or 4, a byte count
// that is not a whole number of units, and at width 4 a surrogate value or
// a unit above U+10FFFF. The key has at most as many bytes as `units`.
[[nodiscard]] std::optional<std::u16string> attribute_key(std::span<const std::byte> units, int width);

// attribute_key(units, width) compared with `key` without making it: below
// 0, 0 or above 0 as that key orders before, equal to or after `key`; empty
// when `units` have no key. Allocates nothing (the C getters merge a file's
// attributes with a handle's own by it on every call).
[[nodiscard]] std::optional<int> compare_attribute_key(std::span<const std::byte> units, int width,
                                                       std::u16string_view key) noexcept;

}  // namespace blfx::detail

#endif
