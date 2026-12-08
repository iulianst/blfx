// blfx::reader through its public API: peek, next, skip, rewind, the file
// information it reports, moves, owned copies and the opaque header decode
// (CAN_and_General §3.1.3 to §3.1.6; docs/format-notes.md §2, §6). Files come
// from the test-side hand assembler; every expected value is written here.
#include "blf_builder.hpp"
#include "object_read.hpp"

#include <blfx/object.hpp>
#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace {

using blfx::errc;
using blfx::object_flags;
using blfx::reader;
using blfx::test::append;
using blfx::test::blf_builder;
using blfx::test::make_object;
using blfx::test::object_options;

// Three CAN messages a, b, c (type 86, 56 bytes, timestamps 1, 2, 3 ms) in
// one stored container.
struct three {
  std::vector<std::byte> a, b, c, file;
  three() {
    object_options o;
    o.timestamp = 1000000;
    a = make_object(86, 56, 1, o);
    o.timestamp = 2000000;
    b = make_object(86, 56, 2, o);
    o.timestamp = 3000000;
    c = make_object(86, 56, 3, o);
    std::vector<std::byte> stream;
    append(stream, a);
    append(stream, b);
    append(stream, c);
    blf_builder f;
    f.container(stream);
    file = f.bytes();
  }
};

reader open(const std::vector<std::byte>& file) {
  auto r = reader::open(blfx::make_memory_source(file));
  EXPECT_TRUE(r.has_value());
  return std::move(r).value();
}

std::vector<std::byte> bytes_of(const blfx::object_view& v) {
  const auto s = v.bytes();
  return {s.begin(), s.end()};
}

}  // namespace

TEST(Reader, PeekIdempotent) {
  const three t;
  reader r = open(t.file);
  for (int i = 0; i < 3; ++i) {
    auto h = r.peek();
    ASSERT_TRUE(h.has_value());
    ASSERT_TRUE(h.value().has_value());
    EXPECT_EQ(h.value()->object_type_raw, 86u);
    EXPECT_EQ(h.value()->timestamp, 1000000u);
    EXPECT_EQ(h.value()->object_size, 56u);
  }
  auto v = r.next();
  ASSERT_TRUE(v.has_value() && v.value().has_value());
  EXPECT_EQ(bytes_of(*v.value()), t.a);
  EXPECT_EQ(v.value()->header().timestamp, 1000000u);
  auto h = r.peek();
  ASSERT_TRUE(h.has_value() && h.value().has_value());
  EXPECT_EQ(h.value()->timestamp, 2000000u);
  ASSERT_TRUE(r.skip().value());
  ASSERT_TRUE(r.skip().value());
  auto end = r.peek();
  ASSERT_TRUE(end.has_value());
  EXPECT_FALSE(end.value().has_value());
  EXPECT_FALSE(r.peek().value().has_value());
}

TEST(Reader, SkipAdvances) {
  const three t;
  reader r = open(t.file);
  auto s = r.skip();
  ASSERT_TRUE(s.has_value());
  EXPECT_TRUE(s.value());
  auto v = r.next();
  ASSERT_TRUE(v.has_value() && v.value().has_value());
  EXPECT_EQ(bytes_of(*v.value()), t.b);
  EXPECT_TRUE(r.skip().value());
  auto end = r.skip();
  ASSERT_TRUE(end.has_value());
  EXPECT_FALSE(end.value());
  EXPECT_FALSE(r.next().value().has_value());
}

// A skip after a peek passes over the peeked object.
TEST(Reader, PeekThenSkip) {
  const three t;
  reader r = open(t.file);
  ASSERT_TRUE(r.peek().value().has_value());
  ASSERT_TRUE(r.skip().value());
  auto v = r.next();
  ASSERT_TRUE(v.has_value() && v.value().has_value());
  EXPECT_EQ(bytes_of(*v.value()), t.b);
}

