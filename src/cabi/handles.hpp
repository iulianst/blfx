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
// Entries: an entry's memory, once made, belongs to the registry for good.
// A close destroys everything the entry holds (the reader or writer, its
// blocks, records and attributes) and the empty entry waits for a later
// open, so there are about as many entries as handles were open at once. A
// call can therefore look at an entry it found without counting a
// reference: at worst the entry stands for nothing, or for another handle,
// by then. Which handle it stands for is in the entry (`handle`, 0 for
// none), and every call compares it with the value it was given before it
// takes the entry's mutex and again once it holds it. Handle values are
// never reused, so a closed handle's value matches no entry.
//
// Lookup: a small table, indexed by the handle value's low counter bits,
// holds the entries of open handles; reading it takes no lock and changes
// nothing. A handle whose place is held by another open handle (256 creates
// apart, or a multiple of that) goes through the map until that one is
// closed; so does a value that names nothing.
//
// Locking: the registry's mutex guards the map and the list of free
// entries, and is never held while an entry is used; each entry has its own
// mutex, held for the whole of a call on that handle, so calls on one handle
// from several threads run one after another. A close takes the handle out
// of the registry and clears `handle` first, then takes the entry's mutex: a
// call running on another thread finishes before the close goes on, a call
// that waits for the mutex or comes later fails. A call that has to wait
// says so first (`waiting`), and an entry with a waiting call is not used for
// a new handle: a call never waits for a call on another handle than its own.
// Nothing more is promised to calls that wait for one handle: in which order
// they are served, and how often a thread that calls without a pause gets the
// mutex before them, is as std::mutex has it.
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

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <vector>

#if defined(__has_include)
#if __has_include(<sys/single_threaded.h>)
#include <sys/single_threaded.h>  // glibc's __libc_single_threaded
#define BLFX_KNOWS_SINGLE_THREADED 1
#endif
#endif

// The Ex2 create functions' callback interface (blfx/binlog_compat.h).
struct IBLCallback;

namespace blfx::detail::cabi {

// What a handle stands for: exactly one of `read` and `write` is set while
// the handle is open, and `reading` with `read`. Everything but the atomic
// members is used only under `mutex`, or by the open and the close while no
// handle names the entry.
struct handle_entry {
  // The value of the handle this entry stands for; 0 while it stands for
  // none (not committed yet, being closed, closed).
  std::atomic<std::uintptr_t> handle{0};
  // The calls on this entry that found the lock held and wait for it.
  std::atomic<std::uint32_t> waiting{0};
  std::mutex mutex;  // held for the whole of a call on this handle
  // The thread running a seek on this handle, while it runs (set and
  // cleared under `mutex`, by that thread); a default id otherwise. Read
  // without the mutex, by a call on this handle before it locks: a call
  // from that thread is the seek's callback calling back in, and fails.
  std::atomic<std::thread::id> seeking{};
  // The thread running a metadata enumeration on this handle, while it
  // runs: the same rule as `seeking`, for the enumeration's callback.
  std::atomic<std::thread::id> enumerating{};
  std::optional<reader> read;
  std::optional<writer> write;
  // A read handle's announced object (read_state.hpp). Destroyed before
  // `read`, which its views point into.
  std::optional<read_state> reading;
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

  // Takes `mutex` for a call on the handle `value`. False, the lock not
  // held, when the entry does not stand for it (any more): known at once
  // when that is so already, without waiting for a call on another handle.
  [[nodiscard]] bool lock_for(std::uintptr_t value) {
    if (!lock_if_free() && !wait_for(value)) {
      return false;
    }
    if (handle.load(std::memory_order_relaxed) != value) {
      mutex.unlock();
      return false;
    }
    return true;
  }

