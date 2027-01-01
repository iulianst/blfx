// Objects framed across container payloads (docs/format-notes.md §5 to §7).
#include "object_stream.hpp"

#include "inner_padding.hpp"

#include "../internal_error.hpp"
#include "../result_util.hpp"

#include <blfx/endian.hpp>

#include <algorithm>
#include <cstring>
#include <limits>
#include <string>
#include <utility>

namespace blfx::detail {

namespace {

constexpr std::uint32_t header_v1_size = 32;  // versions 1 and 3 (CAN_and_General §3.1.4, §3.1.6)
constexpr std::uint32_t header_v2_size = 40;  // version 2 (CAN_and_General §3.1.5)

// An object's signature (CAN_and_General §3.1.3; docs/format-notes.md §6).
constexpr std::array<std::byte, 4> object_signature{std::byte{'L'}, std::byte{'O'}, std::byte{'B'}, std::byte{'J'}};

std::string hex(std::uint64_t v) {
  constexpr char digits[] = "0123456789abcdef";
  std::string s;
  do {
    s.insert(s.begin(), digits[v & 0xF]);
    v >>= 4;
  } while (v != 0);
  return "0x" + s;
}

std::uint32_t u16_at(const std::array<std::byte, 16>& b, std::size_t i) noexcept {
  return std::to_integer<std::uint32_t>(b[i]) | (std::to_integer<std::uint32_t>(b[i + 1]) << 8);
}

std::uint32_t u32_at(const std::array<std::byte, 16>& b, std::size_t i) noexcept {
  return u16_at(b, i) | (u16_at(b, i + 2) << 16);
}

}  // namespace

decoded_header decode_common_header(std::span<const std::byte> first, std::uint32_t object_size) noexcept {
  decoded_header d;
  d.body_offset = decode_common_header_into(d.header, first, object_size);
  return d;
}

decoded_header decode_header_as(std::span<const std::byte> first, std::uint32_t object_size,
                                 std::uint16_t version) noexcept {
  decoded_header d;
  d.body_offset = decode_header_into(d.header, first, object_size, version);
  return d;
}

std::size_t decode_common_header_into(object_header& header, std::span<const std::byte> first,
                                      std::uint32_t object_size) noexcept {
  return decode_header_into(header, first, object_size, load_le<std::uint16_t>(first, 6).value_or(0));
}

std::size_t decode_header_into(object_header& header, std::span<const std::byte> first, std::uint32_t object_size,
                               std::uint16_t version) noexcept {
  // Each path assigns every field once (those the version does not hold as
  // zero or empty), so `header`'s old content never shows through.
  // The base header (CAN_and_General §3.1.3): signature, header size, header
  // version, object size, object type.
  header.signature = load_le<std::uint32_t>(first, 0).value_or(0);
  header.header_size = load_le<std::uint16_t>(first, 4).value_or(0);
  header.header_version = load_le<std::uint16_t>(first, 6).value_or(0);
  header.object_size = load_le<std::uint32_t>(first, 8).value_or(0);
  header.object_type_raw = load_le<std::uint32_t>(first, 12).value_or(0);
  if ((version == 1 || version == 3) && object_size >= header_v1_size && first.size() >= header_v1_size) {
    // Versions 1 and 3: flags, client index (version 3: static part size),
    // object version, 64-bit timestamp.
    header.flags = load_le<std::uint32_t>(first, 16).value_or(0);
    header.client_index_or_static_size = load_le<std::uint16_t>(first, 20).value_or(0);
    header.timestamp_status = 0;
    header.object_version = load_le<std::uint16_t>(first, 22).value_or(0);
    header.timestamp = load_le<std::uint64_t>(first, 24).value_or(0);
    header.original_timestamp.reset();
    return header_v1_size;
  }
  if (version == 2 && object_size >= header_v1_size && first.size() >= header_v1_size) {
    // Version 2: flags, timestamp status, a reserved byte, object version,
    // timestamp, all inside the first 32 bytes, so decoded from 32 bytes on
    // (the reference library reads the flags and the timestamp of any
    // object of 32 bytes or more, format-notes §9); the original timestamp
    // only when the whole 40-byte header is there. The body follows the
    // whole header; an object of 32 to 39 bytes keeps its body from +16.
    header.flags = load_le<std::uint32_t>(first, 16).value_or(0);
    header.client_index_or_static_size = 0;
    header.timestamp_status = load_le<std::uint8_t>(first, 20).value_or(0);
    header.object_version = load_le<std::uint16_t>(first, 22).value_or(0);
    header.timestamp = load_le<std::uint64_t>(first, 24).value_or(0);
    if (object_size >= header_v2_size && first.size() >= header_v2_size) {
      header.original_timestamp = load_le<std::uint64_t>(first, 32).value_or(0);
      return header_v2_size;
    }
    header.original_timestamp.reset();
    return object_base_header_size;
  }
  header.flags = 0;
  header.client_index_or_static_size = 0;
  header.timestamp_status = 0;
  header.object_version = 0;
  header.timestamp = 0;
  header.original_timestamp.reset();
  return object_base_header_size;
}

object_stream::object_stream(container_reader containers, const reader_options& options)
    : containers_(std::move(containers)),
      max_object_size_(options.max_object_size),
      recover_(options.recovery == recovery_mode::recover) {}

void object_stream::restart(container_reader containers) {
  reader_options options;
  options.max_object_size = static_cast<std::size_t>(max_object_size_);
  options.recovery = recover_ ? recovery_mode::recover : recovery_mode::strict;
  // Made first: a throw from the construction leaves this stream as it
  // was, its buffer and capacity together.
  object_stream fresh(std::move(containers), options);
  fresh.buf_ = std::move(buf_);
  fresh.buf_capacity_ = buf_capacity_;
  *this = std::move(fresh);
}

std::size_t object_stream::buffered() const noexcept {
  return (carry_end_ - carry_begin_) + (cur_.size() - cur_pos_);
}

std::byte object_stream::at(std::size_t i) const noexcept {
  const std::size_t held = carry_end_ - carry_begin_;
  return i < held ? carry_[carry_begin_ + i] : cur_[cur_pos_ + (i - held)];
}

template <std::size_t Extent>
void object_stream::copy_out(std::size_t from, std::span<std::byte, Extent> out) const noexcept {
  const std::size_t total = buffered();
  if (from > total || total - from < out.size()) {
    internal_error("a copy from the stream's front past the bytes held");
  }
  // The carry's part (bytes below `held`), then the current payload's: the
  // pieces at() reads byte by byte.
  const std::size_t held = carry_end_ - carry_begin_;
  if (held == 0) {
    std::copy_n(cur_.begin() + static_cast<std::ptrdiff_t>(cur_pos_ + from), out.size(), out.begin());
    return;
  }
  std::size_t done = 0;
  if (from < held) {
    done = std::min(held - from, out.size());
    std::copy_n(carry_.begin() + static_cast<std::ptrdiff_t>(carry_begin_ + from), done, out.begin());
  }
  if (done < out.size()) {
    const std::size_t in_cur = from + done - held;  // from + done >= held here
    std::copy_n(cur_.begin() + static_cast<std::ptrdiff_t>(cur_pos_ + in_cur), out.size() - done,
                out.begin() + static_cast<std::ptrdiff_t>(done));
  }
}

object_stream::origin object_stream::origin_at(std::size_t i) const noexcept {
  const std::size_t held = carry_end_ - carry_begin_;
  if (i < held) {
    return carry_origin_[carry_begin_ + i];
  }
  if (replay_ && !replay_runs_.empty()) {
    // The last run starting at or before the byte's stream offset; the
    // first run starts at the replay's first byte.
    const std::uint64_t at_offset = stream_pos_ + i;
    auto it = std::upper_bound(replay_runs_.begin(), replay_runs_.end(), at_offset,
                               [](std::uint64_t v, const origin_run& r) { return v < r.start; });
    return it == replay_runs_.begin() ? replay_runs_.front().where() : std::prev(it)->where();
  }
  return cur_origin_;
}

std::span<const std::byte> object_stream::front_piece() const noexcept {
  if (carry_end_ != carry_begin_) {
    return {carry_.data() + carry_begin_, carry_end_ - carry_begin_};
  }
  return cur_.subspan(cur_pos_);
}

void object_stream::consume(std::size_t n) noexcept {
  const std::size_t from_carry = std::min(n, carry_end_ - carry_begin_);
  carry_begin_ += from_carry;
  if (carry_begin_ == carry_end_) {
    carry_begin_ = 0;
    carry_end_ = 0;
  }
  cur_pos_ += n - from_carry;  // n <= buffered(), so this stays within cur_
  stream_pos_ += n;
}

std::size_t object_stream::ensure(std::size_t n) {
  // The common case (most frames, most looks past an object): the n bytes
  // are held, so refill()'s loop would not run and min(n, held) is n. The
  // loading stays out of line, so this test costs no call frame of its own.
  const std::size_t held = buffered();
  if (held >= n) {
    return n;
  }
  return refill(n);
}

std::size_t object_stream::refill(std::size_t n) {
  while (buffered() < n && !stream_end_ && !barrier_) {
    // The rest of the current payload moves into the carry before the next
    // container replaces it: held + rest < n <= 64 bytes. It is committed
    // before the container reader runs, so a throw there loses nothing.
    const std::size_t held = carry_end_ - carry_begin_;
    if (carry_begin_ != 0) {
      std::copy(carry_.begin() + static_cast<std::ptrdiff_t>(carry_begin_),
                carry_.begin() + static_cast<std::ptrdiff_t>(carry_end_), carry_.begin());
      std::copy(carry_origin_.begin() + static_cast<std::ptrdiff_t>(carry_begin_),
                carry_origin_.begin() + static_cast<std::ptrdiff_t>(carry_end_), carry_origin_.begin());
      carry_begin_ = 0;
      carry_end_ = held;
    }
    const std::span<const std::byte> rest = cur_.subspan(cur_pos_);
    // A replay is the front here only after a tail claim's move
    // (allow_extension()): it ends at 0x48, and its last bytes go into the
    // carry with their own origins; it is dropped, since the stream goes on
    // after it. Otherwise a container error or the stream's end is pending
    // while a replay is the front, and take_barrier() drops it.
    const bool from_replay = replay_ && cur_.data() == replay_.get();
    std::copy(rest.begin(), rest.end(), carry_.begin() + static_cast<std::ptrdiff_t>(held));
    if (from_replay) {
      for (std::size_t i = 0; i < rest.size(); ++i) {
        carry_origin_[held + i] = origin_at(held + i);
      }
    } else {
      std::fill_n(carry_origin_.begin() + static_cast<std::ptrdiff_t>(held), rest.size(), cur_origin_);
    }
    carry_end_ = held + rest.size();
    cur_ = {};
    cur_pos_ = 0;
    if (from_replay) {
      drop_replay();
    }

    auto next = containers_.next();
    if (const auto& boundary = containers_.boundary(); boundary && boundary->what != walk_stop::kind::landed) {
      forget_claim();  // before anything below asks about it
    }
    if (!next) {
      barrier_.emplace(std::move(next).error());
      break;
    }
    const auto& got = next.value();
    if (!got) {
      stream_end_ = true;
      break;
    }
    // Every byte before this payload is held in the carry or was consumed.
    if (claim_.tail_offset != 0 && !claim_stream_offset_ && got->file_offset >= claim_.tail_offset) {
      claim_stream_offset_ = stream_pos_ + buffered();
    }
    cur_ = got->payload;
    cur_origin_ = origin{got->file_offset, got->length_mismatch};
    compressed_seen_ = compressed_seen_ || got->method != method_stored;
  }
  return std::min(n, buffered());
}

bool object_stream::barrier_recoverable() const noexcept {
  return barrier_ && recover_ && !fenced() &&
         (barrier_->code == errc::corrupt_container || barrier_->code == errc::unsupported_compression);
}

bool object_stream::final_bytes() const noexcept {
  if (barrier_) {
    // A container error recovery mode steps over is followed by more of the
    // stream; any other ends the stream after the bytes held.
    return !barrier_recoverable();
  }
  // A data end that a tail claim may still move past (allow_extension()) is
  // final here: the decisions that could differ over the whole file ask
  // whole_past() first.
  return stream_end_ || containers_.exhausted();
}

bool object_stream::extendable() const noexcept {
  return extend_to_ != 0 && !barrier_ && containers_.at_data_end();
}

bool object_stream::extend() noexcept {
  if (!extendable() || !containers_.extend_to(extend_to_)) {
    return false;
  }
  fence_ = stream_pos_ + buffered();  // the bytes held end at 0x48
  extend_to_ = 0;
  stream_end_ = false;  // the claim falls when the object it was made for is framed or read (note_crossing())
  return true;
}

bool object_stream::byte_across(std::size_t i, std::byte& out) const noexcept {
  const std::size_t held = buffered();
  if (i < held) {
    out = at(i);
    return true;
  }
  if (i - held < claim_.after_head_size) {
    out = claim_.after_head[i - held];
    return true;
  }
  return false;
}

bool object_stream::lobj_across(std::size_t i) const noexcept {
  for (std::size_t k = 0; k < object_signature.size(); ++k) {
    std::byte b{};
    if (!byte_across(i + k, b) || b != object_signature[k]) {
      return false;
    }
  }
  return true;
}

bool object_stream::whole_past(std::uint64_t start, std::uint64_t osz) const noexcept {
  if (!extendable()) {
    return false;
  }
  // The bytes held end at 0x48; offsets are below 2^63 and osz below 2^32.
  const std::uint64_t end = stream_pos_ + buffered();
  if (start >= end || osz <= end - start) {
    return false;  // starts at or past 0x48, or ends before it
  }
  return osz - (end - start) <= claim_.after_size;
}

bool object_stream::whole_across(std::size_t i, bool searched) const noexcept {
  if (!extendable() || i >= buffered()) {
    return false;
  }
  std::array<std::byte, 16> b{};
  for (std::size_t k = 0; k < b.size(); ++k) {
    if (!byte_across(i + k, b[k])) {
      return false;  // too few bytes for a header in the whole file
    }
  }
  const std::uint32_t header_size = u16_at(b, 4);
  const std::uint32_t version = u16_at(b, 6);
  const std::uint32_t osz = u32_at(b, 8);
  if (!lobj_across(i) || osz < object_base_header_size || osz > max_object_size_) {
    return false;
  }
  if (searched && ((header_size != 16 && header_size != 32 && header_size != 40) || version < 1 || version > 3 ||
                   osz < header_size)) {
    return false;
  }
  return whole_past(stream_pos_ + i, osz);
}

bool object_stream::whole_across_from(std::size_t from, bool searched) const noexcept {
  for (std::size_t i = from; i < buffered(); ++i) {
    if (whole_across(i, searched || i != from)) {
      return true;
    }
    if (!recover_) {
      return false;  // strict mode frames at `from` only
    }
  }
  return false;
}

void object_stream::note_crossing(bool whole) noexcept {
  if (refuted_ || crossed_ || !claim_stream_offset_) {
    return;
  }
  // The object's size is below 2^32 and its offset below 2^63: no wrap.
  const std::uint64_t at_claim = *claim_stream_offset_;
  const std::uint64_t end = framed_.stream_offset + framed_.object_size;
  if (framed_.stream_offset < at_claim && end > at_claim && (whole || end - at_claim <= claim_.after_size)) {
    // A stream started at an index entry only flags it (crossing_pending()).
    (relative_ ? crossed_ : refuted_) = true;
  }
}

error object_stream::end_at_claim() {
  error e = make_error(errc::truncated,
                       "object of " + std::to_string(framed_.object_size) +
                           " bytes runs past the closing tail's offset, read from a seek index entry",
                       framed_.file_offset, framed_.stream_offset);
  finish();  // decided: the stream ends here, the flag cleared
  return e;
}

result<bool> object_stream::end_at_fence() {
  if (barrier_) {
    return fail(take_barrier());  // not recoverable while fenced(): the stream ends
  }
  state_ = state::ended;
  return false;
}

bool object_stream::bounded() const noexcept { return final_bytes() || barrier_recoverable(); }

void object_stream::drop_replay() noexcept {
  if (!replay_) {
    return;
  }
  if (cur_.data() == replay_.get()) {
    cur_ = {};
    cur_pos_ = 0;
  }
  replay_.reset();
  replay_runs_.clear();
}

error object_stream::take_barrier() {
  const bool recoverable = barrier_recoverable();
  error e = std::move(*barrier_);
  barrier_.reset();
  e.stream_offset = stream_pos_ + buffered();
  e.object_index = state_ == state::gap ? next_index_ : framed_.index;
  e.index_relative = relative_;
  if (recoverable) {
    // The bytes held before the damaged container are dropped (any object
    // that ran into it was searched first: search_after_cut()), and so is a
    // replay; the search for the next object starts at the next payload
    // (docs/format-notes.md §5).
    consume(buffered());
    drop_replay();
    state_ = state::gap;
    search_ = true;
    gap_skip_ = 0;
    taken_ = 0;
    discarding_ = false;
    zero_copy_ = false;
    out_ = {};
  } else {
    state_ = state::ended;
  }
  return e;
}

bool object_stream::lobj_at(std::size_t i) const noexcept {
  if (i > buffered() || buffered() - i < 4) {
    return false;
  }
  // With the carry empty every byte held is in the current payload
  // (buffered() == cur_.size() - cur_pos_), so the four bytes checked above
  // are cur_[cur_pos_ + i, cur_pos_ + i + 4): one compare. Otherwise they may lie in the
  // carry, the payload, or both.
  if (carry_end_ == carry_begin_) {
    return std::memcmp(cur_.data() + cur_pos_ + i, object_signature.data(), object_signature.size()) == 0;
  }
  return at(i) == std::byte{'L'} && at(i + 1) == std::byte{'O'} && at(i + 2) == std::byte{'B'} &&
         at(i + 3) == std::byte{'J'};
}

bool object_stream::plausible() const noexcept {
  // A header the recovery search may resume at: "LOBJ", header size 16, 32
  // or 40, header version 1, 2 or 3, a size that holds that header and is
  // within the cap, and that either fits in the bytes held or may continue
  // in a container still to come.
  if (buffered() < object_base_header_size || !lobj_at(0)) {
    return false;
  }
  std::array<std::byte, 16> b{};
  for (std::size_t i = 0; i < b.size(); ++i) {
    b[i] = at(i);
  }
  const std::uint32_t header_size = u16_at(b, 4);
  const std::uint32_t version = u16_at(b, 6);
  const std::uint32_t osz = u32_at(b, 8);
  if (header_size != 16 && header_size != 32 && header_size != 40) {
    return false;
  }
  if (version < 1 || version > 3) {
    return false;
  }
  if (osz < header_size || osz > max_object_size_) {
    return false;
  }
  const bool fits = osz <= buffered();
  // Or it runs past a claimed tail's 0x48 and comes back whole there.
  const bool more = (!stream_end_ && !barrier_ && !containers_.exhausted()) || whole_past(stream_pos_, osz);
  return fits || more;
}

result<bool> object_stream::search() {
  for (;;) {
    if (past_fence(0)) {
      return end_at_fence();
    }
    const std::size_t held = ensure(object_base_header_size);
    if (held < object_base_header_size) {
      if (barrier_) {
        return fail(take_barrier());
      }
      if (whole_across_from(0, true) && extend()) {
        continue;  // an object cut by a claimed tail's 0x48 that comes back whole past it
      }
      return false;  // the stream ends with no object after the damage
    }
    ++search_positions_;
    if (plausible()) {
      search_ = false;
      gap_skip_ = 0;
      return true;
    }
    consume(1);
  }
}

error object_stream::search_after_cut(error err) noexcept {
  // Every byte the stream gives before its end or before a pending container
  // error is held (bounded()), so nothing is loaded here, and a plausible
  // header must fit in the bytes held. The search moves strictly forward,
  // one position at a time.
  consume(1);
  state_ = state::gap;
  gap_skip_ = 0;
  search_ = false;
  taken_ = 0;
  discarding_ = false;
  zero_copy_ = false;
  out_ = {};
  // Positions at or past 0x48 while fenced() start no object of the data
  // region: the search stops before them.
  while (buffered() >= object_base_header_size && !past_fence(0)) {
    ++search_positions_;
    if (plausible()) {
      err.code = errc::corrupt_object;  // the object's size was wrong: a later object follows
      return err;
    }
    consume(1);
  }
  // The last positions before a claimed tail's 0x48 (fewer than 16 bytes):
  // a header there that comes back whole past 0x48 is found, as a search of
  // the whole file finds it (frame() then reads on past 0x48).
  for (std::size_t i = 0; extendable() && i < buffered(); ++i) {
    ++search_positions_;
    if (whole_across(i, true)) {
      consume(i);
      err.code = errc::corrupt_object;
      return err;
    }
  }
  if (barrier_) {
    // The container error: it ends the stream, or (recovery mode steps over
    // it) the search goes on at the next payload. An object cut by a damaged
    // container cannot be told from a wrong size, so only the container
    // error is reported.
    return take_barrier();
  }
  state_ = state::ended;
  return err;
}

std::string object_stream::cut_message(std::uint32_t object_size) const {
  return "object of " + std::to_string(object_size) + " bytes runs " +
         (barrier_recoverable() ? "into a damaged container" : "past the end of the stream");
}

error object_stream::replay_cut() {
  // Built first: the only step here that can throw.
  auto err = make_error(errc::truncated, cut_message(framed_.object_size), framed_.file_offset,
                        framed_.stream_offset);
  // The bytes taken, [object start, end of the stream or the damaged
  // container), become the front of the stream again; the assembly buffer
  // is handed over, not copied, so the replay is the buffer grow() already
  // sized for them (no new allocation). An earlier replay was dropped when
  // the stream left it (take_barrier()); the carry is empty (every byte
  // held was taken).
  replay_ = std::move(buf_);
  buf_capacity_ = 0;
  replay_runs_.swap(object_runs_);
  object_runs_.clear();
  cur_ = std::span<const std::byte>{replay_.get(), taken_};
  cur_pos_ = 0;
  stream_pos_ = framed_.stream_offset;
  return search_after_cut(std::move(err));
}

void object_stream::note_origins(std::size_t n) {
  // A run is added only for a container later than the last run's, so a
  // retry after a throw adds nothing twice (containers come in file order).
  const auto note = [this](std::uint64_t start, const origin& where) {
    if (object_runs_.empty() || where.container_offset > object_runs_.back().container_offset()) {
      object_runs_.emplace_back(start, where);
    }
  };
  const std::size_t held = carry_end_ - carry_begin_;
  if (held != 0) {
    for (std::size_t i = 0; i < n && i < held; ++i) {
      note(stream_pos_ + i, carry_origin_[carry_begin_ + i]);
    }
  } else if (n != 0 && replay_ && cur_.data() == replay_.get()) {
    // A replay at the front: its bytes keep the runs it recorded (origin_at()).
    note(stream_pos_, origin_at(0));
    for (const origin_run& run : replay_runs_) {
      if (run.start > stream_pos_ && run.start - stream_pos_ < n) {
        note(run.start, run.where());
      }
    }
  } else if (n != 0) {
    note(stream_pos_, cur_origin_);
  }
}

void object_stream::decide_gap() {
  // The type's pad (docs/format-notes.md §7). When the bytes after it do not
  // start an object and the stream has not ended within the seven bytes
  // that cover the four positions after this object, a position among them
  // that starts an object, with only zero bytes skipped, is taken and this
  // object is flagged. Only these four positions are tried. A stream that
  // ends sooner holds no object after this one (an object needs 16 bytes):
  // the frame at the pad then ends the stream on zero bytes, or reports it
  // cut there.
  const std::size_t pad = inner_pad(framed_.type, framed_.object_size);
  const std::size_t held = ensure(lookahead);
  std::size_t next = pad;
  bool anomaly = false;
  if (held < lookahead && extendable()) {
    // The data region ends `held` bytes on, at a claimed tail's 0x48. The
    // positions before it are tried as over the whole file (the bytes after
    // 0x48 are after_head); one at or past it never starts this region's
    // next object (format-notes §15). A start chosen there whose object
    // comes back whole past 0x48 makes the move now.
    if (held + claim_.after_head_size >= lookahead && !(pad < held && lobj_across(pad))) {
      for (std::size_t k = 0; k < 4 && k < held; ++k) {
        if (k == pad || !lobj_across(k)) {
          continue;
        }
        bool zeros = true;
        for (std::size_t i = 0; i < k; ++i) {
          zeros = zeros && at(i) == std::byte{0};
        }
        if (zeros) {
          next = k;
          anomaly = true;
          break;
        }
      }
    }
    if (anomaly && whole_across(next, false) && extend()) {
      ensure(lookahead);  // the payload at 0x48 replaces the current one: no view into it is out (take())
    }
  } else if (!lobj_at(pad) && held >= lookahead) {
    for (std::size_t k = 0; k < 4; ++k) {
      if (k == pad || !lobj_at(k)) {
        continue;
      }
      bool zeros = true;
      for (std::size_t i = 0; i < k; ++i) {
        zeros = zeros && at(i) == std::byte{0};
      }
      if (zeros) {
        next = k;
        anomaly = true;
        break;
      }
    }
  }
  // A start at or past 0x48 while fenced() (the data end moved, the claim
  // standing) is not a padding anomaly here: a read of the data region
  // alone ends cleanly before it (format-notes §15), and the next frame
  // ends the read there. The bytes before it are zero (above).
  if (anomaly && past_fence(next)) {
    anomaly = false;
  }
  gap_skip_ = next;
  if (anomaly) {
    framed_.flags = framed_.flags | object_flags::padding_anomaly;
  }
}

error object_stream::make_error(errc code, std::string message, std::uint64_t file_offset,
                                std::uint64_t stream_offset) const {
  const std::uint64_t index = state_ == state::gap ? next_index_ : framed_.index;
  return error{code, file_offset, stream_offset, index, relative_, std::move(message)};
}

result<bool> object_stream::start_inside(std::uint64_t container_offset, std::uint64_t offset) {
  if (state_ != state::gap || stream_pos_ != 0 || buffered() != 0 || barrier_ || stream_end_) {
    return fail(errc::invalid_state, "the stream has started");
  }
  auto next = containers_.next();
  if (!next) {
    state_ = state::ended;
    return fail(std::move(next).error());
  }
  const auto& got = next.value();
  // The offset is checked against the payload's size before it is used. An
  // offset equal to the size names the first byte of the containers after
  // this one (docs/format-notes.md §16): the whole payload is consumed and
  // the first object is framed from them.
  if (!got || got->file_offset != container_offset || offset > got->payload.size()) {
    state_ = state::ended;
    return false;
  }
  if (claim_.tail_offset != 0 && got->file_offset >= claim_.tail_offset) {
    claim_stream_offset_ = 0;  // not reached: the data region ends at 0x48
  }
  cur_ = got->payload;
  cur_origin_ = origin{got->file_offset, got->length_mismatch};
  compressed_seen_ = got->method != method_stored;
  relative_ = true;
  consume(static_cast<std::size_t>(offset));  // offset <= the payload's size, a size_t
  return true;
}

void object_stream::grow(std::size_t keep, std::size_t need, std::size_t limit) {
  if (need <= buf_capacity_) {
    return;
  }
  // Doubling the bytes held, never past the object's size: linear copying
  // over a whole object.
  const std::size_t doubled = keep > limit / 2 ? limit : keep * 2;
  std::size_t capacity = std::min(std::max(need, doubled), limit);
  // Never past what the file can still provide (docs/format-notes.md §5):
  // the bytes kept and held, plus, while every container so far was stored,
  // the file bytes the container scan has not reached. Each bound is at
  // least `need` (the bytes being copied are held). When it binds, it is
  // final for a file of stored containers; a compressed container after it
  // grows the buffer once more, by doubling from then on.
  const std::uint64_t in_memory = std::uint64_t{keep} + buffered();
  std::optional<std::uint64_t> most;
  if (final_bytes()) {
    most = in_memory;
  } else if (!compressed_seen_) {
    const std::uint64_t rest = containers_.remaining_bytes();
    most = rest > std::numeric_limits<std::uint64_t>::max() - in_memory ? std::numeric_limits<std::uint64_t>::max()
                                                                        : in_memory + rest;
  }
  if (most && *most < capacity) {
    capacity = std::max(need, static_cast<std::size_t>(*most));
  }
  auto fresh = std::make_unique_for_overwrite<std::byte[]>(capacity);
  std::copy_n(buf_.get(), keep, fresh.get());
  buf_ = std::move(fresh);
  buf_capacity_ = capacity;
}

result<bool> object_stream::frame() {
  switch (state_) {
    case state::framed:
    case state::taking:
    case state::taken:
      return true;
    case state::ended:
      return false;
    case state::gap:
      break;
  }
  if (search_) {
    auto found = search();
    if (!found) {
      return fail(std::move(found).error());
    }
    if (!found.value()) {
      state_ = state::ended;
      return false;
    }
  }

  // While fenced(), a frame position at or past 0x48 is the data region's
  // end (allow_extension()).
  if (past_fence(gap_skip_)) {
    auto end = end_at_fence();
    if (!end) {
      return fail(std::move(end).error());
    }
    return false;
  }

  // Step 1: 16 bytes at the frame position, else the end of the stream.
  const std::size_t skip = gap_skip_;
  std::size_t held = ensure(skip + object_base_header_size);
  if (held < skip + object_base_header_size && whole_across_from(skip, false) && extend()) {
    held = ensure(skip + object_base_header_size);  // an object cut by 0x48 that comes back whole past it
  }
  if (held < skip + object_base_header_size) {
    if (barrier_) {
      return fail(take_barrier());
    }
    bool zeros = true;
    for (std::size_t i = skip; i < held; ++i) {
      zeros = zeros && at(i) == std::byte{0};
    }
    if (zeros) {
      state_ = state::ended;  // trailing padding, or nothing
      return false;
    }
    auto err = make_error(errc::truncated,
                          std::to_string(held - skip) + " non-zero bytes after the last object, too few for an object",
                          origin_at(skip).container_offset, stream_pos_ + skip);
    state_ = state::ended;
    return fail(std::move(err));
  }

  // Steps 2 and 3: the signature, and a size of at least 16 within the cap.
  std::array<std::byte, 16> b{};
  copy_out(skip, std::span<std::byte, 16>{b});
  const std::uint32_t osz = u32_at(b, 8);
  const std::uint32_t type = u32_at(b, 12);
  const origin where = origin_at(skip);
  // The signature from the 16 bytes copied at the frame position (step 2,
  // docs/format-notes.md §6).
  const bool signature = std::memcmp(b.data(), object_signature.data(), object_signature.size()) == 0;
  if (!signature || osz < object_base_header_size || osz > max_object_size_) {
    std::string what = !signature ? "no object signature at stream offset " + hex(stream_pos_ + skip)
                       : osz < object_base_header_size
                           ? "object size " + std::to_string(osz) + " is below 16"
                           : "object size " + std::to_string(osz) + " is above the object cap of " +
                                 std::to_string(max_object_size_);
    auto err = make_error(errc::corrupt_object, std::move(what), where.container_offset, stream_pos_ + skip);
    if (recover_) {
      consume(skip + 1);  // the search starts at the byte after the damaged object's start
      search_ = true;
      gap_skip_ = 0;
    } else {
      state_ = state::ended;
    }
    return fail(std::move(err));
  }
  // An object cut by a claimed tail's 0x48 that comes back whole past it:
  // the stream reads on (allow_extension()).
  if (recover_ && osz > buffered() - skip && whole_past(stream_pos_ + skip, osz)) {
    (void)extend();
  }
  // Recovery mode, the stream's end or a damaged container known: an object
  // that cannot fit in the bytes held runs past the end or into the damage.
  // It is searched past here, before any of its bytes are copied, so no byte
  // is copied or searched twice.
  if (recover_ && bounded() && osz > buffered() - skip) {
    auto err = make_error(errc::truncated, cut_message(osz), where.container_offset, stream_pos_ + skip);
    consume(skip);
    return fail(search_after_cut(std::move(err)));
  }

  consume(skip);
  gap_skip_ = 0;
  object_runs_.clear();
  framed_.object_size = osz;
  framed_.type = type;
  framed_.stream_offset = stream_pos_;
  framed_.file_offset = where.container_offset;
  framed_.index = next_index_;
  framed_.flags = where.length_mismatch ? object_flags::container_length_mismatch : object_flags::none;
  taken_ = 0;
  discarding_ = false;
  zero_copy_ = false;
  out_ = {};
  state_ = state::framed;
  note_crossing(false);
  return true;
}

result<std::span<const std::byte>> object_stream::header_bytes() {
  if (state_ == state::gap || state_ == state::ended || (state_ == state::taking && discarding_)) {
    return fail(errc::invalid_state, "no framed object to peek");
  }
  const std::size_t want = std::min<std::size_t>(framed_.object_size, max_common_header);
  if (state_ == state::framed && carry_end_ == carry_begin_ && cur_.size() - cur_pos_ >= want) {
    // Nothing taken yet and the carry empty: the front is cur_[cur_pos_],
    // and the current payload holds all `want` bytes (cur_pos_ <= cur_.size()
    // always), so they are served where they lie. No container is loaded,
    // as the copy below loads none when the bytes are held; the crossing
    // check is the copy's.
    note_crossing(false);
    return cur_.subspan(cur_pos_, want);
  }
  std::size_t have = 0;
  if (state_ == state::taken || state_ == state::taking) {
    // Bytes already taken: in out_ (taken, or zero copy) or the assembly buffer.
    const std::byte* src = (state_ == state::taken || zero_copy_) ? out_.data() : buf_.get();
    have = std::min(taken_, want);
    std::copy_n(src, have, head_.begin());
  }
  if (have < want) {
    std::size_t held = ensure(want - have);
    if (held < want - have && whole_past(framed_.stream_offset, framed_.object_size) && extend()) {
      held = ensure(want - have);  // an object cut by 0x48 that comes back whole past it
    }
    if (held < want - have) {
      if (recover_ && bounded()) {
        // The object runs past the end of the stream or into a damaged
        // container: take() keeps its bytes and searches them, as a read of
        // it would.
        auto taken = take();
        if (!taken) {
          return fail(std::move(taken).error());
        }
        std::copy_n(taken.value().data(), want, head_.begin());  // not reached: the bytes ran out
        return std::span<const std::byte>{head_.data(), want};
      }
      if (barrier_) {
        return fail(take_barrier());
      }
      auto err = make_error(errc::truncated,
                            "object of " + std::to_string(framed_.object_size) + " bytes is cut by the end of the stream",
                            framed_.file_offset, framed_.stream_offset);
      state_ = state::ended;
      return fail(std::move(err));
    }
    copy_out(0, std::span<std::byte>{head_}.subspan(have, want - have));
  }
  note_crossing(false);
  return std::span<const std::byte>{head_.data(), want};
}

result<std::span<const std::byte>> object_stream::take() {
  if (state_ == state::taken) {
    return out_;
  }
  if (state_ == state::gap || state_ == state::ended || (state_ == state::taking && discarding_)) {
    return fail(errc::invalid_state, "no framed object to take");
  }
  const std::size_t osz = framed_.object_size;  // <= max_object_size, a size_t
  if (state_ == state::framed) {
    const std::size_t rest = cur_.size() - cur_pos_;
    // The object lies in the current payload, and looking at the bytes after
    // it cannot replace that payload: handed out where it lies.
    // A containers' end that may still move is no end here: decide_gap()
    // could load the next payload over this one.
    const bool in_place =
        carry_begin_ == carry_end_ && rest >= osz &&
        (rest - osz >= lookahead || ((stream_end_ || barrier_ || containers_.exhausted()) && !extendable()));
    taken_ = 0;
    discarding_ = false;
    zero_copy_ = in_place;
    if (in_place) {
      out_ = cur_.subspan(cur_pos_, osz);
      consume(osz);
      taken_ = osz;
    }
    state_ = state::taking;
  }
  if (!zero_copy_) {
    while (taken_ < osz) {
      if (buffered() == 0) {
        ensure(1);
        if (buffered() == 0 && whole_past(framed_.stream_offset, osz) && extend()) {
          ensure(1);  // an object cut by 0x48 that comes back whole past it
        }
        if (buffered() == 0) {
          if (recover_ && bounded()) {
            return fail(replay_cut());
          }
          if (barrier_) {
            return fail(take_barrier());
          }
          auto err = make_error(errc::truncated,
                                "object of " + std::to_string(osz) + " bytes is cut by the end of the stream",
                                framed_.file_offset, framed_.stream_offset);
          state_ = state::ended;
          return fail(std::move(err));
        }
      }
      const std::span<const std::byte> piece = front_piece();
      const std::size_t n = std::min(piece.size(), osz - taken_);
      if (recover_) {
        note_origins(n);  // before anything is consumed, as the growth
      }
      grow(taken_, taken_ + n, osz);  // before anything is consumed
      std::copy_n(piece.data(), n, buf_.get() + taken_);
      consume(n);
      taken_ += n;
    }
    out_ = std::span<const std::byte>{buf_.get(), osz};
  }
  note_crossing(true);
  decide_gap();
  state_ = state::taken;
  return out_;
}

result<void> object_stream::discard() {
  if (state_ == state::taken) {
    return {};
  }
  if (state_ == state::gap || state_ == state::ended) {
    return fail(errc::invalid_state, "no framed object to skip");
  }
  if (recover_) {
    // The bytes are kept, so that an object running past the end of the
    // stream is searched as a read of it would be.
    auto taken = take();
    if (!taken) {
      return fail(std::move(taken).error());
    }
    return {};
  }
  if (state_ == state::framed) {
    taken_ = 0;
    zero_copy_ = false;
    state_ = state::taking;
  }
  discarding_ = true;
  const std::size_t osz = framed_.object_size;
  while (taken_ < osz) {
    if (buffered() == 0) {
      ensure(1);
      if (buffered() == 0 && whole_past(framed_.stream_offset, osz) && extend()) {
        ensure(1);  // an object cut by 0x48 that comes back whole past it
      }
      if (buffered() == 0) {
        if (barrier_) {
          return fail(take_barrier());
        }
        auto err = make_error(errc::truncated,
                              "object of " + std::to_string(osz) + " bytes is cut by the end of the stream",
                              framed_.file_offset, framed_.stream_offset);
        state_ = state::ended;
        return fail(std::move(err));
      }
    }
    const std::size_t n = std::min(front_piece().size(), osz - taken_);
    consume(n);
    taken_ += n;
  }
  note_crossing(true);
  decide_gap();
  state_ = state::taken;
  return {};
}

void object_stream::release() noexcept {
  if (state_ != state::taken) {
    return;
  }
  state_ = state::gap;
  ++next_index_;
  taken_ = 0;
  discarding_ = false;
  zero_copy_ = false;
  out_ = {};
}

}  // namespace blfx::detail
