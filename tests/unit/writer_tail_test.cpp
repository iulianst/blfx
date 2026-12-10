// The closing tail blfx's writer writes at close (docs/format-notes.md §8,
// §15, §16): the empty data containers close() and flush(container) write,
// the seek index's placement, thinning and running maximum, the tail
// objects' bytes and headers, the header fields, and the file read back.
// Every expected byte is worked out here by hand from the reference
// library's observed layout; the tail is walked by the test's own walker.
// Public API only.
#include "blf_builder.hpp"
#include "failing_sink.hpp"
#include "object_read.hpp"
#include "writer_helpers.hpp"

#include <blfx/object.hpp>
#include <blfx/objects/can.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <vector>

#ifndef BLFX_EXPECT_ZLIB_NG
#define BLFX_EXPECT_ZLIB_NG 0
#endif

namespace {

using blfx::flush_mode;
using blfx::writer_options;
using blfx::test::closed_parts;
using blfx::test::data_region;
using blfx::test::make_object;
using blfx::test::make_sink_writer;
using blfx::test::read_le;
using blfx::test::walk_file;
using blfx::test::write_bytes;
using bytes = std::vector<std::byte>;

writer_options level(int l) {
  writer_options o;
  o.compression_level = l;
  return o;
}

// A region's containers walked by hand: walk_file() starts at offset 144,
// so the region is put behind 144 bytes of nothing.
blfx::test::walked_file walk_region(const bytes& region) {
  bytes padded(144);
  padded.insert(padded.end(), region.begin(), region.end());
  return walk_file(padded);
}

struct index_entry {
  std::uint64_t key = 0;
  std::uint64_t container = 0;
  std::uint32_t offset = 0;
  std::uint32_t last = 0;  // the unspecified u32, written 0
};

// The tail as the test reads it: the region's objects (type 115, no inner
// pad), the version-0 objects' sizes, their entries in order, the first
// one's interval (@20), and every object's header flags and timestamp.
struct parsed_tail {
  std::string problem;  // empty when it parsed
  std::vector<bytes> objects;
  std::vector<std::size_t> v0_sizes;
  std::vector<index_entry> entries;
  std::uint32_t interval = 0;
};

std::uint64_t le(const bytes& b, std::size_t at, int width) { return read_le(b, at, width); }

void put(bytes& b, std::size_t at, std::uint64_t v, int width) {
  for (int i = 0; i < width; ++i) {
    b[at + static_cast<std::size_t>(i)] = static_cast<std::byte>((v >> (8 * i)) & 0xFF);
  }
}

void app(bytes& b, std::uint64_t v, int width) {
  b.resize(b.size() + static_cast<std::size_t>(width));
  put(b, b.size() - static_cast<std::size_t>(width), v, width);
}

parsed_tail parse_tail(const bytes& file) {
  parsed_tail t;
  const auto parts = closed_parts(file);
  if (!parts.has_tail) {
    t.problem = "no tail";
    return t;
  }
  const auto walked = walk_region(parts.tail);
  if (!walked.clean) {
    t.problem = "tail region: " + walked.problem;
    return t;
  }
  const bytes& payload = walked.stream;
  std::size_t at = 0;
  bool first = true;
  while (at < payload.size()) {
    if (payload.size() - at < 32 || le(payload, at, 4) != 0x4A424F4Cu) {
      t.problem = "no object at payload offset " + std::to_string(at);
      return t;
    }
    const auto osz = static_cast<std::size_t>(le(payload, at + 8, 4));
    if (osz < 32 || osz > payload.size() - at) {
      t.problem = "bad object size at " + std::to_string(at);
      return t;
    }
    const bytes o(payload.begin() + static_cast<std::ptrdiff_t>(at),
                  payload.begin() + static_cast<std::ptrdiff_t>(at + osz));
    t.objects.push_back(o);
    if (le(o, 12, 4) == 115 && le(o, 22, 2) == 0) {
      t.v0_sizes.push_back(osz);
      const std::size_t prefix = first ? 24 : 16;
      const std::size_t n = (osz - 32 - prefix) / 24;
      if (first) {
        t.interval = static_cast<std::uint32_t>(le(o, 32 + 20, 4));
      }
      for (std::size_t i = 0; i < n; ++i) {
        const std::size_t e = 32 + prefix + 24 * i;
        t.entries.push_back(index_entry{le(o, e, 8), le(o, e + 8, 8), static_cast<std::uint32_t>(le(o, e + 16, 4)),
                                        static_cast<std::uint32_t>(le(o, e + 20, 4))});
      }
      first = false;
    }
    at += osz;
  }
  return t;
}

// The exact tail objects of a writer with no entry: the 56-byte version-0
// object (prefix @14 = 8, @16 = 8, @18 = 24, @20 = 1000) and the 60-byte
// version-1 object (@14 = 12, @16 = 12, @20 = 0, @24 = 16), each with the
// given header flags and timestamp.
bytes empty_tail_payload(std::uint32_t flags, std::uint64_t ts) {
  bytes p;
  app(p, 0x4A424F4Cu, 4);
  app(p, 32, 2);
  app(p, 1, 2);
  app(p, 56, 4);
  app(p, 115, 4);
  app(p, flags, 4);
  app(p, 0, 2);  // client index
  app(p, 0, 2);  // object version 0
  app(p, ts, 8);
  p.resize(p.size() + 14, std::byte{0});
  app(p, 8, 2);
  app(p, 8, 2);
  app(p, 24, 2);
  app(p, 1000, 4);
  app(p, 0x4A424F4Cu, 4);
  app(p, 32, 2);
  app(p, 1, 2);
  app(p, 60, 4);
  app(p, 115, 4);
  app(p, flags, 4);
  app(p, 0, 2);
  app(p, 1, 2);  // object version 1
  app(p, ts, 8);
  p.resize(p.size() + 14, std::byte{0});
  app(p, 12, 2);
  app(p, 12, 2);
  app(p, 0, 2);
  app(p, 0, 4);
  app(p, 16, 4);
  return p;
}

// Writes `n` copies of `object` through one view.
void write_n(blfx::writer& w, const bytes& object, std::uint64_t n) {
  const auto view = blfx::object_view::from_bytes(object);
  ASSERT_TRUE(view.has_value());
  for (std::uint64_t i = 0; i < n; ++i) {
    ASSERT_TRUE(w.write(view.value()).has_value()) << i;
  }
}

// A 32-byte object of type 86 with header flags and timestamp.
bytes keyed(std::uint32_t flags, std::uint64_t ts, std::uint32_t size = 32) {
  return blfx::test::timed_object(86, size, flags, ts);
}

// The data containers of a closed file, walked by hand.
blfx::test::walked_file walk_data(const bytes& file) { return walk_file(data_region(file)); }

}  // namespace