  // Destroys what the handle stood for, and frees all memory it held but
  // the entry's own. Allocates nothing.
  void clear() noexcept;

private:
  // Takes `mutex` unless another thread holds it. In a process that has only
  // one thread nobody else can hold it, and lock() takes it at once (save in
  // a child forked during another thread's call, which must not use blfx,
  // docs/format-notes.md §18); glibc spares such a process the atomic
  // operation there, not in try_lock().
  [[nodiscard]] bool lock_if_free() {
#if defined(BLFX_KNOWS_SINGLE_THREADED)
    if (__libc_single_threaded != 0) {
      mutex.lock();
      return true;
    }
#endif
    return mutex.try_lock();
  }
  bool wait_for(std::uintptr_t value);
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
  // Reserves the registry's room for `value` (from take_value()) and gives
  // it an empty entry: the one step of registering a handle that allocates
  // (std::bad_alloc propagates, nothing reserved), done before any file is
  // touched. A reserved value names nothing: find() and remove() do not see
  // it. The caller fills the entry in, then commits the value.
  handle_entry& reserve(std::uintptr_t value);
  // Makes the reserved `value` name its entry; false (and nothing changed)
  // when `value` is not reserved. Allocates nothing.
  bool commit(std::uintptr_t value) noexcept;
  // Drops the reservation of `value` (an open that failed), its entry
  // cleared and free again; nothing when `value` is not reserved. Allocates
  // nothing.
  void release(std::uintptr_t value) noexcept;
  // The entry `handle` names; null when it names none. The entry may stand
  // for nothing, or for another handle, by the time it is used:
  // handle_entry::lock_for() tells.
  handle_entry* find(const void* handle) const {
    const auto value = reinterpret_cast<std::uintptr_t>(handle);
    handle_entry* const entry = find_in_table(value);
    return entry != nullptr ? entry : find_in_map(value);
  }
  // find()'s first step, without the registry's mutex: null too for an open
  // handle whose place another one holds.
  handle_entry* find_in_table(std::uintptr_t value) const noexcept {
    handle_entry* const entry = table_[place_of(value)].load(std::memory_order_acquire);
    if (entry != nullptr && value != 0 && entry->handle.load(std::memory_order_acquire) == value) {
      return entry;
    }
    return nullptr;
  }
  // Takes `handle` out of the registry and returns its entry, which stands
  // for no handle from then on; null when it names none (so of two closes
  // of one handle, exactly one gets the entry). The caller clears the entry
  // under its mutex, unlocks it and recycles it. Allocates nothing.
  handle_entry* remove(const void* handle);
  // Gives a removed entry, cleared, to a later reserve(). Allocates
  // nothing.
  void recycle(handle_entry& entry) noexcept;

  // The handle value of counter value `count` (1 <= count <= the largest
  // default_last_count): on 64-bit targets the count shifted left by 4
  // (bits 4-51) under a fixed tag in bits 52-62, bit 63 clear, so the value
  // is positive as an intptr_t; on 32-bit targets the count itself. Neither
  // form is 0 or all ones for any count in range.
  static std::uintptr_t value_of(std::uint64_t count) noexcept;

  static constexpr std::uint64_t default_last_count =
      sizeof(std::uintptr_t) >= 8 ? (std::uint64_t{1} << 48) - 1 : std::uint64_t{0xFFFFFFFEu};

private:
  static constexpr std::size_t table_size = 256;

  // The place in the table of a handle value: its counter's low bits, so
  // handles opened one after another have places of their own.
  static std::size_t place_of(std::uintptr_t value) noexcept {
    return static_cast<std::size_t>(sizeof(std::uintptr_t) >= 8 ? value >> 4 : value) % table_size;
  }
  // Puts the entry in its place in the table when that is empty (the handle
  // that held it was closed), so that the next find() needs no mutex.
  handle_entry* find_in_map(std::uintptr_t value) const;
  handle_entry& take_entry();

  // Entries of open handles, each in the place of its handle's value, or
  // null. Written under mutex_, read without it.
  mutable std::array<std::atomic<handle_entry*>, table_size> table_{};
  mutable std::mutex mutex_;
  // Every open handle and every reserved value; the entry of a reserved
  // value holds another `handle` (0).
  std::unordered_map<std::uintptr_t, handle_entry*> entries_;
  std::vector<std::unique_ptr<handle_entry>> made_;  // every entry there is
  std::vector<handle_entry*> free_;                  // room for every entry, so that a close never allocates
  std::uint64_t next_count_ = 1;
  std::uint64_t last_count_;
};

// The process-wide registry, made on first use (std::bad_alloc propagates;
// a later call tries again) and never destroyed.
handle_registry& make_process_registry();
inline constinit std::atomic<handle_registry*> process_registry{nullptr};
inline handle_registry& registry() {
  handle_registry* const made = process_registry.load(std::memory_order_acquire);
  return made != nullptr ? *made : make_process_registry();
}

}  // namespace blfx::detail::cabi

#endif
