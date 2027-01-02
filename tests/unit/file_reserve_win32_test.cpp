// The disk space a file sink asks Windows for ahead of its data
// (src/io/file_source_win32.cpp): it is never part of the file. After every
// write the file ends where the data ends, whoever looks, and the space
// goes back when the file is closed, whether close() is called or not.
#include <blfx/io.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <random>
#include <span>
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

namespace fs = std::filesystem;

namespace {

constexpr std::uint64_t mib = 1024 * 1024;

class temp_dir {
public:
  temp_dir() {
    std::random_device rd;
    path_ = fs::temp_directory_path() / ("blfx_file_reserve_" + std::to_string(rd()) + "_" + std::to_string(rd()));
    fs::create_directories(path_);
  }
  temp_dir(const temp_dir&) = delete;
  temp_dir& operator=(const temp_dir&) = delete;
  ~temp_dir() {
    std::error_code ignored;
    fs::remove_all(path_, ignored);
  }
  fs::path file() const { return path_ / "f.bin"; }

private:
  fs::path path_;
};

struct sizes {
  std::uint64_t end = 0;    // where the file ends, as any program sees it
  std::uint64_t space = 0;  // what it takes on the disk
};

sizes sizes_of(const fs::path& path) {
  const HANDLE h = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0,
                               nullptr);
  FILE_STANDARD_INFO info{};
  EXPECT_TRUE(h != INVALID_HANDLE_VALUE &&
              GetFileInformationByHandleEx(h, FileStandardInfo, &info, sizeof info));
  if (h != INVALID_HANDLE_VALUE) {
    CloseHandle(h);
  }
  return {static_cast<std::uint64_t>(info.EndOfFile.QuadPart),
          static_cast<std::uint64_t>(info.AllocationSize.QuadPart)};
}

// Space is asked for on a local NTFS volume only, and not for a compressed
// or encrypted file (the temporary directory may hold such files). Asked by
// handle: a path on a drive made with subst does not lead to its volume. Only
// a local file has a path by volume GUID.
bool reserves_here(const fs::path& path) {
  const DWORD attributes = GetFileAttributesW(path.c_str());
  if (attributes == INVALID_FILE_ATTRIBUTES ||
      (attributes & (FILE_ATTRIBUTE_COMPRESSED | FILE_ATTRIBUTE_ENCRYPTED)) != 0) {
    return false;
  }
  const HANDLE h = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0,
                               nullptr);
  if (h == INVALID_HANDLE_VALUE) {
    return false;
  }
  wchar_t name[16] = {};
  const bool local = GetFinalPathNameByHandleW(h, nullptr, 0, VOLUME_NAME_GUID) != 0;
  const bool named = GetVolumeInformationByHandleW(h, nullptr, 0, nullptr, nullptr, nullptr, name, 16) != 0;
  CloseHandle(h);
  return local && named && std::wstring(name) == L"NTFS";
}

// The sizes once the unused space is back, or after five seconds: another
// program that has the file open (a virus scanner) keeps the space until it
// closes it.
sizes sizes_after_close(const fs::path& path, std::uint64_t below) {
  sizes s = sizes_of(path);
  for (int i = 0; i < 100 && s.space >= below; ++i) {
    Sleep(50);
    s = sizes_of(path);
  }
  return s;
}

std::vector<std::byte> block(std::size_t size, unsigned seed) {
  std::vector<std::byte> b(size);
  for (std::size_t i = 0; i < size; ++i) {
    b[i] = static_cast<std::byte>((i * 31 + seed * 17 + (i >> 8)) & 0xFF);
  }
  return b;
}

void append(blfx::byte_sink& sink, std::vector<std::byte>& all, std::size_t size, unsigned seed) {
  const auto b = block(size, seed);
  auto w = sink.write(b);
  ASSERT_TRUE(w.has_value()) << w.error().message;
  all.insert(all.end(), b.begin(), b.end());
}

void expect_contents(const fs::path& path, const std::vector<std::byte>& all) {
  auto source = blfx::open_file_source(path);
  ASSERT_TRUE(source.has_value());
  ASSERT_EQ(source.value()->size(), all.size());
  std::vector<std::byte> got(all.size());
  ASSERT_TRUE(source.value()->read_at(0, got).has_value());
  EXPECT_TRUE(got == all);
}

