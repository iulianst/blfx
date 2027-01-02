// blfx::writer (blfx/writer.hpp): the provisional header, the object stream
// in containers, failure handling and the header rewrite at close
// (docs/format-notes.md §8).
#include <blfx/endian.hpp>
#include <blfx/reader.hpp>
#include <blfx/writer.hpp>

#include "../format/file_header.hpp"
#include "../format/last_object_time.hpp"
#include "../format/object_writer.hpp"
#include "../format/tail.hpp"
#include "../internal_error.hpp"
#include "../io/closing_sink.hpp"
#include "../io/file_sink_registry.hpp"
#include "../result_util.hpp"
#include "../types/wide.hpp"
#include "attribute_store.hpp"
#include "call_owner.hpp"
#include "writer_access.hpp"
#include "writer_output.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

// The steps every built write shares (writer::impl::grow_fallback,
// take_target, commit_built with guarded() and its write,
// provider_frame::finish_in_room) are forced inline: out of line they cost
// calls on every typed and C write. BLFX_WRITE_RARE_STEP keeps a step few
// writes need out of them, so that it takes no registers there. guarded()
// holds a try block, which MSVC never inlines (warning C4714 on a
// __forceinline), so BLFX_WRITE_GUARD_INLINE forces it only with GCC and
// Clang (clang-cl included).
#if defined(__GNUC__) || defined(__clang__)
#define BLFX_WRITE_STEP_INLINE [[gnu::always_inline]] inline
#define BLFX_WRITE_GUARD_INLINE [[gnu::always_inline]] inline
#define BLFX_WRITE_LAMBDA_INLINE __attribute__((always_inline))
#define BLFX_WRITE_RARE_STEP [[gnu::noinline]]
#elif defined(_MSC_VER)
#define BLFX_WRITE_STEP_INLINE __forceinline
#define BLFX_WRITE_GUARD_INLINE inline
#define BLFX_WRITE_LAMBDA_INLINE
#define BLFX_WRITE_RARE_STEP __declspec(noinline)
#else
#define BLFX_WRITE_STEP_INLINE inline
#define BLFX_WRITE_GUARD_INLINE inline
#define BLFX_WRITE_LAMBDA_INLINE
#define BLFX_WRITE_RARE_STEP
#endif

namespace blfx {

namespace {

constexpr int max_level = 9;  // a higher level acts as 9 (format-notes §4)

// A metadata document (format-notes §12.1): shorter than 2^24 bytes (its
// length shares +36 with its type), written in chunks of at most 2048 text
// bytes, each after a 48-byte head (the object header and +32..+47).
constexpr std::size_t max_metadata_document = std::size_t{1} << 24;
constexpr std::size_t metadata_chunk_text = 2048;
constexpr std::size_t metadata_chunk_head = 48;

// A comment attribute's object (format-notes §15): a 48-byte head (the
// object header, source +32, +36, the text's byte count +40, +44..+47),
// then the text `name NUL value NUL`.
constexpr std::uint64_t attribute_head = 48;

// The bytes of an attribute's object, its pad not counted.
std::uint64_t attribute_object_size(std::uint64_t name_units, std::uint64_t value_units, int width) noexcept {
  return attribute_head + (name_units + value_units + 2) * static_cast<std::uint64_t>(width);
}

// What an attribute object of `size` bytes costs against the payload cap of
// blfx's own reader when it reads the final region back (tail.cpp: the
// object's bytes, a copy of each kind, and the name and value text copied
// out of it, at most size - 48 bytes). The same constants as that check, so
// that the two cannot drift.
std::uint64_t attribute_cost(std::uint64_t size) noexcept {
  return size + detail::object_copy_cost + detail::attribute_copy_cost + (size - attribute_head);
}

error invalid_state(const char* what) { return error{errc::invalid_state, 0, 0, 0, false, what}; }

constexpr const char* moved_from = "the writer was moved from";
constexpr const char* already_closed = "the writer is closed";
constexpr const char* closing = "the writer is closing; call close() again";
constexpr const char* busy_text =
    "the writer is busy writing an object (a call from encode_to, encode_with or a sink callback)";

// Destroying, assigning to or moving from a writer while it is busy writing
// an object (from encode_to, encode_with or a sink callback): the write
// would go on through a writer that is gone, so the program stops (the
// writer's header comment says so).
[[noreturn]] void busy_writer_abort() noexcept {
  std::fputs("blfx: a writer was destroyed, assigned to or moved from while it was busy writing an object (from "
             "encode_to, encode_with or a sink callback)\n",
             stderr);
  std::fflush(stderr);
  std::abort();
}

std::uint8_t header_level(int level) noexcept {
  return static_cast<std::uint8_t>(std::clamp(level, 0, max_level));
}

// Adds a failed step of close() to its error: the first error becomes it,
// a later one is named in its message (strong guarantee: on a throw,
// `outcome` is unchanged).
void note_step(std::optional<error>& outcome, error e, const char* what) {
  if (!outcome) {
    outcome = std::move(e);
    return;
  }
  outcome->message += std::string("; ") + what + " failed: " + e.message;
}

// The options create() refuses, checked before anything is opened.
result<void> check_options(const writer_options& options) {
  if (options.compression_level < 0) {
    return detail::fail(errc::invalid_argument,
                        "compression level " + std::to_string(options.compression_level) + " is negative");
  }
  if (options.wide_char_width != 2 && options.wide_char_width != 4) {
    return detail::fail(errc::invalid_argument,
                        "wide character width " + std::to_string(options.wide_char_width) + " is not 2 or 4");
  }
  // No library call sets the start's nanoseconds or time zone without the
  // start itself (BLSetMeasurementStartTime2 takes all of them).
  if (!options.measurement_start && options.measurement_start_ns != 0) {
    return detail::fail(errc::invalid_argument, "start time nanoseconds given without a start time");
  }
  if (!options.measurement_start && options.time_zone) {
    return detail::fail(errc::invalid_argument, "time zone given without a start time");
  }
  return {};
}

}  // namespace

struct writer::impl {
  // Not noexcept: moving the object writer's vector, and making the empty
  // vectors below, allocates with a debug standard library (MSVC's). A
  // throw here destroys the sink, as one from make()'s allocations does.
  impl(std::unique_ptr<byte_sink> s, const writer_options& o, detail::closing_sink* f, detail::closing_sink* t,
       detail::object_writer w)
      : sink(std::move(s)), options(o), file(f), sync_target(t), level(o.compression_level), objects(std::move(w)),
        encode_as(encode_options_of(o)) {}

  static encode_options encode_options_of(const writer_options& o) noexcept {
    encode_options e;
    e.wide_char_width = o.wide_char_width;
    e.can_fd_form = o.can_fd_form;
    return e;
  }

  std::unique_ptr<byte_sink> sink;  // null after close() for a file the writer opened
  writer_options options;           // application values and start follow the setters
  detail::closing_sink* file;       // the sink, when it is a file the writer opened; else null
  // The sink, when it is one of blfx's own file sinks (`file`, or a
  // create_file_sink() sink found in the registry); else null. close()
  // flushes it through flush_for_close(sync_on_close). Null whenever `sink`
  // is.
  detail::closing_sink* sync_target;
  bool sync_on_close = true;        // set_sync_on_close()
  int level;                        // the last level set (each container is written at the level in force then)
  detail::object_writer objects;

  // The first I/O error, or an exception that interrupted a call (whose
  // error is made when it is reported: recording it allocates nothing).
  bool failed = false;
  bool failed_by_exception = false;
  std::optional<error> first_error;
  // Whether the sink was cut back to the last whole container since the
  // failure, and the truncate's own error when it was not.
  bool truncated = false;
  std::optional<error> truncate_error;
  // The failure was the sink's flush, which tears nothing: the sink holds
  // every container written whole and the current container is still held
  // whole, so close() writes it (format-notes §8). Cleared once close() has
  // tried that write.
  bool held_kept = false;

  // close() has written the header and flushed: the sink is not written
  // again, and only the closing of the writer's own file and close()'s
  // result are left (a throw during them leaves this set). Until close()
  // returns, write(), flush() and the setters refuse (`closing`), so that
  // nothing is accepted that the header already written would not hold.
  bool finished = false;
  std::optional<error> outcome;  // close()'s error, once finished
  // The writer's own file: its close was called (never called twice), and
  // whether its result has been added to `outcome` yet. When an exception
  // comes between the two (the sink's error text, or adding it), the next
  // close() names the close as interrupted instead.
  bool file_close_called = false;
  bool file_close_noted = false;

  bool closed = false;
  std::optional<error> close_error;  // what close() returned, kept for a second call
  file_info final_info{};

  // The closing tail (format-notes §8, §15). The stage moves only forward:
  // none until close() starts the regions (a writer that never failed, with
  // a version field from 4010600); regions while the tail and final
  // regions are written; written once both are; on_disk once the header
  // naming them is written; cut from regions or written when the sink is
  // cut back (set before the truncate is tried). Regions are written only
  // from none, so a close() made again never writes them.
  enum class tail_stage : unsigned char { none, regions, written, on_disk, cut };
  tail_stage stage = tail_stage::none;
  // The end of the data (the last data container with its pad) and its
  // containers' 32 + payload sum, recorded before the regions start: the
  // file a cut leaves, and the header that describes it.
  std::uint64_t data_end = 0;
  std::uint64_t data_containers_size = 0;
  // 0x48, 0x50, 0x54 once the regions are written.
  std::uint64_t tail_offset = 0;
  std::uint32_t tail_length = 0;
  std::uint32_t final_length = 0;
  // In the cut stage, what became of the region containers written whole
  // past data_end: pending (no truncate tried yet), cut (the sink was cut
  // back: final), zeroed (the cut failed and every byte of them was
  // overwritten with zeros), kept (the cut failed and so did that
  // overwrite, which stopped after removal_done of removal_bytes bytes,
  // with removal_error). It moves only pending -> kept -> zeroed -> cut,
  // or skips ahead.
  enum class tail_removal : unsigned char { pending, cut, zeroed, kept };
  tail_removal removal = tail_removal::pending;
  std::uint64_t removal_bytes = 0;
  std::uint64_t removal_done = 0;
  std::optional<error> removal_error;

