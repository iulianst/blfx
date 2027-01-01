// Which compression library blfx was compiled and linked against (zlib, or
// zlib-ng with BLFX_USE_VENDORED_ZLIB_NG=ON), the bound of one container's
// stream, a container whose stream is larger than its payload, and zlib
// streams exchanged both ways between blfx and the tests' own zlib
// (docs/format-notes.md §4). These reach blfx's internal codec
// (format/zlib_codec.hpp), so they are built against a static blfx only.
// BLFX_EXPECT_ZLIB_NG (0 or 1) is what CMake was asked to build.
//
// The tests' zlib is the one blf_builder calls: in a zlib-ng build the
// vendored zlib (vendors/zlib), otherwise the same zlib blfx links. So in a
// zlib-ng build the exchange tests below cross implementations (zlib writes,
// zlib-ng reads, and the reverse); in any other build both sides are one
// zlib and the same tests pin today's behaviour. Each records the pair it
// ran with. The file framing around the streams is the same code in every
// build, so stream-level interoperation in both directions is file-level
// interoperation: a file written by either build is read by the other.
#include "blf_builder.hpp"
#include "container_scan.hpp"
#include "object_read.hpp"
#include "writer_helpers.hpp"

#include "format/zlib_codec.hpp"

#include <blfx/options.hpp>

#include <gtest/gtest.h>
#include <zlib.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>
#include <string>
#include <thread>
#include <vector>

#ifndef BLFX_EXPECT_ZLIB_NG
#error "BLFX_EXPECT_ZLIB_NG must be defined (0 or 1) by the build"
#endif

// Defined in blfx (src/config_check.cpp, not in any header): the CRC table of
// the library blfx calls. Each zlib or zlib-ng copy has its own table.
const void* blfx_detail_zlib_crc_table() noexcept;

namespace {

using blfx::errc;
using blfx::test::blf_builder;
using blfx::test::container_options;
using blfx::test::make_object;
using blfx::test::pattern;
using blfx::test::scan_containers;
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

std::vector<std::byte> concat(const std::vector<std::vector<std::byte>>& parts) {
  std::vector<std::byte> out;
  for (const auto& p : parts) {
    out.insert(out.end(), p.begin(), p.end());
  }
  return out;
}

// Objects whose sizes are multiples of 4 (no pad between them), half with
// compressible bodies and half with noise, about `total` bytes in all.
std::vector<std::vector<std::byte>> mixed_objects(std::size_t total, std::uint32_t seed) {
  std::vector<std::vector<std::byte>> objects;
  std::size_t made = 0;
  for (std::uint32_t i = 0; made < total; ++i) {
    const std::uint32_t size = 48 + 4 * ((i * 37u + seed) % 200u);
    auto object = (i % 2 == 0) ? make_object(86, size, seed + i) : incompressible_object(size, seed + i);
    made += object.size();
    objects.push_back(std::move(object));
  }
  return objects;
}

// The second byte of the zlib stream header for a level (RFC 1950 FLEVEL and
// FCHECK, zlib's thresholds: docs/format-notes.md §4).
std::byte header_second_byte(int level) {
  if (level == 1) {
    return std::byte{0x01};
  }
  if (level <= 5) {
    return std::byte{0x5E};
  }
  if (level == 6) {
    return std::byte{0x9C};
  }
  return std::byte{0xDA};
}

// One zlib stream of `data` made by the tests' zlib with deflate() and
// Z_FINISH, given `step` output bytes at a time (the stream then ends in
// pieces, unlike compress2's single call).
std::vector<std::byte> deflate_in_steps(std::span<const std::byte> data, int level, std::size_t step) {
  z_stream s{};
  if (deflateInit_(&s, level, ZLIB_VERSION, static_cast<int>(sizeof(z_stream))) != Z_OK) {
    ADD_FAILURE() << "deflateInit_ failed";
    return {};
  }
  s.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(data.data()));
  s.avail_in = static_cast<uInt>(data.size());
  std::vector<std::byte> out;
  std::vector<Bytef> buffer(step);
  int rc = Z_OK;
  while (rc == Z_OK || rc == Z_BUF_ERROR) {
    s.next_out = buffer.data();
    s.avail_out = static_cast<uInt>(buffer.size());
    rc = deflate(&s, Z_FINISH);
    const std::size_t produced = buffer.size() - s.avail_out;
    for (std::size_t i = 0; i < produced; ++i) {
      out.push_back(static_cast<std::byte>(buffer[i]));
    }
    if (rc == Z_BUF_ERROR && produced == 0) {
      break;  // no progress possible: reported below
    }
  }
  deflateEnd(&s);
  if (rc != Z_STREAM_END) {
    ADD_FAILURE() << "deflate did not end the stream (" << rc << ")";
    return {};
  }
  return out;
}

