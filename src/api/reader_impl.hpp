// The state behind blfx::reader (internal): reader::impl, shared by the
// reader's own calls (src/api/reader.cpp) and the C interface's peek and
// read entries (src/api/reader_peek.cpp).
#ifndef BLFX_SRC_API_READER_IMPL_HPP
#define BLFX_SRC_API_READER_IMPL_HPP

#include <blfx/config.hpp>
#include <blfx/reader.hpp>
#include <blfx/wide_text.hpp>

#include "../format/container_reader.hpp"
#include "../format/file_header.hpp"
#include "../format/object_stream.hpp"
#include "../format/recording_source.hpp"
#include "../format/seek_index.hpp"
#include "../format/tail.hpp"
#include "../result_util.hpp"
#include "../types/seek_key.hpp"
#include "../types/type_facts.hpp"
#include "call_owner.hpp"
#include "reader_access.hpp"
#include "view_access.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

namespace blfx {

namespace detail {

inline void view_access::decode_header(object_view& view, std::uint32_t object_size, std::uint32_t type,
                                object_flags stream_flags) noexcept {
  const std::size_t body = decode_common_header_into(view.header_, view.bytes_, object_size);
  view.body_offset_ = std::min(body, view.bytes_.size());  // as object_view's constructor clamps it
  view.anomalies_ = framed_anomalies(stream_flags, type, view.header_.header_version);
}

// The result is made first and the view it holds decoded in place; its one
// return is that result. Inline, and used only by viewed(), which the
// two hand_out functions below return, so that it is built in next()'s own
// return slot.
inline result<std::optional<object_view>> view_access::make_decoded(std::span<const std::byte> bytes,
                                                             std::uint32_t object_size, std::uint32_t type,
                                                             object_flags stream_flags,
                                                             const std::uint64_t* generation, std::uint64_t stamp) {
  result<std::optional<object_view>> out{std::optional<object_view>{make_undecoded(bytes, generation, stamp)}};
  decode_header(*out.value(), object_size, type, stream_flags);
  return out;
}

}  // namespace detail

struct reader::impl {
  impl(std::unique_ptr<byte_source> src, const reader_options& opts, const file_info& fi, std::uint64_t end,
       detail::container_reader containers) noexcept
      : source(std::move(src)),
        watched(*source),
        options(opts),
        info(fi),
        data_end(end),
        stream(std::move(containers), opts) {}

  // Every call that may reuse or free the bytes a view points at starts
  // here: the views handed out so far fail the debug check from now on, and
  // the debug build's copy of the last object is freed.
  void invalidate() noexcept {
    ++generation;
    handed.reset();
  }

  std::unique_ptr<byte_source> source;  // the container reader points at it
  // `source`, watched: the streams made after open() (a rewind, the claim's
  // deciding read, the seek's scan and its index checks) read through it,
  // so that an error the source reported, whatever its code (a source's
  // errc::truncated too), is told from a property of the file.
  detail::recording_source watched;
  reader_options options;
  file_info info;
  std::uint64_t data_end;  // where next() stops: the file's end, or a valid tail's start
  detail::object_stream stream;
  tail_info tail;          // filled by open(); only marked dropped after it, never freed
  // The tail was found valid (or valid without its final region), and no
  // read has refuted the claim since (docs/format-notes.md §15).
  bool claim_held = false;
  // open() found everything but one thing: whether 0x48 is a container
  // boundary, which the read of the data tells as it gets there, or prove()
  // before that. info.tail already reports the claim as valid; nothing else
  // uses the tail meanwhile, and data_end is the file's end. Never together
  // with claim_held.
  bool claim_pending = false;
  detail::claimed_tail claim;  // what open() found at and after 0x48, for each stream
  // return_tail_objects: the final region's objects (the tail
  // region's are tail's), and how many of the two lists next() and
  // skip() have passed since the data region's read ended.
  std::vector<object> final_objects;
  std::size_t served = 0;
  // The seek index decoded from a valid tail's objects (it points into
  // them); used only while the claim stands.
  detail::seek_index index;
  // The views' debug stamp. It lives here, on the heap, so that a move keeps
  // its address and a destruction frees it.
  std::uint64_t generation = 0;
  // BLFX_DEBUG_VIEWS: the object last handed out, in its own allocation.
  std::unique_ptr<std::byte[]> handed;
#if BLFX_DEBUG_VIEWS
  // The thread inside a call that changes the reader (call_owner.hpp): a
  // call from another thread meanwhile aborts. It lives here, on the heap,
  // so that a move keeps it with the state it guards.
  detail::call_owner calls;
#endif
  // A skip() (or the C interface's skip_for_read(), reader_peek.cpp) has
  // started and not returned: set before its first step, so a throw
  // anywhere in it (framing included) leaves it to be finished.
  bool skip_pending = false;
  // The error that ended the read, while the walk it waits for runs
  // (ended_with()): left here by a throw, and returned by the next call that
  // reads.
  std::optional<error> owed;
  // The walk that the end of the stream's read asked for (at_end()) failed
  // with an error of the source's: the end does not ask again until the
  // reader is repositioned.
  bool end_walk_failed = false;