TEST(Reader, RewindRestarts) {
  const three t;
  reader r = open(t.file);
  ASSERT_TRUE(r.next().value().has_value());
  ASSERT_TRUE(r.next().value().has_value());
  ASSERT_TRUE(r.rewind().has_value());
  auto v = r.next();
  ASSERT_TRUE(v.has_value() && v.value().has_value());
  EXPECT_EQ(bytes_of(*v.value()), t.a);
  // Rewinding at the end, and after a peek, starts again too.
  ASSERT_TRUE(r.skip().value());
  ASSERT_TRUE(r.skip().value());
  EXPECT_FALSE(r.next().value().has_value());
  ASSERT_TRUE(r.rewind().has_value());
  ASSERT_TRUE(r.peek().value().has_value());
  ASSERT_TRUE(r.rewind().has_value());
  const auto out = blfx::test::read_reader(r);
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.objects(), 3u);
  EXPECT_EQ(out.events[2].bytes, t.c);
}

// A file whose writer never closed it: the provisional header (file length
// 0) and no pad after its last container. Every object is read; closed is
// false. A complete closed-looking header says closed.
TEST(Reader, NeverClosedFileReadsAll) {
  const auto a = make_object(86, 56, 1);
  const auto b = make_object(71, 69, 2);  // 1 pad byte
  std::vector<std::byte> stream;
  append(stream, a);
  append(stream, b, 1);
  blf_builder f;
  blfx::test::container_options o;
  o.pad = 0;  // 32 + 126 = 158 bytes: 2 pad bytes missing
  f.container(stream, o);
  {
    auto r = reader::open(blfx::make_memory_source(f.bytes()));
    ASSERT_TRUE(r.has_value());
    EXPECT_FALSE(r.value().info().closed);
    EXPECT_EQ(r.value().info().file_length, 0u);
    EXPECT_EQ(r.value().info().actual_file_size, f.size());
    const auto out = blfx::test::read_reader(r.value());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.events.size(), 2u);
    ASSERT_EQ(out.objects(), 2u);
    EXPECT_EQ(out.events[1].bytes, b);
  }
  // The same file cut inside its container: no object is complete before
  // the cut container, so the read reports the cut file.
  {
    auto cut = f.bytes();
    cut.resize(cut.size() - 10);
    const auto out = blfx::test::read_all(cut);
    ASSERT_TRUE(out.ended);
    EXPECT_EQ(out.objects(), 0u);
    ASSERT_EQ(out.errors().size(), 1u);
    EXPECT_EQ(out.errors()[0], errc::truncated);
  }
  // With a second container cut: the first container's objects, then the cut.
  {
    blf_builder g;
    g.container(stream);
    g.container(make_object(86, 56, 3));
    auto cut = g.bytes();
    cut.resize(cut.size() - 5);
    const auto out = blfx::test::read_all(cut);
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.objects(), 2u);
    ASSERT_EQ(out.events.size(), 3u);
    EXPECT_EQ(out.events[2].error.code, errc::truncated);
  }
  // A file length at 0x10: closed.
  {
    auto g = f;
    g.put_u64(0x10, g.size());
    auto r = reader::open(blfx::make_memory_source(g.bytes()));
    ASSERT_TRUE(r.has_value());
    EXPECT_TRUE(r.value().info().closed);
    EXPECT_EQ(r.value().info().file_length, g.size());
  }
}

// objects_read counts the objects next() and skip() passed; peek() does not
// count, rewind() keeps the count.
TEST(Reader, ObjectsReadCounts) {
  const three t;
  reader r = open(t.file);
  EXPECT_EQ(r.info().objects_read, 0u);
  ASSERT_TRUE(r.peek().value().has_value());
  EXPECT_EQ(r.info().objects_read, 0u);
  ASSERT_TRUE(r.next().value().has_value());
  EXPECT_EQ(r.info().objects_read, 1u);
  ASSERT_TRUE(r.skip().value());
  EXPECT_EQ(r.info().objects_read, 2u);
  ASSERT_TRUE(r.next().value().has_value());
  EXPECT_EQ(r.info().objects_read, 3u);
  EXPECT_FALSE(r.next().value().has_value());
  EXPECT_FALSE(r.skip().value());
  EXPECT_EQ(r.info().objects_read, 3u);
  ASSERT_TRUE(r.rewind().has_value());
  EXPECT_EQ(r.info().objects_read, 3u);
  ASSERT_TRUE(r.next().value().has_value());
  EXPECT_EQ(r.info().objects_read, 4u);
}