// No object, level 0: the header, an empty data container at 0x90 (osz 32),
// the tail container at 0xB0 (payload 116: the 56- and 60-byte objects,
// flags and timestamp 0; osz 148, no pad) and an empty final container
// (32): 356 bytes; 0x10 = 0x18 = 356, 0x48 = 0xB0, 0x50 = 148, 0x54 = 32,
// 0x20 = 0 (the reference library's no-object file, format-notes §8).
TEST(WriterTail, NoObjectFile) {
  auto s = make_sink_writer(level(0));
  ASSERT_TRUE(s->close().has_value());
  const bytes& f = s.bytes();
  ASSERT_EQ(f.size(), 356u);
  EXPECT_EQ(read_le(f, 0x10, 8), 356u);
  EXPECT_EQ(read_le(f, 0x18, 8), 356u);
  EXPECT_EQ(read_le(f, 0x20, 4), 0u);
  EXPECT_EQ(read_le(f, 0x48, 8), 0xB0u);
  EXPECT_EQ(read_le(f, 0x50, 4), 148u);
  EXPECT_EQ(read_le(f, 0x54, 4), 32u);
  const auto walked = walk_file(f);
  ASSERT_TRUE(walked.clean) << walked.problem;
  ASSERT_EQ(walked.containers.size(), 3u);
  EXPECT_EQ(walked.containers[0].offset, 0x90u);
  EXPECT_EQ(walked.containers[0].object_size, 32u);
  EXPECT_EQ(walked.containers[0].declared_length, 0u);
  EXPECT_EQ(walked.containers[1].offset, 0xB0u);
  EXPECT_EQ(walked.containers[1].object_size, 148u);
  EXPECT_EQ(walked.containers[1].method, 0u);
  EXPECT_EQ(walked.containers[1].payload, empty_tail_payload(0, 0));
  EXPECT_EQ(walked.containers[2].offset, 0x144u);
  EXPECT_EQ(walked.containers[2].object_size, 32u);
  EXPECT_EQ(walked.containers[2].declared_length, 0u);
  for (const auto& c : walked.containers) {
    EXPECT_TRUE(c.zero_fields) << c.offset;  // +18, +20, +28 zero
  }
  auto r = blfx::reader::open(blfx::make_memory_source(f));
  ASSERT_TRUE(r.has_value());
  EXPECT_EQ(r.value().info().tail, blfx::tail_status::valid);
  EXPECT_TRUE(r.value().info().closed);
  const auto out = blfx::test::read_reader(r.value());
  EXPECT_TRUE(out.ended);
  EXPECT_EQ(out.events.size(), 0u);
}

