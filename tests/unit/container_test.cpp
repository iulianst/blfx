// The top-level container scan on well-formed and tolerated files (internal:
// src/format/container_reader.hpp; docs/format-notes.md §4, §5). Every file
// is assembled by hand with tests/support/blf_builder; every expected offset
// and size below is worked out from the framing rule, not from blfx.
#include "blf_builder.hpp"
#include "container_scan.hpp"
#include "object_read.hpp"
#include "writer_helpers.hpp"
#include "metadata_file.hpp"

#include "format/container_cache.hpp"
#include "format/container_reader.hpp"
#include "format/work_meter.hpp"

#include "result_util.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace {

using blfx::errc;
using blfx::test::blf_builder;
using blfx::test::container_options;
using blfx::test::noise;
using blfx::test::pattern;
using blfx::test::scan_containers;

container_options stored() { return {}; }

container_options zlib(int level) {
  container_options o;
  o.level = level;
  return o;
}

container_options no_pad(container_options o = {}) {
  o.pad = 0;
  return o;
}

}  // namespace

// The pad after a container is osz mod 4 bytes, not "round up to 4"
// (osz 14211 -> 3, 230 -> 2, 87 -> 3, 64 -> 0).
TEST(Container, PadResidues) {
  blf_builder b;
  const auto p1 = noise(14211 - 32, 1);
  const auto p2 = noise(230 - 32, 2);
  const auto p3 = noise(87 - 32, 3);
  const auto p4 = noise(64 - 32, 4);
  EXPECT_EQ(b.container(p1), 144u);
  EXPECT_EQ(b.container(p2), 144u + 14211 + 3);         // 14358
  EXPECT_EQ(b.container(p3), 14358u + 230 + 2);         // 14590
  EXPECT_EQ(b.container(p4), 14590u + 87 + 3);          // 14680
  ASSERT_EQ(b.size(), 14680u + 64);                     // no pad after residue 0

  const auto out = scan_containers(b.bytes());
  ASSERT_FALSE(out.open_error);
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 4u);
  EXPECT_TRUE(out.errors().empty());
  const std::uint64_t offsets[] = {144, 14358, 14590, 14680};
  const std::vector<std::byte>* payloads[] = {&p1, &p2, &p3, &p4};
  for (std::size_t i = 0; i < 4; ++i) {
    SCOPED_TRACE(i);
    EXPECT_EQ(out.events[i].file_offset, offsets[i]);
    EXPECT_EQ(out.events[i].payload, *payloads[i]);
    EXPECT_FALSE(out.events[i].length_mismatch);
  }
}

// Stored containers (method 0) and zlib streams at every level (method 2).
// The zlib header bytes are those of RFC 1950 for compress2's levels: 78 01
// (level 1), 78 5E (2..5), 78 9C (6), 78 DA (7..9).
TEST(Container, StoredAndZlibLevels) {
  const auto payload = pattern(5000, 7);
  blf_builder b;
  std::vector<std::uint64_t> offsets;
  for (int level = 0; level <= 9; ++level) {
    offsets.push_back(b.container(payload, zlib(level)));
  }
  const unsigned char expected_flg[] = {0, 0x01, 0x5E, 0x5E, 0x5E, 0x5E, 0x9C, 0xDA, 0xDA, 0xDA};
  for (int level = 1; level <= 9; ++level) {
    SCOPED_TRACE(level);
    const auto at = static_cast<std::size_t>(offsets[static_cast<std::size_t>(level)]) + 32;
    EXPECT_EQ(b.bytes()[at], std::byte{0x78});
    EXPECT_EQ(b.bytes()[at + 1], std::byte{expected_flg[level]});
  }

  const auto out = scan_containers(b.bytes());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 10u);
  for (int level = 0; level <= 9; ++level) {
    SCOPED_TRACE(level);
    const auto& e = out.events[static_cast<std::size_t>(level)];
    ASSERT_FALSE(e.is_error);
    EXPECT_EQ(e.method, level == 0 ? 0 : 2);
    EXPECT_EQ(e.payload, payload);
    EXPECT_FALSE(e.length_mismatch);
  }
}

// An empty payload: a stored container of osz 32, and a zlib stream that
// decompresses to nothing with declared length 0.
TEST(Container, EmptyPayloads) {
  blf_builder b;
  b.container({}, stored());
  b.container({}, zlib(6));
  const auto out = scan_containers(b.bytes());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 2u);
  EXPECT_FALSE(out.events[0].is_error);
  EXPECT_FALSE(out.events[1].is_error);
  EXPECT_TRUE(out.events[0].payload.empty());
  EXPECT_TRUE(out.events[1].payload.empty());
}

