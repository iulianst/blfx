// The memory a read handle's reads hand out (internal; docs/format-notes.md
// §18): one block for the variable parts of each read, known by its address
// until a free names it or the handle closes.
//
// A program reads an object, uses it and frees it, over and over. Two things
// keep that cheap:
// - The latest block is held in a place of its own (`latest_`); only when
//   the next one comes while it is still held does it move to the table of
//   the others, so a program that frees each read never uses the table.
// - One freed block is kept and given to a later read, instead of going back
//   to the allocator and another one being fetched.
// A kept block is the handle's own: no address a caller passes is followed,
// released or written because of it, and a second free of it finds nothing
// held at its address. What is kept is bounded: one block for each handle, of
// at most `largest_kept` bytes, so a large object's memory goes back at its
// free. A kept block may be larger than the read that takes it needs, and a
// caller may then hold it for long: once `few_held` blocks are held it is
// taken only by a read that needs at least half of it, so a caller that
// holds many small parts holds about the memory they need.
//
// A program that uses freed memory is then not stopped by a memory checker,
// so nothing is kept where one is there to look (keeps_freed_blocks()).
#ifndef BLFX_SRC_CABI_READ_BLOCKS_HPP
#define BLFX_SRC_CABI_READ_BLOCKS_HPP

#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>

namespace blfx::detail::cabi {

// Whether freed blocks are kept for later reads: not in a BLFX_DEBUG_VIEWS
// build (every sanitizer build is one), nor in a process where
// AddressSanitizer runs (a program built with it over a plain blfx) or, on
// Windows, Application Verifier (page heap). Looked up once in a process.
[[nodiscard]] bool keeps_freed_blocks() noexcept;

// A block and the bytes it has room for (at least those its read uses).
struct read_block {
  std::unique_ptr<std::byte[]> bytes;
  std::size_t capacity = 0;
};

class read_blocks {
public:
  static constexpr std::size_t largest_kept = 4096;
  static constexpr std::size_t few_held = 16;

  // May throw std::bad_alloc: a library's empty table may already allocate.
  explicit read_blocks(bool keep_freed = keeps_freed_blocks()) : keep_freed_(keep_freed) {}

  // A block with room for `size` bytes (at least 1), not held yet: the kept
  // one when it serves, else a new one. Its bytes are not initialised: a
  // kept one's are an earlier read's. Throws std::bad_alloc; every block
  // held stays held.
  [[nodiscard]] read_block take(std::size_t size);
  // Holds `block` (from take()) until release() or the destructor. Throws
  // std::bad_alloc, `block` then not held and left to the caller; every
  // block held stays held.
  void hold(read_block& block);
  // Releases the held block that starts at `address`; false, nothing
  // changed, when none does (null, a foreign address, one inside a block, a
  // block released before). Never follows the address. Allocates nothing.
  bool release(const void* address) noexcept;

  // How many blocks are held.
  [[nodiscard]] std::size_t held() const noexcept { return others_.size() + (latest_.bytes ? 1 : 0); }
  // Calls `f` with the address of each (tests).
  template <class F>
  void for_each(F&& f) const {
    if (latest_.bytes) {
      f(reinterpret_cast<std::uintptr_t>(latest_.bytes.get()));
    }
    for (const auto& other : others_) {
      f(other.first);
    }
  }
  // The bytes the kept block has room for; 0 when none is kept (tests).
  [[nodiscard]] std::size_t kept() const noexcept { return kept_.capacity; }

private:
  using table = std::unordered_map<std::uintptr_t, read_block>;

  void retire(read_block&& block) noexcept;

  read_block latest_;             // the latest block held, unless it was released
  read_block kept_;               // released, for a later take(); never held
  table others_;                  // every other block held, by its address
  table::node_type spare_entry_;  // an entry of `others_` with no block, for the next one
  bool keep_freed_;
};

}  // namespace blfx::detail::cabi

#endif
