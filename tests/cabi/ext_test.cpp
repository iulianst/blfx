// blfx's own C functions (blfx/blfx_ext.h): blfx_set_sync_on_close on write
// handles, and every handle it refuses (with 0, changing nothing), exactly
// as the binlog-compatible functions refuse them.
//
// The sync counts at close (BLFX_TEST_INTERNAL) read blfx's internal count of
// operating-system syncs: a static blfx only.
#include "cabi_files.hpp"
#include "seek_file.hpp"

#include <blfx/blfx_ext.h>

#if BLFX_TEST_INTERNAL
#include "cabi/handles.hpp"
#include "closing_test_sink.hpp"
#include "io/file_sink_registry.hpp"

#include <blfx/writer.hpp>

#include <memory>
#include <mutex>
#endif

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <thread>
#include <utility>
#include <vector>

namespace {

using blfx::test::narrow;
using blfx::test::scratch_dir;

constexpr uint32_t read_mode = 0x80000000u;
constexpr uint32_t write_mode = 0x40000000u;
constexpr std::uint64_t ms = 1000000;

BLHANDLE open_write(const scratch_dir& dir, const char* name) {
  return BLCreateFile(narrow(dir / name).c_str(), write_mode);
}

}  // namespace

// On a write handle: 1 for off, on and any other nonzero value, any time
// before the close.
TEST(CabiExt, SetSyncOnCloseOnAWriteHandle) {
  scratch_dir dir;
  BLHANDLE w = open_write(dir, "w.blf");
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(blfx_set_sync_on_close(w, 0), 1);
  EXPECT_EQ(blfx_set_sync_on_close(w, 1), 1);
  EXPECT_EQ(blfx_set_sync_on_close(w, -7), 1);
  EXPECT_EQ(BLCloseHandle(w), 1);
}

// Refused with 0: a null handle, the create functions' failure value, a
// value that was never a handle (a pointer to something else, a number), a
// closed handle, a read handle.
TEST(CabiExt, SetSyncOnCloseRefusals) {
  scratch_dir dir;
  EXPECT_EQ(blfx_set_sync_on_close(nullptr, 0), 0);
  EXPECT_EQ(blfx_set_sync_on_close(BLINVALID_HANDLE_VALUE, 0), 0);
  int not_a_handle = 0;
  EXPECT_EQ(blfx_set_sync_on_close(&not_a_handle, 0), 0);
  EXPECT_EQ(blfx_set_sync_on_close(reinterpret_cast<BLHANDLE>(static_cast<std::uintptr_t>(0x7FFF0001u)), 0), 0);

  BLHANDLE w = open_write(dir, "closed.blf");
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  ASSERT_EQ(BLCloseHandle(w), 1);
  EXPECT_EQ(blfx_set_sync_on_close(w, 0), 0);
  EXPECT_EQ(blfx_set_sync_on_close(w, 1), 0);

  blfx::test::write_empty_blf(dir / "r.blf");
  BLHANDLE r = BLCreateFile(narrow(dir / "r.blf").c_str(), read_mode);
  ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(blfx_set_sync_on_close(r, 0), 0);
  EXPECT_EQ(blfx_set_sync_on_close(r, 1), 0);
  EXPECT_EQ(BLCloseHandle(r), 1);
}

namespace {

struct reentry {
  BLHANDLE handle = nullptr;
  int count = 0;
  int answer = -1;
};

int BLFX_CALLBACK_CALL call_back_in(void* argument, float) {
  auto* r = static_cast<reentry*>(argument);
  if (r->count++ == 0) {
    r->answer = blfx_set_sync_on_close(r->handle, 0);
  }
  return 0;
}

}  // namespace

