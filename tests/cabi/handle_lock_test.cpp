// The lock of one handle of the C interface, by itself (internal API: a
// static blfx only; src/cabi/handle_lock.hpp, docs/format-notes.md §18).
#include "cabi/handle_lock.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

namespace {

using blfx::detail::cabi::handle_lock;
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

// Waiters that sleep are woken by the release, each by the one before it:
// they do not sit out the bound of their sleep, which has grown to 128 ms by
// then. Judged by the median round, since a busy machine delays some.
TEST(CabiHandleLock, ReleaseWakesSleepers) {
  constexpr int waiters = 3;
  std::vector<steady::duration> late;
  for (int round = 0; round < 7; ++round) {
    handle_lock lock;
    std::atomic<int> through{0};
    lock.lock();
    std::vector<std::thread> pool;
    for (int i = 0; i < waiters; ++i) {
      pool.emplace_back([&] {
        const std::lock_guard held(lock);
        ++through;
      });
    }
    while (lock.waiting() != waiters) {
      std::this_thread::yield();
    }
    std::this_thread::sleep_for(140ms);  // asleep: 1 + 2 + ... + 64 ms and into the next
    EXPECT_EQ(through.load(), 0);
    const auto released = steady::now();
    lock.unlock();
    for (std::thread& t : pool) {
      t.join();
    }
    late.push_back(steady::now() - released);
    EXPECT_EQ(through.load(), waiters);
  }
  std::ranges::sort(late);
  EXPECT_LT(late[late.size() / 2], 20ms);
}

// A release gives the lock to a waiter that has waited for a while: the
// thread that released it finds it taken when it comes back at once, as a
// thread that calls without a pause does. Most rounds, since a busy machine
// keeps some waiters from running.
TEST(CabiHandleLock, ReleaseStandsBackForAWaiter) {
  if (std::thread::hardware_concurrency() < 2) {
    GTEST_SKIP() << "needs two CPUs";
  }
  constexpr int rounds = 200;
  int given = 0;
  for (int i = 0; i < rounds; ++i) {
    handle_lock lock;
    std::atomic<bool> leave{false};
    lock.lock();
    std::thread waiter([&] {
      const std::lock_guard held(lock);
      while (!leave.load()) {
        std::this_thread::yield();
      }
    });
    while (lock.waiting() == 0) {
      std::this_thread::yield();
    }
    busy_for(20us);  // it has asked by now, in a slow build too, and is still awake
    lock.unlock();
    if (lock.try_lock()) {
      lock.unlock();
    } else {
      ++given;
    }
    leave = true;
    waiter.join();
  }
  EXPECT_GE(given, rounds / 2);
}

// How often a thread that uses the lock without a pause, each time for
// `use` or up to half as long again, gets it again while another waits for it: the median of `waits`
// waits, since a busy machine keeps some waiters from running.
std::uint64_t uses_passed(steady::duration use, int waits) {
  handle_lock lock;
  std::atomic<bool> stop{false};
  std::atomic<std::uint64_t> uses{0};
  std::thread busy([&] {
    while (!stop.load(std::memory_order_relaxed)) {
      const std::lock_guard held(lock);
      const std::uint64_t n = uses.fetch_add(1, std::memory_order_relaxed);
      if (use != steady::duration::zero()) {
        busy_for(use + use * static_cast<int>(n * 7 % 17) / 32);  // never in step with a waiter's own times
      }
    }
  });
  while (uses.load() == 0) {
    std::this_thread::yield();
  }
  std::vector<std::uint64_t> passed;
  for (int i = 0; i < waits; ++i) {
    busy_for(20us);
    const std::uint64_t before = uses.load();
    const std::lock_guard held(lock);
    passed.push_back(uses.load() - before);
  }
  stop = true;
  busy.join();
  std::ranges::sort(passed);
  return passed[passed.size() / 2];
}

// A waiter gets in between two uses of a thread that makes no pause: awake,
// beside uses so short that it sees none of them end, and beside longer
// ones; and asleep, beside uses so long that it slept meanwhile, whose
// thread has the lock again long before a woken waiter runs. After a few
// uses, not after as many as fit into a wake-up, or hundreds.
TEST(CabiHandleLock, WaiterGetsInBesideABusyThread) {
  if (std::thread::hardware_concurrency() < 2) {
    GTEST_SKIP() << "needs two CPUs";
  }
  // The best of three: other work on the machine can only make it more.
  const auto best = [](steady::duration use, int waits) {
    return std::min({uses_passed(use, waits), uses_passed(use, waits), uses_passed(use, waits)});
  };
  EXPECT_LE(best(steady::duration::zero(), 501), 100u);
  EXPECT_LE(best(15us, 101), 3u);
  EXPECT_LE(best(60us, 101), 3u);
  EXPECT_LE(best(1ms, 9), 3u);
}

}  // namespace
