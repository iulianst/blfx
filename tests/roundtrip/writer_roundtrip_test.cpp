// Round trips through blfx::reader and blfx::writer: a file read and
// written back holds the same object stream byte for byte (each object's
// bytes, then the inner pad of its type; docs/format-notes.md §4, §7, §8),
// and blfx::copy stops at a type-10 object. Input files come from the
// test-side hand assembler; output files are walked by the test's own
// walker and read back through the reader.
#include "blf_builder.hpp"
#include "object_read.hpp"
#include "writer_helpers.hpp"

#include <blfx/reader.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using blfx::errc;
using blfx::writer_options;
using blfx::test::append;
using blfx::test::blf_builder;
using blfx::test::make_object;
using blfx::test::make_sink_writer;
using blfx::test::read_le;
using blfx::test::walk_file;
using blfx::test::write_bytes;

struct input {
  std::vector<std::vector<std::byte>> objects;
  std::vector<std::byte> stream;
  std::vector<std::byte> file;
};

// Padded types (8, 71, 72), unpadded documented ones (86, 120), an unknown
// type (200) and a caller-written type 115, at sizes with every residue,
// the 72 spanning containers; the stream cut into containers at arbitrary
// points.
input mixed_input() {
  struct spec {
    std::uint32_t type, size, pad;
  };
  const spec specs[] = {{8, 55, 3},   {71, 69, 1},  {120, 69, 0}, {86, 56, 0},       {200, 45, 0},
                        {115, 57, 0}, {72, 66, 2},  {200, 16, 0}, {72, 300067, 3},   {8, 56, 0},
                        {71, 70, 2},  {120, 71, 0}, {86, 56, 0}};
  input in;
  std::uint32_t seed = 1;
  for (const spec& s : specs) {
    in.objects.push_back(make_object(s.type, s.size, seed++));
    append(in.stream, in.objects.back(), s.pad);
  }
  blf_builder b;
  b.split(in.stream, {1000, 70000, 3, 200000});
  in.file = b.bytes();
  return in;
}

}  // namespace

// reader -> copy -> writer at levels 0 and 6: the output's stream equals the
// input's byte for byte, and the objects read back equal the input objects.
TEST(RoundTrip, ReaderToWriterByteIdenticalStream) {
  const input in = mixed_input();
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    auto r = blfx::reader::open(blfx::make_memory_source(in.file));
    ASSERT_TRUE(r.has_value());
    writer_options o;
    o.compression_level = level;
    auto s = make_sink_writer(o);
    ASSERT_TRUE(blfx::copy(r.value(), *s).has_value());
    ASSERT_TRUE(s->close().has_value());
    const auto walked = walk_file(blfx::test::data_region(s.bytes()));
    ASSERT_TRUE(walked.clean) << walked.problem;
    EXPECT_EQ(walked.stream, in.stream);
    EXPECT_EQ(read_le(s.bytes(), 0x20, 4), in.objects.size());
    const auto out = blfx::test::read_all(s.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.objects(), in.objects.size());
    for (std::size_t i = 0; i < in.objects.size(); ++i) {
      EXPECT_EQ(out.events[i].bytes, in.objects[i]) << i;
    }
  }
}

// copy() writes the objects before a type-10 object, then returns
// invalid_object; with container objects allowed it copies everything.
TEST(RoundTrip, CopyStopsAtType10) {
  std::vector<std::vector<std::byte>> objects = {make_object(86, 56, 1), make_object(8, 55, 2),
                                                 make_object(10, 48, 3), make_object(86, 56, 4)};
  std::vector<std::byte> stream;
  append(stream, objects[0]);
  append(stream, objects[1], 3);
  append(stream, objects[2]);
  append(stream, objects[3]);
  blf_builder b;
  b.container(stream);
  {
    auto r = blfx::reader::open(blfx::make_memory_source(b.bytes()));
    ASSERT_TRUE(r.has_value());
    auto s = make_sink_writer();
    auto c = blfx::copy(r.value(), *s);
    ASSERT_FALSE(c.has_value());
    EXPECT_EQ(c.error().code, errc::invalid_object);
    ASSERT_TRUE(s->close().has_value());
    const auto out = blfx::test::read_all(s.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.objects(), 2u);
    EXPECT_EQ(out.events[0].bytes, objects[0]);
    EXPECT_EQ(out.events[1].bytes, objects[1]);
  }
  {
    auto r = blfx::reader::open(blfx::make_memory_source(b.bytes()));
    ASSERT_TRUE(r.has_value());
    writer_options o;
    o.allow_container_objects = true;
    auto s = make_sink_writer(o);
    ASSERT_TRUE(blfx::copy(r.value(), *s).has_value());
    ASSERT_TRUE(s->close().has_value());
    const auto out = blfx::test::read_all(s.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.objects(), 4u);
    EXPECT_EQ(out.events[2].bytes, objects[2]);
  }
}

// copy() returns the reader's error and keeps what it wrote before it.
TEST(RoundTrip, CopyReturnsReaderError) {
  std::vector<std::byte> stream;
  const auto a = make_object(86, 56, 1);
  append(stream, a);
  blfx::test::object_options cut;
  cut.object_size = 400;
  append(stream, make_object(86, 56, 2, cut));  // runs past the stream's end
  blf_builder b;
  b.container(stream);
  auto r = blfx::reader::open(blfx::make_memory_source(b.bytes()));
  ASSERT_TRUE(r.has_value());
  auto s = make_sink_writer();
  auto c = blfx::copy(r.value(), *s);
  ASSERT_FALSE(c.has_value());
  EXPECT_EQ(c.error().code, errc::truncated);
  EXPECT_EQ(s->statistics().object_count, 1u);
}

// Many objects of mixed types at every level: each file reads back with
// every object, and its header counts them and sums its containers.
TEST(RoundTrip, EveryLevelWholeFile) {
  const input in = mixed_input();
  for (int level = 0; level <= 10; ++level) {
    SCOPED_TRACE(level);
    writer_options o;
    o.compression_level = level;
    auto s = make_sink_writer(o);
    for (const auto& obj : in.objects) {
      ASSERT_TRUE(write_bytes(*s, obj).has_value());
    }
    ASSERT_TRUE(s->close().has_value());
    // The data region holds the stream; 0x18 sums every container of the
    // file, the closing tail's and the final one's included (format-notes
    // §2, §8).
    const auto walked = walk_file(blfx::test::data_region(s.bytes()));
    ASSERT_TRUE(walked.clean) << walked.problem;
    EXPECT_EQ(walked.stream, in.stream);
    const auto whole = walk_file(s.bytes());
    ASSERT_TRUE(whole.clean) << whole.problem;
    std::uint64_t sum = 144;
    for (const auto& c : whole.containers) {
      sum += 32 + c.declared_length;
    }
    EXPECT_EQ(read_le(s.bytes(), 0x18, 8), sum);
    EXPECT_EQ(read_le(s.bytes(), 0x10, 8), s.bytes().size());
    EXPECT_EQ(read_le(s.bytes(), 0x20, 4), in.objects.size());
    const auto out = blfx::test::read_all(s.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.objects(), in.objects.size());
    for (std::size_t i = 0; i < in.objects.size(); ++i) {
      EXPECT_EQ(out.events[i].bytes, in.objects[i]) << i;
    }
  }
}
