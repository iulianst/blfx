// The seek index of a closing tail (docs/format-notes.md §15, §16).
#include "seek_index.hpp"

#include "container_reader.hpp"

#include "../result_util.hpp"

#include <blfx/endian.hpp>

#include <algorithm>
#include <atomic>
#include <utility>

namespace blfx::detail {

namespace {

constexpr std::uint32_t index_object_type = 115;
constexpr std::uint64_t index_min_size = index_header_size + index_prefix_size;  // 56
constexpr std::uint64_t index_later_base = index_header_size + index_later_prefix_size;  // 48

std::atomic<std::uint64_t> index_steps{0};

void step() noexcept { index_steps.fetch_add(1, std::memory_order_relaxed); }

// An error the source reported is returned (`source_failed`: the watched
// source failed a read during the check, whatever the error's code, so a
// source's errc::truncated too); any other failure while an entry is
// checked only means the entry is not usable.
template <class T>
result<std::optional<T>> reject(error e, bool source_failed) {
  if (source_failed || e.code == errc::io_error) {
    return fail(std::move(e));
  }
  return std::optional<T>{};
}

// A version-0 type-115 object with a 32-byte header of version 1: an index
// object of either form, by its header alone (the caller checks the form).
bool index_header(std::span<const std::byte> object) noexcept {
  if (object.size() < index_header_size) {
    return false;
  }
  return load_le<std::uint32_t>(object, 12) == index_object_type &&
         load_le<std::uint16_t>(object, 4) == index_header_size && load_le<std::uint16_t>(object, 6) == 1 &&
         load_le<std::uint16_t>(object, 22) == 0;
}

// A version-0 type-115 object, whatever its header size: a candidate for
// the list (docs/format-notes.md §15), which then must have its form.
bool index_candidate(std::span<const std::byte> object) noexcept {
  return object.size() >= index_header_size && load_le<std::uint32_t>(object, 12) == index_object_type &&
         load_le<std::uint16_t>(object, 22) == 0;
}

}  // namespace

std::uint64_t index_step_count() noexcept { return index_steps.load(std::memory_order_relaxed); }

std::optional<std::span<const std::byte>> index_entry_bytes(std::span<const std::byte> object) noexcept {
  // Checked before anything is subtracted: an object of 32 to 55 bytes has no
  // whole prefix.
  if (object.size() < index_min_size || !index_header(object)) {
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

std::optional<std::span<const std::byte>> index_later_entry_bytes(std::span<const std::byte> object) noexcept {
  // Checked before anything is subtracted: at least the header, the 16-byte
  // prefix and one entry.
  if (object.size() < index_later_base + index_entry_size || !index_header(object)) {
    return std::nullopt;
  }
  const std::uint64_t entry_bytes = std::uint64_t{object.size()} - index_later_base;
  if (entry_bytes % index_entry_size != 0) {
    return std::nullopt;
  }
  const std::uint64_t n = entry_bytes / index_entry_size;
  // The prefix (from +32): bytes 14..15 hold 24n (docs/format-notes.md §15),
  // compared whole in 64 bits with the 16-bit field.
  const auto length = load_le<std::uint16_t>(object, index_header_size + 14);
  if (!length || std::uint64_t{*length} != index_entry_size * n) {
    return std::nullopt;
  }
  return object.subspan(static_cast<std::size_t>(index_later_base));
}

void seek_index::decode(std::span<const object> objects) {
  blocks_.clear();
  block_start_.clear();
  running_max_.clear();
  state_.clear();
  checked_offsets_.clear();
  count_ = 0;
  usable_ = true;
  bool first = true;
  std::size_t examined = 0;
  for (const object& o : objects) {
    const std::span<const std::byte> bytes = o.view().bytes();
    if (!index_candidate(bytes)) {
      continue;
    }
    if (++examined > max_index_objects) {
      break;  // more index objects than any writer makes: the rest are not looked at
    }
    // The first index object in the first form, every later one in the
    // later form. The first off its form: no index. A later one off its
    // form holds no entries; the list goes on with the next one (the
    // reference library's seek did so for a second object whose count field
    // was 0; skipping other off-form objects is blfx's choice;
    // docs/format-notes.md §16).
    if (first) {
      first = false;
      const auto entries = index_entry_bytes(bytes);
      if (!entries) {
        return;
      }
      blocks_.push_back(*entries);
      block_start_.push_back(0);
      count_ = entries->size() / index_entry_size;  // below 2730: its count field has 16 bits
      continue;
    }
    const auto entries = index_later_entry_bytes(bytes);
    if (!entries) {
      continue;
    }
    const std::size_t n = entries->size() / index_entry_size;
    if (n > max_index_entries - count_) {
      // More entries than any writer makes: the index is not used at all.
      blocks_.clear();
      block_start_.clear();
      count_ = 0;
      return;
    }
    blocks_.push_back(*entries);
    block_start_.push_back(count_);
    count_ += n;
  }
  running_max_.reserve(count_);
  std::uint64_t largest = 0;
  for (const auto& block : blocks_) {
    for (std::size_t at = 0; at + index_entry_size <= block.size(); at += index_entry_size) {
      step();
      largest = (std::max)(largest, load_le<std::uint64_t>(block, at).value_or(0));
      running_max_.push_back(largest);
    }
  }
  state_.assign(count_, entry_state::unchecked);
}

index_entry seek_index::entry(std::size_t i) const noexcept {
  step();
  if (i >= count_) {
    return {};
  }
  // The last index object whose first entry is at or before i: a binary
  // search over the prefix counts (every decoded object holds at least one
  // entry but the first, which may hold none and then shares its start
  // with the next one; the search passes over it).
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

std::optional<std::size_t> seek_index::pick(std::uint64_t target) const noexcept {
  // The first entry, in index order, whose timestamp is at or after the
  // target is the first whose running maximum is (a binary search over the
  // non-decreasing maxima). The seek starts at the entry before it: every
  // entry up to that one holds a timestamp below the target, and with each
  // timestamp the largest key up to its object, every object before the
  // picked entry's object has a key below the target. No entry at or after
  // the target: the last entry. The first entry already at or after it:
  // none, the scan starts at the first object.
  std::size_t lo = 0;
  std::size_t hi = running_max_.size();  // the first at or after the target is in [lo, hi]
  while (lo < hi) {
    step();
    const std::size_t mid = lo + (hi - lo) / 2;
    if (running_max_[mid] >= target) {
      hi = mid;
    } else {
      lo = mid + 1;
    }
  }
  if (lo == 0) {
    return std::nullopt;
  }
  return lo - 1;
}

result<std::optional<object_stream>> seek_index::check(std::size_t i, const index_place& place) {
  using none = std::optional<object_stream>;
  const index_entry e = entry(i);
  const std::uint64_t failures_before = place.watch != nullptr ? place.watch->failures() : 0;
  const auto source_failed = [&]() noexcept {
    return place.watch != nullptr && place.watch->failures() != failures_before;
  };
  // Inside the data region: at or after the header, before its end (never
  // the tail region's first container at 0x48 itself).
  if (e.container_offset < place.header_length || e.container_offset >= place.data_end) {
    return none{};
  }
  if (state_[i] != entry_state::passed) {
    // The walk starts at the nearest checked entry's container at or
    // before this one, else at the header's end.
    const std::optional<std::uint64_t> from = nearest_checked(e.container_offset);
    auto walker = from ? container_reader::open_region(*place.source, *from, place.data_end, *place.options)
                       : container_reader::open(*place.source, place.header_length, place.data_end, *place.options);
    if (!walker) {
      return reject<object_stream>(std::move(walker).error(), source_failed());
    }
    auto stop = walker.value().walk_to(e.container_offset);
    if (!stop) {
      return reject<object_stream>(std::move(stop).error(), source_failed());
    }
    if (stop.value().what != walk_stop::kind::landed) {
      return none{};
    }
  }
  auto region = container_reader::open_region(*place.source, e.container_offset, place.data_end, *place.options);
  if (!region) {
    return reject<object_stream>(std::move(region).error(), source_failed());
  }
  object_stream stream(std::move(region).value(), *place.options);
  if (place.claim != nullptr) {
    stream.allow_extension(*place.claim);
  }
  auto started = stream.start_inside(e.container_offset, e.object_offset);
  if (!started) {
    return reject<object_stream>(std::move(started).error(), source_failed());
  }
  if (!started.value()) {
    return none{};
  }
  // An object framed exactly at the entry, without error: recovery mode's
  // search never moves the frame elsewhere here.
  auto framed = stream.frame();
  if (!framed) {
    return reject<object_stream>(std::move(framed).error(), source_failed());
  }
  if (!framed.value() || stream.framed().stream_offset != e.object_offset) {
    return none{};
  }
  auto first = stream.header_bytes();
  if (!first) {
    return reject<object_stream>(std::move(first).error(), source_failed());
  }
  if (stream.crossing_pending()) {
    // Reading the object's frame or header reached the payload at 0x48, and
    // the object would come back whole there: a stream started at an entry
    // never decides the tail claim (start()), so the entry is not used. (A
    // crossing its body makes is flagged later, in the caller's scan.)
    return none{};
  }
  // The entry's timestamp is not compared with the object's key: it is the
  // largest key up to the object, and the reference library trusts it
  // (docs/format-notes.md §16). The offset is recorded first: a throw there
  // leaves the entry unchecked.
  if (state_[i] != entry_state::passed) {
    const auto at = std::lower_bound(checked_offsets_.begin(), checked_offsets_.end(), e.container_offset);
    if (at == checked_offsets_.end() || *at != e.container_offset) {
      checked_offsets_.insert(at, e.container_offset);
    }
    state_[i] = entry_state::passed;
  }
  return none{std::move(stream)};
}

result<std::optional<object_stream>> seek_index::start(std::uint64_t target, const index_place& place) {
  using none = std::optional<object_stream>;
  if (!usable()) {
    return none{};
  }
  const auto i = pick(target);
  if (!i || state_[*i] == entry_state::failed) {
    return none{};  // scan from the first object
  }
  auto checked = check(*i, place);
  if (!checked) {
    return fail(std::move(checked).error());  // the source's error: the entry stays unchecked
  }
  if (!checked.value()) {
    // An entry that fails its check is never used: this seek and every
    // later one that picks it scan from the first object, as the reference
    // library does for an entry that names no container; the other entries
    // stay in use.
    state_[*i] = entry_state::failed;
  }
  return checked;
}

}  // namespace blfx::detail
