// The typed-decode framework (docs/format-notes.md §9, §11).
#include "codec_common.hpp"

#include "../api/view_access.hpp"
#include "../bytes/checked.hpp"
#include "../format/object_stream.hpp"
#include "../result_util.hpp"
#include "wide.hpp"

#include <blfx/config.hpp>
#include <blfx/visit.hpp>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace blfx::detail {

namespace {

// [offset, offset + size) of `bytes`, or empty when it does not lie inside.
std::optional<std::span<const std::byte>> slice(std::span<const std::byte> bytes, std::uint64_t offset,
                                                std::uint64_t size) noexcept {
  if (!le_range_fits(bytes.size(), offset, size)) {
    return std::nullopt;
  }
  return bytes.subspan(static_cast<std::size_t>(offset), static_cast<std::size_t>(size));
}

[[noreturn]] void invariant_failed(const char* what) noexcept {
  std::fputs("blfx: internal error: ", stderr);
  std::fputs(what, stderr);
  std::fputc('\n', stderr);
  std::fflush(stderr);
  std::abort();
}

// The rows of a type's variable parts come from blfx's own layout tables,
// never from a file: a length member 2 or 4 bytes wide, counting units of at
// least one byte, and (with `start`, where the fixed part ends) lying inside
// the fixed part. A row breaking that is a bug in blfx, so it aborts instead
// of being reported as a damaged object.
void check_part_rows(std::span<const variable_part_row> rows, std::optional<std::uint64_t> start) noexcept {
  for (const variable_part_row& r : rows) {
    if (r.unit == 0) {
      invariant_failed("a variable part's length unit is 0");
    }
    if (r.length_width != 2 && r.length_width != 4) {
      invariant_failed("a variable part's length member is neither 2 nor 4 bytes wide");
    }
    if (start && std::uint64_t{r.length_disk_offset} + r.length_width > *start) {
      invariant_failed("a variable part's length member lies outside the fixed part");
    }
  }
}

#if BLFX_DEBUG_VIEWS
bool same_header(const object_header& a, const object_header& b) noexcept {
  return a.signature == b.signature && a.header_size == b.header_size && a.header_version == b.header_version &&
         a.object_size == b.object_size && a.object_type_raw == b.object_type_raw && a.flags == b.flags &&
         a.client_index_or_static_size == b.client_index_or_static_size &&
         a.timestamp_status == b.timestamp_status && a.object_version == b.object_version &&
         a.timestamp == b.timestamp && a.original_timestamp == b.original_timestamp;
}
#endif

}  // namespace

result<typed_object> begin_decode(const object_view& view, const type_row& row, object_header& header) {
  const std::uint32_t type = view.type();
  if (type != row.number) {
    return fail(errc::invalid_argument, "a type-" + std::to_string(type) + " object is not decoded as type " +
                                            std::to_string(row.number));
  }
  const std::span<const std::byte> bytes = view.bytes();
  if (bytes.size() < row.header_size) {
    return fail(errc::corrupt_object, "a type-" + std::to_string(type) + " object of " +
                                          std::to_string(bytes.size()) + " bytes is shorter than its " +
                                          std::to_string(row.header_size) + "-byte header (no typed form)");
  }
  // The view holds exactly osz bytes (the reader and from_bytes make sure).
  const auto osz = static_cast<std::uint32_t>(bytes.size());
  typed_object t;
  t.bytes = bytes;
  // Every object_view's header is decode_common_header of the view's own
  // bytes and size (reader::next, the closing tail, from_bytes, and
  // object::view, which keeps its source view's header beside a copy of
  // those bytes): the common header decoded as the object's own version
  // field says. The one exception, the C interface's read of an object of
  // the stream (reader_access::next_for_read), holds its bytes only; it
  // never reaches a typed decode or a C++ caller. When that version is the row's, it is exactly what
  // decode_header_as would return here and is taken as it is; any other
  // version is decoded again as the type's version (docs/format-notes.md §9).
  // A view's header is decoded once, when the view is made; bytes changed
  // under a live view are not supported. Builds that check views
  // (BLFX_DEBUG_VIEWS) decode the header again here and abort when it
  // differs. Either way the header is written once, into the typed
  // struct's own header (`header`).
  const object_header& own = view.header();
  if (own.header_version == row.header_version) {
#if BLFX_DEBUG_VIEWS
    if (!same_header(own, decode_common_header(bytes, osz).header)) {
      invariant_failed("an object view's bytes changed after its header was decoded");
    }
#endif
    header = own;
  } else {
    (void)decode_header_into(header, bytes, osz, row.header_version);
  }
  t.header_size = row.header_size;
  if (header.header_version != row.header_version) {
    t.anomalies = object_flags::header_mismatch;
  }
  // The version-2 header's reserved byte (+21; reserved and to be zero, MOST
  // §3.1.3) has no field in object_header and a typed encode writes it as
  // zero, so a non-zero one is flagged too (docs/format-notes.md §9, §11).
  // The object holds the whole 40-byte header (checked above).
  if (row.header_version == 2 && load_le<std::uint8_t>(bytes, 21).value_or(0) != 0) {
    t.anomalies = object_flags::header_mismatch;
  }
  return t;
}

