// The object stream: objects framed across the payloads of the log
// containers (internal).
//
// The container payloads, concatenated in file order, form one stream in
// which objects are framed by their base header's size field and followed by
// the inner padding of their type (docs/format-notes.md §4, §6, §7). An
// object may span any number of containers. The stream holds the current
// container's payload (from the container reader, one at a time), a carry of
// at most 64 bytes taken over from earlier payloads (for a header or a
// padding lookahead that crosses a container boundary), and one assembly
// buffer for objects that do not lie in one payload. The assembly buffer
// grows only as bytes arrive and never past the object's size, which is
// checked against max_object_size first, nor past what the file can still
// provide (grow()).
//
// In recovery mode an object whose size runs past the end of the stream, or
// into a damaged container that recovery mode steps over, is searched: the
// bytes already taken for it become the replay, the stream's front until the
// end or the damage (nothing joins them before it), and the search for the
// next plausible object header starts at the byte after the object's start
// (docs/format-notes.md §5). While the end or the damage is known, an object
// that cannot fit in the bytes held is refused at its frame, so the bytes are
// copied at most once and searched at most once. A replay ends at the end of
// the stream, or where the container error is reported and the stream goes
// on at the next payload; it is dropped there, so one is held at a time.
//
// The reader drives it one object at a time: frame(), then take() (the
// object's bytes) or discard(), then release(). header_bytes() serves a
// peek. whole_ahead() and whole_pass() do all of it at once for an object
// that lies whole in the current payload with the next one after it. Every
// call can be retried after a throw (an allocation failure, or a throwing
// byte_source): what a call commits before it can throw is kept, so a retry
// resumes where it stopped and reports the same result.
#ifndef BLFX_SRC_FORMAT_OBJECT_STREAM_HPP
#define BLFX_SRC_FORMAT_OBJECT_STREAM_HPP

#include "container_reader.hpp"
#include "inner_padding.hpp"

#include <blfx/error.hpp>
#include <blfx/object.hpp>
#include <blfx/object_header.hpp>
#include <blfx/options.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace blfx::detail {

inline constexpr std::uint32_t object_base_header_size = 16;
inline constexpr std::uint32_t object_signature_le = 0x4A424F4Cu;  // "LOBJ" read little-endian
inline constexpr std::size_t max_common_header = 40;  // the version-2 header

// The header of an object whose first bytes are `first` (at least
// min(osz, 40) of them, osz the object's size field): the base header, and
// when osz >= 32 the common header of version 1 or 3, or of version 2
// without its original timestamp, which needs osz >= 40 (docs/format-notes.md
// §6, §9). `body_offset` is where the bytes after the whole decoded header
// start: 32 (versions 1 and 3), 40 (version 2 from 40 bytes), or 16 (a
// version-2 object of 32 to 39 bytes, another version, or osz < 32).
// Nothing at or past osz is read.
struct decoded_header {
  object_header header;
  std::size_t body_offset = object_base_header_size;
};
[[nodiscard]] decoded_header decode_common_header(std::span<const std::byte> first, std::uint32_t object_size) noexcept;
// The same, but the common header is decoded as header version `version`
// says (the typed layer passes its type's version, docs/format-notes.md §9);
// header.header_version still reports the object's own field.
[[nodiscard]] decoded_header decode_header_as(std::span<const std::byte> first, std::uint32_t object_size,
                                              std::uint16_t version) noexcept;
// The same two decodes written straight into `header`, where the header is
// kept (an object view's own header, a typed struct's): every field is
// assigned, so nothing `header` held before survives. They return the body
// offset.
[[nodiscard]] std::size_t decode_common_header_into(object_header& header, std::span<const std::byte> first,
                                                    std::uint32_t object_size) noexcept;
[[nodiscard]] std::size_t decode_header_into(object_header& header, std::span<const std::byte> first,
                                             std::uint32_t object_size, std::uint16_t version) noexcept;

