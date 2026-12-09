// blfx::writer through its public API: the provisional header, containers,
// their split, levels and pads, the header rewrite at close, setters,
// flushing, statistics and the object refusals (docs/format-notes.md §2,
// §3, §4, §7, §8). Every expected byte is worked out here by hand; the
// containers are walked by the test's own walker and the objects read back
// through blfx::reader.
#include "blf_builder.hpp"
#include "failing_sink.hpp"
#include "object_read.hpp"
#include "writer_helpers.hpp"

#include <blfx/object.hpp>
#include <blfx/objects/can.hpp>
#include <blfx/objects/ethernet.hpp>
#include <blfx/reader.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {

using blfx::errc;
using blfx::flush_mode;
using blfx::system_time;
using blfx::writer;
using blfx::writer_options;
using blfx::test::make_object;
using blfx::test::make_sink_writer;
using blfx::test::read_le;
using blfx::test::read_time;
using blfx::test::time_text;
using blfx::test::timed_object;
using blfx::test::data_containers;
using blfx::test::data_region;
using blfx::test::walk_file;
using blfx::test::write_bytes;

// 2021-03-09 13:14:15.678, a Tuesday (day of week 2).
const system_time start_tuesday{2021, 3, 2, 9, 13, 14, 15, 678};

std::vector<std::byte> concat(const std::vector<std::vector<std::byte>>& parts) {
  std::vector<std::byte> out;
  for (const auto& p : parts) {
    out.insert(out.end(), p.begin(), p.end());
  }
  return out;
}

// The 144-byte header written by hand: every field at its offset
// (format-notes §2), the rest zero.
struct hand_header {
  std::vector<std::byte> b = std::vector<std::byte>(144);
  void put(std::size_t off, std::uint64_t v, int width) {
    for (int i = 0; i < width; ++i) {
      b[off + static_cast<std::size_t>(i)] = static_cast<std::byte>((v >> (8 * i)) & 0xFF);
    }
  }
  void time(std::size_t off, const system_time& t) {
    const std::uint16_t f[8] = {t.year, t.month, t.day_of_week, t.day, t.hour, t.minute, t.second, t.millisecond};
    for (int i = 0; i < 8; ++i) {
      put(off + 2 * static_cast<std::size_t>(i), f[i], 2);
    }
  }
  hand_header() {
    b[0] = std::byte{'L'};
    b[1] = std::byte{'O'};
    b[2] = std::byte{'G'};
    b[3] = std::byte{'G'};
    put(4, 144, 4);
  }
};

std::vector<std::byte> first144(const std::vector<std::byte>& file) {
  return std::vector<std::byte>(file.begin(), file.begin() + 144);
}

}  // namespace

// create() writes the provisional header at once: the signature, length
// 144, the version number, the level byte and the application values;
// every statistic and both times zero. It reads as a file with no object
// that was never closed.
TEST(Writer, ProvisionalHeaderAtCreate) {
  writer_options o;
  o.application_id = 5;
  o.application_major = 1;
  o.application_minor = 2;
  o.application_build = 3;
  o.measurement_start = start_tuesday;
  auto s = make_sink_writer(o);
  hand_header h;
  h.put(8, 5050600, 4);
  h.put(0x0C, 5, 1);
  h.put(0x0D, 6, 1);
  h.put(0x0E, 1, 1);
  h.put(0x0F, 2, 1);
  h.put(0x24, 3, 1);
  ASSERT_EQ(s.bytes().size(), 144u);
  EXPECT_EQ(s.bytes(), h.b);
  const auto out = blfx::test::read_all(s.bytes());
  ASSERT_FALSE(out.open_error.has_value());
  EXPECT_TRUE(out.ended);
  EXPECT_EQ(out.objects(), 0u);
  auto r = blfx::reader::open(blfx::make_memory_source(s.bytes()));
  ASSERT_TRUE(r.has_value());
  EXPECT_FALSE(r.value().info().closed);

  // A level above 9 is written as 9.
  writer_options high;
  high.compression_level = 12;
  auto t = make_sink_writer(high);
  EXPECT_EQ(read_le(t.bytes(), 0x0D, 1), 9u);
}

// A container is written with its osz mod 4 pad bytes in the same write: a
// flush that writes a container of osz 89 leaves 144 + 89 + 1 bytes, the
// last a zero pad byte, before close() (format-notes §4, §8).
TEST(Writer, PadWrittenWithContainer) {
  writer_options o;
  o.compression_level = 0;
  auto s = make_sink_writer(o);
  ASSERT_TRUE(write_bytes(*s, make_object(86, 57, 1)).has_value());
  ASSERT_TRUE(s->flush(flush_mode::container).has_value());
  ASSERT_EQ(s.bytes().size(), 144u + 89u + 1u);
  EXPECT_EQ(s.bytes().back(), std::byte{0});
  const auto walked = walk_file(data_region(s.bytes()));
  ASSERT_TRUE(walked.clean) << walked.problem;
  ASSERT_EQ(walked.containers.size(), 1u);
  EXPECT_EQ(walked.containers[0].object_size, 89u);
  EXPECT_EQ(walked.containers[0].pad, 1u);
  // Never closed, it still reads whole.
  const auto out = blfx::test::read_all(s.bytes());
  EXPECT_TRUE(out.ended);
  EXPECT_EQ(out.objects(), 1u);
}

// The 300067-byte object of format-notes §4 (a padded type, so 300070
// stream bytes) is cut into containers of 131072 + 131072 + 37926
// uncompressed bytes, stored and compressed alike, and reads back whole.
TEST(Writer, ContainerSplit131072) {
  const auto big = make_object(72, 300067, 3);
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    writer_options o;
    o.compression_level = level;
    auto s = make_sink_writer(o);
    ASSERT_TRUE(write_bytes(*s, big).has_value());
    ASSERT_TRUE(s->close().has_value());
    const auto walked = walk_file(data_region(s.bytes()));
    ASSERT_TRUE(walked.clean) << walked.problem;
    ASSERT_EQ(walked.containers.size(), 3u);
    EXPECT_EQ(walked.containers[0].declared_length, 131072u);
    EXPECT_EQ(walked.containers[1].declared_length, 131072u);
    EXPECT_EQ(walked.containers[2].declared_length, 37926u);
    std::vector<std::byte> want = big;
    want.resize(want.size() + 3);
    EXPECT_EQ(walked.stream, want);
    for (const auto& c : walked.containers) {
      EXPECT_TRUE(c.zero_fields);
      EXPECT_TRUE(c.pad_zero);
      EXPECT_EQ(c.method, level == 0 ? 0u : 2u);
    }
    const auto out = blfx::test::read_all(s.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.objects(), 1u);
    EXPECT_EQ(out.events[0].bytes, big);
  }
}

// The bytes of one stored container, assembled by hand: the 32-byte header
// (format-notes §4: "LOBJ", header size 16, header version 1, object size
// 32 + payload, type 10, method 0, the reserved +18, +20 and +28 zero, +24
// the payload length), the payload, then osz mod 4 zero pad bytes.
namespace {
std::vector<std::byte> stored_container_image(const std::vector<std::byte>& payload) {
  std::vector<std::byte> out;
  const auto put = [&](std::uint64_t v, int width) {
    for (int i = 0; i < width; ++i) {
      out.push_back(static_cast<std::byte>((v >> (8 * i)) & 0xFF));
    }
  };
  const std::uint64_t object_size = 32 + payload.size();
  put(0x4A424F4C, 4);  // "LOBJ"
  put(16, 2);
  put(1, 2);
  put(object_size, 4);
  put(10, 4);
  put(0, 2);  // method 0: stored
  put(0, 2);
  put(0, 4);
  put(payload.size(), 4);
  put(0, 4);
  out.insert(out.end(), payload.begin(), payload.end());
  out.insert(out.end(), static_cast<std::size_t>(object_size % 4), std::byte{0});
  return out;
}
}  // namespace

// Level 0: every byte after the 144-byte header is the hand-assembled image
// of its stored containers, after a flush (one container of 97 payload
// bytes, osz 129, one pad byte) and again after close (a second container
// of 59 bytes, osz 91, three pad bytes) (format-notes §4, §8).
TEST(Writer, StoredContainersMatchHandImage) {
  writer_options o;
  o.compression_level = 0;
  auto s = make_sink_writer(o);
  const auto a = make_object(86, 57, 1);
  const auto b = make_object(86, 40, 2);
  const auto c = make_object(86, 59, 3);
  ASSERT_TRUE(write_bytes(*s, a).has_value());
  ASSERT_TRUE(write_bytes(*s, b).has_value());
  ASSERT_TRUE(s->flush(flush_mode::container).has_value());
  auto want = stored_container_image(concat({a, b}));
  ASSERT_EQ(want.size(), 129u + 1u);
  ASSERT_GE(s.bytes().size(), 144u);
  EXPECT_EQ(data_containers(s.bytes()), want);
  ASSERT_TRUE(write_bytes(*s, c).has_value());
  ASSERT_TRUE(s->close().has_value());
  const auto second = stored_container_image(c);
  ASSERT_EQ(second.size(), 91u + 3u);
  want.insert(want.end(), second.begin(), second.end());
  ASSERT_GE(s.bytes().size(), 144u);
  EXPECT_EQ(data_containers(s.bytes()), want);
}

// Level 0 at the container boundary: a payload of exactly 131072 bytes is
// one container with no pad and no empty container after it; two objects
// straddling the boundary give 131072 + 128 (format-notes §4).
TEST(Writer, StoredContainerExactlyFullAndStraddling) {
  writer_options o;
  o.compression_level = 0;
  {
    auto s = make_sink_writer(o);
    const auto full = make_object(86, 131072, 4);
    ASSERT_TRUE(write_bytes(*s, full).has_value());
    ASSERT_TRUE(s->close().has_value());
    ASSERT_EQ(data_region(s.bytes()).size(), 144u + 32u + 131072u);
    EXPECT_EQ(read_le(s.bytes(), 0x48, 8), 144u + 32u + 131072u);  // no empty container after the full one
    EXPECT_EQ(data_containers(s.bytes()), stored_container_image(full));
    const auto out = blfx::test::read_all(s.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.objects(), 1u);
    EXPECT_EQ(out.events[0].bytes, full);
  }
  {
    auto s = make_sink_writer(o);
    const auto first = make_object(86, 131000, 5);
    const auto second = make_object(86, 200, 6);
    ASSERT_TRUE(write_bytes(*s, first).has_value());
    ASSERT_TRUE(write_bytes(*s, second).has_value());
    ASSERT_TRUE(s->close().has_value());
    const auto stream = concat({first, second});
    auto want = stored_container_image(std::vector<std::byte>(stream.begin(), stream.begin() + 131072));
    const auto tail = stored_container_image(std::vector<std::byte>(stream.begin() + 131072, stream.end()));
    want.insert(want.end(), tail.begin(), tail.end());
    ASSERT_GE(s.bytes().size(), 144u);
    EXPECT_EQ(data_containers(s.bytes()), want);
    const auto out = blfx::test::read_all(s.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.objects(), 2u);
    EXPECT_EQ(out.events[0].bytes, first);
    EXPECT_EQ(out.events[1].bytes, second);
  }
}

