// The top-level scan of a BLF file's log containers (internal).
//
// After the file header, a BLF file is a sequence of log containers (object
// type 10), each followed by osz mod 4 pad bytes. A container's payload is
// stored or one zlib stream. The payloads, concatenated in file order, form
// the object stream (docs/format-notes.md §4). This reader yields one
// container at a time and keeps at most one compressed and one payload
// buffer, each no larger than the caps allow.
//
// Every size it reads from the file is checked before it is used: the
// container size against the data end, the stored and compressed sizes and
// the declared length against the caps, all in 64-bit arithmetic, before any
// buffer is sized from them.
#ifndef BLFX_SRC_FORMAT_CONTAINER_READER_HPP
#define BLFX_SRC_FORMAT_CONTAINER_READER_HPP

#include <blfx/error.hpp>
#include <blfx/io.hpp>
#include <blfx/options.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace blfx::detail {

inline constexpr std::uint32_t container_type = 10;
inline constexpr std::uint32_t container_header_size = 32;  // base header + method, length fields
inline constexpr std::uint16_t method_stored = 0;
inline constexpr std::uint16_t method_zlib = 2;

// True when `bytes` starts with a container's base header
// (CAN_and_General §3.1.3): "LOBJ", header size 16 and type 10 (the header
// version is not looked at). Fewer than 16 bytes is never a container.
[[nodiscard]] bool is_container_header(std::span<const std::byte> bytes) noexcept;

// The compressed-input cap for a payload cap: 2 x cap + 1024, saturating at
// 2^64 - 1 when that does not fit (a cap near the largest size_t then bounds
// nothing tighter than the container size itself).
[[nodiscard]] std::uint64_t compressed_cap(std::uint64_t payload_cap) noexcept;

// Where a container's pad ends: end + osz mod 4, or empty when the pad would
// reach past data_end (a pad that is missing or only partly written). `end`
// is the container's end, offset + osz; empty too when it lies past data_end.
// Nothing is added before it is checked, so a data end near 2^64 never wraps.
[[nodiscard]] std::optional<std::uint64_t> pad_end(std::uint64_t end, std::uint32_t osz,
                                                   std::uint64_t data_end) noexcept;

// A byte buffer that keeps its largest allocation and hands out a prefix of
// it. Growing replaces the allocation with one of exactly the size asked
// for, never geometrically more; nothing is zero-filled, so sizing it costs
// the same whatever the size. Its bytes are indeterminate until written:
// the reader hands a prefix out only after a read or an inflate filled all
// of it.
class scratch_buffer {
public:
  scratch_buffer() = default;
  scratch_buffer(scratch_buffer&& other) noexcept;
  scratch_buffer& operator=(scratch_buffer&& other) noexcept;
  scratch_buffer(const scratch_buffer&) = delete;
  scratch_buffer& operator=(const scratch_buffer&) = delete;
  ~scratch_buffer() = default;

  // The first n bytes, allocated (exactly n) when the buffer holds fewer.
  // Throws std::bad_alloc when that allocation fails.
  std::span<std::byte> prepare(std::size_t n);
  // The prefix the last prepare() returned.
  [[nodiscard]] std::span<const std::byte> view() const noexcept { return {data_.get(), size_}; }

private:
  std::unique_ptr<std::byte[]> data_;
  std::size_t capacity_ = 0;
  std::size_t size_ = 0;
};

struct container_info {
  std::uint64_t file_offset = 0;     // where the container's base header starts
  std::uint32_t object_size = 0;     // osz: 32 + the stored or compressed bytes, pad excluded
  std::uint16_t method = 0;          // 0 stored, 2 zlib
  std::uint32_t declared_length = 0; // the uncompressed length its header declares
  // A stored container whose declared length differs from its stored byte
  // count. Not an error: the stored bytes are the payload. The objects that
  // start in it are flagged by the object stream.
  bool length_mismatch = false;
  // The payload; valid until the next call of next() or the reader's end.
  std::span<const std::byte> payload;
};

// Where a walk over container headers stopped (container_reader::walk_to).
struct walk_stop {
  enum class kind {
    landed,   // a container boundary at the target itself
    passed,   // a container's size and pad step past the target
    damaged,  // bytes that are not a container header, too few for one, or a size below 32
  };
  kind what = kind::landed;
  // landed: the target; passed: the container that steps past it; damaged:
  // where the header was looked for.
  std::uint64_t offset = 0;
};

class work_meter;
class container_cache;
struct container_slot;

// What a metadata enumeration's readers report to and borrow from
// (docs/format-notes.md §15; work_meter.hpp, container_cache.hpp). Either may
// be null.
struct reader_hooks {
  // Counts each zlib container's declared length before it is inflated, and
  // the payload each load yields; refuses (errc::too_large) an inflation
  // that does not fit. Reads are counted by the metering source the reader
  // is given, not here.
  work_meter* meter = nullptr;
  // Serves containers already loaded at their offset, keeps each container
  // loaded, records the furthest position reached, and lends its buffers.
  container_cache* cache = nullptr;
};