TEST(Reader, MovedFromIsInvalidState) {
  const three t;
  reader r = open(t.file);
  ASSERT_TRUE(r.next().value().has_value());
  reader moved = std::move(r);
  // NOLINTBEGIN(bugprone-use-after-move): the moved-from state is under test.
  EXPECT_EQ(r.next().error().code, errc::invalid_state);
  EXPECT_EQ(r.peek().error().code, errc::invalid_state);
  EXPECT_EQ(r.skip().error().code, errc::invalid_state);
  EXPECT_EQ(r.rewind().error().code, errc::invalid_state);
  EXPECT_EQ(r.info().objects_read, 0u);
  EXPECT_EQ(r.info().header_length, 0u);
  // NOLINTEND(bugprone-use-after-move)
  auto v = moved.next();
  ASSERT_TRUE(v.has_value() && v.value().has_value());
  EXPECT_EQ(bytes_of(*v.value()), t.b);
  EXPECT_EQ(moved.info().objects_read, 2u);
  // Move assignment.
  reader other = open(t.file);
  other = std::move(moved);
  auto w = other.next();
  ASSERT_TRUE(w.has_value() && w.value().has_value());
  EXPECT_EQ(bytes_of(*w.value()), t.c);
}

TEST(Reader, OpenRefusals) {
  EXPECT_EQ(reader::open(std::unique_ptr<blfx::byte_source>{}).error().code, errc::invalid_argument);
  std::vector<std::byte> tiny(100, std::byte{0});
  EXPECT_EQ(reader::open(blfx::make_memory_source(tiny)).error().code, errc::not_blf);
  blf_builder f;
  f.put_u32(4, 128);
  EXPECT_EQ(reader::open(blfx::make_memory_source(f.bytes())).error().code, errc::bad_header);
  // A header-only file opens and holds no object.
  const auto out = blfx::test::read_all(blf_builder{}.bytes());
  EXPECT_FALSE(out.open_error);
  EXPECT_TRUE(out.ended);
  EXPECT_TRUE(out.events.empty());
}

TEST(Reader, InfoReportsHeaderFields) {
  blf_builder f;
  f.container(make_object(86, 56, 1));
  f.put_u32(0x08, 4010600);
  std::vector<std::byte> file = f.bytes();
  file[0x0C] = std::byte{5};
  file[0x0D] = std::byte{6};
  file[0x0E] = std::byte{1};
  file[0x0F] = std::byte{2};
  file[0x24] = std::byte{3};
  auto r = reader::open(blfx::make_memory_source(file));
  ASSERT_TRUE(r.has_value());
  const auto& i = r.value().info();
  EXPECT_EQ(i.header_length, 144u);
  EXPECT_EQ(i.version_field, 4010600u);
  EXPECT_EQ(i.application_id, 5u);
  EXPECT_EQ(i.compression_level, 6u);
  EXPECT_EQ(i.application_major, 1u);
  EXPECT_EQ(i.application_minor, 2u);
  EXPECT_EQ(i.application_build, 3u);
  EXPECT_EQ(i.actual_file_size, file.size());
  EXPECT_EQ(i.objects_read, 0u);
  // A header with no start-time-2 bytes (binlog 5.5.6, blfx).
  EXPECT_EQ(i.measurement_start_ns, 0u);
  EXPECT_EQ(i.last_object_time_ns, 0u);
  EXPECT_EQ(i.time_zone_flags, 0u);
  EXPECT_EQ(i.utc_offset_minutes, 0);
  EXPECT_FALSE(i.time_zone.has_value());
}

