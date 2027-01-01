// Writing the object stream into log containers (internal).
//
// The writer's object stream is cut into containers of exactly 131072
// uncompressed bytes, except the last one before a flush or the close
// (docs/format-notes.md §4). Each container is written as one piece: its
// 32-byte header, its payload (stored at level 0, else one zlib stream) and
// its osz mod 4 pad bytes, in a single write to the sink, so a file is
// always made of whole containers with their pads (format-notes §8).
//
// Both buffers (the payload buffer and the container image) and the zlib
// stream are allocated once, when the container writer is made; writing
// allocates nothing. The payload buffer keeps 32 bytes before the payload and
// 3 after it, so a stored container is written from it without a copy; a
// compressed container is built in the image.
#ifndef BLFX_SRC_FORMAT_CONTAINER_WRITER_HPP
#define BLFX_SRC_FORMAT_CONTAINER_WRITER_HPP

#include "zlib_codec.hpp"
#include "../internal_error.hpp"

#include <blfx/error.hpp>
#include <blfx/io.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <span>

namespace blfx::detail {

inline constexpr std::size_t container_payload_size = 131072;  // format-notes §4
inline constexpr std::uint32_t container_header_size = 32;
// A container's header, a full payload and up to 3 pad bytes.
inline constexpr std::size_t payload_buffer_size = container_header_size + container_payload_size + 3;

// Room in the current container's payload for an object built in place:
// bytes() is the payload buffer's span [32 + held, 32 + held + n), payload
// offsets [held, held + n); `held_at` is the payload length it was taken at.
// Empty bytes() when there is no such room. Both lengths are at most a
// container's payload, so the slot is 16 bytes and a call returns it in
// registers.
struct payload_slot {
  std::byte* data = nullptr;
  std::uint32_t size = 0;
  std::uint32_t held_at = 0;

  [[nodiscard]] std::span<std::byte> bytes() const noexcept { return {data, size}; }
  [[nodiscard]] bool empty() const noexcept { return size == 0; }
};
static_assert(container_payload_size <= UINT32_MAX, "a slot's size and held_at are at most a container's payload");
static_assert(sizeof(void*) != 8 || sizeof(payload_slot) == 16, "a slot is returned in two registers");

class container_writer {
public:
  // The first container goes at file offset `first_offset` (the end of the
  // file header). std::bad_alloc when a buffer or zlib's state cannot be
  // allocated; errc::not_supported when zlib cannot make a stream.
  static result<container_writer> make(std::uint64_t first_offset);

  container_writer(container_writer&&) noexcept = default;
  container_writer& operator=(container_writer&&) noexcept = default;
  container_writer(const container_writer&) = delete;
  container_writer& operator=(const container_writer&) = delete;
  ~container_writer() = default;

  // Copies `bytes` into the current container. When the container is full
  // and bytes remain, it is written first, at `level` (see end_container):
  // a container is compressed at the level in force when it is written, not
  // when its first byte was placed (format-notes §8). On an error the bytes
  // placed before it stay placed and the container that failed stays held,
  // whole; nothing past good_end() counts.
  result<void> put(byte_sink& sink, std::span<const std::byte> bytes, int level);

