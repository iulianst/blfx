// The lock of one handle of the C interface, by itself (internal API: a
// static blfx only; src/cabi/handle_lock.hpp, docs/format-notes.md §18).
#include "cabi/handle_lock.hpp"
#include "cabi/handle_lock_wait.hpp"

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <type_traits>
#include <vector>

namespace {

using blfx::detail::cabi::basic_handle_lock;
using blfx::detail::cabi::handle_lock;
using blfx::detail::cabi::handle_lock_policy;
using blfx::detail::cabi::lock_event;
using namespace std::chrono_literals;
using steady = std::chrono::steady_clock;

void busy_for(steady::duration d) {
  const auto until = steady::now() + d;
  while (steady::now() < until) {
  }
}

// One holder at a time, and each sees what the one before did: a plain
// counter keeps every step, whether the lock is taken at once, waited for
// awake or waited for asleep (more threads than most machines have, some
// holding it for longer than a waiter stays awake).
TEST(CabiHandleLock, OneHolderAtATime) {
  constexpr int threads = 12;
  constexpr int rounds = 20000;
  handle_lock lock;
  // Guarded by `lock` alone: an atomic here would order the threads too, and
  // hide from ThreadSanitizer a lock that does not.
  std::uint64_t steps = 0;
  std::vector<std::thread> pool;
  for (int t = 0; t < threads; ++t) {
    pool.emplace_back([&, t] {
      for (int i = 0; i < rounds; ++i) {
        if (i % 3 != 0 || !lock.try_lock()) {
          lock.lock();
        }
        ++steps;
        if (i % 5000 == 77 * t) {
          busy_for(100us);
        }
        lock.unlock();
      }
    });
  }
  for (std::thread& t : pool) {
    t.join();
  }
  EXPECT_EQ(steps, std::uint64_t{threads} * rounds);
  EXPECT_EQ(lock.waiting(), 0u);
  ASSERT_TRUE(lock.try_lock());
  EXPECT_FALSE(lock.try_lock());
  lock.unlock();
}

// The lock of these tests: the handles' lock with times a test sets and with
// an account of what its waiters and releases do. A test holds a thread
// where that happened until the other one has done its part, so its outcome
// does not depend on which thread the machine lets run. `patience` only ends
// a test that fails.
constexpr auto patience = 30s;

template <class Done>
bool until(Done done) {
  const auto deadline = steady::now() + patience;
  while (!done()) {
    if (steady::now() >= deadline) {
      return false;
    }
    std::this_thread::yield();
  }
  return true;
}

struct watched_policy {
  std::chrono::nanoseconds stay_awake = handle_lock_policy::stay_awake;
  std::chrono::nanoseconds ask_after = handle_lock_policy::ask_after;
  std::chrono::nanoseconds stand_back = handle_lock_policy::stand_back;
  std::chrono::nanoseconds stand_back_woken = handle_lock_policy::stand_back_woken;
  std::chrono::milliseconds first_sleep = handle_lock_policy::first_sleep;
  std::chrono::milliseconds longest_sleep = handle_lock_policy::longest_sleep;
  std::function<void(lock_event)> then;  // called after the event was counted

