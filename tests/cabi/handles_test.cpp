// C interface handles (docs/format-notes.md §18): a handle is a registry
// entry, so a value the registry does not hold, a closed handle among them,
// fails every call with 0 instead of being dereferenced; values are never
// 0, never all ones, positive as a signed integer and never handed out
// twice.
#include "cabi_files.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <set>
#include <thread>
#include <vector>

namespace {

using blfx::test::narrow;
using blfx::test::scratch_dir;

constexpr uint32_t read_mode = 0x80000000u;
constexpr uint32_t write_mode = 0x40000000u;

// Every call of this part of the interface on `h` returns 0 and writes
// nothing through its pointers.
void expect_every_call_fails(BLHANDLE h) {
  SYSTEMTIME t{};
  t.wYear = 2021;
  EXPECT_EQ(BLSetApplication(h, 1, 2, 3, 4), 0);
  EXPECT_EQ(BLSetWriteOptions(h, 6, 0), 0);
  EXPECT_EQ(BLSetMeasurementStartTime(h, &t), 0);
  EXPECT_EQ(BLSetMeasurementStartTime2(h, &t, 1, 1, 60, 1), 0);
  EXPECT_EQ(BLFlushFileBuffers(h, 3), 0);
  EXPECT_EQ(BLSetCommentAttributeString(h, L"n", L"v"), 0);

  VBLObjectHeaderBase base{};
  EXPECT_EQ(BLReadObject(h, &base), 0);

  VBLFileStatistics s;
  std::memset(&s, 0xCC, sizeof s);
  s.mStatisticsSize = 32;
  EXPECT_EQ(BLGetFileStatistics(h, &s), 0);
  const unsigned char* sb = reinterpret_cast<const unsigned char*>(&s);
  for (std::size_t i = 4; i < sizeof s; ++i) {
    ASSERT_EQ(sb[i], 0xCC) << "byte " << i;
  }
  VBLFileStatisticsEx x;
  std::memset(&x, 0xCC, sizeof x);
  x.mStatisticsSize = 136;
  EXPECT_EQ(BLGetFileStatisticsEx(h, &x), 0);
  const unsigned char* xb = reinterpret_cast<const unsigned char*>(&x);
  for (std::size_t i = 4; i < sizeof x; ++i) {
    ASSERT_EQ(xb[i], 0xCC) << "byte " << i;
  }
  uint32_t count = 0xDEADBEEFu;
  EXPECT_EQ(BLGetNumCommentAttributes(h, &count), 0);
  EXPECT_EQ(count, 0xDEADBEEFu);
  EXPECT_EQ(BLCloseHandle(h), 0);
}

BLHANDLE as_handle(std::uintptr_t v) { return reinterpret_cast<BLHANDLE>(v); }

TEST(CabiHandles, InvalidHandle) {
  int local = 0;
  expect_every_call_fails(nullptr);
  expect_every_call_fails(BLINVALID_HANDLE_VALUE);
  expect_every_call_fails(as_handle(1));
  expect_every_call_fails(as_handle(0x1000));
  expect_every_call_fails(&local);
  // Values of the form blfx's handles have, never handed out.
  expect_every_call_fails(as_handle(static_cast<std::uintptr_t>(0x51F0FFFFFFFFFFF0ull)));
  expect_every_call_fails(as_handle(static_cast<std::uintptr_t>(0x51F0000000000000ull)));
}

TEST(CabiHandles, DoubleClose) {
  scratch_dir dir;
  const auto path = narrow(dir / "w.blf");
  BLHANDLE w = BLCreateFile(path.c_str(), write_mode);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLCloseHandle(w), 1);
  EXPECT_EQ(BLCloseHandle(w), 0);

  BLHANDLE r = BLCreateFile(path.c_str(), read_mode);
  ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLCloseHandle(r), 1);
  EXPECT_EQ(BLCloseHandle(r), 0);
}

TEST(CabiHandles, ClosedHandleReuse) {
  scratch_dir dir;
  const auto path = narrow(dir / "w.blf");
  BLHANDLE w = BLCreateFile(path.c_str(), write_mode);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  ASSERT_EQ(BLSetApplication(w, 1, 1, 1, 1), 1);
  ASSERT_EQ(BLCloseHandle(w), 1);
  expect_every_call_fails(w);

  // New handles, of both kinds, do not bring the closed value back.
  BLHANDLE r = BLCreateFile(path.c_str(), read_mode);
  ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
  EXPECT_NE(r, w);
  const auto other = narrow(dir / "w2.blf");
  BLHANDLE w2 = BLCreateFile(other.c_str(), write_mode);
  ASSERT_NE(w2, BLINVALID_HANDLE_VALUE);
  EXPECT_NE(w2, w);
  expect_every_call_fails(w);
  EXPECT_EQ(BLCloseHandle(r), 1);
  EXPECT_EQ(BLCloseHandle(w2), 1);
}