// A closing tail that open() found valid (docs/format-notes.md §15), as the
// object stream needs it: where it lies, and what a read of the whole file
// finds after 0x48 (the tail region's joined payload, then the final
// region's), known from open()'s reading of those regions.
struct claimed_tail {
  std::uint64_t tail_offset = 0;   // 0x48
  std::uint64_t file_end = 0;      // the file's size
  std::uint64_t after_size = 0;    // the payload bytes from 0x48 to the file's end
  std::array<std::byte, 16> after_head{};
  std::size_t after_head_size = 0;  // min(16, after_size): the first of them held
};

// The object the stream has framed.
struct framed_object {
  std::uint32_t object_size = 0;
  std::uint32_t type = 0;
  std::uint64_t stream_offset = 0;     // where it starts in the stream
  std::uint64_t file_offset = 0;       // the container it starts in
  std::uint64_t index = 0;             // objects framed before it
  object_flags flags = object_flags::none;
};

// An object that lies whole in the current payload with the next one right
// after it (object_stream::whole_ahead()).
struct whole_object {
  std::span<const std::byte> bytes;  // the object, in the payload
  std::uint32_t type = 0;
  std::uint32_t before = 0;  // the pad bytes before it (its predecessor's)
  std::uint32_t after = 0;   // the pad bytes after it
  object_flags flags = object_flags::none;
};

class object_stream {
public:
  object_stream(container_reader containers, const reader_options& options);
  object_stream(object_stream&&) noexcept = default;
  object_stream& operator=(object_stream&&) noexcept = default;
  object_stream(const object_stream&) = delete;
  object_stream& operator=(const object_stream&) = delete;
  ~object_stream() = default;

  // Frames the next object, or does nothing when one is framed. False at
  // the end of the stream. An error names the container, the stream offset
  // and the object index; in strict mode, and after errc::truncated or an
  // I/O error in both modes, the stream is then at its end. In recovery
  // mode a damaged object or container is reported once and the next
  // call searches on after it; an object that runs past the end of the
  // stream, or into a damaged container, is searched past at once
  // (errc::corrupt_object when a later object is found in its bytes, else
  // errc::truncated or the container error), and the next call frames what
  // the search found; the container error then follows those objects.
  [[nodiscard]] result<bool> frame();
  // The framed object.
  [[nodiscard]] const framed_object& framed() const noexcept { return framed_; }
  // The framed object's first min(osz, 40) bytes; valid until the next call
  // of any non-const member other than adopt_crossing() and finish(), or the
  // stream's move or destruction. Before take() or discard(), when the
  // current payload holds them all and the carry is empty, they are a view
  // into that payload, which the next container's load replaces, or into a
  // replay, which drop_replay() frees (from refill() or take_barrier());
  // else a copy in the stream.
  [[nodiscard]] result<std::span<const std::byte>> header_bytes();
  // The framed object's osz bytes; valid until the next call of any member
  // but framed() and release(). Its padding_anomaly flag is known once this
  // returns: the bytes after it are looked at before it is handed out.
  [[nodiscard]] result<std::span<const std::byte>> take();
  // Passes over the framed object's bytes. Strict mode keeps none of them;
  // recovery mode keeps them as take() does, since an object that runs past
  // the end of the stream or into a damaged container is searched.
  [[nodiscard]] result<void> discard();
  // After take() or discard() returned: moves past the object.
  void release() noexcept;

  // The step nearly every object of a log of small objects takes: true, with
  // `o` filled in, when no object is framed, nothing but the current payload
  // is held, and that payload holds the next object whole, its size within
  // the cap, and after it its type's pad and the next object's signature.
  // frame(), take() (or discard()) and release() then would all succeed
  // without loading anything, give these bytes, type and flags, and set no
  // flag; whole_pass() leaves the stream as they do. Every byte looked at is
  // checked to lie in the payload first. It changes nothing, so a peek needs
  // no more, and a call that stops after it (an allocation failure) has not
  // moved the stream. False means nothing about the object: the steps above
  // decide it, and report what is wrong with it.
  [[nodiscard]] bool whole_ahead(whole_object& o) const noexcept;
  // Moves past the object whole_ahead() just found.
  void whole_pass(const whole_object& o) noexcept;