std::optional<std::span<const std::byte>> member_bytes(const typed_object& object, std::uint64_t offset,
                                                       std::uint64_t size) noexcept {
  return slice(object.bytes, offset, size);
}

std::span<const std::byte> trailing_after(const typed_object& object, std::uint64_t end) noexcept {
  if (end >= object.bytes.size()) {
    return {};
  }
  return object.bytes.subspan(static_cast<std::size_t>(end));
}

result<variable_parts> take_parts(const typed_object& object, std::uint64_t start,
                                  std::span<const std::uint64_t> byte_lengths) {
  variable_parts v;
  if (byte_lengths.size() > max_variable_parts) {
    return fail(errc::invalid_argument, "more variable parts than the framework holds");
  }
  // Checked before any length is looked at: osz - start is never formed
  // with osz below start.
  if (!holds_fixed_part(object, start)) {
    v.anomalies = object_flags::fixed_part_short;
    return v;
  }
  const std::uint64_t osz = object.bytes.size();
  std::uint64_t end = start;
  for (const std::uint64_t length : byte_lengths) {
    const auto next = checked_add(end, length);
    if (!next || *next > osz) {
      return fail(errc::corrupt_object, "the variable parts' lengths run past the object's " + std::to_string(osz) +
                                            " bytes");
    }
    end = *next;
  }
  std::uint64_t at = start;
  for (std::size_t i = 0; i < byte_lengths.size(); ++i) {
    const auto part = slice(object.bytes, at, byte_lengths[i]);
    if (!part) {
      // Not reachable after the sum check above. An internal error, never an
      // error return, so that no later check can hide a broken sum check.
      invariant_failed("a variable part outside the object passed the length check");
    }
    v.parts[i] = *part;
    at += byte_lengths[i];
  }
  v.trailing = trailing_after(object, end);
  return v;
}

namespace {

// Each part's length member as read, times the row's unit. Only called once
// the object holds its whole fixed part, in which every length member lies
// (check_part_rows), so each is present.
std::array<std::uint64_t, max_variable_parts> read_lengths(const typed_object& object,
                                                          std::span<const variable_part_row> rows) noexcept {
  std::array<std::uint64_t, max_variable_parts> lengths{};
  for (std::size_t i = 0; i < rows.size() && i < lengths.size(); ++i) {
    const variable_part_row& r = rows[i];
    const std::optional<std::uint64_t> units =
        r.length_width == 2 ? std::optional<std::uint64_t>{member<std::uint16_t>(object, r.length_disk_offset)}
                            : std::optional<std::uint64_t>{member<std::uint32_t>(object, r.length_disk_offset)};
    // A unit of at most 255 bytes times a count below 2^32 never overflows.
    const auto bytes = units ? checked_mul(*units, r.unit) : std::nullopt;
    if (!bytes) {
      invariant_failed("a variable part's length member inside the fixed part could not be read");
    }
    lengths[i] = *bytes;
  }
  return lengths;
}

}  // namespace