// The same at level 6: the empty data and final containers hold the zlib
// stream of no bytes (method 2, payload length 0; 40 bytes with zlib, as
// the reference library writes them), and the tail container is
// compressed (method 2, payload length 116).
TEST(WriterTail, NoObjectFileLevel6) {
  auto s = make_sink_writer(level(6));
  ASSERT_TRUE(s->close().has_value());
  const bytes& f = s.bytes();
  const auto walked = walk_file(f);
  ASSERT_TRUE(walked.clean) << walked.problem;
  ASSERT_EQ(walked.containers.size(), 3u);
  for (const std::size_t i : {std::size_t{0}, std::size_t{2}}) {
    SCOPED_TRACE(i);
    EXPECT_EQ(walked.containers[i].method, 2u);
    EXPECT_EQ(walked.containers[i].declared_length, 0u);
    EXPECT_TRUE(walked.containers[i].payload.empty());
    if (BLFX_EXPECT_ZLIB_NG == 0) {
      EXPECT_EQ(walked.containers[i].object_size, 40u);
    }
  }
  EXPECT_EQ(walked.containers[1].method, 2u);
  EXPECT_EQ(walked.containers[1].declared_length, 116u);
  EXPECT_EQ(walked.containers[1].payload, empty_tail_payload(0, 0));
  EXPECT_EQ(read_le(f, 0x48, 8), walked.containers[1].offset);
  EXPECT_EQ(read_le(f, 0x10, 8), f.size());
  EXPECT_EQ(read_le(f, 0x18, 8), 144u + 32u + 32u + 116u + 32u);
}

// Objects ending exactly at 131072 payload bytes, then close(): that full
// container, no empty one, then the tail (levels 0 and 6; format-notes §8).
TEST(WriterTail, ExactFillThenClose) {
  for (const int l : {0, 6}) {
    SCOPED_TRACE(l);
    auto s = make_sink_writer(level(l));
    ASSERT_TRUE(write_bytes(*s, make_object(86, 131072 - 100, 1)).has_value());
    ASSERT_TRUE(write_bytes(*s, make_object(86, 100, 2)).has_value());
    ASSERT_TRUE(s->close().has_value());
    const auto walked = walk_data(s.bytes());
    ASSERT_TRUE(walked.clean) << walked.problem;
    ASSERT_EQ(walked.containers.size(), 1u);
    EXPECT_EQ(walked.containers[0].declared_length, 131072u);
    EXPECT_EQ(parse_tail(s.bytes()).problem, "");
  }
}

// The same with one flush(container) between: the full container and one
// empty one (the flush writes none: the full container stands for it; the
// close writes the empty one).
TEST(WriterTail, ExactFillFlushClose) {
  for (const int l : {0, 6}) {
    SCOPED_TRACE(l);
    auto s = make_sink_writer(level(l));
    ASSERT_TRUE(write_bytes(*s, make_object(86, 131072, 1)).has_value());
    ASSERT_TRUE(s->flush(flush_mode::container).has_value());
    ASSERT_TRUE(s->close().has_value());
    const auto walked = walk_data(s.bytes());
    ASSERT_TRUE(walked.clean) << walked.problem;
    ASSERT_EQ(walked.containers.size(), 2u);
    EXPECT_EQ(walked.containers[0].declared_length, 131072u);
    EXPECT_EQ(walked.containers[1].declared_length, 0u);
  }
}

// The same with two flushes: the full container and two empty ones.
TEST(WriterTail, ExactFillTwoFlushes) {
  for (const int l : {0, 6}) {
    SCOPED_TRACE(l);
    auto s = make_sink_writer(level(l));
    ASSERT_TRUE(write_bytes(*s, make_object(86, 131072, 1)).has_value());
    ASSERT_TRUE(s->flush(flush_mode::container).has_value());
    ASSERT_TRUE(s->flush(flush_mode::container).has_value());
    ASSERT_TRUE(s->close().has_value());
    const auto walked = walk_data(s.bytes());
    ASSERT_TRUE(walked.clean) << walked.problem;
    ASSERT_EQ(walked.containers.size(), 3u);
    EXPECT_EQ(walked.containers[0].declared_length, 131072u);
    EXPECT_EQ(walked.containers[1].declared_length, 0u);
    EXPECT_EQ(walked.containers[2].declared_length, 0u);
  }
}