// Level 0: a full container of non-zero payload, then a short one of 59
// bytes. The short container's object size (+8) and payload length (+24)
// are its own (91 and 59, not 131104 and 131072), and its three pad bytes
// are zero, not the earlier container's payload bytes at the same place
// (format-notes §4, §8).
TEST(Writer, ShortStoredContainerAfterFullOne) {
  writer_options o;
  o.compression_level = 0;
  auto s = make_sink_writer(o);
  const auto full = make_object(86, 131072, 7);
  const auto short_one = make_object(86, 59, 8);
  // The full container's payload bytes 59 to 61 lie where the short
  // container's pad goes; they must be non-zero for the pad check to mean
  // anything.
  for (std::size_t i = 59; i < 62; ++i) {
    ASSERT_NE(full[i], std::byte{0}) << i;
  }
  ASSERT_TRUE(write_bytes(*s, full).has_value());
  ASSERT_TRUE(write_bytes(*s, short_one).has_value());
  ASSERT_TRUE(s->close().has_value());
  const std::size_t first = 144;
  const std::size_t second = first + 32 + 131072;
  ASSERT_EQ(data_region(s.bytes()).size(), second + 91u + 3u);
  EXPECT_EQ(read_le(s.bytes(), first + 8, 4), 32u + 131072u);
  EXPECT_EQ(read_le(s.bytes(), first + 24, 4), 131072u);
  EXPECT_EQ(read_le(s.bytes(), second + 8, 4), 91u);
  EXPECT_EQ(read_le(s.bytes(), second + 24, 4), 59u);
  for (std::size_t i = second + 91; i < second + 94; ++i) {
    EXPECT_EQ(s.bytes()[i], std::byte{0}) << i;
  }
  auto want = stored_container_image(full);
  const auto tail = stored_container_image(short_one);
  want.insert(want.end(), tail.begin(), tail.end());
  EXPECT_EQ(data_containers(s.bytes()), want);
}

// Level 0 stores (method 0, declared length = stored bytes); levels 1 to 9
// write one zlib stream (method 2) whose header bytes are 78 01 (1), 78 5E
// (2 to 5), 78 9C (6), 78 DA (7 to 9); level 10 acts as 9, header byte 0x0D
// included (format-notes §4).
TEST(Writer, LevelsAndZlibHeaders) {
  struct row {
    int level;
    std::uint8_t second;
    std::uint8_t header_level;
  };
  const row rows[] = {{1, 0x01, 1}, {2, 0x5E, 2}, {3, 0x5E, 3}, {5, 0x5E, 5}, {6, 0x9C, 6},
                      {7, 0xDA, 7}, {8, 0xDA, 8}, {9, 0xDA, 9}, {10, 0xDA, 9}};
  std::vector<std::vector<std::byte>> objects;
  for (std::uint32_t i = 0; i < 3000; ++i) {
    objects.push_back(make_object(86, 56, i + 1));
  }
  const auto stream = concat(objects);
  for (const row& r : rows) {
    SCOPED_TRACE(r.level);
    writer_options o;
    o.compression_level = r.level;
    auto s = make_sink_writer(o);
    for (const auto& obj : objects) {
      ASSERT_TRUE(write_bytes(*s, obj).has_value());
    }
    ASSERT_TRUE(s->close().has_value());
    EXPECT_EQ(read_le(s.bytes(), 0x0D, 1), r.header_level);
    const auto walked = walk_file(data_region(s.bytes()));
    ASSERT_TRUE(walked.clean) << walked.problem;
    ASSERT_EQ(walked.containers.size(), 2u);
    for (const auto& c : walked.containers) {
      EXPECT_EQ(c.method, 2u);
      ASSERT_GE(c.data.size(), 2u);
      EXPECT_EQ(c.data[0], std::byte{0x78});
      EXPECT_EQ(c.data[1], std::byte{r.second});
    }
    EXPECT_EQ(walked.stream, stream);
  }
  writer_options o;
  o.compression_level = 0;
  auto s = make_sink_writer(o);
  for (const auto& obj : objects) {
    ASSERT_TRUE(write_bytes(*s, obj).has_value());
  }
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(read_le(s.bytes(), 0x0D, 1), 0u);
  const auto walked = walk_file(data_region(s.bytes()));
  ASSERT_TRUE(walked.clean) << walked.problem;
  ASSERT_EQ(walked.containers.size(), 2u);
  EXPECT_EQ(walked.containers[0].object_size, 32u + 131072u);
  for (const auto& c : walked.containers) {
    EXPECT_EQ(c.method, 0u);
    EXPECT_EQ(c.declared_length, c.data.size());
  }
  EXPECT_EQ(walked.stream, stream);
}

// The level changes between containers, back and forth across zlib's fast
// levels (1 to 3) and its slow ones (4 to 9) and to and from level 0: each
// container is written at the level set before the flush that writes it,
// with the method and zlib header bytes of format-notes §4 for that level,
// and every container inflates to its declared length and reads back whole.
TEST(Writer, LevelSwitchesAcrossContainers) {
  const int levels[] = {6, 1, 6, 9, 2, 0, 4, 1, 7, 3, 0, 5, 9, 2, 8, 6};
  const auto zlib_second = [](int level) -> std::uint8_t {
    if (level == 1) {
      return 0x01;
    }
    if (level <= 5) {
      return 0x5E;
    }
    return level == 6 ? 0x9C : 0xDA;
  };
  auto s = make_sink_writer();
  std::vector<std::vector<std::byte>> objects;
  std::uint32_t seed = 1;
  for (const int level : levels) {
    ASSERT_TRUE(s->set_compression_level(level).has_value());
    for (int i = 0; i < 400; ++i) {  // 400 x 56 bytes: one container each
      objects.push_back(make_object(86, 56, seed++));
      ASSERT_TRUE(write_bytes(*s, objects.back()).has_value());
    }
    ASSERT_TRUE(s->flush(flush_mode::container).has_value());
  }
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(read_le(s.bytes(), 0x0D, 1), 6u);
  const auto walked = walk_file(data_region(s.bytes()));
  ASSERT_TRUE(walked.clean) << walked.problem;
  // One container per level, then the empty one close() writes after the
  // last flush (format-notes §8).
  ASSERT_EQ(walked.containers.size(), std::size(levels) + 1);
  EXPECT_EQ(walked.containers.back().declared_length, 0u);
  for (std::size_t i = 0; i < std::size(levels); ++i) {
    SCOPED_TRACE("container " + std::to_string(i) + " at level " + std::to_string(levels[i]));
    const auto& c = walked.containers[i];
    EXPECT_EQ(c.declared_length, 400u * 56u);
    if (levels[i] == 0) {
      EXPECT_EQ(c.method, 0u);
    } else {
      EXPECT_EQ(c.method, 2u);
      ASSERT_GE(c.data.size(), 2u);
      EXPECT_EQ(c.data[0], std::byte{0x78});
      EXPECT_EQ(c.data[1], std::byte{zlib_second(levels[i])});
    }
  }
  EXPECT_EQ(walked.stream, concat(objects));
  const auto out = blfx::test::read_all(s.bytes());
  ASSERT_TRUE(out.ended);
  EXPECT_TRUE(out.errors().empty());
  const auto got = out.object_events();
  ASSERT_EQ(got.size(), objects.size());
  for (std::size_t i = 0; i < got.size(); ++i) {
    ASSERT_EQ(got[i].bytes, objects[i]) << i;
  }
}

// The test's own container walker refuses what the reader would also
// refuse or tolerate: a stored container whose +24 is not its stored length,
// and a zlib container with a byte after the end of its stream.
TEST(WalkFile, RefusesLengthMismatchAndBytesAfterStream) {
  const auto payload = blfx::test::pattern(100, 7);
  {
    blfx::test::blf_builder b;
    blfx::test::container_options c;
    c.declared_length = 101;
    b.container(payload, c);
    const auto walked = walk_file(b.bytes());
    EXPECT_FALSE(walked.clean);
  }
  {
    blfx::test::blf_builder b;
    blfx::test::container_options c;
    c.level = 6;
    c.after_data = {std::byte{0}};
    b.container(payload, c);
    const auto walked = walk_file(b.bytes());
    EXPECT_FALSE(walked.clean);
  }
  {
    blfx::test::blf_builder b;
    blfx::test::container_options stored_c;
    b.container(payload, stored_c);
    blfx::test::container_options zlib_c;
    zlib_c.level = 6;
    b.container(payload, zlib_c);
    const auto walked = walk_file(b.bytes());
    EXPECT_TRUE(walked.clean) << walked.problem;
    EXPECT_EQ(walked.containers.size(), 2u);
  }
}

// 0x18 counts 144 plus 32 plus each container's uncompressed payload, not
// the pads (format-notes §2): stored containers of osz 230 (pad 2) and 87
// (pad 3) give a data region of 466 bytes counted 144 + 230 + 87 = 461; the
// closing tail container (osz 148, no pad) and the empty final container
// (32) follow (format-notes §8, §15): 0x18 = 461 + 148 + 32 = 641, file 646.
TEST(Writer, Header0x18CountsNoPad) {
  writer_options o;
  o.compression_level = 0;
  auto s = make_sink_writer(o);
  ASSERT_TRUE(write_bytes(*s, make_object(86, 198, 1)).has_value());
  ASSERT_TRUE(s->flush(flush_mode::container).has_value());
  ASSERT_TRUE(write_bytes(*s, make_object(86, 55, 2)).has_value());
  ASSERT_TRUE(s->close().has_value());
  ASSERT_EQ(data_region(s.bytes()).size(), 466u);
  ASSERT_EQ(s.bytes().size(), 646u);
  EXPECT_EQ(read_le(s.bytes(), 0x10, 8), 646u);
  EXPECT_EQ(read_le(s.bytes(), 0x18, 8), 641u);
  EXPECT_EQ(read_le(s.bytes(), 0x20, 4), 2u);
}

