// Which Windows handles a file source or sink accepts (internal:
// src/io/file_kind_win32.hpp). Handles a file source would never get from
// CreateFileW as it calls it (a directory, a raw volume or disk opened for
// attributes only) are opened here directly, so the check itself is tested.
#include "io/file_kind_win32.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <system_error>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace fs = std::filesystem;

namespace {

class owned_handle {
public:
  explicit owned_handle(HANDLE h) noexcept : h_(h) {}
  owned_handle(const owned_handle&) = delete;
  owned_handle& operator=(const owned_handle&) = delete;
  ~owned_handle() {
    if (h_ != INVALID_HANDLE_VALUE) {
      CloseHandle(h_);
    }
  }
  HANDLE get() const noexcept { return h_; }
  bool valid() const noexcept { return h_ != INVALID_HANDLE_VALUE; }

private:
  HANDLE h_;
};

owned_handle open_handle(const fs::path& path, DWORD access, DWORD flags) {
  return owned_handle(CreateFileW(path.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                  OPEN_EXISTING, flags, nullptr));
}

class temp_dir {
public:
  temp_dir() {
    std::random_device rd;
    path_ = fs::temp_directory_path() /
            ("blfx_file_kind_" + std::to_string(rd()) + "_" + std::to_string(rd()));
    fs::create_directories(path_);
  }
  temp_dir(const temp_dir&) = delete;
  temp_dir& operator=(const temp_dir&) = delete;
  ~temp_dir() {
    std::error_code ignored;
    fs::remove_all(path_, ignored);
  }
  const fs::path& path() const noexcept { return path_; }

private:
  fs::path path_;
};

void expect_refused(const owned_handle& h, const char* what) {
  auto r = blfx::detail::require_disk_file(h.get());
  EXPECT_FALSE(r.has_value()) << what;
  if (!r.has_value()) {
    EXPECT_EQ(r.error().code, blfx::errc::io_error) << what;
  }
}

}  // namespace

TEST(FileKindWin32, RegularFileAccepted) {
  temp_dir dir;
  const fs::path file = dir.path() / "plain.bin";
  { std::ofstream(file, std::ios::binary) << "abc"; }
  const owned_handle h = open_handle(file, GENERIC_READ, FILE_ATTRIBUTE_NORMAL);
  ASSERT_TRUE(h.valid());
  EXPECT_TRUE(blfx::detail::require_disk_file(h.get()).has_value());
}

TEST(FileKindWin32, DeviceRefused) {
  const owned_handle h = open_handle(L"NUL", GENERIC_READ, FILE_ATTRIBUTE_NORMAL);
  ASSERT_TRUE(h.valid());
  expect_refused(h, "NUL");
}

// A directory handle is FILE_TYPE_DISK too.
TEST(FileKindWin32, DirectoryRefused) {
  temp_dir dir;
  const owned_handle h = open_handle(dir.path(), GENERIC_READ, FILE_FLAG_BACKUP_SEMANTICS);
  ASSERT_TRUE(h.valid());
  ASSERT_EQ(GetFileType(h.get()), static_cast<DWORD>(FILE_TYPE_DISK));
  expect_refused(h, "directory");
}

// A raw volume and a raw disk are FILE_TYPE_DISK too. Without administrator
// rights they open only for attributes, which is enough for the check.
TEST(FileKindWin32, RawVolumeAndDiskRefused) {
  const std::wstring drive = fs::temp_directory_path().root_name().wstring();  // "C:"
  ASSERT_FALSE(drive.empty());
  const fs::path raw[] = {L"\\\\.\\" + drive, L"\\\\.\\PhysicalDrive0"};
  int opened = 0;
  for (const fs::path& path : raw) {
    const owned_handle h = open_handle(path, FILE_READ_ATTRIBUTES, 0);
    if (!h.valid()) {
      continue;
    }
    ++opened;
    ASSERT_EQ(GetFileType(h.get()), static_cast<DWORD>(FILE_TYPE_DISK)) << path.string();
    expect_refused(h, path.string().c_str());
  }
  if (opened == 0) {
    GTEST_SKIP() << "no raw volume or disk could be opened here";
  }
}
