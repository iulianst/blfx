// File and memory sources and sinks (blfx/io.hpp).
#include <blfx/io.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

namespace {

// A fresh directory under the system temporary directory, removed afterwards.
class temp_dir {
public:
  temp_dir() {
    std::random_device rd;
    const auto tag = std::to_string(rd()) + "_" + std::to_string(rd());
    path_ = fs::temp_directory_path() / ("blfx_io_test_" + tag);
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

std::vector<std::byte> make_bytes(std::initializer_list<unsigned> values) {
  std::vector<std::byte> out;
  for (const unsigned v : values) {
    out.push_back(static_cast<std::byte>(v));
  }
  return out;
}

// The whole content of a file, read back through blfx's file source.
std::vector<std::byte> read_all(const fs::path& path) {
  auto src = blfx::open_file_source(path);
  EXPECT_TRUE(src.has_value());
  if (!src.has_value()) {
    return {};
  }
  std::vector<std::byte> out(static_cast<std::size_t>(src.value()->size()));
  EXPECT_TRUE(src.value()->read_at(0, out).has_value());
  return out;
}

// A sink that implements everything but truncate.
class appending_only_sink final : public blfx::byte_sink {
public:
  blfx::result<void> write(std::span<const std::byte> data) override {
    size_ += data.size();
    return {};
  }
  blfx::result<void> write_at(std::uint64_t, std::span<const std::byte>) override { return {}; }
  blfx::result<void> flush() override { return {}; }
  std::uint64_t size() const noexcept override { return size_; }

private:
  std::uint64_t size_ = 0;
};

}  // namespace

// A file whose name holds non-ASCII characters (a-umlaut, euro sign, and
// capital omega, which the Windows-1252 code page cannot hold) is
// created and read back under exactly that name: on Windows through the
// path's UTF-16 form, elsewhere through its UTF-8 bytes.
TEST(Io, FileSourceWidePath) {
  temp_dir dir;
  const fs::path name{u8"blfx_\u00e4\u20ac\u03a9.bin"};
  const fs::path file = dir.path() / name;
  const auto data = make_bytes({0x4C, 0x4F, 0x47, 0x47, 0x00, 0xFF});
  {
    auto sink = blfx::create_file_sink(file);
    ASSERT_TRUE(sink.has_value());
    ASSERT_TRUE(sink.value()->write(data).has_value());
    EXPECT_EQ(sink.value()->size(), data.size());
  }
  // The directory holds exactly one entry, with the name asked for.
  std::vector<fs::path> entries;
  for (const auto& entry : fs::directory_iterator(dir.path())) {
    entries.push_back(entry.path().filename());
  }
  ASSERT_EQ(entries.size(), 1u);
  EXPECT_EQ(entries[0], name);
  EXPECT_TRUE(entries[0].u8string() == name.u8string());  // no gtest printer for u8string

  auto src = blfx::open_file_source(file);
  ASSERT_TRUE(src.has_value());
  ASSERT_EQ(src.value()->size(), data.size());
  std::vector<std::byte> back(data.size());
  ASSERT_TRUE(src.value()->read_at(0, back).has_value());
  EXPECT_EQ(back, data);
  std::array<std::byte, 2> tail{};
  ASSERT_TRUE(src.value()->read_at(4, tail).has_value());
  EXPECT_EQ(tail[0], std::byte{0x00});
  EXPECT_EQ(tail[1], std::byte{0xFF});
}

TEST(Io, FileSourceMissingFileIsIoError) {
  temp_dir dir;
  auto src = blfx::open_file_source(dir.path() / "absent.bin");
  ASSERT_FALSE(src.has_value());
  EXPECT_EQ(src.error().code, blfx::errc::io_error);
}

// write_at overwrites bytes already written, in place; size and the append
// position stay where they were.
TEST(Io, FileSinkWriteAtRewrite) {
  temp_dir dir;
  const fs::path file = dir.path() / "rewrite.bin";
  {
    auto made = blfx::create_file_sink(file);
    ASSERT_TRUE(made.has_value());
    blfx::byte_sink& sink = *made.value();
    ASSERT_TRUE(sink.write(make_bytes({1, 2, 3, 4, 5, 6, 7, 8})).has_value());
    ASSERT_TRUE(sink.write_at(2, make_bytes({0xAA, 0xBB})).has_value());
    EXPECT_EQ(sink.size(), 8u);
    ASSERT_TRUE(sink.write(make_bytes({9})).has_value());
    EXPECT_EQ(sink.size(), 9u);
    ASSERT_TRUE(sink.write_at(0, make_bytes({0xCC})).has_value());
    ASSERT_TRUE(sink.write_at(8, make_bytes({0xDD})).has_value());
    ASSERT_TRUE(sink.flush().has_value());
  }
  EXPECT_EQ(read_all(file), make_bytes({0xCC, 2, 0xAA, 0xBB, 5, 6, 7, 8, 0xDD}));
}

// truncate shrinks the file on disk; the next write appends at the new end.
TEST(Io, FileSinkTruncate) {
  temp_dir dir;
  const fs::path file = dir.path() / "truncate.bin";
  {
    auto made = blfx::create_file_sink(file);
    ASSERT_TRUE(made.has_value());
    blfx::byte_sink& sink = *made.value();
    ASSERT_TRUE(sink.write(make_bytes({1, 2, 3, 4, 5, 6, 7, 8, 9, 10})).has_value());
    ASSERT_TRUE(sink.truncate(4).has_value());
    EXPECT_EQ(sink.size(), 4u);
    EXPECT_EQ(fs::file_size(file), 4u);
    ASSERT_TRUE(sink.write(make_bytes({0xEE})).has_value());
    EXPECT_EQ(sink.size(), 5u);
    ASSERT_TRUE(sink.truncate(5).has_value());  // to the current size: no change
  }
  EXPECT_EQ(fs::file_size(file), 5u);
  EXPECT_EQ(read_all(file), make_bytes({1, 2, 3, 4, 0xEE}));
}

// A file sink on an existing file starts empty: no old bytes remain after
// what the new sink writes.
TEST(Io, FileSinkCreateEmptiesExistingFile) {
  temp_dir dir;
  const fs::path file = dir.path() / "again.bin";
  {
    auto first = blfx::create_file_sink(file);
    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(first.value()->write(make_bytes({1, 2, 3, 4, 5, 6, 7, 8, 9, 10})).has_value());
  }
  {
    auto second = blfx::create_file_sink(file);
    ASSERT_TRUE(second.has_value());
    EXPECT_EQ(second.value()->size(), 0u);
    ASSERT_TRUE(second.value()->write(make_bytes({0xA1, 0xA2, 0xA3})).has_value());
  }
  EXPECT_EQ(fs::file_size(file), 3u);
  EXPECT_EQ(read_all(file), make_bytes({0xA1, 0xA2, 0xA3}));
}

TEST(Io, MemorySinkTruncate) {
  blfx::memory_sink sink;
  ASSERT_TRUE(sink.write(make_bytes({1, 2, 3, 4, 5, 6})).has_value());
  ASSERT_TRUE(sink.write_at(1, make_bytes({0xAA})).has_value());
  ASSERT_TRUE(sink.truncate(3).has_value());
  EXPECT_EQ(sink.size(), 3u);
  EXPECT_EQ(sink.bytes(), make_bytes({1, 0xAA, 3}));
  ASSERT_TRUE(sink.write(make_bytes({7})).has_value());
  EXPECT_EQ(sink.bytes(), make_bytes({1, 0xAA, 3, 7}));
  ASSERT_TRUE(sink.truncate(0).has_value());
  EXPECT_TRUE(sink.bytes().empty());
  EXPECT_TRUE(sink.flush().has_value());
}

// A sink that does not override truncate reports errc::not_supported.
TEST(Io, CustomSinkDefaultTruncateNotSupported) {
  appending_only_sink sink;
  ASSERT_TRUE(sink.write(make_bytes({1, 2, 3})).has_value());
  auto r = sink.truncate(1);
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, blfx::errc::not_supported);
  EXPECT_EQ(sink.size(), 3u);
}

TEST(Io, MemorySourceReads) {
  auto src = blfx::make_memory_source(make_bytes({1, 2, 3, 4}));
  ASSERT_EQ(src->size(), 4u);
  std::array<std::byte, 2> out{};
  ASSERT_TRUE(src->read_at(2, out).has_value());
  EXPECT_EQ(out[0], std::byte{3});
  EXPECT_EQ(out[1], std::byte{4});
  // An empty read at the end is inside the source.
  EXPECT_TRUE(src->read_at(4, std::span<std::byte>{}).has_value());
}

// Appending the sink's own bytes: the span points into the buffer the append
// may reallocate, so the bytes must be taken before it grows (a read of the
// freed buffer is a use-after-free AddressSanitizer reports).
TEST(Io, MemorySinkSelfAppend) {
  blfx::memory_sink sink;
  ASSERT_TRUE(sink.write(make_bytes({1, 2, 3, 4, 5})).has_value());
  for (int round = 0; round < 6; ++round) {
    const std::vector<std::byte> before = sink.bytes();
    ASSERT_TRUE(sink.write(sink.bytes()).has_value());
    std::vector<std::byte> expected = before;
    expected.insert(expected.end(), before.begin(), before.end());
    ASSERT_EQ(sink.bytes(), expected) << "round " << round;
  }
  // A part of its own bytes, too.
  const std::vector<std::byte> before = sink.bytes();
  ASSERT_TRUE(sink.write(std::span<const std::byte>{sink.bytes()}.subspan(1, 3)).has_value());
  std::vector<std::byte> expected = before;
  expected.insert(expected.end(), before.begin() + 1, before.begin() + 4);
  EXPECT_EQ(sink.bytes(), expected);
}

// Rewriting with a span over the sink's own bytes, overlapping the target
// range in either direction, gives what a copy through a buffer gives.
TEST(Io, MemorySinkWriteAtOverlapping) {
  blfx::memory_sink sink;
  ASSERT_TRUE(sink.write(make_bytes({0, 1, 2, 3, 4, 5, 6, 7})).has_value());
  ASSERT_TRUE(sink.write_at(2, std::span<const std::byte>{sink.bytes()}.subspan(0, 5)).has_value());
  EXPECT_EQ(sink.bytes(), make_bytes({0, 1, 0, 1, 2, 3, 4, 7}));
  ASSERT_TRUE(sink.write_at(0, std::span<const std::byte>{sink.bytes()}.subspan(3, 5)).has_value());
  EXPECT_EQ(sink.bytes(), make_bytes({1, 2, 3, 4, 7, 3, 4, 7}));
}