// close() rewrites all 144 bytes: hand-written expected image.
TEST(Writer, CloseRewritesHeader) {
  writer_options o;
  o.compression_level = 0;
  o.application_id = 5;
  o.application_major = 1;
  o.application_minor = 2;
  o.application_build = 3;
  o.measurement_start = start_tuesday;
  auto s = make_sink_writer(o);
  for (std::uint64_t ms = 1; ms <= 3; ++ms) {
    ASSERT_TRUE(write_bytes(*s, timed_object(86, 56, 2, ms * 1000000, static_cast<std::uint32_t>(ms))).has_value());
  }
  ASSERT_TRUE(s->close().has_value());
  hand_header h;
  h.put(0x08, 5050600, 4);
  h.put(0x0C, 5, 1);
  h.put(0x0D, 0, 1);
  h.put(0x0E, 1, 1);
  h.put(0x0F, 2, 1);
  // Data: 144 + 32 + 3 x 56, osz 200, no pad: 344; then the closing tail
  // container (osz 148) and the empty final container (32) (format-notes
  // §8, §15).
  h.put(0x10, 524, 8);
  h.put(0x18, 524, 8);
  h.put(0x20, 3, 4);
  h.put(0x48, 344, 8);
  h.put(0x50, 148, 4);
  h.put(0x54, 32, 4);
  h.put(0x24, 3, 1);
  h.time(0x28, start_tuesday);
  h.time(0x38, system_time{2021, 3, 2, 9, 13, 14, 15, 681});  // the last object, 3 ms
  ASSERT_EQ(s.bytes().size(), 524u);
  EXPECT_EQ(first144(s.bytes()), h.b);
  auto r = blfx::reader::open(blfx::make_memory_source(s.bytes()));
  ASSERT_TRUE(r.has_value());
  EXPECT_TRUE(r.value().info().closed);
  EXPECT_EQ(r.value().info().object_count, 3u);
}

// No object: the header, one empty data container, the closing tail and an
// empty final container, 356 bytes at level 0 (0x10 = 0x18 = 356, 0x20 = 0;
// format-notes §8); 0x28 holds the start as set, 0x38 the start with its day of week
// recomputed, zeros for a start that fails the check, both zero without a
// start (format-notes §3).
TEST(Writer, CloseWithNoObject) {
  struct row {
    std::optional<system_time> start;
    system_time want_0x38;
  };
  const system_time friday_label{2021, 3, 5, 9, 13, 14, 15, 678};
  const system_time month13{2021, 13, 5, 9, 13, 14, 15, 678};
  const row rows[] = {{friday_label, start_tuesday},
                      {month13, blfx::test::zero_time},
                      {std::nullopt, blfx::test::zero_time}};
  for (const row& r : rows) {
    SCOPED_TRACE(r.start ? time_text(*r.start) : "no start");
    writer_options o;
    o.compression_level = 0;
    o.measurement_start = r.start;
    auto s = make_sink_writer(o);
    ASSERT_TRUE(s->close().has_value());
    ASSERT_EQ(s.bytes().size(), 356u);
    EXPECT_EQ(read_le(s.bytes(), 0x10, 8), 356u);
    EXPECT_EQ(read_le(s.bytes(), 0x18, 8), 356u);
    EXPECT_EQ(read_le(s.bytes(), 0x20, 4), 0u);
    EXPECT_EQ(time_text(read_time(s.bytes(), 0x28)), time_text(r.start.value_or(blfx::test::zero_time)));
    EXPECT_EQ(time_text(read_time(s.bytes(), 0x38)), time_text(r.want_0x38));
  }
}

// A last object shorter than 32 bytes carries no timestamp: 0x38 = start +
// 0, and nothing past its bytes is read (each object here lives in an
// allocation of exactly its size, so a read past it is a heap overflow a
// sanitizer reports; format-notes §3).
TEST(Writer, ShortLastObject0x38) {
  for (const std::uint32_t size : {16u, 24u}) {
    SCOPED_TRACE(size);
    writer_options o;
    o.measurement_start = start_tuesday;
    auto s = make_sink_writer(o);
    ASSERT_TRUE(write_bytes(*s, timed_object(86, 56, 2, 1500000)).has_value());
    const auto image = timed_object(200, size, 2, 999999999, 7);  // flags 2 at +16 when size is 24
    auto exact = std::make_unique<std::byte[]>(size);
    std::copy(image.begin(), image.end(), exact.get());
    auto view = blfx::object_view::from_bytes(std::span<const std::byte>{exact.get(), size});
    ASSERT_TRUE(view.has_value());
    ASSERT_TRUE(s->write(view.value()).has_value());
    ASSERT_TRUE(s->close().has_value());
    EXPECT_EQ(time_text(read_time(s.bytes(), 0x38)), time_text(start_tuesday));
    EXPECT_EQ(read_le(s.bytes(), 0x20, 4), 2u);
  }
}

// Setters called after objects were written still reach the header at
// close. A new level applies to the container already holding bytes: the
// flush after the change writes it at 9 (78 DA), the object written before
// the change included, as is the next one; the header's level byte holds 9
// (format-notes §4, §8).
TEST(Writer, SettersAfterWritesApplyAtClose) {
  auto s = make_sink_writer();
  ASSERT_TRUE(write_bytes(*s, make_object(86, 56, 1)).has_value());
  EXPECT_EQ(read_le(s.bytes(), 0x0C, 4), 0x00000600u);  // id 0, level 6, major 0, minor 0
  ASSERT_TRUE(s->set_application(9, 8, 7, 4).has_value());
  ASSERT_TRUE(s->set_compression_level(9).has_value());
  ASSERT_TRUE(s->set_measurement_start(start_tuesday).has_value());
  ASSERT_TRUE(write_bytes(*s, make_object(86, 56, 2)).has_value());
  ASSERT_TRUE(s->flush(flush_mode::container).has_value());
  ASSERT_TRUE(write_bytes(*s, timed_object(86, 56, 2, 2000000)).has_value());
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(read_le(s.bytes(), 0x0C, 1), 9u);
  EXPECT_EQ(read_le(s.bytes(), 0x0D, 1), 9u);
  EXPECT_EQ(read_le(s.bytes(), 0x0E, 1), 8u);
  EXPECT_EQ(read_le(s.bytes(), 0x0F, 1), 7u);
  EXPECT_EQ(read_le(s.bytes(), 0x24, 1), 4u);
  EXPECT_EQ(time_text(read_time(s.bytes(), 0x28)), time_text(start_tuesday));
  EXPECT_EQ(time_text(read_time(s.bytes(), 0x38)), time_text(system_time{2021, 3, 2, 9, 13, 14, 15, 680}));
  const auto walked = walk_file(data_region(s.bytes()));
  ASSERT_TRUE(walked.clean) << walked.problem;
  ASSERT_EQ(walked.containers.size(), 2u);
  EXPECT_EQ(walked.containers[0].data[1], std::byte{0xDA});
  EXPECT_EQ(walked.containers[0].declared_length, 112u);
  EXPECT_EQ(walked.containers[1].data[1], std::byte{0xDA});
}

TEST(Writer, NegativeLevelInvalidArgument) {
  writer_options o;
  o.compression_level = -1;
  auto made = writer::create(std::make_unique<blfx::memory_sink>(), o);
  ASSERT_FALSE(made.has_value());
  EXPECT_EQ(made.error().code, errc::invalid_argument);
  auto s = make_sink_writer();
  auto r = s->set_compression_level(-1);
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_argument);
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(read_le(s.bytes(), 0x0D, 1), 6u);
}

TEST(Writer, WideWidthNot2Or4InvalidArgument) {
  for (const int width : {0, 1, 3, 8, -2}) {
    writer_options o;
    o.wide_char_width = width;
    auto made = writer::create(std::make_unique<blfx::memory_sink>(), o);
    ASSERT_FALSE(made.has_value()) << width;
    EXPECT_EQ(made.error().code, errc::invalid_argument);
  }
  for (const int width : {2, 4}) {
    writer_options o;
    o.wide_char_width = width;
    EXPECT_TRUE(writer::create(std::make_unique<blfx::memory_sink>(), o).has_value()) << width;
  }
}

// A null sink and a sink that already holds bytes are refused.
TEST(Writer, SinkRefusals) {
  auto null_sink = writer::create(std::unique_ptr<blfx::byte_sink>{});
  ASSERT_FALSE(null_sink.has_value());
  EXPECT_EQ(null_sink.error().code, errc::invalid_argument);
  auto used = std::make_unique<blfx::memory_sink>();
  const std::byte one[1] = {std::byte{1}};
  ASSERT_TRUE(used->write(one).has_value());
  auto made = writer::create(std::move(used));
  ASSERT_FALSE(made.has_value());
  EXPECT_EQ(made.error().code, errc::invalid_argument);
}

TEST(Writer, WriteAfterCloseInvalidState) {
  auto s = make_sink_writer();
  ASSERT_TRUE(s->close().has_value());
  const auto obj = make_object(86, 56, 1);
  auto w = write_bytes(*s, obj);
  ASSERT_FALSE(w.has_value());
  EXPECT_EQ(w.error().code, errc::invalid_state);
  EXPECT_EQ(s->flush(flush_mode::both).error().code, errc::invalid_state);
  EXPECT_EQ(s->set_application(1, 1, 1, 1).error().code, errc::invalid_state);
  EXPECT_EQ(s->set_compression_level(1).error().code, errc::invalid_state);
  EXPECT_EQ(s->set_measurement_start(start_tuesday).error().code, errc::invalid_state);

  // A moved-from writer.
  auto t = make_sink_writer();
  writer moved = std::move(*t);
  auto m = write_bytes(*t, obj);
  ASSERT_FALSE(m.has_value());
  EXPECT_EQ(m.error().code, errc::invalid_state);
  EXPECT_EQ(t->close().error().code, errc::invalid_state);
  EXPECT_EQ(t->statistics().object_count, 0u);
  EXPECT_FALSE(t->statistics().closed);
  EXPECT_FALSE(t->statistics().time_zone.has_value());
  ASSERT_TRUE(write_bytes(moved, obj).has_value());
  ASSERT_TRUE(moved.close().has_value());
  EXPECT_EQ(read_le(t.bytes(), 0x20, 4), 1u);
}

// A second close() does nothing and returns the first one's result.
TEST(Writer, CloseIdempotent) {
  auto s = make_sink_writer();
  ASSERT_TRUE(write_bytes(*s, make_object(86, 56, 1)).has_value());
  ASSERT_TRUE(s->close().has_value());
  const auto after_first = s.bytes();
  const int rewrites = s.state->rewrites;
  EXPECT_TRUE(s->close().has_value());
  EXPECT_EQ(s.bytes(), after_first);
  EXPECT_EQ(s.state->rewrites, rewrites);
}

// The destructor closes a writer that was not closed, and swallows what
// close() reports or throws; a close() that throws is called once more
// (format-notes §8), so an always-throwing rewrite is tried twice.
TEST(Writer, DestructorClosesWithoutThrow) {
  auto state = std::make_shared<blfx::test::sink_state>();
  {
    auto made = writer::create(std::make_unique<blfx::test::failing_sink>(state));
    ASSERT_TRUE(made.has_value());
    ASSERT_TRUE(write_bytes(made.value(), make_object(86, 56, 1)).has_value());
  }
  EXPECT_EQ(read_le(state->bytes, 0x10, 8), state->bytes.size());
  EXPECT_EQ(read_le(state->bytes, 0x20, 4), 1u);
  const auto out = blfx::test::read_all(state->bytes);
  EXPECT_TRUE(out.ended);
  EXPECT_EQ(out.objects(), 1u);

  auto throwing = std::make_shared<blfx::test::sink_state>();
  EXPECT_NO_THROW({
    auto made = writer::create(std::make_unique<blfx::test::failing_sink>(throwing));
    ASSERT_TRUE(made.has_value());
    throwing->throw_write_at = true;
  });
  EXPECT_EQ(throwing->rewrites, 2);
}

