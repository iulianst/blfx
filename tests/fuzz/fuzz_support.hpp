// Shared pieces of the fuzz targets and the seed corpus generator: the
// input layout of fuzz_decode and fuzz_cabi, that of the two write targets
// (fuzz_writer, fuzz_cabi_write), and the typed
// round trip both the reader and the decode targets assert.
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

// fuzz_writer's and fuzz_cabi_write's input: one options byte, then
// records, each a control byte (its low 3 bits the call, its high 5 bits an
// argument) and the bytes that call takes:
// - object, typed object, object then flush: an object, its 16-byte base
//   header first; its size field (+8) says how many bytes it takes,
//   raised to 16 and cut to the bytes left (and to write_max_object), and
//   is rewritten to that count, so every object's size field matches its
//   bytes;
// - flush, compression level: nothing more;
// - header: by the argument's low 2 bits, the application (4 bytes), the
//   measurement start (16 bytes, a SYSTEMTIME's eight 16-bit fields), the
//   start with nanoseconds and time zone (those 16, then 4, 1 and 2
//   bytes), or nothing (a second compression level call);
// - attribute: a byte holding the name's length in units (low 4 bits) and
//   the value's (high 4 bits), then the units, 2 bytes each, name first,
//   cut to the whole units left;
// - metadata: a 2-byte length, the type byte, then that many bytes, cut to
//   the bytes left.
// Fewer than 16 bytes where an object starts end the script.
namespace write_input {

inline constexpr std::size_t write_max_object = std::size_t{1} << 20;

enum op : unsigned {
  op_object = 0,
  op_typed = 1,
  op_flush = 2,
  op_level = 3,
  op_header = 4,
  op_attribute = 5,
  op_metadata = 6,
  op_object_then_flush = 7,
};

class cursor {
public:
  cursor(const std::uint8_t* data, std::size_t size) : p_(data), left_(size) {}
  std::size_t left() const { return left_; }
  std::uint8_t byte() {
    if (left_ == 0) {
      return 0;
    }
    --left_;
    return *p_++;
  }
  // Up to `n` bytes (fewer when fewer are left).
  std::span<const std::uint8_t> take(std::size_t n) {
    n = n < left_ ? n : left_;
    std::span<const std::uint8_t> s(p_, n);
    p_ += n;
    left_ -= n;
    return s;
  }
  // `width` bytes, little-endian, zero past the input's end.
  std::uint64_t number(std::size_t width) {
    const auto s = take(width);
    std::uint64_t v = 0;
    for (std::size_t i = 0; i < s.size(); ++i) {
      v |= std::uint64_t{s[i]} << (8 * i);
    }
    return v;
  }
  // The next object (see above); empty, and the input used up, when fewer
  // than 16 bytes are left.
  std::vector<std::byte> object() {
    if (left_ < 16) {
      left_ = 0;
      return {};
    }
    std::size_t n = load_u32(p_ + 8);
    n = n < 16 ? 16 : n;
    n = n < left_ ? n : left_;
    n = n < write_max_object ? n : write_max_object;
    const auto s = take(n);
    std::vector<std::byte> o(s.size());
    std::memcpy(o.data(), s.data(), s.size());
    const auto size_field = static_cast<std::uint32_t>(o.size());
    std::memcpy(o.data() + 8, &size_field, sizeof size_field);
    return o;
  }
  // `count` 2-byte units, cut to the whole units left.
  std::vector<std::uint16_t> units(std::size_t count) {
    const auto s = take(count * 2);
    std::vector<std::uint16_t> u(s.size() / 2);
    for (std::size_t i = 0; i < u.size(); ++i) {
      u[i] = load_u16(s.data() + 2 * i);
    }
    return u;
  }

private:
  const std::uint8_t* p_;
  std::size_t left_;
};

// Whether an object of at least 16 bytes is clear of the writer's time
// offset rule by a wide margin: under 32 bytes, neither time unit bit set
// at +16, or a timestamp at +24 below 2^40.
inline bool clear_of_time_rule(std::span<const std::byte> o) {
  if (o.size() < 32) {
    return true;
  }
  const auto* p = reinterpret_cast<const std::uint8_t*>(o.data());
  const std::uint64_t raw = load_u32(p + 24) | (std::uint64_t{load_u32(p + 28)} << 32);
  return (load_u32(p + 16) & 3u) == 0 || raw < (std::uint64_t{1} << 40);
}

// Whether a writer must accept `o`, an object the cursor made (its size
// field matches its bytes, 16 bytes to write_max_object): the signature
// "LOBJ", a type no row knows (`known_type` false: not a log container,
// no C structure), and clear of the time offset rule, the one refusal left
// for such an object (writer.hpp).
inline bool must_accept_unknown(std::span<const std::byte> o, bool known_type) {
  const auto* p = reinterpret_cast<const std::uint8_t*>(o.data());
  return !known_type && o.size() >= 16 && load_u32(p) == 0x4A424F4Cu && clear_of_time_rule(o);
}

}  // namespace write_input

}  // namespace blfx::fuzz

#endif
