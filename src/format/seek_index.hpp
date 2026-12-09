// The seek index of a closing tail (internal; docs/format-notes.md §15, §16).
//
// The tail container's version-0 type-115 objects form one list of index
// entries, in file order: the first object in the first form (a 24-byte
// prefix), every later one in the later form (a 16-byte prefix); a later
// object off its form holds no entries and the list goes on with the next
// one (observed for a count field of 0; skipping other off-form objects is
// blfx's choice; a first object off its form: no index). Each entry names an
// object by the file offset of the container it starts in and its offset
// in that container's uncompressed payload, with a timestamp that is the
// largest seek key of the objects up to and including that one. A seek
// starts at the entry before the first one whose timestamp is at or after
// the target (the last entry when none is; the first object when the first
// entry already is), the reference library's rule. Every entry is a claim:
// the one picked is used only once the reader has checked it against the
// file (start()), at most once per entry for the reader's life; an entry
// that fails its check is never used, and every seek that picks it scans
// from the first object, as without an index. The entries' timestamps are
// not compared with the objects they name: an entry that names a readable
// object other than its own is followed, as the reference library follows
// it, and the seek may then land elsewhere than the exact scan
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
inline constexpr std::uint32_t index_prefix_size = 24;        // the first index object's prefix
inline constexpr std::uint32_t index_later_prefix_size = 16;  // every later index object's prefix
inline constexpr std::uint32_t index_entry_size = 24;
// The most entries an index may hold; an index of more is not used at all.
// The reference library's writer keeps at most 1000 (docs/format-notes.md
// §15): the bound leaves a wide margin for other writers and caps the
// reader's own state for an index (17 bytes per entry, beside the tail's
// copies) at a size no file field sets.
inline constexpr std::size_t max_index_entries = std::size_t{1} << 16;
// The most version-0 type-115 objects looked at for the list (the library
// writes at most 13); those after it are not looked at.
inline constexpr std::size_t max_index_objects = std::size_t{1} << 16;

struct index_entry {
  std::uint64_t timestamp = 0;         // +0: the largest seek key up to and including the object
  std::uint64_t container_offset = 0;  // +8: the file offset of the container the object starts in
  std::uint32_t object_offset = 0;     // +16: the object's offset in that container's payload
};

// The entry bytes of `object` (a whole object, osz bytes) when it is the
// first seek index object of the observed layout (docs/format-notes.md
// §15): type 115, header size 32 and header version 1, object version 0,
// osz >= 56 (checked before anything is subtracted) with osz - 56 a
// multiple of 24, n = (osz - 56) / 24 entries, and a prefix whose bytes
// 14..15 hold 8 + 24n (compared in 64 bits), 16..17 hold 8 and 18..19 hold
// 24. Empty for any other object.
[[nodiscard]] std::optional<std::span<const std::byte>> index_entry_bytes(std::span<const std::byte> object) noexcept;

// The same for a later index object: type 115, header size 32 and header
// version 1, object version 0, osz >= 72 (checked before anything is
// subtracted) with osz - 48 a multiple of 24, n = (osz - 48) / 24 entries
// (at least one), and a 16-byte prefix whose bytes 14..15 hold 24n
// (compared in 64 bits). Empty for any other object.
[[nodiscard]] std::optional<std::span<const std::byte>> index_later_entry_bytes(
    std::span<const std::byte> object) noexcept;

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
  // errc::truncated included) instead of calling the entry unusable.
  // Null: only errc::io_error counts as the source's.
  const recording_source* watch = nullptr;
};

// Test hook: the steps the index has taken so far, in every reader (entries
// decoded, index objects looked at while locating an entry, running maxima
// looked at while picking one, checked entries looked at for a walk's
// start).
[[nodiscard]] std::uint64_t index_step_count() noexcept;

class seek_index {
public:
  // Decodes the version-0 type-115 objects of `objects` (other objects are
  // passed over; at most max_index_objects of them looked at) as one list,
  // in order: the first in the first form (else no index), each later one
  // in the later form (one off its form holds no entries; the list goes on
  // with the next). A list of more than max_index_entries entries is not
  // used (none decoded). The spans point into `objects`, which must outlive this index
  // and stay where they are.
  void decode(std::span<const object> objects);
  // At least one index object was decoded.
  [[nodiscard]] bool decoded() const noexcept { return !blocks_.empty(); }
  [[nodiscard]] std::size_t size() const noexcept { return count_; }

  // A stream positioned at the object of the entry picked for `target`: the
  // entry before the first one, in index order, whose timestamp is at or
  // after the target, or the last entry when none is. Empty when the index
  // is not usable, the first entry's timestamp is already at or after the
  // target, or the entry picked fails its check (now or at an earlier
  // seek); the caller then scans from the first object. An error only for
  // one the source reported, which the caller returns. The stream never
  // decides the tail claim: an object it frames that runs past 0x48 and
  // would come back whole there is only flagged
  // (object_stream::crossing_pending()), when the read of its frame or
  // header, here, or of its body, later, reaches the payload at 0x48; the
  // caller then drops the index or decides the claim by a read from the
  // first object.
  //
  // Checking an entry: its container offset lies in [header length, data
  // end); a walk over the container headers (strict, 16 bytes each, nothing
  // kept per container) from the nearest checked entry's container at or
  // before it, or from the header's end, lands on it; its payload holds at
  // least the object offset (an offset equal to its length names the first
  // byte of the containers after it); an object is framed exactly there
  // without error
  // and its header read; and reading the object's frame and header flagged
  // no crossing of 0x48 (crossing_pending(); one its body makes is met by
  // the caller's scan). The entry is then marked checked and its container
  // offset recorded, so a later seek starts there without walking again and
  // later walks may start from it; an entry that fails is marked failed and
  // is never checked again. A source's error marks nothing.
  [[nodiscard]] result<std::optional<object_stream>> start(std::uint64_t target, const index_place& place);

  // The index is not used again (for the reader's life): only for a stream
  // started at an entry that met a crossing of 0x48.
  void drop() noexcept { usable_ = false; }

  // Test hooks: whether the index is still used, entry i, and whether entry
  // i passed its check.
  [[nodiscard]] bool usable() const noexcept { return usable_ && decoded(); }
  [[nodiscard]] index_entry entry(std::size_t i) const noexcept;
  [[nodiscard]] bool validated(std::size_t i) const noexcept {
    return i < state_.size() && state_[i] == entry_state::passed;
  }

private:
  enum class entry_state : std::uint8_t { unchecked, passed, failed };

  // The entry picked for `target`, or none (scan from the first object).
  [[nodiscard]] std::optional<std::size_t> pick(std::uint64_t target) const noexcept;
  // Checks entry i (see start()): its stream, or empty when it fails.
  [[nodiscard]] result<std::optional<object_stream>> check(std::size_t i, const index_place& place);
  // The largest container offset of a checked entry at or before
  // `container_offset` (a binary search), or none.
  [[nodiscard]] std::optional<std::uint64_t> nearest_checked(std::uint64_t container_offset) const noexcept;

  std::vector<std::span<const std::byte>> blocks_;  // each decoded object's entry bytes
  std::vector<std::size_t> block_start_;            // the number of entries before each decoded object
  std::size_t count_ = 0;
  // running_max_[i]: the largest timestamp of entries 0..i (non-decreasing,
  // so the first entry at or after a target is found by a binary search).
  std::vector<std::uint64_t> running_max_;
  std::vector<entry_state> state_;              // one per entry
  std::vector<std::uint64_t> checked_offsets_;  // the checked entries' container offsets, sorted, unique
  bool usable_ = true;
};

}  // namespace blfx::detail

#endif
