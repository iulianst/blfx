// Hostile file statistics headers (internal: src/format/file_header.hpp;
// docs/format-notes.md §2): a wrong signature, too few bytes, and a header
// length below 144 or beyond the file's end are refused with their own
// error, never read past.
#include "format/file_header.hpp"

#include <blfx/error.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace {

using blfx::errc;
using blfx::detail::parse_file_header;

// A header of `size` bytes (exactly that capacity, so a read past it leaves
// the allocation) holding "LOGG" and `header_length`, every other byte zero.
std::vector<std::byte> header_bytes(std::size_t size, std::uint32_t header_length = 144) {
  std::vector<std::byte> v;
  v.reserve(size);
  v.resize(size, std::byte{0});
  const unsigned char head[8] = {'L', 'O', 'G', 'G',
                                 static_cast<unsigned char>(header_length & 0xFF),
                                 static_cast<unsigned char>((header_length >> 8) & 0xFF),
                                 static_cast<unsigned char>((header_length >> 16) & 0xFF),
                                 static_cast<unsigned char>((header_length >> 24) & 0xFF)};
  for (std::size_t i = 0; i < 8 && i < size; ++i) {
    v[i] = static_cast<std::byte>(head[i]);
  }
  return v;
}

void expect_error(const std::vector<std::byte>& bytes, std::uint64_t file_size, errc code,
                  std::uint64_t file_offset) {
  const auto r = parse_file_header(bytes, file_size);
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, code);
  EXPECT_EQ(r.error().file_offset, file_offset);
}

}  // namespace

TEST(FileHeaderHostile, NotLogg) {
  auto bytes = header_bytes(144);
  bytes[3] = std::byte{'H'};
  expect_error(bytes, 144, errc::not_blf, 0);
  expect_error({}, 0, errc::not_blf, 0);
  expect_error(header_bytes(3), 3, errc::not_blf, 0);  // "LOG"
}

TEST(FileHeaderHostile, ShorterThan144) {
  for (const std::size_t size : {std::size_t{4}, std::size_t{8}, std::size_t{143}}) {
    SCOPED_TRACE(size);
    expect_error(header_bytes(size), size, errc::not_blf, 0);
  }
}

TEST(FileHeaderHostile, HeaderLength128) {
  for (const std::uint32_t length : {0u, 128u, 143u}) {
    SCOPED_TRACE(length);
    expect_error(header_bytes(144, length), 1000, errc::bad_header, 4);
  }
}

TEST(FileHeaderHostile, HeaderLengthAboveFileSize) {
  expect_error(header_bytes(144, 145), 144, errc::bad_header, 4);
  expect_error(header_bytes(144, 160), 159, errc::bad_header, 4);
  expect_error(header_bytes(144, 0xFFFF'FFFFu), 144, errc::bad_header, 4);
  // At the file's end exactly: accepted.
  EXPECT_TRUE(parse_file_header(header_bytes(144, 160), 160).has_value());
}

// The caller's bytes cannot be longer than the file they come from.
TEST(FileHeaderHostile, BytesLongerThanFile) {
  expect_error(header_bytes(144), 143, errc::invalid_argument, 0);
}

// A file of at least 144 bytes passed with fewer of its bytes is the
// caller's error, not a short file: errc::invalid_argument, whatever those
// bytes hold, and checked before the signature (a span too short to hold
// "LOGG" says nothing about the file).
TEST(FileHeaderHostile, SpanShorterThanHeaderOfLongFile) {
  for (const std::size_t size : {std::size_t{0}, std::size_t{3}, std::size_t{4}, std::size_t{143}}) {
    for (const std::uint64_t file_size : {std::uint64_t{144}, std::uint64_t{1000}}) {
      SCOPED_TRACE(size);
      SCOPED_TRACE(file_size);
      expect_error(header_bytes(size), file_size, errc::invalid_argument, 0);
      auto wrong = header_bytes(size);
      if (!wrong.empty()) {
        wrong[0] = std::byte{'X'};  // not "LOGG"
      }
      expect_error(wrong, file_size, errc::invalid_argument, 0);
    }
  }
}