// A file holding only its header: no container, a clean end.
TEST(Container, HeaderOnlyFile) {
  const auto out = scan_containers(blf_builder{}.bytes());
  ASSERT_FALSE(out.open_error);
  EXPECT_TRUE(out.ended);
  EXPECT_TRUE(out.events.empty());
}

// A file whose writer never closed it has no pad after its last container:
// the pad position lies beyond the data end, so the scan ends at the
// container's end.
TEST(Container, MissingPadTolerance) {
  blf_builder b;
  const auto p1 = noise(230 - 32, 11);  // pad 2, written
  const auto p2 = noise(87 - 32, 12);   // pad 3, missing
  b.container(p1);
  b.container(p2, no_pad());
  const auto out = scan_containers(b.bytes());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 2u);
  EXPECT_TRUE(out.errors().empty());
  EXPECT_EQ(out.events[0].payload, p1);
  EXPECT_EQ(out.events[1].payload, p2);
}

// A missing pad between containers: no "LOBJ" at the pad position, but one
// right at the container's end.
TEST(Container, MissingPadBetween) {
  blf_builder b;
  const auto p1 = noise(230 - 32, 21);  // pad 2, missing
  const auto p2 = noise(87 - 32, 22);   // pad 3, missing
  const auto p3 = noise(100, 23);
  b.container(p1, no_pad());
  b.container(p2, no_pad());
  b.container(p3);
  const auto out = scan_containers(b.bytes());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 3u);
  EXPECT_TRUE(out.errors().empty());
  EXPECT_EQ(out.events[1].file_offset, 144u + 230);
  EXPECT_EQ(out.events[2].file_offset, 144u + 230 + 87);
  EXPECT_EQ(out.events[2].payload, p3);
}

// Pad bytes are not checked: non-zero pad between containers is skipped,
// and non-zero pad that ends exactly at the data end ends the scan cleanly.
TEST(Container, NonZeroPadAtDataEnd) {
  blf_builder b;
  container_options ff;
  ff.pad_byte = std::byte{0xFF};
  const auto p1 = noise(87 - 32, 31);
  const auto p2 = noise(14211 - 32, 32);
  b.container(p1, ff);
  b.container(p2, ff);
  ASSERT_EQ(b.bytes().back(), std::byte{0xFF});
  const auto out = scan_containers(b.bytes());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 2u);
  EXPECT_TRUE(out.errors().empty());
  EXPECT_EQ(out.events[1].payload, p2);
}

// A pad cut by the data end is still this container's pad, whatever its
// bytes hold: the file ends cleanly after 1 or 2 of its 3 pad bytes, non-zero
// ones too, as after all 3: the all-zero test is only for bytes that are not
// this container's pad (docs/format-notes.md §4).
TEST(Container, PartialNonZeroPadAtDataEnd) {
  for (const std::size_t kept : {std::size_t{1}, std::size_t{2}}) {
    SCOPED_TRACE(kept);
    blf_builder b;
    container_options ff;
    ff.pad_byte = std::byte{0xFF};
    const auto p = noise(87 - 32, 33);  // osz 87, pad 3
    b.container(p, ff);
    ASSERT_EQ(b.size(), 144u + 87 + 3);
    std::vector<std::byte> cut = b.bytes();
    cut.resize(144 + 87 + kept);
    const auto out = scan_containers(cut);
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.events.size(), 1u);
    EXPECT_TRUE(out.errors().empty());
    EXPECT_EQ(out.events[0].payload, p);
  }
  {
    SCOPED_TRACE("a byte after the whole pad is not pad");
    blf_builder b;
    b.container(noise(37 - 32, 34));  // osz 37, pad 1, written
    b.raw(std::vector<std::byte>{std::byte{0x01}});
    const auto out = scan_containers(b.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.events.size(), 2u);
    ASSERT_TRUE(out.events[1].is_error);
    EXPECT_EQ(out.events[1].error.code, errc::truncated);
    EXPECT_EQ(out.events[1].error.file_offset, 144u + 37 + 1);
  }
}