  [[nodiscard]] int seen(lock_event event) const { return counts_[static_cast<std::size_t>(event)].load(); }
  void saw(lock_event event) noexcept {
    ++counts_[static_cast<std::size_t>(event)];
    if (then) {
      then(event);
    }
  }
  // Whether anyone asks for `lock`.
  template <class Lock>
  [[nodiscard]] static bool asked_for(const Lock& lock) {
    return lock.asked_.load() != Lock::no_one;
  }

private:
  std::array<std::atomic<int>, 6> counts_{};
};
using watched_lock = basic_handle_lock<watched_policy>;

// The handles' lock has no room for an observer.
static_assert(std::is_empty_v<handle_lock_policy>);

// Waiters that sleep are woken by the release, each by the one before it:
// none of them sits out the bound of its sleep.
TEST(CabiHandleLock, ReleaseWakesSleepers) {
  constexpr int waiters = 3;
  watched_lock lock;
  lock.first_sleep = lock.longest_sleep = patience;
  std::atomic<int> through{0};
  lock.lock();
  std::vector<std::thread> pool;
  for (int i = 0; i < waiters; ++i) {
    pool.emplace_back([&] {
      const std::lock_guard held(lock);
      ++through;
    });
  }
  EXPECT_TRUE(until([&] { return lock.seen(lock_event::sleeps) == waiters; }));
  EXPECT_EQ(through.load(), 0);
  lock.unlock();
  for (std::thread& t : pool) {
    t.join();
  }
  EXPECT_EQ(through.load(), waiters);
  EXPECT_EQ(lock.seen(lock_event::woken), waiters);
  EXPECT_EQ(lock.seen(lock_event::slept_out), 0);
}

// The release after a waiter asked gives it the lock: unlock() returns when
// the waiter has it, so a thread that calls without a pause finds it taken.
// The waiter does not look at the lock again before the release stands back
// (or has returned without doing so).
TEST(CabiHandleLock, ReleaseStandsBackForAWaiterThatAsked) {
  watched_lock lock;
  lock.stay_awake = 2 * patience;
  lock.stand_back = patience;
  std::atomic<bool> leave{false};
  lock.then = [&](lock_event event) {
    if (event == lock_event::asked) {
      until([&] { return lock.seen(lock_event::gives_way) != 0 || leave.load(); });
    }
  };
  lock.lock();
  std::thread waiter([&] {
    const std::lock_guard held(lock);
    until([&] { return leave.load(); });
  });
  EXPECT_TRUE(until([&] { return lock.seen(lock_event::asked) != 0; }));
  lock.unlock();
  const bool free = lock.try_lock();
  EXPECT_FALSE(free) << "the release did not wait for the waiter";
  if (free) {
    lock.unlock();
  }
  EXPECT_EQ(lock.seen(lock_event::gives_way), 1);
  EXPECT_EQ(lock.seen(lock_event::gave_up_way), 0);
  leave = true;
  waiter.join();
}

// A waiter that asked and then does not run holds nobody up for longer than
// the bound, and only once.
TEST(CabiHandleLock, ReleaseStandsBackForABoundedTime) {
  watched_lock lock;
  lock.stay_awake = 2 * patience;
  lock.stand_back = 1ms;
  std::atomic<bool> leave{false};
  lock.then = [&](lock_event event) {
    if (event == lock_event::asked) {
      until([&] { return leave.load(); });
    }
  };
  lock.lock();
  std::thread waiter([&] { const std::lock_guard held(lock); });
  EXPECT_TRUE(until([&] { return lock.seen(lock_event::asked) != 0; }));
  for (int i = 0; i < 2; ++i) {
    lock.unlock();
    const bool free = lock.try_lock();
    EXPECT_TRUE(free);
    if (!free) {
      lock.lock();
    }
  }
  EXPECT_EQ(lock.seen(lock_event::gives_way), 1);
  EXPECT_EQ(lock.seen(lock_event::gave_up_way), 1);
  leave = true;
  lock.unlock();
  waiter.join();
}

// Lets `waiter`, a thread that waits for `lock`, sleep, be woken and come
// too late: on return this thread, which held the lock, holds it again, and
// the waiter has seen nothing of it being free. `lock.then` must call
// `come_late(event)`.
class late_waiter {
public:
  explicit late_waiter(watched_lock& lock) : lock_(lock) {}
  void come_late(lock_event event) {
    if (event == lock_event::woken && lock_.seen(lock_event::woken) == 1) {
      until([&] { return taken_again_.load(); });
    }
  }
  void make_late() {
    EXPECT_TRUE(until([&] { return lock_.seen(lock_event::sleeps) == 1; }));
    lock_.unlock();
    EXPECT_TRUE(until([&] { return lock_.seen(lock_event::woken) == 1; }));
    const bool taken = lock_.try_lock();
    EXPECT_TRUE(taken);
    if (!taken) {
      lock_.lock();
    }
    EXPECT_EQ(lock_.seen(lock_event::gives_way), 0);
    taken_again_ = true;
  }

private:
  watched_lock& lock_;
  std::atomic<bool> taken_again_{false};
};

// A waiter that was woken and came too late has the lock after the next
// release: that one stands back until the waiter it wakes runs.
TEST(CabiHandleLock, ReleaseStandsBackForAWaiterThatCameLate) {
  watched_lock lock;
  lock.ask_after = 2 * patience;  // never while it is awake
  lock.first_sleep = lock.longest_sleep = patience;
  lock.stand_back_woken = patience;
  late_waiter late(lock);
  std::atomic<bool> leave{false};
  lock.then = [&](lock_event event) {
    late.come_late(event);
    if (event == lock_event::woken && lock.seen(lock_event::woken) == 2) {
      until([&] { return lock.seen(lock_event::gives_way) != 0 || leave.load(); });
    }
  };
  lock.lock();
  std::thread waiter([&] {
    const std::lock_guard held(lock);
    until([&] { return leave.load(); });
  });
  late.make_late();
  EXPECT_TRUE(until([&] { return lock.seen(lock_event::sleeps) == 2; }));
  lock.unlock();
  const bool free = lock.try_lock();
  EXPECT_FALSE(free) << "the release did not wait for the waiter it woke";
  if (free) {
    lock.unlock();
  }
  EXPECT_EQ(lock.seen(lock_event::gives_way), 1);
  EXPECT_EQ(lock.seen(lock_event::gave_up_way), 0);
  EXPECT_EQ(lock.seen(lock_event::slept_out), 0);
  leave = true;
  waiter.join();
}

// A waiter that asked before a sleep and has the lock without having been
// woken from it asks no longer.
TEST(CabiHandleLock, WaiterThatSleptOutAsksNoLonger) {
  watched_lock lock;
  lock.ask_after = 2 * patience;
  lock.first_sleep = patience;  // the first sleep
  lock.longest_sleep = 1ms;     // the ones after it
  late_waiter late(lock);
  std::atomic<bool> released{false};
  std::atomic<bool> has_it{false};
  std::atomic<bool> leave{false};
  lock.then = [&](lock_event event) {
    late.come_late(event);
    if (event == lock_event::slept_out) {
      until([&] { return released.load(); });
    }
  };
  lock.lock();
  std::thread waiter([&] {
    const std::lock_guard held(lock);
    has_it = true;
    until([&] { return leave.load(); });
  });
  late.make_late();
  EXPECT_TRUE(until([&] { return lock.seen(lock_event::slept_out) == 1; }));
  EXPECT_TRUE(watched_lock::asked_for(lock));
  lock.unlock();
  released = true;
  EXPECT_TRUE(until([&] { return has_it.load(); }));
  EXPECT_EQ(lock.seen(lock_event::woken), 1);
  EXPECT_FALSE(watched_lock::asked_for(lock));
  leave = true;
  waiter.join();
}

}  // namespace
