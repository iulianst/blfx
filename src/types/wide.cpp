// Wide-character text (docs/format-notes.md §14): the converter between
// UTF-16 and UTF-32 code units, the attribute width test, and
// blfx::wide_text.
#include "wide.hpp"

#include "../result_util.hpp"

#include <blfx/endian.hpp>
#include <blfx/wide_text.hpp>

#include <cstddef>
#include <cstdint>
#include <string>

namespace blfx::detail {

namespace {

constexpr char32_t replacement = 0xFFFD;

constexpr bool is_surrogate(std::uint32_t u) noexcept { return u >= 0xD800 && u <= 0xDFFF; }
constexpr bool is_high_surrogate(std::uint32_t u) noexcept { return u >= 0xD800 && u <= 0xDBFF; }
constexpr bool is_low_surrogate(std::uint32_t u) noexcept { return u >= 0xDC00 && u <= 0xDFFF; }

std::size_t width_of(const wide_units& in) noexcept { return in.width == 4 ? 4 : 2; }

std::size_t unit_count(const wide_units& in) noexcept { return in.bytes.size() / width_of(in); }

// Unit `i` (< unit_count(in)).
std::uint32_t unit_at(const wide_units& in, std::size_t i) noexcept {
  if (in.width == 4) {
    return load_le<std::uint32_t>(in.bytes, std::uint64_t{i} * 4).value_or(0);
  }
  return load_le<std::uint16_t>(in.bytes, std::uint64_t{i} * 2).value_or(0);
}

// Calls f(character, valid) for each character of `in` in order; an invalid
// unit is passed as U+FFFD with valid false.
template <class F>
void each_character(const wide_units& in, F&& f) {
  const std::size_t n = unit_count(in);
  if (in.width == 4) {
    for (std::size_t i = 0; i < n; ++i) {
      const std::uint32_t v = unit_at(in, i);
      if (is_surrogate(v) || v > 0x10FFFF) {
        f(replacement, false);
      } else {
        f(static_cast<char32_t>(v), true);
      }
    }
    return;
  }
  std::size_t i = 0;
  while (i < n) {
    const std::uint32_t u = unit_at(in, i);
    if (is_high_surrogate(u) && i + 1 < n) {
      const std::uint32_t lo = unit_at(in, i + 1);
      if (is_low_surrogate(lo)) {
        f(static_cast<char32_t>(0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00)), true);
        i += 2;
        continue;
      }
    }
    if (is_surrogate(u)) {
      f(replacement, false);
    } else {
      f(static_cast<char32_t>(u), true);
    }
    ++i;
  }
}

// The `to_width` units of character `c` (a valid scalar value or U+FFFD).
unsigned units_for(char32_t c, int to_width) noexcept { return to_width == 2 && c > 0xFFFF ? 2u : 1u; }

}  // namespace

std::uint64_t count_converted(wide_units in, int to_width) noexcept {
  std::uint64_t n = 0;
  each_character(in, [&n, to_width](char32_t c, bool) { n += units_for(c, to_width); });
  return n;
}

std::optional<std::uint64_t> count_valid(wide_units in, int to_width) noexcept {
  std::uint64_t n = 0;
  bool valid = true;
  each_character(in, [&n, &valid, to_width](char32_t c, bool ok) {
    n += units_for(c, to_width);
    valid = valid && ok;
  });
  if (!valid) {
    return std::nullopt;
  }
  return n;
}

std::uint64_t convert_into(wide_units in, int to_width, std::span<std::byte> out) noexcept {
  std::uint64_t written = 0;
  bool full = false;
  each_character(in, [&](char32_t c, bool) {
    if (full) {
      return;
    }
    if (to_width == 4) {
      full = !store_le<std::uint32_t>(out, written * 4, static_cast<std::uint32_t>(c));
      written += full ? 0 : 1;
      return;
    }
    if (c <= 0xFFFF) {
      full = !store_le<std::uint16_t>(out, written * 2, static_cast<std::uint16_t>(c));
      written += full ? 0 : 1;
      return;
    }
    // Both units of the pair, or neither.
    const std::uint32_t v = static_cast<std::uint32_t>(c) - 0x10000;
    if (!le_range_fits(out.size(), written * 2, 4)) {
      full = true;
      return;
    }
    (void)store_le<std::uint16_t>(out, written * 2, static_cast<std::uint16_t>(0xD800 + (v >> 10)));
    (void)store_le<std::uint16_t>(out, written * 2 + 2, static_cast<std::uint16_t>(0xDC00 + (v & 0x3FF)));
    written += 2;
  });
  return written;
}

