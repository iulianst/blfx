// The metadata enumeration's work bound (docs/format-notes.md §15): reads,
// inflated bytes and framed bytes metered against allowances from the data
// region's size D, a two-container cache keyed by file offset, the walk's
// known chain points. Every expected bound is computed through the probe
// from D, never written as a number; every hostile file carries a guard
// (the visitor stops after a set count) so that a mutated build ends too.
#include "blf_builder.hpp"
#include "metadata_file.hpp"
#include "metadata_probe.hpp"
#include "writer_helpers.hpp"

#include "format/metadata_scan.hpp"
#include "format/work_meter.hpp"

#include <blfx/error.hpp>
#include <blfx/io.hpp>
#include <blfx/metadata.hpp>
#include <blfx/options.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using blfx::errc;
using blfx::test::byte_vector;
using blfx::test::can_object;
using blfx::test::chunk;
using blfx::test::describe;
using blfx::test::doc_text;
using blfx::test::entry_place;
using blfx::test::logging_source;
using blfx::test::metadata_file;
using blfx::test::mib;
using blfx::test::object_run;
using blfx::test::probed;
using blfx::test::region_scan;

std::uint32_t u32(std::size_t v) { return static_cast<std::uint32_t>(v); }

// The chunks of a document, one after the other with their pads.
byte_vector chunk_stream(const byte_vector& doc, std::uint8_t type) {
  object_run r;
  r.add_document(doc, type);
  return r.bytes();
}

// Appends `stream` cut into `parts` containers of about equal size at
// `level`; returns the offsets.
std::vector<std::uint64_t> add_parts(metadata_file& f, const byte_vector& stream, std::size_t parts, int level) {
  std::vector<std::uint64_t> out;
  const std::size_t step = stream.size() / parts + 1;
  for (std::size_t at = 0; at < stream.size(); at += step) {
    const std::size_t n = std::min(step, stream.size() - at);
    out.push_back(f.add(std::span<const std::byte>(stream).subspan(at, n), level));
  }
  return out;
}

std::vector<entry_place> repeated(entry_place e, std::size_t n) { return std::vector<entry_place>(n, e); }

bool too_large(const probed& p) { return p.got.failure && p.got.failure->code == errc::too_large; }

// The largest number of 16-byte reads at any one offset (container header
// reads: by next() or a walk).
std::size_t most_header_reads(const logging_source& s) {
  std::map<std::uint64_t, std::size_t> n;
  std::size_t most = 0;
  for (const auto& r : s.reads) {
    if (r.size == 16) {
      most = std::max(most, ++n[r.offset]);
    }
  }
  return most;
}

// 60,000 duplicate entries into a 2^24 - 1 byte document (three stored
// containers): too_large after at most 3 deliveries, R within A_R.
TEST(MetadataMeter, DuplicatesOfLargeChain) {
  const byte_vector doc = doc_text((std::size_t{1} << 24) - 1, 1);
  metadata_file f;
  const auto parts = add_parts(f, chunk_stream(doc, 1), 3, 0);
  f.close(repeated({parts[0], 0}, 60000));
  logging_source s(f.bytes());
  const probed p = region_scan(f.bytes(), s, {}, {}, 50);
  EXPECT_TRUE(too_large(p)) << describe(p.got);
  EXPECT_LE(p.probe.deliveries, 3u);
  EXPECT_GE(p.probe.deliveries, 1u);
  EXPECT_LE(p.probe.read, p.probe.read_allowance_used);
  EXPECT_LE(s.bytes_read(), p.probe.read_allowance_used);
}

// The same with 10,000 tiny zlib containers declaring 0xFFFFFFFF bytes
// after the document: refused by the payload cap before any inflation is
// counted (I stays 0), the allowances from D alone.
TEST(MetadataMeter, DeclaredLengthsIgnored) {
  const byte_vector doc = doc_text((std::size_t{1} << 24) - 1, 2);
  metadata_file f;
  const auto parts = add_parts(f, chunk_stream(doc, 1), 3, 0);
  blfx::test::container_options huge;
  huge.level = 6;
  huge.declared_length = 0xFFFFFFFFu;
  const byte_vector tiny = can_object();
  for (int i = 0; i < 10000; ++i) {
    f.add(tiny, huge);
  }
  f.close(repeated({parts[0], 0}, 60000));
  logging_source s(f.bytes());
  const probed p = region_scan(f.bytes(), s, {}, {}, 50);
  EXPECT_TRUE(too_large(p)) << describe(p.got);
  EXPECT_LE(p.probe.deliveries, 3u);
  EXPECT_EQ(p.probe.inflated, 0u);
  EXPECT_EQ(p.probe.read_allowance_used,
            blfx::detail::work_meter::read_allowance(p.probe.data_bytes, blfx::detail::meter_slack));
}