  // The comment attributes set (set_comment_attribute), one per name, in
  // the order close() writes them into the final region; their text is
  // already at the file's width. attributes_cost is the sum of
  // attribute_cost() over them: what blfx's own reader charges for the
  // final region against its default payload cap.
  detail::attribute_store attributes;
  std::uint64_t attributes_cost = 0;

  // Whether the writer is busy, as one word every busy check reads
  // (is_busy(), ready()):
  // - building_bit is set while a call that builds an object (a typed
  //   write, a C write's disk form) or can call the sink (write(object_view)
  //   and blfx 0.1's write_encoded, flush(), close(), and so the destructor
  //   and move assignment) runs, from its state checks to its return, by a
  //   busy_scope;
  // - each statistics() adds asking_size_unit while it asks the sink its
  //   size and takes it off after, never touching building_bit: a mark a
  //   calling write holds stays in place, and concurrent statistics() calls
  //   (allowed: they are const) only count up and down, so none can leave
  //   the writer marked busy.
  // Every other call but statistics() is refused meanwhile, from the type's
  // code or from a sink callback, so nothing places, writes or reallocates
  // the bytes the object is being built in or the sink is being given (the
  // container's payload, the fallback buffer a blfx 0.1 caller encoded
  // into), and nothing ends, flushes or closes the writer under it; and
  // destroying, assigning to or moving from the writer then aborts.
  // statistics() changes the word through std::atomic_ref (fetch_add,
  // fetch_sub), so concurrent statistics() calls count exactly, and every
  // busy check reads it through std::atomic_ref too (is_busy()): a call made
  // from one statistics()'s sink size() reads it while statistics() on other
  // threads may be changing it, which plain reads would make a data race.
  // Only busy_scope stores plainly: it runs in a call that changes the
  // writer, which must not run at the same time as statistics() or any
  // other call on the writer. Relaxed order is enough: the word carries no
  // data with it; a call made from size() sees its own thread's increment
  // (sequenced before), and the counts of other threads' statistics() only
  // make it busy too, which is the answer either way. Measured against the
  // bool it replaces (GCC 13, callgrind, instructions per write): C writes
  // +6, typed C++ writes -6, write(object_view) +4; a separate
  // std::atomic<std::uint32_t> counter beside the mark cost C writes +8.
  alignas(std::atomic_ref<std::uint32_t>::required_alignment) std::uint32_t busy_word = 0;
  static constexpr std::uint32_t building_bit = 1;
  static constexpr std::uint32_t asking_size_unit = 2;

#if BLFX_DEBUG_VIEWS
  // The thread inside a call that changes the writer (call_owner.hpp): a
  // call from another thread meanwhile aborts, one from the same thread (a
  // callback) goes on to the busy check above.
  detail::call_owner calls;
#endif

  [[nodiscard]] bool is_busy() const noexcept {
    // atomic_ref needs a non-const object; the word is never const (impl is
    // not), and the load writes nothing.
    return std::atomic_ref<std::uint32_t>(const_cast<std::uint32_t&>(busy_word)).load(std::memory_order_relaxed) != 0;
  }

  // The buffer an object is built in when it does not fit the current
  // container (or a typed write in blfx 0.1's steps): it grows to the
  // largest object built so far, whether it was built here or in place, and
  // is reused after that, so building allocates only for an object larger
  // than every one before it. At most max_written_object bytes: a larger
  // object is refused before it grows.
  std::vector<std::byte> fallback;

  // What every typed write encodes with, from `options`: no setter changes
  // the two it takes.
  const encode_options encode_as;

  // Clears `busy` when the write that set it returns or throws.
  class busy_scope {
  public:
    // Stores, not read-modify-writes: every busy_scope is made right after a
    // check found busy_word 0, and when it ends every statistics() made
    // meanwhile (on this thread, from a sink callback) has taken its count
    // off again, so the word is building_bit alone; a statistics() on
    // another thread meanwhile would be a call the API forbids.
    explicit busy_scope(impl& s) noexcept : s_(s) { s_.busy_word = building_bit; }
    busy_scope(const busy_scope&) = delete;
    busy_scope& operator=(const busy_scope&) = delete;
    ~busy_scope() { s_.busy_word = 0; }

  private:
    impl& s_;
  };

  // The checks of every write: none of these holds (refused inside a
  // building write, closed, closing or failed); state_error() is the error
  // of the first that does.
  [[nodiscard]] bool ready() const noexcept { return !is_busy() && !closed && !finished && !failed; }
  error state_error() const;
  // state_error() as a write returns it. Out of line: an error holds a
  // string, and one made in the typed write's own body gives every write
  // that succeeds its stack space and that space's overflow check.
  result<void> state_refusal() const;

  // A write whose object of `size` bytes is built by `build(out)` (`out`
  // exactly `size` bytes; its result returned unchanged when it is an error;
  // a build returning bool refuses with false, errc::invalid_object, "the
  // object's disk form could not be built"), then checked (check_object) and
  // written. The state and the size are checked first, so `build` is not
  // called for an object that would be refused for either; then the writer is
  // busy until this returns. The object is built straight into the current
  // container when it fits there (the slot), else into the fallback buffer;
  // with `own_block`, into an allocation of its own, copied into the slot or
  // written from there. Only the write runs inside guarded(): an error or
  // exception from `build`, or a bad_alloc growing a buffer, leaves the
  // writer as it was, and nothing placed (the slot is simply not taken).
  template <class Build>
  result<void> built_write(std::uint64_t size, bool own_block, Build&& build);

  // The size refusals of a write that builds its object, the cap first:
  // above the 64 MiB cap errc::invalid_argument, below 16 bytes
  // errc::invalid_object (size_error()).
  [[nodiscard]] static bool size_refused(std::uint64_t size) noexcept {
    return size > detail::max_written_object || size < 16;
  }
  static error size_error(std::uint64_t size);

  // Whether `bytes` lie wholly inside the fallback buffer.
  [[nodiscard]] bool in_fallback(std::span<const std::byte> bytes) const noexcept {
    return detail::lies_within(bytes, fallback);
  }

  // Where a built write's object of `n` bytes (16 to 64 MiB) is built: the
  // current container's slot when it fits there, else the fallback buffer,
  // or with `own_block` an allocation of its own, held by `own`.
  // grow_fallback(n) runs first, before the slot is taken, so building
  // allocates only for an object larger than every one before it; a
  // bad_alloc leaves the writer as it was. The slot and the target are
  // passed as values, never copied whole into another object right after
  // they are made: that reloaded two 8-byte stores just written as one
  // 16-byte load, and the C write ran about 10% slower with it.
  BLFX_WRITE_STEP_INLINE void grow_fallback(std::size_t n) {
    if (fallback.size() < n) {
      fallback.resize(n);
    }
  }
  BLFX_WRITE_STEP_INLINE std::span<std::byte> take_target(detail::payload_slot slot, std::size_t n, bool own_block,
                                                          std::unique_ptr<std::byte[]>& own) {
    if (own_block) {
      own = std::make_unique<std::byte[]>(n);
      return std::span<std::byte>{own.get(), n};
    }
    if (!slot.empty()) {
      return slot.bytes();
    }
    return std::span<std::byte>{fallback.data(), n};
  }
  // The object built in `target` checked (check_object), then written
  // inside guarded(): taken in place (copied into the slot first when it
  // was built in its own allocation), else written from where it was built.
  result<void> commit_built(detail::payload_slot slot, std::span<std::byte> target);

  // write_typed_with()'s and write_with()'s shared body: encode_with run
  // through a provider_frame, then the object written.
  BLFX_WRITE_STEP_INLINE result<void> write_through(const encode_options& how, encoder_with_ref encoder);

  // write_through() once the writer is known to be ready. It makes one result,
  // encode_with's own, in the caller's place: a write that succeeds makes,
  // moves and destroys no other.
  BLFX_WRITE_STEP_INLINE result<void> write_ready(const encode_options& how, encoder_with_ref encoder);

  // The provider write_through() hands to a type's encode_with, and what
  // its requests did. A blfx struct's codec takes the room offered in the
  // frame's writer_output itself when the object fits there, not zeroed
  // (writer_output.hpp). Any other request comes to grant(): the first request of 16 bytes to 64 MiB is granted: a
  // target taken as built_write() takes one, zeroed. A request for a size
  // the writer refuses, or any second request, is refused, and the first
  // refusal is kept (its kind and size; the error is made from them); a
  // bad_alloc taking the target leaves the request neither granted nor
  // refused, but asked: a later request is refused as a second one
  // (errc::invalid_state), and a return without one is "without an output
  // granted to it".
  //
  // One is made for every typed write, so it holds no more than that: the
  // target granted is not kept but found again from its size (target()),
  // which gives the same one, since nothing can place a byte or grow the
  // fallback buffer while the writer is busy.
  class provider_frame : private detail::writer_output {
  public:
    // No room is offered past the fallback buffer's size: a larger object
    // goes through grant(), which grows that buffer, so that the buffer
    // still holds the largest object built so far.
    provider_frame(impl& s, bool own_block) noexcept
        : s_(s),
          own_block_(own_block),
          provider(static_cast<detail::writer_output*>(this), &detail::request_writer_output) {
      request = &grant;
      if (!own_block) {
        at = s.objects.room_at();
        room = std::min(s.objects.room(), s.fallback.size());
      }
    }
    provider_frame(const provider_frame&) = delete;
    provider_frame& operator=(const provider_frame&) = delete;