// pad_end adds a pad only after checking that it fits before the data end,
// so a data end near 2^64 (a caller's own byte_source can report any size)
// never wraps the sum to a small position. Not reachable end to end: the
// scan starts at a 32-bit header length and moves by 32-bit sizes.
TEST(Container, PadEndNeverWraps) {
  using blfx::detail::pad_end;
  constexpr std::uint64_t top = std::numeric_limits<std::uint64_t>::max();
  EXPECT_EQ(pad_end(231, 87, 1000), std::optional<std::uint64_t>{234});
  EXPECT_EQ(pad_end(997, 87, 1000), std::optional<std::uint64_t>{1000});
  EXPECT_EQ(pad_end(998, 87, 1000), std::nullopt);   // 2 of 3 pad bytes left
  EXPECT_EQ(pad_end(1000, 87, 1000), std::nullopt);  // no pad byte left
  EXPECT_EQ(pad_end(1001, 87, 1000), std::nullopt);  // end past the data end
  EXPECT_EQ(pad_end(1000, 96, 1000), std::optional<std::uint64_t>{1000});  // no pad
  EXPECT_EQ(pad_end(top - 1, 35, top), std::nullopt);  // end + 3 would wrap to 1
  EXPECT_EQ(pad_end(top - 3, 35, top), std::optional<std::uint64_t>{top});
  EXPECT_EQ(pad_end(top, 32, top), std::optional<std::uint64_t>{top});
}

// Up to 15 zero bytes after the last container are stray padding.
TEST(Container, TrailingZeroBytesEndCleanly) {
  for (const std::size_t n : {std::size_t{1}, std::size_t{2}, std::size_t{3}, std::size_t{15}}) {
    SCOPED_TRACE(n);
    blf_builder b;
    b.container(noise(64, 41));  // osz 96, no pad
    b.zeros(n);
    const auto out = scan_containers(b.bytes());
    EXPECT_TRUE(out.ended);
    EXPECT_EQ(out.containers(), 1u);
    EXPECT_TRUE(out.errors().empty());
  }
}

// A stored container's declared length is not used; a mismatch is reported
// on the container and its stored bytes are still the payload.
TEST(Container, StoredLengthMismatchFlagged) {
  blf_builder b;
  const auto p = noise(100, 51);
  container_options wrong;
  wrong.declared_length = 99;
  b.container(p);
  b.container(p, wrong);
  const auto out = scan_containers(b.bytes());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 2u);
  EXPECT_FALSE(out.events[0].length_mismatch);
  EXPECT_TRUE(out.events[1].length_mismatch);
  EXPECT_EQ(out.events[1].payload, p);
}

// A header longer than 144 bytes is accepted when a container starts at its
// end.
TEST(Container, HeaderLength160WithContainer) {
  blf_builder b(160);
  const auto p = noise(40, 61);
  EXPECT_EQ(b.container(p), 160u);
  const auto out = scan_containers(b.bytes());
  ASSERT_FALSE(out.open_error);
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 1u);
  EXPECT_EQ(out.events[0].file_offset, 160u);
  EXPECT_EQ(out.events[0].payload, p);
}

// Otherwise it is a bad header: nothing at its end (the file ends there),
// zero bytes, a container one byte later, or a non-container object.
TEST(Container, HeaderLength160WithoutContainer) {
  {
    SCOPED_TRACE("file ends at the header's end");
    const auto out = scan_containers(blf_builder(160).bytes());
    ASSERT_TRUE(out.open_error);
    EXPECT_EQ(out.open_error->code, errc::bad_header);
    EXPECT_EQ(out.open_error->file_offset, 4u);
  }
  {
    SCOPED_TRACE("zeros");
    blf_builder b(160);
    b.zeros(64);
    const auto out = scan_containers(b.bytes());
    ASSERT_TRUE(out.open_error);
    EXPECT_EQ(out.open_error->code, errc::bad_header);
  }
  {
    SCOPED_TRACE("container one byte late");
    blf_builder b(160);
    b.zeros(1);
    b.container(noise(40, 62));
    const auto out = scan_containers(b.bytes());
    ASSERT_TRUE(out.open_error);
    EXPECT_EQ(out.open_error->code, errc::bad_header);
  }
  {
    SCOPED_TRACE("an object of type 1");
    blf_builder b(160);
    container_options o;
    o.type = 1;
    b.container(noise(40, 63), o);
    const auto out = scan_containers(b.bytes());
    ASSERT_TRUE(out.open_error);
    EXPECT_EQ(out.open_error->code, errc::bad_header);
  }
}

