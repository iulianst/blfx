// The seek index of a closing tail (docs/format-notes.md §15, §16).
#include "seek_index.hpp"

#include "container_reader.hpp"

#include "../bytes/checked.hpp"
#include "../result_util.hpp"
#include "../types/seek_key.hpp"

#include <blfx/endian.hpp>

#include <algorithm>
#include <atomic>
#include <utility>

namespace blfx::detail {

namespace {

constexpr std::uint32_t index_object_type = 115;
constexpr std::uint64_t index_min_size = index_header_size + index_prefix_size;  // 56
constexpr std::uint64_t ns_per_10us = 10000;

std::atomic<std::uint64_t> index_steps{0};

void step() noexcept { index_steps.fetch_add(1, std::memory_order_relaxed); }

// An error the source reported is returned (`source_failed`: the watched
// source failed a read during the check, whatever the error's code, so a
// source's errc::truncated too); any other failure while an entry is
// checked only means the entry is not valid.
template <class T>
result<std::optional<T>> reject(error e, bool source_failed) {
  if (source_failed || e.code == errc::io_error) {
    return fail(std::move(e));
  }
  return std::optional<T>{};
}

}  // namespace

std::uint64_t index_step_count() noexcept { return index_steps.load(std::memory_order_relaxed); }

std::optional<std::span<const std::byte>> index_entry_bytes(std::span<const std::byte> object) noexcept {
  // Checked before anything is subtracted: an object of 32 to 55 bytes has no
  // whole prefix.
  if (object.size() < index_min_size) {
    return std::nullopt;
  }
  const auto type = load_le<std::uint32_t>(object, 12);
  const auto header_size = load_le<std::uint16_t>(object, 4);
  const auto header_version = load_le<std::uint16_t>(object, 6);
  const auto object_version = load_le<std::uint16_t>(object, 22);
  if (type != index_object_type || header_size != index_header_size || header_version != 1 || object_version != 0) {
    return std::nullopt;
  }
  const std::uint64_t entry_bytes = std::uint64_t{object.size()} - index_min_size;
  if (entry_bytes % index_entry_size != 0) {
    return std::nullopt;
  }
  const std::uint64_t n = entry_bytes / index_entry_size;
  // The prefix (from +32): bytes 14..15 hold 8 + 24n, 16..17 hold 8, 18..19
  // hold 24 (docs/format-notes.md §15). n is below 2^32, so 8 + 24n fits 64
  // bits and is compared whole with the 16-bit field.
  const auto length = load_le<std::uint16_t>(object, index_header_size + 14);
  const auto eight = load_le<std::uint16_t>(object, index_header_size + 16);
  const auto entry_size = load_le<std::uint16_t>(object, index_header_size + 18);
  if (!length || std::uint64_t{*length} != 8 + index_entry_size * n || eight != 8 || entry_size != index_entry_size) {
    return std::nullopt;
  }
  return object.subspan(static_cast<std::size_t>(index_min_size));
}

void seek_index::decode(std::span<const object> objects) {
  blocks_.clear();
  block_start_.clear();
  checked_offsets_.clear();
  count_ = 0;
  for (const object& o : objects) {
    if (auto entries = index_entry_bytes(o.view().bytes())) {
      blocks_.push_back(*entries);
      block_start_.push_back(count_);
      count_ += entries->size() / index_entry_size;
    }
  }
  validated_.assign(count_, false);
  unit_ = unit::unknown;
  usable_ = true;
}

index_entry seek_index::entry(std::size_t i) const noexcept {
  step();
  if (i >= count_) {
    return {};
  }
  // The last index object whose first entry is at or before i: a binary
  // search over the prefix counts (an index object of no entries shares its
  // start with the next one, and the search passes over it).
  std::size_t lo = 0;
  std::size_t hi = block_start_.size();  // block_start_[lo] <= i < block_start_[hi] (hi: past the end)
  while (hi - lo > 1) {
    step();
    const std::size_t mid = lo + (hi - lo) / 2;
    if (block_start_[mid] <= i) {
      lo = mid;
    } else {
      hi = mid;
    }
  }
  const std::span<const std::byte> e = blocks_[lo].subspan((i - block_start_[lo]) * index_entry_size, index_entry_size);
  return index_entry{load_le<std::uint64_t>(e, 0).value_or(0), load_le<std::uint64_t>(e, 8).value_or(0),
                     load_le<std::uint32_t>(e, 16).value_or(0)};
}

std::optional<std::uint64_t> seek_index::nearest_checked(std::uint64_t container_offset) const noexcept {
  // The largest checked container offset at or before `container_offset`.
  std::size_t lo = 0;
  std::size_t hi = checked_offsets_.size();  // the answer is in [0, lo) once lo == hi
  while (lo < hi) {
    step();
    const std::size_t mid = lo + (hi - lo) / 2;
    if (checked_offsets_[mid] <= container_offset) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  if (lo == 0) {
    return std::nullopt;
  }
  return checked_offsets_[lo - 1];
}

std::optional<std::uint64_t> seek_index::estimate(std::uint64_t timestamp) const noexcept {
  if (unit_ == unit::raw) {
    return checked_mul(timestamp, ns_per_10us);
  }
  return timestamp;
}

std::optional<std::size_t> seek_index::pick(std::uint64_t target) const noexcept {
  // The last entry, in index order, whose timestamp lies below the target:
  // in a file whose keys do not decrease, every object before it has a key
  // at most its own, below the target, so the first object with a key at or
  // after the target lies at or after it.
  std::optional<std::size_t> picked;
  std::size_t i = 0;
  for (const auto& block : blocks_) {
    for (std::size_t at = 0; at + index_entry_size <= block.size(); at += index_entry_size, ++i) {
      const auto est = estimate(load_le<std::uint64_t>(block, at).value_or(0));
      if (est && *est < target) {
        picked = i;
      }
    }
  }
  return picked;
}

result<std::optional<seek_index::checked_entry>> seek_index::check(std::size_t i, const index_place& place) {
  using none = std::optional<checked_entry>;
  const index_entry e = entry(i);
  const std::uint64_t failures_before = place.watch != nullptr ? place.watch->failures() : 0;
  const auto source_failed = [&]() noexcept {
    return place.watch != nullptr && place.watch->failures() != failures_before;
  };
  // Inside the data region: at or after the header, before its end (never
  // the tail container at 0x48 itself).
  if (e.container_offset < place.header_length || e.container_offset >= place.data_end) {
    return none{};
  }
  if (!validated_[i]) {
    // The walk starts at the nearest validated entry's container at or
    // before this one, else at the header's end.
    const std::optional<std::uint64_t> from = nearest_checked(e.container_offset);
    auto walker = from ? container_reader::open_region(*place.source, *from, place.data_end, *place.options)
                       : container_reader::open(*place.source, place.header_length, place.data_end, *place.options);
    if (!walker) {
      return reject<checked_entry>(std::move(walker).error(), source_failed());
    }
    auto stop = walker.value().walk_to(e.container_offset);
    if (!stop) {
      return reject<checked_entry>(std::move(stop).error(), source_failed());
    }
    if (stop.value().what != walk_stop::kind::landed) {
      return none{};
    }
  }
  auto region = container_reader::open_region(*place.source, e.container_offset, place.data_end, *place.options);
  if (!region) {
    return reject<checked_entry>(std::move(region).error(), source_failed());
  }
  object_stream stream(std::move(region).value(), *place.options);
  if (place.claim != nullptr) {
    stream.allow_extension(*place.claim);
  }
  auto started = stream.start_inside(e.container_offset, e.object_offset);
  if (!started) {
    return reject<checked_entry>(std::move(started).error(), source_failed());
  }
  if (!started.value()) {
    return none{};
  }
  // An object framed exactly at the entry, without error: recovery mode's
  // search never moves the frame elsewhere here.
  auto framed = stream.frame();
  if (!framed) {
    return reject<checked_entry>(std::move(framed).error(), source_failed());
  }
  if (!framed.value() || stream.framed().stream_offset != e.object_offset) {
    return none{};
  }
  auto first = stream.header_bytes();
  if (!first) {
    return reject<checked_entry>(std::move(first).error(), source_failed());
  }
  if (stream.crossing_pending()) {
    // Reading the object's frame or header reached the payload at 0x48, and
    // the object would come back whole there: a stream started at an entry
    // never decides the tail claim (start()), so the entry is not used. (A
    // crossing its body makes is flagged later, in the caller's scan.)
    return none{};
  }
  const std::uint32_t osz = stream.framed().object_size;
  const auto key = object_seek_key(first.value(), osz);
  const auto raw = object_raw_timestamp(first.value(), osz);
  if (!key || !raw) {
    return none{};  // an object without a key: the library times only objects that have one
  }
  // The unit: the raw timestamp or the seek key equals the entry's, the
  // same unit for every entry (an entry that fits both says nothing).
  const bool raw_match = *raw == e.timestamp;
  const bool ns_match = *key == e.timestamp;
  if (!raw_match && !ns_match) {
    return none{};
  }
  if (raw_match != ns_match) {
    const unit found = raw_match ? unit::raw : unit::ns;
    if (unit_ == unit::unknown) {
      unit_ = found;
    } else if (unit_ != found) {
      return none{};
    }
  }
  // The offset is recorded first: a throw there leaves the entry unchecked.
  const auto at = std::lower_bound(checked_offsets_.begin(), checked_offsets_.end(), e.container_offset);
  if (at == checked_offsets_.end() || *at != e.container_offset) {
    checked_offsets_.insert(at, e.container_offset);
  }
  validated_[i] = true;
  return std::optional<checked_entry>{checked_entry{std::move(stream), *key}};
}

result<std::optional<object_stream>> seek_index::start(std::uint64_t target, const index_place& place) {
  using none = std::optional<object_stream>;
  // Two rounds at most: the first entry checked may settle the unit, and
  // the pick is then made again under it (the unit changes only once).
  for (int round = 0; round < 2 && usable(); ++round) {
    const unit before = unit_;
    const auto i = pick(target);
    if (!i) {
      return none{};
    }
    const auto est = estimate(entry(*i).timestamp);
    auto checked = check(*i, place);
    if (!checked) {
      return fail(std::move(checked).error());
    }
    if (!checked.value()) {
      usable_ = false;  // a misleading entry: the index is not used again
      return none{};
    }
    if (unit_ != before) {
      continue;
    }
    // The time compared with the target must be the key of the object found
    // there; else the entries do not follow one rule and the index is not
    // used again.
    if (!est || checked.value()->key != *est) {
      usable_ = false;
      return none{};
    }
    return none{std::move(checked.value()->stream)};
  }
  return none{};
}

}  // namespace blfx::detail
