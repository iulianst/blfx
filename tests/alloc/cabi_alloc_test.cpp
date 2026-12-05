// The C interface's calls when an allocation fails (docs/format-notes.md
// §18): every call catches std::bad_alloc and fails (0, or
// BLINVALID_HANDLE_VALUE for a create) instead of letting it leave through
// the C boundary. Each allocation of the sequence below is made to fail in
// turn, the very first use of the handle registry included; a call the
// failure hit returns its failure value, and a create that failed leaves
// no file finished behind it.
#include <blfx/binlog_compat.h>
#include <blfx/writer.hpp>

#include "../cabi/cabi_files.hpp"
#include "cabi/handles.hpp"
#include "counting_new.hpp"
#include "failing_sink.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>

namespace {

namespace cn = blfx::test::counting_new;

// MSVC's debug library allocates an iterator-debugging proxy inside
// noexcept moves; failing it terminates the process whatever the code under
// test does, so that size is exempt (as in the other allocation tests).
std::size_t debug_proxy_size() {
#if defined(_MSC_VER) && defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL != 0
  return sizeof(std::_Container_proxy);
#else
  return 0;
#endif
}

// The bytes of `p`; empty when there is no such file.
std::string contents(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void put_contents(const std::filesystem::path& p, const std::string& bytes) {
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  out << bytes;
}

TEST(CabiAlloc, EveryFailedAllocationFailsTheCall) {
  blfx::test::scratch_dir dir;
  blfx::test::write_empty_blf(dir / "e.blf");
  const std::string read_name = blfx::test::narrow(dir / "e.blf");
  const std::string write_name = blfx::test::narrow(dir / "w.blf");
  const std::wstring wide_name = blfx::test::wide(dir / "w2.blf");
  const std::string read_file = contents(dir / "e.blf");
  const std::string marker = "not a BLF file: left by the test";

  cn::never_fail_size(debug_proxy_size());
  bool completed = false;
  int failures = 0;
  for (int k = 0; k < 4000; ++k) {
    SCOPED_TRACE(k);
    // Outside the failure window: both files to be written hold a marker.
    put_contents(dir / "w.blf", marker);
    put_contents(dir / "w2.blf", marker);
    const int before = cn::injected_failures();
    // Runs one call; when the injected failure hit it, the call must have
    // returned its failure value.
    const auto checked = [](const char* name, auto failure_value, auto&& call) {
      const int at = cn::injected_failures();
      const auto result = call();
      if (cn::injected_failures() != at) {
        EXPECT_EQ(result, failure_value) << name << " was hit by the failure and did not fail";
      }
      return result;
    };
    cn::fail_after(k);
    BLHANDLE r = checked("BLCreateFile (read)", BLINVALID_HANDLE_VALUE,
                         [&] { return BLCreateFile(read_name.c_str(), 0x80000000u); });
    BLHANDLE w = checked("BLCreateFile (write)", BLINVALID_HANDLE_VALUE,
                         [&] { return BLCreateFile(write_name.c_str(), 0x40000000u); });
    BLHANDLE ww = checked("BLCreateFileW (write)", BLINVALID_HANDLE_VALUE,
                          [&] { return BLCreateFileW(wide_name.c_str(), 0x40000000u); });
    VBLFileStatisticsEx x{};
    x.mStatisticsSize = 136;
    uint32_t count = 0;
    const int stats = checked("BLGetFileStatisticsEx", 0, [&] { return BLGetFileStatisticsEx(r, &x); });
    const int attributes = checked("BLGetNumCommentAttributes", 0, [&] { return BLGetNumCommentAttributes(r, &count); });
    const int set = checked("BLSetApplication", 0, [&] { return BLSetApplication(w, 1, 2, 3, 4); });
    const int flushed = checked("BLFlushFileBuffers", 0, [&] { return BLFlushFileBuffers(w, 3); });
    const int closed_w = checked("BLCloseHandle (write)", 0, [&] { return BLCloseHandle(w); });
    const int closed_ww = checked("BLCloseHandle (wide write)", 0, [&] { return BLCloseHandle(ww); });
    const int closed_r = checked("BLCloseHandle (read)", 0, [&] { return BLCloseHandle(r); });
    cn::fail_after(-1);
    // A file read is never changed.
    EXPECT_EQ(contents(dir / "e.blf"), read_file);
    // Without a failure every call succeeds; with one, the call it hit
    // failed and nothing escaped. Handles are gone either way.
    if (cn::injected_failures() == before) {
      EXPECT_NE(r, BLINVALID_HANDLE_VALUE);
      EXPECT_NE(w, BLINVALID_HANDLE_VALUE);
      EXPECT_NE(ww, BLINVALID_HANDLE_VALUE);
      EXPECT_EQ(stats + attributes + set + flushed + closed_w + closed_ww + closed_r, 7);
      completed = true;
      break;
    }
    ++failures;
    // A create that failed left its file as the test left it, or emptied
    // by an open whose writer could not be made (writer::create opens the
    // file before it allocates): never a file finished by a writer that
    // was made and then dropped because the handle could not be
    // registered.
    if (w == BLINVALID_HANDLE_VALUE) {
      const std::string after = contents(dir / "w.blf");
      EXPECT_TRUE(after == marker || after.empty()) << after.size() << " bytes";
    }
    if (ww == BLINVALID_HANDLE_VALUE) {
      const std::string after = contents(dir / "w2.blf");
      EXPECT_TRUE(after == marker || after.empty()) << after.size() << " bytes";
    }
    EXPECT_EQ(BLCloseHandle(r), 0);
    EXPECT_EQ(BLCloseHandle(w), 0);
    EXPECT_EQ(BLCloseHandle(ww), 0);
  }
  cn::never_fail_size(0);
  EXPECT_TRUE(completed) << "the sequence never ran without a failure";
  EXPECT_GT(failures, 5);
}

// A close of a write handle whose writer's close() an allocation failure
// interrupts returns 0 and still destroys the writer under the entry's
// mutex before it returns, even while another holder keeps the entry (here
// the test): the writer's destructor calls close() again, so no later
// holder finishes or releases the file (format-notes §18). The handle's
// writer is replaced by one over a sink whose flush fails, so that its
// close() allocates the error it returns and can be interrupted. A failure
// that hit before the handle was closed leaves it open; it is closed again.
TEST(CabiAlloc, InterruptedCloseReleasesTheWriter) {
  blfx::test::scratch_dir dir;
  const std::string name = blfx::test::narrow(dir / "c.blf");
  cn::never_fail_size(debug_proxy_size());
  bool completed = false;
  int interrupted = 0;
  for (int k = 0; k < 400; ++k) {
    SCOPED_TRACE(k);
    BLHANDLE w = BLCreateFile(name.c_str(), 0x40000000u);
    ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
    const std::shared_ptr<blfx::detail::cabi::handle_entry> held = blfx::detail::cabi::registry().find(w);
    ASSERT_NE(held, nullptr);
    auto state = std::make_shared<blfx::test::sink_state>();
    state->fail_flush = true;
    auto made = blfx::writer::create(std::make_unique<blfx::test::failing_sink>(state));
    ASSERT_TRUE(made.has_value());
    {
      const std::lock_guard<std::mutex> lock(held->mutex);
      ASSERT_TRUE(held->write.has_value());
      held->write.emplace(std::move(made).value());
    }
    VBLCANMessage2 m;
    std::memset(&m, 0, sizeof m);
    m.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
    m.mHeader.mBase.mHeaderSize = 32;
    m.mHeader.mBase.mHeaderVersion = 1;
    m.mHeader.mBase.mObjectSize = sizeof m;
    m.mHeader.mBase.mObjectType = BL_OBJ_TYPE_CAN_MESSAGE2;
    m.mHeader.mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS;
    ASSERT_EQ(BLWriteObject(w, &m.mHeader.mBase), 1);
    const int before = cn::injected_failures();
    cn::fail_after(k);
    const int closed = BLCloseHandle(w);
    cn::fail_after(-1);
    EXPECT_EQ(closed, 0);  // the sink's flush fails
    if (cn::injected_failures() == before) {
      completed = true;
      break;
    }
    bool was_closed = false;
    {
      const std::lock_guard<std::mutex> lock(held->mutex);
      was_closed = held->closed;
      if (was_closed) {
        EXPECT_FALSE(held->write.has_value());
        ++interrupted;
      }
    }
    if (!was_closed) {
      EXPECT_EQ(BLCloseHandle(w), 0);
    }
  }
  cn::never_fail_size(0);
  EXPECT_TRUE(completed) << "the close never ran without a failure";
  EXPECT_GE(interrupted, 1) << "no failure interrupted the writer's close";
}

// Registering a handle allocates only when its value is reserved, before
// any file is touched: making the reserved value name its entry, and
// dropping a reservation, allocate nothing.
TEST(CabiAlloc, CommitAndReleaseDoNotAllocate) {
  blfx::detail::cabi::handle_registry r(8);
  const auto a = r.take_value();
  const auto b = r.take_value();
  ASSERT_TRUE(a.has_value());
  ASSERT_TRUE(b.has_value());
  r.reserve(*a);
  r.reserve(*b);
  auto entry = std::make_shared<blfx::detail::cabi::handle_entry>();
  cn::reset();
  // commit and release are noexcept: one that allocated would meet the
  // injected failure and terminate the process rather than throw here, so
  // there is nothing to catch. The count below is the guard.
  cn::fail_after(0);
  const bool committed = r.commit(*a, entry);
  r.release(*b);
  cn::fail_after(-1);
  const auto s = cn::snapshot();
  EXPECT_TRUE(committed);
  EXPECT_EQ(s.count, 0u);
  EXPECT_EQ(r.find(reinterpret_cast<const void*>(*a)), entry);
  EXPECT_EQ(r.find(reinterpret_cast<const void*>(*b)), nullptr);
}

}  // namespace
