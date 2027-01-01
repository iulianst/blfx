// How every C function that uses a handle runs its work on the handle's
// entry (internal; handles.hpp): the one handle validation of the
// binlog-compatible functions (binlog_api.cpp) and of blfx's own C
// functions (ext_api.cpp, blfx/blfx_ext.h).
#ifndef BLFX_SRC_CABI_ENTRY_CALL_HPP
#define BLFX_SRC_CABI_ENTRY_CALL_HPP

#include "handles.hpp"

#include <cstdint>
#include <mutex>
#include <thread>

namespace blfx::detail::cabi {

enum class handle_kind { any, reader, writer };

// Whether this thread is running a seek or a metadata enumeration on
// `entry`, so that a call on it is the seek's progress callback or the
// enumeration's callback calling back in (handles.hpp): such a call fails
// without taking the entry's lock, which this thread holds.
inline bool reentered(const handle_entry& entry) noexcept {
  const std::thread::id seeking = entry.seeking.load();
  const std::thread::id enumerating = entry.enumerating.load();
  if (seeking == std::thread::id{} && enumerating == std::thread::id{}) {
    return false;  // nearly always: no need to ask which thread this is
  }
  const std::thread::id self = std::this_thread::get_id();
  return seeking == self || enumerating == self;
}

// Runs `fn(entry)` on the open entry `handle` names, holding the entry's
// lock, and returns 1 when `fn` returns true. Returns 0, without calling
// `fn`, when the handle names no entry, when it is closed meanwhile, when it
// is not of `Kind` (a reader for handle_kind::reader, a writer for
// handle_kind::writer), and, without locking, when this thread is running
// a seek or a metadata enumeration on the entry (a call from its
// callback); 0 too when `fn` returns false or anything throws. An entry that
// holds neither a reader nor a writer counts as closed whatever handle it
// names (defence in depth: a handle_kind::any call uses whichever of the two
// is set).
template <handle_kind Kind, class F>
int with_entry(const void* handle, F&& fn) {
  try {
    handle_entry* const entry = registry().find(handle);
    if (entry == nullptr || reentered(*entry) || !entry->lock_for(reinterpret_cast<std::uintptr_t>(handle))) {
      return 0;
    }
    const std::lock_guard<handle_lock> lock(entry->mutex, std::adopt_lock);
    if (Kind == handle_kind::reader   ? !entry->read
        : Kind == handle_kind::writer ? !entry->write
                                      : !entry->read && !entry->write) {
      return 0;
    }
    return fn(*entry) ? 1 : 0;
  } catch (...) {
    return 0;
  }
}

}  // namespace blfx::detail::cabi

#endif