result<variable_parts> take_parts(const typed_object& object, std::uint64_t start,
                                  std::span<const variable_part_row> rows) {
  if (rows.size() > max_variable_parts) {
    return fail(errc::invalid_argument, "more variable parts than the framework holds");
  }
  // Before the object is looked at, so a bad row aborts whatever its size.
  check_part_rows(rows, start);
  if (!holds_fixed_part(object, start)) {
    variable_parts v;
    v.anomalies = object_flags::fixed_part_short;
    return v;
  }
  const auto lengths = read_lengths(object, rows);
  return take_parts(object, start, std::span<const std::uint64_t>{lengths.data(), rows.size()});
}

std::optional<std::array<std::uint64_t, max_variable_parts + 1>> wide_part_bytes(std::span<const std::uint64_t> units,
                                                                                 std::uint64_t width) noexcept {
  std::array<std::uint64_t, max_variable_parts + 1> b{};
  if (units.size() > max_variable_parts) {
    return std::nullopt;
  }
  std::uint64_t sum = 0;
  for (std::size_t i = 0; i < units.size(); ++i) {
    const auto bytes = checked_mul(units[i], width);
    const auto next = bytes ? checked_add(sum, *bytes) : std::nullopt;
    if (!next) {
      return std::nullopt;
    }
    b[i] = *bytes;
    sum = *next;
  }
  b[units.size()] = sum;
  return b;
}

result<variable_parts> take_wide_parts(const typed_object& object, std::uint64_t start,
                                       std::span<const variable_part_row> rows) {
  if (rows.size() > max_variable_parts) {
    return fail(errc::invalid_argument, "more variable parts than the framework holds");
  }
  check_part_rows(rows, start);
  // Checked before any length is looked at: osz - start is never formed
  // with osz below start.
  if (!holds_fixed_part(object, start)) {
    variable_parts v;
    v.anomalies = object_flags::fixed_part_short;
    return v;
  }
  const auto units = read_lengths(object, rows);
  const std::span<const std::uint64_t> counts{units.data(), rows.size()};
  const std::uint64_t room = std::uint64_t{object.bytes.size()} - start;
  // Width 2 first, so that a sum of 0 is width 2; for a sum above 0 at most
  // one width fits, since 2 * sum differs from 4 * sum.
  for (const std::uint64_t width : {std::uint64_t{2}, std::uint64_t{4}}) {
    const auto bytes = wide_part_bytes(counts, width);
    if (!bytes || (*bytes)[rows.size()] != room) {
      continue;
    }
    auto taken = take_parts(object, start, std::span<const std::uint64_t>{bytes->data(), rows.size()});
    if (!taken) {
      return taken;
    }
    variable_parts v = std::move(taken).value();
    v.unit_width = static_cast<int>(width);
    return v;
  }
  return fail(errc::corrupt_object, "the wide-text lengths fit the object's " +
                                        std::to_string(object.bytes.size()) +
                                        " bytes exactly at neither 2 nor 4 bytes per character");
}

result<std::uint64_t> encoded_object_size(std::uint64_t start, std::span<const std::uint64_t> sizes) {
  std::uint64_t total = start;
  for (const std::uint64_t s : sizes) {
    const auto next = checked_add(total, s);
    if (!next || *next > max_encoded_object) {
      return fail(errc::invalid_object, "the object would be larger than 4294967295 bytes, the most its size "
                                        "field holds");
    }
    total = *next;
  }
  if (total > max_encoded_object) {
    return fail(errc::invalid_object, "the object would be larger than 4294967295 bytes, the most its size "
                                      "field holds");
  }
  return total;
}

