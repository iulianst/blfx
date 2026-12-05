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

void handle_registry::reserve(std::uintptr_t value) {
  const std::lock_guard<std::mutex> lock(mutex_);
  entries_.emplace(value, nullptr);  // the map's node: the allocation
}

bool handle_registry::commit(std::uintptr_t value, std::shared_ptr<handle_entry> entry) noexcept {
  const std::lock_guard<std::mutex> lock(mutex_);
  const auto it = entries_.find(value);
  if (it == entries_.end() || it->second != nullptr) {
    return false;
  }
  it->second = std::move(entry);  // into the reserved node: no allocation
  return true;
}

void handle_registry::release(std::uintptr_t value) noexcept {
  const std::lock_guard<std::mutex> lock(mutex_);
  const auto it = entries_.find(value);
  if (it != entries_.end() && it->second == nullptr) {
    entries_.erase(it);
  }
}

std::shared_ptr<handle_entry> handle_registry::find(const void* handle) const {
  const auto value = reinterpret_cast<std::uintptr_t>(handle);
  const std::lock_guard<std::mutex> lock(mutex_);
  const auto it = entries_.find(value);
  return it == entries_.end() ? nullptr : it->second;  // null for a reserved value too
}

std::shared_ptr<handle_entry> handle_registry::remove(const void* handle) {
  const auto value = reinterpret_cast<std::uintptr_t>(handle);
  const std::lock_guard<std::mutex> lock(mutex_);
  const auto it = entries_.find(value);
  if (it == entries_.end() || it->second == nullptr) {
    return nullptr;  // names nothing; a reservation stays for its commit
  }
  auto entry = std::move(it->second);
  entries_.erase(it);
  return entry;
}

handle_registry& registry() {
  // Deliberately never destroyed: a static registry's destructor would
  // destroy open writers (closing their files) at process exit or library
  // unload, where file I/O and zlib must not run.
  static handle_registry* const instance = new handle_registry();
  return *instance;
}

}  // namespace blfx::detail::cabi
