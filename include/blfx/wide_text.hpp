/// @file
/// blfx::wide_text: a wide-character text held as its raw code units and
/// their width (docs/format-notes.md §14).
///
/// Files hold wide text in the writing library's wide characters: 2-byte
/// UTF-16LE units from the Windows library, 4-byte UTF-32LE units from the
/// Linux one. A decoded text keeps the units exactly as the file holds them,
/// invalid ones included, and says their width; the to_utf16(), to_utf32()
/// and to_utf8() helpers convert a copy and replace every unit that is not a
/// valid character with one U+FFFD (a high surrogate followed by a low
/// surrogate is one character; any other surrogate, and in UTF-32 a value
/// above 0x10FFFF, is invalid).
///
/// A wide_text never owns its units. One made from a string view points into
/// the caller's string, and one from a typed decode into the object's bytes:
/// it is valid exactly as long as that memory is (blfx/object.hpp), like a
/// std::u16string_view. Making one from a temporary std::u16string or
/// std::u32string does not compile (those constructors are deleted); a
/// literal, a string the caller keeps and a string view do. Its units are read as little-endian values wherever they
/// lie in memory, so no alignment is needed.
#ifndef BLFX_WIDE_TEXT_HPP
#define BLFX_WIDE_TEXT_HPP

#include <blfx/error.hpp>
#include <blfx/export.hpp>

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

#ifdef _MSC_VER
// Exported classes have standard-library members (C4251); see error.hpp.
#pragma warning(push)
#pragma warning(disable : 4251 4275)
#endif

namespace blfx {

/// A wide-character text: its raw code units and their width, not owned
/// (see blfx/wide_text.hpp).
class BLFX_API wide_text {
public:
  /// An empty text of width 2.
  wide_text() = default;
  /// The units of `text`: width 2 (UTF-16) or 4 (UTF-32). Not explicit, so
  /// a string view converts implicitly; a literal needs the constructor
  /// spelled out (s.name = blfx::wide_text(u"Test 1")), since it would take
  /// two conversions.
  wide_text(std::u16string_view text) noexcept;
  /// The units of a UTF-32 `text`: width 4 (see above).
  wide_text(std::u32string_view text) noexcept;
  /// Not from a temporary string, const or not: the text would point into a
  /// string destroyed at the end of the full expression. Templates, so that
  /// a literal (an array, from which nothing is deduced here) still takes
  /// the string-view constructor.
  template <class T, class A>
  wide_text(const std::basic_string<char16_t, T, A>&&) = delete;
  /// Not from a temporary UTF-32 string either (see above).
  template <class T, class A>
  wide_text(const std::basic_string<char32_t, T, A>&&) = delete;

  /// The units of `bytes`, `width` (2 or 4) bytes each, little-endian. A
  /// width other than 2 or 4, or a byte count that is not a whole number of
  /// units, is errc::invalid_argument. Nothing is checked or copied.
  static result<wide_text> from_bytes(std::span<const std::byte> bytes, int width);

  /// 2 or 4: the bytes per code unit.
  int width() const noexcept;
  /// The raw units, little-endian, as found or as given.
  std::span<const std::byte> bytes() const noexcept;
  /// The number of code units.
  std::size_t size() const noexcept;
  /// True when the text holds no code unit.
  bool empty() const noexcept;

  /// A converted UTF-16 copy; each invalid unit becomes one U+FFFD.
  std::u16string to_utf16() const;
  /// A converted UTF-32 copy; each invalid unit becomes one U+FFFD.
  std::u32string to_utf32() const;
  /// A converted UTF-8 copy; each invalid unit becomes one U+FFFD.
  std::string to_utf8() const;

private:
  wide_text(std::span<const std::byte> bytes, int width) noexcept;

  std::span<const std::byte> bytes_;
  int width_ = 2;
};

}  // namespace blfx

#ifdef _MSC_VER
#pragma warning(pop)
#endif

#endif
