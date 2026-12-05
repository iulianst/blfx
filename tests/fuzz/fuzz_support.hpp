// Shared pieces of the fuzz targets and the seed corpus generator: the
// input layout of fuzz_decode and fuzz_cabi, and the typed round trip both
// the reader and the decode targets assert.
//
// A failed assertion calls __builtin_trap(), which libFuzzer reports as a
// crash with the input that caused it.
#ifndef BLFX_TESTS_FUZZ_FUZZ_SUPPORT_HPP
#define BLFX_TESTS_FUZZ_FUZZ_SUPPORT_HPP

#include "types/wide.hpp"

#include <blfx/error.hpp>
#include <blfx/object.hpp>
#include <blfx/objects/general.hpp>
#include <blfx/options.hpp>
#include <blfx/visit.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <type_traits>
#include <vector>

namespace blfx::fuzz {

inline void check(bool ok) {
  if (!ok) {
    __builtin_trap();
  }
}

// Reads every byte of `bytes`, so that a span reaching past its buffer is
// an overflow the address sanitizer reports.
inline void touch(std::span<const std::byte> bytes) {
  unsigned sum = 0;
  for (const std::byte b : bytes) {
    sum += static_cast<unsigned>(b);
  }
  volatile unsigned sink = sum;
  (void)sink;
}

inline std::uint32_t load_u32(const std::uint8_t* p) {
  std::uint32_t v = 0;
  std::memcpy(&v, p, sizeof v);
  return v;
}
inline std::uint16_t load_u16(const std::uint8_t* p) {
  std::uint16_t v = 0;
  std::memcpy(&v, p, sizeof v);
  return v;
}

// fuzz_decode's input: the object's type number (u32), header version
// (u16), header size field (u16), an options byte (bit 0: encode wide text
// with 4-byte units, bit 1: write CAN FD 64 compact), then the object's
// bytes after its 16-byte base header. The target builds the base header
// ("LOBJ", the two header fields, the object size, the type) in front of
// the body.
inline constexpr std::size_t decode_prefix = 9;
inline constexpr std::size_t decode_max_object = std::size_t{1} << 20;

inline encode_options decode_options(std::uint8_t bits) {
  encode_options o;
  o.wide_char_width = (bits & 1u) != 0 ? 4 : 2;
  o.can_fd_form = (bits & 2u) != 0 ? fd64_form::compact : fd64_form::full;
  return o;
}

// The round trip of a typed decode (a canonical output must come back
// byte for byte): the struct is encoded (E1, the canonical form); E1 must
// be one well-formed object of the same type that decodes and encodes to
// E1 again. A decoded struct always encodes, with one exception: a type-118
// struct whose texts are of the other width than options.wide_char_width
// and hold a unit that is no character, which the conversion refuses
// (errc::invalid_object; format-notes §14); the refusal counts only when
// the writer's validity count (types/wide.hpp) refuses one of the texts at
// the width asked for. Its round trip is made at the
// texts' own width, which copies them unit for unit and cannot refuse. Any
// other refusal, at either step, is a failure. Encoding reads every span
// the decode made, so a span past the object is an overflow there.
template <class T>
void round_trip(const T& typed, encode_options options) {
  auto size = typed.encoded_size(options);
  if constexpr (std::is_same_v<T, test_structure>) {
    if (!size) {
      check(size.error().code == errc::invalid_object);
      // The texts the decode made share one width, read from the size.
      int width = 0;
      for (const auto* text : {&typed.executing_object_name, &typed.name, &typed.text}) {
        if (text->has_value()) {
          check(width == 0 || width == (*text)->width());
          width = (*text)->width();
        }
      }
      check(width != 0 && width != options.wide_char_width);
      // The refusal is allowed only when a text really holds such a unit:
      // the writer's own check (count_valid) must refuse one of them.
      bool refused = false;
      for (const auto* text : {&typed.executing_object_name, &typed.name, &typed.text}) {
        if (text->has_value()) {
          const detail::wide_units units{(*text)->bytes(), (*text)->width()};
          refused = refused || !detail::count_valid(units, options.wide_char_width).has_value();
        }
      }
      check(refused);
      options.wide_char_width = width;
      size = typed.encoded_size(options);
    }
  }
  // Every object the targets decode is at most decode_max_object bytes; a
  // conversion from 2 to 4 bytes a unit at most doubles it.
  check(size.has_value() && size.value() <= decode_max_object * 4);
  std::vector<std::byte> first(static_cast<std::size_t>(size.value()));
  check(typed.encode_to(first, options).has_value());
  auto view = object_view::from_bytes(first);
  check(view.has_value());
  auto again = T::decode(view.value());
  check(again.has_value());
  auto size2 = again.value().encoded_size(options);
  check(size2.has_value() && size2.value() == size.value());
  std::vector<std::byte> second(first.size());
  check(again.value().encode_to(second, options).has_value());
  check(second == first);
}

// Decodes `view` as visit() does and, for a typed struct, makes the round
// trip; an opaque object's bytes are read whole.
inline void decode_and_round_trip(const object_view& view, const encode_options& options) {
  visit(view, [&](const auto& v) {
    using V = std::remove_cvref_t<decltype(v)>;
    if constexpr (std::is_same_v<V, object_view>) {
      touch(v.bytes());
      touch(v.body());
    } else {
      touch(v.trailing);
      round_trip(v, options);
    }
  });
}

}  // namespace blfx::fuzz

#endif