// [objects][flush][close]: one empty data container before the tail; a
// flush followed by objects adds none.
TEST(WriterTail, FlushThenCloseEmptyContainer) {
  {
    auto s = make_sink_writer(level(0));
    ASSERT_TRUE(write_bytes(*s, make_object(86, 56, 1)).has_value());
    ASSERT_TRUE(s->flush(flush_mode::container).has_value());
    ASSERT_TRUE(s->close().has_value());
    const auto walked = walk_data(s.bytes());
    ASSERT_TRUE(walked.clean) << walked.problem;
    ASSERT_EQ(walked.containers.size(), 2u);
    EXPECT_EQ(walked.containers[0].declared_length, 56u);
    EXPECT_EQ(walked.containers[1].declared_length, 0u);
    EXPECT_EQ(walked.containers[1].object_size, 32u);
  }
  {
    auto s = make_sink_writer(level(0));
    ASSERT_TRUE(write_bytes(*s, make_object(86, 56, 1)).has_value());
    ASSERT_TRUE(s->flush(flush_mode::container).has_value());
    ASSERT_TRUE(write_bytes(*s, make_object(86, 56, 2)).has_value());
    ASSERT_TRUE(s->close().has_value());
    const auto walked = walk_data(s.bytes());
    ASSERT_TRUE(walked.clean) << walked.problem;
    ASSERT_EQ(walked.containers.size(), 2u);
    EXPECT_EQ(walked.containers[0].declared_length, 56u);
    EXPECT_EQ(walked.containers[1].declared_length, 56u);
  }
}

// Placement and thinning, 16-byte objects at level 0 (each full container
// holds 8192 of them; the object at ordinal i starts at stream byte 16i):
// N = 1000 -> no entry (the 56-byte first object); 1001 -> one, ordinal
// 1000; 2002 -> 1000 and 2001; 84084 -> 84 entries (2048 + 72 bytes);
// 1001000 -> 1000 entries (2048, 11 x 2040, 144); 1002001 -> the 1000-entry
// list thinned to its 2nd, 4th, ... entries (500), @20 = 2000 (2048, 5 x
// 2040, 96). The reference library's placement (format-notes §15).
TEST(WriterTail, PlacementAndThinning) {
  struct row {
    std::uint64_t n;
    std::vector<std::uint64_t> ordinals;
    std::vector<std::size_t> sizes;
    std::uint32_t interval;
  };
  const auto every = [](std::uint64_t first, std::uint64_t step, std::size_t count) {
    std::vector<std::uint64_t> v;
    for (std::size_t i = 0; i < count; ++i) {
      v.push_back(first + step * i);
    }
    return v;
  };
  std::vector<std::size_t> full_1000 = {2048};
  full_1000.insert(full_1000.end(), 11, 2040);
  full_1000.push_back(144);
  std::vector<std::size_t> thinned = {2048};
  thinned.insert(thinned.end(), 5, 2040);
  thinned.push_back(96);
  const row rows[] = {
      {1000, {}, {56}, 1000},
      {1001, {1000}, {80}, 1000},
      {2002, {1000, 2001}, {104}, 1000},
      {84084, every(1000, 1001, 84), {2048, 72}, 1000},
      {1001000, every(1000, 1001, 1000), full_1000, 1000},
      {1002001, every(1000 + 1001, 2002, 500), thinned, 2000},
  };
  const bytes object = make_object(86, 16, 1);
  for (const row& r : rows) {
    SCOPED_TRACE(r.n);
    auto s = make_sink_writer(level(0));
    write_n(*s, object, r.n);
    ASSERT_TRUE(s->close().has_value());
    const parsed_tail t = parse_tail(s.bytes());
    ASSERT_EQ(t.problem, "");
    EXPECT_EQ(t.v0_sizes, r.sizes);
    EXPECT_EQ(t.interval, r.interval);
    ASSERT_EQ(t.entries.size(), r.ordinals.size());
    for (std::size_t i = 0; i < t.entries.size(); ++i) {
      const index_entry& e = t.entries[i];
      ASSERT_GE(e.container, 144u);
      ASSERT_EQ((e.container - 144) % (32 + 131072), 0u) << i;
      const std::uint64_t ordinal = ((e.container - 144) / (32 + 131072) * 131072 + e.offset) / 16;
      EXPECT_EQ(ordinal, r.ordinals[i]) << i;
      EXPECT_EQ(e.key, 0u);  // 16-byte objects have no key
      EXPECT_EQ(e.last, 0u);
    }
  }
}