// 100,000 entries in decreasing order over 1,000 containers of about 1 KiB:
// too_large, the header steps bounded by A_R / 16.
TEST(MetadataMeter, DecreasingEntries) {
  metadata_file f;
  std::vector<std::uint64_t> k;
  for (std::size_t i = 0; i < 1000; ++i) {
    object_run r;
    r.add_document(doc_text(1000, u32(i)), 1);
    k.push_back(f.add(r.bytes()));
  }
  std::vector<entry_place> entries;
  for (std::size_t round = 0; round < 100; ++round) {
    for (std::size_t i = 1000; i-- > 0;) {
      entries.push_back({k[i], 0});
    }
  }
  f.close(entries);
  logging_source s(f.bytes());
  const probed p = region_scan(f.bytes(), s, {}, {}, 5000);
  EXPECT_TRUE(too_large(p)) << describe(p.got);
  EXPECT_LE(p.probe.header_steps, p.probe.read_allowance_used / 16 + 1);
  EXPECT_LE(s.bytes_read(), p.probe.read_allowance_used);
}

// Entries alternating the large document (three containers) and a later
// one: too_large within 3 pairs, R within A_R.
TEST(MetadataMeter, AlternatingEntries) {
  const byte_vector doc = doc_text((std::size_t{1} << 24) - 1, 3);
  metadata_file f;
  const auto parts = add_parts(f, chunk_stream(doc, 1), 3, 0);
  object_run later;
  later.add_document(doc_text(40, 4), 2);
  const std::uint64_t kl = f.add(later.bytes());
  std::vector<entry_place> entries;
  for (int i = 0; i < 1000; ++i) {
    entries.push_back({parts[0], 0});
    entries.push_back({kl, 0});
  }
  f.close(entries);
  logging_source s(f.bytes());
  const probed p = region_scan(f.bytes(), s, {}, {}, 40);
  EXPECT_TRUE(too_large(p)) << describe(p.got);
  EXPECT_LE(p.probe.deliveries, 6u);
  EXPECT_LE(s.bytes_read(), p.probe.read_allowance_used);
}

// 60,000 duplicates of an entry at a container's end, 100,000 empty
// containers before the next object (a document): too_large within 8
// deliveries; the same for an entry naming an empty container.
TEST(MetadataMeter, EmptyContainersAfterEntry) {
  for (const bool at_empty : {false, true}) {
    SCOPED_TRACE(at_empty);
    metadata_file f;
    object_run first;
    first.add(can_object());
    const std::uint64_t k0 = f.add(first.bytes());
    const std::uint64_t e0 = f.add(byte_vector{});
    for (int i = 1; i < 100000; ++i) {
      f.add(byte_vector{});
    }
    object_run doc;
    doc.add_document(doc_text(30, 5), 1);
    f.add(doc.bytes());
    f.close(repeated(at_empty ? entry_place{e0, 0} : entry_place{k0, u32(first.size())}, 60000));
    logging_source s(f.bytes());
    const probed p = region_scan(f.bytes(), s, {}, {}, 50);
    EXPECT_TRUE(too_large(p)) << describe(p.got);
    EXPECT_LE(p.probe.deliveries, 8u);
    EXPECT_GE(p.probe.deliveries, 1u);
    EXPECT_LE(s.bytes_read(), p.probe.read_allowance_used);
  }
}