  // Starts the stream `offset` bytes into the payload of its first
  // container, which must be the one at `container_offset` (a validated seek
  // index entry, docs/format-notes.md §16): loads that container, before
  // anything else is read. False, the stream then at its end, when the
  // container reader gives no container, another one, or a payload of
  // fewer than `offset` bytes. At `offset` equal to the payload's size the
  // whole payload is consumed and the first object is framed from the
  // containers after it (none left: the stream ends there, with nothing
  // framed). From here on stream offsets count from that
  // payload's start and object indices from the object at `offset`, and
  // every error is flagged index_relative.
  [[nodiscard]] result<bool> start_inside(std::uint64_t container_offset, std::uint64_t offset);
  // Makes this a fresh stream over `containers`, with the same options:
  // every byte held, the carry, a replay, a pending container error, the
  // state, offsets, indices, flags and the tail claim are dropped as if the
  // stream had just been made; only the assembly buffer's allocation is
  // kept, so that a stream restarted for each entry of a metadata
  // enumeration (docs/format-notes.md §15) does not allocate per entry.
  // Not noexcept: the reader parts it makes can allocate (a debug build's
  // checked iterators); a throw leaves the stream as it was.
  void restart(container_reader containers);
  // The stream is at its end: frame() gives false from now on.
  [[nodiscard]] bool ended() const noexcept { return state_ == state::ended; }
  // An object is framed and not released yet: frame() returns true and
  // changes nothing.
  [[nodiscard]] bool holds_framed() const noexcept {
    return state_ == state::framed || state_ == state::taking || state_ == state::taken;
  }
  // Puts the stream at its end (after an error the reader returns); a
  // flagged crossing is dropped with the rest of the read.
  void finish() noexcept {
    state_ = state::ended;
    crossed_ = false;
  }

  // Positions the recovery search examined so far.
  [[nodiscard]] std::uint64_t search_positions() const noexcept { return search_positions_; }
  // The payload bytes its container reader yielded so far, when that is a
  // strict region reader (container_reader::payload_yielded()).
  [[nodiscard]] std::uint64_t payload_yielded() const noexcept { return containers_.payload_yielded(); }