    // After encode_with returned success: the first refused request's
    // error, else errc::invalid_object without a granted request, else the
    // object granted, checked and written (commit_built()). `made`,
    // encode_with's success until then, gets the error. Out of line, its
    // results too (impl::state_refusal()): nearly every write ends in
    // finish_in_room().
    void finish(result<void>& made);
    // finish() for the object nearly every write makes: built in the
    // container's slot, writable and placed with room left after it
    // (object_writer::commit_in_room). Returns false, changing nothing, for
    // anything else.
    [[nodiscard]] bool finish_in_room() noexcept;

  private:
    [[nodiscard]] result<void> finished();
    static result<std::span<std::byte>> grant(detail::writer_output& self, std::uint64_t size);

    // What became of the requests that came to grant(): none, or the first
    // one granted (size_ its size), or the first refusal: a size the writer
    // refuses (size_), or a second request.
    enum class outcome : unsigned char { none, granted, size_refused, asked_again };
    error refusal_error() const;
    // Where the object granted, of size_ bytes, was built.
    [[nodiscard]] std::span<std::byte> target(detail::payload_slot slot) const noexcept {
      const auto n = static_cast<std::size_t>(size_);  // granted: at most 64 MiB
      if (own_) {
        return {own_.get(), n};
      }
      return slot.empty() ? std::span<std::byte>{s_.fallback.data(), n} : slot.bytes();
    }

    impl& s_;
    bool own_block_;
    outcome outcome_ = outcome::none;
    std::uint64_t size_ = 0;
    std::unique_ptr<std::byte[]> own_;  // the target with own_block

  public:
    const output_provider provider;
  };


  // Where a cut leaves the sink: the recorded data end once the regions
  // have started (and in the cut stage), else the end of the last
  // container written whole.
  [[nodiscard]] std::uint64_t cut_end() const noexcept {
    return stage == tail_stage::regions || stage == tail_stage::written || stage == tail_stage::cut
               ? data_end
               : objects.good_end();
  }

  // The error a failed writer reports.
  error failure() const {
    error e = failed_by_exception || !first_error
                  ? error{errc::io_error, cut_end(), 0, 0, false, "a write was interrupted by an exception"}
                  : *first_error;
    if (truncate_error && !(stage == tail_stage::cut && removal == tail_removal::cut)) {
      e.message += "; truncating the sink to the last whole container (" + std::to_string(cut_end()) +
                   " bytes) failed: " + truncate_error->message;
      if (stage == tail_stage::cut && removal == tail_removal::zeroed && removal_bytes != 0) {
        e.message += "; the " + std::to_string(removal_bytes) + " bytes after it were overwritten or filled with zeros";
      } else if (stage == tail_stage::cut && removal == tail_removal::kept) {
        e.message += "; overwriting the " + std::to_string(removal_bytes) + " bytes after it with zeros failed (" +
                     std::to_string(removal_done) +
                     " written): " + (removal_error ? removal_error->message : std::string("no error recorded"));
      }
    }
    return e;
  }

  // Cuts the sink back to cut_end(). In the cut stage (entered here from
  // regions or written, before the truncate is called, so that a throw
  // from it leaves the stage set and the next try cuts to the same end) a
  // cut made is final, and a cut that fails (an error or a throw) leaves
  // the region containers written whole past data_end overwritten with
  // zeros instead (zero_regions), so that no reader takes them for data.
  // The truncate's throw is rethrown after that; a throw from the
  // overwrite replaces it.
  void try_truncate() {
    if (stage == tail_stage::regions || stage == tail_stage::written) {
      stage = tail_stage::cut;
    }
    if (stage != tail_stage::cut) {
      auto r = sink->truncate(objects.good_end());
      truncated = r.has_value();
      if (truncated) {
        truncate_error.reset();
      } else {
        truncate_error = std::move(r).error();
      }
      return;
    }
    if (removal == tail_removal::cut) {
      // Cut already: nothing was written past data_end since.
      truncated = true;
      truncate_error.reset();
      return;
    }
    try {
      auto r = sink->truncate(data_end);
      if (r) {
        removal = tail_removal::cut;
        truncated = true;
        truncate_error.reset();
        return;
      }
      truncated = false;
      truncate_error = std::move(r).error();
    } catch (...) {
      truncated = false;
      zero_regions();
      throw;
    }
    zero_regions();
  }

  // After a cut that failed in the cut stage: overwrites [data_end, the
  // furthest byte a region container's write reached for) with zeros,
  // forward from data_end, in chunks of a static zero block (nothing
  // allocated): through write_at up to the sink's size, then through
  // write() past it, over the bytes a failed write may have put in the file
  // past the sink's size (a whole container and its pad included). The
  // sink then ends at that byte. Done once (zeroed is final until a cut);
  // after a stop (kept) a later call resumes where it stopped.
  void zero_regions() {
    if (removal == tail_removal::zeroed || removal == tail_removal::cut) {
      return;
    }
    if (removal == tail_removal::pending) {
      const std::uint64_t live_end = objects.attempted_end();
      removal_bytes = live_end > data_end ? live_end - data_end : 0;
      removal_done = 0;
    }
    // Set before any write: a stop or a throw below leaves it.
    removal = tail_removal::kept;
    static constexpr std::array<std::byte, 4096> zeros{};
    while (removal_done < removal_bytes) {
      const std::uint64_t at = data_end + removal_done;
      const std::uint64_t size = sink->size();
      if (at > size) {
        // The sink ends before the bytes to overwrite (it shrank): an
        // append would land elsewhere. Stopped.
        removal_error = error{errc::io_error, at, 0, 0, false, "the sink ends before the bytes to overwrite"};
        return;
      }
      std::uint64_t n64 = std::min<std::uint64_t>(zeros.size(), removal_bytes - removal_done);
      if (at < size) {
        n64 = std::min(n64, size - at);
      }
      const auto n = static_cast<std::size_t>(n64);
      std::optional<error> stopped;
      try {
        const auto chunk = std::span<const std::byte>{zeros}.first(n);
        // Past the sink's size (it ends at `at` there: every byte before was
        // overwritten or filled with zeros), write() appends.
        auto w = at < size ? sink->write_at(at, chunk) : sink->write(chunk);
        if (!w) {
          stopped = std::move(w).error();
        }
      } catch (...) {
        removal_error =
            error{errc::io_error, data_end + removal_done, 0, 0, false, "the write was interrupted by an exception"};
        throw;
      }
      if (stopped) {
        removal_error = std::move(stopped);
        return;
      }
      removal_done += n;
    }
    removal = tail_removal::zeroed;
    removal_error.reset();
  }

  // An I/O error: the writer is failed, and the sink is cut back to the end
  // of the last container written whole, now, before the error returns.
  error on_io_error(error e) {
    if (!failed) {
      failed = true;
      first_error = std::move(e);
    }
    try_truncate();
    return failure();
  }

  // A failed sink flush: the writer is failed, but nothing was torn, so
  // nothing is cut and the held container is kept for close().
  error on_flush_error(error e) {
    if (!failed) {
      failed = true;
      first_error = std::move(e);
      truncated = true;  // nothing to cut: the sink ends at the last whole container
      held_kept = true;
    }
    return failure();
  }

  // An exception leaving a call that had begun to write: as an I/O error.
  // The truncate is tried here and, if it throws too, again by close().
  // Nothing once close() has finished with the sink.
  void on_exception() noexcept {
    if (closed || finished || !sink) {
      return;
    }
    if (!failed) {
      failed = true;
      failed_by_exception = true;
    }
    held_kept = false;  // the current container is dropped with the cut
    try {
      try_truncate();
    } catch (...) {
      truncated = false;
    }
  }

  // Runs `step`, turning an exception that leaves it into a failure.
  template <class F>
  BLFX_WRITE_GUARD_INLINE auto guarded(F&& step) {
    try {
      return step();
    } catch (...) {
      on_exception();
      throw;
    }
  }

  // The objects the header counts: all of them, or after a failure those
  // whose last byte lies in a container written whole.
  // A writer whose failure kept the held container counts it too: close()
  // writes it.
  detail::object_tally tally() const noexcept {
    return failed && !held_kept ? objects.committed() : objects.placed();
  }

  // The header as close() writes it now (with_held: the current container's
  // payload counted in 0x18, as statistics() reports it). While the regions
  // are written, and after a cut, it describes the data alone (the
  // recorded data end, tail fields 0; 0x10 = 0 when region bytes were kept,
  // which only tells a reader the file was not closed cleanly); once the
  // regions are written, the whole file with 0x48, 0x50 and 0x54; before
  // close() starts them (a preview), the data written so far, tail fields
  // 0 (format-notes §8).
  detail::raw_header header(bool with_held) const noexcept {
    detail::raw_header h;
    h.version_field = options.version_field;
    h.application_id = options.application_id;
    h.application_major = options.application_major;
    h.application_minor = options.application_minor;
    h.application_build = options.application_build;
    h.compression_level = header_level(level);
    const bool recorded = stage == tail_stage::regions || stage == tail_stage::cut;
    if (recorded) {
      h.file_length = stage == tail_stage::cut && removal == tail_removal::kept ? 0 : data_end;
    } else {
      h.file_length = objects.good_end();
    }
    // 144 plus 32 plus the uncompressed payload of each container; the pads
    // are not counted (format-notes §2). Neither sum can reach 2^64.
    // These sums wrap only in the case container_writer describes (more
    // than about 4 PiB of containers written).
    h.uncompressed_size = detail::file_header_size + (recorded ? data_containers_size : objects.containers_size());
    if (with_held && stage == tail_stage::none && (!failed || held_kept) && objects.held() != 0) {
      h.uncompressed_size += detail::container_header_size + objects.held();
    }
    if (stage == tail_stage::written || stage == tail_stage::on_disk) {
      h.tail_offset = tail_offset;
      h.tail_length = tail_length;
      h.final_length = final_length;
    }
    const detail::object_tally t = tally();
    h.object_count = detail::header_object_count(t.count);
    h.measurement_start = options.measurement_start.value_or(system_time{});
    // Start time 2 (format-notes §2): the nanoseconds as given; the time
    // zone's flags and offset only when one is set, daylight saving as bit 1
    // of 0x25 beside the valid bit 0.
    h.measurement_start_ns = options.measurement_start_ns;
    if (options.time_zone) {
      h.time_zone_flags = static_cast<std::uint8_t>(options.time_zone->daylight_saving ? 0x03u : 0x01u);
      h.utc_offset_minutes = options.time_zone->utc_offset_minutes;
    }
    const detail::last_object_stamp last =
        detail::last_object_stamp_of(options.measurement_start, options.measurement_start_ns, t.last);
    h.last_object_time = last.time;
    h.last_object_time_ns = last.time_ns;
    return h;
  }

