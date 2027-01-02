#include "read_blocks.hpp"

#include "../internal_error.hpp"

#include <blfx/config.hpp>

#include <algorithm>
#include <bit>
#include <tuple>
#include <utility>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(__ELF__)
// Defined by AddressSanitizer's runtime, and by nothing else: null in a
// process without it.
extern "C" [[gnu::weak]] void __asan_init();
#endif

namespace blfx::detail::cabi {

// Blocks come from operator new[], whose alignment puts each part, at a
// multiple of 8 from the block's start, at an address aligned for wchar_t.
static_assert(__STDCPP_DEFAULT_NEW_ALIGNMENT__ >= 8);

namespace {

bool memory_checker_runs() noexcept {
#if defined(_WIN32)
  for (const wchar_t* const name :
       {L"clang_rt.asan_dynamic-x86_64.dll", L"clang_rt.asan_dbg_dynamic-x86_64.dll",
        L"clang_rt.asan_dynamic-i386.dll", L"clang_rt.asan_dbg_dynamic-i386.dll",
        L"clang_rt.asan_dynamic-aarch64.dll", L"clang_rt.asan_dbg_dynamic-aarch64.dll",
        L"libclang_rt.asan_dynamic-x86_64.dll", L"libclang_rt.asan_dynamic-i386.dll",
        L"libclang_rt.asan_dynamic-aarch64.dll", L"verifier.dll"}) {
    if (GetModuleHandleW(name) != nullptr) {
      return true;
    }
  }
  return false;
#elif defined(__ELF__)
  return &__asan_init != nullptr;
#else
  return false;
#endif
}

}  // namespace

bool keeps_freed_blocks() noexcept {
  static const bool keeps = BLFX_DEBUG_VIEWS == 0 && !memory_checker_runs();
  return keeps;
}

read_block read_blocks::take(std::size_t size) {
  const bool few = held() < few_held;
  std::size_t capacity = size;
  if (kept_.bytes) {
    if (kept_.capacity >= size && (few || kept_.capacity / 2 <= size)) {
      return {std::move(kept_.bytes), std::exchange(kept_.capacity, 0)};
    }
    if (few && size <= largest_kept) {
      // The caller frees its reads, and this one is larger than the last:
      // some room more, so that sizes that go up and down soon all fit.
      capacity = std::min(std::bit_ceil(size), largest_kept);
    }
  }
  return {std::make_unique_for_overwrite<std::byte[]>(capacity), capacity};
}

void read_blocks::hold(read_block& block) {
  if (latest_.bytes) {
    // Its entry is in the table before the block goes into it: an insert
    // that throws may destroy the entry it was given, and the caller still
    // uses the block.
    const auto key = reinterpret_cast<std::uintptr_t>(latest_.bytes.get());
    table::iterator at;
    bool inserted = false;
    if (spare_entry_) {
      spare_entry_.key() = key;
      auto placed = others_.insert(std::move(spare_entry_));
      at = placed.position;
      inserted = placed.inserted;
    } else {
      std::tie(at, inserted) = others_.try_emplace(key);
    }
    if (!inserted) {
      internal_error("a held block's address was handed out again");
    }
    at->second = std::move(latest_);
  }
  latest_ = std::move(block);
}

bool read_blocks::release(const void* address) noexcept {
  if (address == nullptr) {
    return false;
  }
  if (address == latest_.bytes.get()) {
    retire(std::move(latest_));
    return true;
  }
  if (others_.empty()) {
    return false;
  }
  const auto found = others_.find(reinterpret_cast<std::uintptr_t>(address));
  if (found == others_.end()) {
    return false;
  }
  retire(std::move(found->second));
  spare_entry_ = others_.extract(found);
  return true;
}

// Keeps a released block, in the place of the one kept before, or frees it.
void read_blocks::retire(read_block&& block) noexcept {
  read_block released = std::move(block);
  if (keep_freed_ && released.capacity <= largest_kept) {
    kept_ = std::move(released);
  }
}

}  // namespace blfx::detail::cabi
