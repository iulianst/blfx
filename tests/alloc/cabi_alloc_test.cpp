// The C interface's calls when an allocation fails (docs/format-notes.md
// §18): every call catches std::bad_alloc and fails (0, or
// BLINVALID_HANDLE_VALUE for a create) instead of letting it leave through
// the C boundary. Each allocation of the sequence below is made to fail in
// turn, the very first use of the handle registry included; a call the
// failure hit returns its failure value, and a create that failed leaves
// no file finished behind it.
#include <blfx/binlog_compat.h>
#include <blfx/reader.hpp>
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
#include <vector>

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

// A type-65 object of `length` text bytes ('t'), as a BLWriteObject caller
// passes it.
VBLAppText app_text(char* text, std::uint32_t length) {
  VBLAppText s;
  std::memset(&s, 0, sizeof s);
  s.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
  s.mHeader.mBase.mHeaderSize = 32;
  s.mHeader.mBase.mHeaderVersion = 1;
  s.mHeader.mBase.mObjectSize = sizeof s;
  s.mHeader.mBase.mObjectType = BL_OBJ_TYPE_APP_TEXT;
  s.mHeader.mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS;
  s.mText = text;
  s.mTextLength = length;
  return s;
}

// A converted object (type 65, 4048 bytes) larger than the room left in the
// container and than every object before it, so the writer's fallback
// buffer grows for it: each allocation of that BLWriteObject is made to
// fail in turn, on a fresh handle each time (a grown buffer keeps its size,
// so a reused writer would have nothing left to fail). A call the failure
// hit returns 0 and leaves the writer as it was: the next write succeeds,
// and the file closes and reads cleanly. The call's only allocation is the
// fallback buffer's growth (compression allocates nothing per call; the
// file sink makes system calls); an allocation added later inside the write
// itself would fail the writer, as it should, and this test would need
// changing.
TEST(CabiAlloc, FailedFallbackGrowthLeavesTheWriterUsable) {
  blfx::test::scratch_dir dir;
  const std::string name = blfx::test::narrow(dir / "f.blf");
  std::vector<char> small_text(8, 's');
  std::vector<char> big_text(4000, 't');
  VBLAppText small = app_text(small_text.data(), 8);  // 56 bytes
  VBLAppText big = app_text(big_text.data(), 4000);   // 4048 bytes
  cn::never_fail_size(debug_proxy_size());
  bool completed = false;
  int hits = 0;
  for (int k = 0; k < 100; ++k) {
    SCOPED_TRACE(k);
    BLHANDLE w = BLCreateFile(name.c_str(), 0x40000000u);
    ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
    for (int i = 0; i < 2300; ++i) {  // 128,800 of 131,072 bytes: 2,272 left
      ASSERT_EQ(BLWriteObject(w, &small.mHeader.mBase), 1);
    }
    const int before = cn::injected_failures();
    cn::fail_after(k);
    const int written = BLWriteObject(w, &big.mHeader.mBase);
    cn::fail_after(-1);
    const bool hit = cn::injected_failures() != before;
    if (hit) {
      ++hits;
      EXPECT_EQ(written, 0);
    } else {
      EXPECT_EQ(written, 1);
    }
    // Usable either way: the next write and the close succeed.
    EXPECT_EQ(BLWriteObject(w, &big.mHeader.mBase), 1);
    ASSERT_EQ(BLCloseHandle(w), 1);
    auto r = blfx::reader::open(dir / "f.blf");
    ASSERT_TRUE(r.has_value()) << r.error().message;
    std::uint64_t objects = 0;
    for (;;) {
      auto next = r.value().next();
      ASSERT_TRUE(next.has_value()) << next.error().message;
      if (!next.value()) {
        break;
      }
      ++objects;
    }
    EXPECT_EQ(objects, hit ? 2301u : 2302u);
    if (!hit) {
      completed = true;
      break;
    }
  }
  cn::never_fail_size(0);
  EXPECT_TRUE(completed) << "the write never ran without a failure";
  EXPECT_GE(hits, 1) << "no failure hit the write";
}

// A fixed-size object's bytes as a BLWriteObject caller passes them: "LOBJ",
// header size 32, version 1, `size`, type 86 (not converted), the rest 'f'.
std::vector<unsigned char> fixed_object(std::uint32_t size) {
  std::vector<unsigned char> o(size, 'f');
  const auto put = [&](std::size_t at, std::uint32_t v, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) {
      o[at + i] = static_cast<unsigned char>((v >> (8 * i)) & 0xFF);
    }
  };
  put(0, BL_OBJ_SIGNATURE, 4);
  put(4, 32, 2);
  put(6, 1, 2);
  put(8, size, 4);
  put(12, 86, 4);
  return o;
}