// A 32 MiB zlib container Z (a 49-byte document's chunk, then zeros; the
// payload cap raised) and small stored X, W; entries cycling Z, X, W:
// Z delivered at most twice before too_large (each load of Z counts its
// declared length against A_I; X and W evict it).
TEST(MetadataMeter, EvictedLargeContainer) {
  byte_vector z_payload = chunk(doc_text(1, 6), 1, 1);
  z_payload.resize(32 * mib, std::byte{0});
  metadata_file f;
  const std::uint64_t z = f.add(z_payload, 9);
  object_run x;
  x.add_document(doc_text(20, 7), 2);
  const std::uint64_t kx = f.add(x.bytes());
  object_run w;
  w.add_document(doc_text(21, 8), 3);
  const std::uint64_t kw = f.add(w.bytes());
  std::vector<entry_place> entries;
  for (int i = 0; i < 1000; ++i) {
    entries.push_back({z, 0});
    entries.push_back({kx, 0});
    entries.push_back({kw, 0});
  }
  f.close(entries);
  blfx::reader_options o;
  o.max_container_payload = 40 * mib;
  logging_source s(f.bytes());
  const probed p = region_scan(f.bytes(), s, {}, o, 300);
  EXPECT_TRUE(too_large(p)) << describe(p.got);
  std::size_t from_z = 0;
  for (const auto& d : p.got.documents) {
    from_z += d.data.size() == 1 ? 1u : 0u;
  }
  EXPECT_LE(from_z, 2u);
  EXPECT_LE(p.probe.inflated, p.probe.inflate_allowance_used);
}

// 10,000 duplicates of the same Z: all delivered, Z loaded once (its
// payload read once), F one object per delivery.
TEST(MetadataMeter, CachedDuplicates) {
  const byte_vector text = doc_text(1, 9);
  byte_vector z_payload = chunk(text, 1, 1);
  const std::size_t osz = z_payload.size();
  z_payload.resize(32 * mib, std::byte{0});
  metadata_file f;
  const std::uint64_t z = f.add(z_payload, 9);
  f.close(repeated({z, 0}, 10000));
  blfx::reader_options o;
  o.max_container_payload = 40 * mib;
  logging_source s(f.bytes());
  const probed p = region_scan(f.bytes(), s, {}, o);
  ASSERT_FALSE(p.got.failure) << describe(p.got);
  EXPECT_EQ(p.got.documents.size(), 10000u);
  std::size_t loads = 0;
  for (const auto& r : s.reads) {
    loads += r.offset == z + 32 ? 1u : 0u;
  }
  EXPECT_EQ(loads, 1u);
  EXPECT_EQ(p.probe.framed, 10000u * osz);
}

// The same Z with its stream damaged after the zeros (the Adler-32 check
// changed): no document; each attempt counts Z's declared length, so the
// second duplicate trips.
TEST(MetadataMeter, DamagedLargeContainer) {
  byte_vector z_payload = chunk(doc_text(1, 10), 1, 1);
  z_payload.resize(32 * mib, std::byte{0});
  byte_vector data = blfx::test::zlib_compress(z_payload, 9);
  data.back() = data.back() ^ std::byte{0xFF};
  blfx::test::container_options c;
  c.method = 2;
  c.declared_length = u32(z_payload.size());
  c.data = data;
  metadata_file f;
  const std::uint64_t z = f.add(byte_vector{}, c);
  f.close(repeated({z, 0}, 100));
  blfx::reader_options o;
  o.max_container_payload = 40 * mib;
  logging_source s(f.bytes());
  const probed p = region_scan(f.bytes(), s, {}, o);
  EXPECT_TRUE(too_large(p)) << describe(p.got);
  EXPECT_TRUE(p.probe.tripped);
  EXPECT_EQ(p.got.documents.size(), 0u);
  std::size_t loads = 0;
  for (const auto& r : s.reads) {
    loads += r.offset == z + 32 ? 1u : 0u;
  }
  EXPECT_EQ(loads, 2u);
}

// One stored container holding a 1 MiB document (2048-byte chunks), 2,000
// duplicates: too_large once F passes Y + 16 MiB, R flat (one load).
TEST(MetadataMeter, FramedBytes) {
  const byte_vector stream = chunk_stream(doc_text(mib, 11), 1);
  metadata_file f;
  const std::uint64_t k = f.add(stream);
  f.close(repeated({k, 0}, 2000));
  logging_source s(f.bytes());
  const probed p = region_scan(f.bytes(), s, {}, {}, 100);
  EXPECT_TRUE(too_large(p)) << describe(p.got);
  // Y is one load of the container; a delivery frames the whole stream.
  const std::uint64_t per = stream.size();
  EXPECT_EQ(p.probe.yielded, per);
  EXPECT_EQ(p.probe.deliveries, (p.probe.yielded + blfx::detail::meter_slack) / per);
  EXPECT_LT(s.bytes_read(), 2 * per);
}