// Each entry holds the largest seek key of the objects up to and including
// its own (format-notes §16): increasing keys; a spike at ordinal 1500,
// which later entries carry; a restart (keys drop, the entries keep the
// maximum); and flags-1 keys, raw x 10000, at the largest raw value the
// writer takes (ordinal 500 holds 922337203685477, key
// 9223372036854770000, which every entry carries). A flags-1 key that
// wraps modulo 2^64 comes from an object the writer refuses (format-notes
// §8): that row is the index builder's own (tests/unit/
// writer_internal_test.cpp, Writer.IndexBuilderKeyWrapsModulo2To64).
TEST(WriterTail, EntryKeyRunningMaximum) {
  const auto entries_of = [](const auto& ts_of, std::uint32_t flags) {
    auto s = make_sink_writer(level(0));
    for (std::uint64_t i = 0; i < 3003; ++i) {
      EXPECT_TRUE(write_bytes(*s, keyed(flags, ts_of(i))).has_value());
    }
    EXPECT_TRUE(s->close().has_value());
    return parse_tail(s.bytes()).entries;
  };
  {
    SCOPED_TRACE("increasing");
    const auto e = entries_of([](std::uint64_t i) { return 10 * i; }, 2);
    ASSERT_EQ(e.size(), 3u);  // ordinals 1000, 2001, 3002
    EXPECT_EQ(e[0].key, 10000u);
    EXPECT_EQ(e[1].key, 20010u);
    EXPECT_EQ(e[2].key, 30020u);
  }
  {
    SCOPED_TRACE("spike");
    const auto e = entries_of([](std::uint64_t i) { return i == 1500 ? std::uint64_t{1000000000000} : 10 * i; }, 2);
    ASSERT_EQ(e.size(), 3u);
    EXPECT_EQ(e[0].key, 10000u);
    EXPECT_EQ(e[1].key, 1000000000000u);
    EXPECT_EQ(e[2].key, 1000000000000u);
  }
  {
    SCOPED_TRACE("restart");
    const auto e = entries_of([](std::uint64_t i) { return i < 1500 ? 10 * i : 10 * (i - 1500); }, 2);
    ASSERT_EQ(e.size(), 3u);
    EXPECT_EQ(e[0].key, 10000u);
    EXPECT_EQ(e[1].key, 14990u);  // ordinal 1499
    EXPECT_EQ(e[2].key, 15020u);  // ordinal 3002: 10 x 1502
  }
  {
    SCOPED_TRACE("flags 1, largest written");
    const auto e = entries_of([](std::uint64_t i) { return i == 500 ? std::uint64_t{922337203685477} : i; }, 1);
    ASSERT_EQ(e.size(), 3u);
    EXPECT_EQ(e[0].key, 9223372036854770000u);
    EXPECT_EQ(e[1].key, 9223372036854770000u);
    EXPECT_EQ(e[2].key, 9223372036854770000u);
  }
}

// Header versions 0, 2, 3 and 4 give their key from +16 and +24 like
// version 1 (the reference library's rule, whatever the header version);
// objects of 16 to 31 bytes are counted and may be due but leave the
// maximum unchanged.
TEST(WriterTail, KeysAnyHeaderVersionAndShortObjects) {
  for (const std::uint16_t version : {std::uint16_t{0}, std::uint16_t{2}, std::uint16_t{3}, std::uint16_t{4}}) {
    SCOPED_TRACE(version);
    auto s = make_sink_writer(level(0));
    for (std::uint64_t i = 0; i < 1001; ++i) {
      blfx::test::object_options o;
      o.header_version = version;
      bytes b = make_object(86, 48, 1, o);
      put(b, 16, 2, 4);       // flags: nanoseconds
      put(b, 24, 7 * i, 8);  // timestamp
      ASSERT_TRUE(write_bytes(*s, b).has_value());
    }
    ASSERT_TRUE(s->close().has_value());
    const auto t = parse_tail(s.bytes());
    ASSERT_EQ(t.problem, "");
    ASSERT_EQ(t.entries.size(), 1u);
    EXPECT_EQ(t.entries[0].key, 7000u);
    EXPECT_EQ(t.entries[0].offset, 48000u);
  }
  // 500 keyed objects (keys 0..4990), then 20-byte objects: ordinal 1000
  // is a 20-byte object, due, at stream byte 500 x 32 + 500 x 20.
  auto s = make_sink_writer(level(0));
  for (std::uint64_t i = 0; i < 500; ++i) {
    ASSERT_TRUE(write_bytes(*s, keyed(2, 10 * i)).has_value());
  }
  write_n(*s, make_object(86, 20, 3), 501);
  ASSERT_TRUE(s->close().has_value());
  const auto t = parse_tail(s.bytes());
  ASSERT_EQ(t.problem, "");
  ASSERT_EQ(t.entries.size(), 1u);
  EXPECT_EQ(t.entries[0].key, 4990u);
  EXPECT_EQ(t.entries[0].container, 144u);
  EXPECT_EQ(t.entries[0].offset, 500u * 32u + 500u * 20u);
}