VBLObjectHeaderBase* header_of(std::vector<unsigned char>& o) {
  return reinterpret_cast<VBLObjectHeaderBase*>(o.data());
}

// The fixed-size path copies the caller's bytes once into the writer's
// span, the fallback buffer when the object does not fit the container
// (docs/format-notes.md §18), so a fixed object (type 86, 4048 bytes)
// larger than the room left and than every object before it grows that
// buffer, as test 10 above does for a converted one: each allocation of
// that BLWriteObject is made to fail in turn, on a fresh handle each time.
// A call the failure hit returns 0 and leaves the writer as it was: the
// next write succeeds, and the file closes and reads cleanly. Then, on the
// grown writer, fixed writes up to that size allocate nothing.
TEST(CabiAlloc, FailedFallbackGrowthForAFixedObjectLeavesTheWriterUsable) {
  blfx::test::scratch_dir dir;
  const std::string name = blfx::test::narrow(dir / "f.blf");
  std::vector<unsigned char> small = fixed_object(56);
  std::vector<unsigned char> big = fixed_object(4048);
  cn::never_fail_size(debug_proxy_size());
  bool completed = false;
  int hits = 0;
  for (int k = 0; k < 100; ++k) {
    SCOPED_TRACE(k);
    BLHANDLE w = BLCreateFile(name.c_str(), 0x40000000u);
    ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
    for (int i = 0; i < 2300; ++i) {  // 128,800 of 131,072 bytes: 2,272 left
      ASSERT_EQ(BLWriteObject(w, header_of(small)), 1);
    }
    const int before = cn::injected_failures();
    cn::fail_after(k);
    const int written = BLWriteObject(w, header_of(big));
    cn::fail_after(-1);
    const bool hit = cn::injected_failures() != before;
    if (hit) {
      ++hits;
      EXPECT_EQ(written, 0);
    } else {
      EXPECT_EQ(written, 1);
    }
    // Usable either way: the next write and the close succeed.
    EXPECT_EQ(BLWriteObject(w, header_of(big)), 1);
    if (!hit) {
      // Grown: fixed writes of every size up to it allocate nothing.
      cn::reset();
      cn::fail_after(0);
      int ok = 0;
      for (int i = 0; i < 200; ++i) {
        ok += BLWriteObject(w, header_of(i % 2 == 0 ? big : small));
      }
      cn::fail_after(-1);
      EXPECT_EQ(ok, 200);
      EXPECT_EQ(cn::snapshot().count, 0u);
    }
    ASSERT_EQ(BLCloseHandle(w), 1);
    auto r = blfx::reader::open(dir / "f.blf");
    ASSERT_TRUE(r.has_value()) << r.error().message;
    std::uint64_t objects = 0;
    for (;;) {
      auto next = r.value().next();
      ASSERT_TRUE(next.has_value()) << next.error().message;
      if (!next.value()) {
        break;
      }
      ++objects;
    }
    EXPECT_EQ(objects, hit ? 2301u : 2502u);
    if (!hit) {
      completed = true;
      break;
    }
  }
  cn::never_fail_size(0);
  EXPECT_TRUE(completed) << "the write never ran without a failure";
  EXPECT_GE(hits, 1) << "no failure hit the write";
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

// The seek index allocates nothing per BLWriteObject (docs/format-notes.md
// §15): 3003 CAN messages, three entries due, after the first.
TEST(CabiAlloc, SeekIndexNoAllocationPerWrite) {
  blfx::test::scratch_dir dir;
  BLHANDLE w = BLCreateFile(blfx::test::narrow(dir / "s.blf").c_str(), 0x40000000u);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  VBLCANMessage2 m;
  std::memset(&m, 0, sizeof m);
  m.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
  m.mHeader.mBase.mHeaderSize = 32;
  m.mHeader.mBase.mHeaderVersion = 1;
  m.mHeader.mBase.mObjectSize = sizeof m;
  m.mHeader.mBase.mObjectType = BL_OBJ_TYPE_CAN_MESSAGE2;
  m.mHeader.mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS;
  ASSERT_EQ(BLWriteObject(w, &m.mHeader.mBase), 1);
  cn::reset();
  for (std::uint64_t i = 1; i < 3003; ++i) {
    m.mHeader.mObjectTimeStamp = 1000 * i;
    ASSERT_EQ(BLWriteObject(w, &m.mHeader.mBase), 1);
  }
  const cn::stats s = cn::snapshot();
  EXPECT_EQ(s.count, 0u);
  EXPECT_EQ(BLCloseHandle(w), 1);
}
