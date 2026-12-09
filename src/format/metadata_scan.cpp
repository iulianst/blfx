// The metadata enumeration (docs/format-notes.md §15).
#include "metadata_scan.hpp"

#include "../bytes/checked.hpp"
#include "../result_util.hpp"
#include "container_cache.hpp"
#include "container_reader.hpp"
#include "object_stream.hpp"
#include "recording_source.hpp"
#include "work_meter.hpp"

#include <blfx/config.hpp>
#include <blfx/endian.hpp>

#include <algorithm>
#include <cstring>
#include <memory>
#include <utility>

namespace blfx::detail {

namespace {

// A document chunk (CAN_and_General §3.21; docs/format-notes.md §12.1): a
// type-65 object of source 2 (+32), its +36 the bytes from it on in the low
// 24 bits and the document's type in the top byte, +40 its text length,
// the text from +48.
constexpr std::uint32_t chunk_type = 65;
constexpr std::uint32_t chunk_source = 2;
constexpr std::size_t chunk_text = 48;
constexpr std::size_t off_source = 32;
constexpr std::size_t off_info = 36;
constexpr std::size_t off_length = 40;
// A document of 2^24 bytes or more cannot state its length in +36.
constexpr std::uint64_t document_limit = std::uint64_t{1} << 24;

// A version-1 object (docs/format-notes.md §15): type 115, header size 32,
// header version 1, object version 1. +22 is the last field read, so an
// object of 24 bytes or more is classified; one under 60 bytes that is the
// first of them means no list.
bool metadata_object(const object& o) noexcept {
  const std::span<const std::byte> b = o.view().bytes();
  return b.size() >= 24 && load_le<std::uint32_t>(b, 12) == metadata_list_type &&
         load_le<std::uint16_t>(b, 4) == std::uint16_t{32} && load_le<std::uint16_t>(b, 6) == std::uint16_t{1} &&
         load_le<std::uint16_t>(b, 22) == std::uint16_t{1};
}

std::uint32_t u32_at(std::span<const std::byte> b, std::size_t at) noexcept {
  return load_le<std::uint32_t>(b, at).value_or(0);
}

error work_bound() {
  return error{errc::too_large, 0, 0, 0, false, "the metadata enumeration's work bound was reached"};
}

// How collecting a document ended.
enum class collected {
  complete,  // the document's bytes are collected: deliver it
  refused,   // not delivered; a type-65 object was passed over, so a leading run goes on after it
  stop,      // not delivered; a leading run stops (the end, another type, a failed step)
};

class scan {
public:
  scan(const metadata_region& region, const reader_options& options, void* context, metadata_visit_fn visit,
       metadata_scan_probe* probe)
      : region_(region),
        recorded_(*region.source),
        meter_(data_bytes(region), probe != nullptr && probe->read_slack ? *probe->read_slack : meter_slack,
               probe != nullptr && probe->inflate_slack ? *probe->inflate_slack : meter_slack,
               probe != nullptr && probe->framed_slack ? *probe->framed_slack : meter_slack),
        metered_(recorded_, meter_),
        context_(context),
        visit_(visit),
        probe_(probe) {
    // Strict reading whatever the caller's recovery mode (no recovery search
    // and no replay), under the caller's caps.
    options_ = options;
    options_.recovery = recovery_mode::strict;
    options_.return_tail_objects = false;
    if (probe != nullptr) {
      if (probe->read_allowance) {
        meter_.set_read_allowance(*probe->read_allowance);
      }
      if (probe->inflate_allowance) {
        meter_.set_inflate_allowance(*probe->inflate_allowance);
      }
    }
  }
  scan(const scan&) = delete;
  scan& operator=(const scan&) = delete;
  ~scan() { report(); }