// Type 10 (a log container) is refused unless allowed; allowed, it is
// written as it is, with no pad (format-notes §7, §8).
TEST(Writer, Type10RefusedByDefault) {
  auto s = make_sink_writer();
  auto w = write_bytes(*s, make_object(10, 48, 1));
  ASSERT_FALSE(w.has_value());
  EXPECT_EQ(w.error().code, errc::invalid_object);
  EXPECT_EQ(s->statistics().object_count, 0u);
  EXPECT_EQ(s->statistics().uncompressed_size, 144u);
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(blfx::test::no_object_file_problem(s.bytes()), "");
}

TEST(Writer, Type10AllowedWithOption) {
  writer_options o;
  o.allow_container_objects = true;
  o.compression_level = 0;
  auto s = make_sink_writer(o);
  const auto ten = make_object(10, 49, 1);
  const auto after = make_object(86, 56, 2);
  ASSERT_TRUE(write_bytes(*s, ten).has_value());
  ASSERT_TRUE(write_bytes(*s, after).has_value());
  ASSERT_TRUE(s->close().has_value());
  const auto walked = walk_file(data_region(s.bytes()));
  ASSERT_TRUE(walked.clean) << walked.problem;
  EXPECT_EQ(walked.stream, concat({ten, after}));
  const auto out = blfx::test::read_all(s.bytes());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.objects(), 2u);
  EXPECT_EQ(out.events[0].type, 10u);
  EXPECT_EQ(out.events[0].bytes, ten);
  EXPECT_EQ(out.events[1].bytes, after);
}

// The fixed-size types of the 2026 editions (108, 134, 136, 137, 138, 141)
// are unpadded: written as an object_view of the odd size 41, each is
// followed directly by the next object, and both read back (format-notes
// §7).
TEST(Writer, Fixed2026TypesUnpaddedAtOddSize) {
  for (const std::uint32_t type : {108u, 134u, 136u, 137u, 138u, 141u}) {
    SCOPED_TRACE(type);
    writer_options o;
    o.compression_level = 0;
    auto s = make_sink_writer(o);
    const auto odd = make_object(type, 41, 1);
    const auto after = make_object(86, 56, 2);
    ASSERT_TRUE(write_bytes(*s, odd).has_value());
    ASSERT_TRUE(write_bytes(*s, after).has_value());
    ASSERT_TRUE(s->close().has_value());
    const auto walked = walk_file(data_region(s.bytes()));
    ASSERT_TRUE(walked.clean) << walked.problem;
    EXPECT_EQ(walked.stream, concat({odd, after}));
    const auto out = blfx::test::read_all(s.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.objects(), 2u);
    EXPECT_EQ(out.events[0].bytes, odd);
    EXPECT_EQ(out.events[0].flags, blfx::object_flags::none);
    EXPECT_EQ(out.events[1].bytes, after);
  }
}

// A struct whose encoding is exactly `image`, whatever it holds.
struct raw_encoding {
  const std::vector<std::byte>* image = nullptr;
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const {
    return std::uint64_t{image->size()};
  }
  blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options&) const {
    std::copy(image->begin(), image->end(), out.begin());
    return {};
  }
};

// A typed write checks the encoded bytes as write(object_view) checks an
// object: fewer than 16 bytes, no "LOBJ", a size field below 16 or other
// than the encoded size, and a type-10 object without
// allow_container_objects are each refused with errc::invalid_object,
// nothing written, the writer still usable.
TEST(Writer, TypedWriteChecksTheEncodedBytes) {
  const auto good = make_object(86, 56, 3);
  const auto whole16 = make_object(200, 16, 4);
  std::vector<std::vector<std::byte>> bad;
  bad.emplace_back(whole16.begin(), whole16.begin() + 15);
  blfx::test::object_options no_lobj;
  no_lobj.signature = "LOBK";
  bad.push_back(make_object(86, 56, 5, no_lobj));
  for (const std::uint32_t size : {0u, 15u, 16u, 40u, 55u, 57u, 0xFFFFFFFFu}) {
    blfx::test::object_options field;
    field.object_size = size;
    bad.push_back(make_object(86, 56, 6, field));
  }
  bad.push_back(make_object(10, 48, 7));

  auto s = make_sink_writer();
  for (std::size_t i = 0; i < bad.size(); ++i) {
    raw_encoding e{&bad[i]};
    auto r = s->write(e);
    ASSERT_FALSE(r.has_value()) << i;
    EXPECT_EQ(r.error().code, errc::invalid_object) << i;
    EXPECT_EQ(s->statistics().object_count, 0u) << i;
    EXPECT_EQ(s->statistics().uncompressed_size, 144u) << i;
  }
  raw_encoding g{&good};
  ASSERT_TRUE(s->write(g).has_value());
  ASSERT_TRUE(s->close().has_value());
  const auto out = blfx::test::read_all(s.bytes());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.objects(), 1u);
  EXPECT_EQ(out.events[0].bytes, good);

  // Allowed, the type-10 object is written as it is.
  writer_options o;
  o.allow_container_objects = true;
  auto t = make_sink_writer(o);
  raw_encoding ten{&bad.back()};
  ASSERT_TRUE(t->write(ten).has_value());
  ASSERT_TRUE(t->close().has_value());
  const auto out10 = blfx::test::read_all(t.bytes());
  ASSERT_TRUE(out10.ended);
  ASSERT_EQ(out10.objects(), 1u);
  EXPECT_EQ(out10.events[0].bytes, bad.back());
}

// An object of 32 bytes or more whose exact time offset reaches 2^63 ns
// (format-notes §3 step 2, §8; the cases and their worked values:
// time_offset_cases()) is refused by write(object_view) and by a typed
// write, each with errc::invalid_object, nothing written, the writer not
// failed: a later object is written. Every other case is written as it is.
// A 20-byte object whose bytes from +16 are all 0xFF carries no timestamp
// and is written.
TEST(Writer, TimeOffsetReaching2To63Refused) {
  for (const auto& c : blfx::test::time_offset_cases()) {
    SCOPED_TRACE(::testing::Message() << c.flags << " " << c.raw);
    auto s = make_sink_writer();
    const auto first = make_object(86, 56, 20);
    const auto object = timed_object(86, 56, c.flags, c.raw, 21);
    const auto last = make_object(86, 56, 22);
    ASSERT_TRUE(write_bytes(*s, first).has_value());
    const auto as_view = write_bytes(*s, object);
    raw_encoding typed{&object};
    const auto as_typed = s->write(typed);
    for (const auto* r : {&as_view, &as_typed}) {
      EXPECT_EQ(r->has_value(), !c.refused);
      if (!r->has_value()) {
        EXPECT_EQ(r->error().code, errc::invalid_object);
        EXPECT_EQ(r->error().message, "the object's time offset reaches 2^63 nanoseconds");
      }
    }
    ASSERT_TRUE(write_bytes(*s, last).has_value());
    EXPECT_EQ(s->statistics().object_count, c.refused ? 2u : 4u);
    ASSERT_TRUE(s->close().has_value());
    const auto out = blfx::test::read_all(s.bytes());
    ASSERT_TRUE(out.ended);
    const std::vector<std::vector<std::byte>> want =
        c.refused ? std::vector<std::vector<std::byte>>{first, last}
                  : std::vector<std::vector<std::byte>>{first, object, object, last};
    ASSERT_EQ(out.objects(), want.size());
    for (std::size_t i = 0; i < want.size(); ++i) {
      EXPECT_EQ(out.events[i].bytes, want[i]) << i;
    }
  }
  auto s = make_sink_writer();
  auto twenty = make_object(86, 20, 23);
  std::fill(twenty.begin() + 16, twenty.end(), std::byte{0xFF});
  ASSERT_TRUE(write_bytes(*s, twenty).has_value());
  ASSERT_TRUE(s->close().has_value());
  const auto out = blfx::test::read_all(s.bytes());
  ASSERT_EQ(out.objects(), 1u);
  EXPECT_EQ(out.events[0].bytes, twenty);
}

// A typed struct whose header holds such an offset is refused the same way:
// a CAN message with flags 1 and raw 10^17 (10^21 ns), then flags 2 and
// raw 2^63; with raw 922337203685477 under flags 1 it is written.
TEST(Writer, TypedStructTimeOffsetRefused) {
  const auto can = [](std::uint32_t flags, std::uint64_t raw) {
    blfx::can_message2 m;
    m.header.flags = flags;
    m.header.timestamp = raw;
    m.channel = 1;
    m.flags = 0;
    m.dlc = 8;
    m.id = 0x123;
    m.data = std::array<std::byte, 8>{};
    m.frame_length = 100;
    m.bit_count = 111;
    m.reserved1 = 0;
    m.reserved2 = 0;
    return m;
  };
  auto s = make_sink_writer();
  for (const auto& [flags, raw] : {std::pair<std::uint32_t, std::uint64_t>{1u, 100000000000000000u},
                                  std::pair<std::uint32_t, std::uint64_t>{2u, std::uint64_t{1} << 63}}) {
    const auto r = s->write(can(flags, raw));
    ASSERT_FALSE(r.has_value()) << flags;
    EXPECT_EQ(r.error().code, errc::invalid_object);
    EXPECT_EQ(s->statistics().object_count, 0u);
  }
  ASSERT_TRUE(s->write(can(1u, 922337203685477u)).has_value());
  ASSERT_TRUE(s->close().has_value());
  const auto out = blfx::test::read_all(s.bytes());
  ASSERT_EQ(out.objects(), 1u);
  EXPECT_EQ(read_le(out.events[0].bytes, 24, 8), 922337203685477u);
}

// copy() from a file holding such an object (written by hand: blfx's
// writer refuses it) stops there with errc::invalid_object; the objects
// before it are written, and the writer is not failed: a later write and
// the close succeed.
TEST(Writer, CopyStopsAtTimeOffsetReaching2To63) {
  const auto a = make_object(86, 56, 30);
  const auto big = timed_object(86, 56, 1, 100000000000000000u, 31);
  const auto b = make_object(86, 56, 32);
  std::vector<std::byte> payload;
  for (const auto* o : {&a, &big, &b}) {
    blfx::test::append(payload, *o);
  }
  blfx::test::blf_builder file;
  file.container(payload);
  auto from = blfx::reader::open(blfx::make_memory_source(file.bytes()));
  ASSERT_TRUE(from.has_value()) << from.error().message;
  auto s = make_sink_writer();
  const auto r = blfx::copy(from.value(), *s);
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_object);
  EXPECT_EQ(r.error().message, "the object's time offset reaches 2^63 nanoseconds");
  ASSERT_TRUE(write_bytes(*s, b).has_value());
  ASSERT_TRUE(s->close().has_value());
  const auto out = blfx::test::read_all(s.bytes());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.objects(), 2u);
  EXPECT_EQ(out.events[0].bytes, a);
  EXPECT_EQ(out.events[1].bytes, b);
}