class container_reader {
public:
  // A reader of the containers in [header_length, data_end) of `source`,
  // which must outlive it. data_end is the end of the data region: the file
  // size, or the tail region's offset (0x48) once a tail is recognised. A header
  // length above 144 is accepted only when a container header starts there,
  // or, in recovery mode, when the recovery search finds one at or after it
  // within the data region (else errc::bad_header); below 144 is
  // errc::bad_header too. A data end
  // before the header's end, beyond the source, or at or beyond 2^63 (the
  // object stream keeps a flag in a container offset's top bit) is
  // errc::invalid_argument.
  [[nodiscard]] static result<container_reader> open(byte_source& source, std::uint32_t header_length,
                                                     std::uint64_t data_end, const reader_options& options);
  // A reader of the containers in [start, data_end) of `source`, with no
  // header-length rule: for the closing tail's containers, and for the
  // walk. A start past the data end, or a data end beyond the source or at
  // or beyond 2^63, is errc::invalid_argument.
  [[nodiscard]] static result<container_reader> open_region(byte_source& source, std::uint64_t start,
                                                            std::uint64_t data_end, const reader_options& options);
  // The same, reporting to and borrowing from `hooks` (both must outlive
  // the reader): a metadata enumeration's reader (docs/format-notes.md §15).
  // With a cache, next() first serves a container the cache holds at the
  // current position (reading and counting nothing, the position moving to
  // its successor), and fills the cache's least recently used slot with
  // each container it loads; the payload it returns is the slot's, valid
  // until that slot is refilled, which is never before the next call of
  // next(). Every position the reader reaches is recorded in the cache.
  [[nodiscard]] static result<container_reader> open_region(byte_source& source, std::uint64_t start,
                                                            std::uint64_t data_end, const reader_options& options,
                                                            const reader_hooks& hooks);
  // A strict reader of the containers that make up exactly [start, end) of
  // `source`: a closing tail's region (docs/format-notes.md §15). It steps
  // from a container only by its size and its pad (size mod 4 bytes), with
  // none of the scan's leniencies: a pad reaching past `end`, a container
  // whose step passes `end`, and bytes at a step that are not a container
  // header, too few for one (all-zero ones included) or a size below 32,
  // are each an error that ends it. Strict whatever options.recovery says.
  // The payload bytes its containers yield together (a stored container's
  // stored bytes, a zlib container's declared length) are capped at
  // `total_payload_cap`: a container that would yield more than what is
  // left of it is refused before any of its bytes is read or inflated.
  // walk_to() steps by the same rule. The same argument checks as
  // open_region().
  [[nodiscard]] static result<container_reader> open_strict_region(byte_source& source, std::uint64_t start,
                                                                   std::uint64_t end, const reader_options& options,
                                                                   std::uint64_t total_payload_cap);

  container_reader(container_reader&&) noexcept = default;
  container_reader& operator=(container_reader&&) noexcept = default;
  container_reader(const container_reader&) = delete;
  container_reader& operator=(const container_reader&) = delete;
  ~container_reader() = default;

  // The next container, or empty at the end of the sequence. An error names
  // the container's file offset. In strict mode every error ends the scan
  // (later calls return empty). In recovery mode a damaged container is
  // reported once and the next call continues after it, except errc::truncated
  // and an I/O error, which end the scan in both modes.
  [[nodiscard]] result<std::optional<container_info>> next();

  // How many distinct file positions were examined as a possible container
  // start, by the scan and by the recovery search together: a position that
  // a retry after a throw examines again is not counted again. The count
  // only reports the work done; the scan ends because every call that
  // returns either ends the scan or moves it strictly forward (past a
  // container, or to a search hit after the damaged position), not because
  // of the count.
  [[nodiscard]] std::uint64_t positions_examined() const noexcept { return positions_; }

  // True when next() can return no further container: the scan ended, or no
  // byte of the data region is left after the last container. False does not
  // promise a good container, only that file bytes remain to be scanned.
  [[nodiscard]] bool exhausted() const noexcept { return done_ || pos_ >= data_end_; }

  // The file bytes the scan has not reached yet: from where the next
  // container may start to the data end (0 once exhausted). Every container
  // still to come lies in them, so a stored payload still to come is never
  // longer than this; a compressed one can be.
  [[nodiscard]] std::uint64_t remaining_bytes() const noexcept { return exhausted() ? 0 : data_end_ - pos_; }

  // True when the scan stepped exactly onto the data end: every container
  // before it was returned or reported, and nothing is left. An error that
  // ends the scan leaves it elsewhere.
  [[nodiscard]] bool at_data_end() const noexcept { return pos_ == data_end_; }
  // Moves the data end to `end` (after it, within the source, below 2^63)
  // when at_data_end(): the scan then goes on from the old data end as a
  // scan of the larger region would, since every step so far stayed within
  // the old one (a closing tail that proved not to be one,
  // docs/format-notes.md §15). False, changing nothing, otherwise.
  [[nodiscard]] bool extend_to(std::uint64_t end) noexcept;