// From a seek's progress callback, on the handle being sought: 0 at once,
// without waiting for the handle the seek holds; the seek goes on. The seek
// runs on a thread of its own under a deadline, so a call that waited would
// end the test with a failure rather than hang.
TEST(CabiExt, SetSyncOnCloseFromASeekCallback) {
  scratch_dir dir;
  const auto p = dir / "seek.blf";
  blfx::test::write_file(p, blfx::test::one_container_file({blfx::test::ns_object(1 * ms, 1),
                                                            blfx::test::ns_object(2 * ms, 2)}));
  BLHANDLE h = BLCreateFile(narrow(p).c_str(), read_mode);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  reentry r;
  r.handle = h;
  std::packaged_task<int()> seek([&] { return BLSeekTime(h, 2 * ms, &r, call_back_in, 0); });
  std::future<int> result = seek.get_future();
  std::thread seeker(std::move(seek));
  if (result.wait_for(std::chrono::seconds(30)) != std::future_status::ready) {
    std::fputs("CabiExt.SetSyncOnCloseFromASeekCallback: the seek did not return within 30 s\n", stderr);
    std::fflush(stderr);
    std::_Exit(3);
  }
  seeker.join();
  EXPECT_EQ(result.get(), 1);
  EXPECT_GE(r.count, 1);
  EXPECT_EQ(r.answer, 0);
  EXPECT_EQ(BLCloseHandle(h), 1);
}

namespace {

struct metadata_reentry {
  BLHANDLE handle = nullptr;
  int count = 0;
  int answer = -1;
};

int BLFX_CALLBACK_CALL write_metadata_back_in(void* argument, float) {
  auto* r = static_cast<metadata_reentry*>(argument);
  if (r->count++ == 0) {
    r->answer = BLWriteMetadata(r->handle, "doc", 3, 1);
  }
  return 0;
}

}  // namespace

// BLWriteMetadata from a seek's progress callback, on the handle being
// sought (docs/format-notes.md §18): 0 at once, without waiting for the
// handle the seek holds; the seek goes on. Run on a thread of its own
// under a deadline, as above.
TEST(CabiWrite, MetadataFromASeekCallback) {
  scratch_dir dir;
  const auto p = dir / "seek.blf";
  blfx::test::write_file(p, blfx::test::one_container_file({blfx::test::ns_object(1 * ms, 1),
                                                            blfx::test::ns_object(2 * ms, 2)}));
  const auto before = blfx::test::file_bytes(p);
  BLHANDLE h = BLCreateFile(narrow(p).c_str(), read_mode);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  metadata_reentry r;
  r.handle = h;
  std::packaged_task<int()> seek([&] { return BLSeekTime(h, 2 * ms, &r, write_metadata_back_in, 0); });
  std::future<int> result = seek.get_future();
  std::thread seeker(std::move(seek));
  if (result.wait_for(std::chrono::seconds(30)) != std::future_status::ready) {
    std::fputs("CabiWrite.MetadataFromASeekCallback: the seek did not return within 30 s\n", stderr);
    std::fflush(stderr);
    std::_Exit(3);
  }
  seeker.join();
  EXPECT_EQ(result.get(), 1);
  EXPECT_GE(r.count, 1);
  EXPECT_EQ(r.answer, 0);
  EXPECT_EQ(BLCloseHandle(h), 1);
  EXPECT_EQ(blfx::test::file_bytes(p), before);
}

#if BLFX_TEST_INTERNAL

// The option reaches the writer: a write handle's close syncs its file once
// by default and after blfx_set_sync_on_close(h, nonzero), a negative value
// included, not at all after blfx_set_sync_on_close(h, 0);
// BLFlushFileBuffers with flag 2 syncs either way. The file is complete in
// every case.
TEST(CabiExt, SyncCountsAtClose) {
  struct row {
    bool called;
    int on;
    bool flush_file;
    std::uint64_t syncs;
  };
  for (const row c : {row{false, 0, false, 1}, row{true, 1, false, 1}, row{true, 5, false, 1},
                      row{true, -3, false, 1}, row{true, 0, false, 0}, row{true, 0, true, 1},
                      row{true, 1, true, 2}}) {
    SCOPED_TRACE(::testing::Message() << (c.called ? "on " : "not called") << (c.called ? c.on : 0)
                                      << (c.flush_file ? ", flush flag 2" : ""));
    scratch_dir dir;
    const std::uint64_t before = blfx::detail::file_sink_syncs();
    BLHANDLE w = open_write(dir, "s.blf");
    ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
    if (c.called) {
      ASSERT_EQ(blfx_set_sync_on_close(w, c.on), 1);
    }
    if (c.flush_file) {
      ASSERT_EQ(BLFlushFileBuffers(w, 2), 1);
    }
    ASSERT_EQ(BLCloseHandle(w), 1);
    EXPECT_EQ(blfx::detail::file_sink_syncs() - before, c.syncs);
    EXPECT_GE(blfx::test::file_bytes(dir / "s.blf").size(), 144u);
  }
}