  // The tail claim (docs/format-notes.md §15). It falls only when an object
  // that starts before 0x48 and runs past it comes back whole when read on
  // past 0x48, as in a read of the whole file: the object is framed once the
  // stream holds the payload at 0x48, and its end lies within the payload
  // bytes after 0x48 (claimed_tail::after_size), or it was read whole.
  //
  // allow_extension(): the containers' data end is 0x48. The stream reads
  // the data region as a stream over it alone would, except where an object
  // starting before 0x48 would come back whole past it (its size and, for a
  // header cut by 0x48, its first bytes judged over the bytes held and
  // after_head): there it moves the containers' end to the file's end and
  // reads on as a stream over the whole file does. Positions at or past 0x48
  // never start an object of the data region: until the claim falls (for
  // instance when the source fails past 0x48 before the object that made
  // the move is read whole), the read ends at 0x48 (with the pending
  // container or source error, which then ends the stream in both modes),
  // and a padding decision does not flag a start at or past it, as a read
  // of the region alone would not. Nothing past 0x48 is read until the move
  // is made, so no view handed out depends on it.
  void allow_extension(const claimed_tail& claim) noexcept {
    claim_ = claim;
    extend_to_ = claim.file_end;
  }
  // allow_extension() for a claim whose offset is not yet known to be a
  // container boundary: the containers' data end is the file's end, and the
  // containers' scan decides (container_reader::watch_boundary()). When it
  // lands on 0x48 the stream is from that step on the one allow_extension()
  // describes; when it does not, the claim is forgotten in the same step and
  // the stream is one over the whole file.
  void await_claim(const claimed_tail& claim) noexcept {
    allow_extension(claim);
    containers_.watch_boundary(claim.tail_offset);
  }
  // What the scan found of an awaited claim's offset; empty while undecided.
  [[nodiscard]] const std::optional<walk_stop>& claim_boundary() const noexcept { return containers_.boundary(); }
  // An awaited claim decided by a walk of the same containers.
  void claim_decided(bool landed) noexcept {
    containers_.boundary_decided(landed);
    if (!landed) {
      forget_claim();
    }
  }
  // The claim fell (see above); stays true.
  [[nodiscard]] bool claim_refuted() const noexcept { return refuted_; }
  // A stream started by start_inside() never makes the claim fall: it
  // started at a seek index entry, which may not name an object boundary of
  // the file's object stream, so an object it frames may be one a read from
  // the first object never frames (docs/format-notes.md §16). Where the
  // claim would fall it is flagged instead, and the stream reads on as a
  // stream whose claim fell (fenced()) until the caller decides before
  // anything after the flag is handed out: adopt_crossing() makes the fall
  // (when a read from the first object makes it too), end_at_claim() ends
  // the stream there.
  [[nodiscard]] bool crossing_pending() const noexcept { return crossed_ && !refuted_; }
  void adopt_crossing() noexcept {
    if (crossed_) {
      refuted_ = true;
    }
  }
  // crossing_pending() and the claim stands: the stream ends before the
  // object that runs past 0x48, as a read of the data region alone ends at
  // an object cut by its end; returns that error (errc::truncated, at the
  // object), and the flag is cleared. The object's bytes, any taken
  // included, are not handed out.
  [[nodiscard]] error end_at_claim();

private:
  // Tests read the stream's position (front, bytes held, state, flags)
  // through it; defined only in the tests.
  friend struct object_stream_probe;

  static constexpr std::size_t carry_capacity = 64;
  // The bytes after an object looked at to decide where the next one
  // starts: a "LOBJ" at any of the four positions after it.
  static constexpr std::size_t lookahead = 7;

  enum class state { gap, framed, taking, taken, ended };

  struct origin {
    std::uint64_t container_offset = 0;
    bool length_mismatch = false;
  };
  // The origin of the bytes from stream offset `start` on (until the next
  // run's start), in 16 bytes: the container offset with the length
  // mismatch in its top bit (a file offset is below 2^63:
  // container_reader::open refuses a data end at or beyond it). A run is
  // kept per container an object spans, and
  // a container is at least 33 file bytes, so the runs' vector, even
  // doubled, stays below the file's size.
  struct origin_run {
    static constexpr std::uint64_t mismatch_bit = std::uint64_t{1} << 63;
    std::uint64_t start = 0;
    std::uint64_t packed = 0;
    origin_run(std::uint64_t at, const origin& where) noexcept
        : start(at), packed(where.container_offset | (where.length_mismatch ? mismatch_bit : 0)) {}
    [[nodiscard]] std::uint64_t container_offset() const noexcept { return packed & ~mismatch_bit; }
    [[nodiscard]] origin where() const noexcept { return origin{container_offset(), (packed & mismatch_bit) != 0}; }
  };
  static_assert(sizeof(origin_run) == 16);