// In recovery mode a longer header whose first container is damaged is
// accepted when the recovery search finds a container at or after its end
// (format-notes §5): the scan starts at the header's end, reports the damage
// there and goes on at the container found. Where the search finds none
// (zeros, an object of another type), the header is still bad, and strict
// mode refuses the damaged case as before.
TEST(Container, HeaderLength160RecoveryFindsContainer) {
  blfx::reader_options recover;
  recover.recovery = blfx::recovery_mode::recover;
  {
    SCOPED_TRACE("container one byte late");
    blf_builder b(160);
    b.zeros(1);
    const auto p = noise(40, 62);
    b.container(p);
    const auto strict = scan_containers(b.bytes());
    ASSERT_TRUE(strict.open_error);
    EXPECT_EQ(strict.open_error->code, errc::bad_header);
    const auto out = scan_containers(b.bytes(), recover);
    ASSERT_FALSE(out.open_error) << out.open_error->message;
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.events.size(), 2u);
    ASSERT_TRUE(out.events[0].is_error);
    EXPECT_EQ(out.events[0].error.code, errc::corrupt_container);
    EXPECT_EQ(out.events[0].error.file_offset, 160u);
    ASSERT_FALSE(out.events[1].is_error);
    EXPECT_EQ(out.events[1].file_offset, 161u);
    EXPECT_EQ(out.events[1].payload, p);
  }
  {
    SCOPED_TRACE("zeros");
    blf_builder b(160);
    b.zeros(64);
    const auto out = scan_containers(b.bytes(), recover);
    ASSERT_TRUE(out.open_error);
    EXPECT_EQ(out.open_error->code, errc::bad_header);
  }
  {
    SCOPED_TRACE("an object of type 1");
    blf_builder b(160);
    container_options o;
    o.type = 1;
    b.container(noise(40, 63), o);
    const auto out = scan_containers(b.bytes(), recover);
    ASSERT_TRUE(out.open_error);
    EXPECT_EQ(out.open_error->code, errc::bad_header);
  }
}

namespace {

// A source that reports `size` bytes and fails every read: only its size is
// used when the header length is 144.
class sized_source final : public blfx::byte_source {
public:
  explicit sized_source(std::uint64_t size) : size_(size) {}
  std::uint64_t size() const noexcept override { return size_; }
  blfx::result<void> read_at(std::uint64_t, std::span<std::byte>) override {
    return blfx::detail::fail(errc::io_error, "not readable");
  }

private:
  std::uint64_t size_;
};

}  // namespace

// A data end at or beyond 2^63 is refused when the reader is opened: the
// object stream keeps a container offset below 2^63 with a flag in the top
// bit, so a custom byte_source that large would set that flag falsely. Just
// below is accepted.
TEST(Container, DataEndAt2Pow63Refused) {
  constexpr std::uint64_t limit = std::uint64_t{1} << 63;
  for (const std::uint64_t size : {limit, limit + 1, std::numeric_limits<std::uint64_t>::max()}) {
    SCOPED_TRACE(size);
    sized_source source(size);
    auto opened = blfx::detail::container_reader::open(source, 144, size, blfx::reader_options{});
    ASSERT_FALSE(opened.has_value());
    EXPECT_EQ(opened.error().code, errc::invalid_argument);
  }
  sized_source source(limit);
  EXPECT_TRUE(blfx::detail::container_reader::open(source, 144, limit - 1, blfx::reader_options{}).has_value());
}

