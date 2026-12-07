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

#include <blfx/error.hpp>
#include <blfx/io.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace blfx::detail {

inline constexpr std::size_t container_payload_size = 131072;  // format-notes §4
inline constexpr std::uint32_t container_header_size = 32;
// A container's header, a full payload and up to 3 pad bytes.
inline constexpr std::size_t payload_buffer_size = container_header_size + container_payload_size + 3;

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
  // and bytes remain, it is written first (see end_container). A container
  // takes `level` when its first byte is placed and keeps it until it is
  // written, so a new level takes effect from the next container
  // (format-notes §8). On an error the bytes placed before it stay placed
  // and the container that failed stays held, whole; nothing past
  // good_end() counts.
  result<void> put(byte_sink& sink, std::span<const std::byte> bytes, int level);

  // Writes the current container, with its pad, when it holds any byte;
  // nothing when it is empty. It is written at its own level (see put):
  // level 0 stores the payload (method 0); levels 1 to 9 compress it
  // (method 2); a level above 9 acts as 9. An error changes nothing here
  // (the container stays held; the sink may hold torn bytes past
  // good_end()). A throw from the sink changes nothing here either.
  result<void> end_container(byte_sink& sink);

  [[nodiscard]] bool full() const noexcept { return held_ == container_payload_size; }
  [[nodiscard]] std::size_t held() const noexcept { return held_; }
  // The file offset just after the last container (and its pad) written
  // whole.
  [[nodiscard]] std::uint64_t good_end() const noexcept { return good_end_; }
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
  int level_ = 0;  // the held container's level, taken with its first byte
  std::uint64_t good_end_ = 0;
  std::uint64_t containers_size_ = 0;
  std::uint64_t stream_written_ = 0;
};

}  // namespace blfx::detail

#endif