  // The room for an object of `n` bytes built in place, right after the
  // bytes already held: the payload buffer's span
  // [32 + held(), 32 + held() + n) when the container is not full and n is
  // at most its remaining room (and not 0), else an empty span. It changes
  // nothing and allocates nothing. The slot stays valid until commit() or
  // until any other call that places or writes bytes; leaving it unused
  // needs nothing (held() has not moved). The payload buffer is never
  // reallocated, but bytes past held() may be an earlier container's or a
  // refused build's, so whoever builds into the slot writes every byte of
  // it.
  [[nodiscard]] payload_slot slot(std::size_t n) const noexcept {
    const std::size_t left = room();
    // held_ and n are at most container_payload_size here (payload_slot).
    const auto held = static_cast<std::uint32_t>(held_);
    if (n == 0 || n > left) {
      return payload_slot{nullptr, 0, held};
    }
    return payload_slot{room_at(), static_cast<std::uint32_t>(n), held};
  }
  // Takes the object built in `slot` (from slot(), nothing placed since) as
  // placed: held() moves past it. A slot that is not this container's
  // current one (held() moved, or past the room) is a bug in blfx: the
  // process aborts, nothing taken.
  void commit(const payload_slot& slot) noexcept {
    const std::size_t n = slot.size;
    // Checked first: a slot taken before held_ moved could otherwise take
    // held_ past the payload buffer.
    if (slot.held_at != held_ || n == 0 || n > room() || slot.data != room_at()) {
      internal_error("an object built in place was committed to a slot the container no longer has");
    }
    held_ += n;
  }
  // Places `n` zero bytes, at most room() (a blfx bug otherwise: the process
  // aborts). Writes no container.
  void put_zeros(std::size_t n) noexcept {
    if (n > room()) {
      internal_error("zeros were placed past the container's room");
    }
    std::memset(room_at(), 0, n);
    held_ += n;
  }

  // Writes the current container, with its pad, at `level` when it holds
  // any byte; when it is empty, nothing, or with `even_if_empty` an empty
  // container at `level` (a container of payload length 0: at level 0 the
  // 32-byte header alone, at levels 1 to 9 the zlib stream of no bytes;
  // format-notes §8). Level 0 stores the payload (method 0); levels 1 to 9
  // compress it (method 2); a level above 9 acts as 9. The level has no
  // default: every caller passes the level in force when it writes. An
  // error changes nothing here (the container stays held; the sink may hold
  // torn bytes past good_end()). A throw from the sink changes nothing here
  // either.
  result<void> end_container(byte_sink& sink, int level, bool even_if_empty = false);

  [[nodiscard]] bool full() const noexcept { return held_ == container_payload_size; }
  [[nodiscard]] std::size_t held() const noexcept { return held_; }
  // The payload bytes the current container can still take: put() copies
  // that many bytes before it writes the container.
  [[nodiscard]] std::size_t room() const noexcept { return container_payload_size - held_; }
  // The first of those bytes (slot()'s data), also when room() is 0.
  [[nodiscard]] std::byte* room_at() const noexcept { return payload_.get() + container_header_size + held_; }
  // The file offset just after the last container (and its pad) written
  // whole.
  [[nodiscard]] std::uint64_t good_end() const noexcept { return good_end_; }
  // The furthest file offset a container write reached for, its pad
  // included, whether the write succeeded or not (at least good_end()).
  [[nodiscard]] std::uint64_t attempted_end() const noexcept { return std::max(attempted_end_, good_end_); }
  // The sum of 32 plus the uncompressed payload length over the containers
  // written whole (their pads not counted; format-notes §2).
  [[nodiscard]] std::uint64_t containers_size() const noexcept { return containers_size_; }
  // Stream bytes in the containers written whole, and placed so far.
  [[nodiscard]] std::uint64_t stream_written() const noexcept { return stream_written_; }
  [[nodiscard]] std::uint64_t stream_placed() const noexcept { return stream_written_ + held_; }

private:
  container_writer(std::uint64_t first_offset, std::unique_ptr<std::byte[]> payload, std::unique_ptr<std::byte[]> image,
                   std::size_t image_size, deflater zlib) noexcept;
  // good_end_ + object_size + pad, or empty past 2^64 - 1.
  [[nodiscard]] std::optional<std::uint64_t> good_end_after(std::uint32_t object_size, std::size_t pad) const noexcept;

  std::unique_ptr<std::byte[]> payload_;  // payload_buffer_size bytes, the payload at offset 32
  std::unique_ptr<std::byte[]> image_;    // header + largest compressed stream + 3 pad bytes (stored containers are written from payload_)
  std::size_t image_size_ = 0;
  deflater zlib_;
  std::size_t held_ = 0;
  std::uint64_t good_end_ = 0;
  std::uint64_t attempted_end_ = 0;
  std::uint64_t containers_size_ = 0;
  std::uint64_t stream_written_ = 0;
};

}  // namespace blfx::detail

#endif