  // The tail region, then the final region, each at the level in force now
  // (format-notes §8, §15). Called by close() in the regions stage, with
  // nothing held; on success the tail fields are set and the stage is
  // written. An error is returned as the sink gave it; a throw propagates.
  result<void> write_regions() {
    tail_offset = objects.good_end();
    auto r = objects.write_tail_region(*sink, level);
    if (!r) {
      return r;
    }
    const std::uint64_t final_offset = objects.good_end();
    r = objects.write_final_region(*sink, level, [this](const auto& put) { return put_attributes(put); });
    if (!r) {
      return r;
    }
    // Both fit 32 bits: the tail region's objects stay within the tail cap
    // (write_metadata refuses a document past it: at most 16 MiB of
    // payload, up to about 128 containers), and the final region's within
    // the attribute bound (set_comment_attribute refuses a set past it:
    // below 16 MiB of payload). A blfx bug otherwise: the process aborts
    // rather than write a wrapped length.
    const std::uint64_t tail_bytes = final_offset - tail_offset;
    const std::uint64_t final_bytes = objects.good_end() - final_offset;
    constexpr std::uint64_t most = std::numeric_limits<std::uint32_t>::max();
    if (tail_bytes > most || final_bytes > most) {
      detail::internal_error("a closing tail region of 2^32 bytes or more");
    }
    tail_length = static_cast<std::uint32_t>(tail_bytes);
    final_length = static_cast<std::uint32_t>(final_bytes);
    stage = tail_stage::written;
    return {};
  }