  result<void> run() {
    metadata_entries entries(region_.tail_objects);
    std::optional<metadata_entry> first = entries.next();
    if (probe_ != nullptr) {
      probe_->entry_mode = first.has_value();
    }
    if (!first) {
      return leading_run();
    }
    for (std::optional<metadata_entry> e = first; e; e = entries.next()) {
      bool go_on = true;
      const collected c = entry(*e);
      if (c == collected::complete) {
        auto delivered = deliver(go_on);  // not when the meter tripped
        if (!delivered) {
          return delivered;
        }
      }
      // The trip, then a source error: one read after a whole document (its
      // lookahead) comes after the document's delivery.
      if (auto checked = after_step(); !checked) {
        return checked;
      }
      if (!go_on) {
        return {};
      }
    }
    return {};
  }

private:
  static std::uint64_t data_bytes(const metadata_region& region) noexcept {
    return region.end > region.header_length ? region.end - region.header_length : 0;
  }

  void report() noexcept {
    if (probe_ == nullptr) {
      return;
    }
    probe_->tripped = meter_.tripped();
    probe_->data_bytes = data_bytes(region_);
    probe_->read = meter_.read();
    probe_->inflated = meter_.inflated();
    probe_->framed = meter_.framed();
    probe_->yielded = meter_.yielded_bytes();
    probe_->header_steps = meter_.header_steps();
    probe_->deliveries = deliveries_;
    probe_->read_allowance_used = meter_.read_allowance();
    probe_->inflate_allowance_used = meter_.inflate_allowance();
  }

  // After every step: the meter's trip first (a refused count surfaces as a
  // container or stream error that would otherwise read as a refused
  // entry), then an error the source reported (told from a property of the
  // file by the recording source, whatever its code).
  result<void> after_step() const {
    if (meter_.tripped()) {
      return fail(work_bound());
    }
    if (recorded_.failures() != 0) {
      return fail(*recorded_.failure());
    }
    return {};
  }

  reader_hooks hooks(bool cached) noexcept { return reader_hooks{&meter_, cached ? &cache_ : nullptr}; }

  // The stream over `containers`: made once, then restarted.
  object_stream& stream_over(container_reader containers) {
    if (stream_) {
      stream_->restart(std::move(containers));
    } else {
      stream_.emplace(std::move(containers), options_);
    }
    return *stream_;
  }

  // The greatest container boundary known to lie on the file's chain at or
  // below `target`: the header's end, the furthest position a reader
  // reached, the cached containers and their successors.
  std::uint64_t known_point(std::uint64_t target) const noexcept {
    std::uint64_t x = region_.header_length;
    const auto consider = [&](std::uint64_t p) {
      if (p <= target && p > x) {
        x = p;
      }
    };
    consider(cache_.furthest());
    for (const container_slot& s : cache_.slots()) {
      if (s.valid) {
        consider(s.key);
        consider(s.successor);
      }
    }
    return x;
  }

  // One entry, checked and framed on its own (docs/format-notes.md §15).
  collected entry(const metadata_entry& e) {
    // Check 1: a data container's offset.
    if (e.container_offset < region_.header_length || e.container_offset >= region_.end) {
      return collected::stop;
    }
    // At or past the chain's known end: no container header lies there.
    if (const auto end = cache_.chain_end(); end && e.container_offset >= *end) {
      return collected::stop;
    }
    // Check 2: a strict walk over container headers lands on it, from the
    // nearest known boundary (none needed for a cached container).
    const bool cached = cache_.find(e.container_offset) != nullptr;
    const std::uint64_t from = cached ? e.container_offset : known_point(e.container_offset);
    auto reader = container_reader::open_region(metered_, from, region_.end, options_, hooks(true));
    if (!reader) {
      return collected::stop;
    }
    if (!cached) {
      auto stop = reader.value().walk_to(e.container_offset);
      if (!stop) {
        return collected::stop;
      }
      // A damaged stop is the chain's end (the reader told the cache).
      if (stop.value().what != walk_stop::kind::landed) {
        return collected::stop;
      }
    }
    // Checks 3 and 4: the payload offset within the container's payload (at
    // its end: the next container's first byte), an object framed exactly
    // there.
    object_stream& s = stream_over(std::move(reader).value());
    auto started = s.start_inside(e.container_offset, e.payload_offset);
    if (!started || !started.value()) {
      return collected::stop;
    }
    auto framed = s.frame();
    if (!framed || !framed.value() || s.framed().stream_offset != e.payload_offset) {
      return collected::stop;
    }
    return collect(s, false);
  }

