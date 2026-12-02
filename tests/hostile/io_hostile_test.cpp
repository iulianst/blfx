// Reads and rewrites outside a source's or sink's bytes are refused, leave
// the caller's buffer and the sink unchanged, and never wrap a 64-bit offset.
#include <blfx/io.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <random>
#include <span>
#include <string>
#include <system_error>
#include <vector>

#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

constexpr std::uint64_t u64_max = ~std::uint64_t{0};

// 16 bytes 00..0F in a vector whose capacity is exactly its size, so a read
// one byte past the end leaves the allocation (AddressSanitizer reports it).
std::vector<std::byte> sixteen_bytes() {
  std::vector<std::byte> v;
  v.reserve(16);
  for (unsigned i = 0; i < 16; ++i) {
    v.push_back(static_cast<std::byte>(i));
  }
  return v;
}

std::array<std::byte, 8> poisoned() {
  std::array<std::byte, 8> out{};
  out.fill(std::byte{0xCC});
  return out;
}

class temp_file {
public:
  temp_file() {
    std::random_device rd;
    path_ = fs::temp_directory_path() /
            ("blfx_io_hostile_" + std::to_string(rd()) + "_" + std::to_string(rd()) + ".bin");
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

void expect_read_refused(blfx::byte_source& src, std::uint64_t offset) {
  auto out = poisoned();
  const auto before = out;
  auto r = src.read_at(offset, out);
  ASSERT_FALSE(r.has_value()) << "offset " << offset;
  EXPECT_EQ(r.error().code, blfx::errc::truncated);
  EXPECT_EQ(r.error().file_offset, offset);
  EXPECT_EQ(out, before) << "offset " << offset;
}

}  // namespace

// Offset = size - 3 with an 8-byte read: the range ends 5 bytes past the end.
TEST(IoHostile, MemorySourceReadPastEnd) {
  auto src = blfx::make_memory_source(sixteen_bytes());
  expect_read_refused(*src, 13);
  expect_read_refused(*src, 9);
  expect_read_refused(*src, 16);
  expect_read_refused(*src, 17);
  // The last 8 bytes still read.
  auto out = poisoned();
  ASSERT_TRUE(src->read_at(8, out).has_value());
  EXPECT_EQ(out[7], std::byte{0x0F});
}

// offset + length wraps past 2^64 to a small number; that must not pass.
TEST(IoHostile, MemorySourceOffsetOverflow) {
  auto src = blfx::make_memory_source(sixteen_bytes());
  expect_read_refused(*src, u64_max);
  expect_read_refused(*src, u64_max - 3);
}

TEST(IoHostile, FileSourceReadPastEnd) {
  temp_file file;
  {
    auto sink = blfx::create_file_sink(file.path());
    ASSERT_TRUE(sink.has_value());
    ASSERT_TRUE(sink.value()->write(sixteen_bytes()).has_value());
  }
  auto src = blfx::open_file_source(file.path());
  ASSERT_TRUE(src.has_value());
  ASSERT_EQ(src.value()->size(), 16u);
  expect_read_refused(*src.value(), 13);
  expect_read_refused(*src.value(), 17);
  expect_read_refused(*src.value(), u64_max);
  expect_read_refused(*src.value(), u64_max - 3);
}

// A rewrite must lie inside what the sink holds, and truncate cannot grow it.
TEST(IoHostile, MemorySinkRewritePastEnd) {
  blfx::memory_sink sink;
  ASSERT_TRUE(sink.write(sixteen_bytes()).has_value());
  const std::array<std::byte, 4> patch{std::byte{0xAA}, std::byte{0xAA}, std::byte{0xAA}, std::byte{0xAA}};
  for (const std::uint64_t offset : {std::uint64_t{13}, std::uint64_t{16}, std::uint64_t{17}, u64_max,
                                     u64_max - 1}) {
    auto r = sink.write_at(offset, patch);
    ASSERT_FALSE(r.has_value()) << "offset " << offset;
    EXPECT_EQ(r.error().code, blfx::errc::invalid_argument);
  }
  auto grow = sink.truncate(17);
  ASSERT_FALSE(grow.has_value());
  EXPECT_EQ(grow.error().code, blfx::errc::invalid_argument);
  EXPECT_FALSE(sink.truncate(u64_max).has_value());
  EXPECT_EQ(sink.bytes(), sixteen_bytes());
}

TEST(IoHostile, FileSinkRewritePastEnd) {
  temp_file file;
  {
    auto made = blfx::create_file_sink(file.path());
    ASSERT_TRUE(made.has_value());
    blfx::byte_sink& sink = *made.value();
    ASSERT_TRUE(sink.write(sixteen_bytes()).has_value());
    const std::array<std::byte, 4> patch{std::byte{0xAA}, std::byte{0xAA}, std::byte{0xAA}, std::byte{0xAA}};
    for (const std::uint64_t offset : {std::uint64_t{13}, std::uint64_t{17}, u64_max, u64_max - 1}) {
      auto r = sink.write_at(offset, patch);
      ASSERT_FALSE(r.has_value()) << "offset " << offset;
      EXPECT_EQ(r.error().code, blfx::errc::invalid_argument);
    }
    auto grow = sink.truncate(17);
    ASSERT_FALSE(grow.has_value());
    EXPECT_EQ(grow.error().code, blfx::errc::invalid_argument);
    EXPECT_EQ(sink.size(), 16u);
  }
  EXPECT_EQ(fs::file_size(file.path()), 16u);
  auto src = blfx::open_file_source(file.path());
  ASSERT_TRUE(src.has_value());
  std::vector<std::byte> back(16);
  ASSERT_TRUE(src.value()->read_at(0, back).has_value());
  EXPECT_EQ(back, sixteen_bytes());
}

// A file that shrinks after the source opened it: the read fails with
// errc::truncated at the first byte the file no longer holds (the source's
// size was taken at open). The caller's buffer is unspecified then.
TEST(IoHostile, FileSourceShrunkAfterOpen) {
  temp_file file;
  {
    auto sink = blfx::create_file_sink(file.path());
    ASSERT_TRUE(sink.has_value());
    ASSERT_TRUE(sink.value()->write(sixteen_bytes()).has_value());
  }
  auto src = blfx::open_file_source(file.path());
  ASSERT_TRUE(src.has_value());
  ASSERT_EQ(src.value()->size(), 16u);
  std::error_code ec;
  fs::resize_file(file.path(), 4, ec);
  if (ec) {
    GTEST_SKIP() << "cannot shrink a file another handle holds open here: " << ec.message();
  }
  std::array<std::byte, 16> whole{};
  auto r = src.value()->read_at(0, whole);
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, blfx::errc::truncated);
  EXPECT_EQ(r.error().file_offset, 4u);
  std::array<std::byte, 8> tail{};
  auto t = src.value()->read_at(8, tail);
  ASSERT_FALSE(t.has_value());
  EXPECT_EQ(t.error().code, blfx::errc::truncated);
  EXPECT_EQ(t.error().file_offset, 8u);
}

