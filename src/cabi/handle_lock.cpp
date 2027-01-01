// Waiting for a handle's lock (handle_lock.hpp).
#include "handle_lock.hpp"

#include <algorithm>
#include <thread>

#if defined(_MSC_VER)
#include <intrin.h>
#endif

namespace blfx::detail::cabi {

namespace {

using std::chrono::microseconds;
using std::chrono::milliseconds;
using std::chrono::nanoseconds;
using std::chrono::steady_clock;

// How long a waiter stays awake before it sleeps: longer than a call that
// only works in memory takes.
constexpr nanoseconds stay_awake = microseconds{40};
// How long a waiter looks at the lock before it asks for it: longer than
// most calls, so that threads that share a handle do not pass it on at every
// call.
constexpr nanoseconds ask_after = microseconds{1};
// The most pauses between two looks before that (a pause is 10 to 50 ns).
constexpr std::uint32_t most_pauses = 16;
// How long a release stands back for a waiter that asked. One that is awake
// sees the free lock on another CPU and takes it many times over in that
// time; one that sleeps has to be woken first.
constexpr nanoseconds stand_back = microseconds{2};
constexpr nanoseconds stand_back_woken = microseconds{200};
// The bound of a sleep, doubled at every sleep.
constexpr milliseconds first_sleep{1};
constexpr milliseconds longest_sleep{128};

// Tells the CPU that this is a waiting loop.
void relax() noexcept {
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

}  // namespace

void handle_lock::wait() {
  milliseconds asleep = first_sleep;
  bool woken = false;
  bool came_late = false;  // once woken, without getting it
  while (!take_awake(woken)) {
    came_late = came_late || woken;
    if (came_late) {
      asked_.store(one_asleep, std::memory_order_relaxed);
    }
    woken = sleep(asleep);
    asleep = std::min(2 * asleep, longest_sleep);
  }
}

// Takes the lock if it is seen free within `stay_awake`. Gives up at once
// when another waiter is awake, unless this one was `woken` to be the one.
bool handle_lock::take_awake(bool woken) noexcept {
  const auto since = steady_clock::now();
  bool taken = false;
  bool asked = woken;  // it may have asked before it slept
  std::uint32_t pauses = 1;
  nanoseconds waited{0};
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
    waited = steady_clock::now() - since;
    if (waited >= ask_after && asked_.load(std::memory_order_relaxed) != one_awake) {
      asked_.store(one_awake, std::memory_order_relaxed);  // again after a release stopped standing back
      asked = true;
    }
  } while (waited < stay_awake);
  if (asked) {
    asked_.store(no_one, std::memory_order_relaxed);
  }
  return taken;
}

// True when a release woke it, false when `longest` ended or the lock was
// free already.
bool handle_lock::sleep(milliseconds longest) {
  std::unique_lock<std::mutex> lock(sleep_mutex_);
  // Counted, then the lock looked at again; a release does it the other way
  // round (wake_if_all_sleep()). Both change `asleep_`, one after the other:
  // either the release finds this waiter counted and wakes it, or this
  // waiter comes second and finds the lock free.
  asleep_.fetch_add(1);
  if (held_.load() != 0 && wake_.wait_for(lock, longest, [this] { return woken_ != 0; })) {
    --woken_;  // the release took one off `asleep_`
    return true;
  }
  // Still counted: a release that takes a sleeper off `asleep_` gives a
  // wake-up for it, and this waiter took none.
  asleep_.fetch_sub(1);
  return false;
}

bool handle_lock::wake_if_all_sleep() noexcept {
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

void handle_lock::let_in() noexcept {
  const bool woke = wake_if_all_sleep();
  const std::uint32_t asked = asked_.load(std::memory_order_relaxed);
  if (asked == no_one || (asked == one_asleep && !woke)) {
    return;
  }
  const auto since = steady_clock::now();
  while (held_.load(std::memory_order_relaxed) == 0 && asked_.load(std::memory_order_relaxed) != no_one) {
    const auto stood = steady_clock::now() - since;
    if (stood >= (asked == one_asleep ? stand_back_woken : stand_back)) {
      asked_.store(no_one, std::memory_order_relaxed);  // it does not run now; it asks again when it does
      return;
    }
    if (stood >= stand_back) {
      std::this_thread::yield();  // the woken thread may need this CPU
    } else {
      relax();
    }
  }
}

}  // namespace blfx::detail::cabi
