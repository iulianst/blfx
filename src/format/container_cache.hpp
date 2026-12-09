// The containers a metadata enumeration has loaded (internal;
// docs/format-notes.md §15): two slots, each holding one container the
// enumeration's container readers extracted successfully, keyed by the
// container's file offset.
//
// Each entry of the enumeration is framed by a reader of its own, so two
// entries that name the same container, or a container and the one after
// it, would load it again. A container's payload is a pure function of the
// file's bytes at its offset (under strict reading, the call's caps and its
// one data end), so a reader that reaches a cached container's offset takes
// it from the slot and reads nothing (container_reader::next()). The least
// recently used slot is refilled; it is invalidated before the fill and made
// valid only once the fill succeeded, so a failed, refused or throwing fill
// never leaves a key over another container's bytes, and a failed load is
// never cached. The slots' payload buffers and the compressed buffer are
// owned here and lent to every reader of the call, so a reader made per
// entry allocates nothing once they have grown.
//
// The cache also records the furthest position any of the call's readers
// reached: every such position is a container boundary of the file's chain
// (the chain of container headers from the header's end), from which a
// later walk may start.
#ifndef BLFX_SRC_FORMAT_CONTAINER_CACHE_HPP
#define BLFX_SRC_FORMAT_CONTAINER_CACHE_HPP

#include "container_reader.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace blfx::detail {

struct container_slot {
  bool valid = false;
  std::uint64_t key = 0;        // the container's file offset
  std::uint32_t object_size = 0;
  std::uint16_t method = 0;
  std::uint32_t declared_length = 0;
  bool length_mismatch = false;
  std::uint64_t successor = 0;  // where the container after it starts (next_position)
  std::uint64_t used = 0;       // recency: larger is more recent
  scratch_buffer payload;
};

class container_cache {
public:
  container_cache() = default;
  container_cache(const container_cache&) = delete;
  container_cache& operator=(const container_cache&) = delete;

  // The valid slot keyed `offset`, or null.
  [[nodiscard]] container_slot* find(std::uint64_t offset) noexcept {
    for (container_slot& s : slots_) {
      if (s.valid && s.key == offset) {
        return &s;
      }
    }
    return nullptr;
  }
  // The slot to fill next (an invalid one first, else the least recently
  // used), invalidated: its key no longer names anything until filled().
  [[nodiscard]] container_slot& take_for_fill() noexcept {
    container_slot* pick = &slots_[0];
    for (container_slot& s : slots_) {
      if (!s.valid) {
        pick = &s;
        break;
      }
      if (s.used < pick->used) {
        pick = &s;
      }
    }
    pick->valid = false;
    pick->key = 0;
    return *pick;
  }
  // Marks `slot` most recently used.
  void touch(container_slot& slot) noexcept { slot.used = ++clock_; }
  // A position a reader of the call reached (a chain point).
  void reached(std::uint64_t position) noexcept {
    if (position > furthest_) {
      furthest_ = position;
    }
  }

  [[nodiscard]] std::uint64_t furthest() const noexcept { return furthest_; }

  // A position on the chain where a reader of the call found no usable
  // container header (bytes that are not one, a size below 32, too few
  // bytes, or a size running past the region's end): no container of the
  // chain starts at or after it. The smallest such position is kept.
  void chain_ends_at(std::uint64_t position) noexcept {
    if (!chain_end_ || position < *chain_end_) {
      chain_end_ = position;
    }
  }
  [[nodiscard]] std::optional<std::uint64_t> chain_end() const noexcept { return chain_end_; }
  [[nodiscard]] const std::array<container_slot, 2>& slots() const noexcept { return slots_; }
  scratch_buffer& compressed() noexcept { return compressed_; }

private:
  std::array<container_slot, 2> slots_;
  scratch_buffer compressed_;
  std::uint64_t clock_ = 0;
  std::uint64_t furthest_ = 0;
  std::optional<std::uint64_t> chain_end_;
};

}  // namespace blfx::detail

#endif
