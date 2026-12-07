// The replaced global operator new of the allocation tests (counting_new.hpp).
#include "counting_new.hpp"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <new>

namespace {

constexpr int fill_byte = 0xA5;

std::atomic<bool> recording{false};
std::atomic<std::size_t> largest{0};
std::atomic<std::uint64_t> count{0};
std::atomic<std::int64_t> live{0};
std::atomic<std::uint64_t> total{0};
std::atomic<std::uint64_t> array_count{0};
std::atomic<std::int64_t> array_live{0};
std::atomic<std::uint64_t> array_total{0};

std::atomic<int> allocations_before_failure{-1};
std::atomic<int> failures{0};
std::atomic<int> nothrow_failures{0};
std::atomic<std::size_t> exempt_size{0};
std::atomic<std::uint64_t> exempt_hits_other_forms{0};

// The operator new a request came through: the plain (throwing, scalar)
// form, the one std::allocator and MSVC's proxy use; an array form; or the
// scalar nothrow form, the one blfx's zlib allocator uses.
enum class form { plain, array, nothrow };

void* allocate(std::size_t n, form f) {
  const std::size_t exempt = exempt_size.load();
  const bool exempt_hit = exempt != 0 && n == exempt;
  if (exempt_hit && f != form::plain) {
    exempt_hits_other_forms.fetch_add(1);
  }
  const int before = exempt_hit ? -1 : allocations_before_failure.load();
  if (before == 0) {
    allocations_before_failure.store(-1);
    failures.fetch_add(1);
    if (f == form::nothrow) {
      nothrow_failures.fetch_add(1);
    }
    throw std::bad_alloc();
  }
  if (before > 0) {
    allocations_before_failure.store(before - 1);
  }
  void* const p = std::malloc(n == 0 ? 1 : n);
  if (p == nullptr) {
    throw std::bad_alloc();
  }
  // Never zero: a byte blfx hands out without writing it reads 0xA5, so a
  // test can tell it from a byte blfx zeroed.
  std::memset(p, fill_byte, n);
  if (recording.load()) {
    count.fetch_add(1);
    live.fetch_add(1);
    total.fetch_add(n);
    if (f == form::array) {
      array_count.fetch_add(1);
      array_live.fetch_add(1);
      array_total.fetch_add(n);
    }
    std::size_t seen = largest.load();
    while (n > seen && !largest.compare_exchange_weak(seen, n)) {
    }
  }
  return p;
}

void deallocate(void* p, bool array) noexcept {
  if (p != nullptr && recording.load()) {
    live.fetch_sub(1);
    if (array) {
      array_live.fetch_sub(1);
    }
  }
  std::free(p);
}

}  // namespace

namespace blfx::test::counting_new {

void reset() noexcept {
  recording.store(false);
  largest.store(0);
  count.store(0);
  live.store(0);
  total.store(0);
  array_count.store(0);
  array_live.store(0);
  array_total.store(0);
  recording.store(true);
}

stats snapshot() noexcept {
  recording.store(false);
  return stats{largest.load(),     count.load(),      live.load(),       total.load(),
               array_count.load(), array_live.load(), array_total.load()};
}

void fail_after(int n) noexcept { allocations_before_failure.store(n); }

int injected_failures() noexcept { return failures.load(); }

int injected_nothrow_failures() noexcept { return nothrow_failures.load(); }

void never_fail_size(std::size_t n) noexcept {
  exempt_size.store(n);
  exempt_hits_other_forms.store(0);
}

std::uint64_t exempt_hits_outside_plain_new() noexcept { return exempt_hits_other_forms.load(); }

}  // namespace blfx::test::counting_new

void* operator new(std::size_t n) { return allocate(n, form::plain); }
void* operator new[](std::size_t n) { return allocate(n, form::array); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
  try {
    return allocate(n, form::nothrow);
  } catch (...) {
    return nullptr;
  }
}
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept {
  try {
    return allocate(n, form::array);
  } catch (...) {
    return nullptr;
  }
}
void operator delete(void* p) noexcept { deallocate(p, false); }
void operator delete[](void* p) noexcept { deallocate(p, true); }
void operator delete(void* p, std::size_t) noexcept { deallocate(p, false); }
void operator delete[](void* p, std::size_t) noexcept { deallocate(p, true); }
void operator delete(void* p, const std::nothrow_t&) noexcept { deallocate(p, false); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { deallocate(p, true); }
