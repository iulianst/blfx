// The C interface's handle registry from inside (internal API: a static
// blfx only; docs/format-notes.md §18): a used-up counter fails a create
// instead of wrapping, the handle value form, a reserved value naming
// nothing, a close that comes while a call holds the entry (by hand and
// through the real BLCloseHandle), an entry holding neither a reader nor a
// writer, and the flush flags' effect on the containers and on a failed
// writer, reached through a C handle's own writer (the C interface has no
// object write yet); and an Ex2 or Ex3W create's callback, kept with its
// handle.
#include "cabi/handles.hpp"

#include "blf_builder.hpp"
#include "cabi_files.hpp"
#include "failing_sink.hpp"

#include <blfx/binlog_compat.h>
#include <blfx/object.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <set>
#include <span>
#include <thread>
#include <utility>
#include <vector>

namespace {

using blfx::detail::cabi::handle_entry;
using blfx::detail::cabi::handle_registry;

TEST(CabiHandles, UsedUpCounterFailsInsteadOfWrapping) {
  handle_registry r(3);
  std::set<std::uintptr_t> seen;
  for (int i = 0; i < 3; ++i) {
    const auto v = r.take_value();
    ASSERT_TRUE(v.has_value());
    EXPECT_TRUE(seen.insert(*v).second);
    (void)r.reserve(*v);
    EXPECT_TRUE(r.commit(*v));
  }
  EXPECT_FALSE(r.take_value().has_value());
  // Removing every entry gives no value back.
  for (const std::uintptr_t v : seen) {
    EXPECT_NE(r.remove(reinterpret_cast<const void*>(v)), nullptr);
    EXPECT_EQ(r.remove(reinterpret_cast<const void*>(v)), nullptr);
  }
  EXPECT_FALSE(r.take_value().has_value());
}

TEST(CabiHandles, ValueFormAtTheCounterEnds) {
  const std::uintptr_t all_ones = std::numeric_limits<std::uintptr_t>::max();
  for (const std::uint64_t c : {std::uint64_t{1}, std::uint64_t{2}, handle_registry::default_last_count - 1,
                                handle_registry::default_last_count}) {
    const std::uintptr_t v = handle_registry::value_of(c);
    EXPECT_NE(v, 0u) << c;
    EXPECT_NE(v, all_ones) << c;
    if constexpr (sizeof(std::uintptr_t) >= 8) {
      EXPECT_GT(static_cast<std::intptr_t>(v), 0) << c;  // bit 63 clear
    }
  }
  EXPECT_NE(handle_registry::value_of(1), handle_registry::value_of(2));
  EXPECT_NE(handle_registry::value_of(handle_registry::default_last_count - 1),
            handle_registry::value_of(handle_registry::default_last_count));
  // A registry asked for more than the default stops at the default.
  handle_registry big(std::numeric_limits<std::uint64_t>::max());
  EXPECT_TRUE(big.take_value().has_value());
}

// A reserved value names nothing until it is committed: find and remove do
// not see it (and remove leaves the reservation), and a released one is
// gone; neither commit nor release allocates (the allocation tests check
// that).
TEST(CabiHandles, ReservedValueNamesNothing) {
  handle_registry r(4);
  const auto v = r.take_value();
  ASSERT_TRUE(v.has_value());
  const void* const h = reinterpret_cast<const void*>(*v);
  handle_entry* const entry = &r.reserve(*v);
  EXPECT_EQ(r.find(h), nullptr);
  EXPECT_EQ(r.remove(h), nullptr);
  EXPECT_TRUE(r.commit(*v));  // the reservation survived the remove
  EXPECT_FALSE(r.commit(*v));  // committed already
  r.release(*v);               // no reservation any more: nothing happens
  EXPECT_EQ(r.find(h), entry);
  EXPECT_EQ(r.remove(h), entry);
  EXPECT_EQ(r.find(h), nullptr);

  const auto w = r.take_value();
  ASSERT_TRUE(w.has_value());
  (void)r.reserve(*w);
  r.release(*w);
  EXPECT_FALSE(r.commit(*w));  // released: nothing to commit
  EXPECT_EQ(r.find(reinterpret_cast<const void*>(*w)), nullptr);
  // A value never reserved cannot be committed either.
  const auto u = r.take_value();
  ASSERT_TRUE(u.has_value());
  EXPECT_FALSE(r.commit(*u));
  EXPECT_EQ(r.find(reinterpret_cast<const void*>(*u)), nullptr);
}

// A close that comes while another call already holds the handle's entry
// (it found the entry, and waits for its mutex): the call sees the entry
// closed and fails. Deterministic: this test holds the entry's mutex, lets
// the call find the entry, then closes the handle as BLCloseHandle does
// (removed, writer closed and dropped) before letting go.
TEST(CabiHandles, CloseWhileACallHoldsTheEntry) {
  blfx::test::scratch_dir dir;
  BLHANDLE h = BLCreateFile(blfx::test::narrow(dir / "w.blf").c_str(), 0x40000000u);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  handle_entry* const entry = blfx::detail::cabi::registry().find(h);
  ASSERT_NE(entry, nullptr);
  std::unique_lock<std::mutex> lock(entry->mutex);
  std::atomic<int> result{-1};
  std::thread caller([&] {
    VBLFileStatisticsEx x{};
    x.mStatisticsSize = 136;
    result = BLGetFileStatisticsEx(h, &x);
  });
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
  while (entry->waiting.load() == 0 && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::yield();
  }
  const bool call_waits = entry->waiting.load() != 0;
  handle_entry* const removed = blfx::detail::cabi::registry().remove(h);
  EXPECT_EQ(removed, entry);
  const bool writer_closed = entry->write->close().has_value();
  entry->write.reset();
  lock.unlock();
  caller.join();
  ASSERT_TRUE(call_waits) << "the call never reached the entry";
  EXPECT_TRUE(writer_closed);
  EXPECT_EQ(result.load(), 0);
  EXPECT_EQ(BLCloseHandle(h), 0);
}

// Waits until `done` is set or `deadline` passes, then joins `t`. A thread
// still running at the deadline is stuck (the test would hang on the join):
// the process ends with a message instead.
void join_by(std::thread& t, const std::atomic<bool>& done, std::chrono::steady_clock::time_point deadline,
             const char* name) {
  while (!done.load() && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::yield();
  }
  if (!done.load()) {
    std::fprintf(stderr, "the %s thread did not finish by the deadline\n", name);
    std::fflush(stderr);
    std::_Exit(1);
  }
  t.join();
}

// The real BLCloseHandle against a call already waiting on the entry: the
// statistics call has found the entry and waits for its mutex, the close
// has removed the handle and waits for the lock too. Whichever gets it
// first, the call sees that its handle is gone (0): never a call on a
// dropped writer. Afterwards the entry is without a handle and holds
// neither a reader nor a writer. Each round holds the entry's mutex itself,
// so both threads are waiting before either runs.
TEST(CabiHandles, RealCloseWhileACallWaitsOnTheEntry) {
  for (int round = 0; round < 8; ++round) {
    SCOPED_TRACE(round);
    blfx::test::scratch_dir dir;
    BLHANDLE h = BLCreateFile(blfx::test::narrow(dir / "w.blf").c_str(), 0x40000000u);
    ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
    handle_entry* const entry = blfx::detail::cabi::registry().find(h);
    ASSERT_NE(entry, nullptr);
    std::atomic<int> statistics{-1};
    std::atomic<int> closing{-1};
    std::atomic<bool> statistics_done{false};
    std::atomic<bool> close_done{false};
    std::unique_lock<std::mutex> lock(entry->mutex);
    std::thread caller([&] {
      VBLFileStatisticsEx x{};
      x.mStatisticsSize = 136;
      statistics = BLGetFileStatisticsEx(h, &x);
      statistics_done = true;
    });
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (entry->waiting.load() == 0 && std::chrono::steady_clock::now() < deadline) {
      std::this_thread::yield();
    }
    const bool call_waits = entry->waiting.load() != 0;
    std::thread closer([&] {
      closing = BLCloseHandle(h);
      close_done = true;
    });
    while (blfx::detail::cabi::registry().find(h) != nullptr && std::chrono::steady_clock::now() < deadline) {
      std::this_thread::yield();
    }
    const bool close_removed = blfx::detail::cabi::registry().find(h) == nullptr;
    lock.unlock();
    join_by(caller, statistics_done, deadline, "statistics");
    join_by(closer, close_done, deadline, "close");
    ASSERT_TRUE(call_waits) << "the call never reached the entry";
    ASSERT_TRUE(close_removed) << "the close never removed the handle";
    EXPECT_EQ(closing.load(), 1);
    EXPECT_EQ(statistics.load(), 0);
    {
      const std::lock_guard<std::mutex> g(entry->mutex);
      EXPECT_EQ(entry->handle.load(), 0u);
      EXPECT_FALSE(entry->read.has_value());
      EXPECT_FALSE(entry->write.has_value());
    }
    VBLFileStatisticsEx x{};
    x.mStatisticsSize = 136;
    EXPECT_EQ(BLGetFileStatisticsEx(h, &x), 0);
    EXPECT_EQ(BLCloseHandle(h), 0);
    EXPECT_GE(std::filesystem::file_size(dir / "w.blf"), 144u);  // the close finished the file
  }
}

int statistics_of(BLHANDLE h) {
  VBLFileStatisticsEx x{};
  x.mStatisticsSize = 136;
  return BLGetFileStatisticsEx(h, &x);
}

std::uintptr_t value_of(BLHANDLE h) { return reinterpret_cast<std::uintptr_t>(h); }

// A closed handle's entry stands for the next handle opened. The closed
// value names nothing all the same, and a call with it that found the entry
// before the close is refused without waiting, even while a call on the new
// handle runs.
TEST(CabiHandles, ReusedEntryRefusesTheClosedValue) {
  blfx::test::scratch_dir dir;
  const auto name = blfx::test::narrow(dir / "w.blf");
  BLHANDLE old = BLCreateFile(name.c_str(), 0x40000000u);
  ASSERT_NE(old, BLINVALID_HANDLE_VALUE);
  handle_entry* const entry = blfx::detail::cabi::registry().find(old);
  ASSERT_NE(entry, nullptr);
  ASSERT_EQ(BLCloseHandle(old), 1);
  BLHANDLE h = BLCreateFile(name.c_str(), 0x40000000u);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  ASSERT_NE(h, old);
  ASSERT_EQ(blfx::detail::cabi::registry().find(h), entry);
  EXPECT_EQ(blfx::detail::cabi::registry().find(old), nullptr);
  EXPECT_EQ(statistics_of(old), 0);
  EXPECT_EQ(BLCloseHandle(old), 0);
  EXPECT_FALSE(entry->lock_for(value_of(old)));  // the lock free
  {
    const std::lock_guard<std::mutex> running(entry->mutex);  // a call on `h`
    bool taken = true;
    std::atomic<bool> done{false};
    std::thread late([&] {
      taken = entry->lock_for(value_of(old));
      done = true;
    });
    join_by(late, done, std::chrono::steady_clock::now() + std::chrono::seconds(20), "late");
    EXPECT_FALSE(taken);
  }
  EXPECT_EQ(statistics_of(h), 1);
  EXPECT_EQ(BLCloseHandle(h), 1);
}

// An entry a call still waits on is not given to another handle, which that
// call would then wait for; once the call has gone, it is.
TEST(CabiHandles, EntryWaitedOnIsNotReused) {
  blfx::test::scratch_dir dir;
  const auto name = blfx::test::narrow(dir / "w.blf");
  BLHANDLE old = BLCreateFile(name.c_str(), 0x40000000u);
  ASSERT_NE(old, BLINVALID_HANDLE_VALUE);
  auto& registry = blfx::detail::cabi::registry();
  handle_entry* const entry = registry.find(old);
  ASSERT_NE(entry, nullptr);
  std::unique_lock<std::mutex> lock(entry->mutex);
  std::atomic<int> result{-1};
  std::atomic<bool> done{false};
  std::thread caller([&] {
    result = statistics_of(old);
    done = true;
  });
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
  while (entry->waiting.load() == 0 && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::yield();
  }
  const bool call_waits = entry->waiting.load() != 0;
  // BLCloseHandle's steps, with the lock still held.
  ASSERT_EQ(registry.remove(old), entry);
  entry->clear();
  registry.recycle(*entry);
  BLHANDLE h = BLCreateFile(name.c_str(), 0x40000000u);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  EXPECT_NE(registry.find(h), entry);
  EXPECT_EQ(statistics_of(h), 1);  // not held up by the caller's wait
  lock.unlock();
  join_by(caller, done, deadline, "caller");
  ASSERT_TRUE(call_waits) << "the call never reached the entry";
  EXPECT_EQ(result.load(), 0);
  BLHANDLE next = BLCreateFile(blfx::test::narrow(dir / "n.blf").c_str(), 0x40000000u);
  EXPECT_EQ(registry.find(next), entry);
  EXPECT_EQ(BLCloseHandle(next), 1);
  EXPECT_EQ(BLCloseHandle(h), 1);
}

// More open handles than the registry's table has places: those that share a
// place are all found, before and after the other is closed, and a closed
// one is not.
TEST(CabiHandles, MoreHandlesThanTablePlaces) {
  handle_registry r;
  std::vector<std::pair<const void*, handle_entry*>> open;
  for (int i = 0; i < 600; ++i) {
    const auto v = r.take_value();
    ASSERT_TRUE(v.has_value());
    handle_entry& e = r.reserve(*v);
    ASSERT_TRUE(r.commit(*v));
    open.emplace_back(reinterpret_cast<const void*>(*v), &e);
  }
  std::set<handle_entry*> distinct;
  for (const auto& [h, e] : open) {
    EXPECT_EQ(r.find(h), e);
    distinct.insert(e);
  }
  EXPECT_EQ(distinct.size(), open.size());
  for (std::size_t i = 0; i < open.size(); i += 2) {
    ASSERT_EQ(r.remove(open[i].first), open[i].second);
    r.recycle(*open[i].second);
  }
  for (std::size_t i = 0; i < open.size(); ++i) {
    EXPECT_EQ(r.find(open[i].first), i % 2 == 0 ? nullptr : open[i].second) << i;
  }
  // The entries of closed handles serve new ones; no others are made.
  for (std::size_t i = 0; i < open.size(); i += 2) {
    const auto v = r.take_value();
    ASSERT_TRUE(v.has_value());
    EXPECT_TRUE(distinct.contains(&r.reserve(*v))) << i;
    ASSERT_TRUE(r.commit(*v));
    EXPECT_EQ(r.find(open[i].first), nullptr) << i;
  }
}

// A handle whose place another one held gets the place with the first lookup
// after that one is closed, so later calls on it need no registry mutex.
TEST(CabiHandles, FreedPlaceIsTakenByTheNextLookup) {
  handle_registry r;
  std::vector<std::uintptr_t> open;
  for (int i = 0; i < 257; ++i) {  // the last shares the first one's place
    const auto v = r.take_value();
    ASSERT_TRUE(v.has_value());
    (void)r.reserve(*v);
    ASSERT_TRUE(r.commit(*v));
    open.push_back(*v);
  }
  const auto name = [](std::uintptr_t v) { return reinterpret_cast<const void*>(v); };
  handle_entry* const last = r.find(name(open.back()));
  ASSERT_NE(last, nullptr);
  EXPECT_EQ(r.find_in_table(open.back()), nullptr);
  EXPECT_NE(r.find_in_table(open.front()), nullptr);  // never pushed out
  handle_entry* const first = r.remove(name(open.front()));
  ASSERT_NE(first, nullptr);
  r.recycle(*first);
  EXPECT_EQ(r.find_in_table(open.back()), nullptr);
  EXPECT_EQ(r.find(name(open.front())), nullptr);  // a closed value takes no place
  EXPECT_EQ(r.find_in_table(open.back()), nullptr);
  EXPECT_EQ(r.find(name(open.back())), last);
  EXPECT_EQ(r.find_in_table(open.back()), last);
  ASSERT_EQ(r.remove(name(open.back())), last);
  EXPECT_EQ(r.find_in_table(open.back()), nullptr);
}

// The value 0 names nothing, even where a lookup meets an entry that stands
// for no handle (0), as one does that read the table just before a close.
TEST(CabiHandles, ZeroNamesNoEntry) {
  handle_registry r;
  for (int i = 0; i < 300; ++i) {
    const auto v = r.take_value();
    ASSERT_TRUE(v.has_value());
    handle_entry& e = r.reserve(*v);
    ASSERT_TRUE(r.commit(*v));
    e.handle.store(0);
  }
  EXPECT_EQ(r.find(nullptr), nullptr);
  EXPECT_EQ(r.remove(nullptr), nullptr);
  EXPECT_EQ(r.find(BLINVALID_HANDLE_VALUE), nullptr);
}

// Defence in depth: an entry left holding neither a reader nor a writer is
// refused by every call even while it still has its handle (a call for any kind
// of handle, statistics, would otherwise read a writer that is not there).
TEST(CabiHandles, EntryWithNeitherReaderNorWriterIsRefused) {
  blfx::test::scratch_dir dir;
  BLHANDLE h = BLCreateFile(blfx::test::narrow(dir / "w.blf").c_str(), 0x40000000u);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  handle_entry* const entry = blfx::detail::cabi::registry().find(h);
  ASSERT_NE(entry, nullptr);
  {
    const std::lock_guard<std::mutex> lock(entry->mutex);
    ASSERT_TRUE(entry->write.has_value());
    ASSERT_TRUE(entry->write->close().has_value());
    entry->write.reset();
    entry->read.reset();
    ASSERT_NE(entry->handle.load(), 0u);
  }
  VBLFileStatisticsEx x{};
  x.mStatisticsSize = 136;
  EXPECT_EQ(BLGetFileStatisticsEx(h, &x), 0);
  EXPECT_EQ(x.mStatisticsSize, 136u);
  EXPECT_EQ(x.mFileSize, 0u);  // nothing written
  VBLFileStatistics y{};
  y.mStatisticsSize = 32;
  EXPECT_EQ(BLGetFileStatistics(h, &y), 0);
  EXPECT_EQ(BLFlushFileBuffers(h, 0), 0);
  std::uint32_t count = 7;
  EXPECT_EQ(BLGetNumCommentAttributes(h, &count), 0);
  EXPECT_EQ(count, 7u);
  (void)BLCloseHandle(h);
  EXPECT_EQ(BLCloseHandle(h), 0);
}

// A flush on a failed writer fails whatever its flags, those with neither
// bit 0 nor bit 1 included (docs/format-notes.md §18). The C handle's own
// writer is closed and replaced by one over a sink whose flushes fail.
TEST(CabiFile, FlushOnAFailedWriterFails) {
  blfx::test::scratch_dir dir;
  BLHANDLE h = BLCreateFile(blfx::test::narrow(dir / "w.blf").c_str(), 0x40000000u);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  const auto entry = blfx::detail::cabi::registry().find(h);
  ASSERT_NE(entry, nullptr);
  const auto state = std::make_shared<blfx::test::sink_state>();
  state->fail_flush = true;
  {
    const std::lock_guard<std::mutex> lock(entry->mutex);
    ASSERT_TRUE(entry->write.has_value());
    ASSERT_TRUE(entry->write->close().has_value());
    auto failing = blfx::writer::create(std::make_unique<blfx::test::failing_sink>(state));
    ASSERT_TRUE(failing.has_value());
    entry->write.reset();
    entry->write.emplace(std::move(failing).value());
  }
  EXPECT_EQ(BLFlushFileBuffers(h, 0), 1);  // a healthy writer: no bit, nothing to do
  EXPECT_EQ(BLFlushFileBuffers(h, 2), 0);  // the sink's flush fails: the writer is failed
  for (const std::uint32_t flags : {0u, 4u, 0x80000000u, 0xFFFFFFFCu, 1u, 2u, 3u}) {
    EXPECT_EQ(BLFlushFileBuffers(h, flags), 0) << std::hex << flags;
  }
  (void)BLCloseHandle(h);
  EXPECT_EQ(BLCloseHandle(h), 0);
}

// BLWriteMetadata on a writer whose version field is 4010599, below the
// first that has a closing tail (docs/format-notes.md §8, §18): 0, nothing
// written, the writer still usable. The C handle's own writer is closed and
// replaced by one with that version field.
TEST(CabiWrite, MetadataRefusedBelowVersion4010600) {
  blfx::test::scratch_dir dir;
  BLHANDLE h = BLCreateFile(blfx::test::narrow(dir / "w.blf").c_str(), 0x40000000u);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  const auto entry = blfx::detail::cabi::registry().find(h);
  ASSERT_NE(entry, nullptr);
  const auto state = std::make_shared<blfx::test::sink_state>();
  {
    const std::lock_guard<std::mutex> lock(entry->mutex);
    ASSERT_TRUE(entry->write.has_value());
    ASSERT_TRUE(entry->write->close().has_value());
    blfx::writer_options o;
    o.version_field = 4010599;
    o.compression_level = 0;
    auto old = blfx::writer::create(std::make_unique<blfx::test::failing_sink>(state), o);
    ASSERT_TRUE(old.has_value());
    entry->write.reset();
    entry->write.emplace(std::move(old).value());
  }
  const char text[] = "a document";
  EXPECT_EQ(BLWriteMetadata(h, text, 10, 1), 0);
  {
    const std::lock_guard<std::mutex> lock(entry->mutex);
    EXPECT_EQ(entry->write->statistics().object_count, 0u);
    ASSERT_TRUE(entry->write->close().has_value());
  }
  EXPECT_EQ(blfx::test::le(state->bytes, 0x20, 4), 0u);
  EXPECT_EQ(blfx::test::le(state->bytes, 0x48, 8), 0u);  // no tail below 4010600
  (void)BLCloseHandle(h);
}

// Counts the data containers (type 10) of a closed file by walking its top
// level by hand, up to its closing tail (0x48, when set): each container is
// followed by object size mod 4 pad bytes (docs/format-notes.md §4, §15).
std::size_t containers_in(const std::vector<std::byte>& f) {
  std::size_t n = 0;
  std::size_t pos = 144;
  const std::uint64_t tail = blfx::test::le(f, 0x48, 8);
  const std::size_t end = tail != 0 && tail <= f.size() ? static_cast<std::size_t>(tail) : f.size();
  while (pos + 16 <= end) {
    const auto osz = static_cast<std::size_t>(blfx::test::le(f, pos + 8, 4));
    const auto type = blfx::test::le(f, pos + 12, 4);
    if (osz < 16) {
      break;
    }
    n += type == 10 ? 1 : 0;
    pos += osz + osz % 4;
  }
  return n;
}

// Bit 0 of the flush flags closes the current container, so the objects
// written after it start a new one (docs/format-notes.md §18); bit 1 alone
// and the other bits do not. The closing tail's containers are not counted.
TEST(CabiFile, FlushFlagsCloseTheContainer) {
  const std::pair<std::uint32_t, std::size_t> cases[] = {
      {0u, 1}, {1u, 2}, {2u, 1}, {3u, 2}, {4u, 1}, {0x80000000u, 1}, {0xFFFFFFFDu, 2}, {0xFFFFFFFEu, 1}};
  for (const auto& [flags, containers] : cases) {
    blfx::test::scratch_dir dir;
    BLHANDLE h = BLCreateFile(blfx::test::narrow(dir / "f.blf").c_str(), 0x40000000u);
    ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
    ASSERT_EQ(BLSetWriteOptions(h, 0, 0), 1);  // stored containers
    const auto entry = blfx::detail::cabi::registry().find(h);
    ASSERT_NE(entry, nullptr);
    ASSERT_TRUE(entry->write.has_value());
    const auto object = blfx::test::make_object(86, 56, 1);
    const auto view = blfx::object_view::from_bytes(object);
    ASSERT_TRUE(view.has_value());
    for (int i = 0; i < 3; ++i) {
      ASSERT_TRUE(entry->write->write(view.value()).has_value());
    }
    EXPECT_EQ(BLFlushFileBuffers(h, flags), 1);
    for (int i = 0; i < 2; ++i) {
      ASSERT_TRUE(entry->write->write(view.value()).has_value());
    }
    ASSERT_EQ(BLCloseHandle(h), 1);
    EXPECT_EQ(containers_in(blfx::test::file_bytes(dir / "f.blf")), containers) << std::hex << flags;
  }
}

// An Ex2 or Ex3W create's callback is kept with the handle for as long as it
// is open (docs/format-notes.md §19); every other create keeps none.
TEST(CabiEx2, CallbackKeptWithTheHandle) {
  struct quiet : IBLCallback2 {
    void OutputMessage(BLMessageType, BLMessageLevel, const char*) override {}
    void SignalEvent(BLHANDLE, BLEvent) override {}
  } callback;
  blfx::test::scratch_dir dir;
  blfx::test::write_empty_blf(dir / "e.blf");
  const auto name = blfx::test::narrow(dir / "e.blf");
  BLHANDLE ex2 = BLCreateFileEx2(name.c_str(), 0x80000000u, nullptr, nullptr, &callback);
  BLHANDLE ex2w = BLCreateFileEx2W(blfx::test::wide(dir / "w.blf").c_str(), 0x40000000u, nullptr, nullptr, &callback);
  BLHANDLE ex3w = BLCreateFileEx3W(blfx::test::wide(dir / "e.blf").c_str(), 0x80000000u, nullptr,
                                   reinterpret_cast<void*>(std::uintptr_t{1}), L"somehost", &callback);
  BLHANDLE none = BLCreateFileEx2(name.c_str(), 0x80000000u, nullptr, nullptr, nullptr);
  BLHANDLE ex = BLCreateFileEx(name.c_str(), 0x80000000u, nullptr, nullptr);
  for (BLHANDLE h : {ex2, ex2w, ex3w, none, ex}) {
    ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  }
  IBLCallback* const expected = &callback;
  EXPECT_EQ(blfx::detail::cabi::registry().find(ex2)->callback, expected);
  EXPECT_EQ(blfx::detail::cabi::registry().find(ex2w)->callback, expected);
  EXPECT_EQ(blfx::detail::cabi::registry().find(ex3w)->callback, expected);
  EXPECT_EQ(blfx::detail::cabi::registry().find(none)->callback, nullptr);
  EXPECT_EQ(blfx::detail::cabi::registry().find(ex)->callback, nullptr);
  for (BLHANDLE h : {ex2, ex2w, ex3w, none, ex}) {
    EXPECT_EQ(BLCloseHandle(h), 1);
  }
}

// Replaces the writer of the write handle `h` (closing the one it opened)
// by `replacement`.
void replace_writer(BLHANDLE h, blfx::writer replacement) {
  const auto entry = blfx::detail::cabi::registry().find(h);
  ASSERT_NE(entry, nullptr);
  const std::lock_guard<std::mutex> lock(entry->mutex);
  ASSERT_TRUE(entry->write.has_value());
  ASSERT_TRUE(entry->write->close().has_value());
  entry->write.reset();
  entry->write.emplace(std::move(replacement));
}

// How many attributes the handle `h` lists.
std::uint32_t attributes_listed(BLHANDLE h) {
  std::uint32_t count = 0xDEADBEEFu;
  EXPECT_EQ(BLGetNumCommentAttributes(h, &count), 1);
  return count;
}

// A comment attribute set through the C interface on a writer whose version
// field is 4010599, below the first that has a closing tail
// (docs/format-notes.md §15, §18): 0, nothing stored.
TEST(CabiAttrSet, RefusedBelowVersion4010600) {
  blfx::test::scratch_dir dir;
  BLHANDLE h = BLCreateFile(blfx::test::narrow(dir / "w.blf").c_str(), 0x40000000u);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  blfx::writer_options o;
  o.version_field = 4010599;
  auto old =
      blfx::writer::create(std::make_unique<blfx::test::failing_sink>(std::make_shared<blfx::test::sink_state>()), o);
  ASSERT_TRUE(old.has_value());
  ASSERT_NO_FATAL_FAILURE(replace_writer(h, std::move(old).value()));
  EXPECT_EQ(BLSetCommentAttributeString(h, L"n", L"v"), 0);
  EXPECT_EQ(attributes_listed(h), 0u);
  EXPECT_EQ(BLCloseHandle(h), 1);
}

// A set on a failed writer: 0, nothing stored, since a failed writer
// writes no closing tail and the attribute would be lost
// (docs/format-notes.md §18). The writer fails at a flag-2 flush whose sink
// flush fails.
TEST(CabiAttrSet, RefusedOnAFailedWriter) {
  blfx::test::scratch_dir dir;
  BLHANDLE h = BLCreateFile(blfx::test::narrow(dir / "w.blf").c_str(), 0x40000000u);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  const auto state = std::make_shared<blfx::test::sink_state>();
  auto failing = blfx::writer::create(std::make_unique<blfx::test::failing_sink>(state));
  ASSERT_TRUE(failing.has_value());
  ASSERT_NO_FATAL_FAILURE(replace_writer(h, std::move(failing).value()));
  EXPECT_EQ(BLSetCommentAttributeString(h, L"before", L"v"), 1);
  state->fail_flush = true;
  ASSERT_EQ(BLFlushFileBuffers(h, 2), 0);  // the writer is failed now
  EXPECT_EQ(BLSetCommentAttributeString(h, L"after", L"v"), 0);
  EXPECT_EQ(attributes_listed(h), 1u);
  (void)BLCloseHandle(h);
}

// A sink whose write() first calls `hook` once it is armed (disarming it).
class hooked_sink final : public blfx::test::failing_sink {
public:
  hooked_sink(std::shared_ptr<blfx::test::sink_state> s, std::function<void()>* hook)
      : failing_sink(std::move(s)), hook_(hook) {}
  blfx::result<void> write(std::span<const std::byte> data) override {
    if (*hook_) {
      const std::function<void()> once = std::move(*hook_);
      *hook_ = nullptr;
      once();
    }
    return failing_sink::write(data);
  }

private:
  std::function<void()>* hook_;
};

// A set through the C interface while the handle's writer is busy: its own
// sink calls it during a container flush made on the writer directly (the C
// interface itself never runs caller code during a write, so the test
// drives the writer as a sink callback would). 0, nothing stored; once the
// flush is over a set is kept.
TEST(CabiAttrSet, RefusedWhileTheWriterIsBusy) {
  blfx::test::scratch_dir dir;
  BLHANDLE h = BLCreateFile(blfx::test::narrow(dir / "w.blf").c_str(), 0x40000000u);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  std::function<void()> hook;
  auto hooked = blfx::writer::create(
      std::make_unique<hooked_sink>(std::make_shared<blfx::test::sink_state>(), &hook));
  ASSERT_TRUE(hooked.has_value());
  ASSERT_NO_FATAL_FAILURE(replace_writer(h, std::move(hooked).value()));
  const auto entry = blfx::detail::cabi::registry().find(h);
  ASSERT_NE(entry, nullptr);
  int during = -1;
  hook = [&] { during = BLSetCommentAttributeString(h, L"busy", L"v"); };
  ASSERT_TRUE(entry->write->flush(blfx::flush_mode::container).has_value());
  EXPECT_FALSE(hook);  // the sink was written to
  EXPECT_EQ(during, 0);
  EXPECT_EQ(attributes_listed(h), 0u);
  EXPECT_EQ(BLSetCommentAttributeString(h, L"after", L"v"), 1);
  EXPECT_EQ(attributes_listed(h), 1u);
  EXPECT_EQ(BLCloseHandle(h), 1);
}

}  // namespace