  // The leading run: one stream from the data region's first object.
  result<void> leading_run() {
    auto reader = container_reader::open_region(metered_, region_.header_length, region_.end, options_, hooks(false));
    if (!reader) {
      return fail(std::move(reader).error());
    }
    object_stream& s = stream_over(std::move(reader).value());
    for (;;) {
      auto framed = s.frame();
      collected c = collected::stop;
      if (framed && framed.value()) {
        c = collect(s, true);
      }
      bool go_on = true;
      if (c == collected::complete) {
        auto delivered = deliver(go_on);  // not when the meter tripped
        if (!delivered) {
          return delivered;
        }
      }
      if (auto checked = after_step(); !checked) {
        return checked;
      }
      if (c == collected::stop || !go_on) {
        return {};
      }
    }
  }

  // Passes over the framed type-65 object when a leading run goes on after
  // it (`pass_over`), then moves past it.
  collected refuse(object_stream& s, bool pass_over, bool taken) {
    if (!pass_over) {
      return collected::stop;  // an entry's stream is not read on
    }
    if (!taken) {
      auto skipped = s.discard();
      if (!skipped) {
        return collected::stop;
      }
    }
    s.release();
    return collected::refused;
  }

  // The chain from the framed object (docs/format-notes.md §15): the first
  // chunk, then while a chunk's +36 (low 24 bits) exceeds its +40, the next
  // object, which must be a chunk too.
  collected collect(object_stream& s, bool pass_over) {
    size_ = 0;
    malformed_ = false;
    std::uint32_t first_info = 0;
    for (bool first = true;; first = false) {
      if (!first) {
        auto framed = s.frame();
        if (!framed || !framed.value()) {
          return collected::stop;
        }
      }
      const framed_object f = s.framed();
      if (f.type != chunk_type) {
        return collected::stop;
      }
      if (f.object_size < chunk_text) {
        return refuse(s, pass_over, false);
      }
      auto head = s.header_bytes();  // min(osz, 40) bytes: +32 is among them
      if (!head) {
        return collected::stop;
      }
      if (u32_at(head.value(), off_source) != chunk_source) {
        return refuse(s, pass_over, false);
      }
      // Every copy out of a payload is counted before it is made.
      if (!meter_.gate_take(f.object_size)) {
        return collected::stop;
      }
      auto taken = s.take();
      if (!taken || meter_.tripped()) {
        return collected::stop;
      }
      const std::span<const std::byte> chunk = taken.value();
      const std::uint32_t info = u32_at(chunk, off_info);
      const std::uint32_t length = u32_at(chunk, off_length);
      // 1 <= t and 48 + t <= osz, compared in 64 bits; the document stays
      // below 2^24 bytes.
      if (length < 1 || std::uint64_t{length} > std::uint64_t{f.object_size} - chunk_text ||
          length >= document_limit - size_) {
        return refuse(s, pass_over, true);
      }
      const std::uint32_t remaining = info & 0x00FFFFFFu;
      const auto type = static_cast<std::uint8_t>(info >> 24);
      if (first) {
        first_info = info;
        type_ = type;
      } else if (std::uint64_t{remaining} + size_ != std::uint64_t{first_info & 0x00FFFFFFu} || type != type_) {
        malformed_ = true;
      }
      type_ = type;
      append(chunk.subspan(chunk_text, length));
      s.release();
      if (remaining <= length) {
        if ((first_info & 0x00FFFFFFu) != size_) {
          malformed_ = true;
        }
        return collected::complete;
      }
    }
  }