// Slots X (older) and V; an entry naming a damaged zlib container Z that
// declares X's length (its inflation fails partway), then X again: X's
// own bytes (the slot Z was filling was invalidated first).
TEST(MetadataMeter, FailedFillInvalidatesSlot) {
  const byte_vector xd = doc_text(3000, 12);
  const byte_vector vd = doc_text(31, 13);
  object_run x;
  x.add_document(xd, 1);
  object_run v;
  v.add_document(vd, 2);
  // Z: a chunk of another document, compressed, cut halfway.
  byte_vector zpayload = chunk_stream(doc_text(3000, 14), 3);
  byte_vector zdata = blfx::test::zlib_compress(zpayload, 1);
  zdata.resize(zdata.size() / 2);
  blfx::test::container_options zc;
  zc.method = 2;
  zc.declared_length = u32(x.size());
  zc.data = zdata;
  metadata_file f;
  const std::uint64_t kx = f.add(x.bytes());
  const std::uint64_t kv = f.add(v.bytes());
  const std::uint64_t kz = f.add(byte_vector{}, zc);
  f.close(std::vector<entry_place>{{kx, 0}, {kv, 0}, {kz, 0}, {kx, 0}});
  logging_source s(f.bytes());
  const probed p = region_scan(f.bytes(), s);
  ASSERT_FALSE(p.got.failure) << describe(p.got);
  ASSERT_EQ(p.got.documents.size(), 3u) << describe(p.got);
  EXPECT_EQ(p.got.documents[0].data, xd);
  EXPECT_EQ(p.got.documents[1].data, vd);
  EXPECT_EQ(p.got.documents[2].data, xd);
}

// A container look-alike inside a stored payload, named twice: refused
// both times (an entry's own offset is never a known point until a walk
// lands on it), only walks read.
TEST(MetadataMeter, LookAlikeNeverKnown) {
  blfx::test::blf_builder inner;
  inner.container(chunk(doc_text(20, 15), 1, 20));
  const byte_vector look(inner.bytes().begin() + 144, inner.bytes().end());
  object_run r;
  r.add(can_object());
  byte_vector payload = r.bytes();
  const std::size_t at = payload.size();
  payload.insert(payload.end(), look.begin(), look.end());
  metadata_file f;
  const std::uint64_t k = f.add(payload);
  f.close(std::vector<entry_place>{{k + 32 + at, 0}, {k + 32 + at, 0}});
  logging_source s(f.bytes());
  const probed p = region_scan(f.bytes(), s);
  ASSERT_FALSE(p.got.failure) << describe(p.got);
  EXPECT_EQ(p.got.documents.size(), 0u);
  for (const auto& rd : s.reads) {
    EXPECT_EQ(rd.size, 16u) << rd.offset;  // header reads of walks only
  }
}

// Duplicates of an entry into a 2^24 - 1 byte document of zero bytes in
// three level-6 containers (D about 100 KiB, the cache too small for it):
// too_large once I reaches A_I, so at most A_I / 2^24 + 1 deliveries.
TEST(MetadataMeter, InflationAllowance) {
  const byte_vector doc((std::size_t{1} << 24) - 1, std::byte{0});
  metadata_file f;
  const auto parts = add_parts(f, chunk_stream(doc, 1), 3, 6);
  f.close(repeated({parts[0], 0}, 1000));
  logging_source s(f.bytes());
  const probed p = region_scan(f.bytes(), s, {}, {}, 200);
  EXPECT_TRUE(too_large(p)) << describe(p.got);
  EXPECT_LE(p.probe.inflated, p.probe.inflate_allowance_used);
  EXPECT_LE(p.probe.deliveries, p.probe.inflate_allowance_used / (std::uint64_t{1} << 24) + 1);
  EXPECT_LE(p.probe.read, p.probe.read_allowance_used);
}