// Every object written counts: 5 app_text objects of source 0 written by
// write(), then CAN messages: the entries are at stream ordinals 1000 and
// 2001 (CAN messages 995 and 1996); type-10 objects (allowed) and type-115
// objects count too.
TEST(WriterTail, PlacementCountsEveryObject) {
  {
    auto s = make_sink_writer(level(0));
    for (std::uint32_t i = 0; i < 5; ++i) {
      bytes app = make_object(65, 48, i + 1);
      put(app, 32, 0, 4);  // source 0
      put(app, 40, 0, 4);  // no text
      ASSERT_TRUE(write_bytes(*s, app).has_value());
    }
    write_n(*s, make_object(1, 48, 9), 1997);
    ASSERT_TRUE(s->close().has_value());
    const auto t = parse_tail(s.bytes());
    ASSERT_EQ(t.problem, "");
    ASSERT_EQ(t.entries.size(), 2u);
    EXPECT_EQ(t.entries[0].container, 144u);
    EXPECT_EQ(t.entries[0].offset, 1000u * 48u);
    EXPECT_EQ(t.entries[1].offset, 2001u * 48u);
  }
  {
    writer_options o = level(0);
    o.allow_container_objects = true;
    auto s = make_sink_writer(o);
    for (std::uint32_t i = 0; i < 3; ++i) {
      ASSERT_TRUE(write_bytes(*s, make_object(10, 48, i + 1)).has_value());
      ASSERT_TRUE(write_bytes(*s, make_object(115, 48, i + 1)).has_value());
    }
    write_n(*s, make_object(1, 48, 9), 995);
    ASSERT_TRUE(s->close().has_value());
    const auto t = parse_tail(s.bytes());
    ASSERT_EQ(t.problem, "");
    ASSERT_EQ(t.entries.size(), 1u);
    EXPECT_EQ(t.entries[0].offset, 1000u * 48u);
  }
}

// An object due right after an exact fill (ordinals 0..999 fill the first
// container exactly; ordinal 1000 is due): its entry is (the full
// container's offset, 131072), as the reference library writes it (levels 0
// and 6).
TEST(WriterTail, EntryAfterExactFill) {
  for (const int l : {0, 6}) {
    SCOPED_TRACE(l);
    auto s = make_sink_writer(level(l));
    write_n(*s, make_object(86, 128, 1), 999);
    ASSERT_TRUE(write_bytes(*s, make_object(86, 131072 - 999 * 128, 2)).has_value());
    write_n(*s, make_object(86, 64, 3), 5);
    ASSERT_TRUE(s->close().has_value());
    const auto t = parse_tail(s.bytes());
    ASSERT_EQ(t.problem, "");
    ASSERT_EQ(t.entries.size(), 1u);
    EXPECT_EQ(t.entries[0].container, 144u);
    EXPECT_EQ(t.entries[0].offset, 131072u);
  }
}

// The same with a flush between: the flush stands for the reference
// library's write of the full container, so the entry is (the next
// container, 0).
TEST(WriterTail, EntryAfterExactFillAndFlush) {
  for (const int l : {0, 6}) {
    SCOPED_TRACE(l);
    auto s = make_sink_writer(level(l));
    write_n(*s, make_object(86, 128, 1), 999);
    ASSERT_TRUE(write_bytes(*s, make_object(86, 131072 - 999 * 128, 2)).has_value());
    ASSERT_TRUE(s->flush(flush_mode::container).has_value());
    write_n(*s, make_object(86, 64, 3), 5);
    ASSERT_TRUE(s->close().has_value());
    const auto walked = walk_data(s.bytes());
    ASSERT_TRUE(walked.clean) << walked.problem;
    ASSERT_EQ(walked.containers.size(), 2u);
    const auto t = parse_tail(s.bytes());
    ASSERT_EQ(t.problem, "");
    ASSERT_EQ(t.entries.size(), 1u);
    EXPECT_EQ(t.entries[0].container, walked.containers[1].offset);
    EXPECT_EQ(t.entries[0].offset, 0u);
  }
}

