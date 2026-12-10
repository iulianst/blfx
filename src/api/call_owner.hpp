// The concurrent-call detector of BLFX_DEBUG_VIEWS builds (internal): a
// reader or writer remembers the thread inside a call that changes it, and a
// call from another thread meanwhile stops the program with a message. Such
// calls are undefined (only const calls may run at the same time, and only
// with each other); a call made again on the same thread, from a sink, source
// or encoder callback, goes on to the reader's or writer's own checks (the
// writer refuses it with errc::invalid_state). Without BLFX_DEBUG_VIEWS
// nothing here exists: BLFX_CALL_SCOPE expands to no code, and the reader's
// and writer's state hold no owner.
#ifndef BLFX_SRC_API_CALL_OWNER_HPP
#define BLFX_SRC_API_CALL_OWNER_HPP

#include <blfx/config.hpp>

#if BLFX_DEBUG_VIEWS

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace blfx::detail {

// A call on another thread was found running: the program stops, since the
// two calls would change the same state at once.
[[noreturn]] inline void concurrent_call_abort(const char* what) noexcept {
  std::fprintf(stderr,
               "blfx: a %s was called, moved from, assigned to or destroyed on one thread while a call that changes "
               "it was running on another thread (calls that change a reader or writer must not run at the same "
               "time)\n",
               what);
  std::fflush(stderr);
  std::abort();
}

// The thread inside a call that changes the reader or writer; a
// default-constructed id while none is.
class call_owner {
public:
  call_owner() noexcept = default;
  call_owner(const call_owner&) = delete;
  call_owner& operator=(const call_owner&) = delete;

  // Before the reader or writer is moved from, assigned to or destroyed:
  // stops the program when another thread is inside a call on it, and
  // answers whether this thread is (a callback of its own call).
  [[nodiscard]] bool held_by_this_thread(const char* what) const noexcept {
    const std::thread::id holder = owner_.load(std::memory_order_relaxed);
    if (holder == std::thread::id{}) {
      return false;
    }
    if (holder != std::this_thread::get_id()) {
      concurrent_call_abort(what);
    }
    return true;
  }

private:
  friend class call_scope;
  static_assert(std::atomic<std::thread::id>::is_always_lock_free, "the detector's word must be lock-free");
  std::atomic<std::thread::id> owner_{};
};

// Marks this thread as inside a call for as long as it lives, and restores
// what it found when it ends, on a return or an exception alike: none for the
// outermost call, this thread for one made again from a callback (whose
// ending must not clear the outer call's mark). Relaxed order: the word
// carries no data, and stronger ordering would add happens-before edges
// between callers that did not synchronise, hiding their race from
// ThreadSanitizer. A caller that does order its calls (a mutex, a join) puts
// one call's restore before the next call's exchange, so the exchange reads
// none and nothing is reported falsely.
class call_scope {
public:
  call_scope(call_owner& o, const char* what) noexcept
      : o_(o), prev_(o.owner_.exchange(std::this_thread::get_id(), std::memory_order_relaxed)) {
    if (prev_ != std::thread::id{} && prev_ != std::this_thread::get_id()) {
      concurrent_call_abort(what);
    }
  }
  call_scope(const call_scope&) = delete;
  call_scope& operator=(const call_scope&) = delete;
  ~call_scope() { o_.owner_.store(prev_, std::memory_order_relaxed); }

private:
  call_owner& o_;
  std::thread::id prev_;
};

}  // namespace blfx::detail

// One per call that changes a reader or writer, right after its moved-from
// check: `owner` is its state's call_owner, `what` "reader" or "writer".
#define BLFX_CALL_SCOPE(owner, what) const ::blfx::detail::call_scope blfx_call_scope_((owner), (what))

#else

#define BLFX_CALL_SCOPE(owner, what) static_cast<void>(0)

#endif

#endif