  // Hands the tail claim to a new stream, which stops at 0x48 and may read
  // on to the file's end when the claim falls (object_stream).
  void arm(detail::object_stream& fresh) const noexcept {
    if (claim_held) {
      fresh.allow_extension(claim);
    } else if (claim_pending) {
      fresh.await_claim(claim);
    }
  }

  // The pending claim is decided, by the reader's stream or by a walk.
  void decide(const detail::walk_stop& stop) noexcept {
    claim_pending = false;
    if (stop.what == detail::walk_stop::kind::landed) {
      claim_held = true;
      data_end = claim.tail_offset;
      stream.claim_decided(true);
      return;
    }
    // As open() reports a claim whose walk fails: the whole file is data.
    info.tail = detail::walk_status(stop);
    info.tail_check_offset = stop.offset;
    stream.claim_decided(false);
    index.drop();
    final_objects.clear();
    detail::tail_access::refuse(tail);
  }

  // Decides a pending claim now, by the walk over the container headers (one
  // small read each). An error is the source's: the claim stays pending, and
  // the next need tries again. Touches no view and no position.
  result<void> prove() {
    if (!claim_pending) {
      return {};
    }
    auto stop = detail::walk_to_tail(watched, info.header_length, claim.tail_offset, info.actual_file_size, options);
    if (!stop) {
      return detail::fail(std::move(stop).error());
    }
    decide(stop.value());
    return {};
  }

  // Every error of the reader's stream in peek(), next() and skip() goes
  // through here. When it ended the read before the read reached 0x48, the
  // claim is decided first, so that what the reader reports, and whether the
  // tail's objects follow, do not depend on where the read ended. An error
  // the source reports meanwhile leaves the claim pending; the read's own is
  // the one returned, and the end that follows makes the walk again
  // (at_end()). A throw leaves it in `owed`.
  error ended_with(error e) {
    sync();
    if (!claim_pending || !stream.ended()) {
      return e;
    }
    owed.emplace(std::move(e));
    return pay();
  }
  error pay() {
    (void)prove();
    error e = std::move(*owed);
    owed.reset();
    return e;
  }

  // Every end of the stream's read goes through here, before the tail's
  // objects are looked at (to_serve()): first an error still owed. Then a
  // claim the read left pending is decided, since a read can end without
  // deciding it: its own error's walk failed, or recovery mode passed over
  // damage that only the source reported. An error of the source's in that
  // is returned once when the tail's objects were asked for, and the next
  // call gives the end; else nothing the caller asked for is missing, and
  // check_tail() tells it. A throw changes nothing: the call made again
  // tries again.
  result<void> at_end() {
    if (owed) {
      return detail::fail(pay());
    }
    sync();
    if (!claim_pending || end_walk_failed) {
      return {};
    }
    auto proved = prove();
    if (proved) {
      return {};
    }
    end_walk_failed = true;
    if (!options.return_tail_objects) {
      return {};
    }
    return proved;
  }

