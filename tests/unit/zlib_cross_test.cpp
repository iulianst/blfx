// Which compression library blfx was compiled and linked against (zlib, or
// zlib-ng with BLFX_USE_VENDORED_ZLIB_NG=ON), the bound of one container's
// stream, and a container whose stream is larger than its payload, written
// and read back (docs/format-notes.md §4). These reach blfx's internal
// codec (format/zlib_codec.hpp), so they are built against a static blfx
// only. BLFX_EXPECT_ZLIB_NG (0 or 1) is what CMake was asked to build.
#include "blf_builder.hpp"
#include "object_read.hpp"
#include "writer_helpers.hpp"

#include "format/zlib_codec.hpp"

#include <blfx/options.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#ifndef BLFX_EXPECT_ZLIB_NG
#error "BLFX_EXPECT_ZLIB_NG must be defined (0 or 1) by the build"
#endif

namespace {

using blfx::test::make_object;
using blfx::test::make_sink_writer;
using blfx::test::noise;
using blfx::test::walk_file;
using blfx::test::write_bytes;

// An object of `size` bytes whose bytes after its 32-byte header are
// noise(): poorly compressible, with no "LOBJ" in them.
std::vector<std::byte> incompressible_object(std::uint32_t size, std::uint32_t seed) {
  auto object = make_object(72, size, seed);
  const auto body = noise(size - 32, seed);
  std::copy(body.begin(), body.end(), object.begin() + 32);
  return object;
}

}  // namespace

// The library linked is the one the build asked for, and it is the library
// whose header blfx was compiled against: its run-time version string equals
// the header's version string (zlibng_version() against ZLIBNG_VERSION,
// or zlibVersion() against ZLIB_VERSION, compared inside the codec, by the
// same rule as the package test's blfx_detail_zlib_matches_header).
TEST(ZlibCross, LinkedImplementationIsTheConfiguredOne) {
  const auto t = blfx::detail::zlib_traits();
  ASSERT_NE(t.library_version, nullptr);
  ::testing::Test::RecordProperty("zlib_implementation", t.is_zlib_ng ? "zlib-ng" : "zlib");
  ::testing::Test::RecordProperty("zlib_library_version", t.library_version);
  EXPECT_EQ(t.is_zlib_ng, BLFX_EXPECT_ZLIB_NG != 0);
  EXPECT_TRUE(t.library_matches_header) << "linked library version " << t.library_version;
}

// The largest stream of one full container payload (131072 bytes) fits the
// writer's image, which stays below 2^18 bytes with the 32-byte header and up
// to 3 pad bytes (container_writer::make refuses a library whose bound does
// not). The value is recorded: zlib's compressBound and zlib-ng's
// zng_compressBound differ.
TEST(ZlibCross, BoundOfAFullContainerFitsTheImage) {
  const auto bound = blfx::detail::deflater::bound(131072);
  ASSERT_TRUE(bound.has_value());
  ::testing::Test::RecordProperty("bound_131072", std::to_string(*bound));
  std::printf("deflater::bound(131072) = %llu\n", static_cast<unsigned long long>(*bound));
  EXPECT_GE(*bound, 131072u);
  EXPECT_LT(*bound, (std::uint64_t{1} << 18) - 35);
}

// Incompressible data at level 1 makes a stream larger than its 131072-byte
// payload (zlib-ng's level 1 by several KiB, zlib's by a few dozen bytes):
// the writer keeps it as a method-2 container (no fallback to storing), and
// blfx reads the file back whole at its default caps, whose compressed-size
// limit (2 x 16 MiB + 1024 bytes) is far above any such stream.
TEST(ZlibCross, StreamLargerThanItsPayloadWrittenAndReadBack) {
  const auto object = incompressible_object(140000, 7);
  blfx::writer_options o;
  o.compression_level = 1;
  auto s = make_sink_writer(o);
  ASSERT_TRUE(write_bytes(*s, object).has_value());
  ASSERT_TRUE(s->close().has_value());

  const auto walked = walk_file(s.bytes());
  ASSERT_TRUE(walked.clean) << walked.problem;
  ASSERT_GE(walked.containers.size(), 2u);
  const auto& first = walked.containers[0];
  EXPECT_EQ(first.method, 2u);
  EXPECT_EQ(first.declared_length, 131072u);
  ::testing::Test::RecordProperty("level1_stream_size", std::to_string(first.data.size()));
  EXPECT_GT(first.data.size(), 131072u) << "the stream is not larger than its payload";

  const auto out = blfx::test::read_all(s.bytes());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.objects(), 1u);
  EXPECT_EQ(out.events[0].bytes, object);
}
