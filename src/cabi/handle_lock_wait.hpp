// Waiting for a handle's lock (handle_lock.hpp): the slow half of
// basic_handle_lock. Included by handle_lock.cpp, which makes the lock the
// handles have, and by the lock's tests, which make theirs.
#ifndef BLFX_SRC_CABI_HANDLE_LOCK_WAIT_HPP
#define BLFX_SRC_CABI_HANDLE_LOCK_WAIT_HPP

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <thread>

#include "handle_lock.hpp"

#if defined(_MSC_VER)
#include <intrin.h>
#endif

namespace blfx::detail::cabi {

// Tells the CPU that this is a waiting loop.
inline void relax() noexcept {
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
  _mm_pause();
#elif defined(_MSC_VER) && defined(_M_ARM64)
  __yield();
#elif defined(__x86_64__) || defined(__i386__)
  __builtin_ia32_pause();
#elif defined(__aarch64__)
  __asm__ __volatile__("yield");
#endif
}

// The most pauses between two looks at the lock before a waiter asks for it
// (a pause is 10 to 50 ns).
inline constexpr std::uint32_t most_pauses = 16;

template <class Policy>
void basic_handle_lock<Policy>::wait() {
  std::chrono::milliseconds longest = this->first_sleep;
  bool woken = false;
  bool came_late = false;  // once woken, without getting it
  while (!take_awake(woken)) {
    came_late = came_late || woken;
    if (came_late) {
      asked_.store(one_asleep, std::memory_order_relaxed);
    }
    const sleep_end end = sleep(longest);
    woken = end == sleep_end::woken;
    if (end != sleep_end::not_begun) {
      this->saw(woken ? lock_event::woken : lock_event::slept_out);
    }
    longest = std::min(2 * longest, std::chrono::milliseconds{this->longest_sleep});
  }
  if (came_late && !woken) {
    // It asked before a sleep that no release ended, and has the lock now.
    // Left alone, a later release would stand back for a sleeper that did
    // not ask. (Another waiter's asking may be lost here, as in
    // take_awake(): one that is awake asks again at its next look.)
    asked_.store(no_one, std::memory_order_relaxed);
  }
}

// Takes the lock if it is seen free within `stay_awake`. Gives up at once
// when another waiter is awake, unless this one was `woken` to be the one.
template <class Policy>
bool basic_handle_lock<Policy>::take_awake(bool woken) noexcept {
  const auto since = std::chrono::steady_clock::now();
  bool taken = false;
  bool asked = woken;  // it may have asked before it slept
  std::uint32_t pauses = 1;
  std::chrono::nanoseconds waited{0};
  do {
    if (held_.load(std::memory_order_relaxed) == 0 && held_.exchange(1, std::memory_order_acquire) == 0) {
      taken = true;
      break;
    }
    if (!woken && waiting_.load(std::memory_order_relaxed) > asleep_.load(std::memory_order_relaxed) + 1) {
      break;
    }
    // Further and further apart until it asks, all the time from then on: a
    // release that stands back is waiting for it.
    for (std::uint32_t i = 0; i < pauses; ++i) {
      relax();
    }
    pauses = asked ? 1 : std::min(2 * pauses, most_pauses);
    waited = std::chrono::steady_clock::now() - since;
    if (waited >= this->ask_after && asked_.load(std::memory_order_relaxed) != one_awake) {
      asked_.store(one_awake, std::memory_order_relaxed);  // again after a release stopped standing back
      asked = true;
      this->saw(lock_event::asked);
    }
  } while (waited < this->stay_awake);
  if (asked) {
    asked_.store(no_one, std::memory_order_relaxed);
  }
  return taken;
}

template <class Policy>
typename basic_handle_lock<Policy>::sleep_end basic_handle_lock<Policy>::sleep(std::chrono::milliseconds longest) {
  std::unique_lock<std::mutex> lock(sleep_mutex_);
  // Counted, then the lock looked at again; a release does it the other way
  // round (wake_if_all_sleep()). Both change `asleep_`, one after the other:
  // either the release finds this waiter counted and wakes it, or this
  // waiter comes second and finds the lock free.
  asleep_.fetch_add(1);
  sleep_end end = sleep_end::not_begun;
  if (held_.load() != 0) {
    this->saw(lock_event::sleeps);
    if (wake_.wait_for(lock, longest, [this] { return woken_ != 0; })) {
      --woken_;  // the release took one off `asleep_`
      return sleep_end::woken;
    }
    end = sleep_end::slept_out;
  }
  // Still counted: a release that takes a sleeper off `asleep_` gives a
  // wake-up for it, and this waiter took none.
  asleep_.fetch_sub(1);
  return end;
}

template <class Policy>
bool basic_handle_lock<Policy>::wake_if_all_sleep() noexcept {
  const std::uint32_t asleep = asleep_.fetch_add(0);  // ordered with sleep()'s
  if (asleep == 0 || waiting_.load() > asleep) {
    // A waiter that is awake takes the lock by itself, and its own release
    // wakes the next. Waking one all the same would cost a system call at
    // every release until it runs.
    return false;
  }
  {
    const std::lock_guard<std::mutex> lock(sleep_mutex_);
    if (asleep_.load() == 0) {
      return false;
    }
    asleep_.fetch_sub(1);  // counts as awake from here on
    ++woken_;
  }
  wake_.notify_one();
  return true;
}

template <class Policy>
void basic_handle_lock<Policy>::let_in() noexcept {
  const bool woke = wake_if_all_sleep();
  const std::uint32_t asked = asked_.load(std::memory_order_relaxed);
  if (asked == no_one || (asked == one_asleep && !woke)) {
    return;
  }
  this->saw(lock_event::gives_way);
  const auto since = std::chrono::steady_clock::now();
  while (held_.load(std::memory_order_relaxed) == 0 && asked_.load(std::memory_order_relaxed) != no_one) {
    const auto stood = std::chrono::steady_clock::now() - since;
    if (stood >= (asked == one_asleep ? this->stand_back_woken : this->stand_back)) {
      asked_.store(no_one, std::memory_order_relaxed);  // it does not run now; it asks again when it does
      this->saw(lock_event::gave_up_way);
      return;
    }
    if (stood >= this->stand_back) {
      std::this_thread::yield();  // the woken thread may need this CPU
    } else {
      relax();
    }
  }
}

}  // namespace blfx::detail::cabi

#endif