// A zlib container declaring 16 MiB, damaged after a few bytes, D below
// 16,000: no document, too_large at the second attempt (each failed
// inflation counts its declared length).
TEST(MetadataMeter, FailedInflationsCounted) {
  byte_vector payload = chunk_stream(doc_text(100, 16), 1);
  byte_vector data = blfx::test::zlib_compress(payload, 6);
  data.resize(8);
  blfx::test::container_options c;
  c.method = 2;
  c.declared_length = u32(16 * mib);
  c.data = data;
  metadata_file f;
  const std::uint64_t z = f.add(byte_vector{}, c);
  f.close(repeated({z, 0}, 100));
  logging_source s(f.bytes());
  const probed p = region_scan(f.bytes(), s);
  ASSERT_LT(p.probe.data_bytes, 16000u);
  EXPECT_TRUE(too_large(p)) << describe(p.got);
  EXPECT_EQ(p.got.documents.size(), 0u);
  std::size_t loads = 0;
  for (const auto& r : s.reads) {
    loads += r.offset == z + 32 ? 1u : 0u;
  }
  EXPECT_EQ(loads, 2u);
}

// Honest highest compression: four documents of 2^24 - 1 zero bytes at
// level 9, every slack 0: all delivered, no trip.
TEST(MetadataMeter, HonestHighCompression) {
  const byte_vector doc((std::size_t{1} << 24) - 1, std::byte{0});
  const byte_vector stream = chunk_stream(doc, 1);
  metadata_file f;
  std::vector<entry_place> entries;
  for (int i = 0; i < 4; ++i) {
    entries.push_back({add_parts(f, stream, 2, 9)[0], 0});
  }
  f.close(entries);
  blfx::detail::metadata_scan_probe probe;
  probe.read_slack = 0;
  probe.inflate_slack = 0;
  probe.framed_slack = 0;
  logging_source s(f.bytes());
  const probed p = region_scan(f.bytes(), s, probe);
  ASSERT_FALSE(p.got.failure) << describe(p.got);
  EXPECT_FALSE(p.probe.tripped);
  ASSERT_EQ(p.got.documents.size(), 4u);
  for (const auto& d : p.got.documents) {
    EXPECT_EQ(d.data.size(), doc.size());
  }
}

// The allowances' arithmetic, saturating at 2^64 - 1, and a refused count
// adding nothing.
TEST(MetadataMeter, AllowanceArithmetic) {
  using blfx::detail::work_meter;
  constexpr std::uint64_t slack = std::uint64_t{16} << 20;
  constexpr std::uint64_t all = std::numeric_limits<std::uint64_t>::max();
  EXPECT_EQ(work_meter::read_allowance(0, slack), slack);
  EXPECT_EQ(work_meter::inflate_allowance(0, slack), slack);
  EXPECT_EQ(work_meter::inflate_allowance(std::uint64_t{1} << 62, slack), all);
  EXPECT_EQ(work_meter::read_allowance(std::uint64_t{1} << 62, slack), (std::uint64_t{1} << 63) + slack);
  EXPECT_EQ(work_meter::read_allowance((std::uint64_t{1} << 63) - 1, slack), all);
  EXPECT_EQ(work_meter::inflate_allowance((std::uint64_t{1} << 63) - 1, slack), all);
  // An honest read of a file of 2^40 bytes is within its allowance.
  work_meter big(std::uint64_t{1} << 40);
  EXPECT_TRUE(big.count_inflate(std::uint64_t{1} << 40));
  EXPECT_TRUE(big.count_read(std::uint64_t{1} << 40));
  work_meter m(0);
  m.set_read_allowance(100);
  EXPECT_TRUE(m.count_read(60));
  EXPECT_FALSE(m.count_read(41));
  EXPECT_EQ(m.read(), 60u);
  EXPECT_TRUE(m.tripped());
  EXPECT_FALSE(m.count_read(1));
  EXPECT_EQ(m.read(), 60u);
}