// The sizes of the writes a stored BLF file is made of, past the point where
// the space asked for is used up and asked for again.
constexpr std::size_t piece = 131104;

TEST(FileReserveWin32, TheFileEndsWithItsData) {
  const temp_dir dir;
  auto made = blfx::create_file_sink(dir.file());
  ASSERT_TRUE(made.has_value());
  std::vector<std::byte> all;
  bool ahead = false;
  for (unsigned i = 0; all.size() < 24 * mib; ++i) {
    append(*made.value(), all, piece, i);
    const sizes s = sizes_of(dir.file());
    ASSERT_EQ(s.end, all.size()) << "after write " << i;
    ASSERT_LE(s.space, all.size() + 5 * all.size() + mib) << "after write " << i;
    ASSERT_LE(s.space, all.size() + 17 * mib) << "after write " << i;
    ahead = ahead || s.space > all.size() + 12 * mib;
  }
  EXPECT_EQ(ahead, reserves_here(dir.file()));
  expect_contents(dir.file(), all);  // by a reader, while the sink is open
  made.value().reset();              // no close(): as a program's end leaves it
  const sizes s = sizes_after_close(dir.file(), all.size() + 3 * mib);
  EXPECT_EQ(s.end, all.size());
  EXPECT_LT(s.space, all.size() + 3 * mib);  // within a cluster (2 MiB at most)
  expect_contents(dir.file(), all);
}

TEST(FileReserveWin32, ASmallFileAsksForNothing) {
  const temp_dir dir;
  auto made = blfx::create_file_sink(dir.file());
  ASSERT_TRUE(made.has_value());
  std::vector<std::byte> all;
  for (unsigned i = 0; i < 7; ++i) {
    append(*made.value(), all, piece, i);
    EXPECT_LT(sizes_of(dir.file()).space, all.size() + 3 * mib);
  }
}

// A cut gives the space back, and the file grows from there as before.
TEST(FileReserveWin32, AfterACut) {
  const temp_dir dir;
  auto made = blfx::create_file_sink(dir.file());
  ASSERT_TRUE(made.has_value());
  blfx::byte_sink& sink = *made.value();
  std::vector<std::byte> all;
  for (unsigned i = 0; i < 60; ++i) {
    append(sink, all, piece, i);
  }
  ASSERT_TRUE(sink.truncate(2 * mib + 5).has_value());
  all.resize(2 * mib + 5);
  EXPECT_EQ(sizes_of(dir.file()).end, all.size());
  for (unsigned i = 0; i < 20; ++i) {
    append(sink, all, piece, 100 + i);
    ASSERT_EQ(sizes_of(dir.file()).end, all.size());
  }
  EXPECT_EQ(sizes_of(dir.file()).space > all.size() + 4 * mib, reserves_here(dir.file()));
  made.value().reset();
  expect_contents(dir.file(), all);
}

// After a write that failed the file may hold more than the sink counts, and
// a request below the file's size would cut it: none is made any more. The
// failure is a real one: another handle has locked the bytes written to.
TEST(FileReserveWin32, AFailedWriteEndsIt) {
  const temp_dir dir;
  auto made = blfx::create_file_sink(dir.file());
  ASSERT_TRUE(made.has_value());
  blfx::byte_sink& sink = *made.value();
  std::vector<std::byte> all;
  for (unsigned i = 0; i < 4; ++i) {
    append(sink, all, piece, i);
  }
  const HANDLE other = CreateFileW(dir.file().c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                   OPEN_EXISTING, 0, nullptr);
  ASSERT_NE(other, INVALID_HANDLE_VALUE);
  OVERLAPPED at{};
  at.Offset = static_cast<DWORD>(all.size());
  ASSERT_TRUE(LockFileEx(other, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1000, 0, &at));
  auto refused = sink.write(block(piece, 77));
  ASSERT_FALSE(refused.has_value());
  EXPECT_EQ(refused.error().code, blfx::errc::io_error);
  EXPECT_EQ(sink.size(), all.size());
  ASSERT_TRUE(UnlockFileEx(other, 0, 1000, 0, &at));
  CloseHandle(other);
  while (all.size() < 20 * mib) {
    append(sink, all, piece, static_cast<unsigned>(all.size() / piece));
    ASSERT_LT(sizes_of(dir.file()).space, all.size() + 12 * mib);
  }
  made.value().reset();
  expect_contents(dir.file(), all);
}

}  // namespace