// Empty data containers (payload length 0), as blfx's writer writes them at
// a flush or close (docs/format-notes.md §8): a file whose data region holds
// them is read whole, every object, its tail claim valid, at levels 0 and 6.
TEST(Container, EmptyDataContainerRead) {
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    blfx::writer_options o;
    o.compression_level = level;
    // [no object]; [object][flush][flush][close]; [exact fill][flush][close].
    std::vector<std::vector<std::byte>> files;
    std::vector<std::size_t> counts;
    {
      auto s = blfx::test::make_sink_writer(o);
      ASSERT_TRUE(s->close().has_value());
      files.push_back(s.bytes());
      counts.push_back(0);
    }
    {
      auto s = blfx::test::make_sink_writer(o);
      ASSERT_TRUE(blfx::test::write_bytes(*s, blfx::test::make_object(86, 56, 1)).has_value());
      ASSERT_TRUE(s->flush(blfx::flush_mode::container).has_value());
      ASSERT_TRUE(s->flush(blfx::flush_mode::container).has_value());
      ASSERT_TRUE(s->close().has_value());
      files.push_back(s.bytes());
      counts.push_back(1);
    }
    {
      auto s = blfx::test::make_sink_writer(o);
      ASSERT_TRUE(blfx::test::write_bytes(*s, blfx::test::make_object(86, 131072, 2)).has_value());
      ASSERT_TRUE(s->flush(blfx::flush_mode::container).has_value());
      ASSERT_TRUE(blfx::test::write_bytes(*s, blfx::test::make_object(86, 56, 3)).has_value());
      ASSERT_TRUE(s->flush(blfx::flush_mode::container).has_value());
      ASSERT_TRUE(s->close().has_value());
      files.push_back(s.bytes());
      counts.push_back(2);
    }
    for (std::size_t i = 0; i < files.size(); ++i) {
      SCOPED_TRACE(i);
      const auto walked = blfx::test::walk_file(blfx::test::data_region(files[i]));
      ASSERT_TRUE(walked.clean) << walked.problem;
      bool has_empty = false;
      for (const auto& c : walked.containers) {
        has_empty = has_empty || c.declared_length == 0;
      }
      EXPECT_TRUE(has_empty);
      auto r = blfx::reader::open(blfx::make_memory_source(files[i]));
      ASSERT_TRUE(r.has_value());
      EXPECT_EQ(r.value().info().tail, blfx::tail_status::valid);
      const auto out = blfx::test::read_reader(r.value());
      EXPECT_TRUE(out.ended);
      EXPECT_TRUE(out.errors().empty());
      EXPECT_EQ(out.objects(), counts[i]);
    }
  }
}

// The enumeration's container cache through a reader's hooks: a hit reads
// nothing and serves the slot's payload; a miss fills the least recently
// used slot; a failed fill leaves that slot invalid.
TEST(Container, CacheSlots) {
  blf_builder b;
  const std::uint64_t c0 = b.container(pattern(100, 1));
  const std::uint64_t c1 = b.container(pattern(120, 2));
  const std::uint64_t c2 = b.container(pattern(140, 3));
  container_options damaged;
  damaged.method = 2;
  damaged.declared_length = 100;
  damaged.data = std::vector<std::byte>(40, std::byte{0x5A});
  const std::uint64_t c3 = b.container(pattern(100, 4), damaged);
  blfx::test::logging_source src(b.bytes());
  const blfx::reader_options options;
  blfx::detail::work_meter meter(b.bytes().size());
  blfx::detail::container_cache cache;
  const blfx::detail::reader_hooks hooks{&meter, &cache};
  {
    auto r = blfx::detail::container_reader::open_region(src, 144, b.bytes().size(), options, hooks);
    ASSERT_TRUE(r);
    ASSERT_TRUE(r.value().next());
    ASSERT_TRUE(r.value().next());
  }
  ASSERT_NE(cache.find(c0), nullptr);
  ASSERT_NE(cache.find(c1), nullptr);
  const std::size_t reads = src.reads.size();
  {
    auto r = blfx::detail::container_reader::open_region(src, 144, b.bytes().size(), options, hooks);
    ASSERT_TRUE(r);
    auto first = r.value().next();
    ASSERT_TRUE(first && first.value());
    EXPECT_EQ(first.value()->file_offset, c0);
    EXPECT_TRUE(std::equal(first.value()->payload.begin(), first.value()->payload.end(), pattern(100, 1).begin()));
    auto second = r.value().next();
    ASSERT_TRUE(second && second.value());
    EXPECT_EQ(second.value()->file_offset, c1);
    EXPECT_EQ(src.reads.size(), reads);  // both hits: nothing read
    auto third = r.value().next();       // a miss: c0's slot, the least recently used
    ASSERT_TRUE(third && third.value());
    EXPECT_GT(src.reads.size(), reads);
    EXPECT_EQ(cache.find(c0), nullptr);
    EXPECT_NE(cache.find(c1), nullptr);
    EXPECT_NE(cache.find(c2), nullptr);
    EXPECT_FALSE(r.value().next());  // c3's inflation fails: c1's slot taken, left invalid
  }
  EXPECT_EQ(cache.find(c3), nullptr);
  EXPECT_EQ(cache.find(c1), nullptr);
  EXPECT_NE(cache.find(c2), nullptr);
}