// A source failing one read with errc::too_large, its own message and
// offset, during an entry: the call returns that error, the meter not
// tripped.
TEST(MetadataMeter, SourceErrorNotATrip) {
  object_run r1;
  r1.add_document(doc_text(20, 17), 1);
  r1.add(can_object());
  object_run r2;
  r2.add_document(doc_text(21, 18), 2);
  metadata_file f;
  const std::uint64_t k1 = f.add(r1.bytes());
  const std::uint64_t k2 = f.add(r2.bytes());
  f.close(std::vector<entry_place>{{k1, 0}, {k2, 0}});
  logging_source s(f.bytes());
  s.failure = blfx::error{errc::too_large, 0, 0, 0, false, "the test source's own refusal"};
  s.fail_when = [&](std::uint64_t offset, std::size_t size) { return offset == k2 && size == 16; };
  const probed p = region_scan(f.bytes(), s);
  ASSERT_TRUE(p.got.failure.has_value());
  EXPECT_EQ(p.got.failure->code, errc::too_large);
  EXPECT_EQ(p.got.failure->message, "the test source's own refusal");
  EXPECT_EQ(p.got.failure->file_offset, k2);
  EXPECT_FALSE(p.probe.tripped);
  EXPECT_EQ(p.got.documents.size(), 1u);
}

// A trip in the look past the last entry's last chunk (A_R set from a dry
// run so that the next container's header read is refused): that document
// is not delivered, too_large.
TEST(MetadataMeter, TripBeforeDelivery) {
  const byte_vector d = doc_text(24, 19);
  metadata_file f;
  const std::uint64_t k1 = f.add(chunk_stream(d, 1));  // ends at the container's end
  object_run next;
  next.add(can_object());
  const std::uint64_t k2 = f.add(next.bytes());
  f.close(std::vector<entry_place>{{k1, 0}});
  logging_source dry(f.bytes());
  const probed full = region_scan(f.bytes(), dry);
  ASSERT_FALSE(full.got.failure) << describe(full.got);
  ASSERT_EQ(full.got.documents.size(), 1u);
  // The bytes read before the first read at k2 or beyond.
  std::uint64_t before = 0;
  for (const auto& r : dry.reads) {
    if (r.offset >= k2) {
      break;
    }
    before += r.size;
  }
  ASSERT_LT(before, full.probe.read);
  blfx::detail::metadata_scan_probe probe;
  probe.read_allowance = before;
  logging_source s(f.bytes());
  const probed p = region_scan(f.bytes(), s, probe);
  EXPECT_TRUE(too_large(p)) << describe(p.got);
  EXPECT_TRUE(p.probe.tripped);
  EXPECT_EQ(p.got.documents.size(), 0u);
}

// Recovery mode on: duplicates of a document followed by 1,000 damaged
// container headers (the bytes changed after the open of the honest file,
// which keeps the claim) read as in strict mode: the same documents, the
// same bytes read, no recovery search.
TEST(MetadataMeter, StrictWhateverRecovery) {
  object_run r;
  r.add_document(doc_text(20, 20), 1);
  metadata_file f;
  const std::uint64_t k = f.add(r.bytes());
  std::vector<std::uint64_t> empties;
  for (int i = 0; i < 1000; ++i) {
    empties.push_back(f.add(byte_vector(32, std::byte{0x11})));
  }
  f.close(repeated({k, 0}, 200));
  const byte_vector& honest = f.bytes();
  byte_vector damaged = honest;
  for (const std::uint64_t e : empties) {
    damaged[static_cast<std::size_t>(e) + 2] = std::byte{'X'};  // "LOXJ"
  }
  blfx::reader_options strict;
  blfx::reader_options recover;
  recover.recovery = blfx::recovery_mode::recover;
  logging_source s1(damaged);
  const probed a = region_scan(damaged, s1, {}, strict, 0, &honest);
  logging_source s2(damaged);
  const probed b = region_scan(damaged, s2, {}, recover, 0, &honest);
  EXPECT_TRUE(a.probe.entry_mode);
  EXPECT_EQ(a.got.failure.has_value(), b.got.failure.has_value());
  EXPECT_EQ(a.got.documents.size(), 200u);
  EXPECT_EQ(b.got.documents.size(), 200u);
  EXPECT_EQ(a.probe.read, b.probe.read);
  EXPECT_EQ(s1.bytes_read(), s2.bytes_read());
}