// The pair of libraries a test ran with, recorded in its output.
void record_pair(const char* writer_side, const char* reader_side) {
  const auto t = blfx::detail::zlib_traits();
  const std::string blfx_side = std::string{t.is_zlib_ng ? "blfx zlib-ng " : "blfx zlib "} + t.library_version;
  const std::string tests_side = std::string{"tests' zlib "} + zlibVersion();
  const std::string writer = std::string{writer_side} == "blfx" ? blfx_side : tests_side;
  const std::string reader = std::string{reader_side} == "blfx" ? blfx_side : tests_side;
  ::testing::Test::RecordProperty("written_by", writer);
  ::testing::Test::RecordProperty("read_by", reader);
}

// A method-2 container whose data are exactly `stream`, declaring `length`.
container_options stream_container(const std::vector<std::byte>& stream, std::uint32_t length) {
  container_options o;
  o.method = 2;
  o.declared_length = length;
  o.data = stream;
  return o;
}

// The only event of a strict scan is errc::corrupt_container at the first
// container (offset 144).
void expect_refused(const blfx::test::scan_outcome& out) {
  ASSERT_FALSE(out.open_error);
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 1u);
  ASSERT_TRUE(out.events[0].is_error);
  EXPECT_EQ(out.events[0].error.code, errc::corrupt_container);
  EXPECT_EQ(out.events[0].error.file_offset, 144u);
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

#if BLFX_EXPECT_ZLIB_NG
// In a zlib-ng build the tests' zlib must be another library than blfx's, or
// the exchange tests below would compare zlib-ng with itself: it is zlib (its
// version string is the one its zlib.h states and names no zlib-ng), and its
// CRC table is not the one blfx's library uses.
TEST(ZlibCross, TestZlibIsNotBlfxLibrary) {
  const auto t = blfx::detail::zlib_traits();
  ASSERT_TRUE(t.is_zlib_ng);
  ASSERT_NE(t.library_version, nullptr);
  const char* const tests_version = zlibVersion();
  const void* const tests_table = get_crc_table();
  ASSERT_NE(tests_version, nullptr);
  EXPECT_EQ(std::string{tests_version}, std::string{ZLIB_VERSION});
  EXPECT_EQ(std::string{tests_version}.find("zlib-ng"), std::string::npos) << tests_version;
  EXPECT_NE(std::string{tests_version}, std::string{t.library_version});
  EXPECT_NE(tests_table, blfx_detail_zlib_crc_table());
}
#endif