int detect_attribute_width(std::span<const std::byte> text) noexcept {
  for (const int w : {4, 2}) {
    const wide_units in{text, w};
    const auto uw = static_cast<std::size_t>(w);
    if (text.empty() || text.size() % uw != 0) {
      continue;
    }
    const std::size_t n = text.size() / uw;
    std::size_t zeros = 0;
    bool units_ok = true;
    for (std::size_t i = 0; i < n; ++i) {
      const std::uint32_t u = unit_at(in, i);
      zeros += u == 0 ? 1 : 0;
      if (w == 4 && (is_surrogate(u) || u > 0x10FFFF)) {
        units_ok = false;
      }
    }
    // n >= 1 here, so the last unit exists.
    if (units_ok && zeros == 2 && unit_at(in, n - 1) == 0) {
      return w;
    }
  }
  return 0;
}

std::optional<std::u16string> attribute_key(std::span<const std::byte> units, int width) {
  if ((width != 2 && width != 4) || units.size() % static_cast<std::size_t>(width) != 0) {
    return std::nullopt;
  }
  const wide_units in{units, width};
  const std::size_t n = unit_count(in);
  std::u16string key;
  // At width 4 a unit above U+FFFF takes two 2-byte units: still at most
  // the 4 bytes it came from.
  key.reserve(width == 4 ? 2 * n : n);
  for (std::size_t i = 0; i < n; ++i) {
    const std::uint32_t u = unit_at(in, i);
    if (width == 2) {
      key.push_back(static_cast<char16_t>(u));
      continue;
    }
    if (is_surrogate(u) || u > 0x10FFFF) {
      return std::nullopt;
    }
    if (u <= 0xFFFF) {
      key.push_back(static_cast<char16_t>(u));
      continue;
    }
    const std::uint32_t v = u - 0x10000;
    key.push_back(static_cast<char16_t>(0xD800 + (v >> 10)));
    key.push_back(static_cast<char16_t>(0xDC00 + (v & 0x3FF)));
  }
  return key;
}

std::optional<int> compare_attribute_key(std::span<const std::byte> units, int width,
                                         std::u16string_view key) noexcept {
  if ((width != 2 && width != 4) || units.size() % static_cast<std::size_t>(width) != 0) {
    return std::nullopt;
  }
  const wide_units in{units, width};
  const std::size_t n = unit_count(in);
  // At width 4 every unit is checked first: a unit with no UTF-16 form
  // anywhere in the name leaves it with no key, wherever the keys differ.
  if (width == 4) {
    for (std::size_t i = 0; i < n; ++i) {
      const std::uint32_t u = unit_at(in, i);
      if (is_surrogate(u) || u > 0x10FFFF) {
        return std::nullopt;
      }
    }
  }
  std::size_t k = 0;  // the next unit of `key`
  // Compares one unit of the name's key with key[k]: 0 when equal (and k
  // moves on), else the order; a name unit past key's end orders after it.
  const auto step = [&key, &k](char16_t c) noexcept -> int {
    if (k == key.size()) {
      return 1;
    }
    const char16_t other = key[k];
    if (c != other) {
      return c < other ? -1 : 1;
    }
    ++k;
    return 0;
  };
  for (std::size_t i = 0; i < n; ++i) {
    const std::uint32_t u = unit_at(in, i);
    int order = 0;
    if (width == 2 || u <= 0xFFFF) {
      order = step(static_cast<char16_t>(u));
    } else {
      const std::uint32_t v = u - 0x10000;
      order = step(static_cast<char16_t>(0xD800 + (v >> 10)));
      if (order == 0) {
        order = step(static_cast<char16_t>(0xDC00 + (v & 0x3FF)));
      }
    }
    if (order != 0) {
      return order;
    }
  }
  return k == key.size() ? 0 : -1;  // a proper prefix of `key` orders first
}

}  // namespace blfx::detail

