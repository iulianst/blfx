// Writing log containers (docs/format-notes.md §4, §8).
#include "container_writer.hpp"

#include "../bytes/checked.hpp"
#include "../internal_error.hpp"
#include "../result_util.hpp"

#include <blfx/endian.hpp>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <type_traits>
#include <utility>

namespace blfx::detail {

namespace {

constexpr std::uint16_t method_stored = 0;
constexpr std::uint16_t method_zlib = 2;
constexpr std::uint32_t container_type = 10;
constexpr int max_level = 9;  // a higher level acts as 9 (format-notes §4)

// Every offset used with this lies inside the 32-byte header at the start of
// the payload buffer or the image, which always hold it, so a failed store is
// a bug in this file.
template <class T>
void store_field(std::span<std::byte> out, std::uint64_t offset, std::type_identity_t<T> value) noexcept {
  if (!store_le<T>(out, offset, value)) {
    std::abort();
  }
}

}  // namespace

container_writer::container_writer(std::uint64_t first_offset, std::unique_ptr<std::byte[]> payload,
                                   std::unique_ptr<std::byte[]> image, std::size_t image_size, deflater zlib) noexcept
    : payload_(std::move(payload)),
      image_(std::move(image)),
      image_size_(image_size),
      zlib_(std::move(zlib)),
      good_end_(first_offset) {}

result<container_writer> container_writer::make(std::uint64_t first_offset) {
  // The image holds the header, the larger of a stored payload and the
  // largest zlib stream of a full payload, and up to 3 pad bytes. It stays
  // below 2^18 bytes (so a container's object size fits in 32 bits, and the
  // reader's compressed-size cap is far above it): a compression library
  // whose bound for a full payload would break that is refused. zlib's bound
  // for 131072 bytes is about 128.1 KiB, zlib-ng's about 144 KiB.
  constexpr std::uint64_t image_limit = std::uint64_t{1} << 18;
  const std::optional<std::uint64_t> compressed = deflater::bound(container_payload_size);
  // header + stream + 3 < 2^18, i.e. stream < 2^18 - 35.
  if (!compressed || *compressed >= image_limit - container_header_size - 3) {
    return fail(errc::not_supported, "the compression library's bound for one container is too large");
  }
  const std::uint64_t payload_room = std::max<std::uint64_t>(container_payload_size, *compressed);
  const std::size_t image_size = static_cast<std::size_t>(container_header_size + payload_room + 3);  // < 2^18
  // Value-initialised once here, so no byte this writer ever emits from the
  // payload buffer is uninitialised memory.
  auto payload = std::make_unique<std::byte[]>(payload_buffer_size);
  auto image = std::make_unique<std::byte[]>(image_size);
  deflater zlib;
  if (!zlib.ready()) {
    return fail(errc::not_supported, "zlib could not make a compression stream");
  }
  return container_writer(first_offset, std::move(payload), std::move(image), image_size, std::move(zlib));
}

result<void> container_writer::put(byte_sink& sink, std::span<const std::byte> bytes, int level) {
  while (!bytes.empty()) {
    if (full()) {
      auto w = end_container(sink);
      if (!w) {
        return w;
      }
    }
    if (held_ == 0) {
      level_ = level;  // a new container: the level in force now is its level
    }
    const std::size_t room = container_payload_size - held_;  // held_ < the payload size here
    const std::size_t n = std::min(room, bytes.size());
    std::memcpy(payload_.get() + container_header_size + held_, bytes.data(), n);
    held_ += n;
    bytes = bytes.subspan(n);
  }
  return {};
}

payload_slot container_writer::slot(std::size_t n) const noexcept {
  const std::size_t room = container_payload_size - held_;  // held_ <= the payload size
  // held_ and n are at most container_payload_size here (payload_slot).
  const auto held = static_cast<std::uint32_t>(held_);
  if (n == 0 || n > room) {
    return payload_slot{nullptr, 0, held};
  }
  return payload_slot{payload_.get() + container_header_size + held_, static_cast<std::uint32_t>(n), held};
}

void container_writer::commit(const payload_slot& slot, int level) noexcept {
  const std::size_t n = slot.size;
  // Checked first: a slot taken before held_ moved could otherwise take
  // held_ past the payload buffer.
  if (slot.held_at != held_ || n == 0 || n > container_payload_size - held_ ||
      slot.data != payload_.get() + container_header_size + held_) {
    internal_error("an object built in place was committed to a slot the container no longer has");
  }
  if (held_ == 0) {
    level_ = level;  // a new container: the level in force now is its level
  }
  held_ += n;
}

result<void> container_writer::end_container(byte_sink& sink, int level, bool even_if_empty) {
  if (held_ == 0) {
    if (!even_if_empty) {
      return {};
    }
    level_ = level;  // an empty container has no first byte to take a level from
  }
  const std::span<std::byte> buffer{payload_.get(), payload_buffer_size};
  // A stored container is written from the payload buffer itself: its header
  // goes into the 32 bytes before the payload and its pad into the 3 after it
  // (held_ <= container_payload_size). A compressed one is built in the image.
  std::span<std::byte> image = buffer;
  std::size_t stored = held_;
  std::uint16_t method = method_stored;
  if (level_ > 0) {
    image = std::span<std::byte>{image_.get(), image_size_};
    const std::span<std::byte> room = image.subspan(container_header_size, image_size_ - container_header_size - 3);
    const auto made =
        zlib_.compress_into(buffer.subspan(container_header_size, held_), std::min(level_, max_level), room);
    if (!made) {
      return fail(errc::io_error, "zlib could not compress a container", good_end_);
    }
    stored = *made;
    method = method_zlib;
  }
  // stored is at most the payload or the image's room (< 2^18 - 35), so the
  // object size fits in 32 bits and object_size + 3 <= image.size().
  const auto object_size = static_cast<std::uint32_t>(container_header_size + stored);
  const std::size_t pad = object_size % 4;  // format-notes §4: osz mod 4, not "round up"
  const auto end = good_end_after(object_size, pad);
  if (!end) {
    return fail(errc::io_error, "the file would exceed 2^64 bytes", good_end_);
  }
  store_field<std::uint32_t>(image, 0, 0x4A424F4Cu);  // "LOBJ"
  store_field<std::uint16_t>(image, 4, 16);           // header size
  store_field<std::uint16_t>(image, 6, 1);            // header version
  store_field<std::uint32_t>(image, 8, object_size);
  store_field<std::uint32_t>(image, 12, container_type);
  store_field<std::uint16_t>(image, 16, method);
  store_field<std::uint16_t>(image, 18, 0);
  store_field<std::uint32_t>(image, 20, 0);
  store_field<std::uint32_t>(image, 24, static_cast<std::uint32_t>(held_));  // <= 131072
  store_field<std::uint32_t>(image, 28, 0);
  std::memset(image.data() + object_size, 0, pad);  // object_size + 3 <= image.size()
  // The pad goes with its container in one write, so a file whose writer
  // never closes it still ends with a whole, padded container
  // (format-notes §8).
  auto w = sink.write(image.first(object_size + pad));
  if (!w) {
    return w;
  }
  good_end_ = *end;
  // Not bounded by good_end_: a compressed container adds fewer bytes to the
  // file than to this sum. Each container adds at most 32 + 131072 here and
  // at least 32 to good_end_ (which the check above keeps below 2^64), so
  // this sum stays below 4097 x good_end_: it could wrap only after more than
  // 2^64 / 4097 bytes (about 4 PiB) of containers were written.
  // stream_written_ is never larger than this sum.
  containers_size_ += container_header_size + std::uint64_t{held_};
  stream_written_ += held_;
  held_ = 0;
  return {};
}

std::optional<std::uint64_t> container_writer::good_end_after(std::uint32_t object_size, std::size_t pad) const noexcept {
  const auto with_object = checked_add(good_end_, object_size);
  return with_object ? checked_add(*with_object, pad) : std::nullopt;
}

}  // namespace blfx::detail
