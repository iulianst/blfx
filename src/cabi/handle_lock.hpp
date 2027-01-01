// The lock of one handle of the C interface (internal; handles.hpp,
// docs/format-notes.md §18): a mutual-exclusion lock for calls that are very
// short and nearly always alone.
//
// Free, taking it is one atomic exchange and releasing it one plain store
// and one load. std::mutex makes two atomic exchanges and, with MSVC, four
// calls into other modules for the pair: as much as the rest of a small read.
//
// A thread that finds it held looks at it again and again for a while and
// only then sleeps; the thread that releases it wakes a sleeper when no
// waiting thread is awake. A thread that uses the handle without a break has
// the lock again some nanoseconds after it released it, long before a
// sleeper woken by the release runs, so a waiter that sleeps at once (as a
// std::mutex's does on Windows) can lose thousands of times over. One that is
// awake mostly sees the lock free soon; to be sure of it, a waiter that has
// looked for a microsecond asks for the lock, and the next release then
// stands back, the lock free, until the waiter has it. That is a courtesy
// with a bound of its own, not a hand-over: a waiter that is not running
// delays the others by that bound and never blocks them.
//
// One waiter is awake at a time, the others sleep meanwhile: each look takes
// the lock's cache line away from the thread that works. A waiter that was
// woken and came too late (the calls it waits for are longer than it stays
// awake) asks before it sleeps again, and the release that wakes it then
// stands back for as long as a thread takes to wake. Waiting threads are
// served in no particular order, and no time is promised.
//
// No wake-up is relied on alone: the release looks for waiting threads
// without a full memory barrier, so it could miss one that has only just
// begun to wait (it waits awake for far longer than that lasts); every
// sleep is therefore bounded too, and looks at the lock again.
//
// What a thread did while it held the lock happens before whatever the next
// holder does, as with std::mutex. Not recursive. lock(), try_lock() and
// unlock() are as std::lock_guard and std::unique_lock use them.
#ifndef BLFX_SRC_CABI_HANDLE_LOCK_HPP
#define BLFX_SRC_CABI_HANDLE_LOCK_HPP

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>

#if defined(__has_include)
#if __has_include(<sys/single_threaded.h>)
#include <sys/single_threaded.h>  // glibc's __libc_single_threaded
#define BLFX_KNOWS_SINGLE_THREADED 1
#endif
#endif

namespace blfx::detail::cabi {

class handle_lock {
public:
  handle_lock() = default;
  handle_lock(const handle_lock&) = delete;
  handle_lock& operator=(const handle_lock&) = delete;

  [[nodiscard]] bool try_lock() noexcept {
#if defined(BLFX_KNOWS_SINGLE_THREADED)
    // In a process that has only one thread nobody takes it meanwhile.
    if (__libc_single_threaded != 0) {
      if (held_.load(std::memory_order_acquire) != 0) {
        return false;
      }
      held_.store(1, std::memory_order_relaxed);
      return true;
    }
#endif
    return held_.exchange(1, std::memory_order_acquire) == 0;
  }

  void lock() {
    if (!try_lock()) {
      const waiter here(*this);
      wait();
    }
  }

  void unlock() noexcept {
    held_.store(0, std::memory_order_release);
    if (waiting_.load(std::memory_order_relaxed) != 0) {
      let_in();
    }
  }

  // The threads that wait for the lock: counted from before they look at
  // anything else until they have it (or gave up).
  [[nodiscard]] std::uint32_t waiting() const noexcept { return waiting_.load(); }

  // Counts this thread as waiting while it lives. wait() is called with one.
  class waiter {
  public:
    explicit waiter(handle_lock& lock) noexcept : lock_(lock) { lock_.waiting_.fetch_add(1); }
    waiter(const waiter&) = delete;
    waiter& operator=(const waiter&) = delete;
    ~waiter() { lock_.waiting_.fetch_sub(1); }

  private:
    handle_lock& lock_;
  };
  // Takes the lock, waiting for as long as it takes.
  void wait();

private:
  [[nodiscard]] bool take_awake(bool woken) noexcept;
  [[nodiscard]] bool sleep(std::chrono::milliseconds longest);
  [[nodiscard]] bool wake_if_all_sleep() noexcept;
  void let_in() noexcept;

  std::atomic<std::uint32_t> held_{0};     // 1 while a thread holds it
  std::atomic<std::uint32_t> waiting_{0};  // the waiters there are, asleep or awake
  // Whether a waiter asks for the lock: no_one, one that is awake, or one
  // that sleeps (again). Only a hint: who sets and clears it may race.
  static constexpr std::uint32_t no_one = 0;
  static constexpr std::uint32_t one_awake = 1;
  static constexpr std::uint32_t one_asleep = 2;
  std::atomic<std::uint32_t> asked_{no_one};
  // The waiters asleep that no wake-up was given to yet. Changed under
  // `sleep_mutex_` only.
  std::atomic<std::uint32_t> asleep_{0};
  std::uint32_t woken_ = 0;  // wake-ups given and not taken yet (under `sleep_mutex_`)
  std::mutex sleep_mutex_;   // held for moments only, never while the lock is waited for
  std::condition_variable wake_;
};

}  // namespace blfx::detail::cabi

#endif