  // allow_extension()'s move is still possible and the containers ended at
  // their data end with no container error pending: every byte of the data
  // region still ahead is held, and the bytes held end at 0x48.
  [[nodiscard]] bool extendable() const noexcept;
  // Makes allow_extension()'s move when extendable(); true when made.
  bool extend() noexcept;
  // The claim was never one: the stream reads as one made without it.
  void forget_claim() noexcept {
    claim_ = {};
    extend_to_ = 0;
  }
  // extendable(): the byte `i` positions from the front, over the bytes held
  // and then after_head; false when neither holds it.
  [[nodiscard]] bool byte_across(std::size_t i, std::byte& out) const noexcept;
  // extendable(): "LOBJ" at `i` over the bytes held and after_head.
  [[nodiscard]] bool lobj_across(std::size_t i) const noexcept;
  // extendable(): an object of `osz` bytes starting at stream offset
  // `start` runs past 0x48 and ends within the payload after it.
  [[nodiscard]] bool whole_past(std::uint64_t start, std::uint64_t osz) const noexcept;
  // extendable(): the header at `i` (< buffered()), over the bytes held and
  // after_head, passes the frame's checks (signature, size within [16, cap])
  // or, when `searched`, plausible()'s, and its object is whole_past().
  [[nodiscard]] bool whole_across(std::size_t i, bool searched) const noexcept;
  // extendable(): whole_across() at `from` (the frame's checks unless
  // `searched`), or in recovery mode, whose search tries each position, at
  // a position after it with plausible()'s checks.
  [[nodiscard]] bool whole_across_from(std::size_t from, bool searched) const noexcept;
  // The framed object starts before the payload at 0x48, which the stream
  // has loaded, and runs past it: the claim falls when the object was read
  // whole (`whole`) or ends within the payload after 0x48.
  void note_crossing(bool whole) noexcept;
  // The move was made and the claim has not fallen: the stream offset of
  // 0x48 is the data region's end for every object start. A relative
  // stream's flagged crossing counts as a fall here, so that until the
  // caller decides it reads on exactly as after one (and ends before
  // handing anything out when the claim stands: end_at_claim()).
  [[nodiscard]] bool fenced() const noexcept { return fence_.has_value() && !refuted_ && !crossed_; }
  // fenced(), and the byte `i` positions from the front lies at or past 0x48.
  [[nodiscard]] bool past_fence(std::size_t i) const noexcept { return fenced() && stream_pos_ + i >= *fence_; }
  // The read meets 0x48 while fenced(): the pending container or source
  // error (which then ends the stream), else the end of the stream.
  [[nodiscard]] result<bool> end_at_fence();