result<void> check_length_widths(std::span<const variable_part_row> rows, std::span<const part_plan> parts) {
  check_part_rows(rows, std::nullopt);
  for (std::size_t i = 0; i < rows.size() && i < parts.size(); ++i) {
    const variable_part_row& r = rows[i];
    const std::uint64_t limit = r.length_width == 2 ? 0xFFFFu : 0xFFFFFFFFu;
    if (parts[i].units > limit) {
      return fail(errc::invalid_object, "variable part " + std::string(r.name) + " of " +
                                            std::to_string(parts[i].units) + " units does not fit its " +
                                            std::to_string(r.length_width) + "-byte length member");
    }
  }
  return {};
}

result<void> check_output(std::span<const std::byte> out, std::uint64_t size) {
  if (std::uint64_t{out.size()} < size) {
    return fail(errc::invalid_argument, "the output holds " + std::to_string(out.size()) + " bytes, the object " +
                                            std::to_string(size));
  }
  return {};
}

result<void> output_span_error(const std::byte* data, std::size_t given, std::uint64_t size) {
  if (data == nullptr) {
    return fail(errc::invalid_argument, "the output provider gave a span without data for an object of " +
                                            std::to_string(size) + " bytes");
  }
  return fail(errc::invalid_argument, "the output provider gave " + std::to_string(given) + " bytes for an object of " +
                                          std::to_string(size) + " (exactly that many are needed)");
}

void write_header(std::span<std::byte> out, const type_row& row, std::uint32_t type, std::uint32_t size,
                  const object_header& header) noexcept {
  std::fill(out.begin(), out.end(), std::byte{0});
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

void write_parts(std::span<std::byte> out, std::uint64_t start, std::span<const variable_part_row> rows,
                 std::span<const part_plan> parts) noexcept {
  check_part_rows(rows, start);
  std::uint64_t at = start;
  for (std::size_t i = 0; i < rows.size() && i < parts.size(); ++i) {
    const variable_part_row& r = rows[i];
    const part_plan& p = parts[i];
    // check_length_widths() has made sure the count fits the member.
    if (r.length_width == 2) {
      (void)store_le<std::uint16_t>(out, r.length_disk_offset, static_cast<std::uint16_t>(p.units));
    } else {
      (void)store_le<std::uint32_t>(out, r.length_disk_offset, static_cast<std::uint32_t>(p.units));
    }
    // units * width <= the object's size, a u32 (encoded_object_size()).
    const std::uint64_t bytes = p.units * static_cast<std::uint64_t>(p.width);
    if (p.source_width == p.width) {
      put_bytes(out, at, p.source);
    } else {
      if (!le_range_fits(out.size(), at, bytes)) {
        invariant_failed("a converted wide part does not fit the output it was sized for");
      }
      const std::uint64_t written =
          convert_into(wide_units{p.source, p.source_width}, p.width,
                       out.subspan(static_cast<std::size_t>(at), static_cast<std::size_t>(bytes)));
      if (written != p.units) {
        invariant_failed("a wide part converted to another unit count than its plan");
      }
    }
    at += bytes;
  }
}

void put_bytes(std::span<std::byte> out, std::uint64_t offset, std::span<const std::byte> bytes) noexcept {
  if (!le_range_fits(out.size(), offset, bytes.size())) {
    return;
  }
  std::copy(bytes.begin(), bytes.end(), out.begin() + static_cast<std::ptrdiff_t>(offset));
}

void internal_error(const char* what) noexcept { invariant_failed(what); }

const type_row& typed_row_of(object_type type) noexcept {
  const type_row* row = find_type(static_cast<std::uint32_t>(type));
  if (row == nullptr) {
    invariant_failed("a typed struct's type has no row in the type table");
  }
  return *row;
}

object_view opaque_fallback(const object_view& view) {
  const type_row* row = find_type(view.type());
  object_flags flags = view.anomalies() | object_flags::typed_decode_failed;
  if (row != nullptr && row->header_size != 0 && view.bytes().size() < row->header_size) {
    flags = flags | object_flags::typed_unavailable;
  }
  return view_access::with_anomalies(view, flags);
}

}  // namespace blfx::detail
