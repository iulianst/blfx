// The seek index a closing tail holds (docs/format-notes.md §15, §16).
#include "seek_index_writer.hpp"

#include <limits>

namespace blfx::detail {

namespace {

// a + b, or the largest value when that would pass it (never reached in
// practice: the interval doubles only once per 500 entries).
constexpr std::uint64_t saturated_add(std::uint64_t a, std::uint64_t b) noexcept {
  constexpr std::uint64_t most = std::numeric_limits<std::uint64_t>::max();
  return b > most - a ? most : a + b;
}

}  // namespace

index_builder index_builder::make() {
  return index_builder(std::make_unique<written_index_entry[]>(written_index_capacity));
}

void index_builder::add_due(const object_place& place) noexcept {
  if (size_ == written_index_capacity) {
    // Thinned in place: entry i takes entry 2i + 1 (the 2nd, 4th, ...,
    // 1000th), the due object is not added, and the interval doubles.
    for (std::size_t i = 0; i < written_index_capacity / 2; ++i) {
      entries_[i] = entries_[2 * i + 1];
    }
    size_ = written_index_capacity / 2;
    interval_ = saturated_add(interval_, interval_);
  } else {
    entries_[size_] = written_index_entry{max_key_, place.container_offset, place.payload_offset};
    ++size_;
  }
  next_due_ = saturated_add(saturated_add(ordinal_, interval_), 1);
}

std::array<std::byte, written_object_header_size> tail_object_header(std::uint32_t size,
                                                                     std::uint16_t object_version,
                                                                     std::uint32_t flags,
                                                                     std::uint64_t timestamp) noexcept {
  std::array<std::byte, written_object_header_size> h{};
  // Every offset lies inside the 32-byte array: the stores cannot fail.
  (void)store_le<std::uint32_t>(h, 0, 0x4A424F4Cu);  // "LOBJ"
  (void)store_le<std::uint16_t>(h, 4, 32);           // header size
  (void)store_le<std::uint16_t>(h, 6, 1);            // header version
  (void)store_le<std::uint32_t>(h, 8, size);
  (void)store_le<std::uint32_t>(h, 12, written_tail_type);
  (void)store_le<std::uint32_t>(h, 16, flags);
  (void)store_le<std::uint16_t>(h, 20, 0);  // client index
  (void)store_le<std::uint16_t>(h, 22, object_version);
  (void)store_le<std::uint64_t>(h, 24, timestamp);
  return h;
}

}  // namespace blfx::detail