  // Bytes from the front of the stream that are held: the carry, then the
  // rest of the current payload.
  [[nodiscard]] std::size_t buffered() const noexcept;
  [[nodiscard]] std::byte at(std::size_t i) const noexcept;
  // Copies the bytes `from` to `from + out.size()` (all held: at most
  // buffered(), else an internal error) into `out`: the bytes at() gives,
  // a piece of memory at a time (a fixed extent copies a fixed size).
  template <std::size_t Extent>
  void copy_out(std::size_t from, std::span<std::byte, Extent> out) const noexcept;
  [[nodiscard]] origin origin_at(std::size_t i) const noexcept;
  // The bytes at the front that lie in one piece of memory.
  [[nodiscard]] std::span<const std::byte> front_piece() const noexcept;
  void consume(std::size_t n) noexcept;
  // Holds at least n (<= 64) bytes from the front when the stream has them,
  // loading containers as needed; returns min(n, held). Fewer means the
  // stream ended or a container failed (barrier_ holds its error).
  std::size_t ensure(std::size_t n);
  // ensure()'s loading, called only when fewer than n bytes are held.
  std::size_t refill(std::size_t n);
  // Reports the container error held in barrier_ and applies it: in
  // recovery mode a damaged container drops the bytes held (an object that
  // ran into it was searched first) and the replay, and the search restarts
  // at the next payload; else the end.
  [[nodiscard]] error take_barrier();
  // A container error held in barrier_ that recovery mode steps over (none
  // while fenced(): the containers after 0x48 are not the data region's).
  [[nodiscard]] bool barrier_recoverable() const noexcept;
  // True when the bytes held are all the stream will give before its end
  // or before an error that ends it: no container can be loaded any more.
  [[nodiscard]] bool final_bytes() const noexcept;
  // True when no byte can join the bytes held: final_bytes(), or a pending
  // container error that recovery mode steps over (the bytes after it are
  // another span of the stream).
  [[nodiscard]] bool bounded() const noexcept;
  // Frees the replay and its origins (and the front, if it is the replay).
  void drop_replay() noexcept;
  // "object of N bytes runs past the end of the stream", or "into a damaged
  // container" while one that recovery mode steps over is pending.
  [[nodiscard]] std::string cut_message(std::uint32_t object_size) const;
  [[nodiscard]] bool lobj_at(std::size_t i) const noexcept;
  [[nodiscard]] bool plausible() const noexcept;
  // Recovery mode, the object at the front (whose start error `err`
  // reports) running past the bytes held, with bounded(): the search runs
  // from the byte after the front over the bytes held. Returns `err` as
  // errc::corrupt_object when a plausible header is found (the next frame
  // starts there); else `err` itself (errc::truncated) with the stream at
  // its end, or the pending container error (take_barrier()). Reads only
  // bytes held, so it neither allocates nor throws.
  [[nodiscard]] error search_after_cut(error err) noexcept;
  // Recovery mode, take() having copied every byte the stream gives for an
  // object before its end or a damaged container: those bytes, kept in the
  // assembly buffer, become the replay and are searched (search_after_cut).
  // Builds its error first, the only step that can throw.
  [[nodiscard]] error replay_cut();
  // Recovery mode: records the origin of the n bytes at the front, which
  // the object being taken is about to copy, so that a replay of them
  // knows their containers (origin_at(): a replay at the front keeps its
  // own runs).
  void note_origins(std::size_t n);
  // Moves the front to the next plausible object header (true) or to the
  // end of the stream (false).
  [[nodiscard]] result<bool> search();
  // Decides where the object after the one just taken starts, and whether
  // that is an anomaly.
  void decide_gap();
  [[nodiscard]] error make_error(errc code, std::string message, std::uint64_t file_offset,
                                 std::uint64_t stream_offset) const;
  // Grows the assembly buffer to hold `need` bytes, keeping the first
  // `keep`, for an object of `limit` bytes. Geometric (twice the bytes
  // kept) for linear copying, but never past `limit`, nor past what the
  // file can still provide: the bytes kept and held when no container can
  // come any more; those plus the file bytes the container scan has not
  // reached while every container so far was stored (a stored payload is
  // never longer than its container). Once a compressed container was seen
  // a later payload can be longer than its file bytes, and the bound is
  // twice the bytes kept (never less than `need`).
  void grow(std::size_t keep, std::size_t need, std::size_t limit);

  container_reader containers_;
  std::uint64_t max_object_size_;
  bool recover_;

  state state_ = state::gap;
  bool search_ = false;     // the next frame searches for a plausible header first
  std::size_t gap_skip_ = 0;  // bytes before the next object (its predecessor's pad)

  std::array<std::byte, carry_capacity> carry_{};
  std::array<origin, carry_capacity> carry_origin_{};
  std::size_t carry_begin_ = 0;
  std::size_t carry_end_ = 0;
  std::span<const std::byte> cur_;
  std::size_t cur_pos_ = 0;
  origin cur_origin_;
  // Recovery mode: the bytes of an object that ran past the end of the
  // stream or into a damaged container, kept and searched (cur_ points into
  // it; the carry is empty and no container is loaded while it is the
  // front). Their origins come from replay_runs_. Dropped when the stream
  // goes on after the damaged container (take_barrier()).
  std::unique_ptr<std::byte[]> replay_;
  std::vector<origin_run> replay_runs_;
  // Recovery mode: the origins of the bytes the object being taken copied.
  std::vector<origin_run> object_runs_;
  bool compressed_seen_ = false;  // a compressed container was loaded
  bool stream_end_ = false;
  std::optional<error> barrier_;
  std::uint64_t stream_pos_ = 0;  // stream offset of the front