// The checked factory: at least 16 bytes, "LOBJ", a size field of at least
// 16 equal to the span's size; the header decoded as for an object read.
TEST(ObjectView, FromBytesChecks) {
  const auto good = timed_object(86, 56, 2, 1234567, 3);
  auto v = blfx::object_view::from_bytes(good);
  ASSERT_TRUE(v.has_value());
  EXPECT_EQ(v.value().type(), 86u);
  EXPECT_EQ(v.value().bytes().data(), good.data());
  EXPECT_EQ(v.value().bytes().size(), 56u);
  EXPECT_EQ(v.value().body().size(), 24u);
  EXPECT_EQ(v.value().header().object_size, 56u);
  EXPECT_EQ(v.value().header().flags, 2u);
  EXPECT_EQ(v.value().header().timestamp, 1234567u);
  EXPECT_EQ(v.value().anomalies(), blfx::object_flags::none);

  const auto refused = [](const std::vector<std::byte>& bytes) {
    auto r = blfx::object_view::from_bytes(bytes);
    return !r.has_value() && r.error().code == errc::invalid_object;
  };
  EXPECT_TRUE(refused(std::vector<std::byte>(good.begin(), good.begin() + 15)));
  auto bad_sig = good;
  bad_sig[3] = std::byte{'K'};
  EXPECT_TRUE(refused(bad_sig));
  blfx::test::object_options size_40;
  size_40.object_size = 40;
  EXPECT_TRUE(refused(make_object(86, 56, 1, size_40)));  // size field below the span size
  blfx::test::object_options size_60;
  size_60.object_size = 60;
  EXPECT_TRUE(refused(make_object(86, 56, 1, size_60)));  // above
  blfx::test::object_options size_8;
  size_8.object_size = 8;
  EXPECT_TRUE(refused(make_object(86, 16, 1, size_8)));
  // Type 10 is the writer's decision, not the factory's.
  EXPECT_TRUE(blfx::object_view::from_bytes(make_object(10, 48, 1)).has_value());
  // A 16-byte object decodes the base header only.
  const auto short16 = make_object(200, 16, 1);
  auto s = blfx::object_view::from_bytes(short16);
  ASSERT_TRUE(s.has_value());
  EXPECT_EQ(s.value().body().size(), 0u);
  EXPECT_EQ(s.value().header().flags, 0u);
}

// Flush bits: 1 writes the current container, even when it is empty (a
// 32-byte container at level 0), 2 flushes the sink, 3 both; close() then
// writes the open container, empty too, before the closing tail
// (format-notes §8).
TEST(Writer, FlushModes) {
  writer_options o;
  o.compression_level = 0;
  auto s = make_sink_writer(o);
  ASSERT_TRUE(s->flush(flush_mode::container).has_value());
  EXPECT_EQ(s.bytes().size(), 144u + 32u);
  ASSERT_TRUE(write_bytes(*s, make_object(86, 56, 1)).has_value());
  ASSERT_TRUE(s->flush(flush_mode::file).has_value());
  EXPECT_EQ(s.state->flushes, 1);
  EXPECT_EQ(s.bytes().size(), 144u + 32u);
  ASSERT_TRUE(s->flush(flush_mode::container).has_value());
  EXPECT_EQ(s.state->flushes, 1);
  EXPECT_EQ(s.bytes().size(), 144u + 32u + 88u);
  ASSERT_TRUE(write_bytes(*s, make_object(86, 56, 2)).has_value());
  ASSERT_TRUE(s->flush(flush_mode::both).has_value());
  EXPECT_EQ(s.state->flushes, 2);
  EXPECT_EQ(s.bytes().size(), 144u + 32u + 88u + 88u);
  ASSERT_TRUE(s->close().has_value());
  const auto walked = walk_file(data_region(s.bytes()));
  ASSERT_TRUE(walked.clean) << walked.problem;
  ASSERT_EQ(walked.containers.size(), 4u);
  EXPECT_EQ(walked.containers[0].object_size, 32u);
  EXPECT_EQ(walked.containers[3].object_size, 32u);
}

// statistics() before close: the values close() would write now, the
// buffered container included in the uncompressed size, the file length so
// far; after close: the header written.
TEST(Writer, StatisticsBeforeClose) {
  writer_options o;
  o.compression_level = 0;
  o.application_id = 5;
  o.application_major = 1;
  o.application_minor = 2;
  o.application_build = 3;
  o.measurement_start = start_tuesday;
  auto s = make_sink_writer(o);
  for (std::uint64_t ms = 1; ms <= 3; ++ms) {
    ASSERT_TRUE(write_bytes(*s, timed_object(86, 56, 2, ms * 1000000, static_cast<std::uint32_t>(ms))).has_value());
  }
  const blfx::file_info before = s->statistics();
  EXPECT_EQ(before.header_length, 144u);
  EXPECT_EQ(before.version_field, 5050600u);
  EXPECT_EQ(before.application_id, 5u);
  EXPECT_EQ(before.application_major, 1u);
  EXPECT_EQ(before.application_minor, 2u);
  EXPECT_EQ(before.application_build, 3u);
  EXPECT_EQ(before.compression_level, 0u);
  EXPECT_EQ(before.file_length, 144u);
  EXPECT_EQ(before.uncompressed_size, 344u);
  EXPECT_EQ(before.object_count, 3u);
  EXPECT_EQ(time_text(before.measurement_start), time_text(start_tuesday));
  EXPECT_EQ(time_text(before.last_object_time), time_text(system_time{2021, 3, 2, 9, 13, 14, 15, 681}));
  EXPECT_EQ(before.actual_file_size, 144u);
  EXPECT_FALSE(before.closed);
  // blfx writes no start-time-2 bytes yet: 0x25, 0x26, 0x58 and 0x5C zero.
  EXPECT_EQ(before.measurement_start_ns, 0u);
  EXPECT_EQ(before.last_object_time_ns, 0u);
  EXPECT_EQ(before.time_zone_flags, 0u);
  EXPECT_EQ(before.utc_offset_minutes, 0);
  EXPECT_FALSE(before.time_zone.has_value());
  EXPECT_EQ(before.tail_offset, 0u);
  EXPECT_EQ(before.tail_length, 0u);
  EXPECT_EQ(before.final_length, 0u);
  ASSERT_TRUE(s->close().has_value());
  const blfx::file_info after = s->statistics();
  EXPECT_TRUE(after.closed);
  // The data (344 bytes), the closing tail container (148) and the empty
  // final container (32).
  EXPECT_EQ(after.file_length, 524u);
  EXPECT_EQ(after.uncompressed_size, 524u);
  EXPECT_EQ(after.actual_file_size, 524u);
  EXPECT_EQ(after.tail_offset, 344u);
  EXPECT_EQ(after.tail_length, 148u);
  EXPECT_EQ(after.final_length, 32u);
  EXPECT_EQ(after.object_count, 3u);
  EXPECT_EQ(after.measurement_start_ns, 0u);
  EXPECT_EQ(after.last_object_time_ns, 0u);
  EXPECT_EQ(after.time_zone_flags, 0u);
  EXPECT_FALSE(after.time_zone.has_value());
  EXPECT_EQ(read_le(s.bytes(), 0x24, 4), 3u);
  EXPECT_EQ(read_le(s.bytes(), 0x58, 8), 0u);
}

