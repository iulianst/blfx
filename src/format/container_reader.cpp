// The top-level container scan and payload extraction
// (docs/format-notes.md §4, §5).
#include "container_reader.hpp"

#include "../bytes/checked.hpp"
#include "../result_util.hpp"
#include "container_cache.hpp"
#include "work_meter.hpp"
#include "zlib_codec.hpp"

#include <blfx/endian.hpp>

#include <array>
#include <string>
#include <utility>

namespace blfx::detail {

namespace {

constexpr std::uint64_t base_header_size = 16;
constexpr std::uint64_t min_header_length = 144;

// Offsets in a container's 32-byte header: the base header's signature,
// header size, header version, object size and type
// (CAN_and_General §3.1.3), then the container's own fields
// (docs/format-notes.md §4).
constexpr std::uint64_t off_header_size = 4;
constexpr std::uint64_t off_object_size = 8;
constexpr std::uint64_t off_type = 12;
constexpr std::uint64_t off_method = 16;
constexpr std::uint64_t off_declared_length = 24;

// The recovery search reads the file in chunks of this many bytes, each
// overlapping the last by 15 so a header across a chunk edge is still seen.
constexpr std::size_t scan_chunk = 4096;

constexpr std::array<std::byte, 4> lobj{std::byte{'L'}, std::byte{'O'}, std::byte{'B'}, std::byte{'J'}};

bool starts_with_lobj(std::span<const std::byte> bytes) noexcept {
  if (bytes.size() < lobj.size()) {
    return false;
  }
  for (std::size_t i = 0; i < lobj.size(); ++i) {
    if (bytes[i] != lobj[i]) {
      return false;
    }
  }
  return true;
}

bool all_zero(std::span<const std::byte> bytes) noexcept {
  for (const std::byte b : bytes) {
    if (b != std::byte{0}) {
      return false;
    }
  }
  return true;
}

std::string hex(std::uint64_t v) {
  constexpr char digits[] = "0123456789abcdef";
  std::string s;
  do {
    s.insert(s.begin(), digits[v & 0xF]);
    v >>= 4;
  } while (v != 0);
  return "0x" + s;
}

// `declared_length` picks the end_cut message: with nothing declared, the
// stream fills nothing, it is only cut off before its end.
const char* describe(inflate_result r, std::uint32_t declared_length) noexcept {
  switch (r) {
    case inflate_result::ok:
      return "no error";
    case inflate_result::bad_stream:
      return "its zlib stream is damaged";
    case inflate_result::output_overflow:
      return "its zlib stream holds more than the declared length";
    case inflate_result::output_short:
      return "its zlib stream ends before the declared length";
    case inflate_result::end_cut:
      return declared_length == 0 ? "its zlib stream (declared length 0) is cut off before its end"
                                  : "its zlib stream fills the declared length but its end is cut off";
    case inflate_result::nonzero_after_end:
      return "non-zero bytes follow its zlib stream";
    case inflate_result::input_too_long:
      // Not reachable from this reader: the compressed bytes (osz - 32) and
      // the declared length are both 32-bit fields.
      return "its zlib stream is too long";
  }
  return "its zlib stream is damaged";
}

}  // namespace

std::optional<std::uint64_t> pad_end(std::uint64_t end, std::uint32_t osz, std::uint64_t data_end) noexcept {
  const std::uint64_t pad = osz % 4;
  if (end > data_end || data_end - end < pad) {
    return std::nullopt;
  }
  return end + pad;  // <= data_end
}

scratch_buffer::scratch_buffer(scratch_buffer&& other) noexcept
    : data_(std::move(other.data_)),
      capacity_(std::exchange(other.capacity_, 0)),
      size_(std::exchange(other.size_, 0)) {}

scratch_buffer& scratch_buffer::operator=(scratch_buffer&& other) noexcept {
  if (this != &other) {
    data_ = std::move(other.data_);
    capacity_ = std::exchange(other.capacity_, 0);
    size_ = std::exchange(other.size_, 0);
  }
  return *this;
}

std::span<std::byte> scratch_buffer::prepare(std::size_t n) {
  if (capacity_ < n) {
    // The old allocation is freed first, so the two never coexist.
    data_.reset();
    capacity_ = 0;
    size_ = 0;
    data_ = std::make_unique_for_overwrite<std::byte[]>(n);
    capacity_ = n;
  }
  size_ = n;
  return {data_.get(), n};
}

bool is_container_header(std::span<const std::byte> bytes) noexcept {
  if (bytes.size() < base_header_size || !starts_with_lobj(bytes)) {
    return false;
  }
  return load_le<std::uint16_t>(bytes, off_header_size) == std::uint16_t{16} &&
         load_le<std::uint32_t>(bytes, off_type) == container_type;
}

std::uint64_t compressed_cap(std::uint64_t payload_cap) noexcept {
  const auto doubled = checked_mul(payload_cap, 2);
  const auto cap = doubled ? checked_add(*doubled, 1024) : std::nullopt;
  return cap ? *cap : u64_limit;
}

container_reader::container_reader(byte_source& source, std::uint64_t start, std::uint64_t data_end,
                                   const reader_options& options) noexcept
    : source_(&source),
      pos_(start),
      data_end_(data_end),
      payload_cap_(options.max_container_payload),
      recover_(options.recovery == recovery_mode::recover) {}

result<container_reader> container_reader::open(byte_source& source, std::uint32_t header_length,
                                                std::uint64_t data_end, const reader_options& options) {
  if (header_length < min_header_length) {
    return fail(errc::bad_header, "header length " + std::to_string(header_length) + " is below 144", 4);
  }
  if (data_end < header_length || data_end > source.size()) {
    return fail(errc::invalid_argument, "the data end lies outside the file");
  }
  if (data_end >= (std::uint64_t{1} << 63)) {
    return fail(errc::invalid_argument, "the data end is at or beyond 2^63");
  }
  container_reader reader(source, header_length, data_end, options);
  if (header_length > min_header_length) {
    // A longer header is accepted only when a container starts at its end;
    // the observed library read garbage after one (docs/format-notes.md §5).
    // The container may lie past the data end: a valid closing tail right
    // after the header leaves an empty data region (docs/format-notes.md
    // §15). header_length <= data_end <= the source's size. In recovery
    // mode a damaged first container does not refuse the header when the
    // recovery search finds a container at or after its end within the
    // data region: the read starts at the header's end and reports the
    // damage there, as for a damaged first container after a 144-byte
    // header.
    std::array<std::byte, base_header_size> head{};
    bool followed = false;
    if (source.size() - header_length >= base_header_size) {
      auto read = source.read_at(header_length, head);
      if (!read) {
        return fail(std::move(read).error());
      }
      followed = is_container_header(head);
    }
    if (!followed && reader.recover_) {
      auto found = reader.search(header_length);
      if (!found) {
        return fail(std::move(found).error());
      }
      followed = found.value().has_value();
    }
    if (!followed) {
      return fail(errc::bad_header,
                  "header length " + std::to_string(header_length) + " is not followed by a container", 4);
    }
  }
  return reader;
}

result<container_reader> container_reader::open_region(byte_source& source, std::uint64_t start,
                                                       std::uint64_t data_end, const reader_options& options) {
  if (start > data_end || data_end > source.size()) {
    return fail(errc::invalid_argument, "the region lies outside the file");
  }
  if (data_end >= (std::uint64_t{1} << 63)) {
    return fail(errc::invalid_argument, "the data end is at or beyond 2^63");
  }
  return container_reader(source, start, data_end, options);
}

result<container_reader> container_reader::open_region(byte_source& source, std::uint64_t start,
                                                       std::uint64_t data_end, const reader_options& options,
                                                       const reader_hooks& hooks) {
  auto reader = open_region(source, start, data_end, options);
  if (reader) {
    reader.value().hooks_ = hooks;
  }
  return reader;
}

void container_reader::reached() noexcept {
  if (hooks_.cache != nullptr) {
    hooks_.cache->reached(pos_);
  }
}

void container_reader::chain_ends_at(std::uint64_t offset) noexcept {
  if (hooks_.cache != nullptr) {
    hooks_.cache->chain_ends_at(offset);
  }
}

bool container_reader::serve_cached(std::optional<container_info>& out) noexcept {
  if (hooks_.cache == nullptr) {
    return false;
  }
  container_slot* slot = hooks_.cache->find(pos_);
  if (slot == nullptr) {
    return false;
  }
  hooks_.cache->touch(*slot);
  container_info info;
  info.file_offset = slot->key;
  info.object_size = slot->object_size;
  info.method = slot->method;
  info.declared_length = slot->declared_length;
  info.length_mismatch = slot->length_mismatch;
  info.payload = slot->payload.view();
  out = info;
  pos_ = slot->successor;
  reached();
  return true;
}

result<container_reader> container_reader::open_strict_region(byte_source& source, std::uint64_t start,
                                                              std::uint64_t end, const reader_options& options,
                                                              std::uint64_t total_payload_cap) {
  auto reader = open_region(source, start, end, options);
  if (!reader) {
    return reader;
  }
  container_reader& r = reader.value();
  r.recover_ = false;
  r.strict_ = true;
  r.total_cap_ = total_payload_cap;
  return reader;
}

result<walk_stop> container_reader::walk_to(std::uint64_t target) {
  if (target < pos_ || target > data_end_) {
    return fail(errc::invalid_argument, "the walk's target lies outside the region");
  }
  // Each step moves forward by at least 32 bytes (a container's smallest
  // size), so the walk ends; it allocates nothing on its way (an error
  // message only when it fails).
  while (pos_ < target) {
    const std::uint64_t offset = pos_;
    std::array<std::byte, base_header_size> head{};
    if (data_end_ - offset < base_header_size) {
      chain_ends_at(offset);
      return walk_stop{walk_stop::kind::damaged, offset};
    }
    if (hooks_.meter != nullptr) {
      hooks_.meter->header_step();
    }
    auto read = source_->read_at(offset, head);
    if (!read) {
      return fail(std::move(read).error());
    }
    const std::uint32_t osz = load_le<std::uint32_t>(head, off_object_size).value_or(0);
    if (!is_container_header(head) || osz < container_header_size) {
      chain_ends_at(offset);
      return walk_stop{walk_stop::kind::damaged, offset};
    }
    // offset < target <= data end, so neither sum below wraps.
    if (osz > target - offset) {
      return walk_stop{walk_stop::kind::passed, offset};
    }
    if (strict_) {
      // A strict region steps by the size and the pad only; a pad that
      // reaches past the target steps past it.
      if (osz % 4 > target - offset - osz) {
        return walk_stop{walk_stop::kind::passed, offset};
      }
      pos_ = offset + osz + osz % 4;
      reached();
      continue;
    }
    auto next_pos = next_position(offset, osz);
    if (!next_pos) {
      return fail(std::move(next_pos).error());
    }
    if (next_pos.value() > target) {
      return walk_stop{walk_stop::kind::passed, offset};
    }
    pos_ = next_pos.value();
    reached();
  }
  return walk_stop{walk_stop::kind::landed, target};
}

void container_reader::watch_boundary(std::uint64_t target) noexcept {
  watched_ = target;
  step_to(pos_);
}

void container_reader::boundary_decided(bool landed) noexcept {
  if (watched_ == 0) {
    return;
  }
  if (landed) {
    data_end_ = watched_;  // ahead of the position: no step reached it yet
  }
  watched_ = 0;
}

void container_reader::step_to(std::uint64_t to) noexcept {
  pos_ = to;
  if (watched_ != 0 && pos_ == watched_) {
    boundary_ = walk_stop{walk_stop::kind::landed, watched_};
    boundary_decided(true);
  }
}

void container_reader::miss(walk_stop::kind what, std::uint64_t offset) noexcept {
  if (watched_ != 0) {
    boundary_ = walk_stop{what, offset};
    watched_ = 0;
  }
}

bool container_reader::extend_to(std::uint64_t end) noexcept {
  // pos_ is at the data end only after a container's step landed there (in
  // recovery mode possibly one whose payload failed, which a scan of the
  // larger region steps over the same way); an error that ends the scan
  // leaves pos_ elsewhere.
  if (pos_ != data_end_ || end <= data_end_ || end > source_->size() || end >= (std::uint64_t{1} << 63)) {
    return false;
  }
  data_end_ = end;
  done_ = false;  // set by the clean end at the old data end
  return true;
}

result<bool> container_reader::signature_at(std::uint64_t offset) {
  if (offset > data_end_ || data_end_ - offset < lobj.size()) {
    return false;
  }
  std::array<std::byte, 4> sig{};
  auto read = source_->read_at(offset, sig);
  if (!read) {
    return fail(std::move(read).error());
  }
  return starts_with_lobj(sig);
}

result<std::uint64_t> container_reader::next_position(std::uint64_t offset, std::uint32_t osz) {
  // offset + osz <= data end was checked, so this sum does not wrap.
  const std::uint64_t end = offset + osz;
  const auto padded_end = pad_end(end, osz, data_end_);
  if (strict_) {
    // A strict region: the pad must be there, and the next container starts
    // right after it, whatever the bytes there hold (next() checks them).
    if (!padded_end) {
      return fail(errc::corrupt_container,
                  "the pad of the container at " + hex(offset) + " runs past the region's end", offset);
    }
    return *padded_end;
  }
  if (!padded_end) {
    // The pad reaches past the data end: missing (a file whose writer never
    // closed it) or partly written. The bytes left are this container's pad,
    // whatever they hold, and the sequence ends there: the all-zero test is
    // only for bytes that are not this container's pad (docs/format-notes.md §4).
    return data_end_;
  }
  const std::uint64_t padded = *padded_end;
  if (padded == data_end_ || padded == end) {
    return padded;  // ends the sequence exactly, whatever the pad holds; or no pad
  }
  if (watched_ != 0 && (padded == watched_ || end == watched_)) {
    // A container header starts at the watched target, so "LOBJ" lies there
    // and at none of the three bytes after it: what the reads below find.
    return watched_;
  }
  auto at_padded = signature_at(padded);
  if (!at_padded) {
    return fail(std::move(at_padded).error());
  }
  if (at_padded.value()) {
    return padded;
  }
  auto at_end = signature_at(end);
  if (!at_end) {
    return fail(std::move(at_end).error());
  }
  return at_end.value() ? end : padded;  // a missing pad between containers
}

result<std::optional<std::uint64_t>> container_reader::search(std::uint64_t from) {
  std::uint64_t q = from;
  // Each window examines the positions from q to its last full 16 bytes, and
  // the next window starts right after the last of them (overlapping the old
  // one by 15 bytes), so the search moves strictly forward and, without a
  // throw, examines every position once. A search that resumes inside the
  // window kept from the last call reads nothing again. A retry after a
  // throw examines positions again but counts none twice (count_positions).
  while (q <= data_end_ && data_end_ - q >= base_header_size) {
    std::span<const std::byte> window = scan_.view();
    const bool inside = !window.empty() && q >= window_start_ && q - window_start_ <= window.size() &&
                        window.size() - (q - window_start_) >= base_header_size;
    if (!inside) {
      const std::uint64_t left = data_end_ - q;
      const std::size_t n = left < scan_chunk ? static_cast<std::size_t>(left) : scan_chunk;
      // Allocated once, at the full chunk size. The window stays empty until
      // the read has filled it: a read that fails or throws (an allocation
      // failure, or a caller's source) leaves no window, so a later search
      // never scans bytes that were not read from window_start_.
      const std::span<std::byte> into = scan_.prepare(scan_chunk).first(n);
      scan_.prepare(0);  // no window; prepare(0) never allocates, so `into` stays valid
      auto read = source_->read_at(q, into);
      if (!read) {
        return fail(std::move(read).error());
      }
      window_start_ = q;
      window = scan_.prepare(n);  // the n bytes just read; within capacity, never allocates
    }
    const auto first = static_cast<std::size_t>(q - window_start_);
    const std::size_t last = window.size() - static_cast<std::size_t>(base_header_size);
    for (std::size_t i = first; i <= last; ++i) {
      if (is_container_header(window.subspan(i))) {
        // The header's own position is counted by the next() that reads it.
        count_positions(window_start_ + first, window_start_ + i);
        return std::optional<std::uint64_t>{window_start_ + i};
      }
    }
    count_positions(window_start_ + first, window_start_ + last + 1);
    q = window_start_ + last + 1;
  }
  return std::optional<std::uint64_t>{};
}

void container_reader::count_positions(std::uint64_t from, std::uint64_t to) noexcept {
  // Positions only grow across the scan, so a position below counted_to_
  // that is examined again was counted before a throw (a retry examines it
  // again); a retry's range can start below the mark and end above it.
  const std::uint64_t lo = from > counted_to_ ? from : counted_to_;
  if (to > lo) {
    positions_ += to - lo;
    counted_to_ = to;
  }
}

result<void> container_reader::extract(std::uint64_t offset, std::uint32_t osz, std::uint16_t method,
                                       std::uint32_t declared_length, scratch_buffer& payload,
                                       scratch_buffer& compressed_buffer) {
  // osz >= 32 was checked.
  const std::uint64_t data_bytes = std::uint64_t{osz} - container_header_size;
  const std::uint64_t data_offset = offset + container_header_size;
  if (strict_) {
    // What this container yields, whatever +24 declares for a stored one;
    // compared with what is left of the total, never subtracted from it
    // first (yielded_ <= total_cap_ holds).
    const std::uint64_t yields = method == method_stored ? data_bytes : std::uint64_t{declared_length};
    if (yields > total_cap_ - yielded_) {
      return fail(errc::corrupt_container,
                  "the region's containers yield more than " + std::to_string(total_cap_) + " payload bytes",
                  offset);
    }
  }
  if (method == method_stored) {
    if (data_bytes > payload_cap_) {
      return fail(errc::corrupt_container,
                  "stored container of " + std::to_string(data_bytes) + " bytes is above the payload cap of " +
                      std::to_string(payload_cap_),
                  offset);
    }
    auto read = source_->read_at(data_offset, payload.prepare(static_cast<std::size_t>(data_bytes)));
    if (read && strict_) {
      yielded_ += data_bytes;
    }
    return read;
  }
  if (method != method_zlib) {
    return fail(errc::unsupported_compression,
                "container compression method " + std::to_string(method) + " is not supported", offset);
  }
  if (data_bytes > compressed_cap(payload_cap_)) {
    return fail(errc::corrupt_container,
                "compressed container of " + std::to_string(data_bytes) + " bytes is above the compressed cap",
                offset);
  }
  if (declared_length > payload_cap_) {
    return fail(errc::corrupt_container,
                "container declares " + std::to_string(declared_length) + " bytes, above the payload cap of " +
                    std::to_string(payload_cap_),
                offset);
  }
  const std::span<std::byte> compressed = compressed_buffer.prepare(static_cast<std::size_t>(data_bytes));
  auto read = source_->read_at(data_offset, compressed);
  if (!read) {
    return read;
  }
  // An enumeration's meter counts the most this inflation may write, before
  // it runs, whether it then succeeds or fails (work_meter.hpp).
  if (hooks_.meter != nullptr && !hooks_.meter->count_inflate(declared_length)) {
    return fail(errc::too_large, "the enumeration's work bound was reached", offset);
  }
  const inflate_result r = inflate_exact(compressed, payload.prepare(declared_length));
  if (r != inflate_result::ok) {
    return fail(errc::corrupt_container, std::string("container at ") + hex(offset) + ": " + describe(r, declared_length), offset);
  }
  if (strict_) {
    yielded_ += declared_length;
  }
  return {};
}

result<std::optional<container_info>> container_reader::next() {
  if (done_) {
    return std::optional<container_info>{};
  }
  if (std::optional<container_info> cached; serve_cached(cached)) {
    return cached;
  }
  const std::uint64_t offset = pos_;

  // A base header, or the end of the sequence (docs/format-notes.md §4).
  // Every error below is built (which allocates) before the state it reports
  // is committed (done_, pos_), so an allocation failure while building it
  // leaves the reader as it was: a retry reports the same event, never a
  // later one or a clean end.
  if (offset > data_end_) {
    auto err = fail(errc::truncated, "the container sequence runs past the data end", offset);
    done_ = true;
    return err;
  }
  const std::uint64_t left = data_end_ - offset;
  if (left == 0) {
    done_ = true;
    return std::optional<container_info>{};
  }
  count_positions(offset, offset + 1);
  std::array<std::byte, container_header_size> head{};
  if (left < base_header_size) {
    // Too short for a container: stray padding when all zero, else a cut file.
    const std::span<std::byte> tail{head.data(), static_cast<std::size_t>(left)};
    auto read = source_->read_at(offset, tail);
    if (!read) {
      done_ = true;
      return fail(std::move(read).error());
    }
    if (all_zero(tail) && !strict_) {
      done_ = true;
      return std::optional<container_info>{};
    }
    if (strict_) {
      auto err = fail(errc::corrupt_container,
                      std::to_string(left) + " bytes after the last container of the region, too few for one", offset);
      done_ = true;
      chain_ends_at(offset);
      return err;
    }
    auto err = fail(errc::truncated, std::to_string(left) + " non-zero bytes after the last container", offset);
    done_ = true;
    chain_ends_at(offset);
    return err;
  }
  if (hooks_.meter != nullptr) {
    hooks_.meter->header_step();
  }
  auto read = source_->read_at(offset, std::span<std::byte>{head.data(), base_header_size});
  if (!read) {
    done_ = true;
    return fail(std::move(read).error());
  }

  // A container header with a usable size. A damaged header
  // is resynchronised from the next byte on in recovery mode.
  const std::uint32_t osz = load_le<std::uint32_t>(head, off_object_size).value_or(0);
  if (!is_container_header(head) || osz < container_header_size) {
    miss(walk_stop::kind::damaged, offset);
    auto err = fail(errc::corrupt_container,
                    is_container_header(head) ? "container size " + std::to_string(osz) + " is below 32"
                                              : "no container header at " + hex(offset),
                    offset);
    if (recover_) {
      auto found = search(offset + 1);
      if (!found) {
        done_ = true;
        return fail(std::move(found).error());
      }
      if (const auto& at = found.value()) {
        pos_ = *at;
      } else {
        done_ = true;
      }
    } else {
      done_ = true;
      chain_ends_at(offset);
    }
    return err;
  }
  if (watched_ != 0 && osz > watched_ - offset) {  // the watched target is above the position
    miss(walk_stop::kind::passed, offset);
  }
  if (osz > left) {
    // A container cut by the end of the file, or a size that is wrong. In
    // recovery mode a later container means the size was wrong.
    if (recover_) {
      auto found = search(offset + 1);
      if (!found) {
        done_ = true;
        return fail(std::move(found).error());
      }
      if (const auto& at = found.value()) {
        auto err = fail(errc::corrupt_container,
                        "container size " + std::to_string(osz) + " runs past the data end", offset);
        pos_ = *at;
        return err;
      }
    }
    auto err = fail(errc::truncated, "container of " + std::to_string(osz) + " bytes is cut by the data end", offset);
    done_ = true;
    chain_ends_at(offset);
    return err;
  }
  read = source_->read_at(offset + base_header_size,
                          std::span<std::byte>{head.data() + base_header_size, base_header_size});
  if (!read) {
    done_ = true;
    return fail(std::move(read).error());
  }
  const std::uint16_t method = load_le<std::uint16_t>(head, off_method).value_or(0);
  const std::uint32_t declared_length = load_le<std::uint32_t>(head, off_declared_length).value_or(0);

  // Where the next container starts, found first so that a payload that
  // fails can be stepped over.
  auto next_pos = next_position(offset, osz);
  if (!next_pos) {
    done_ = true;
    return fail(std::move(next_pos).error());
  }

  if (watched_ != 0 && next_pos.value() > watched_) {
    miss(walk_stop::kind::passed, offset);
  }

  // The payload: into the cache's least recently used slot, invalidated
  // first and made valid only once the payload is whole, else into this
  // reader's own buffer.
  container_slot* slot = hooks_.cache != nullptr ? &hooks_.cache->take_for_fill() : nullptr;
  auto extracted = slot != nullptr ? extract(offset, osz, method, declared_length, slot->payload,
                                             hooks_.cache->compressed())
                                   : extract(offset, osz, method, declared_length, payload_, compressed_);
  if (!extracted) {
    const errc code = extracted.error().code;
    // A container that frames correctly but whose payload fails is stepped
    // over by its size in recovery mode: inflated once, never searched.
    if (recover_ && (code == errc::corrupt_container || code == errc::unsupported_compression)) {
      step_to(next_pos.value());
    } else {
      done_ = true;
    }
    return fail(std::move(extracted).error());
  }
  step_to(next_pos.value());

  container_info info;
  info.file_offset = offset;
  info.object_size = osz;
  info.method = method;
  info.declared_length = declared_length;
  // The payload buffer was filled in full by the read or the inflate that
  // succeeded.
  info.payload = slot != nullptr ? slot->payload.view() : payload_.view();
  info.length_mismatch = method == method_stored && std::uint64_t{declared_length} != info.payload.size();
  if (slot != nullptr) {
    slot->key = offset;
    slot->object_size = osz;
    slot->method = method;
    slot->declared_length = declared_length;
    slot->length_mismatch = info.length_mismatch;
    slot->successor = pos_;
    slot->valid = true;
    hooks_.cache->touch(*slot);
  }
  if (hooks_.meter != nullptr) {
    hooks_.meter->yielded(info.payload.size());
  }
  reached();
  return std::optional<container_info>{info};
}

}  // namespace blfx::detail