  // With return_tail_objects, once the data region's read has ended (the
  // stream's frame() gave its end) and while the claim stands: the next of
  // the tail region's objects, then of the final region's, in file
  // order, from the copies open() made; none when all were passed.
  [[nodiscard]] const object* to_serve() const noexcept {
    if (!options.return_tail_objects || !claim_held) {
      return nullptr;
    }
    const std::span<const object> tail_objects = tail.objects();
    if (served < tail_objects.size()) {
      return &tail_objects[served];
    }
    const std::size_t i = served - tail_objects.size();
    return i < final_objects.size() ? &final_objects[i] : nullptr;
  }

  // After every stream call, an error included: a pending claim the stream
  // decided is settled; a refuted claim reports
  // not_a_boundary at 0x48 from now on, the data region is the whole file
  // (for rewind() too), and tail() reports nothing (its storage kept, so
  // nothing a caller took from it before is freed).
  void sync() noexcept {
    if (claim_pending) {
      if (const auto& stop = stream.claim_boundary()) {
        decide(*stop);
      }
    }
    if (claim_held && stream.claim_refuted()) {
      claim_held = false;
      data_end = info.actual_file_size;
      info.tail = tail_status::not_a_boundary;
      info.tail_check_offset = info.tail_offset;
      detail::tail_access::drop(tail);
    }
  }

  // Applies a refuted claim when the call that holds it returns, an error
  // or a throw included.
  struct claim_sync {
    impl& state;
    explicit claim_sync(impl& s) noexcept : state(s) {}
    claim_sync(const claim_sync&) = delete;
    claim_sync& operator=(const claim_sync&) = delete;
    ~claim_sync() { state.sync(); }
  };

  // A fresh stream at the first object, armed with the claim while it
  // stands (after a refuted one data_end is the file's end).
  result<detail::object_stream> linear_stream() {
    auto containers = detail::container_reader::open(watched, info.header_length, data_end, options);
    if (!containers) {
      return detail::fail(std::move(containers).error());
    }
    detail::object_stream fresh(std::move(containers).value(), options);
    arm(fresh);
    return fresh;
  }

  // A fresh stream at the first object, as rewind() makes it.
  result<void> restart() {
    auto fresh = linear_stream();
    if (!fresh) {
      return detail::fail(std::move(fresh).error());
    }
    stream = std::move(fresh).value();
    served = 0;
    skip_pending = false;  // the skip's object is no longer ahead
    owed.reset();
    end_walk_failed = false;
    return {};
  }

  // Whether a read from the first object makes the standing claim fall
  // (docs/format-notes.md §15): it reads on, passing over every object,
  // until the claim falls (true) or the read ends (false), at the data
  // region's end or at an error that ends it (any error in strict mode;
  // recovery mode goes on after a damaged container or object, as next()
  // does). An error the source reports is returned, whatever its code (a
  // source's errc::truncated is not a cut file): the read cannot tell.
  result<bool> claim_falls_from_start() {
    const std::uint64_t failures_before = watched.failures();
    const auto source_error = [&](const error& e) noexcept {
      return e.code == errc::io_error || watched.failures() != failures_before;
    };
    auto fresh = linear_stream();
    if (!fresh) {
      return detail::fail(std::move(fresh).error());
    }
    detail::object_stream& s = fresh.value();
    const bool recover = options.recovery == recovery_mode::recover;
    for (;;) {
      auto framed = s.frame();
      if (s.claim_refuted()) {
        return true;
      }
      if (!framed) {
        if (source_error(framed.error())) {
          return detail::fail(std::move(framed).error());
        }
        if (recover && !s.ended()) {
          continue;
        }
        return false;
      }
      if (!framed.value()) {
        return false;
      }
      auto passed = s.discard();
      if (s.claim_refuted()) {
        return true;
      }
      if (!passed) {
        if (source_error(passed.error())) {
          return detail::fail(std::move(passed).error());
        }
        if (recover && !s.ended()) {
          continue;
        }
        return false;
      }
      s.release();
    }
  }