// A file created by path: an older, longer file there is emptied first, the
// options are applied, and close() closes the file (on Windows it can then
// be deleted while the writer object still exists).
TEST(Writer, CreateFileAndReadBack) {
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  std::random_device rd;
  const std::filesystem::path path =
      std::filesystem::temp_directory_path() /
      ("blfx_writer_test_" + std::to_string(stamp) + "_" + std::to_string(rd()) + "_" + std::to_string(rd()) + ".bin");
  {
    std::ofstream old(path, std::ios::binary);
    old << std::string(5000, 'x');
  }
  const auto a = make_object(86, 56, 1);
  const auto b = make_object(8, 55, 2);
  writer_options o;
  o.compression_level = 0;
  o.application_id = 5;
  auto made = writer::create(path, o);
  ASSERT_TRUE(made.has_value()) << made.error().message;
  ASSERT_TRUE(write_bytes(made.value(), a).has_value());
  ASSERT_TRUE(write_bytes(made.value(), b).has_value());
  ASSERT_TRUE(made.value().close().has_value());
  EXPECT_TRUE(made.value().statistics().closed);
  std::vector<std::byte> file;
  {
    std::ifstream in(path, std::ios::binary);
    const std::string all((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    for (const char c : all) {
      file.push_back(static_cast<std::byte>(c));
    }
  }
  std::error_code ec;
  const bool removed = std::filesystem::remove(path, ec);
  EXPECT_TRUE(removed) << ec.message();
  // Data: stream 56 + 55 + 3 (inner pad), osz 146, pad 2; then the closing
  // tail (148) and the empty final container (32).
  ASSERT_EQ(data_region(file).size(), 144u + 146u + 2u);
  ASSERT_EQ(file.size(), 144u + 146u + 2u + 148u + 32u);
  EXPECT_EQ(read_le(file, 0x0C, 1), 5u);
  EXPECT_EQ(read_le(file, 0x0D, 1), 0u);
  const auto out = blfx::test::read_all(file);
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.objects(), 2u);
  EXPECT_EQ(out.events[0].bytes, a);
  EXPECT_EQ(out.events[1].bytes, b);
}

// create(path) with options it refuses returns errc::invalid_argument
// without touching an existing file there: its 5000 bytes stay as they were.
// Refused: a negative level, a wide width of 3, and start-time nanoseconds
// (even 1) or a time zone (even UTC+0, no daylight saving) without a start.
TEST(Writer, CreateRefusedLeavesExistingFile) {
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  std::random_device rd;
  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / ("blfx_writer_refused_" + std::to_string(stamp) + "_" +
                                                std::to_string(rd()) + "_" + std::to_string(rd()) + ".bin");
  std::string old;
  for (int i = 0; i < 5000; ++i) {
    old.push_back(static_cast<char>('a' + i % 26));
  }
  {
    std::ofstream out(path, std::ios::binary);
    out << old;
  }
  writer_options negative_level;
  negative_level.compression_level = -1;
  writer_options width_3;
  width_3.wide_char_width = 3;
  // The start's nanoseconds or time zone without the start itself.
  writer_options ns_without_start;
  ns_without_start.measurement_start_ns = 1;
  writer_options zone_without_start;
  zone_without_start.time_zone = blfx::time_zone_info{};
  for (const writer_options& o : {negative_level, width_3, ns_without_start, zone_without_start}) {
    auto made = writer::create(path, o);
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error().code, errc::invalid_argument);
    std::ifstream in(path, std::ios::binary);
    const std::string now((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_TRUE(now == old) << "the file now holds " << now.size() << " bytes";
  }
  std::error_code ec;
  EXPECT_TRUE(std::filesystem::remove(path, ec)) << ec.message();
}

// An object larger than the reader's default object cap (64 MiB) is refused
// with errc::invalid_argument and nothing written, as blfx's own reader would
// refuse it by default; one of exactly that size is written (format-notes §8).
// Memory: the refused object's bytes past its 32-byte header are never
// written by the test (the writer refuses it from its header), the sink is
// reserved once, the object of the cap is compared by an FNV-1a digest so
// it is freed before the file is read, and the file moves into the reader's
// source instead of being copied.
TEST(Writer, RefusesObjectAboveReaderCap) {
  const std::size_t cap = blfx::reader_options{}.max_object_size;
  const auto fnv1a = [](std::span<const std::byte> b) {
    std::uint64_t h = 14695981039346656037u;
    const std::byte* const p = b.data();
    for (std::size_t i = 0; i < b.size(); ++i) {
      h = (h ^ std::to_integer<std::uint64_t>(p[i])) * 1099511628211u;
    }
    return h;
  };
  {
    auto s = make_sink_writer();
    blfx::test::object_options big;
    big.object_size = static_cast<std::uint32_t>(cap + 1);
    const auto head = make_object(200, 32, 5, big);
    // Default-initialised: the bytes past the header are never written by
    // the test.
    const std::unique_ptr<std::byte[]> over(new std::byte[cap + 1]);
    std::copy(head.begin(), head.end(), over.get());
    auto view = blfx::object_view::from_bytes(std::span<const std::byte>(over.get(), cap + 1));
    ASSERT_TRUE(view.has_value()) << view.error().message;
    auto r = s->write(view.value());
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, errc::invalid_argument);
    EXPECT_EQ(s->statistics().object_count, 0u);
    EXPECT_EQ(s->statistics().uncompressed_size, 144u);
    ASSERT_TRUE(s->close().has_value());
    EXPECT_EQ(blfx::test::no_object_file_problem(s.bytes()), "");
  }

  writer_options o;
  o.compression_level = 0;
  auto t = make_sink_writer(o);
  // Level 0 adds a few dozen bytes per 128 KiB container.
  t.state->bytes.reserve(cap + cap / 1024 + 4096);
  std::uint64_t digest = 0;
  {
    const auto at = make_object(200, static_cast<std::uint32_t>(cap), 6);
    digest = fnv1a(at);
    ASSERT_TRUE(write_bytes(*t, at).has_value());
  }
  ASSERT_TRUE(t->close().has_value());
  EXPECT_EQ(read_le(t.bytes(), 0x20, 4), 1u);
  t.w.reset();
  auto opened = blfx::reader::open(blfx::make_memory_source(std::move(t.state->bytes)));
  ASSERT_TRUE(opened.has_value()) << opened.error().message;
  blfx::reader& rd = opened.value();
  {
    auto first = rd.next();
    ASSERT_TRUE(first.has_value()) << first.error().message;
    ASSERT_TRUE(first.value().has_value());
    const auto got = first.value()->bytes();
    ASSERT_EQ(got.size(), cap);
    EXPECT_EQ(fnv1a(got), digest);
  }
  auto end = rd.next();
  ASSERT_TRUE(end.has_value()) << end.error().message;
  EXPECT_FALSE(end.value().has_value());
}

// A type-71 Ethernet frame of `size` bytes (64 + its payload; type 71 has
// an inner pad of size mod 4), payload bytes from `seed`.
struct sized_frame {
  std::vector<std::byte> payload;
  blfx::ethernet_frame frame;
  sized_frame(std::uint32_t size, std::uint32_t seed) : payload(blfx::test::pattern(size - 64, seed)) {
    frame.header.signature = 0x4A424F4Cu;
    frame.header.header_size = 32;
    frame.header.header_version = 1;
    frame.header.flags = 2;
    frame.header.timestamp = seed;
    frame.source_address = std::array<std::byte, 6>{};
    frame.channel = 1;
    frame.destination_address = std::array<std::byte, 6>{};
    frame.dir = 0;
    frame.ether_type = 0x0800;
    frame.tpid = 0;
    frame.tci = 0;
    frame.payload = std::span<const std::byte>(payload);
  }
};

// Typed writes of blfx's own structs at the container's edges: an object
// of exactly the room left (in place, filling the container; once with an
// inner pad, which then starts the next container), one byte more
// than the room (built in the fallback buffer, across two containers), and
// the first object of a container after a level change (in place). Each
// container is compressed at the level in force when it is written: one
// that holds bytes placed at level 6 is stored when the level is 0 by the
// time it is written. The file is byte for byte the one written with
// write(object_view) of the same encoded objects (docs/format-notes.md §4,
// §7, §8).
TEST(Writer, TypedWritesAtContainerEdgesMatchUntyped) {
  std::vector<std::byte> files[2];
  for (const bool typed : {true, false}) {
    SCOPED_TRACE(typed);
    writer_options o;
    o.compression_level = 0;
    auto s = make_sink_writer(o);
    const auto put = [&](std::uint32_t size, std::uint32_t seed) {
      const sized_frame f(size, seed);
      ASSERT_EQ(f.frame.encoded_size(blfx::encode_options{}).value(), size);
      if (typed) {
        ASSERT_TRUE(s->write(f.frame).has_value());
        return;
      }
      std::vector<std::byte> bytes(size);
      ASSERT_TRUE(f.frame.encode_to(bytes, blfx::encode_options{}).has_value());
      ASSERT_TRUE(write_bytes(*s, bytes).has_value());
    };
    const auto filler = [&](std::uint32_t size, std::uint32_t seed) {
      ASSERT_TRUE(write_bytes(*s, make_object(86, size, seed)).has_value());
    };
    filler(131072 - 1064, 1);  // 1064 bytes of room
    put(1064, 2);              // exactly the room: the container is full and written
    ASSERT_TRUE(s->set_compression_level(6).has_value());
    put(1065, 3);  // the second container's first byte, placed at level 6; pad 1
    ASSERT_TRUE(s->set_compression_level(0).has_value());
    filler(131072 - 1066 - 1000, 4);  // 1000 bytes of room
    put(1001, 5);                     // the room + 1: writes the second container at level 0; pad 1
    filler(131072 - 2 - 2000, 6);     // 2000 bytes of room
    put(2000, 7);                     // fills the third container exactly
    ASSERT_TRUE(s->set_compression_level(6).has_value());
    put(100, 8);  // the fourth container's first byte: level 6
    filler(131072 - 100 - 1065, 9);  // 1065 bytes of room
    put(1065, 10);                   // exactly the room, in place; its 1-byte pad goes to the fifth container
    ASSERT_TRUE(s->close().has_value());
    const auto walked = walk_file(data_region(s.bytes()));
    ASSERT_TRUE(walked.clean) << walked.problem;
    ASSERT_EQ(walked.containers.size(), 5u);
    EXPECT_EQ(walked.containers[0].method, 0u);
    EXPECT_EQ(walked.containers[1].method, 0u);
    EXPECT_EQ(walked.containers[2].method, 0u);
    EXPECT_EQ(walked.containers[3].method, 2u);
    EXPECT_EQ(walked.containers[4].method, 2u);
    for (std::size_t i = 0; i < 4; ++i) {
      EXPECT_EQ(walked.containers[i].declared_length, 131072u) << i;
    }
    EXPECT_EQ(walked.containers[4].payload, std::vector<std::byte>(1));
    files[typed ? 0 : 1] = s.bytes();
  }
  EXPECT_EQ(files[0], files[1]);
}

// ---------------------------------------------------------------------------
// The level a container is compressed at (docs/format-notes.md §4, §8): the
// level in force when the container is written, as the reference library
// does (observed: 3000 CAN messages at level 0, the level set to 6, 3000
// more gave a stored container, then two zlib ones, the first zlib one (the
// second container) holding messages written before the change; the
// reverse likewise; the tail and
// final containers at the level in force at close). Level 0 is method 0,
// levels 1 to 9 method 2; every container inflates to its declared length
// (walk_file). Compressed bytes are not compared (they differ between zlib
// and zlib-ng).

namespace {

// A closed file's containers in file order, split by the header's 0x48,
// 0x50 and 0x54 into the data, tail and final regions.
struct region_containers {
  std::vector<blfx::test::walked_container> data, tail, final_region;
};

region_containers containers_by_region(const std::vector<std::byte>& file) {
  region_containers out;
  const auto walked = walk_file(file);
  EXPECT_TRUE(walked.clean) << walked.problem;
  const std::uint64_t tail_at = read_le(file, 0x48, 8);
  const std::uint64_t final_at = tail_at + read_le(file, 0x50, 4);
  for (const auto& c : walked.containers) {
    if (tail_at == 0 || c.offset < tail_at) {
      out.data.push_back(c);
    } else if (c.offset < final_at) {
      out.tail.push_back(c);
    } else {
      out.final_region.push_back(c);
    }
  }
  return out;
}

std::uint16_t method_at(int level) { return level == 0 ? 0 : 2; }

writer_options options_at(int level) {
  writer_options o;
  o.compression_level = level;
  return o;
}

// `n` objects of 56 bytes (type 86, no inner pad), seeds from `seed`.
void write_56s(writer& w, std::size_t n, std::uint32_t seed) {
  for (std::size_t i = 0; i < n; ++i) {
    ASSERT_TRUE(write_bytes(w, make_object(86, 56, seed + static_cast<std::uint32_t>(i))).has_value());
  }
}

struct level_change {
  int from, to;
};
constexpr level_change level_changes[] = {{0, 6}, {6, 0}};

}  // namespace

// A level set while a container holds bytes applies to that container when
// it is written: at close (half a container: 1000 objects, the change, 1000
// more), and when an object then fills it exactly (written at once, before
// the write returns). Both ways, 0 to 6 and 6 to 0.
TEST(Writer, LevelAppliesToOpenContainer) {
  for (const level_change c : level_changes) {
    SCOPED_TRACE(std::to_string(c.from) + " to " + std::to_string(c.to));
    {
      SCOPED_TRACE("written at close");
      auto s = make_sink_writer(options_at(c.from));
      write_56s(*s, 1000, 1);
      ASSERT_TRUE(s->set_compression_level(c.to).has_value());
      write_56s(*s, 1000, 1001);
      ASSERT_TRUE(s->close().has_value());
      const auto r = containers_by_region(s.bytes());
      ASSERT_EQ(r.data.size(), 1u);
      EXPECT_EQ(r.data[0].method, method_at(c.to));
      EXPECT_EQ(r.data[0].declared_length, 2000u * 56u);
    }
    {
      SCOPED_TRACE("filled exactly");
      auto s = make_sink_writer(options_at(c.from));
      write_56s(*s, 1000, 1);
      ASSERT_TRUE(s->set_compression_level(c.to).has_value());
      // 56000 + 75072 = 131072: the container is full and written at once.
      ASSERT_TRUE(write_bytes(*s, make_object(86, 131072 - 56000, 2001)).has_value());
      const auto before_close = walk_file(s.bytes());
      ASSERT_TRUE(before_close.clean) << before_close.problem;
      ASSERT_EQ(before_close.containers.size(), 1u);
      EXPECT_EQ(before_close.containers[0].method, method_at(c.to));
      EXPECT_EQ(before_close.containers[0].declared_length, 131072u);
      ASSERT_TRUE(s->close().has_value());
      const auto r = containers_by_region(s.bytes());
      ASSERT_EQ(r.data.size(), 1u);  // the full container stands for the open one at close
      EXPECT_EQ(r.data[0].method, method_at(c.to));
    }
  }
}

// flush(container) writes the open container at the level in force at the
// flush: a change after the flush applies from the next container on; a
// change before it applies to the container it writes, whose bytes were
// placed at the old level.
TEST(Writer, LevelAfterFlush) {
  for (const level_change c : level_changes) {
    SCOPED_TRACE(std::to_string(c.from) + " to " + std::to_string(c.to));
    {
      SCOPED_TRACE("changed after the flush");
      auto s = make_sink_writer(options_at(c.from));
      write_56s(*s, 1000, 1);
      ASSERT_TRUE(s->flush(flush_mode::container).has_value());
      ASSERT_TRUE(s->set_compression_level(c.to).has_value());
      write_56s(*s, 1000, 1001);
      ASSERT_TRUE(s->close().has_value());
      const auto r = containers_by_region(s.bytes());
      ASSERT_EQ(r.data.size(), 2u);
      EXPECT_EQ(r.data[0].method, method_at(c.from));
      EXPECT_EQ(r.data[1].method, method_at(c.to));
    }
    {
      SCOPED_TRACE("changed before the flush");
      auto s = make_sink_writer(options_at(c.from));
      write_56s(*s, 1000, 1);
      ASSERT_TRUE(s->set_compression_level(c.to).has_value());
      ASSERT_TRUE(s->flush(flush_mode::container).has_value());
      ASSERT_TRUE(s->set_compression_level(c.from).has_value());
      write_56s(*s, 1000, 1001);
      ASSERT_TRUE(s->close().has_value());
      const auto r = containers_by_region(s.bytes());
      ASSERT_EQ(r.data.size(), 2u);
      EXPECT_EQ(r.data[0].method, method_at(c.to));
      EXPECT_EQ(r.data[0].declared_length, 1000u * 56u);
      EXPECT_EQ(r.data[1].method, method_at(c.from));
    }
  }
}

// An object crossing a cut after a level change: the container it fills on
// the way (holding bytes placed at the old level) is written at the new
// level, through write(object_view) and through a typed write built in the
// fallback buffer; the rest of the object goes to the next container, also
// at the new level at close.
TEST(Writer, LevelForContainersFilledOnTheWay) {
  for (const level_change c : level_changes) {
    for (const bool typed : {false, true}) {
      SCOPED_TRACE(std::to_string(c.from) + " to " + std::to_string(c.to) + (typed ? ", typed" : ", object_view"));
      auto s = make_sink_writer(options_at(c.from));
      write_56s(*s, 1500, 1);
      ASSERT_TRUE(s->set_compression_level(c.to).has_value());
      // 84000 + 60000 bytes: 47072 in the first container, 12928 in the next.
      if (typed) {
        const sized_frame f(60000, 7);
        ASSERT_TRUE(s->write(f.frame).has_value());
      } else {
        ASSERT_TRUE(write_bytes(*s, make_object(86, 60000, 7)).has_value());
      }
      const auto before_close = walk_file(s.bytes());
      ASSERT_TRUE(before_close.clean) << before_close.problem;
      ASSERT_EQ(before_close.containers.size(), 1u);
      EXPECT_EQ(before_close.containers[0].method, method_at(c.to));
      EXPECT_EQ(before_close.containers[0].declared_length, 131072u);
      ASSERT_TRUE(s->close().has_value());
      const auto r = containers_by_region(s.bytes());
      ASSERT_EQ(r.data.size(), 2u);
      EXPECT_EQ(r.data[0].method, method_at(c.to));
      EXPECT_EQ(r.data[1].method, method_at(c.to));
      EXPECT_EQ(r.data[1].declared_length, 60000u - 47072u);
    }
  }
}

// A level set after the last object: the open data container, the tail
// region's container and the final region's at that level.
TEST(Writer, LevelAtCloseForRegions) {
  for (const level_change c : level_changes) {
    SCOPED_TRACE(std::to_string(c.from) + " to " + std::to_string(c.to));
    auto s = make_sink_writer(options_at(c.from));
    write_56s(*s, 1000, 1);
    ASSERT_TRUE(s->set_compression_level(c.to).has_value());
    ASSERT_TRUE(s->close().has_value());
    const auto r = containers_by_region(s.bytes());
    ASSERT_EQ(r.data.size(), 1u);
    ASSERT_EQ(r.tail.size(), 1u);
    ASSERT_EQ(r.final_region.size(), 1u);
    EXPECT_EQ(r.data[0].method, method_at(c.to));
    EXPECT_EQ(r.tail[0].method, method_at(c.to));
    EXPECT_EQ(r.final_region[0].method, method_at(c.to));
    EXPECT_EQ(r.final_region[0].declared_length, 0u);
    EXPECT_EQ(read_le(s.bytes(), 0x0D, 1), static_cast<std::uint64_t>(c.to));
  }
}

// A level set while a container holds bytes, then a typed write built in
// place that fills that container exactly: the container is written at once
// at the new level (the in-place path's own exact-fill write).
TEST(Writer, LevelForTypedExactFill) {
  for (const level_change c : level_changes) {
    SCOPED_TRACE(std::to_string(c.from) + " to " + std::to_string(c.to));
    auto s = make_sink_writer(options_at(c.from));
    write_56s(*s, 1200, 1);  // 67200 bytes: 63872 of room left
    ASSERT_TRUE(s->set_compression_level(c.to).has_value());
    const sized_frame f(63872, 7);  // type 71, inner pad 63872 mod 4 = 0: exactly the room, in place
    ASSERT_TRUE(s->write(f.frame).has_value());
    const auto before_close = walk_file(s.bytes());
    ASSERT_TRUE(before_close.clean) << before_close.problem;
    ASSERT_EQ(before_close.containers.size(), 1u);
    EXPECT_EQ(before_close.containers[0].method, method_at(c.to));
    EXPECT_EQ(before_close.containers[0].declared_length, 131072u);
    ASSERT_TRUE(s->close().has_value());
    const auto r = containers_by_region(s.bytes());
    ASSERT_EQ(r.data.size(), 1u);  // the full container stands for the open one at close
    EXPECT_EQ(r.data[0].method, method_at(c.to));
  }
}

// The one case where blfx still differs from the reference library in
// bytes: a container filled exactly by an object is written at once, at the
// level in force then, so a level set right after it applies from the next
// container on. The reference library holds a full container until its
// next write, flush or close (observed); that it then compresses it at the
// level in force at that moment is reasoning, not observed (no level change
// right after an exact fill was observed). Pinned here.
TEST(Writer, LevelChangeAfterExactFill) {
  for (const level_change c : level_changes) {
    SCOPED_TRACE(std::to_string(c.from) + " to " + std::to_string(c.to));
    auto s = make_sink_writer(options_at(c.from));
    write_56s(*s, 1000, 1);
    ASSERT_TRUE(write_bytes(*s, make_object(86, 131072 - 56000, 2001)).has_value());
    ASSERT_TRUE(s->set_compression_level(c.to).has_value());
    write_56s(*s, 1000, 3001);
    ASSERT_TRUE(s->close().has_value());
    const auto r = containers_by_region(s.bytes());
    ASSERT_EQ(r.data.size(), 2u);
    EXPECT_EQ(r.data[0].method, method_at(c.from));
    EXPECT_EQ(r.data[0].declared_length, 131072u);
    EXPECT_EQ(r.data[1].method, method_at(c.to));
    EXPECT_EQ(r.data[1].declared_length, 1000u * 56u);
  }
}

// ---------------------------------------------------------------------------
// Start time 2 (docs/format-notes.md §2, §3; the reference library 5.9.2's
// BLSetMeasurementStartTime2 as observed). Expected bytes worked by hand from
// format-notes §3: 0x38 = the start plus (start ns + offset ns) / 100 in
// 100-ns units, truncated to milliseconds; 0x5C = (start ns + offset ns)
// mod 10^6.

namespace {

// The header bytes 0x24..0x27 (application build, time zone flags, UTC
// offset), 0x58 and 0x5C of a closed file.
struct start_time_2_bytes {
  std::uint64_t b24_27, ns58, ns5c;
};

start_time_2_bytes start_time_2_of(const std::vector<std::byte>& file) {
  return {read_le(file, 0x24, 4), read_le(file, 0x58, 4), read_le(file, 0x5C, 4)};
}

}  // namespace

// The observed case (format-notes §2): a start of 13:14:15.678 with 123456789
// ns, a valid time zone of UTC+120 with daylight saving, and an object at 1
// ms: 0x24..0x27 00 03 78 00, 0x58 123456789, 0x38 .802 (.678 + 123.456789
// ms + 1 ms), 0x5C 456789. Through the options and through the setter, and
// reported the same by statistics() before close.
TEST(Writer, StartTime2ObservedCase) {
  writer_options o;
  o.measurement_start = start_tuesday;
  o.measurement_start_ns = 123456789;
  o.time_zone = blfx::time_zone_info{120, true};
  auto by_options = make_sink_writer(o);
  writer_options plain;
  auto by_setter = make_sink_writer(plain);
  ASSERT_TRUE(by_setter->set_measurement_start(start_tuesday, 123456789, blfx::time_zone_info{120, true}).has_value());
  for (auto* s : {&by_options, &by_setter}) {
    ASSERT_TRUE(write_bytes(**s, timed_object(86, 56, 2, 1000000)).has_value());
    const blfx::file_info before = (*s)->statistics();
    EXPECT_EQ(before.measurement_start_ns, 123456789u);
    EXPECT_EQ(before.last_object_time_ns, 456789u);
    EXPECT_EQ(before.time_zone_flags, 0x03u);
    EXPECT_EQ(before.utc_offset_minutes, 120);
    ASSERT_TRUE(before.time_zone.has_value());
    EXPECT_EQ(before.time_zone->utc_offset_minutes, 120);
    EXPECT_TRUE(before.time_zone->daylight_saving);
    ASSERT_TRUE((*s)->close().has_value());
    const auto b = start_time_2_of(s->bytes());
    EXPECT_EQ(b.b24_27, 0x00780300u);  // 00 03 78 00
    EXPECT_EQ(b.ns58, 123456789u);
    EXPECT_EQ(b.ns5c, 456789u);
    EXPECT_EQ(time_text(read_time(s->bytes(), 0x28)), time_text(start_tuesday));
    EXPECT_EQ(time_text(read_time(s->bytes(), 0x38)), time_text(system_time{2021, 3, 2, 9, 13, 14, 15, 802}));
  }
}

// A last object with flags 0 carries no time offset (format-notes §3): with
// a start of 13:14:15.678 and 123456789 ns, a valid time zone of UTC+120
// without daylight saving, and one 56-byte object of flags 0 at raw 1000000,
// the reference library 5.9.2 wrote the bare start at 0x38 and 0 at 0x5C.
TEST(Writer, StartTime2FlagsZeroLastObjectGivesBareStart) {
  writer_options o;
  o.measurement_start = start_tuesday;
  o.measurement_start_ns = 123456789;
  o.time_zone = blfx::time_zone_info{120, false};
  auto s = make_sink_writer(o);
  ASSERT_TRUE(write_bytes(*s, timed_object(86, 56, 0, 1000000)).has_value());
  EXPECT_EQ(s->statistics().last_object_time_ns, 0u);
  ASSERT_TRUE(s->close().has_value());
  const auto& file = s.bytes();
  ASSERT_GE(file.size(), 0x60u);
  const std::array<unsigned, 16> expected{0xe5, 0x07, 0x03, 0x00, 0x02, 0x00, 0x09, 0x00,
                                          0x0d, 0x00, 0x0e, 0x00, 0x0f, 0x00, 0xa6, 0x02};
  for (std::size_t i = 0; i < expected.size(); ++i) {
    SCOPED_TRACE(i);
    EXPECT_EQ(std::to_integer<unsigned>(file[0x38 + i]), expected[i]);
  }
  EXPECT_EQ(read_le(file, 0x5C, 4), 0u);
  EXPECT_EQ(read_le(file, 0x58, 4), 123456789u);
  EXPECT_EQ(read_le(file, 0x24, 4), 0x00780100u);  // 00 01 78 00
}

// The start's nanoseconds join the offset before the division to 100-ns
// units (format-notes §3): 999950 ns plus an object at 50 ns reach the next
// millisecond (.679, 0x5C 0); at 49 ns they do not (.678, 0x5C 999999).
TEST(Writer, StartTime2NanosecondsJoinBeforeDivision) {
  struct row {
    std::uint64_t offset_ns;
    std::uint16_t ms;
    std::uint32_t ns5c;
  };
  for (const row r : {row{50, 679, 0}, row{49, 678, 999999}, row{1000050, 680, 0}, row{149, 679, 99}}) {
    SCOPED_TRACE(r.offset_ns);
    auto s = make_sink_writer();
    ASSERT_TRUE(s->set_measurement_start(start_tuesday, 999950).has_value());
    ASSERT_TRUE(write_bytes(*s, timed_object(86, 56, 2, r.offset_ns)).has_value());
    ASSERT_TRUE(s->close().has_value());
    EXPECT_EQ(time_text(read_time(s.bytes(), 0x38)), time_text(system_time{2021, 3, 2, 9, 13, 14, 15, r.ms}));
    EXPECT_EQ(read_le(s.bytes(), 0x5C, 4), r.ns5c);
    EXPECT_EQ(read_le(s.bytes(), 0x24, 4), 0u);  // no time zone
  }
}

// 0x5C is written also without start time 2 (format-notes §3): the start set
// alone and an object at 1 ms + 123 ns give 123; 123 x 10 us gives 230000.
TEST(Writer, LastObjectNanosecondsWithoutStartTime2) {
  struct row {
    std::uint32_t flags;
    std::uint64_t raw;
    std::uint32_t ns5c;
  };
  for (const row r : {row{2, 1000123, 123}, row{1, 123, 230000}, row{1, 100, 0}, row{2, 1000000, 0}}) {
    SCOPED_TRACE(r.raw);
    writer_options o;
    o.measurement_start = start_tuesday;
    auto s = make_sink_writer(o);
    ASSERT_TRUE(write_bytes(*s, timed_object(86, 56, r.flags, r.raw)).has_value());
    ASSERT_TRUE(s->close().has_value());
    EXPECT_EQ(read_le(s.bytes(), 0x5C, 4), r.ns5c);
    EXPECT_EQ(read_le(s.bytes(), 0x58, 4), 0u);
  }
  // No start at all: 0x38 and 0x5C zero.
  auto s = make_sink_writer();
  ASSERT_TRUE(write_bytes(*s, timed_object(86, 56, 2, 1000123)).has_value());
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(time_text(read_time(s.bytes(), 0x38)), time_text(blfx::test::zero_time));
  EXPECT_EQ(read_le(s.bytes(), 0x5C, 4), 0u);
}

// No object written: 0x38 is the start alone (the nanoseconds not added),
// 0x5C is 0, and 0x58 still holds the nanoseconds (format-notes §3).
TEST(Writer, StartTime2NoObject) {
  auto s = make_sink_writer();
  ASSERT_TRUE(s->set_measurement_start(start_tuesday, 123456789, blfx::time_zone_info{120, true}).has_value());
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(time_text(read_time(s.bytes(), 0x38)), time_text(start_tuesday));
  const auto b = start_time_2_of(s.bytes());
  EXPECT_EQ(b.ns58, 123456789u);
  EXPECT_EQ(b.ns5c, 0u);
  EXPECT_EQ(b.b24_27, 0x00780300u);
}

// The UTC offset is written as given, unclamped, as a signed 16-bit value
// at 0x26..0x27 (format-notes §2): -32768 00 80, 32767 ff 7f, -1441
// 5f fa, 1441 a1 05, -60 c4 ff.
TEST(Writer, StartTime2OffsetAsGiven) {
  struct row {
    std::int16_t offset;
    std::uint64_t bytes26;
  };
  for (const row r : {row{-32768, 0x8000}, row{32767, 0x7FFF}, row{-1441, 0xFA5F}, row{1441, 0x05A1},
                      row{-60, 0xFFC4}, row{0, 0}}) {
    SCOPED_TRACE(r.offset);
    auto s = make_sink_writer();
    ASSERT_TRUE(s->set_measurement_start(start_tuesday, 0, blfx::time_zone_info{r.offset, false}).has_value());
    EXPECT_EQ(s->statistics().utc_offset_minutes, r.offset);
    ASSERT_TRUE(s->close().has_value());
    EXPECT_EQ(read_le(s.bytes(), 0x25, 1), 1u);
    EXPECT_EQ(read_le(s.bytes(), 0x26, 2), r.bytes26);
  }
}

// The later call wins whole (format-notes §2): set_measurement_start(start)
// after the full call clears the nanoseconds and the time zone; the full
// call after it sets them; a second full call replaces the first; a call
// after objects reaches the header at close.
TEST(Writer, StartTime2LaterCallWins) {
  const system_time other{2021, 3, 2, 9, 9, 8, 15, 7};
  {
    auto s = make_sink_writer();
    ASSERT_TRUE(s->set_measurement_start(start_tuesday, 123456789, blfx::time_zone_info{120, true}).has_value());
    ASSERT_TRUE(s->set_measurement_start(other).has_value());
    ASSERT_TRUE(write_bytes(*s, timed_object(86, 56, 2, 1000123)).has_value());
    ASSERT_TRUE(s->close().has_value());
    const auto b = start_time_2_of(s.bytes());
    EXPECT_EQ(b.b24_27, 0u);
    EXPECT_EQ(b.ns58, 0u);
    EXPECT_EQ(b.ns5c, 123u);
    EXPECT_EQ(time_text(read_time(s.bytes(), 0x38)), time_text(system_time{2021, 3, 2, 9, 9, 8, 15, 8}));
  }
  {
    auto s = make_sink_writer();
    ASSERT_TRUE(s->set_measurement_start(other).has_value());
    ASSERT_TRUE(s->set_measurement_start(start_tuesday, 111, blfx::time_zone_info{60, false}).has_value());
    ASSERT_TRUE(s->set_measurement_start(start_tuesday, 222, blfx::time_zone_info{-60, true}).has_value());
    ASSERT_TRUE(s->close().has_value());
    const auto b = start_time_2_of(s.bytes());
    EXPECT_EQ(b.b24_27, 0xFFC40300u);  // 00 03 c4 ff
    EXPECT_EQ(b.ns58, 222u);
    EXPECT_EQ(time_text(read_time(s.bytes(), 0x28)), time_text(start_tuesday));
  }
  {
    auto s = make_sink_writer();
    ASSERT_TRUE(write_bytes(*s, timed_object(86, 56, 2, 1000000)).has_value());
    ASSERT_TRUE(s->set_measurement_start(start_tuesday, 123456789, blfx::time_zone_info{120, true}).has_value());
    ASSERT_TRUE(write_bytes(*s, timed_object(86, 56, 2, 2000000)).has_value());
    ASSERT_TRUE(s->close().has_value());
    const auto b = start_time_2_of(s.bytes());
    EXPECT_EQ(b.b24_27, 0x00780300u);
    EXPECT_EQ(b.ns5c, 456789u);
    EXPECT_EQ(time_text(read_time(s.bytes(), 0x38)), time_text(system_time{2021, 3, 2, 9, 13, 14, 15, 803}));
  }
}

// No value is range checked: an invalid start (month 13, year 1600) is
// written as given with its nanoseconds and time zone, and 0x38 and 0x5C are
// zero, as the reference library's 64-bit Windows build writes them
// (format-notes §3's start check).
TEST(Writer, StartTime2InvalidStart) {
  for (const system_time& bad :
       {system_time{2021, 13, 2, 9, 13, 14, 15, 678}, system_time{1600, 3, 2, 9, 13, 14, 15, 678}}) {
    SCOPED_TRACE(time_text(bad));
    auto s = make_sink_writer();
    ASSERT_TRUE(s->set_measurement_start(bad, 123456789, blfx::time_zone_info{120, true}).has_value());
    ASSERT_TRUE(write_bytes(*s, timed_object(86, 56, 2, 1000000)).has_value());
    ASSERT_TRUE(s->close().has_value());
    EXPECT_EQ(time_text(read_time(s.bytes(), 0x28)), time_text(bad));
    EXPECT_EQ(time_text(read_time(s.bytes(), 0x38)), time_text(blfx::test::zero_time));
    const auto b = start_time_2_of(s.bytes());
    EXPECT_EQ(b.b24_27, 0x00780300u);
    EXPECT_EQ(b.ns58, 123456789u);
    EXPECT_EQ(b.ns5c, 0u);
  }
}

// The full setter's state errors are set_measurement_start(start)'s: a
// closed or moved-from writer refuses it with errc::invalid_state.
TEST(Writer, StartTime2StateErrors) {
  auto s = make_sink_writer();
  writer moved = std::move(*s);
  auto r = s->set_measurement_start(start_tuesday, 1, std::nullopt);
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_state);
  ASSERT_TRUE(moved.close().has_value());
  r = moved.set_measurement_start(start_tuesday, 1, blfx::time_zone_info{});
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_state);
}
