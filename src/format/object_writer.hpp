// Writing objects into the container stream, and counting them (internal).
//
// Each object is placed in the stream as its own bytes followed by the inner
// pad of its type (docs/format-notes.md §7). The object count (0x20) and the
// last-object time (0x38) of the file header are kept twice: over every
// object placed, and over the objects whose last byte lies in a container
// already written whole, which is what a file cut back to its last whole
// container holds (format-notes §8).
#ifndef BLFX_SRC_FORMAT_OBJECT_WRITER_HPP
#define BLFX_SRC_FORMAT_OBJECT_WRITER_HPP

#include "container_writer.hpp"
#include "last_object_time.hpp"

#include <blfx/error.hpp>
#include <blfx/io.hpp>
#include <blfx/options.hpp>

#include <cstddef>
#include <cstdint>
#include <span>

namespace blfx::detail {

// Objects counted for the header: how many, and the last one's 0x38 input.
struct object_tally {
  std::uint64_t count = 0;
  last_object_input last;
};

// The object count as the header's 32-bit field holds it: saturated at
// 2^32 - 1, never wrapped.
[[nodiscard]] std::uint32_t header_object_count(std::uint64_t count) noexcept;

// The largest object blfx writes: the reader's default object cap, so that
// blfx's own reader, with its default options, reads every file blfx
// writes (format-notes §8).
inline constexpr std::size_t max_written_object = reader_options{}.max_object_size;

// Whether blfx writes `object`: refused, with nothing written, as
// errc::invalid_argument when it is larger than max_written_object, and as
// errc::invalid_object when it is shorter than 16 bytes, its signature is
// not "LOBJ", its size field is below 16 or differs from the bytes given,
// or its type is 10 (a log container) and container objects are not
// allowed. Every other object is written as it is, header size and version
// included (format-notes §8).
[[nodiscard]] result<void> check_object(std::span<const std::byte> object, bool allow_container_objects);

class object_writer {
public:
  // See container_writer::make.
  static result<object_writer> make(std::uint64_t first_offset);

  // Places a checked object and its inner pad. Full containers are written
  // on the way, and a container the object (or its pad) fills is written
  // before the call returns; a container started here takes `level`. On an
  // error, or a throw from the sink, the containers written before it stay
  // written and the objects that end in them counted; nothing after
  // good_end() counts.
  result<void> write(byte_sink& sink, std::span<const std::byte> object, int level);
  // Writes the current container (at its own level) when it holds any byte.
  result<void> end_container(byte_sink& sink);

  // The objects whose last byte lies before good_end().
  [[nodiscard]] const object_tally& committed() const noexcept { return committed_; }
  // Every object placed.
  [[nodiscard]] object_tally placed() const noexcept;

  [[nodiscard]] std::uint64_t good_end() const noexcept { return containers_.good_end(); }
  [[nodiscard]] std::size_t held() const noexcept { return containers_.held(); }
  // 32 plus the uncompressed payload length, summed over the containers
  // written whole (format-notes §2).
  [[nodiscard]] std::uint64_t containers_size() const noexcept { return containers_.containers_size(); }

  // Test hook: counts `n` more objects as written whole (committed), as if
  // they lay before good_end(); the header's object count is checked with it
  // past 2^32 without writing that many objects.
  void count_more_for_testing(std::uint64_t n) noexcept { committed_.count += n; }

private:
  explicit object_writer(container_writer containers) noexcept;
  // container_writer::put or end_container, settling on every way out: a
  // container written before a later one in the same call failed or threw
  // commits the objects that end in it.
  result<void> put_settled(byte_sink& sink, std::span<const std::byte> bytes, int level);
  // Moves the pending objects to the committed ones once a container
  // holding the last byte of the last of them has been written.
  void settle() noexcept;

  container_writer containers_;
  object_tally committed_;
  object_tally pending_;  // placed, last byte not yet in a container written whole
  std::uint64_t pending_end_ = 0;  // stream offset just past the last pending object's last byte
};

}  // namespace blfx::detail

#endif