  // After every call of the reader's stream in peek(), next() and skip()
  // (the C interface's entries in reader_peek.cpp call it only when
  // crossing_pending(), its first test):
  // a stream that a seek started at an index entry never makes the claim
  // fall itself (object_stream::crossing_pending()). Where it would, a read
  // from the first object decides (docs/format-notes.md §16): when that read
  // makes the claim fall too, the stream makes it and reads on as a read of
  // the whole file; else the index is not used again, and the read that
  // started at the entry ends there, as a read of the data region alone
  // ends at an object cut by its end (errc::truncated, index_relative),
  // nothing past 0x48 handed out, the claim and the tail kept. A throw
  // leaves the crossing to be decided by the call's retry.
  result<void> settle() {
    if (!stream.crossing_pending()) {
      return {};
    }
    auto falls = claim_falls_from_start();
    if (!falls) {
      stream.finish();  // an error the source reported: the reader is at its end
      return detail::fail(std::move(falls).error());
    }
    if (falls.value()) {
      stream.adopt_crossing();
      sync();
      return {};
    }
    index.drop();
    return detail::fail(stream.end_at_claim());
  }

  // The tail region's and the final region's objects in the order next()
  // serves them (return_tail_objects, the claim standing): the i-th, or
  // none past the last.
  [[nodiscard]] const object* served_object(std::size_t i) const noexcept {
    const std::span<const object> tail_objects = tail.objects();
    if (i < tail_objects.size()) {
      return &tail_objects[i];
    }
    i -= tail_objects.size();
    return i < final_objects.size() ? &final_objects[i] : nullptr;
  }

  // How far into the data region (the header's end to data_end) a scan
  // that has reached the container at `container_offset` has come, from 0
  // to 1 (0 for an empty region).
  [[nodiscard]] double progress_at(std::uint64_t container_offset) const noexcept {
    const std::uint64_t first = info.header_length;
    if (data_end <= first || container_offset <= first) {
      return 0.0;
    }
    if (container_offset >= data_end) {
      return 1.0;
    }
    return static_cast<double>(container_offset - first) / static_cast<double>(data_end - first);
  }