// The start-time-2 header bytes (docs/format-notes.md §2): 0x58 and 0x5C,
// 0x25 and 0x26 (two bytes) reported as held; the time zone present only
// when bit 0 of 0x25 is set, then with 0x26's offset and bit 1 as daylight
// saving; bits 2 to 7 of 0x25 ignored.
TEST(Reader, InfoReportsStartTime2Fields) {
  struct row {
    std::uint8_t flags;
    std::int16_t offset;
    bool present, dst;
  };
  const row rows[] = {
      {0x03, 120, true, true},     // as binlog 5.9.2 wrote UTC+2 with daylight saving
      {0x01, -60, true, false},    // c4 ff
      {0x01, 330, true, false},    // 4a 01
      {0x02, 120, false, false},   // daylight saving without a valid time zone
      {0x00, 120, false, false},
      {0xFD, -182, true, false},   // bit 0 with bits 2 to 7 set; 4a ff
      {0xFE, -1, false, false},
  };
  for (const row& t : rows) {
    SCOPED_TRACE(static_cast<unsigned>(t.flags));
    blf_builder f;
    f.container(make_object(86, 56, 1));
    f.put_u32(0x24, 3u | (std::uint32_t{t.flags} << 8) |
                        (std::uint32_t{static_cast<std::uint16_t>(t.offset)} << 16));
    f.put_u32(0x58, 123456789u);
    f.put_u32(0x5C, 456789u);
    auto r = reader::open(blfx::make_memory_source(f.bytes()));
    ASSERT_TRUE(r.has_value());
    const auto& i = r.value().info();
    EXPECT_EQ(i.application_build, 3u);
    EXPECT_EQ(i.measurement_start_ns, 123456789u);
    EXPECT_EQ(i.last_object_time_ns, 456789u);
    EXPECT_EQ(i.time_zone_flags, t.flags);
    EXPECT_EQ(i.utc_offset_minutes, t.offset);
    ASSERT_EQ(i.time_zone.has_value(), t.present);
    if (t.present) {
      EXPECT_EQ(i.time_zone->utc_offset_minutes, t.offset);
      EXPECT_EQ(i.time_zone->daylight_saving, t.dst);
    }
  }
}

// An owned copy keeps its bytes after the reader moved on and after the
// reader is gone.
TEST(Object, OwnedCopyOutlivesReader) {
  const three t;
  std::optional<blfx::object> kept;
  {
    reader r = open(t.file);
    auto v = r.next();
    ASSERT_TRUE(v.has_value() && v.value().has_value());
    kept.emplace(*v.value());
    ASSERT_TRUE(r.next().value().has_value());
  }
  const blfx::object_view v = kept->view();
  EXPECT_EQ(bytes_of(v), t.a);
  EXPECT_EQ(v.type(), 86u);
  EXPECT_EQ(v.header().timestamp, 1000000u);
  EXPECT_EQ(v.body().size(), 24u);
  EXPECT_EQ(v.anomalies(), object_flags::none);
  const blfx::object copy = *kept;  // an object is a value
  EXPECT_EQ(bytes_of(copy.view()), t.a);
}

// The flag helpers: has() is true when every bit of the flag is set, and
// false for the empty flag.
TEST(ObjectFlags, HasAndOperators) {
  constexpr auto both = object_flags::padding_anomaly | object_flags::container_length_mismatch;
  static_assert(static_cast<std::uint32_t>(both) == 0x102u);
  static_assert((both & object_flags::padding_anomaly) == object_flags::padding_anomaly);
  static_assert((object_flags::padding_anomaly & object_flags::container_length_mismatch) == object_flags::none);
  EXPECT_TRUE(blfx::has(both, object_flags::padding_anomaly));
  EXPECT_TRUE(blfx::has(both, object_flags::container_length_mismatch));
  EXPECT_TRUE(blfx::has(both, both));
  EXPECT_FALSE(blfx::has(object_flags::padding_anomaly, object_flags::container_length_mismatch));
  EXPECT_FALSE(blfx::has(object_flags::padding_anomaly, both));
  EXPECT_FALSE(blfx::has(both, object_flags::none));
  EXPECT_FALSE(blfx::has(object_flags::none, object_flags::none));
  EXPECT_FALSE(blfx::has(object_flags::none, object_flags::padding_anomaly));
}

