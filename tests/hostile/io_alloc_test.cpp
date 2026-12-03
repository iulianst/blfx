// Opening a file source or sink when an allocation fails: std::bad_alloc
// propagates and the file handle the open obtained is closed, never leaked.
//
// The executable's replaced global operator new (tests/support/counting_new)
// makes a chosen allocation fail. It is built only against a static,
// unsanitized blfx, where blfx's allocations go through that replacement.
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

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dirent.h>
#endif

namespace {

namespace fs = std::filesystem;

// The number of handles (Windows) or file descriptors (elsewhere) this
// process holds open.
std::uint64_t open_handles() {
#if defined(_WIN32)
  DWORD count = 0;
  if (!GetProcessHandleCount(GetCurrentProcess(), &count)) {
    ADD_FAILURE() << "GetProcessHandleCount failed";
  }
  return count;
#else
  DIR* const dir = ::opendir("/proc/self/fd");
  if (dir == nullptr) {
    ADD_FAILURE() << "cannot list /proc/self/fd";
    return 0;
  }
  std::uint64_t count = 0;
  while (const dirent* entry = ::readdir(dir)) {
    if (entry->d_name[0] != '.') {
      ++count;
    }
  }
  ::closedir(dir);
  return count;
#endif
}

class temp_file {
public:
  temp_file() {
    std::random_device rd;
    path_ = fs::temp_directory_path() /
            ("blfx_io_alloc_" + std::to_string(rd()) + "_" + std::to_string(rd()) + ".bin");
  }
  temp_file(const temp_file&) = delete;
  temp_file& operator=(const temp_file&) = delete;
  ~temp_file() {
    std::error_code ignored;
    fs::remove(path_, ignored);
  }
  const fs::path& path() const noexcept { return path_; }

private:
  fs::path path_;
};

// Calls `open` with its k-th allocation failing, for k = 0, 1, ... until a
// call makes no failing allocation; after each call the process holds as
// many handles as before it. At least one call must have had an allocation
// made to fail, else the check proved nothing (no allocation of `open`
// reached the replaced operator new).
template <class Open>
void expect_no_handle_leak(Open open) {
  namespace cn = blfx::test::counting_new;
  const int failures_before = cn::injected_failures();
  for (int k = 0; k < 64; ++k) {
    const std::uint64_t before = open_handles();
    bool failed = false;
    try {
      cn::fail_after(k);
      auto made = open();
      cn::fail_after(-1);
      EXPECT_TRUE(made.has_value()) << "allocation " << k;
    } catch (const std::bad_alloc&) {
      cn::fail_after(-1);
      failed = true;
    }
    EXPECT_EQ(open_handles(), before) << "a handle leaked when allocation " << k << " failed";
    if (!failed) {
      if (cn::injected_failures() == failures_before) {
        ADD_FAILURE() << "no allocation was made to fail: the check is vacuous";
      }
      return;
    }
  }
  ADD_FAILURE() << "every call made a failing allocation";
}

}  // namespace

TEST(IoAlloc, FileSourceClosesItsHandleOnBadAlloc) {
  temp_file file;
  {
    auto sink = blfx::create_file_sink(file.path());
    ASSERT_TRUE(sink.has_value());
  }
  expect_no_handle_leak([&] { return blfx::open_file_source(file.path()); });
}

TEST(IoAlloc, FileSinkClosesItsHandleOnBadAlloc) {
  temp_file file;
  expect_no_handle_leak([&] { return blfx::create_file_sink(file.path()); });
}
