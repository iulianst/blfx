// The C interface's handle registry (docs/format-notes.md §18).
#include "handles.hpp"

#include <utility>

namespace blfx::detail::cabi {

namespace {

// The tag in bits 52-62 of a 64-bit handle value, bit 63 clear: every value
// is positive as a signed 64-bit integer (a caller keeping a handle in an
// intptr_t, or testing it with < 0, sees a valid value). Any non-zero tag
// keeps every value non-zero; the low 4 bits are always zero, so no value
// is all ones either.
constexpr std::uint64_t tag64 = std::uint64_t{0x51F} << 52;
static_assert((tag64 >> 63) == 0, "bit 63 of a handle value stays clear");

static_assert(handle_registry::default_last_count >= 1);
static_assert(sizeof(handle_entry) <= 1024, "what a closed handle leaves behind (docs/format-notes.md §18)");

}  // namespace

handle_registry::handle_registry(std::uint64_t last_count)
    : last_count_(last_count < default_last_count ? last_count : default_last_count) {}

std::uintptr_t handle_registry::value_of(std::uint64_t count) noexcept {
  if constexpr (sizeof(std::uintptr_t) >= 8) {
    // count < 2^48, so count << 4 stays below the tag's bits.
    return static_cast<std::uintptr_t>(tag64 | (count << 4));
  } else {
    return static_cast<std::uintptr_t>(count);  // 1 .. 0xFFFFFFFE
  }
}

std::optional<std::uintptr_t> handle_registry::take_value() {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (next_count_ > last_count_) {
    return std::nullopt;  // used up: never wraps to a value handed out before
  }
  return value_of(next_count_++);
}

handle_entry& handle_registry::take_entry() {
  // An entry a call still waits on (for a handle closed since) is passed
  // over: that call must not wait for the new handle's calls. The call
  // counts itself before it looks at `handle`, and `handle` was cleared
  // before this look at the count, both in one total order (seq_cst), so
  // either the count is seen here or the call sees that its handle is gone.
  for (std::size_t i = free_.size(); i-- > 0;) {
    handle_entry* const entry = free_[i];
    if (entry->waiting.load() == 0) {
      free_[i] = free_.back();
      free_.pop_back();
      return *entry;
    }
  }
  if (free_.capacity() <= made_.size()) {
    free_.reserve(2 * made_.size() + 8);
  }
  made_.push_back(std::make_unique<handle_entry>());
  return *made_.back();
}

handle_entry& handle_registry::reserve(std::uintptr_t value) {
  const std::lock_guard<std::mutex> lock(mutex_);
  const auto node = entries_.emplace(value, nullptr).first;
  try {
    node->second = &take_entry();
  } catch (...) {
    entries_.erase(node);
    throw;
  }
  return *node->second;
}

bool handle_registry::commit(std::uintptr_t value) noexcept {
  const std::lock_guard<std::mutex> lock(mutex_);
  const auto it = entries_.find(value);
  if (it == entries_.end() || it->second->handle.load(std::memory_order_relaxed) == value) {
    return false;
  }
  it->second->handle.store(value);  // what the open put in the entry is seen by whoever sees this
  std::atomic<handle_entry*>& place = table_[place_of(value)];
  if (place.load(std::memory_order_relaxed) == nullptr) {
    place.store(it->second, std::memory_order_release);
  }
  return true;
}

void handle_registry::release(std::uintptr_t value) noexcept {
  handle_entry* entry = nullptr;
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    const auto it = entries_.find(value);
    if (it == entries_.end() || it->second->handle.load(std::memory_order_relaxed) == value) {
      return;
    }
    entry = it->second;
    entries_.erase(it);
  }
  entry->clear();
  recycle(*entry);
}

handle_entry* handle_registry::find_in_map(std::uintptr_t value) const {
  const std::lock_guard<std::mutex> lock(mutex_);
  const auto it = entries_.find(value);
  if (it == entries_.end() || it->second->handle.load(std::memory_order_relaxed) != value) {
    return nullptr;  // null for a reserved value too
  }
  std::atomic<handle_entry*>& place = table_[place_of(value)];
  if (place.load(std::memory_order_relaxed) == nullptr) {
    place.store(it->second, std::memory_order_release);
  }
  return it->second;
}

handle_entry* handle_registry::remove(const void* handle) {
  const auto value = reinterpret_cast<std::uintptr_t>(handle);
  const std::lock_guard<std::mutex> lock(mutex_);
  const auto it = entries_.find(value);
  if (it == entries_.end() || it->second->handle.load(std::memory_order_relaxed) != value) {
    return nullptr;  // names nothing; a reservation stays for its commit
  }
  handle_entry* const entry = it->second;
  entries_.erase(it);
  std::atomic<handle_entry*>& place = table_[place_of(value)];
  if (place.load(std::memory_order_relaxed) == entry) {
    place.store(nullptr, std::memory_order_relaxed);
  }
  entry->handle.store(0);  // seq_cst: take_entry()
  return entry;
}

void handle_registry::recycle(handle_entry& entry) noexcept {
  const std::lock_guard<std::mutex> lock(mutex_);
  free_.push_back(&entry);  // room was made when the entry was
}

bool handle_entry::wait_for(std::uintptr_t value) {
  // Counted first, then looked at again (take_entry()): while the entry
  // stands for `value` and this call is counted, it is not given to another
  // handle, so the lock waited for is that of a call on this handle (or of
  // its close, or one held for the moment another late call takes to see
  // that its handle is gone).
  struct counted {
    std::atomic<std::uint32_t>& count;
    explicit counted(std::atomic<std::uint32_t>& c) noexcept : count(c) { count.fetch_add(1); }
    counted(const counted&) = delete;
    counted& operator=(const counted&) = delete;
    ~counted() { count.fetch_sub(1); }
  } const here(waiting);
  if (handle.load() != value) {
    return false;
  }
  mutex.lock();
  return true;
}

void handle_entry::clear() noexcept {
  // The read state goes before the reader: no held view outlives the reader
  // it points into.
  reading.reset();
  read.reset();
  write.reset();
  own_attributes.clear();
  callback = nullptr;
}

handle_registry& make_process_registry() {
  // Deliberately never destroyed: a static registry's destructor would
  // destroy open writers (closing their files) at process exit or library
  // unload, where file I/O and zlib must not run.
  static handle_registry* const instance = new handle_registry();
  process_registry.store(instance, std::memory_order_release);
  return *instance;
}

}  // namespace blfx::detail::cabi