// A due object that crosses a container's end: its entry names the
// container of its first byte and its offset there.
TEST(WriterTail, EntryOfStraddlingObject) {
  auto s = make_sink_writer(level(0));
  write_n(*s, make_object(86, 128, 1), 999);
  ASSERT_TRUE(write_bytes(*s, make_object(86, 131072 - 999 * 128 - 10, 2)).has_value());
  ASSERT_TRUE(write_bytes(*s, make_object(86, 100, 3)).has_value());  // ordinal 1000: 10 bytes here, 90 in the next
  ASSERT_TRUE(s->close().has_value());
  const auto t = parse_tail(s.bytes());
  ASSERT_EQ(t.problem, "");
  ASSERT_EQ(t.entries.size(), 1u);
  EXPECT_EQ(t.entries[0].container, 144u);
  EXPECT_EQ(t.entries[0].offset, 131062u);
}

// Every tail object's header holds the flags and timestamp of the last
// object written of 32 bytes or more: 2 and 7 after a 56-byte object; still
// 2 and 7 after a 20-byte object written last; 0 and 0 with no object.
TEST(WriterTail, TailHeadersFromLastObject) {
  const auto check = [](const bytes& file, std::uint32_t flags, std::uint64_t ts) {
    const auto t = parse_tail(file);
    ASSERT_EQ(t.problem, "");
    ASSERT_EQ(t.objects.size(), 2u);
    for (const bytes& o : t.objects) {
      EXPECT_EQ(read_le(o, 4, 2), 32u);   // header size
      EXPECT_EQ(read_le(o, 6, 2), 1u);    // header version
      EXPECT_EQ(read_le(o, 16, 4), flags);
      EXPECT_EQ(read_le(o, 20, 2), 0u);   // client index
      EXPECT_EQ(read_le(o, 24, 8), ts);
    }
    EXPECT_EQ(read_le(t.objects[0], 22, 2), 0u);  // object versions 0, then 1
    EXPECT_EQ(read_le(t.objects[1], 22, 2), 1u);
  };
  {
    auto s = make_sink_writer(level(0));
    ASSERT_TRUE(write_bytes(*s, keyed(1, 3, 40)).has_value());
    ASSERT_TRUE(write_bytes(*s, keyed(2, 7, 56)).has_value());
    ASSERT_TRUE(s->close().has_value());
    check(s.bytes(), 2, 7);
  }
  {
    auto s = make_sink_writer(level(0));
    ASSERT_TRUE(write_bytes(*s, keyed(2, 7, 56)).has_value());
    ASSERT_TRUE(write_bytes(*s, make_object(86, 20, 5)).has_value());
    ASSERT_TRUE(s->close().has_value());
    check(s.bytes(), 2, 7);
  }
  {
    auto s = make_sink_writer(level(0));
    ASSERT_TRUE(s->close().has_value());
    check(s.bytes(), 0, 0);
  }
}

// With a version field below 4010600 (readers ignore 0x48 there) no tail is
// written, and close() writes no empty container: the file is as before the
// tail was written (format-notes §8).
TEST(WriterTail, NoTailBelowVersion4010600) {
  writer_options o = level(0);
  o.version_field = 4010599;
  {
    auto s = make_sink_writer(o);
    for (std::uint32_t i = 0; i < 3; ++i) {
      ASSERT_TRUE(write_bytes(*s, make_object(86, 56, i + 1)).has_value());
    }
    ASSERT_TRUE(s->close().has_value());
    const bytes& f = s.bytes();
    ASSERT_EQ(f.size(), 144u + 32u + 168u);
    EXPECT_EQ(read_le(f, 0x48, 8), 0u);
    EXPECT_EQ(read_le(f, 0x50, 4), 0u);
    EXPECT_EQ(read_le(f, 0x54, 4), 0u);
    EXPECT_EQ(read_le(f, 0x10, 8), f.size());
  }
  {
    auto s = make_sink_writer(o);
    ASSERT_TRUE(s->close().has_value());
    EXPECT_EQ(s.bytes().size(), 144u);
  }
}

