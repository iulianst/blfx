// A file sink asks Windows for no more disk space once a write has failed
// (src/io/file_source_win32.cpp), also when memory runs out while the error
// is made: the write throws then, and the file may hold more than the sink
// counts, so a request below the file's size would cut it.
#include <blfx/io.hpp>

#include "counting_new.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <new>
#include <random>
#include <string>
#include <system_error>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace {

namespace cn = blfx::test::counting_new;
namespace fs = std::filesystem;

constexpr std::uint64_t mib = 1024 * 1024;

struct temp_file {
  temp_file() {
    std::random_device rd;
    path = fs::temp_directory_path() / ("blfx_reserve_alloc_" + std::to_string(rd()) + std::to_string(rd()) + ".bin");
  }
  temp_file(const temp_file&) = delete;
  temp_file& operator=(const temp_file&) = delete;
  ~temp_file() {
    std::error_code ignored;
    fs::remove(path, ignored);
  }
  fs::path path;
};

std::uint64_t space_of(const fs::path& path) {
  const HANDLE h = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0,
                               nullptr);
  FILE_STANDARD_INFO info{};
  EXPECT_TRUE(h != INVALID_HANDLE_VALUE && GetFileInformationByHandleEx(h, FileStandardInfo, &info, sizeof info));
  if (h != INVALID_HANDLE_VALUE) {
    CloseHandle(h);
  }
  return static_cast<std::uint64_t>(info.AllocationSize.QuadPart);
}

TEST(FileReserveWin32, AFailedWriteThatThrowsEndsIt) {
  const temp_file file;
  auto made = blfx::create_file_sink(file.path);
  ASSERT_TRUE(made.has_value());
  blfx::byte_sink& sink = *made.value();
  const std::vector<std::byte> piece(131104, std::byte{0x5A});
  ASSERT_TRUE(sink.write(piece).has_value());

  // Another handle has locked the bytes written to, so the write fails, and
  // the first allocation of its error's message fails too.
  const HANDLE other = CreateFileW(file.path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                   OPEN_EXISTING, 0, nullptr);
  ASSERT_NE(other, INVALID_HANDLE_VALUE);
  OVERLAPPED at{};
  at.Offset = static_cast<DWORD>(piece.size());
  ASSERT_TRUE(LockFileEx(other, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1000, 0, &at));
  bool threw = false;
  cn::fail_after(0);
  try {
    (void)sink.write(piece);
  } catch (const std::bad_alloc&) {
    threw = true;
  }
  cn::fail_after(-1);
  EXPECT_TRUE(UnlockFileEx(other, 0, 1000, 0, &at));
  CloseHandle(other);
  ASSERT_TRUE(threw);
  ASSERT_EQ(sink.size(), piece.size());

  while (sink.size() < 20 * mib) {
    ASSERT_TRUE(sink.write(piece).has_value());
    ASSERT_LT(space_of(file.path), sink.size() + 12 * mib);
  }
}

}  // namespace
