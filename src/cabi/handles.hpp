// The C interface's handles (internal; docs/format-notes.md §18).
//
// A handle is not a pointer to anything: it is a value naming an entry in a
// process-wide registry, a map from handle values to the reader or writer
// the handle stands for. A call looks its handle up first, so a value the
// registry does not hold (never handed out, or already closed) is refused
// without anything being dereferenced.
//
// Handle values come from a counter that only counts up: a value is never
// handed out twice while the process lives, never 0 and never all ones (the
// create functions' failure value), and on 64-bit targets positive as an
// intptr_t. Once the counter is used up, creating a handle fails instead of
// wrapping.
//
// The process-wide registry is made on first use and never destroyed: no
// work happens at process exit or library unload (a writer left open there
// is not closed; its file keeps the provisional header, as the reference
// library's does, docs/format-notes.md §2).
//
// Locking: the registry's mutex guards the map only and is never held while
// an entry is used; each entry has its own mutex, held for the whole of a
// call on that handle, so calls on one handle from several threads run one
// after another. A handle closed while another thread is in a call on it
// is marked closed under the entry's mutex, so that call either finishes
// before the close or sees the mark and fails; a call also fails on an
// entry holding neither a reader nor a writer, mark or no mark.
//
// Re-entry: while a seek runs, the entry names the thread running it
// (`seeking`), and every call on that handle from that thread (the seek's
// progress callback calling back into it) returns 0 at once, without
// taking the entry's mutex, which that thread already holds; a close from
// there leaves the handle open (docs/format-notes.md §16). Calls from other
// threads wait for the seek as for any call. A metadata enumeration marks
// its thread the same way (`enumerating`), for the calls its callback makes
// (docs/format-notes.md §15, §18).
#ifndef BLFX_SRC_CABI_HANDLES_HPP
#define BLFX_SRC_CABI_HANDLES_HPP

#include "../api/attribute_store.hpp"
#include "read_state.hpp"

#include <blfx/reader.hpp>
#include <blfx/writer.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>

// The Ex2 create functions' callback interface (blfx/binlog_compat.h).
struct IBLCallback;

namespace blfx::detail::cabi {

// What a handle stands for: exactly one of `read` and `write` is set while
// the handle is open. Later parts of the C interface keep their per-handle
// state here too.
struct handle_entry {
  std::mutex mutex;  // held for the whole of a call on this handle
  std::optional<reader> read;
  std::optional<writer> write;
  bool closed = false;  // set (under `mutex`) when the handle is closed
  // The thread running a seek on this handle, while it runs (set and
  // cleared under `mutex`, by that thread); a default id otherwise. Read
  // without the mutex, by a call on this handle before it locks: a call
  // from that thread is the seek's callback calling back in, and fails.
  std::atomic<std::thread::id> seeking{};
  // The thread running a metadata enumeration on this handle, while it
  // runs: the same rule as `seeking`, for the enumeration's callback.
  std::atomic<std::thread::id> enumerating{};
  // A read handle's announced object (read_state.hpp).
  read_state reading;
  // The comment attributes set on a read handle (BLSetCommentAttributeString;
  // docs/format-notes.md §18): kept here only, the file untouched, listed by
  // the handle's getters with the file's, a set name replacing the file's
  // attribute of that name. Text at width 2. The caller's own calls: no
  // size comes from a file.
  attribute_store own_attributes;
  // The callback an Ex2 or Ex3W create was given (null for every other
  // create): kept while the handle is open; blfx never calls it and never
  // releases it, the caller owns it (docs/format-notes.md §19).
  IBLCallback* callback = nullptr;
};

class handle_registry {
public:
  // The counter values handed out are 1 to `last_count`; the process-wide
  // registry uses default_last_count. Tests make registries with a small
  // `last_count` to use the counter up.
  explicit handle_registry(std::uint64_t last_count = default_last_count);
  handle_registry(const handle_registry&) = delete;
  handle_registry& operator=(const handle_registry&) = delete;

  // The next handle value, taken from the counter before the reader or
  // writer is made (so a used-up counter fails before any file is touched);
  // empty once the counter is used up. A value taken and never committed is
  // simply never used.
  std::optional<std::uintptr_t> take_value();
  // Reserves the registry's room for `value` (from take_value()): the one
  // step of registering a handle that allocates (std::bad_alloc
  // propagates), done before any file is touched. A reserved value names
  // nothing: find() and remove() do not see it.
  void reserve(std::uintptr_t value);
  // Makes the reserved `value` name `entry`; false (and nothing changed)
  // when `value` is not reserved. Allocates nothing.
  bool commit(std::uintptr_t value, std::shared_ptr<handle_entry> entry) noexcept;
  // Drops the reservation of `value` (an open that failed); nothing when
  // `value` is not reserved. Allocates nothing.
  void release(std::uintptr_t value) noexcept;
  // The entry `handle` names; null when it names none.
  std::shared_ptr<handle_entry> find(const void* handle) const;
  // Removes `handle` from the registry and returns its entry; null when it
  // names none (so of two closes of one handle, exactly one gets the entry).
  std::shared_ptr<handle_entry> remove(const void* handle);

  // The handle value of counter value `count` (1 <= count <= the largest
  // default_last_count): on 64-bit targets the count shifted left by 4
  // (bits 4-51) under a fixed tag in bits 52-62, bit 63 clear, so the value
  // is positive as an intptr_t; on 32-bit targets the count itself. Neither
  // form is 0 or all ones for any count in range.
  static std::uintptr_t value_of(std::uint64_t count) noexcept;

  static constexpr std::uint64_t default_last_count =
      sizeof(std::uintptr_t) >= 8 ? (std::uint64_t{1} << 48) - 1 : std::uint64_t{0xFFFFFFFEu};

private:
  mutable std::mutex mutex_;
  // A reserved value maps to a null entry.
  std::unordered_map<std::uintptr_t, std::shared_ptr<handle_entry>> entries_;
  std::uint64_t next_count_ = 1;
  std::uint64_t last_count_;
};

// The process-wide registry, made on first use (std::bad_alloc propagates;
// a later call tries again) and never destroyed.
handle_registry& registry();

}  // namespace blfx::detail::cabi

#endif