  // The final region's bytes (format-notes §15): one type-65 object per
  // attribute, in the store's order (ascending UTF-16 code units of the
  // name), each given to `put` piecewise (its head built here, its name and
  // value from the store, the terminators and the pad from a block of
  // zeros), so nothing is allocated. Each object: header size 32, version
  // 1, +16..+31 zero (flags, client index, object version, timestamp),
  // source +32 0, +36 0, +40 the text's byte count, +44..+47 0, the text
  // `name NUL value NUL` at the file's width, then osz mod 4 pad bytes.
  // Returns the first error `put` returns.
  template <class Put>
  result<void> put_attributes(const Put& put) const {
    static constexpr std::array<std::byte, 4> zeros{};
    for (const auto& entry : attributes) {
      const comment_attribute& a = entry.second;
      const auto unit = static_cast<std::size_t>(a.width);
      const std::uint64_t text = a.name.size() + a.value.size() + 2 * unit;
      // Within the attribute bound: far below 2^32.
      const auto size = static_cast<std::uint32_t>(attribute_head + text);
      std::array<std::byte, attribute_head> head{};
      // Every offset lies inside the array: the stores cannot fail.
      (void)store_le<std::uint32_t>(head, 0, 0x4A424F4Cu);  // "LOBJ"
      (void)store_le<std::uint16_t>(head, 4, 32);
      (void)store_le<std::uint16_t>(head, 6, 1);
      (void)store_le<std::uint32_t>(head, 8, size);
      (void)store_le<std::uint32_t>(head, 12, detail::attribute_object_type);
      (void)store_le<std::uint32_t>(head, 40, static_cast<std::uint32_t>(text));
      const std::span<const std::byte> terminator = std::span<const std::byte>{zeros}.first(unit);
      for (const std::span<const std::byte> piece :
           {std::span<const std::byte>{head}, std::span<const std::byte>{a.name}, terminator,
            std::span<const std::byte>{a.value}, terminator, std::span<const std::byte>{zeros}.first(size % 4)}) {
        auto r = put(piece);
        if (!r) {
          return r;
        }
      }
    }
    return {};
  }
};

static_assert(detail::max_tail_cost < std::numeric_limits<std::uint32_t>::max() / 2,
              "a tail within the cap, in containers of 131072 bytes, keeps 0x50 within 32 bits");

// Out of line: the refusal is the rare path of every write.
error writer::impl::state_error() const {
  if (is_busy()) {
    return invalid_state(busy_text);
  }
  if (closed) {
    return invalid_state(already_closed);
  }
  if (finished) {
    return invalid_state(closing);
  }
  return failure();
}

error writer::impl::size_error(std::uint64_t size) {
  if (size > detail::max_written_object) {
    return error{errc::invalid_argument, 0, 0, 0, false,
                 "an object of " + std::to_string(size) + " bytes is larger than the reader's default object cap of " +
                     std::to_string(detail::max_written_object) + " bytes"};
  }
  return error{errc::invalid_object, 0, 0, 0, false, "an object needs at least 16 bytes, got " + std::to_string(size)};
}

BLFX_WRITE_STEP_INLINE result<void> writer::impl::commit_built(detail::payload_slot slot, std::span<std::byte> target) {
  // Nearly every object: built in the slot, writable, room left after it.
  if (!slot.empty() && target.data() == slot.data && objects.commit_in_room(slot, options.allow_container_objects)) {
    return {};
  }
  if (const auto v = detail::classify_object(target, options.allow_container_objects);
      v.kind != detail::object_class::ok) {
    return detail::object_error(target.size(), v);
  }
  // One result, made and returned (named return value): no other is made,
  // moved or destroyed on a write that succeeds.
  return guarded([&]() BLFX_WRITE_LAMBDA_INLINE -> result<void> {
    const bool in_place = !slot.empty();
    if (in_place && target.data() != slot.data) {
      std::memcpy(slot.data, target.data(), target.size());
    }
    // The target is the writer's own (the slot, the fallback buffer or the
    // build's own block), which no sink call can reach while it is busy.
    auto r = in_place ? objects.commit_slot(*sink, slot, level) : objects.write_owned(*sink, target, level);
    if (!r) {
      r = detail::fail(on_io_error(std::move(r).error()));
    }
    return r;
  });
}

template <class Build>
BLFX_WRITE_STEP_INLINE result<void> writer::impl::built_write(std::uint64_t size, bool own_block, Build&& build) {
  if (!ready()) {
    return detail::fail(state_error());
  }
  // The cap first, before anything is narrowed or grown.
  if (size_refused(size)) {
    return detail::fail(size_error(size));
  }
  const busy_scope scope(*this);
  const auto n = static_cast<std::size_t>(size);  // at most 64 MiB here
  grow_fallback(n);
  const detail::payload_slot slot = objects.slot(n);
  std::unique_ptr<std::byte[]> own;
  const std::span<std::byte> target = take_target(slot, n, own_block, own);
  if constexpr (std::is_same_v<decltype(build(target)), bool>) {
    if (!build(target)) {
      return detail::fail(errc::invalid_object, "the object's disk form could not be built");
    }
  } else {
    auto built = build(target);
    if (!built) {
      return built;
    }
  }
  return commit_built(slot, target);
}

BLFX_WRITE_RARE_STEP result<void> writer::impl::state_refusal() const { return detail::fail(state_error()); }

error writer::impl::provider_frame::refusal_error() const {
  if (outcome_ == outcome::size_refused) {
    return size_error(size_);
  }
  return error{errc::invalid_state, 0, 0, 0, false, "encode_with asked for its output more than once"};
}

result<std::span<std::byte>> writer::impl::provider_frame::grant(detail::writer_output& self,
                                                                          std::uint64_t size) {
  provider_frame& f = static_cast<provider_frame&>(self);
  if (f.asked) {
    if (f.outcome_ != outcome::size_refused) {
      f.outcome_ = outcome::asked_again;
    }
    return detail::fail(f.refusal_error());
  }
  f.asked = true;
  if (size_refused(size)) {
    f.outcome_ = outcome::size_refused;
    f.size_ = size;
    return detail::fail(size_error(size));
  }
  const auto n = static_cast<std::size_t>(size);  // at most 64 MiB here
  f.s_.grow_fallback(n);
  const std::span<std::byte> target = f.s_.take_target(f.s_.objects.slot(n), n, f.own_block_, f.own_);
  std::memset(target.data(), 0, n);
  f.size_ = n;
  f.outcome_ = outcome::granted;
  return target;
}

BLFX_WRITE_RARE_STEP void writer::impl::provider_frame::finish(result<void>& made) { made = finished(); }

result<void> writer::impl::provider_frame::finished() {
  if (outcome_ == outcome::size_refused || outcome_ == outcome::asked_again) {
    return detail::fail(refusal_error());
  }
  if (taken != 0) {  // by a blfx codec, at the container's slot
    const detail::payload_slot slot = s_.objects.slot(taken);
    return s_.commit_built(slot, slot.bytes());
  }
  if (outcome_ != outcome::granted) {
    return detail::fail(errc::invalid_object, "encode_with returned without an output granted to it");
  }
  const detail::payload_slot slot = s_.objects.slot(static_cast<std::size_t>(size_));  // at most 64 MiB
  return s_.commit_built(slot, target(slot));
}

BLFX_WRITE_STEP_INLINE bool writer::impl::provider_frame::finish_in_room() noexcept {
  // Nothing came to grant(): the object a blfx codec built in the room.
  // A granted object's target is the slot unless it has its own block.
  const std::uint64_t n = outcome_ == outcome::none ? taken : outcome_ == outcome::granted && !own_block_ ? size_ : 0;
  return s_.objects.commit_in_room(s_.objects.slot(static_cast<std::size_t>(n)), s_.options.allow_container_objects);
}

BLFX_WRITE_STEP_INLINE result<void> writer::impl::write_through(const encode_options& how,
                                                                encoder_with_ref encoder) {
  if (!ready()) {
    return state_refusal();
  }
  return write_ready(how, encoder);
}

BLFX_WRITE_STEP_INLINE result<void> writer::impl::write_ready(const encode_options& how,
                                                              encoder_with_ref encoder) {
  const busy_scope scope(*this);
  // With BLFX_DEBUG_VIEWS the provider lives in an allocation of its own,
  // freed on return, so a provider kept past encode_with is a use after
  // free a sanitizer reports (as the target is: an allocation of its own).
#if BLFX_DEBUG_VIEWS
  const auto held = std::make_unique<provider_frame>(*this, true);
  provider_frame& frame = *held;
#else
  provider_frame frame(*this, false);
#endif
  // The type's code runs outside guarded(): its error or exception, or a
  // bad_alloc taking the target, leaves the writer as it was.
  auto encoded = encoder.encode(encoder.object, how, frame.provider);
  if (encoded && !frame.finish_in_room()) {
    frame.finish(encoded);
  }
  return encoded;  // the one result there is (named return value)
}

namespace {
// Read by request_writer_output() alone, never written.
volatile unsigned char writer_output_mark = 0;
}  // namespace

// The function's address is what tells the writer's provider from a caller's
// (output_provider_access), so no other function may have it. A linker that
// folds equal functions into one (MSVC's /OPT:ICF, on by default in a Release
// link; --icf=all) would give a caller's function of the same code this
// address, and the caller's context would be taken for a writer_output and
// written to. So the code names an object nothing else can name: functions
// that refer to different objects are not equal. The object is not const,
// since equal constants may be folded too, and volatile, so that no compiler
// drops the read, link-time optimisation included.
result<std::span<std::byte>> detail::request_writer_output(void* context, std::uint64_t size) {
  (void)writer_output_mark;
  detail::writer_output& w = *static_cast<detail::writer_output*>(context);
  return w.request(w, size);
}

namespace {

file_info info_from(const detail::raw_header& h, std::uint64_t sink_size, bool closed) noexcept {
  file_info fi{};
  fi.header_length = detail::file_header_size;
  fi.version_field = h.version_field;
  fi.application_id = h.application_id;
  fi.compression_level = h.compression_level;
  fi.application_major = h.application_major;
  fi.application_minor = h.application_minor;
  fi.application_build = h.application_build;
  fi.file_length = h.file_length;
  fi.uncompressed_size = h.uncompressed_size;
  fi.object_count = h.object_count;
  fi.measurement_start = h.measurement_start;
  fi.last_object_time = h.last_object_time;
  fi.actual_file_size = sink_size;
  fi.closed = closed;
  fi.measurement_start_ns = h.measurement_start_ns;
  fi.last_object_time_ns = h.last_object_time_ns;
  fi.time_zone_flags = h.time_zone_flags;
  fi.utc_offset_minutes = h.utc_offset_minutes;
  fi.time_zone = detail::time_zone_of(h);
  fi.tail_offset = h.tail_offset;
  fi.tail_length = h.tail_length;
  fi.final_length = h.final_length;
  return fi;
}

}  // namespace

writer::writer(std::unique_ptr<impl> state) noexcept : impl_(std::move(state)) {}

// Before the writer is moved from, assigned to or destroyed
// (call_owner.hpp): another thread inside a call on it stops the program;
// so does this thread inside one (a callback of its own sink or encoder),
// with the busy message, since the call would go on through a writer that
// is gone. Every call that runs a callback is busy then too, so the busy
// check below would stop it as well; this one does not rely on that.
#if BLFX_DEBUG_VIEWS
#define BLFX_CHECK_NO_OTHER_CALL(state)                         \
  if ((state) && (state)->calls.held_by_this_thread("writer")) { \
    busy_writer_abort();                                        \
  }
#else
#define BLFX_CHECK_NO_OTHER_CALL(state)
#endif

writer::writer(writer&& other) noexcept {
  BLFX_CHECK_NO_OTHER_CALL(other.impl_)
  if (other.impl_ && other.impl_->is_busy()) {
    busy_writer_abort();
  }
  impl_ = std::move(other.impl_);
}

writer& writer::operator=(writer&& other) noexcept {
  BLFX_CHECK_NO_OTHER_CALL(impl_)
  BLFX_CHECK_NO_OTHER_CALL(other.impl_)
  if ((impl_ && impl_->is_busy()) || (other.impl_ && other.impl_->is_busy())) {
    busy_writer_abort();
  }
  if (this != &other) {
    close_for_good();
    impl_ = std::move(other.impl_);
  }
  return *this;
}

writer::~writer() {
  BLFX_CHECK_NO_OTHER_CALL(impl_)
  if (impl_ && impl_->is_busy()) {
    busy_writer_abort();
  }
  close_for_good();
}

#undef BLFX_CHECK_NO_OTHER_CALL

// A close() that throws is called once more, its second throw swallowed: an
// interrupted close is finished as far as it can be (a throw while the
// closing tail or the header was written leaves the cut and the tail-less
// header to the second call; format-notes §8).
void writer::close_for_good() noexcept {
  if (!impl_ || impl_->closed) {
    return;
  }
  try {
    (void)close();
    return;
  } catch (...) {
  }
  if (impl_ && !impl_->closed) {
    try {
      (void)close();
    } catch (...) {
    }
  }
}

result<writer> writer::create(const std::filesystem::path& path, writer_options options) {
  // Checked before the file is opened: opening empties an existing file.
  auto checked = check_options(options);
  if (!checked) {
    return detail::fail(std::move(checked).error());
  }
  auto sink = detail::create_closing_file_sink(path);
  if (!sink) {
    return detail::fail(std::move(sink).error());
  }
  detail::closing_sink* const file = sink.value().get();
  return make(std::unique_ptr<byte_sink>(std::move(sink).value()), options, file);
}

result<writer> writer::create(std::unique_ptr<byte_sink> sink, writer_options options) {
  return make(std::move(sink), options, nullptr);
}

// Checks the arguments, allocates everything the writer needs, then writes
// the provisional header. A sink that is not a file the writer opened is
// looked up in the file-sink registry: create_file_sink()'s sinks are
// blfx's own file sinks, whose close-time sync set_sync_on_close() governs;
// any other sink (a caller's, a caller's wrapper around a create_file_sink()
// sink included) is flushed with flush() at close. The registry is made on
// its first use in the process, so the first create(sink) when no
// create_file_sink() has run yet may throw std::bad_alloc from there.
result<writer> writer::make(std::unique_ptr<byte_sink> sink, const writer_options& options,
                            detail::closing_sink* file) {
  if (!sink) {
    return detail::fail(errc::invalid_argument, "no byte sink");
  }
  detail::closing_sink* const sync_target =
      file != nullptr ? file : detail::file_sink_registry::get().find(sink.get());
  auto checked = check_options(options);
  if (!checked) {
    return detail::fail(std::move(checked).error());
  }
  if (sink->size() != 0) {
    return detail::fail(errc::invalid_argument, "the sink is not empty");
  }
  auto objects = detail::object_writer::make(detail::file_header_size);
  if (!objects) {
    return detail::fail(std::move(objects).error());
  }
  auto state = std::make_unique<impl>(std::move(sink), options, file, sync_target, std::move(objects).value());
  // The provisional header (format-notes §2, §8): what is known now, every
  // statistic zero, so that the file reads as not closed until close().
  const auto head = detail::provisional_header(state->header(false));
  auto w = state->sink->write(head);
  if (!w) {
    return detail::fail(std::move(w).error());
  }
  return writer(std::move(state));
}

result<void> writer::write(object_view object) { return write_encoded(object.bytes()); }

result<encode_options> writer::typed_write_options() const {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  const impl& s = *impl_;
  if (!s.ready()) {
    return detail::fail(s.state_error());
  }
  return s.encode_as;
}

result<void> writer::write_typed(std::uint64_t size, const encode_options& options, encoder_ref encoder) {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  BLFX_CALL_SCOPE(impl_->calls, "writer");
  // The span is zeroed before the encoder runs, so bytes it leaves unwritten
  // are zeros, never an earlier object's or container's.
  const auto build = [&](std::span<std::byte> out) BLFX_WRITE_LAMBDA_INLINE -> result<void> {
    std::memset(out.data(), 0, out.size());
    return encoder.encode(encoder.object, out, options);
  };
  return impl_->built_write(size, BLFX_DEBUG_VIEWS != 0, build);
}

result<void> writer::write_typed_with(const encode_options& options, encoder_with_ref encoder) {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  BLFX_CALL_SCOPE(impl_->calls, "writer");
  return impl_->write_through(options, encoder);
}

namespace {
// Out of line for the reason writer::impl::state_refusal() is.
BLFX_WRITE_RARE_STEP result<void> moved_from_refusal() { return detail::fail(invalid_state(moved_from)); }
}  // namespace

result<void> writer::write_with(encoder_with_ref encoder) {
  if (!impl_) {
    return moved_from_refusal();
  }
  BLFX_CALL_SCOPE(impl_->calls, "writer");
  return impl_->write_through(impl_->encode_as, encoder);
}

result<std::span<std::byte>> writer::typed_write_buffer(std::uint64_t size) {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  BLFX_CALL_SCOPE(impl_->calls, "writer");
  // The buffer below may be the one a building write's object lies in.
  if (impl_->is_busy()) {
    return detail::fail(invalid_state(busy_text));
  }
  // The same cap write() applies to every object, checked before the
  // buffer grows, so a struct never makes the writer allocate more.
  if (size > detail::max_written_object) {
    return detail::fail(errc::invalid_argument, "an object of " + std::to_string(size) +
                                                    " bytes is larger than the reader's default object cap of " +
                                                    std::to_string(detail::max_written_object) + " bytes");
  }
  const auto n = static_cast<std::size_t>(size);  // at most 64 MiB here
  std::vector<std::byte>& b = impl_->fallback;
  if (b.size() < n) {
    b.resize(n);
  }
  return std::span<std::byte>{b.data(), n};
}

// The body of write(object_view) and of blfx 0.1's typed-write steps (typed
// writes and the C interface's BLWriteObject have paths of their own, which
// apply the same rules to the bytes built or copied). The rules are those of
// object_view::from_bytes() (at least 16 bytes, "LOBJ", a size field of at
// least 16 equal to the span's size), the object cap, the type-10 rule and
// the time offset rule, so the bytes are checked without building a view.
result<void> writer::write_encoded(std::span<const std::byte> bytes) {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  BLFX_CALL_SCOPE(impl_->calls, "writer");
  impl& s = *impl_;
  if (!s.ready()) {
    return detail::fail(s.state_error());
  }
  // Nearly every object: writable, and it leaves room in the container, so
  // no sink is called.
  if (s.objects.write_in_room(bytes, s.options.allow_container_objects)) {
    return {};
  }
  if (const auto v = detail::classify_object(bytes, s.options.allow_container_objects);
      v.kind != detail::object_class::ok) {
    return detail::object_error(bytes.size(), v);
  }
  // Busy while the sink may be called (a container the object fills, the
  // truncate after a failure): a sink callback's writer call is refused, so
  // it cannot move the container's bytes under the sink, place an object the
  // container's end then drops, or regrow the fallback buffer `bytes` may
  // lie in (blfx 0.1's typed write).
  const impl::busy_scope scope(s);
  // `bytes` are the caller's and may lie in memory the sink changes or
  // frees when it is written to (a memory_sink's own bytes()), so an object
  // that does not fit the room left, and so ends a container while it is
  // placed, is copied first (object_writer::write_copied). Not when it lies
  // in the fallback buffer (blfx 0.1's typed write, typed_write_buffer()):
  // nothing regrows or frees that buffer while the writer is busy. The room
  // for the copy is made here, before anything is placed: a bad_alloc
  // leaves the writer as it was.
  const bool copied = bytes.size() > s.objects.room() && !s.in_fallback(bytes);
  if (copied) {
    s.objects.reserve_copy(bytes.size());
  }
  // One result, returned (named return value): no other is made and
  // destroyed on a write that succeeds.
  return s.guarded([&]() -> result<void> {
    auto r = copied ? s.objects.write_copied(*s.sink, bytes, s.level)
                    : s.objects.write_owned(*s.sink, bytes, s.level);
    if (!r) {
      r = detail::fail(s.on_io_error(std::move(r).error()));
    }
    return r;
  });
}

result<void> writer::set_application(std::uint8_t id, std::uint8_t major, std::uint8_t minor, std::uint8_t build) {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  BLFX_CALL_SCOPE(impl_->calls, "writer");
  if (impl_->is_busy()) {
    return detail::fail(invalid_state(busy_text));
  }
  if (impl_->closed) {
    return detail::fail(invalid_state(already_closed));
  }
  if (impl_->finished) {
    return detail::fail(invalid_state(closing));
  }
  impl_->options.application_id = id;
  impl_->options.application_major = major;
  impl_->options.application_minor = minor;
  impl_->options.application_build = build;
  return {};
}

result<void> writer::set_compression_level(int level) {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  BLFX_CALL_SCOPE(impl_->calls, "writer");
  if (impl_->is_busy()) {
    return detail::fail(invalid_state(busy_text));
  }
  if (impl_->closed) {
    return detail::fail(invalid_state(already_closed));
  }
  if (impl_->finished) {
    return detail::fail(invalid_state(closing));
  }
  if (level < 0) {
    return detail::fail(errc::invalid_argument, "compression level " + std::to_string(level) + " is negative");
  }
  impl_->level = level;
  return {};
}

result<void> writer::set_sync_on_close(bool on) {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  BLFX_CALL_SCOPE(impl_->calls, "writer");
  if (impl_->is_busy()) {
    return detail::fail(invalid_state(busy_text));
  }
  if (impl_->closed) {
    return detail::fail(invalid_state(already_closed));
  }
  if (impl_->finished) {
    return detail::fail(invalid_state(closing));
  }
  impl_->sync_on_close = on;
  return {};
}

result<void> writer::set_measurement_start(const system_time& start) {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  BLFX_CALL_SCOPE(impl_->calls, "writer");
  if (impl_->is_busy()) {
    return detail::fail(invalid_state(busy_text));
  }
  if (impl_->closed) {
    return detail::fail(invalid_state(already_closed));
  }
  if (impl_->finished) {
    return detail::fail(invalid_state(closing));
  }
  impl_->options.measurement_start = start;
  impl_->options.measurement_start_ns = 0;
  impl_->options.time_zone.reset();
  return {};
}

result<void> writer::set_measurement_start(const system_time& start, std::uint32_t start_ns,
                                           std::optional<time_zone_info> zone) {
#if BLFX_DEBUG_VIEWS
  // Held over the inner call too: this call changes the writer after it.
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  BLFX_CALL_SCOPE(impl_->calls, "writer");
#endif
  auto set = set_measurement_start(start);
  if (!set) {
    return set;
  }
  impl_->options.measurement_start_ns = start_ns;
  impl_->options.time_zone = zone;
  return {};
}

result<void> writer::set_comment_attribute(std::u16string_view name, std::u16string_view value) {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  BLFX_CALL_SCOPE(impl_->calls, "writer");
  impl& s = *impl_;
  if (s.is_busy()) {
    return detail::fail(invalid_state(busy_text));
  }
  if (s.closed) {
    return detail::fail(invalid_state(already_closed));
  }
  if (s.finished) {
    return detail::fail(invalid_state(closing));
  }
  // A failed writer writes no closing tail: the set is refused with its
  // failure, nothing stored.
  if (s.failed) {
    return detail::fail(s.failure());
  }
  // Refusals in this order: the version field, U+0000, an invalid unit,
  // the bound.
  // Only a closing tail carries attributes, and readers use it only from
  // this version field on (format-notes §15).
  if (s.options.version_field < detail::min_tail_version) {
    return detail::fail(errc::invalid_argument,
                        "a version field below 4010600: no closing tail would hold the comment attribute");
  }
  // The text is `name NUL value NUL`: a NUL inside either would split it.
  if (name.find(u'\0') != std::u16string_view::npos || value.find(u'\0') != std::u16string_view::npos) {
    return detail::fail(errc::invalid_argument, "a comment attribute's name or value holds U+0000");
  }
  // At width 2 the units are written as given, unpaired surrogates
  // included; at width 4 each surrogate pair becomes one unit, and an
  // unpaired surrogate, which has no 4-byte form, is refused (as the C
  // interface refuses type-118 text it must convert; format-notes §14).
  const int width = s.options.wide_char_width;
  const auto name_bytes = std::as_bytes(std::span<const char16_t>{name.data(), name.size()});
  const auto value_bytes = std::as_bytes(std::span<const char16_t>{value.data(), value.size()});
  std::uint64_t name_units = name.size();
  std::uint64_t value_units = value.size();
  if (width == 4) {
    const auto n = detail::count_valid({name_bytes, 2}, 4);
    const auto v = detail::count_valid({value_bytes, 2}, 4);
    if (!n || !v) {
      return detail::fail(errc::invalid_argument,
                          "a comment attribute's name or value holds an unpaired surrogate, which 4-byte text cannot "
                          "hold");
    }
    name_units = *n;
    value_units = *v;
  }
  // The bound: what blfx's default reader charges for the final region it
  // reads back, its payload cap (format-notes §15). A part longer than the
  // cap in units is past it whatever the rest, which also keeps the sums
  // below from wrapping.
  const std::uint64_t cap = reader_options{}.max_container_payload;
  const auto past_bound = [&]() {
    return detail::fail(errc::invalid_argument,
                        "the comment attributes' copies would pass blfx's default reader's payload cap of " +
                            std::to_string(cap) + " bytes");
  };
  if (name_units > cap || value_units > cap) {
    return past_bound();
  }
  // The attributes after this set, a set of a stored name measured without
  // the object it replaces.
  const std::uint64_t cost = attribute_cost(attribute_object_size(name_units, value_units, width));
  const auto replaced = s.attributes.find(name);
  std::uint64_t others = s.attributes_cost;
  if (replaced != s.attributes.end()) {
    const comment_attribute& old = replaced->second;
    const auto old_unit = static_cast<std::uint64_t>(old.width);
    others -= attribute_cost(attribute_object_size(old.name.size() / old_unit, old.value.size() / old_unit, old.width));
  }
  if (cost > cap || others > cap - cost) {
    return past_bound();
  }
  // Everything that allocates comes before the store changes: a bad_alloc
  // leaves the writer as it was. The store's key is the name's UTF-16 code
  // units as given, which is attribute_key() of the text stored at either
  // width (at width 4 a character above U+FFFF keys as its pair again), so
  // the order written is the order the reader lists (format-notes §15).
  comment_attribute a;
  a.width = width;
  const auto unit = static_cast<std::size_t>(width);
  a.name.resize(static_cast<std::size_t>(name_units) * unit);
  a.value.resize(static_cast<std::size_t>(value_units) * unit);
  if (width == 4) {
    (void)detail::convert_into({name_bytes, 2}, 4, a.name);
    (void)detail::convert_into({value_bytes, 2}, 4, a.value);
  } else {
    std::copy(name_bytes.begin(), name_bytes.end(), a.name.begin());
    std::copy(value_bytes.begin(), value_bytes.end(), a.value.begin());
  }
  if (replaced != s.attributes.end()) {
    replaced->second = std::move(a);  // no allocation: the vectors are moved
  } else {
    s.attributes.emplace(std::u16string(name), std::move(a));
  }
  s.attributes_cost = others + cost;
  return {};
}

result<void> writer::write_metadata(std::span<const std::byte> document, std::uint8_t type) {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  BLFX_CALL_SCOPE(impl_->calls, "writer");
  impl& s = *impl_;
  if (!s.ready()) {
    return detail::fail(s.state_error());
  }
  const std::size_t length = document.size();
  if (length == 0) {
    return detail::fail(errc::invalid_argument, "a metadata document needs at least one byte");
  }
  if (length >= max_metadata_document) {
    return detail::fail(errc::invalid_argument, "a metadata document of " + std::to_string(length) +
                                                    " bytes; at most 16777215 (its length shares a field with its "
                                                    "type)");
  }
  if (s.options.version_field < detail::min_tail_version) {
    return detail::fail(errc::invalid_argument,
                        "a version field below 4010600: no closing tail would list the metadata document");
  }
  if (!s.objects.document_fits_tail()) {
    return detail::fail(errc::invalid_argument,
                        "one more metadata document would make the closing tail larger than blfx's reader accepts "
                        "with its default options");
  }
  // Busy while the sink may be called (as in write_encoded).
  const impl::busy_scope scope(s);
  // The document list's room, then, when the document's chunks do not fit
  // the room left in the current container (so a container ends while it is
  // placed, and the sink's write may change or free memory the document
  // lies in, as a memory_sink's own bytes), a copy of the document read
  // from then on. Both before anything is placed, outside guarded(): a
  // bad_alloc leaves the writer as it was.
  s.objects.reserve_document();
  std::uint64_t encoded = 0;  // the chunks' bytes with their pads: below 2^25
  for (std::size_t at = 0; at < length; at += metadata_chunk_text) {
    const std::uint64_t chunk = metadata_chunk_head + std::min(metadata_chunk_text, length - at);
    encoded += chunk + chunk % 4;
  }
  std::span<const std::byte> text = document;
  if (encoded > s.objects.room()) {
    s.objects.reserve_copy(length);
    text = s.objects.keep_copy(document);
  }
  return s.guarded([&]() -> result<void> {
    // Each chunk built here (the writer's own memory, out of any sink's
    // reach) and written as a type-65 object of source 2 (format-notes
    // §12.1): header size 32, version 1, flags 0, client 0, object version
    // 0, timestamp 0; +32 = 2; +36 = the bytes from this chunk on, the type
    // in the top byte; +40 = this chunk's length; +44..+47 = 0.
    std::array<std::byte, metadata_chunk_head + metadata_chunk_text> chunk{};
    detail::object_place first{};
    for (std::size_t at = 0; at < length; at += metadata_chunk_text) {
      const std::size_t n = std::min(metadata_chunk_text, length - at);
      const auto size = static_cast<std::uint32_t>(metadata_chunk_head + n);
      const auto remaining = static_cast<std::uint32_t>(length - at);  // below 2^24
      // Every offset lies inside the array: the stores cannot fail.
      (void)store_le<std::uint32_t>(chunk, 0, 0x4A424F4Cu);  // "LOBJ"
      (void)store_le<std::uint16_t>(chunk, 4, 32);
      (void)store_le<std::uint16_t>(chunk, 6, 1);
      (void)store_le<std::uint32_t>(chunk, 8, size);
      (void)store_le<std::uint32_t>(chunk, 12, detail::attribute_object_type);
      (void)store_le<std::uint32_t>(chunk, 16, 0);
      (void)store_le<std::uint16_t>(chunk, 20, 0);
      (void)store_le<std::uint16_t>(chunk, 22, 0);
      (void)store_le<std::uint64_t>(chunk, 24, 0);
      (void)store_le<std::uint32_t>(chunk, 32, 2);
      (void)store_le<std::uint32_t>(chunk, 36, remaining | (std::uint32_t{type} << 24));
      (void)store_le<std::uint32_t>(chunk, 40, static_cast<std::uint32_t>(n));
      (void)store_le<std::uint32_t>(chunk, 44, 0);
      std::memcpy(chunk.data() + metadata_chunk_head, text.data() + at, n);
      detail::object_place place{};
      auto r = s.objects.write_metadata_chunk(*s.sink, std::span<const std::byte>{chunk}.first(size), s.level, place);
      if (!r) {
        return detail::fail(s.on_io_error(std::move(r).error()));
      }
      if (at == 0) {
        first = place;
      }
    }
    s.objects.add_document(first);
    return {};
  });
}

result<void> writer::write_metadata(std::string_view document, std::uint8_t type) {
  return write_metadata(std::as_bytes(std::span<const char>{document.data(), document.size()}), type);
}

result<void> writer::flush(flush_mode mode) {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  BLFX_CALL_SCOPE(impl_->calls, "writer");
  impl& s = *impl_;
  if (!s.ready()) {
    return detail::fail(s.state_error());
  }
  const auto bits = static_cast<unsigned>(mode);
  // Busy while the sink is called (as in write_encoded).
  const impl::busy_scope scope(s);
  return s.guarded([&]() -> result<void> {
    if ((bits & static_cast<unsigned>(flush_mode::container)) != 0) {
      // The open container even when it is empty, except right after an
      // object filled one exactly (format-notes §8).
      auto r = s.objects.end_container(*s.sink, s.level, true);
      if (!r) {
        return detail::fail(s.on_io_error(std::move(r).error()));
      }
    }
    if ((bits & static_cast<unsigned>(flush_mode::file)) != 0) {
      auto r = s.sink->flush();
      if (!r) {
        return detail::fail(s.on_flush_error(std::move(r).error()));
      }
    }
    return {};
  });
}

file_info writer::statistics() const {
  if (!impl_) {
    return file_info{};
  }
  const impl& s = *impl_;
  if (s.closed) {
    return s.final_info;
  }
  if (s.finished) {
    // The header close() wrote; the writer is not closed until close()
    // returns. The sink is not asked: a file the writer opened may be
    // released already.
    file_info fi = s.final_info;
    fi.closed = false;
    return fi;
  }
  // The sink's size first, in its own statement, counted in busy_word
  // while it runs: a writer call from the sink's size() is refused, and
  // destroying, assigning to or moving from the writer there aborts, as from
  // any sink callback. building_bit is not written, so a mark a calling
  // write holds stays in place, and concurrent statistics() calls only count
  // up and down.
  // size() is noexcept, so the decrement always runs. The header is made
  // after it, from the state it left.
  impl& m = *impl_;
  std::atomic_ref<std::uint32_t>(m.busy_word).fetch_add(impl::asking_size_unit, std::memory_order_relaxed);
  const std::uint64_t sink_size = m.sink->size();
  std::atomic_ref<std::uint32_t>(m.busy_word).fetch_sub(impl::asking_size_unit, std::memory_order_relaxed);
  return info_from(s.header(true), sink_size, false);
}

result<void> writer::close() {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  BLFX_CALL_SCOPE(impl_->calls, "writer");
  impl& s = *impl_;
  if (s.is_busy()) {
    return detail::fail(invalid_state(busy_text));
  }
  if (s.closed) {
    if (s.close_error) {
      return detail::fail(*s.close_error);
    }
    return {};
  }
  // Busy while the sink and a file the writer opened are called (as in
  // write_encoded): also when the destructor or a move assignment closes.
  const impl::busy_scope scope(s);
  return s.guarded([&]() -> result<void> {
    if (!s.finished) {
      // 1. The last container, with its pad (format-notes §8); also after a
      // failed flush, which tore nothing and kept it (its write error, if
      // any, is named in the message). A writer that writes the closing
      // tail writes it even when it is empty, except right after an object
      // filled one exactly, as the reference library does (format-notes
      // §8); any other writes it only when it holds bytes.
      std::optional<error> held_error;
      const bool tail_due = !s.failed && s.stage == impl::tail_stage::none &&
                            s.options.version_field >= detail::min_tail_version;
      if (!s.failed) {
        auto r = s.objects.end_container(*s.sink, s.level, tail_due);
        if (!r) {
          (void)s.on_io_error(std::move(r).error());
        }
      } else if (s.held_kept) {
        s.held_kept = false;  // tried once: a throw below drops it with the cut
        auto r = s.objects.end_container(*s.sink, s.level, false);
        if (!r) {
          held_error = std::move(r).error();
          s.try_truncate();
        }
      } else if (!s.truncated) {
        // 2. A failed writer whose truncate failed, or was interrupted: once
        // more, so that the header below describes the file.
        s.try_truncate();
      }
      // The closing tail (format-notes §8, §15): by a writer that has not
      // failed, with a version field from which readers use it. The data's
      // end is recorded first: an error or throw while the regions are
      // written cuts the sink back to it (try_truncate), and the header
      // below then describes the data alone.
      if (tail_due && !s.failed) {
        s.data_end = s.objects.good_end();
        s.data_containers_size = s.objects.containers_size();
        s.stage = impl::tail_stage::regions;
        auto r = s.write_regions();
        if (!r) {
          error e = std::move(r).error();
          e.message = "writing the closing tail failed: " + e.message;
          (void)s.on_io_error(std::move(e));
        }
      }
      // 3. The header, rewritten in place: after a failure it describes the
      // containers before the failure and the objects they hold whole.
      detail::raw_header h = s.header(false);
      auto rewritten = s.sink->write_at(0, detail::serialise_file_header(h));
      bool rewrite_noted = true;  // a failed rewrite is named below
      std::optional<error> after_cut_error;
      if (rewritten) {
        if (s.stage == impl::tail_stage::written) {
          s.stage = impl::tail_stage::on_disk;
        }
      } else if (s.stage == impl::tail_stage::written) {
        // The tail is down but the header naming it is not: the sink is cut
        // back to the data (the rewrite's error is the writer's failure
        // now, not named again below), and the header that describes the
        // cut file written once more, since the failed write may have torn
        // the header on disk.
        (void)s.on_io_error(std::move(rewritten).error());
        rewrite_noted = false;
        h = s.header(false);
        auto again = s.sink->write_at(0, detail::serialise_file_header(h));
        if (!again) {
          after_cut_error = std::move(again).error();
        }
      }
      // 4. Flush: blfx's own file sink through flush_for_close(), which
      // skips the operating system's sync when set_sync_on_close(false) was
      // called; any other sink through its flush(), as always.
      auto flushed =
          s.sync_target != nullptr ? s.sync_target->flush_for_close(s.sync_on_close) : s.sink->flush();
      // The error returned: the writer's own failure, else the first failed
      // step; every later failed step is named in its message. Made while
      // the writer's own file is still open: a throw up to here leaves it
      // open, and the next close() redoes these steps on it.
      std::optional<error> outcome;
      if (s.failed) {
        outcome = s.failure();
        // Only a closing tail carries them: unless it is on disk (a failure
        // after the header naming it was written), they are lost. When the
        // tail's bytes could be neither cut nor zeroed, they stay in the
        // sink, past the file the header describes.
        if (!s.attributes.empty() && s.stage != impl::tail_stage::on_disk) {
          const bool kept =
              s.stage == impl::tail_stage::cut && s.removal == impl::tail_removal::kept;
          outcome->message += "; the " + std::to_string(s.attributes.size()) + " comment attribute(s) set " +
                              (kept ? "are not part of the file's closing tail" : "were not written");
        }
        // Only the closing tail lists the documents (format-notes §15):
        // without it, those of their chunks that are still in the data
        // (the cut after a failure can drop some) read as type-65 objects.
        if (!s.objects.documents().empty() && s.stage != impl::tail_stage::on_disk) {
          outcome->message += "; the " + std::to_string(s.objects.documents().size()) +
                              " metadata document(s) written are not listed (any of their chunks still in the "
                              "data read as type-65 objects)";
        }
      }
      if (held_error) {
        note_step(outcome, std::move(*held_error), "writing the container a failed flush kept");
      }
      if (rewrite_noted && !rewritten) {
        note_step(outcome, std::move(rewritten).error(), "rewriting the file header");
      }
      if (after_cut_error) {
        note_step(outcome, std::move(*after_cut_error), "rewriting the file header after the cut");
      }
      if (!flushed) {
        note_step(outcome, std::move(flushed).error(), "flushing the sink");
      }
      s.final_info = info_from(h, s.sink->size(), true);
      s.outcome = std::move(outcome);
      s.finished = true;
    }
    // 5. Close a file the writer opened: called once, and the sink is never
    // used again (on_exception does nothing once finished).
    if (s.file != nullptr && !s.file_close_noted) {
      if (!s.file_close_called) {
        s.file_close_called = true;
        auto released = s.file->close();
        if (!released) {
          note_step(s.outcome, std::move(released).error(), "closing the file");
        }
      } else {
        // An exception came after the close was called and before its
        // result was added: its own error is lost; the interruption is named.
        constexpr const char* text = "closing the file was interrupted by an exception";
        if (!s.outcome) {
          s.outcome = error{errc::io_error, 0, 0, 0, false, text};
        } else {
          s.outcome->message += std::string("; ") + text;
        }
      }
      s.file_close_noted = true;
    }
    // The result is made before the writer is marked closed and its own
    // file's sink destroyed: a throw here leaves close() to be called again.
    result<void> done{};
    if (s.outcome) {
      done = detail::fail(*s.outcome);
    }
    s.close_error = std::move(s.outcome);
    s.closed = true;
    if (s.file != nullptr) {
      s.file = nullptr;
      s.sync_target = nullptr;
      s.sink.reset();
    }
    return done;
  });
}

result<void> copy(reader& from, writer& to) {
  for (;;) {
    auto next = from.next();
    if (!next) {
      return detail::fail(std::move(next).error());
    }
    if (!next.value()) {
      return {};
    }
    auto w = to.write(*next.value());
    if (!w) {
      return w;
    }
  }
}

namespace detail {

result<writer> writer_access::create_closing(std::unique_ptr<closing_sink> sink, const writer_options& options) {
  closing_sink* const file = sink.get();
  return writer::make(std::unique_ptr<byte_sink>(std::move(sink)), options, file);
}

result<void> writer_access::write_bytes(writer& w, std::span<const std::byte> object) {
  return w.write_encoded(object);
}

result<void> writer_access::write_disk_form(writer& w, std::uint64_t size, fill_ref fill) {
  if (!w.impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  BLFX_CALL_SCOPE(w.impl_->calls, "writer");
  // Built in the slot in every build: no caller code runs, so nothing can
  // keep the span (and the build runs under the sanitizers in place).
  const auto build = [&](std::span<std::byte> out) BLFX_WRITE_LAMBDA_INLINE -> bool {
    return fill.fill(fill.context, out);
  };
  return w.impl_->built_write(size, false, build);
}

namespace {

// One copy of the `n` bytes at `in`, 32 or more. Up to 64, as nearly every
// fixed-size object has, in blocks of 16 without a call: the last 32 bytes,
// then the first 32 over them, so that the header is whole in the last two
// stores and is read back from them without waiting.
BLFX_WRITE_STEP_INLINE void copy_object(std::byte* out, const std::byte* in, std::size_t n) noexcept {
  if (n > 64) {
    std::memcpy(out, in, n);
    return;
  }
  std::memcpy(out + (n - 32), in + (n - 32), 16);
  std::memcpy(out + (n - 16), in + (n - 16), 16);
  std::memcpy(out, in, 16);
  std::memcpy(out + 16, in + 16, 16);
}

// write_copy()'s fill when the object does not go straight into the
// container.
struct copy_fill {
  const void* object;
  std::uint32_t type;
  writer_access::copy_fn copy;

  static bool run(const void* context, std::span<std::byte> out) noexcept {
    const auto& f = *static_cast<const copy_fill*>(context);
    if (f.copy == nullptr) {
      std::memcpy(out.data(), f.object, out.size());
    } else {
      f.copy(out.data(), f.object, out.size());
    }
    return load_le<std::uint32_t>(out, 12).value_or(0) == f.type;  // out has 16 bytes or more
  }
};

}  // namespace

bool writer_access::write_copy(writer& w, const void* object, std::uint32_t size, std::uint32_t type, copy_fn copy) {
  if (w.impl_) {
    BLFX_CALL_SCOPE(w.impl_->calls, "writer");
    writer::impl& s = *w.impl_;
    // Nearly every object: one of 32 bytes or more that leaves room in the
    // container after the longest pad, no larger than one before it (the
    // fallback buffer grows with the largest object, built_write()). No sink
    // is called, and only a rule the copy breaks is left to refuse it.
    if (s.ready() && size >= timed_object_min_size && std::uint64_t{size} + 3 < s.objects.room() &&
        size <= s.fallback.size()) {
      const payload_slot slot = s.objects.slot(size);
      if (copy == nullptr) {
        copy_object(slot.data, static_cast<const std::byte*>(object), size);
      } else {
        copy(slot.data, object, size);
      }
      // The slot is `size` bytes, 32 or more.
      const std::span<const std::byte> base_header{slot.data, min_object_size};
      return load_le<std::uint32_t>(base_header, 12).value_or(0) == type &&
             s.objects.commit_in_room(slot, s.options.allow_container_objects);
    }
  }
  const copy_fill fill{object, type, copy};
  return write_disk_form(w, size, {&fill, &copy_fill::run}).has_value();
}

std::size_t writer_access::fallback_capacity(const writer& w) noexcept {
  return w.impl_ ? w.impl_->fallback.capacity() : 0;
}

result<encode_options> writer_access::typed_write_options(const writer& w) { return w.typed_write_options(); }

result<std::span<std::byte>> writer_access::typed_write_buffer(writer& w, std::uint64_t size) {
  return w.typed_write_buffer(size);
}

std::size_t writer_access::built_in_container(const output_provider& output) noexcept {
  const writer_output* const w = output_provider_access::writer_output_of(output);
  return w != nullptr ? w->taken : 0;
}

void writer_access::count_more_objects(writer& w, std::uint64_t n) noexcept {
  if (w.impl_) {
    w.impl_->objects.count_more_for_testing(n);
  }
}

void writer_access::append_metadata_entries_for_testing(writer& w, std::size_t n) {
  if (w.impl_) {
    w.impl_->objects.append_documents_for_testing(n);
  }
}

const attribute_store* writer_access::pending_attributes(const writer& w) noexcept {
  return w.impl_ ? &w.impl_->attributes : nullptr;
}

}  // namespace detail

}  // namespace blfx

#undef BLFX_WRITE_STEP_INLINE
#undef BLFX_WRITE_GUARD_INLINE
#undef BLFX_WRITE_LAMBDA_INLINE
#undef BLFX_WRITE_RARE_STEP