// 0x20 counts the data objects only, not the tail's; 0x18 sums 32 + the
// payload of every container, the tail's and the final one's included.
// statistics() before close: tail fields 0, the tail not counted; after
// close: tail_offset, tail_length and final_length as 0x48, 0x50, 0x54.
TEST(WriterTail, HeaderCountsAtClose) {
  auto s = make_sink_writer(level(6));
  for (std::uint32_t i = 0; i < 2500; ++i) {
    ASSERT_TRUE(write_bytes(*s, keyed(2, i, 48)).has_value());
  }
  const blfx::file_info before = s->statistics();
  EXPECT_EQ(before.tail_offset, 0u);
  EXPECT_EQ(before.tail_length, 0u);
  EXPECT_EQ(before.final_length, 0u);
  EXPECT_EQ(before.object_count, 2500u);
  EXPECT_EQ(before.uncompressed_size, 144u + 32u + 2500u * 48u);
  ASSERT_TRUE(s->close().has_value());
  const bytes& f = s.bytes();
  EXPECT_EQ(read_le(f, 0x20, 4), 2500u);
  const auto whole = walk_file(f);
  ASSERT_TRUE(whole.clean) << whole.problem;
  std::uint64_t sum = 144;
  for (const auto& c : whole.containers) {
    sum += 32 + c.declared_length;
  }
  EXPECT_EQ(read_le(f, 0x18, 8), sum);
  EXPECT_EQ(read_le(f, 0x10, 8), f.size());
  const blfx::file_info after = s->statistics();
  EXPECT_EQ(after.tail_offset, read_le(f, 0x48, 8));
  EXPECT_EQ(after.tail_length, read_le(f, 0x50, 4));
  EXPECT_EQ(after.final_length, read_le(f, 0x54, 4));
  EXPECT_NE(after.tail_offset, 0u);
  EXPECT_EQ(after.object_count, 2500u);
  auto r = blfx::reader::open(blfx::make_memory_source(f));
  ASSERT_TRUE(r.has_value());
  EXPECT_EQ(r.value().info().tail_offset, after.tail_offset);
  EXPECT_EQ(r.value().info().tail_length, after.tail_length);
  EXPECT_EQ(r.value().info().final_length, after.final_length);
}

// copy() from a reader returning the tail's objects: they are data in the
// copy (counted), which gets its own tail over what it writes.
TEST(WriterTail, CopyHasItsOwnTail) {
  auto src = make_sink_writer(level(0));
  for (std::uint32_t i = 0; i < 3; ++i) {
    ASSERT_TRUE(write_bytes(*src, keyed(2, i, 56)).has_value());
  }
  ASSERT_TRUE(src->close().has_value());
  blfx::reader_options ro;
  ro.return_tail_objects = true;
  auto r = blfx::reader::open(blfx::make_memory_source(src.bytes()), ro);
  ASSERT_TRUE(r.has_value());
  auto dst = make_sink_writer(level(0));
  ASSERT_TRUE(blfx::copy(r.value(), *dst).has_value());
  ASSERT_TRUE(dst->close().has_value());
  const bytes& f = dst.bytes();
  EXPECT_EQ(read_le(f, 0x20, 4), 5u);
  const auto walked = walk_data(f);
  ASSERT_TRUE(walked.clean) << walked.problem;
  const auto src_tail = parse_tail(src.bytes());
  ASSERT_EQ(src_tail.problem, "");
  bytes want = walk_data(src.bytes()).stream;
  for (const bytes& o : src_tail.objects) {
    want.insert(want.end(), o.begin(), o.end());
  }
  EXPECT_EQ(walked.stream, want);
  const auto t = parse_tail(f);
  ASSERT_EQ(t.problem, "");
  EXPECT_EQ(t.objects.size(), 2u);
}

// The destructor without close() writes the same file as close() (the
// tail included).
TEST(WriterTail, DestructorWritesTail) {
  const auto write_some = [](blfx::writer& w) {
    for (std::uint32_t i = 0; i < 1500; ++i) {
      ASSERT_TRUE(write_bytes(w, keyed(2, i, 48)).has_value());
    }
  };
  auto closed = make_sink_writer(level(6));
  write_some(*closed);
  ASSERT_TRUE(closed->close().has_value());
  auto dropped = make_sink_writer(level(6));
  write_some(*dropped);
  dropped.w.reset();
  EXPECT_EQ(dropped.bytes(), closed.bytes());
  EXPECT_NE(read_le(dropped.bytes(), 0x48, 8), 0u);
}
