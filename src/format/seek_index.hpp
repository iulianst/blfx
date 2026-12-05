// The seek index of a closing tail (internal; docs/format-notes.md §15, §16).
//
// The tail container's type-115 objects of object version 0 that match the
// observed layout are decoded into index entries: each names an object by
// the file offset of the container it starts in and its offset in that
// container's uncompressed payload, with a timestamp. Every entry is a claim:
// it is used only once the reader has verified it (validation). The state
// kept for that is one bit per entry and the container offset of each
// verified entry (at most one per entry); the index objects' first entry
// numbers (one per index object) locate an entry. An index that misleads
// once (an entry that fails validation, or whose timestamp matches the
// object it names in neither unit) is not used again: every later seek
// scans from the start, as it does without an index. Validation cannot
// prove that an entry names an object boundary of the file's object stream
// (an object nested in another object's body passes it): the index's
// result equals the exact scan's only for entries that do
// (docs/format-notes.md §16).
#ifndef BLFX_SRC_FORMAT_SEEK_INDEX_HPP
#define BLFX_SRC_FORMAT_SEEK_INDEX_HPP

#include "object_stream.hpp"
#include "recording_source.hpp"

#include <blfx/error.hpp>
#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace blfx::detail {

inline constexpr std::uint32_t index_header_size = 32;  // header version 1 (CAN_and_General §3.1.4)
inline constexpr std::uint32_t index_prefix_size = 24;
inline constexpr std::uint32_t index_entry_size = 24;

struct index_entry {
  std::uint64_t timestamp = 0;         // +0
  std::uint64_t container_offset = 0;  // +8: the file offset of the container the object starts in
  std::uint32_t object_offset = 0;     // +16: the object's offset in that container's payload
};

// The entry bytes of `object` (a whole object, osz bytes) when it is a seek
// index of the observed layout (docs/format-notes.md §15): type 115, header
// size 32 and header version 1, object version 0, osz >= 56 (checked before
// anything is subtracted) with osz - 56 a multiple of 24, n = (osz - 56) / 24
// entries, and a prefix whose bytes 14..15 hold 8 + 24n (compared in 64
// bits), 16..17 hold 8 and 18..19 hold 24. Empty for any other object, which
// is kept as it is and not used for seeking.
[[nodiscard]] std::optional<std::span<const std::byte>> index_entry_bytes(std::span<const std::byte> object) noexcept;

// Where an index-started stream reads: the reader's source and data region,
// its options, and the tail claim to arm the stream with while it stands
// (null otherwise).
struct index_place {
  byte_source* source = nullptr;
  std::uint32_t header_length = 0;
  std::uint64_t data_end = 0;
  const reader_options* options = nullptr;
  const claimed_tail* claim = nullptr;
  // The source's watcher, when `source` is one: an entry check that fails
  // on a read the source failed returns that error (a source's
  // errc::truncated included) instead of calling the entry misleading.
  // Null: only errc::io_error counts as the source's.
  const recording_source* watch = nullptr;
};

// Test hook: the steps the index has taken so far, in every reader (entries
// decoded, index objects looked at while locating an entry, checked entries
// looked at for a walk's start).
[[nodiscard]] std::uint64_t index_step_count() noexcept;

class seek_index {
public:
  // Decodes every object of `objects` that index_entry_bytes() accepts, in
  // order; their entries form one index. The spans point into `objects`,
  // which must outlive this index and stay where they are.
  void decode(std::span<const object> objects);
  // At least one index object was decoded.
  [[nodiscard]] bool decoded() const noexcept { return !blocks_.empty(); }
  [[nodiscard]] std::size_t size() const noexcept { return count_; }

  // A stream positioned at the object of a verified entry whose seek key is
  // below `target`: the last such entry in index order, by the entries'
  // timestamps in the unit the index was found to use. Empty when the index
  // is not usable, no entry lies below the target, or the entry picked fails
  // validation (the index is then not used again); the caller then scans
  // from the start. An error only for one the source reported, which the
  // caller returns. The stream never decides the tail claim: an object it
  // frames that runs past 0x48 and would come back whole there is only
  // flagged (object_stream::crossing_pending()), when the read of its frame
  // or header, here, or of its body, later, reaches the payload at 0x48;
  // the caller then drops the index or decides the claim by a read from the
  // first object.
  //
  // Validating an entry: its container offset lies in [header length, data
  // end); a walk over the container headers (strict, 16 bytes each, nothing
  // kept per container) from the nearest validated entry at or before it, or
  // from the header's end, lands on it; its payload holds more than the
  // object offset; an object framed there without error has a seek key; and
  // its raw timestamp (the raw unit) or its seek key (the ns unit) equals the
  // entry's timestamp, in the same unit as every entry before; and reading
  // the object's frame and header flagged no crossing of 0x48
  // (crossing_pending(); one its body makes is met by the caller's scan).
  // The entry's bit is then set and its container offset recorded, so a
  // later seek starts there without walking again and later walks may
  // start from it.
  [[nodiscard]] result<std::optional<object_stream>> start(std::uint64_t target, const index_place& place);

  // The index is not used again (for the reader's life).
  void drop() noexcept { usable_ = false; }

  // Test hooks: whether the index is still used, and entry i.
  [[nodiscard]] bool usable() const noexcept { return usable_ && decoded(); }
  [[nodiscard]] index_entry entry(std::size_t i) const noexcept;
  [[nodiscard]] bool validated(std::size_t i) const noexcept { return i < validated_.size() && validated_[i]; }

private:
  enum class unit { unknown, raw, ns };

  struct checked_entry {
    object_stream stream;
    std::uint64_t key = 0;
  };

  // The entry's timestamp in ns under the unit found so far (raw x 10000
  // checked, empty when it does not fit, for the raw unit).
  [[nodiscard]] std::optional<std::uint64_t> estimate(std::uint64_t timestamp) const noexcept;
  // The entry picked for `target`, or none.
  [[nodiscard]] std::optional<std::size_t> pick(std::uint64_t target) const noexcept;
  // Validates entry i (see start()). Empty, the index's state unchanged but
  // for the unit, when it fails.
  [[nodiscard]] result<std::optional<checked_entry>> check(std::size_t i, const index_place& place);
  // The largest container offset of a validated entry at or before
  // `container_offset` (a binary search), or none.
  [[nodiscard]] std::optional<std::uint64_t> nearest_checked(std::uint64_t container_offset) const noexcept;

  std::vector<std::span<const std::byte>> blocks_;  // each decoded object's entry bytes
  std::vector<std::size_t> block_start_;            // the number of entries before each decoded object
  std::size_t count_ = 0;
  std::vector<bool> validated_;               // one bit per entry
  std::vector<std::uint64_t> checked_offsets_;  // the validated entries' container offsets, sorted, unique
  unit unit_ = unit::unknown;
  bool usable_ = true;
};

}  // namespace blfx::detail

#endif
