// Writing objects into the container stream (docs/format-notes.md §7, §8).
#include "object_writer.hpp"

#include "inner_padding.hpp"
#include "../internal_error.hpp"
#include "../result_util.hpp"

#include <blfx/endian.hpp>

#include <array>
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

object_writer::object_writer(container_writer containers) noexcept : containers_(std::move(containers)) {}

result<object_writer> object_writer::make(std::uint64_t first_offset) {
  auto containers = container_writer::make(first_offset);
  if (!containers) {
    return fail(std::move(containers).error());
  }
  return object_writer(std::move(containers).value());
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

result<void> object_writer::write(byte_sink& sink, std::span<const std::byte> object, int level) {
  // The object's bytes. A container they fill exactly is not written yet:
  // the object must be counted first, so that the container write that
  // holds its last byte commits it. Only this put can write two containers
  // (an object reaches past a full one); the pad's put and end_container
  // write at most one, so a throw there leaves nothing to settle, but they
  // settle the same way.
  auto r = put_settled(sink, object, level);
  if (!r) {
    return r;
  }
  // check_object() has made sure the size field is the span's size.
  const auto size = static_cast<std::uint32_t>(object.size());
  const std::uint32_t type = load_le<std::uint32_t>(object, 12).value_or(0);
  pending_.count += 1;
  pending_.last = last_object_from_bytes(object);
  pending_end_ = containers_.stream_placed();

  const std::uint32_t pad = inner_pad(type, size);  // 0 to 3
  r = put_settled(sink, std::span<const std::byte>{pad_zeros}.first(pad), level);
  if (!r) {
    return r;
  }
  if (containers_.full()) {
    r = end_container(sink);
  }
  return r;
}

result<void> object_writer::commit_slot(byte_sink& sink, const payload_slot& slot, int level) {
  // The object is already in the container's payload: taking it writes
  // nothing (and never a container: the slot lay inside the room left).
  // Then the rest is write()'s after its put (kept apart from write(), on
  // the hot path of both): the count, the pad, a container it fills.
  containers_.commit(slot, level);
  const std::span<const std::byte> object = slot.bytes();
  const auto size = static_cast<std::uint32_t>(object.size());  // check_object(): the size field
  const std::uint32_t type = load_le<std::uint32_t>(object, 12).value_or(0);
  pending_.count += 1;
  pending_.last = last_object_from_bytes(object);
  pending_end_ = containers_.stream_placed();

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
    return end_container(sink);
  }
  return {};
}

result<void> object_writer::end_container(byte_sink& sink) {
  try {
    auto r = containers_.end_container(sink);
    settle();
    return r;
  } catch (...) {
    settle();
    throw;
  }
}

}  // namespace blfx::detail