  // seek_time() (blfx/reader.hpp; docs/format-notes.md §16). The scan
  // runs on a stream of its own, which becomes the reader's on every return,
  // a value or an error; a throw (an allocation failure, a throwing source)
  // leaves the reader's stream, a pending peek or skip and the tail
  // objects' cursor as they were, so a retried call starts from the same
  // state. What the scan learnt about the file stays: entries verified, an
  // index dropped.
  //
  // With a hook (reader_access.hpp) the scan reports its progress before
  // its first frame and before comparing each object it frames; when the
  // hook cancels, the reader is positioned where the scan started (a fresh
  // stream at the verified entry, or at the first object once the scan
  // started or went back there), `*cancelled` is set and false returned.
  result<bool> seek(std::uint64_t ns, const seek_options& opts, const detail::seek_hook* hook = nullptr,
                    bool* cancelled = nullptr) {
    const bool recover = options.recovery == recovery_mode::recover;
    std::optional<detail::object_stream> work;
    bool from_index = false;
    // The furthest progress reported so far: a scan that goes back to the
    // first object never reports less.
    double reached = 0.0;
    const auto report = [&](double progress) -> bool {
      reached = (std::max)(reached, progress);
      return hook != nullptr && hook->call != nullptr && hook->call(hook->context, reached);
    };
    // Every outcome repositions: no skip is pending, and the tail's objects
    // come after the data again (`serve` of them already passed).
    const auto commit = [&](std::size_t serve) noexcept {
      stream = std::move(*work);
      served = serve;
      skip_pending = false;
      owed.reset();
      end_walk_failed = false;
    };
    // An error before the scan has a stream (one the source reported): the
    // reader is at its end.
    const auto end_with = [&](error e) -> result<bool> {
      stream.finish();
      served = 0;
      skip_pending = false;
      owed.reset();
      end_walk_failed = false;
      return detail::fail(std::move(e));
    };
    const auto start_linear = [&]() -> result<void> {
      auto fresh = linear_stream();
      if (!fresh) {
        return detail::fail(std::move(fresh).error());
      }
      work.emplace(std::move(fresh).value());
      return {};
    };
    // A stream where the scan starts: at a verified index entry when the
    // index serves the target, else at the first object.
    const auto start_scan = [&]() -> result<void> {
      from_index = false;
      if (!opts.exact && claim_held && index.usable()) {
        const detail::index_place place{&watched, info.header_length, data_end, &options, &claim, &watched};
        auto started = index.start(ns, place);
        if (!started) {
          return detail::fail(std::move(started).error());
        }
        if (started.value()) {
          work.emplace(std::move(*started.value()));
          from_index = true;
        }
      }
      if (!from_index) {
        return start_linear();
      }
      return {};
    };
    // A cancel: back to where the scan started (a stream made afresh, since
    // the scan's own has moved on), as the reader's position.
    const auto cancel = [&](bool moved) -> result<bool> {
      if (moved) {
        auto again = from_index ? start_scan() : start_linear();
        if (!again) {
          return end_with(std::move(again).error());
        }
      }
      commit(0);
      if (cancelled != nullptr) {
        *cancelled = true;
      }
      return false;
    };
    // The index, the tail's objects and the progress rest on the claim.
    if (auto proven = prove(); !proven) {
      return end_with(std::move(proven).error());
    }
    if (auto started = start_scan(); !started) {
      return end_with(std::move(started).error());
    }
    if (report(0.0)) {
      return cancel(false);
    }
    for (;;) {
      if (from_index && work->crossing_pending()) {
        // The stream that started at an index entry met an object that
        // would make the claim fall. Such a stream never decides the claim
        // (the entry may not name an object boundary of the file's object
        // stream): the index is not used again, and the seek is made from
        // the first object, whose read decides the claim.
        index.drop();
        from_index = false;
        auto fresh = start_linear();
        if (!fresh) {
          return end_with(std::move(fresh).error());
        }
      }
      detail::object_stream& s = *work;
      auto framed = s.frame();
      if (from_index && s.crossing_pending()) {
        continue;
      }
      if (!framed) {
        if (recover && !s.ended()) {
          continue;  // a damaged container or object, passed over
        }
        commit(0);
        return detail::fail(std::move(framed).error());
      }
      if (!framed.value()) {
        // The data's end. A valid tail's objects follow only when next()
        // returns them.
        if (options.return_tail_objects && claim_held && !s.claim_refuted()) {
          for (std::size_t i = 0;; ++i) {
            const object* o = served_object(i);
            if (o == nullptr) {
              commit(i);
              return false;
            }
            const std::span<const std::byte> bytes = o->view().bytes();
            const auto key = detail::object_seek_key(bytes, static_cast<std::uint32_t>(bytes.size()));
            if (key && *key >= ns) {
              commit(i);
              return true;
            }
          }
        }
        commit(0);
        return false;
      }
      if (report(progress_at(s.framed().file_offset))) {
        return cancel(true);
      }
      auto first = s.header_bytes();
      if (from_index && s.crossing_pending()) {
        continue;
      }
      if (!first) {
        if (recover && !s.ended()) {
          continue;
        }
        commit(0);
        return detail::fail(std::move(first).error());
      }
      const auto key = detail::object_seek_key(first.value(), s.framed().object_size);
      if (key && *key >= ns) {
        // The object is read whole before the seek returns, and kept for the
        // next peek() and next(): what a read of it meets (a damaged
        // container, the stream's end) is met here, as next() would meet it.
        auto whole = s.take();
        if (from_index && s.crossing_pending()) {
          continue;
        }
        if (!whole) {
          if (recover && !s.ended()) {
            continue;  // passed over, as other damage: on to the next object with a key
          }
          commit(0);  // the reader where next() would leave it after that error
          return detail::fail(std::move(whole).error());
        }
        commit(0);
        return true;  // taken: the next peek() and next() give it
      }
      auto passed = s.discard();
      if (from_index && s.crossing_pending()) {
        continue;
      }
      if (!passed) {
        if (recover && !s.ended()) {
          continue;
        }
        commit(0);
        return detail::fail(std::move(passed).error());
      }
      s.release();
    }
  }