  // Appends `bytes` to the document. The buffer grows only as chunks pass
  // their checks, doubling, never past 2^24 bytes; it is kept from one
  // document to the next (at most 16 MiB).
  void append(std::span<const std::byte> bytes) {
    const std::size_t need = size_ + bytes.size();  // below 2^24
    if (need > capacity_) {
      const std::size_t limit = static_cast<std::size_t>(document_limit);
      std::size_t capacity = capacity_ > limit / 2 ? limit : std::max(need, capacity_ * 2);
      capacity = std::max(capacity, need);
      auto fresh = std::make_unique_for_overwrite<std::byte[]>(capacity);
      if (size_ != 0) {
        std::memcpy(fresh.get(), buffer_.get(), size_);
      }
      buffer_ = std::move(fresh);
      capacity_ = capacity;
    }
    std::memcpy(buffer_.get() + size_, bytes.data(), bytes.size());
    size_ = need;
  }

  // Hands the collected document to the visitor, unless the meter tripped
  // (a refused count after its last chunk: not delivered).
  result<void> deliver(bool& go_on) {
    if (meter_.tripped()) {
      return fail(work_bound());
    }
    metadata_document d;
    d.data = std::span<const std::byte>{buffer_.get(), size_};
    d.type = type_;
    d.anomalies = malformed_ ? object_flags::malformed : object_flags::none;
#if BLFX_DEBUG_VIEWS
    // Its own exact-size allocation, freed after the call: a span kept past
    // it is caught by AddressSanitizer.
    auto copy = std::make_unique_for_overwrite<std::byte[]>(size_);
    std::memcpy(copy.get(), buffer_.get(), size_);
    d.data = std::span<const std::byte>{copy.get(), size_};
#endif
    ++deliveries_;
    go_on = visit_(context_, d);
    return {};
  }

  const metadata_region& region_;
  reader_options options_;
  recording_source recorded_;
  work_meter meter_;
  metering_source metered_;
  container_cache cache_;
  std::optional<object_stream> stream_;
  void* context_;
  metadata_visit_fn visit_;
  metadata_scan_probe* probe_;
  std::uint64_t deliveries_ = 0;

  // The document being collected.
  std::unique_ptr<std::byte[]> buffer_;
  std::size_t capacity_ = 0;
  std::size_t size_ = 0;
  std::uint8_t type_ = 0;
  bool malformed_ = false;
};

}  // namespace

std::optional<metadata_entry> metadata_entries::next() noexcept {
  while (entries_.size() < metadata_entry_bytes) {
    if (ended_ || next_object_ >= objects_.size()) {
      ended_ = true;
      return std::nullopt;
    }
    const object& o = objects_[next_object_++];
    if (!metadata_object(o)) {
      continue;
    }
    const std::span<const std::byte> b = o.view().bytes();
    const bool first = !first_seen_;
    first_seen_ = true;
    const std::size_t base = first ? metadata_first_base : metadata_later_base;
    // Compared before anything is subtracted.
    if (b.size() < base) {
      if (first) {
        ended_ = true;  // the first off its form: no list at all
        return std::nullopt;
      }
      continue;  // a later one: no entries, the list goes on
    }
    const std::size_t room = (b.size() - base) / metadata_entry_bytes;
    const std::size_t claimed = load_le<std::uint16_t>(b, metadata_count_field).value_or(0) / metadata_entry_bytes;
    const std::size_t n = std::min(room, claimed);
    entries_ = b.subspan(base, n * metadata_entry_bytes);
  }
  metadata_entry e;
  e.container_offset = load_le<std::uint64_t>(entries_, 0).value_or(0);
  e.payload_offset = load_le<std::uint32_t>(entries_, 8).value_or(0);
  entries_ = entries_.subspan(metadata_entry_bytes);
  return e;
}

bool metadata_list_has_entry(std::span<const object> tail_objects) noexcept {
  return metadata_entries(tail_objects).next().has_value();
}

result<void> scan_metadata(const metadata_region& region, const reader_options& options, void* context,
                           metadata_visit_fn visit, metadata_scan_probe* probe) {
  if (region.source == nullptr || visit == nullptr) {
    return fail(errc::invalid_argument, "no source or no visitor");
  }
  scan s(region, options, context, visit, probe);
  return s.run();
}

}  // namespace blfx::detail