// The writer's file of `n` documents written by `write` (and flushes).
template <class Fill>
byte_vector writer_file(int level, Fill&& fill) {
  blfx::writer_options o;
  o.compression_level = level;
  auto s = blfx::test::make_sink_writer(o);
  fill(*s);
  if (!s->close()) {
    throw std::runtime_error("close failed");
  }
  return s.bytes();
}

void must(const blfx::result<void>& r) {
  if (!r) {
    throw std::runtime_error(r.error().message);
  }
}

// Honest files are read once: no container header read twice (by next()
// or a walk), R at most 1.25 D + 16, I the declared lengths of the zlib
// containers loaded, no trip.
TEST(MetadataMeter, HonestFilesOnePass) {
  struct shape {
    std::string name;
    byte_vector file;
    std::size_t documents;
  };
  std::vector<shape> shapes;
  // 600,000 documents, each followed by a flush (a container each).
  shapes.push_back({"flushed", writer_file(0, [](blfx::writer& w) {
                      for (std::uint32_t i = 0; i < 600000; ++i) {
                        must(w.write_metadata(std::span<const std::byte>(doc_text(8 + i % 9, i)), 1));
                        must(w.flush(blfx::flush_mode::container));
                      }
                    }),
                    600000});
  // 600,000 16-byte documents in full containers (entries at containers'
  // ends among them).
  shapes.push_back({"full", writer_file(0, [](blfx::writer& w) {
                      for (std::uint32_t i = 0; i < 600000; ++i) {
                        must(w.write_metadata(std::span<const std::byte>(doc_text(16, i)), 2));
                      }
                    }),
                    600000});
  for (const int level : {0, 6}) {
    // Documents crossing containers.
    shapes.push_back({"crossing " + std::to_string(level), writer_file(level, [](blfx::writer& w) {
                        for (std::uint32_t i = 0; i < 300; ++i) {
                          must(w.write_metadata(std::span<const std::byte>(doc_text(1000 + 37 * i, i)), 3));
                        }
                      }),
                      300});
    // [doc][flush][3 CAN containers][doc] x 1,000.
    shapes.push_back({"cans " + std::to_string(level), writer_file(level, [](blfx::writer& w) {
                        for (std::uint32_t i = 0; i < 1000; ++i) {
                          must(w.write_metadata(std::span<const std::byte>(doc_text(30, i)), 4));
                          must(w.flush(blfx::flush_mode::container));
                          for (int c = 0; c < 3; ++c) {
                            must(blfx::test::write_bytes(w, can_object(1000000 + i, static_cast<std::uint32_t>(c))));
                            must(w.flush(blfx::flush_mode::container));
                          }
                        }
                      }),
                      1000});
  }
  // [doc ending 4 bytes before a container's end][CAN straddling][doc]: a
  // document of n bytes whose chunk ends 4 bytes before 131,072 (the
  // writer's container payload).
  for (const int level : {0, 6}) {
    const std::size_t n = 131072 - 4 - 48;
    shapes.push_back({"straddling " + std::to_string(level), writer_file(level, [&](blfx::writer& w) {
                        must(w.write_metadata(std::span<const std::byte>(doc_text(n, 1)), 5));
                        must(blfx::test::write_bytes(w, can_object()));
                        must(w.write_metadata(std::span<const std::byte>(doc_text(40, 2)), 5));
                      }),
                      2});
  }
  for (const shape& sh : shapes) {
    SCOPED_TRACE(sh.name);
    logging_source s(sh.file);
    const probed p = region_scan(sh.file, s);
    ASSERT_FALSE(p.got.failure) << describe(p.got);
    EXPECT_FALSE(p.probe.tripped);
    EXPECT_EQ(p.got.documents.size(), sh.documents);
    EXPECT_LE(most_header_reads(s), 1u);
    EXPECT_LE(p.probe.read, p.probe.data_bytes + p.probe.data_bytes / 4 + 16);
    // I: the declared lengths of the zlib containers loaded (each loaded
    // once): the payload yielded.
    if (sh.name.find(" 6") != std::string::npos) {
      EXPECT_EQ(p.probe.inflated, p.probe.yielded);
    } else {
      EXPECT_EQ(p.probe.inflated, 0u);
    }
  }
}

}  // namespace