namespace blfx {

wide_text::wide_text(std::u16string_view text) noexcept
    : bytes_(std::as_bytes(std::span<const char16_t>(text.data(), text.size()))), width_(2) {}

wide_text::wide_text(std::u32string_view text) noexcept
    : bytes_(std::as_bytes(std::span<const char32_t>(text.data(), text.size()))), width_(4) {}

wide_text::wide_text(std::span<const std::byte> bytes, int width) noexcept : bytes_(bytes), width_(width) {}

result<wide_text> wide_text::from_bytes(std::span<const std::byte> bytes, int width) {
  if (width != 2 && width != 4) {
    return detail::fail(errc::invalid_argument, "a wide text's width is 2 or 4 bytes, not " + std::to_string(width));
  }
  if (bytes.size() % static_cast<std::size_t>(width) != 0) {
    return detail::fail(errc::invalid_argument, std::to_string(bytes.size()) + " bytes are not a whole number of " +
                                                    std::to_string(width) + "-byte units");
  }
  return wide_text(bytes, width);
}

int wide_text::width() const noexcept { return width_; }

std::span<const std::byte> wide_text::bytes() const noexcept { return bytes_; }

std::size_t wide_text::size() const noexcept { return bytes_.size() / static_cast<std::size_t>(width_ == 4 ? 4 : 2); }

bool wide_text::empty() const noexcept { return bytes_.empty(); }

std::u16string wide_text::to_utf16() const {
  const detail::wide_units in{bytes_, width_};
  std::u16string s;
  s.reserve(static_cast<std::size_t>(detail::count_converted(in, 2)));
  detail::each_character(in, [&s](char32_t c, bool) {
    if (c <= 0xFFFF) {
      s.push_back(static_cast<char16_t>(c));
    } else {
      const std::uint32_t v = static_cast<std::uint32_t>(c) - 0x10000;
      s.push_back(static_cast<char16_t>(0xD800 + (v >> 10)));
      s.push_back(static_cast<char16_t>(0xDC00 + (v & 0x3FF)));
    }
  });
  return s;
}

std::u32string wide_text::to_utf32() const {
  const detail::wide_units in{bytes_, width_};
  std::u32string s;
  s.reserve(static_cast<std::size_t>(detail::count_converted(in, 4)));
  detail::each_character(in, [&s](char32_t c, bool) { s.push_back(c); });
  return s;
}

std::string wide_text::to_utf8() const {
  const detail::wide_units in{bytes_, width_};
  std::string s;
  // At most 4 bytes per character, and never more than 3 per 2 source bytes.
  s.reserve(bytes_.size() * 2);
  detail::each_character(in, [&s](char32_t c, bool) {
    const auto v = static_cast<std::uint32_t>(c);
    if (v < 0x80) {
      s.push_back(static_cast<char>(v));
    } else if (v < 0x800) {
      s.push_back(static_cast<char>(0xC0 | (v >> 6)));
      s.push_back(static_cast<char>(0x80 | (v & 0x3F)));
    } else if (v < 0x10000) {
      s.push_back(static_cast<char>(0xE0 | (v >> 12)));
      s.push_back(static_cast<char>(0x80 | ((v >> 6) & 0x3F)));
      s.push_back(static_cast<char>(0x80 | (v & 0x3F)));
    } else {
      s.push_back(static_cast<char>(0xF0 | (v >> 18)));
      s.push_back(static_cast<char>(0x80 | ((v >> 12) & 0x3F)));
      s.push_back(static_cast<char>(0x80 | ((v >> 6) & 0x3F)));
      s.push_back(static_cast<char>(0x80 | (v & 0x3F)));
    }
  });
  return s;
}

}  // namespace blfx