  framed_object framed_;
  std::uint64_t next_index_ = 0;
  std::size_t taken_ = 0;
  bool discarding_ = false;
  bool zero_copy_ = false;
  std::span<const std::byte> out_;
  std::unique_ptr<std::byte[]> buf_;
  std::size_t buf_capacity_ = 0;
  std::array<std::byte, max_common_header> head_{};

  std::uint64_t search_positions_ = 0;
  bool relative_ = false;  // started by start_inside(): errors are flagged index_relative

  // The closing tail claim (allow_extension()).
  claimed_tail claim_;                 // tail_offset 0: no claim
  std::uint64_t extend_to_ = 0;        // the file's end while the move is allowed; 0 otherwise
  std::optional<std::uint64_t> fence_;  // 0x48's stream offset, once the move is made
  std::optional<std::uint64_t> claim_stream_offset_;  // where the payload at 0x48 starts, once loaded
  bool refuted_ = false;
  bool crossed_ = false;  // a relative stream met an object that would make the claim fall
};

inline bool object_stream::whole_ahead(whole_object& o) const noexcept {
  // Left to the steps of their own: an object already framed or the stream
  // at its end; a recovery search; bytes in the carry (an object or its
  // header crossing containers); a replay (its bytes have origins of their
  // own); and a tail claim whose 0x48 the stream has loaded or moved past
  // (fence_, claim_stream_offset_), the only time an object can make the
  // claim fall (note_crossing()) or start past the data region's end
  // (past_fence()). A payload at or past 0x48 sets the second when it is
  // loaded, so the first decides nothing alone. Nor is a stream known that
  // needs either: an object in one payload never crosses 0x48, and framing
  // the object the move was made for drops the claim. Kept, to fail closed.
  if (state_ != state::gap || search_ || carry_begin_ != carry_end_ || replay_ != nullptr || fence_.has_value() ||
      claim_stream_offset_.has_value()) {
    return false;
  }
  const std::size_t before = gap_skip_;  // at most 3 (decide_gap())
  const std::size_t rest = cur_.size() - cur_pos_;  // cur_pos_ <= cur_.size() always
  if (rest < before + object_base_header_size) {
    return false;
  }
  const std::size_t held = rest - before;  // at least the 16 bytes of a base header
  const std::byte* const at = cur_.data() + cur_pos_ + before;
  std::uint32_t signature = 0;
  std::uint32_t osz = 0;
  std::uint32_t type = 0;
  std::memcpy(&signature, at, sizeof signature);
  std::memcpy(&osz, at + 8, sizeof osz);
  std::memcpy(&type, at + 12, sizeof type);
  // As frame(): the signature, and a size of at least 16 within the cap.
  // Then the object and the `lookahead` bytes after it, so that take()
  // would hand it out where it lies and decide_gap() load nothing; they
  // hold the pad (at most 3 bytes) and the next signature (4).
  static_assert(lookahead >= 3 + sizeof signature);
  if (signature != object_signature_le || osz < object_base_header_size || osz > max_object_size_ || held < osz ||
      held - osz < lookahead) {
    return false;
  }
  const std::uint32_t after = inner_pad(type, osz);
  std::memcpy(&signature, at + osz + after, sizeof signature);
  if (signature != object_signature_le) {
    return false;  // the padding tolerance, or damage: decide_gap() and the next frame
  }
  o.bytes = std::span<const std::byte>{at, osz};
  o.type = type;
  o.before = static_cast<std::uint32_t>(before);
  o.after = after;
  o.flags = cur_origin_.length_mismatch ? object_flags::container_length_mismatch : object_flags::none;
  return true;
}

inline void object_stream::whole_pass(const whole_object& o) noexcept {
  const std::size_t n = o.before + o.bytes.size();  // in the payload (whole_ahead())
  cur_pos_ += n;
  stream_pos_ += n;
  gap_skip_ = o.after;
  ++next_index_;
}

}  // namespace blfx::detail

#endif
