// The typed-decode framework (internal): what every typed struct's decode(),
// encoded_size(), encode_to() and encode_with() are built from (docs/format-notes.md §9,
// §11).
//
// Decoding never reads a byte at or past the object's size (osz). A member
// lying wholly inside the object is present; one lying wholly or partly
// past osz is absent. Variable parts are taken only when the object holds
// its whole fixed part; their lengths are summed in 64 bits and checked
// against osz before any part is sliced. Bytes past the last present member
// (fixed-size types: tail padding included) or past the last part
// (variable-length types) are the object's trailing bytes, kept for the
// re-encode.
#ifndef BLFX_SRC_TYPES_CODEC_COMMON_HPP
#define BLFX_SRC_TYPES_CODEC_COMMON_HPP

#include "../api/writer_output.hpp"
#include "../internal_error.hpp"
#include "layout.hpp"
#include "type_table.hpp"

#include <blfx/endian.hpp>
#include <blfx/error.hpp>
#include <blfx/object.hpp>
#include <blfx/object_header.hpp>
#include <blfx/object_type.hpp>
#include <blfx/options.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

// On the decode and the encode of the types logs are full of: everything
// they call is inlined into them. A typed struct's codec is a dozen small
// steps (plan, request, header, members), and called one by one on an object
// of 48 bytes they cost more than what they do; in one function the compiler
// also decides most of their size checks, the rows being constants. Only
// where the code it adds is worth it: the other types keep the calls.
#if defined(__GNUC__) || defined(__clang__)
#define BLFX_CODEC_FLATTEN [[gnu::flatten]]
#elif defined(_MSC_VER) && _MSC_VER >= 1935
#define BLFX_CODEC_FLATTEN [[msvc::flatten]]
#else
#define BLFX_CODEC_FLATTEN
#endif
// Kept out of such a function: the steps of an object fewer writes make,
// whose registers and stack the others would pay for. Flattening stops at it,
// so it needs BLFX_CODEC_FLATTEN of its own (before this one: an attribute
// comes first, and MSVC ignores it here otherwise) for its steps not to be
// called one by one.
#if defined(__GNUC__) || defined(__clang__)
#define BLFX_CODEC_RARE [[gnu::noinline]]
#elif defined(_MSC_VER)
#define BLFX_CODEC_RARE __declspec(noinline)
#else
#define BLFX_CODEC_RARE
#endif

