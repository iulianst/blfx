// The registry of create_file_sink() sinks (file_sink_registry.hpp).
#include "file_sink_registry.hpp"

#include "closing_sink.hpp"

#include <thread>

namespace blfx::detail {

namespace {

std::atomic<std::uint64_t> syncs{0};
std::atomic<file_sink_constructed_hook> constructed_hook{nullptr};

}  // namespace

file_sink_registry& file_sink_registry::get() {
  // Deliberately never destroyed, as the C interface's handle registry: a
  // sink or writer with static storage duration may be destroyed after any
  // static registry would be, and would then erase from or look up in a
  // destroyed list.
  static file_sink_registry* const instance = new file_sink_registry();
  return *instance;
}

// Acquire on taking it and release on dropping it, so each holder sees the
// list as the previous holder left it. A thread that fails 64 times in a row
// yields before trying again.
void file_sink_registry::lock() noexcept {
  unsigned spins = 0;
  while (lock_.test_and_set(std::memory_order_acquire)) {
    if (++spins == 64) {
      spins = 0;
      std::this_thread::yield();
    }
  }
}

void file_sink_registry::unlock() noexcept { lock_.clear(std::memory_order_release); }

void file_sink_registry::insert(file_sink_hook& hook, closing_sink& sink) noexcept {
  lock();
  hook.owner_ = this;
  hook.sink_ = &sink;
  hook.prev_ = nullptr;
  hook.next_ = head_;
  if (head_ != nullptr) {
    head_->prev_ = &hook;
  }
  head_ = &hook;
  ++count_;
  unlock();
}

void file_sink_registry::erase(file_sink_hook& hook) noexcept {
  lock();
  if (hook.prev_ != nullptr) {
    hook.prev_->next_ = hook.next_;
  } else {
    head_ = hook.next_;
  }
  if (hook.next_ != nullptr) {
    hook.next_->prev_ = hook.prev_;
  }
  --count_;
  hook.owner_ = nullptr;
  hook.sink_ = nullptr;
  hook.prev_ = nullptr;
  hook.next_ = nullptr;
  unlock();
}

closing_sink* file_sink_registry::find(const byte_sink* sink) noexcept {
  if (sink == nullptr) {
    return nullptr;
  }
  closing_sink* found = nullptr;
  lock();
  for (const file_sink_hook* h = head_; h != nullptr; h = h->next_) {
    // The key: the entry's sink as the byte_sink a writer is given (a
    // derived-to-base conversion, no RTTI).
    if (static_cast<const byte_sink*>(h->sink_) == sink) {
      found = h->sink_;
      break;
    }
  }
  unlock();
  return found;
}

std::size_t file_sink_registry::size() noexcept {
  lock();
  const std::size_t n = count_;
  unlock();
  return n;
}

void file_sink_hook::unregister() noexcept {
  if (owner_ != nullptr) {
    owner_->erase(*this);
  }
}

void count_file_sink_sync() noexcept { syncs.fetch_add(1, std::memory_order_relaxed); }

std::uint64_t file_sink_syncs() noexcept { return syncs.load(std::memory_order_relaxed); }

void set_file_sink_constructed_hook(file_sink_constructed_hook hook) noexcept {
  constructed_hook.store(hook, std::memory_order_relaxed);
}

void run_file_sink_constructed_hook() noexcept {
  if (const auto hook = constructed_hook.load(std::memory_order_relaxed); hook != nullptr) {
    hook();
  }
}

}  // namespace blfx::detail