TEST(CabiHandles, ValuesNeverZeroOrAllOnes) {
  scratch_dir dir;
  const auto path = narrow(dir / "e.blf");
  blfx::test::write_empty_blf(dir / "e.blf");
  std::vector<BLHANDLE> open;
  for (int i = 0; i < 64; ++i) {
    BLHANDLE h = BLCreateFile(path.c_str(), read_mode);
    ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
    ASSERT_NE(h, nullptr);
    ASSERT_NE(reinterpret_cast<std::uintptr_t>(h), ~std::uintptr_t{0});
    open.push_back(h);
  }
  for (BLHANDLE h : open) {
    EXPECT_EQ(BLCloseHandle(h), 1);
  }
}

// Every handle is positive as a signed pointer-sized integer, so a caller
// that keeps it in an intptr_t (or tests it with < 0) sees a valid value.
TEST(CabiHandles, ValuesPositive) {
  scratch_dir dir;
  const auto path = narrow(dir / "e.blf");
  blfx::test::write_empty_blf(dir / "e.blf");
  for (int i = 0; i < 8; ++i) {
    BLHANDLE h = BLCreateFile(path.c_str(), read_mode);
    ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
    EXPECT_GT(reinterpret_cast<std::intptr_t>(h), 0) << std::hex << reinterpret_cast<std::uintptr_t>(h);
    ASSERT_EQ(BLCloseHandle(h), 1);
  }
  const auto wpath = narrow(dir / "w.blf");
  BLHANDLE w = BLCreateFile(wpath.c_str(), write_mode);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  EXPECT_GT(reinterpret_cast<std::intptr_t>(w), 0);
  ASSERT_EQ(BLCloseHandle(w), 1);
}

TEST(CabiHandles, NeverReused) {
  scratch_dir dir;
  const auto path = narrow(dir / "e.blf");
  blfx::test::write_empty_blf(dir / "e.blf");
  std::set<std::uintptr_t> seen;
  for (int i = 0; i < 300; ++i) {
    BLHANDLE h = BLCreateFile(path.c_str(), read_mode);
    ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
    ASSERT_TRUE(seen.insert(reinterpret_cast<std::uintptr_t>(h)).second) << "value handed out twice, round " << i;
    ASSERT_EQ(BLCloseHandle(h), 1);
  }
}

// A handle closed by one thread while another keeps calling on it: the
// other thread's calls succeed until the close, then fail; nothing crashes
// (AddressSanitizer reports a use after free in the sanitizer builds).
TEST(CabiHandles, CloseWhileAnotherThreadCalls) {
  scratch_dir dir;
  const auto path = narrow(dir / "w.blf");
  BLHANDLE w = BLCreateFile(path.c_str(), write_mode);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  std::atomic<bool> started{false};
  std::atomic<bool> failed_after_close{false};
  std::atomic<bool> closed{false};
  std::thread caller([&] {
    // Bounded, so a handle that keeps working after its close ends the
    // test instead of hanging it.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < deadline) {
      VBLFileStatisticsEx x{};
      x.mStatisticsSize = 136;
      const bool was_closed = closed;
      const int a = BLSetApplication(w, 1, 2, 3, 4);
      const int s = BLGetFileStatisticsEx(w, &x);
      started = true;
      if (a == 0 && s == 0) {
        failed_after_close = true;
        return;
      }
      if (was_closed) {
        return;  // a call after the close succeeded: failed_after_close stays false
      }
    }
  });
  while (!started) {
    std::this_thread::yield();
  }
  EXPECT_EQ(BLCloseHandle(w), 1);
  closed = true;
  caller.join();
  EXPECT_TRUE(failed_after_close.load());
  expect_every_call_fails(w);
}

// Several threads opening and closing handles at once get distinct values.
TEST(CabiHandles, ConcurrentCreatesDistinct) {
  scratch_dir dir;
  const auto path = narrow(dir / "e.blf");
  blfx::test::write_empty_blf(dir / "e.blf");
  constexpr int threads = 4;
  constexpr int rounds = 50;
  std::vector<std::vector<std::uintptr_t>> values(threads);
  std::vector<std::vector<int>> closes(threads);
  std::vector<std::thread> pool;
  for (int t = 0; t < threads; ++t) {
    pool.emplace_back([&, t] {
      for (int i = 0; i < rounds; ++i) {
        BLHANDLE h = BLCreateFile(path.c_str(), read_mode);
        values[static_cast<std::size_t>(t)].push_back(reinterpret_cast<std::uintptr_t>(h));
        closes[static_cast<std::size_t>(t)].push_back(BLCloseHandle(h));
      }
    });
  }
  for (auto& th : pool) {
    th.join();
  }
  for (const auto& c : closes) {
    for (const int r : c) {
      ASSERT_EQ(r, 1);
    }
  }
  std::set<std::uintptr_t> seen;
  for (const auto& v : values) {
    for (const std::uintptr_t h : v) {
      ASSERT_NE(h, reinterpret_cast<std::uintptr_t>(BLINVALID_HANDLE_VALUE));
      ASSERT_TRUE(seen.insert(h).second);
    }
  }
  EXPECT_EQ(seen.size(), static_cast<std::size_t>(threads * rounds));
}

}  // namespace
