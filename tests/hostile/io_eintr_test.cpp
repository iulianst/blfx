// A file sink's flush retries fsync when a signal interrupts it (EINTR), as
// its other system calls do, instead of reporting an I/O error.
//
// This executable defines fsync itself, so the static blfx linked into it
// calls this definition, which fails with EINTR a chosen number of times
// before making the real system call. It is built only on POSIX systems
// against a static, unsanitized blfx.
#include <blfx/io.hpp>

#include <gtest/gtest.h>

#include <cerrno>
#include <cstddef>
#include <filesystem>
#include <random>
#include <string>
#include <system_error>
#include <vector>

#include <sys/syscall.h>
#include <unistd.h>

namespace {

// The number of fsync calls still to fail with EINTR.
int interrupted_fsyncs = 0;
// The number of fsync calls made through this definition.
int fsync_calls = 0;

}  // namespace

extern "C" int fsync(int fd) {
  ++fsync_calls;
  if (interrupted_fsyncs > 0) {
    --interrupted_fsyncs;
    errno = EINTR;
    return -1;
  }
  return static_cast<int>(::syscall(SYS_fsync, fd));
}

namespace fs = std::filesystem;

TEST(IoEintr, FlushRetriesInterruptedFsync) {
  std::random_device rd;
  const fs::path path =
      fs::temp_directory_path() / ("blfx_io_eintr_" + std::to_string(rd()) + "_" + std::to_string(rd()) + ".bin");
  {
    auto sink = blfx::create_file_sink(path);
    ASSERT_TRUE(sink.has_value());
    ASSERT_TRUE(sink.value()->write(std::vector<std::byte>(4, std::byte{1})).has_value());
    fsync_calls = 0;
    interrupted_fsyncs = 2;
    auto r = sink.value()->flush();
    EXPECT_TRUE(r.has_value()) << (r.has_value() ? std::string() : r.error().message);
    EXPECT_EQ(interrupted_fsyncs, 0);
    EXPECT_EQ(fsync_calls, 3);  // two interrupted, then the real one
  }
  std::error_code ignored;
  fs::remove(path, ignored);
}
