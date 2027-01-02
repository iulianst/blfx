// The writer's own output_provider as blfx's codecs see it (internal).
//
// writer::write(const T&) hands a type's encode_with() a provider whose
// request goes through a function pointer and zeroes the span it grants: a
// caller's own type may leave bytes unwritten, and they are then zeros. A
// blfx struct's codec writes every byte of the object it asks for, its gaps
// included, so for it both the call and that first zeroing are work done
// twice. This header lets the codec recognise the writer's provider and take
// the room in the current container itself, not zeroed: encode_into_output()
// (codec_common.hpp) for an object of any size, writer_room_for() with
// take_writer_room() for one of a size known when compiling. Any other
// provider, and any request the room offered here does not hold, goes through
// the provider's function as before.
#ifndef BLFX_SRC_API_WRITER_OUTPUT_HPP
#define BLFX_SRC_API_WRITER_OUTPUT_HPP

#include <blfx/error.hpp>
#include <blfx/options.hpp>

#include <cstddef>
#include <cstdint>
#include <span>

namespace blfx::detail {

// The smallest object there is: its base header.
inline constexpr std::size_t min_object_size = 16;

// The room the writer offers a codec: `room` bytes at `at`, right after the
// bytes the current container holds (0 when nothing is offered: every
// request then goes to the provider's function). The bytes there may be an
// earlier container's or a refused build's: whoever takes them writes each
// one, or zeroes them all before it fails.
struct writer_output {
  std::byte* at = nullptr;
  std::size_t room = 0;
  std::size_t taken = 0;  // the size of the object a codec built at `at`; 0 when none did
  bool asked = false;     // a request was made, in either way
  // What the provider's function does for a request that is not taken here.
  result<std::span<std::byte>> (*request)(writer_output& self, std::uint64_t size) = nullptr;
};

// The function of every provider the writer makes; its context is the
// writer_output. Its address is the provider's identity: writer.cpp keeps the
// linker from giving any other function the same one.
result<std::span<std::byte>> request_writer_output(void* context, std::uint64_t size);

struct output_provider_access {
  // The writer's output behind `output`, or null for any other provider.
  [[nodiscard]] static writer_output* writer_output_of(const output_provider& output) noexcept {
    return output.function_ == &request_writer_output ? static_cast<writer_output*>(output.context_) : nullptr;
  }
};

// The writer's output when it offers `size` bytes of room and no request was
// made yet; null for anything else. Changes nothing: a codec that finds it can
// build its object here calls take_writer_room(), and one that cannot leaves
// the request to be made as if this had not been called. ask_writer_room()
// makes the same test on its own: with the two sharing it, GCC needed a dozen
// instructions more for every Ethernet frame.
[[nodiscard]] inline writer_output* writer_room_for(const output_provider& output, std::uint64_t size) noexcept {
  writer_output* const w = output_provider_access::writer_output_of(output);
  return w == nullptr || w->asked || size < min_object_size || size > w->room ? nullptr : w;
}

// The writer's output when it offers `size` bytes of room, now asked for:
// the codec builds the object in its first `size` bytes and then sets
// `taken`, which an exception on the way leaves 0, so that the old bytes
// there are never taken for an object. Null, changing nothing, when `output`
// is not the writer's, offers less, or was asked before.
[[nodiscard]] inline writer_output* ask_writer_room(const output_provider& output, std::uint64_t size) noexcept {
  writer_output* const w = output_provider_access::writer_output_of(output);
  if (w == nullptr || w->asked || size < min_object_size || size > w->room) {
    return nullptr;
  }
  w->asked = true;
  return w;
}

}  // namespace blfx::detail

#endif