// The setting belongs to its handle: a write handle opened after another was
// set off and closed syncs at its close by default.
TEST(CabiExt, NewHandleSyncsByDefault) {
  scratch_dir dir;
  BLHANDLE first = open_write(dir, "a.blf");
  ASSERT_NE(first, BLINVALID_HANDLE_VALUE);
  ASSERT_EQ(blfx_set_sync_on_close(first, 0), 1);
  std::uint64_t before = blfx::detail::file_sink_syncs();
  ASSERT_EQ(BLCloseHandle(first), 1);
  EXPECT_EQ(blfx::detail::file_sink_syncs() - before, 0u);
  BLHANDLE second = open_write(dir, "b.blf");
  ASSERT_NE(second, BLINVALID_HANDLE_VALUE);
  before = blfx::detail::file_sink_syncs();
  ASSERT_EQ(BLCloseHandle(second), 1);
  EXPECT_EQ(blfx::detail::file_sink_syncs() - before, 1u);
}

// A failed writer accepts the setting (1) and its close applies it. The C
// handle's own writer is closed and replaced by one over a registered test
// file sink (as a create_file_sink() sink) whose flush fails: the failed
// flag-2 flush makes the writer failed, then off means the close skips the
// sync.
TEST(CabiExt, FailedWriterAcceptsAndCloseApplies) {
  scratch_dir dir;
  BLHANDLE h = open_write(dir, "f.blf");
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  const auto entry = blfx::detail::cabi::registry().find(h);
  ASSERT_NE(entry, nullptr);
  const auto state = std::make_shared<blfx::test::sink_state>();
  {
    const std::lock_guard<std::mutex> lock(entry->mutex);
    ASSERT_TRUE(entry->write.has_value());
    ASSERT_TRUE(entry->write->close().has_value());
    auto replaced = blfx::writer::create(std::make_unique<blfx::test::registered_test_sink>(state));
    ASSERT_TRUE(replaced.has_value());
    entry->write.reset();
    entry->write.emplace(std::move(replaced).value());
  }
  state->fail_flush = true;
  ASSERT_EQ(BLFlushFileBuffers(h, 2), 0);  // the writer is failed now
  EXPECT_EQ(state->flushes, 1);
  EXPECT_EQ(blfx_set_sync_on_close(h, 0), 1);
  EXPECT_EQ(BLCloseHandle(h), 0);  // the failed writer's close reports its failure
  EXPECT_EQ(state->flushes, 1);
  EXPECT_EQ(state->skipped_syncs, 1);
}

// After an object was written the setting is still accepted (1) and taken
// by the close: off then no sync, off and then on again one. The object is
// a CAN message (type 86, 56 bytes).
TEST(CabiExt, SyncSetAfterTheFirstWrite) {
  for (const bool back_on : {false, true}) {
    SCOPED_TRACE(back_on ? "off, then on" : "off");
    scratch_dir dir;
    BLHANDLE w = open_write(dir, "late.blf");
    ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
    VBLCANMessage2 m{};
    m.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
    m.mHeader.mBase.mHeaderSize = 32;
    m.mHeader.mBase.mHeaderVersion = 1;
    m.mHeader.mBase.mObjectSize = sizeof m;
    m.mHeader.mBase.mObjectType = BL_OBJ_TYPE_CAN_MESSAGE2;
    m.mHeader.mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS;
    m.mHeader.mObjectTimeStamp = 1 * ms;
    ASSERT_EQ(BLWriteObject(w, &m.mHeader.mBase), 1);
    EXPECT_EQ(blfx_set_sync_on_close(w, 0), 1);
    if (back_on) {
      EXPECT_EQ(blfx_set_sync_on_close(w, 1), 1);
    }
    const std::uint64_t before = blfx::detail::file_sink_syncs();
    ASSERT_EQ(BLCloseHandle(w), 1);
    EXPECT_EQ(blfx::detail::file_sink_syncs() - before, back_on ? 1u : 0u);
    EXPECT_EQ(blfx::test::le(blfx::test::file_bytes(dir / "late.blf"), 0x20, 4), 1u);
  }
}

#endif  // BLFX_TEST_INTERNAL
