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
// looked for some microseconds asks for the lock, and the next release then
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
// begun to wait. A waiter mostly stays awake for far longer than that lasts,
// but one that finds another waiter awake sleeps at once, and the one it
// relies on may not be running. Every sleep is therefore bounded too, and
// the lock looked at again after it.
//
// What a thread did while it held the lock happens before whatever the next
// holder does, as with std::mutex. Not recursive. lock(), try_lock() and
// unlock() are as std::lock_guard and std::unique_lock use them.
//
// The lock is a template on its times and on what it tells an observer, for
// its tests alone: handle_lock, the one the handles have, tells nobody and
// has no code for it. The waiting is in handle_lock_wait.hpp.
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

// What a lock tells its policy about waiting (never about a lock taken at
// once, or released with nobody waiting), in the thread it happens in.
enum class lock_event : std::uint8_t {
  asked,       // a waiter that is awake has asked for the lock
  sleeps,      // a waiter goes to sleep: a release from now on wakes it (told under `sleep_mutex_`)
  woken,       // a waiter was woken by a release
  slept_out,   // a waiter's sleep reached its bound
  gives_way,   // a release begins to stand back, the lock free
  gave_up_way  // a release has stood back for as long as it may, for nothing
};

// The times of a handle's lock, and no observer.
struct handle_lock_policy {
  // How long a waiter stays awake before it sleeps: longer than a call that
  // only works in memory takes.
  static constexpr std::chrono::nanoseconds stay_awake = std::chrono::microseconds{40};
  // How long a waiter looks at the lock before it asks for it: longer than
  // nearly every call, so that threads that share a handle do not pass it on
  // at every call, which costs them most of their speed.
  static constexpr std::chrono::nanoseconds ask_after = std::chrono::microseconds{5};
  // How long a release stands back for a waiter that asked. One that is
  // awake sees the free lock on another CPU and takes it many times over in
  // that time; one that sleeps has to be woken first.
  static constexpr std::chrono::nanoseconds stand_back = std::chrono::microseconds{2};
  static constexpr std::chrono::nanoseconds stand_back_woken = std::chrono::microseconds{200};
  // The bound of a sleep, doubled at every sleep. The longest is also about
  // how long the others may sleep on when the one waiter that is awake gets
  // no CPU.
  static constexpr std::chrono::milliseconds first_sleep{1};
  static constexpr std::chrono::milliseconds longest_sleep{16};

  static void saw(lock_event /*event*/) noexcept {}
};

template <class Policy>
class basic_handle_lock : public Policy {
public:
  basic_handle_lock() = default;
  basic_handle_lock(const basic_handle_lock&) = delete;
  basic_handle_lock& operator=(const basic_handle_lock&) = delete;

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
    explicit waiter(basic_handle_lock& lock) noexcept : lock_(lock) { lock_.waiting_.fetch_add(1); }
    waiter(const waiter&) = delete;
    waiter& operator=(const waiter&) = delete;
    ~waiter() { lock_.waiting_.fetch_sub(1); }

  private:
    basic_handle_lock& lock_;
  };
  // Takes the lock, waiting for as long as it takes.
  void wait();

private:
  friend Policy;

  [[nodiscard]] bool take_awake(bool woken) noexcept;
  // How a sleep ended: a release woke it, its bound was reached, or it did
  // not begin, the lock being free.
  enum class sleep_end : std::uint8_t { woken, slept_out, not_begun };
  [[nodiscard]] sleep_end sleep(std::chrono::milliseconds longest);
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

extern template class basic_handle_lock<handle_lock_policy>;  // handle_lock.cpp
using handle_lock = basic_handle_lock<handle_lock_policy>;

}  // namespace blfx::detail::cabi

#endif
