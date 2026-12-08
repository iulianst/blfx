// The sinks create_file_sink() made that are still alive (internal), so
// that writer::create(std::unique_ptr<byte_sink>) can tell one of blfx's
// own file sinks from a caller's sink without RTTI: a dynamic_cast on a
// caller's sink built without RTTI would be undefined. writer::create(path)
// knows its file already and never looks here.
//
// The registry is one per copy of blfx in the process, made on first use and
// never destroyed, so a sink or writer with static storage duration still
// finds it while static objects are destroyed. Each entry is a hook inside
// the sink itself (an intrusive doubly linked list), so inserting and
// erasing only move pointers and cannot fail, and nothing is allocated under
// the lock. The lock is a spin lock on a std::atomic_flag, which cannot
// throw (a sink's destructor erases its entry). A lookup scans the live
// create_file_sink() sinks.
//
// Like every lock, it is not fork-safe: a child forked while another thread
// holds it spins forever on its first registry call.
#ifndef BLFX_SRC_IO_FILE_SINK_REGISTRY_HPP
#define BLFX_SRC_IO_FILE_SINK_REGISTRY_HPP

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace blfx {
class byte_sink;
}

namespace blfx::detail {

class closing_sink;
class file_sink_registry;

// A sink's entry. It must not move while linked, so neither it nor a sink
// holding one can be copied or moved.
class file_sink_hook {
public:
  file_sink_hook() noexcept = default;
  file_sink_hook(const file_sink_hook&) = delete;
  file_sink_hook& operator=(const file_sink_hook&) = delete;
  file_sink_hook(file_sink_hook&&) = delete;
  file_sink_hook& operator=(file_sink_hook&&) = delete;
  ~file_sink_hook() = default;

  // Whether it is in the registry: its sink's destructor erases it then.
  [[nodiscard]] bool registered() const noexcept { return owner_ != nullptr; }
  // Erases it from the registry it is in; nothing when it is in none.
  void unregister() noexcept;

private:
  friend class file_sink_registry;
  file_sink_registry* owner_ = nullptr;
  file_sink_hook* prev_ = nullptr;
  file_sink_hook* next_ = nullptr;
  closing_sink* sink_ = nullptr;
};

static_assert(!std::is_copy_constructible_v<file_sink_hook> && !std::is_copy_assignable_v<file_sink_hook> &&
              !std::is_move_constructible_v<file_sink_hook> && !std::is_move_assignable_v<file_sink_hook>);

class file_sink_registry {
public:
  // The process's registry (this copy of blfx's), made on the first call,
  // which may throw std::bad_alloc, and never destroyed.
  static file_sink_registry& get();

  file_sink_registry(const file_sink_registry&) = delete;
  file_sink_registry& operator=(const file_sink_registry&) = delete;

  // Links `hook`, which lives in `sink` and must not be registered yet;
  // `sink` is found by its byte_sink address from then on.
  void insert(file_sink_hook& hook, closing_sink& sink) noexcept;
  // Unlinks `hook`, which must be registered here.
  void erase(file_sink_hook& hook) noexcept;
  // The registered sink whose byte_sink address is `sink`, else null.
  [[nodiscard]] closing_sink* find(const byte_sink* sink) noexcept;

  // For tests: the number of registered sinks, and whether `sink` is one.
  [[nodiscard]] std::size_t size() noexcept;
  [[nodiscard]] bool contains(const byte_sink* sink) noexcept { return find(sink) != nullptr; }

private:
  file_sink_registry() noexcept = default;
  void lock() noexcept;
  void unlock() noexcept;

  std::atomic_flag lock_;  // clear (C++20 value-initialises it)
  file_sink_hook* head_ = nullptr;
  std::size_t count_ = 0;
};

// For tests: the operating-system syncs (fsync, FlushFileBuffers) blfx's file
// sinks have made in this process, counted as each sync is started.
void count_file_sink_sync() noexcept;
[[nodiscard]] std::uint64_t file_sink_syncs() noexcept;

// For tests: a function every file sink's constructor calls last, when one
// is set (set it while no file sink is being made on another thread).
using file_sink_constructed_hook = void (*)() noexcept;
void set_file_sink_constructed_hook(file_sink_constructed_hook hook) noexcept;
void run_file_sink_constructed_hook() noexcept;

}  // namespace blfx::detail

#endif