  // Passes over the next object for the pending skip. Every return, an
  // error included, ends the skip; only a throw leaves it pending.
  result<bool> finish_skip() {
    auto framed = stream.frame();  // a skip that threw part-way is still framed
    if (!framed) {
      auto e = ended_with(std::move(framed).error());
      skip_pending = false;
      return detail::fail(std::move(e));
    }
    // settle()'s own first test, made here (as reader_peek.cpp does): its
    // call is rare, and a call made on every object costs its frame.
    if (stream.crossing_pending()) {
      if (auto settled = settle(); !settled) {
        skip_pending = false;
        return detail::fail(std::move(settled).error());
      }
    }
    if (!framed.value()) {
      auto ended = at_end();
      skip_pending = false;
      if (!ended) {
        return detail::fail(std::move(ended).error());
      }
      if (to_serve() != nullptr) {
        ++served;  // a tail object: not counted in objects_read
        return true;
      }
      return false;
    }
    auto d = stream.discard();
    if (!d) {
      auto e = ended_with(std::move(d).error());
      skip_pending = false;
      return detail::fail(std::move(e));
    }
    if (stream.crossing_pending()) {  // settle()'s own first test, as above
      if (auto settled = settle(); !settled) {
        skip_pending = false;
        return detail::fail(std::move(settled).error());
      }
    }
    stream.release();
    ++info.objects_read;
    skip_pending = false;
    return true;
  }

  // next()'s result for the object just taken (`bytes`, osz of them).
  result<std::optional<object_view>> hand_out(std::span<const std::byte> bytes) {
    const detail::framed_object& f = stream.framed();
    result<std::optional<object_view>> out = viewed(bytes, f.type, f.flags);
    sync();
    stream.release();
    ++info.objects_read;
    return out;
  }

  // next() for an object object_stream::whole_ahead() found: what frame(),
  // take() and hand_out() do for it. No container was loaded since the last
  // call, so nothing about the tail claim can have changed: no sync(). The
  // stream moves last, after what can throw (the debug build's copy).
  result<std::optional<object_view>> hand_out_whole(const detail::whole_object& o) {
    result<std::optional<object_view>> out = viewed(o.bytes, o.type, o.flags);
    pass_whole(o);
    return out;
  }
  // Past that object, counted: a skip() of it, whole.
  void pass_whole(const detail::whole_object& o) noexcept {
    stream.whole_pass(o);
    ++info.objects_read;
  }
  // No skip() left unfinished, and the next object is such a one. (A skip()
  // a throw left pending finds the stream framed, ended, searching or short
  // of bytes, which whole_ahead() refuses by itself; tested all the same, so
  // that the object it owes is never handed out.)
  [[nodiscard]] bool whole_ahead(detail::whole_object& o) const noexcept {
    return !skip_pending && stream.whole_ahead(o);
  }

  // The view next() hands out for an object of these bytes, type and stream
  // flags, its header decoded straight into the result returned
  // (view_access::make_decoded). header_mismatch is known once the object is
  // framed: its type number names the header its objects carry (format-notes
  // §9).
  result<std::optional<object_view>> viewed(std::span<const std::byte> bytes, std::uint32_t type,
                                            object_flags flags) {
    const std::uint64_t* stamp_of = nullptr;
#if BLFX_DEBUG_VIEWS
    // Every object handed out gets its own allocation, freed at the next
    // invalidating call: a span read after that is a use after free.
    auto copy = std::make_unique_for_overwrite<std::byte[]>(bytes.size());
    std::copy(bytes.begin(), bytes.end(), copy.get());
    handed = std::move(copy);
    bytes = std::span<const std::byte>{handed.get(), bytes.size()};
    stamp_of = &generation;
#endif
    return detail::view_access::make_decoded(bytes, static_cast<std::uint32_t>(bytes.size()), type, flags, stamp_of,
                                             stamp_of != nullptr ? generation : 0);
  }
};

}  // namespace blfx

#endif