namespace blfx::detail {

inline constexpr std::uint64_t max_encoded_object = 0xFFFFFFFFu;  // osz is 32 bits
inline constexpr std::size_t max_variable_parts = 4;

// An object as the typed layer sees it: its osz bytes. Its header, decoded
// with the header its type's objects carry, is written by begin_decode()
// straight into the typed struct's own header.
struct typed_object {
  std::span<const std::byte> bytes;
  std::uint32_t header_size = 0;  // the type's header: 32 or 40
  object_flags anomalies = object_flags::none;  // header_mismatch
};

// The first step of a typed decode by `row`: errc::invalid_argument when the
// view's type is not row.number, errc::corrupt_object when the object is
// shorter than the type's header (it has no typed form: blfx::visit() passes
// it on opaque, flagged typed_unavailable). Otherwise `header` is assigned
// the header decoded as row.header_version names (on an error it is left
// as it was), and the result flags header_mismatch when the object's own
// header version differs or, for a version-2 header, its reserved byte
// (+21) is not zero (a typed encode writes it as zero).
[[nodiscard]] result<typed_object> begin_decode(const object_view& view, const type_row& row,
                                                object_header& header);

// The member of type T at `offset`, or empty unless all sizeof(T) bytes lie
// inside the object.
template <le_value T>
[[nodiscard]] std::optional<T> member(const typed_object& object, std::uint64_t offset) noexcept {
  if (!le_range_fits(object.bytes.size(), offset, sizeof(T))) {
    return std::nullopt;
  }
  return load_le<T>(object.bytes, offset);
}

// The `size` bytes at `offset`, or empty unless they all lie inside the object.
[[nodiscard]] std::optional<std::span<const std::byte>> member_bytes(const typed_object& object, std::uint64_t offset,
                                                                     std::uint64_t size) noexcept;

// The bytes from `end` to osz (empty when the object ends at or before `end`).
[[nodiscard]] std::span<const std::byte> trailing_after(const typed_object& object, std::uint64_t end) noexcept;

// The variable parts of an object, in disk order.
struct variable_parts {
  std::array<std::optional<std::span<const std::byte>>, max_variable_parts> parts{};
  std::span<const std::byte> trailing;  // past the last part
  object_flags anomalies = object_flags::none;  // fixed_part_short
  int unit_width = 1;  // bytes per length unit: 1, or the wide text's 2 or 4
};

// True when the object holds its whole fixed part, which ends at `start`.
[[nodiscard]] constexpr bool holds_fixed_part(const typed_object& object, std::uint64_t start) noexcept {
  return object.bytes.size() >= start;
}

// The parts after a fixed part ending at `start`, of the byte lengths given.
// An object shorter than its fixed part gives every part absent and
// fixed_part_short, without looking at the lengths. Otherwise start plus
// the lengths (summed in 64 bits) must not pass osz, else
// errc::corrupt_object; what is left after the last part is trailing.
[[nodiscard]] result<variable_parts> take_parts(const typed_object& object, std::uint64_t start,
                                                std::span<const std::uint64_t> byte_lengths);

// The same, with each part's length read from its length member (`rows`;
// one in units of `unit` bytes is multiplied out in 64 bits). The rows are
// blfx's own: a row whose length member is not 2 or 4 bytes wide, counts
// units of 0 bytes or lies outside the fixed part aborts the process (an
// internal error, checked before the object is looked at).
[[nodiscard]] result<variable_parts> take_parts(const typed_object& object, std::uint64_t start,
                                                std::span<const variable_part_row> rows);

// The same for wide-text parts (docs/format-notes.md §14), whose 4-byte
// length members count code units of a width the object's size decides: an
// object shorter than its fixed part gives every part absent and
// fixed_part_short, without looking at the lengths; otherwise the width w
// is 2 when the parts' bytes, w times each length (products and sum in 64
// bits), end exactly at osz, else 4 when they do (a sum of 0 is width 2),
// else errc::corrupt_object. There are never trailing bytes. unit_width
// says the width found.
[[nodiscard]] result<variable_parts> take_wide_parts(const typed_object& object, std::uint64_t start,
                                                     std::span<const variable_part_row> rows);

// The bytes `units` code units of `width` bytes each take, and their sum
// (the last element), in 64 bits: empty when a product or the sum does not
// fit 64 bits (it never does for 4-byte lengths, but nothing relies on it).
[[nodiscard]] std::optional<std::array<std::uint64_t, max_variable_parts + 1>> wide_part_bytes(
    std::span<const std::uint64_t> units, std::uint64_t width) noexcept;

// What a typed encode writes for one variable part: its source bytes (units
// of source_width bytes; 1 for a byte part), the width written (1 for a byte
// part, else 2 or 4) and the number of units written, which the length
// member holds (a byte part: its size; a wide part: its units converted to
// the width written). The part takes units * width bytes.
struct part_plan {
  std::span<const std::byte> source;
  int source_width = 1;
  int width = 1;
  std::uint64_t units = 0;
};

// How the steps of an encode refuse: `refusal`, a success until then, gets
// the error, and the step returns false. An encode makes one result and
// returns it; a result for each step (an error holds a string) cost more on
// a small object than writing its bytes.
inline bool refuse(result<void>& refusal, result<void> why) {
  refusal = std::move(why);
  return false;
}
// Errors for refuse(), made in codec_common.cpp: built where an encode is
// made in one function (BLFX_CODEC_FLATTEN), each message brings its strings'
// code and stack into it, and MSVC then gave a CAN FD object's encode a
// frame of more than a page, touched and checked on every call. The message
// is `why`, or `before`, the value, `after`.
[[nodiscard]] result<void> encode_error(errc code, std::string_view why);
[[nodiscard]] result<void> encode_error(errc code, std::string_view before, int value, std::string_view after);
[[nodiscard]] result<void> encode_error(errc code, std::string_view before, std::uint64_t value,
                                        std::string_view after);

// encoded_object_size() without a result: empty when it passes 2^32 - 1.
[[nodiscard]] constexpr std::optional<std::uint64_t> sum_object_size(std::uint64_t start,
                                                                     std::span<const std::uint64_t> sizes) noexcept {
  std::uint64_t total = start;
  if (total > max_encoded_object) {
    return std::nullopt;
  }
  for (const std::uint64_t s : sizes) {
    if (s > max_encoded_object - total) {  // total <= max_encoded_object here
      return std::nullopt;
    }
    total += s;
  }
  return total;
}
// The same for a start followed by one size (the trailing bytes).
[[nodiscard]] constexpr std::optional<std::uint64_t> sum_object_size(std::uint64_t start, std::uint64_t one) noexcept {
  if (start > max_encoded_object || one > max_encoded_object - start) {
    return std::nullopt;
  }
  return start + one;
}
// The error encoded_object_size() gives then.
[[nodiscard]] result<void> object_size_error();

// The size of an object whose fixed part ends at `start`, followed by parts
// of these byte sizes (trailing bytes included as one more size), summed in
// 64 bits: errc::invalid_object when it passes 2^32 - 1, the largest size
// an object's size field holds.
[[nodiscard]] result<std::uint64_t> encoded_object_size(std::uint64_t start, std::span<const std::uint64_t> sizes);

// errc::invalid_object unless each part's unit count fits its length
// member's width (2 bytes: 65535; 4 bytes: 2^32 - 1). A row of width other
// than 2 or 4, or of unit 0, aborts (internal error).
[[nodiscard]] result<void> check_length_widths(std::span<const variable_part_row> rows,
                                               std::span<const part_plan> parts);
// Whether check_length_widths() succeeds, for rows checked at compile time
// (variable_rows_ok: widths 2 and 4, unit 1).
[[nodiscard]] constexpr bool length_widths_fit(std::span<const variable_part_row> rows,
                                               std::span<const part_plan> parts) noexcept {
  for (std::size_t i = 0; i < rows.size() && i < parts.size(); ++i) {
    if (parts[i].units > (rows[i].length_width == 2 ? 0xFFFFu : 0xFFFFFFFFu)) {
      return false;
    }
  }
  return true;
}

// errc::invalid_argument: `out` holds `held` bytes, fewer than `size`.
[[nodiscard]] result<void> output_room_error(std::size_t held, std::uint64_t size);

// errc::invalid_argument: a provider gave a span of `given` bytes at
// `data` for an object of `size`.
[[nodiscard]] result<void> output_span_error(const std::byte* data, std::size_t given, std::uint64_t size);

// encode_with()'s one request and the encode: `emit(out, refusal)` run on
// the span output.request(size) gives. `refusal` gets the request's error,
// unchanged; errc::invalid_argument, nothing encoded, for a span of any size
// but exactly `size` bytes or one without data. An exception from the
// provider propagates. From blfx's own writer the room in its container is
// taken without that request and not zeroed (writer_output.hpp), so `emit`
// must write every one of the `size` bytes when it succeeds; when it
// refuses, the room is zeroed, as the writer hands it to any other type. A
// build with assertions fills the room with 0xCD first, so that a byte
// `emit` leaves out shows in the object whatever the container held.
template <class Emit>
inline void encode_into_output(const output_provider& output, std::uint64_t size, result<void>& refusal,
                               Emit&& emit) {
  if (writer_output* const writer = ask_writer_room(output, size); writer != nullptr) {
    const std::span<std::byte> room{writer->at, static_cast<std::size_t>(size)};  // size <= writer->room
#ifndef NDEBUG
    std::fill(room.begin(), room.end(), std::byte{0xCD});
#endif
    if (!emit(room, refusal)) {
      std::fill(room.begin(), room.end(), std::byte{0});
    }
    writer->taken = room.size();
    return;
  }
  auto granted = output.request(size);
  if (!granted) {
    refusal = error_result<void>(std::move(granted).error());
    return;
  }
  const std::span<std::byte> given = std::move(granted).value_or(std::span<std::byte>{});
  if (std::uint64_t{given.size()} != size || given.data() == nullptr) {
    refusal = output_span_error(given.data(), given.size(), size);
    return;
  }
  (void)emit(given, refusal);
}

// The first Size bytes of the room `writer` offers, now asked for and taken:
// for a codec that found them with writer_room_for(), builds an object of a
// size known at compile time, and cannot refuse or throw from here on. It
// must write every byte of them (see encode_into_output(), whose 0xCD fill
// this repeats).
template <std::size_t Size>
[[nodiscard]] inline std::span<std::byte> take_writer_room(writer_output& writer) noexcept {
  const std::span<std::byte> room{writer.at, Size};  // Size <= writer.room (writer_room_for())
#ifndef NDEBUG
  std::fill(room.begin(), room.end(), std::byte{0xCD});
#endif
  writer.asked = true;
  writer.taken = Size;
  return room;
}

// The stores of write_header(), into an `out` already zeroed. Inline, so that
// a caller with a constant row and an `out` of constant size has each store's
// size check decided at compile time.
inline void store_header(std::span<std::byte> out, const type_row& row, std::uint32_t type, std::uint32_t size,
                         const object_header& header) noexcept {
  // Every store lies inside the row's header, which `out` holds; a store
  // that did not fit would write nothing.
  (void)store_le<std::uint32_t>(out, 0, 0x4A424F4Cu);  // "LOBJ"
  (void)store_le<std::uint16_t>(out, 4, row.header_size);
  (void)store_le<std::uint16_t>(out, 6, row.header_version);
  (void)store_le<std::uint32_t>(out, 8, size);
  (void)store_le<std::uint32_t>(out, 12, type);
  (void)store_le<std::uint32_t>(out, 16, header.flags);
  if (row.header_version == 2) {
    (void)store_le<std::uint8_t>(out, 20, header.timestamp_status);
  } else {
    (void)store_le<std::uint16_t>(out, 20, header.client_index_or_static_size);
  }
  (void)store_le<std::uint16_t>(out, 22, header.object_version);
  (void)store_le<std::uint64_t>(out, 24, header.timestamp);
  if (row.header_version == 2) {
    (void)store_le<std::uint64_t>(out, 32, header.original_timestamp.value_or(0));
  }
}

// Writes the header of an object of `size` bytes and type `type` at the
// front of `out` (which holds at least row.header_size bytes): the base
// header with row's header size and version, then the flags, the client
// index (version 3: the static size), the object version and the
// timestamp; for version 2 the timestamp status and the original timestamp
// (zero when empty) instead of the client index. Zeroes `out` first, so
// gaps and pointer slots are zero.
void write_header(std::span<std::byte> out, const type_row& row, std::uint32_t type, std::uint32_t size,
                  const object_header& header) noexcept;

// Writes each part's length member (the plan's unit count, never the
// struct's length member) and the parts back to back from `start`: a part
// written at its own width is copied as it is, one at another width is
// converted (wide.hpp). `out` must hold start plus every part (checked by
// the caller). The rows are checked as take_parts() checks them, and a
// conversion that gives another count than its plan aborts (internal
// errors).
void write_parts(std::span<std::byte> out, std::uint64_t start, std::span<const variable_part_row> rows,
                 std::span<const part_plan> parts) noexcept;

// The type table's row of a type blfx has a typed struct for. The table is
// a run-time span, so a type without a row is an internal error that stops
// the process.
[[nodiscard]] const type_row& typed_row_of(object_type type) noexcept;

// Copies `bytes` to `out` at `offset` (inside `out`, checked by the caller).
void put_bytes(std::span<std::byte> out, std::uint64_t offset, std::span<const std::byte> bytes) noexcept;

}  // namespace blfx::detail

#endif
