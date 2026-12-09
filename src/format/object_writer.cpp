// Writing objects into the container stream (docs/format-notes.md §7, §8).
#include "object_writer.hpp"

#include "inner_padding.hpp"
#include "../internal_error.hpp"
#include "../result_util.hpp"

#include <blfx/endian.hpp>

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <string>
#include <utility>

namespace blfx::detail {

namespace {

// An object's inner pad, written as zeros (never assumed zero: the payload
// past an object built in place may hold an earlier container's or a
// refused build's bytes).
constexpr std::array<std::byte, 3> pad_zeros{};

}  // namespace

std::uint32_t header_object_count(std::uint64_t count) noexcept {
  constexpr std::uint64_t most = std::numeric_limits<std::uint32_t>::max();
  return static_cast<std::uint32_t>(count < most ? count : most);
}

result<void> object_error(std::size_t object_size, object_verdict verdict) {
  const std::uint32_t size = verdict.size_field;
  switch (verdict.kind) {
    case object_class::ok:
      return {};
    case object_class::too_large:
      return fail(errc::invalid_argument, "an object of " + std::to_string(object_size) +
                                              " bytes is larger than the reader's default object cap of " +
                                              std::to_string(max_written_object) + " bytes");
    case object_class::too_small:
      return fail(errc::invalid_object, "an object needs at least 16 bytes, got " + std::to_string(object_size));
    case object_class::no_lobj:
      return fail(errc::invalid_object, "the object does not start with \"LOBJ\"");
    case object_class::size_below_16:
      return fail(errc::invalid_object, "object size " + std::to_string(size) + " is below 16");
    case object_class::size_mismatch:
      return fail(errc::invalid_object, "object size " + std::to_string(size) + " differs from the " +
                                            std::to_string(object_size) + " bytes given");
    case object_class::container:
      return fail(errc::invalid_object,
                  "a type-10 object (a log container) would end the reference reader's read; "
                  "writer_options::allow_container_objects writes it");
  }
  internal_error("an object class without an error");
}

result<void> check_object(std::span<const std::byte> object, bool allow_container_objects) {
  return object_error(object.size(), classify_object(object, allow_container_objects));
}

object_writer::object_writer(container_writer containers, index_builder index)
    : containers_(std::move(containers)), index_(std::move(index)) {}

result<object_writer> object_writer::make(std::uint64_t first_offset) {
  auto containers = container_writer::make(first_offset);
  if (!containers) {
    return fail(std::move(containers).error());
  }
  // The index's entries are allocated here, once: writing allocates nothing
  // for them (seek_index_writer.hpp).
  return object_writer(std::move(containers).value(), index_builder::make());
}

object_tally object_writer::placed() const noexcept {
  if (pending_.count == 0) {
    return committed_;
  }
  return object_tally{committed_.count + pending_.count, pending_.last};  // counts below 2^64: one per call
}

void object_writer::settle() noexcept {
  if (pending_.count != 0 && containers_.stream_written() >= pending_end_) {
    committed_.count += pending_.count;
    committed_.last = pending_.last;
    pending_ = object_tally{};
  }
}

result<void> object_writer::put_settled(byte_sink& sink, std::span<const std::byte> bytes, int level) {
  try {
    auto r = containers_.put(sink, bytes, level);
    settle();
    return r;
  } catch (...) {
    settle();
    throw;
  }
}

// Inlined into both writes that copy an object (GCC and Clang may
// otherwise keep it out of line, a call on every write(object_view)).
#if defined(__GNUC__) || defined(__clang__)
#define BLFX_PLACE_REST_INLINE [[gnu::always_inline]] inline
#elif defined(_MSC_VER)
#define BLFX_PLACE_REST_INLINE __forceinline
#else
#define BLFX_PLACE_REST_INLINE inline
#endif

BLFX_PLACE_REST_INLINE result<void> object_writer::place_rest(byte_sink& sink, std::uint32_t size, std::uint32_t type,
                                                              const last_object& last, int level,
                                                              const object_place& place) {
  pending_.count += 1;
  pending_.last = last;
  pending_end_ = containers_.stream_placed();
  index_.record(last, place);

  const std::uint32_t pad = inner_pad(type, size);  // 0 to 3
  auto r = put_settled(sink, std::span<const std::byte>{pad_zeros}.first(pad), level);
  if (!r) {
    return r;
  }
  if (containers_.full()) {
    r = end_full(sink, level);
  }
  return r;
}

#undef BLFX_PLACE_REST_INLINE

result<void> object_writer::write_owned(byte_sink& sink, std::span<const std::byte> object, int level) {
  // The object's bytes. A container they fill exactly is not written yet:
  // the object must be counted first, so that the container write that
  // holds its last byte commits it. Only this put can write two containers
  // (an object reaches past a full one); the pad's put and end_container
  // write at most one, so a throw there leaves nothing to settle, but they
  // settle the same way. The object's place is taken before any of its
  // bytes is placed.
  const object_place place = take_place();
  auto r = put_settled(sink, object, level);
  if (!r) {
    return r;
  }
  // check_object() has made sure the size field is the span's size. The
  // header is read after the put, before any later sink call (see the
  // declaration for why the bytes are still as they were).
  const auto size = static_cast<std::uint32_t>(object.size());
  const std::uint32_t type = load_le<std::uint32_t>(object, 12).value_or(0);
  return place_rest(sink, size, type, last_object_from_bytes(object), level, place);
}

result<void> object_writer::write_copied(byte_sink& sink, std::span<const std::byte> object, int level) {
  // The put would end the current container (once or more) while it still
  // has bytes of the object to copy, and the sink write that ends it may
  // change or free the memory the object lies in. So everything this write
  // reads from the object is read now: the part past the room left is
  // copied into tail_, the header fields read, then the part that fits is
  // placed (no sink call: it fits) and the rest placed from tail_.
  const std::size_t room = containers_.room();
  if (object.size() <= room || tail_.size() < object.size() - room) {
    internal_error("an object was copied that fits the container, or without its copy reserved");
  }
  const std::size_t tail = object.size() - room;
  std::memcpy(tail_.data(), object.data() + room, tail);
  const auto size = static_cast<std::uint32_t>(object.size());  // check_object(): the size field
  const std::uint32_t type = load_le<std::uint32_t>(object, 12).value_or(0);
  const last_object last = last_object_from_bytes(object);

  const object_place place = take_place();
  auto r = put_settled(sink, object.first(room), level);
  if (!r) {
    return r;
  }
  r = put_settled(sink, std::span<const std::byte>{tail_.data(), tail}, level);
  if (!r) {
    return r;
  }
  return place_rest(sink, size, type, last, level, place);
}

std::span<const std::byte> object_writer::keep_copy(std::span<const std::byte> bytes) {
  if (tail_.size() < bytes.size()) {
    internal_error("a metadata document was copied without its copy reserved");
  }
  if (!bytes.empty()) {
    std::memcpy(tail_.data(), bytes.data(), bytes.size());
  }
  return std::span<const std::byte>{tail_.data(), bytes.size()};
}

result<void> object_writer::write_metadata_chunk(byte_sink& sink, std::span<const std::byte> chunk, int level,
                                                 object_place& place) {
  // The place of the chunk's first byte, whether or not it is the
  // document's first (the caller keeps the first's), sampled as
  // take_place() samples a due object's, then the mark cleared: the chunk
  // is the next byte placed.
  place = full_ended_ ? object_place{full_ended_at_, static_cast<std::uint32_t>(container_payload_size)}
                      : object_place{containers_.good_end(), static_cast<std::uint32_t>(containers_.held())};
  full_ended_ = false;
  auto r = put_settled(sink, chunk, level);
  if (!r) {
    return r;
  }
  // The rest as place_rest(), except that the seek index records the chunk
  // only as a last object (index_builder::record_chunk).
  const auto size = static_cast<std::uint32_t>(chunk.size());
  const last_object last = last_object_from_bytes(chunk);
  pending_.count += 1;
  pending_.last = last;
  pending_end_ = containers_.stream_placed();
  index_.record_chunk(last);
  const std::uint32_t pad = inner_pad(attribute_object_type, size);  // type 65; 0 to 3
  r = put_settled(sink, std::span<const std::byte>{pad_zeros}.first(pad), level);
  if (!r) {
    return r;
  }
  if (containers_.full()) {
    r = end_full(sink, level);
  }
  return r;
}

void object_writer::reserve_document() {
  if (documents_.size() == documents_.capacity()) {
    // Geometric: one more entry at a time would copy the list on every
    // document.
    documents_.reserve(std::max<std::size_t>(16, 2 * documents_.capacity()));
  }
}

void object_writer::add_document(const object_place& place) noexcept {
  if (documents_.size() == documents_.capacity()) {
    internal_error("a metadata document was listed without its room reserved");
  }
  documents_.push_back(place);  // within the capacity: no allocation, no throw
}

void object_writer::append_documents_for_testing(std::size_t n) {
  if (documents_.empty()) {
    return;
  }
  const object_place last = documents_.back();
  documents_.insert(documents_.end(), n, last);
}

// Grown from empty: the old contents are never needed, so they are not
// copied over.
void object_writer::grow_tail(std::size_t n) {
  tail_.clear();
  tail_.resize(n);
}

result<void> object_writer::commit_slot(byte_sink& sink, const payload_slot& slot, int level) {
  // The object is already in the container's payload: taking it writes
  // nothing (and never a container: the slot lay inside the room left).
  // Then the rest is write_owned()'s after its put (kept apart from
  // write_owned(), on the hot path of both): the count, the pad, a
  // container it fills. The place is taken before the object is (held()
  // is still slot.held_at).
  const object_place place = take_place();
  containers_.commit(slot);
  const std::span<const std::byte> object = slot.bytes();
  const auto size = static_cast<std::uint32_t>(object.size());  // check_object(): the size field
  const std::uint32_t type = load_le<std::uint32_t>(object, 12).value_or(0);
  pending_.count += 1;
  const last_object last = last_object_from_bytes(object);
  pending_.last = last;
  pending_end_ = containers_.stream_placed();
  index_.record(last, place);

  // A pad of 0 puts nothing (and writes no container: the slot lay inside
  // the room left), so it is skipped.
  const std::uint32_t pad = inner_pad(type, size);  // 0 to 3
  if (pad != 0) {
    auto r = put_settled(sink, std::span<const std::byte>{pad_zeros}.first(pad), level);
    if (!r) {
      return r;
    }
  }
  if (containers_.full()) {
    return end_full(sink, level);
  }
  return {};
}

result<void> object_writer::end_settled(byte_sink& sink, int level) {
  try {
    auto r = containers_.end_container(sink, level);
    settle();
    return r;
  } catch (...) {
    settle();
    throw;
  }
}

result<void> object_writer::end_full(byte_sink& sink, int level) {
  const std::uint64_t at = containers_.good_end();
  auto r = end_settled(sink, level);
  if (r) {
    full_ended_ = true;
    full_ended_at_ = at;
  }
  return r;
}

result<void> object_writer::end_container(byte_sink& sink, int level, bool even_if_empty) {
  if (even_if_empty) {
    const bool full_ended = full_ended_;
    full_ended_ = false;
    if (containers_.held() == 0) {
      if (full_ended) {
        return {};  // the full container, written already, stands for the open one
      }
      return containers_.end_container(sink, level, true);  // nothing to settle: no object is held
    }
  }
  return end_settled(sink, level);
}

result<void> object_writer::write_tail_region(byte_sink& sink, int level) {
  if (containers_.held() != 0) {
    internal_error("the closing tail was started with bytes held");
  }
  full_ended_ = false;
  auto r = stream_tail_objects(index_, documents_, [&](std::span<const std::byte> piece) {
    return containers_.put(sink, piece, level);
  });
  if (!r) {
    return r;
  }
  return containers_.end_container(sink, level, false);
}

result<void> object_writer::write_final_region(byte_sink& sink, int level) {
  if (containers_.held() != 0) {
    internal_error("the final region was started with bytes held");
  }
  return containers_.end_container(sink, level, true);
}

}  // namespace blfx::detail
