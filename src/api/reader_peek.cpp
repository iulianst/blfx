// The C interface's peek, and the read and skip after it (reader_access.hpp;
// docs/format-notes.md §18): the steps of reader::peek(), reader::next() and
// reader::skip() (src/api/reader.cpp), kept in step with them, except that
// the peek's header is decoded where the C interface keeps it, that the
// read's view holds the object's bytes only (no header decode), that the
// read and the skip take or pass over the object the peek framed without
// calling frame() again (which, for a framed object, returns true and
// changes nothing), and that all three make settle()'s first test (is a
// seek index crossing pending) themselves and call settle() only then,
// where reader::peek() and reader::next() make that call on every object
// they frame (finish_skip() tests first too). As there, an object that lies
// whole in the current payload (object_stream::whole_ahead()) is given first,
// without those steps. In a file of its own, so that reader.cpp
// compiles as before.
#include "reader_impl.hpp"

namespace blfx {

namespace detail {

namespace {

error moved_from() { return error{errc::invalid_state, 0, 0, 0, false, "the reader was moved from"}; }

}  // namespace

result<bool> reader_access::peek_for_read(reader& r, std::optional<object_header>& header) {
  if (!r.impl_) {
    return fail(moved_from());
  }
  BLFX_CALL_SCOPE(r.impl_->calls, "reader");
  reader::impl& state = *r.impl_;
  state.invalidate();
  if (whole_object o; state.whole_ahead(o)) {
    (void)decode_common_header_into(header.emplace(), o.bytes, static_cast<std::uint32_t>(o.bytes.size()));
    return true;
  }
  const reader::impl::claim_sync sync{state};
  object_stream& s = state.stream;
  if (state.skip_pending) {
    // A skip() that threw part-way: its object is passed over first.
    auto skipped = state.finish_skip();
    if (!skipped) {
      return fail(std::move(skipped).error());
    }
  }
  auto framed = s.frame();
  if (!framed) {
    return fail(state.ended_with(std::move(framed).error()));
  }
  if (s.crossing_pending()) {  // settle()'s own first test, made here: its call is rare
    if (auto settled = state.settle(); !settled) {
      return fail(std::move(settled).error());
    }
  }
  if (!framed.value()) {
    if (auto ended = state.at_end(); !ended) {
      return fail(std::move(ended).error());
    }
    if (const object* o = state.to_serve()) {
      header = o->view().header();
      return true;
    }
    return false;
  }
  auto first = s.header_bytes();
  if (!first) {
    return fail(state.ended_with(std::move(first).error()));
  }
  if (s.crossing_pending()) {  // settle()'s own first test, made here: its call is rare
    if (auto settled = state.settle(); !settled) {
      return fail(std::move(settled).error());
    }
  }
  // Decoded where the C interface keeps it.
  (void)decode_common_header_into(header.emplace(), first.value(), s.framed().object_size);
  return true;
}

// The view the C interface's read takes: the object's bytes only, no header
// decode. Inline in both ways next_for_read() returns an object.
inline result<std::optional<object_view>> reader_access::bytes_only(reader::impl& state,
                                                                    std::span<const std::byte> bytes) {
  const std::uint64_t* stamp_of = nullptr;
#if BLFX_DEBUG_VIEWS
  // As reader::impl::viewed(): its own allocation, freed at the next
  // invalidating call.
  auto copy = std::make_unique_for_overwrite<std::byte[]>(bytes.size());
  std::copy(bytes.begin(), bytes.end(), copy.get());
  state.handed = std::move(copy);
  bytes = std::span<const std::byte>{state.handed.get(), bytes.size()};
  stamp_of = &state.generation;
#endif
  return result<std::optional<object_view>>{std::optional<object_view>{
      view_access::make_bytes_only(bytes, stamp_of, stamp_of != nullptr ? state.generation : 0)}};
}

result<std::optional<object_view>> reader_access::next_for_read(reader& r) {
  if (!r.impl_) {
    return fail(moved_from());
  }
  BLFX_CALL_SCOPE(r.impl_->calls, "reader");
  reader::impl& state = *r.impl_;
  state.invalidate();
  if (whole_object o; state.whole_ahead(o)) {
    result<std::optional<object_view>> out = bytes_only(state, o.bytes);
    state.pass_whole(o);
    return out;
  }
  const reader::impl::claim_sync sync{state};
  object_stream& s = state.stream;
  if (state.skip_pending) {
    auto skipped = state.finish_skip();
    if (!skipped) {
      return fail(std::move(skipped).error());
    }
  }
  // The object the peek framed is taken as it is: frame() is called only
  // when none is framed.
  bool framed = true;
  if (!s.holds_framed()) {
    auto framing = s.frame();
    if (!framing) {
      return fail(state.ended_with(std::move(framing).error()));
    }
    framed = framing.value();
  }
  if (s.crossing_pending()) {  // settle()'s own first test, made here: its call is rare
    if (auto settled = state.settle(); !settled) {
      return fail(std::move(settled).error());
    }
  }
  if (!framed) {
    if (auto ended = state.at_end(); !ended) {
      return fail(std::move(ended).error());
    }
    const object* o = state.to_serve();
    if (o == nullptr) {
      return std::optional<object_view>{};
    }
    // A tail object, as tail() holds it; not counted in objects_read.
    object_view served = o->view();
#if BLFX_DEBUG_VIEWS
    // Its own allocation, freed at the next invalidating call, as for any
    // object handed out (made before the count moves on).
    const std::span<const std::byte> held = served.bytes();
    auto copy = std::make_unique_for_overwrite<std::byte[]>(held.size());
    std::copy(held.begin(), held.end(), copy.get());
    state.handed = std::move(copy);
    served = view_access::make(served.header(), std::span<const std::byte>{state.handed.get(), held.size()},
                               static_cast<std::size_t>(served.body().data() - held.data()), served.anomalies(),
                               &state.generation, state.generation);
#endif
    ++state.served;
    return std::optional<object_view>{served};
  }
  auto taken = s.take();
  if (!taken) {
    return fail(state.ended_with(std::move(taken).error()));
  }
  if (s.crossing_pending()) {  // settle()'s own first test, made here: its call is rare
    if (auto settled = state.settle(); !settled) {
      return fail(std::move(settled).error());
    }
  }
  // As reader::impl::hand_out(), but the view holds the bytes only.
  result<std::optional<object_view>> out = bytes_only(state, taken.value());
  state.sync();
  s.release();
  ++state.info.objects_read;
  return out;
}

result<bool> reader_access::skip_for_read(reader& r) {
  if (!r.impl_) {
    return fail(moved_from());
  }
  BLFX_CALL_SCOPE(r.impl_->calls, "reader");
  reader::impl& state = *r.impl_;
  state.invalidate();
  if (whole_object o; state.whole_ahead(o)) {
    state.pass_whole(o);
    return true;
  }
  const reader::impl::claim_sync sync{state};
  // As skip(): recorded before anything can throw, so that a skip that
  // throws part-way is finished by the reader's next call.
  state.skip_pending = true;
  object_stream& s = state.stream;
  if (!s.holds_framed()) {
    // Nothing framed (a skip with no peek before it, or at the data's end):
    // skip()'s own steps, a tail object's included.
    return state.finish_skip();
  }
  // finish_skip()'s steps for a framed object, whose frame() returns true
  // and changes nothing, so it is not called; settle()'s first test made
  // here.
  if (s.crossing_pending()) {
    if (auto settled = state.settle(); !settled) {
      state.skip_pending = false;
      return fail(std::move(settled).error());
    }
  }
  if (auto passed = s.discard(); !passed) {
    auto e = state.ended_with(std::move(passed).error());
    state.skip_pending = false;
    return fail(std::move(e));
  }
  if (s.crossing_pending()) {
    if (auto settled = state.settle(); !settled) {
      state.skip_pending = false;
      return fail(std::move(settled).error());
    }
  }
  s.release();
  ++state.info.objects_read;
  state.skip_pending = false;
  return true;
}

}  // namespace detail

}  // namespace blfx