namespace {

#if defined(_WIN32)
const fs::path device_path{L"NUL"};
#else
const fs::path device_path{"/dev/null"};

// Kills the test (SIGALRM's default action) if a call blocks for `seconds`,
// so a hanging open fails instead of stalling the run. No handler is
// installed: an open retried on EINTR would keep waiting.
class alarm_guard {
public:
  explicit alarm_guard(unsigned seconds) noexcept { ::alarm(seconds); }
  alarm_guard(const alarm_guard&) = delete;
  alarm_guard& operator=(const alarm_guard&) = delete;
  ~alarm_guard() { ::alarm(0); }
};
#endif

}  // namespace

// A FIFO with no writer: opening it for reading must fail at once (it is
// not a regular file), not wait for a writer forever.
TEST(IoHostile, FileSourceRefusesFifoWithoutBlocking) {
#if defined(_WIN32)
  GTEST_SKIP() << "POSIX FIFOs only";
#else
  temp_file file;
  ASSERT_EQ(::mkfifo(file.path().c_str(), 0600), 0);
  alarm_guard guard(10);
  auto src = blfx::open_file_source(file.path());
  ASSERT_FALSE(src.has_value());
  EXPECT_EQ(src.error().code, blfx::errc::io_error);
#endif
}

// A FIFO with no reader: creating a sink on it must fail at once, not wait
// for a reader forever.
TEST(IoHostile, FileSinkRefusesFifoWithoutBlocking) {
#if defined(_WIN32)
  GTEST_SKIP() << "POSIX FIFOs only";
#else
  temp_file file;
  ASSERT_EQ(::mkfifo(file.path().c_str(), 0600), 0);
  alarm_guard guard(10);
  auto sink = blfx::create_file_sink(file.path());
  ASSERT_FALSE(sink.has_value());
  EXPECT_EQ(sink.error().code, blfx::errc::io_error);
#endif
}

// A FIFO that has a reader opens for writing, but it is not a regular file
// (no rewrite, no truncate), so the sink is refused.
TEST(IoHostile, FileSinkRefusesFifoWithReader) {
#if defined(_WIN32)
  GTEST_SKIP() << "POSIX FIFOs only";
#else
  temp_file file;
  ASSERT_EQ(::mkfifo(file.path().c_str(), 0600), 0);
  const int reader = ::open(file.path().c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  ASSERT_GE(reader, 0);
  {
    alarm_guard guard(10);
    auto sink = blfx::create_file_sink(file.path());
    EXPECT_FALSE(sink.has_value());
    if (!sink.has_value()) {
      EXPECT_EQ(sink.error().code, blfx::errc::io_error);
    }
  }
  ::close(reader);
#endif
}

// A device (the null device) is not a regular file: neither a source nor a
// sink is made on it.
TEST(IoHostile, DeviceIsNotAFile) {
  auto src = blfx::open_file_source(device_path);
  EXPECT_FALSE(src.has_value());
  if (!src.has_value()) {
    EXPECT_EQ(src.error().code, blfx::errc::io_error);
  }
  auto sink = blfx::create_file_sink(device_path);
  EXPECT_FALSE(sink.has_value());
  if (!sink.has_value()) {
    EXPECT_EQ(sink.error().code, blfx::errc::io_error);
  }
}

// A directory is not a regular file: neither a source nor a sink is made on
// it, and the sink leaves it in place.
TEST(IoHostile, DirectoryIsNotAFile) {
  std::random_device rd;
  const fs::path dir =
      fs::temp_directory_path() / ("blfx_io_hostile_dir_" + std::to_string(rd()) + "_" + std::to_string(rd()));
  ASSERT_TRUE(fs::create_directory(dir));
  auto src = blfx::open_file_source(dir);
  EXPECT_FALSE(src.has_value());
  if (!src.has_value()) {
    EXPECT_EQ(src.error().code, blfx::errc::io_error);
  }
  auto sink = blfx::create_file_sink(dir);
  EXPECT_FALSE(sink.has_value());
  if (!sink.has_value()) {
    EXPECT_EQ(sink.error().code, blfx::errc::io_error);
  }
  EXPECT_TRUE(fs::is_directory(dir));
  std::error_code ignored;
  fs::remove_all(dir, ignored);
}