// The opaque header decode: versions 1 and 3 as 32 bytes, 2 as 40; a
// version-2 object of 32 to 39 bytes up to its timestamp, with the body
// from +16; any other version, or an object shorter than 32 bytes, as the
// base header only with the body from +16.
TEST(Reader, OpaqueHeaderDecode) {
  struct row {
    std::uint16_t version;
    std::uint32_t size;
    std::size_t body_offset;
  };
  for (const row& x : {row{1, 56, 32}, row{3, 52, 32}, row{2, 72, 40}, row{0, 56, 16}, row{4, 56, 16},
                       row{7, 56, 16}, row{0xFFFF, 56, 16}, row{1, 24, 16}, row{1, 31, 16}, row{1, 32, 32},
                       row{2, 32, 16}, row{2, 36, 16}, row{2, 39, 16}, row{2, 40, 40}, row{3, 16, 16}}) {
    SCOPED_TRACE(testing::Message() << "version " << x.version << " size " << x.size);
    object_options o;
    o.header_version = x.version;
    o.header_size = 0x1234;
    o.flags = 0x80000002u;
    o.client_index = 0x0A0B;
    o.object_version = 0x0C0D;
    o.timestamp = 0x1122334455667788ull;
    o.original_timestamp = 0x99AABBCCDDEEFF00ull;
    const auto obj = make_object(300, x.size, 4, o);
    blf_builder f;
    f.container(obj);
    reader r = open(f.bytes());
    auto peeked = r.peek();
    ASSERT_TRUE(peeked.has_value() && peeked.value().has_value());
    auto v = r.next();
    ASSERT_TRUE(v.has_value() && v.value().has_value());
    const blfx::object_header& h = v.value()->header();
    EXPECT_EQ(h.signature, 0x4A424F4Cu);
    EXPECT_EQ(h.header_size, 0x1234u);
    EXPECT_EQ(h.header_version, x.version);
    EXPECT_EQ(h.object_size, x.size);
    EXPECT_EQ(h.object_type_raw, 300u);
    EXPECT_EQ(v.value()->body().size(), x.size - x.body_offset);
    if (x.version == 2 && x.size >= 32 && x.size < 40) {
      // Version 2 from 32 bytes: every field up to the timestamp, no
      // original timestamp, and the body still after the base header.
      EXPECT_EQ(h.flags, 0x80000002u);
      EXPECT_EQ(h.client_index_or_static_size, 0u);
      EXPECT_EQ(h.timestamp_status, 0x0Bu);
      EXPECT_EQ(h.object_version, 0x0C0Du);
      EXPECT_EQ(h.timestamp, 0x1122334455667788ull);
      EXPECT_FALSE(h.original_timestamp.has_value());
    } else if (x.body_offset == 16) {
      EXPECT_EQ(h.flags, 0u);
      EXPECT_EQ(h.client_index_or_static_size, 0u);
      EXPECT_EQ(h.timestamp_status, 0u);
      EXPECT_EQ(h.object_version, 0u);
      EXPECT_EQ(h.timestamp, 0u);
      EXPECT_FALSE(h.original_timestamp.has_value());
    } else if (x.body_offset == 32) {
      EXPECT_EQ(h.flags, 0x80000002u);
      EXPECT_EQ(h.client_index_or_static_size, 0x0A0Bu);
      EXPECT_EQ(h.timestamp_status, 0u);
      EXPECT_EQ(h.object_version, 0x0C0Du);
      EXPECT_EQ(h.timestamp, 0x1122334455667788ull);
      EXPECT_FALSE(h.original_timestamp.has_value());
    } else {
      EXPECT_EQ(h.flags, 0x80000002u);
      EXPECT_EQ(h.client_index_or_static_size, 0u);
      EXPECT_EQ(h.timestamp_status, 0x0Bu);  // +20, the low byte of the builder's client index
      EXPECT_EQ(h.object_version, 0x0C0Du);
      EXPECT_EQ(h.timestamp, 0x1122334455667788ull);
      ASSERT_TRUE(h.original_timestamp.has_value());
      EXPECT_EQ(*h.original_timestamp, 0x99AABBCCDDEEFF00ull);
    }
    // peek() decodes the same header.
    const blfx::object_header& p = *peeked.value();
    EXPECT_EQ(p.flags, h.flags);
    EXPECT_EQ(p.timestamp, h.timestamp);
    EXPECT_EQ(p.timestamp_status, h.timestamp_status);
    EXPECT_EQ(p.original_timestamp, h.original_timestamp);
  }
}