  // Watches `target` (from the current position to the data end), a
  // container header being known to start there (a closing tail's claimed
  // offset, docs/format-notes.md §15): next() then also tells what
  // walk_to(target) would, from the headers it reads anyway. Its steps are
  // the walk's over the same region as long as the walk goes on, so the two
  // agree: a step that lands on the target makes it the data end at once,
  // from there on as for a reader opened with that end; a header the walk
  // would stop at, or a step past the target, ends the watch and the scan
  // goes on over the whole region. A target at the current position is
  // landed on at once.
  void watch_boundary(std::uint64_t target) noexcept;
  // What the watch found; empty while it goes on, or without one.
  [[nodiscard]] const std::optional<walk_stop>& boundary() const noexcept { return boundary_; }
  // Ends a watch a walk from the same start decided: landed on the target,
  // which becomes the data end, or not. Nothing when no watch is on.
  void boundary_decided(bool landed) noexcept;

  // A strict region reader's payload bytes yielded so far by the
  // containers next() returned (stored bytes read, zlib bytes inflated);
  // 0 for any other reader.
  [[nodiscard]] std::uint64_t payload_yielded() const noexcept { return yielded_; }

  // Walks the container headers from the current position towards
  // `target` (at least that position, at most the data end), reading each
  // container's first 16 bytes and no payload, and stepping to the next
  // container by the same rules as next() (its pad, or a missing pad;
  // docs/format-notes.md §4; a strict region's own rule, open_strict_region()).
  // Strict in every recovery mode, and nothing is
  // kept per container: memory is the same for any number of containers.
  // Only an error the source reports is an error (a target outside the
  // region aside). Leaves the reader where the walk stopped.
  [[nodiscard]] result<walk_stop> walk_to(std::uint64_t target);

private:
  container_reader(byte_source& source, std::uint64_t start, std::uint64_t data_end,
                   const reader_options& options) noexcept;

  // Where the container after the one at `offset` of size `osz` starts: after
  // its pad, or at its end when the pad is missing between containers; the
  // data end when the pad reaches past it (docs/format-notes.md §4).
  result<std::uint64_t> next_position(std::uint64_t offset, std::uint32_t osz);
  // Whether "LOBJ" starts at `offset` (fewer than 4 bytes before the data end: no).
  result<bool> signature_at(std::uint64_t offset);
  // The first container header at or after `from`, or empty when none is left.
  result<std::optional<std::uint64_t>> search(std::uint64_t from);
  // Counts the positions in [from, to) at or after counted_to_ and moves the
  // mark to `to`. The scan's positions only grow, so a position below the
  // mark that is examined again was counted when it was first examined
  // (before a throw); positions the scan stepped over are below the mark too,
  // but are never examined.
  void count_positions(std::uint64_t from, std::uint64_t to) noexcept;
  // Fills `payload` for the container at `offset` (its compressed bytes go
  // through `compressed`), or returns the payload error.
  result<void> extract(std::uint64_t offset, std::uint32_t osz, std::uint16_t method, std::uint32_t declared_length,
                       scratch_buffer& payload, scratch_buffer& compressed);
  // Moves to `to`, the next container's place, or lands on the watched target.
  void step_to(std::uint64_t to) noexcept;
  // The watch ends at the container at `offset`: the walk would stop there.
  void miss(walk_stop::kind what, std::uint64_t offset) noexcept;
  // A position reached: recorded in the hooks' cache.
  void reached() noexcept;
  // Tells the cache, if any, that the chain ends at `offset`.
  void chain_ends_at(std::uint64_t offset) noexcept;
  // The container the hooks' cache holds at pos_, served (true); false when
  // it holds none there.
  bool serve_cached(std::optional<container_info>& out) noexcept;

  byte_source* source_;
  std::uint64_t pos_;
  std::uint64_t data_end_;
  std::uint64_t payload_cap_;
  bool recover_;
  // open_strict_region(): the strict steps and the total payload cap.
  bool strict_ = false;
  std::uint64_t total_cap_ = 0;
  std::uint64_t yielded_ = 0;  // at most total_cap_ in a strict reader
  bool done_ = false;
  std::uint64_t watched_ = 0;  // watch_boundary()'s target, above pos_; 0: no watch
  std::optional<walk_stop> boundary_;
  std::uint64_t positions_ = 0;
  // The count's high-water mark: no position below it is counted again. Not
  // every position below it was counted: a stepped-over container's span and
  // pad lie below it and are never examined.
  std::uint64_t counted_to_ = 0;
  scratch_buffer compressed_;
  scratch_buffer payload_;
  // The recovery search's window: scan_.view() holds the file's bytes from
  // window_start_ (no window when it is empty, as in a moved-from reader). A
  // search that resumes inside it reads nothing again.
  scratch_buffer scan_;
  std::uint64_t window_start_ = 0;
  reader_hooks hooks_;
};

}  // namespace blfx::detail

#endif