// The process's first use of the compression library, on several threads at
// once, by readers and writers that share nothing. The values hold in every
// build; the race that this is about (zlib-ng fills a global table at its
// first use) is seen by a ThreadSanitizer build. CTest runs each test in a
// process of its own, so this is the first use there; the stream that the
// readers inflate comes from the tests' own zlib.
TEST(ZlibCross, FirstUseOnSeveralThreads) {
  const auto data = pattern(20000, 7);
  const auto stream = deflate_in_steps(data, 6, 4096);
  ASSERT_FALSE(stream.empty());
  std::atomic<int> waiting{0};
  std::atomic<int> failures{0};
  constexpr int count = 8;
  std::vector<std::thread> threads;
  for (int id = 0; id < count; ++id) {
    threads.emplace_back([&, id] {
      std::vector<std::byte> out(data.size());
      ++waiting;
      while (waiting.load() < count) {
      }
      bool ok = false;
      if (id % 2 == 0) {
        ok = blfx::detail::inflate_exact(stream, out) == blfx::detail::inflate_result::ok && out == data;
      } else {
        blfx::detail::deflater d;
        out.resize(static_cast<std::size_t>(blfx::detail::deflater::bound(data.size()).value_or(0)));
        ok = d.ready() && d.compress_into(data, 6, out).has_value();
      }
      if (!ok) {
        ++failures;
      }
    });
  }
  for (auto& t : threads) {
    t.join();
  }
  EXPECT_EQ(failures.load(), 0);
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

// The tests' zlib writes, blfx reads: at every level 1 to 9, one container
// made by compress2 in a single call and one made by deflate() with Z_FINISH
// given 7 output bytes at a time; blfx reads every object back unchanged.
TEST(ZlibCross, TestZlibStreamsReadByBlfx) {
  record_pair("tests", "blfx");
  for (int level = 1; level <= 9; ++level) {
    SCOPED_TRACE(level);
    const auto first = mixed_objects(20000, static_cast<std::uint32_t>(10 * level));
    const auto second = mixed_objects(9000, static_cast<std::uint32_t>(10 * level + 5));
    const auto first_stream = concat(first);
    const auto second_stream = concat(second);
    blf_builder b;
    container_options o;
    o.level = level;
    b.container(first_stream, o);
    const auto stepped = deflate_in_steps(second_stream, level, 7);
    ASSERT_FALSE(stepped.empty());
    ASSERT_EQ(stepped[1], header_second_byte(level));
    b.container({}, stream_container(stepped, static_cast<std::uint32_t>(second_stream.size())));

    const auto out = blfx::test::read_all(b.bytes());
    ASSERT_FALSE(out.open_error);
    ASSERT_TRUE(out.ended);
    EXPECT_TRUE(out.errors().empty());
    ASSERT_EQ(out.objects(), first.size() + second.size());
    for (std::size_t i = 0; i < first.size(); ++i) {
      ASSERT_EQ(out.events[i].bytes, first[i]) << "object " << i;
    }
    for (std::size_t i = 0; i < second.size(); ++i) {
      ASSERT_EQ(out.events[first.size() + i].bytes, second[i]) << "object " << first.size() + i;
    }
  }
}

// Damaged streams from the tests' zlib are refused by blfx with
// errc::corrupt_container, as with zlib itself (tests/hostile's container
// tests): the stream cut at every length, a non-zero byte after its end (a
// zero byte there is accepted), a declared length one byte short and one
// byte long, and a wrong Adler-32 trailer (RFC 1950 §2.2: ADLER32 of the
// uncompressed data, most significant byte first).
TEST(ZlibCross, DamagedTestZlibStreamsRefusedByBlfx) {
  record_pair("tests", "blfx");
  const auto payload = pattern(600, 31);
  const auto stream = blfx::test::zlib_compress(payload, 6);
  ASSERT_GT(stream.size(), 6u);
  const auto length = static_cast<std::uint32_t>(payload.size());

  for (std::size_t keep = 0; keep < stream.size(); ++keep) {
    SCOPED_TRACE(keep);
    blf_builder b;
    const std::vector<std::byte> cut(stream.begin(), stream.begin() + static_cast<std::ptrdiff_t>(keep));
    b.container({}, stream_container(cut, length));
    expect_refused(scan_containers(b.bytes()));
  }
  {
    SCOPED_TRACE("a non-zero byte after the stream");
    auto o = stream_container(stream, length);
    o.after_data = {std::byte{0x01}};
    blf_builder b;
    b.container({}, o);
    expect_refused(scan_containers(b.bytes()));
  }
  {
    SCOPED_TRACE("a zero byte after the stream");
    auto o = stream_container(stream, length);
    o.after_data = {std::byte{0x00}};
    blf_builder b;
    b.container({}, o);
    const auto out = scan_containers(b.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.events.size(), 1u);
    ASSERT_FALSE(out.events[0].is_error);
    EXPECT_EQ(out.events[0].payload, payload);
  }
  for (const std::uint32_t declared : {length - 1, length + 1}) {
    SCOPED_TRACE(declared);
    blf_builder b;
    b.container({}, stream_container(stream, declared));
    expect_refused(scan_containers(b.bytes()));
  }
  {
    SCOPED_TRACE("a wrong Adler-32");
    auto damaged = stream;
    std::uint32_t adler = 0;
    for (std::size_t i = damaged.size() - 4; i < damaged.size(); ++i) {
      adler = (adler << 8) | std::to_integer<std::uint32_t>(damaged[i]);
    }
    adler += 1;
    for (std::size_t i = 0; i < 4; ++i) {
      damaged[damaged.size() - 1 - i] = static_cast<std::byte>((adler >> (8 * i)) & 0xFFu);
    }
    blf_builder b;
    b.container({}, stream_container(damaged, length));
    expect_refused(scan_containers(b.bytes()));
  }
}

// blfx writes, the tests' zlib reads: one file per level 1 to 9 spanning
// several containers, and one file whose level changes before every
// container. The hand walker inflates every container with the tests' zlib
// (uncompress2, which checks the Adler-32 and refuses bytes after the
// stream's end); the payloads joined are the objects written, and each
// stream's header byte follows the level its container was written at.
TEST(ZlibCross, BlfxStreamsReadByTestZlib) {
  record_pair("blfx", "tests");
  for (int level = 1; level <= 9; ++level) {
    SCOPED_TRACE(level);
    const auto objects = mixed_objects(300000, static_cast<std::uint32_t>(level));
    blfx::writer_options o;
    o.compression_level = level;
    auto s = make_sink_writer(o);
    for (const auto& object : objects) {
      ASSERT_TRUE(write_bytes(*s, object).has_value());
    }
    ASSERT_TRUE(s->close().has_value());
    const auto walked = walk_file(s.bytes());
    ASSERT_TRUE(walked.clean) << walked.problem;
    ASSERT_GE(walked.containers.size(), 3u);
    for (const auto& c : walked.containers) {
      EXPECT_EQ(c.method, 2u);
      ASSERT_GE(c.data.size(), 2u);
      EXPECT_EQ(c.data[0], std::byte{0x78});
      EXPECT_EQ(c.data[1], header_second_byte(level));
    }
    // Every container above, the closing tail's and the final one's
    // included (written at the level in force at close); the objects are
    // the data region's stream (format-notes §8).
    const auto data = walk_file(blfx::test::data_region(s.bytes()));
    ASSERT_TRUE(data.clean) << data.problem;
    EXPECT_EQ(data.stream, concat(objects));
  }

  const std::vector<int> levels = {1, 2, 3, 4, 5, 6, 7, 8, 9, 6, 1, 6, 9, 2};
  auto s = make_sink_writer();
  std::vector<std::vector<std::byte>> all;
  for (std::size_t i = 0; i < levels.size(); ++i) {
    SCOPED_TRACE(i);
    ASSERT_TRUE(s->set_compression_level(levels[i]).has_value());
    const auto objects = mixed_objects(6000, static_cast<std::uint32_t>(100 + i));
    for (const auto& object : objects) {
      ASSERT_TRUE(write_bytes(*s, object).has_value());
      all.push_back(object);
    }
    ASSERT_TRUE(s->flush(blfx::flush_mode::container).has_value());
  }
  ASSERT_TRUE(s->close().has_value());
  // One container per level, then the empty one close() writes after the
  // last flush (format-notes §8).
  const auto walked = walk_file(blfx::test::data_region(s.bytes()));
  ASSERT_TRUE(walked.clean) << walked.problem;
  ASSERT_EQ(walked.containers.size(), levels.size() + 1);
  EXPECT_EQ(walked.containers.back().declared_length, 0u);
  for (std::size_t i = 0; i < levels.size(); ++i) {
    SCOPED_TRACE(i);
    const auto& c = walked.containers[i];
    EXPECT_EQ(c.method, 2u);
    ASSERT_GE(c.data.size(), 2u);
    EXPECT_EQ(c.data[0], std::byte{0x78});
    EXPECT_EQ(c.data[1], header_second_byte(levels[i]));
  }
  EXPECT_EQ(walked.stream, concat(all));
}
