// Hostile entries and documents for the metadata enumeration
// (docs/format-notes.md §15): each entry check refused on its own, the
// version-1 count bounded by its object, the list's forms, chains broken
// or too long, damage between entries, entries framed on their own, walks
// that do not land and source errors after a delivery. Every layout is
// built by hand; the expected documents are worked out from it.
#include "blf_builder.hpp"
#include "metadata_file.hpp"
#include "metadata_probe.hpp"

#include "format/metadata_scan.hpp"

#include <blfx/error.hpp>
#include <blfx/io.hpp>
#include <blfx/metadata.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace {

using blfx::object_flags;
using blfx::test::byte_vector;
using blfx::test::can_object;
using blfx::test::chunk;
using blfx::test::chunk_fields;
using blfx::test::describe;
using blfx::test::doc_text;
using blfx::test::entry_place;
using blfx::test::enumerate;
using blfx::test::enumerated;
using blfx::test::logging_source;
using blfx::test::metadata_file;
using blfx::test::object_run;

std::uint32_t u32(std::size_t v) { return static_cast<std::uint32_t>(v); }

// The documents of `e` as byte vectors.
std::vector<byte_vector> texts(const enumerated& e) {
  std::vector<byte_vector> out;
  for (const auto& d : e.documents) {
    out.push_back(d.data);
  }
  return out;
}

// A container header look-alike holding `payload` stored: what a data
// container looks like, written inside another container's payload.
byte_vector container_look_alike(std::span<const std::byte> payload) {
  blfx::test::blf_builder b;
  b.container(payload);
  const byte_vector& all = b.bytes();
  return byte_vector(all.begin() + 144, all.end());
}

// The scan over `file` alone (its tail copies from a reader, the region from
// its header), through `source`: for rows that check what is read.
blfx::test::enumerated scan_region(const byte_vector& file, logging_source& source) {
  blfx::test::enumerated e;
  auto r = blfx::reader::open(blfx::make_memory_source(file));
  if (!r) {
    e.failure = r.error();
    return e;
  }
  blfx::detail::metadata_region region;
  region.source = &source;
  region.header_length = 144;
  region.end = blfx::test::read_le(file, 0x48, 8);
  region.tail_objects = r.value().tail().objects();
  const auto visit = [](void* context, const blfx::metadata_document& d) -> bool {
    static_cast<enumerated*>(context)->documents.push_back(
        blfx::test::delivered{byte_vector(d.data.begin(), d.data.end()), d.type, d.anomalies});
    return true;
  };
  auto s = blfx::detail::scan_metadata(region, blfx::reader_options{}, &e, visit, nullptr);
  if (!s) {
    e.failure = s.error();
  }
  return e;
}

// Each entry check (spec §5.3) against its own hostile entry, every one
// followed by an entry naming the good document G: each refused, G still
// delivered after it. Layout: C0 [CAN]; C1 [G][a type-66 object shaped as
// a chunk][a 44-byte source-2 type-65 object][source 0][source 3][+40 = 0]
// [+40 one past][a 60-byte object with +40 = 0xFFFFFFFF][CAN]; C2 [G3][a
// container look-alike holding G2]; C3 [a chunk declaring 100 bytes more
// than the data region holds].
TEST(MetadataHostile, EntryChecks) {
  const byte_vector g = doc_text(20, 1);
  const byte_vector g2 = doc_text(24, 2);
  const byte_vector g3 = doc_text(28, 3);
  const byte_vector t20 = doc_text(20, 4);

  object_run c1;
  const std::size_t at_g = c1.add_document(g, 1);
  chunk_fields other_type;
  other_type.object_type = 66;
  const std::size_t at_type = c1.add(chunk(t20, 1, 20, other_type));
  byte_vector small = chunk(doc_text(0, 5), 1, 4);  // 48 bytes, then cut to 44
  small.resize(44);
  blfx::test::put_le(small, 8, 44, 4);
  blfx::test::put_le(small, 40, 4, 4);
  const std::size_t at_small = c1.add(small);
  chunk_fields source0;
  source0.source = 0;
  const std::size_t at_source0 = c1.add(chunk(t20, 1, 20, source0));
  chunk_fields source3;
  source3.source = 3;
  const std::size_t at_source3 = c1.add(chunk(t20, 1, 20, source3));
  chunk_fields zero;
  zero.length = 0;
  zero.info = 0u | (1u << 24);
  const std::size_t at_zero = c1.add(chunk(t20, 1, 20, zero));
  chunk_fields past;
  past.length = 21;
  past.info = 21u | (1u << 24);
  const std::size_t at_past = c1.add(chunk(t20, 1, 20, past));
  chunk_fields huge;
  huge.length = 0xFFFFFFFFu;
  huge.info = 0xFFFFFFu | (1u << 24);
  const std::size_t at_huge = c1.add(chunk(doc_text(12, 6), 1, 12, huge));
  // A 69-byte chunk and its pad byte, then a document G4: no object starts
  // at the pad byte an entry names.
  const std::size_t at_padded = c1.add(chunk(doc_text(21, 31), 1, 21));
  c1.add_document(doc_text(22, 32), 4);
  c1.add(can_object());

  object_run c2;
  c2.add_document(g3, 3);
  const std::size_t at_look = c2.size();
  const byte_vector look = container_look_alike(chunk(g2, 2, 24));

  // The last container: a chunk whose size runs 100 bytes past it.
  byte_vector running = chunk(doc_text(40, 7), 1, 140);
  blfx::test::put_le(running, 8, running.size() + 100, 4);
  blfx::test::put_le(running, 40, 140, 4);

  metadata_file f;
  object_run c0;
  c0.add(can_object());
  f.add(c0.bytes());
  const std::uint64_t k1 = f.add(c1.bytes());
  byte_vector c2_bytes = c2.bytes();
  c2_bytes.insert(c2_bytes.end(), look.begin(), look.end());
  const std::uint64_t k2 = f.add(c2_bytes);
  const std::uint64_t k3 = f.add(running);
  const std::uint64_t tail_at = f.b.size();
  const entry_place good{k1, u32(at_g)};
  const std::vector<entry_place> hostile{
      {100, 0},                        // check 1: below the header's end
      {0, 0},                          // check 1
      {tail_at, 0},                    // check 1: at 0x48
      {tail_at + 4096, 0},             // check 1: past the file
      {k2 + 32 + at_look, 0},          // check 2: a look-alike inside a payload
      {k1, u32(c1.size() + 1)},        // check 3: past the payload
      {k1, u32(at_g + 4)},             // check 4: a framing error
      {k1, u32(at_padded + 69)},       // check 4: a pad byte
      {k3, 0},                         // check 4: an object running past 0x48
      {k1, u32(at_type)},              // check 5: type 66
      {k1, u32(at_small)},             // check 5: 44 bytes
      {k1, u32(at_source0)},           // check 5: source 0
      {k1, u32(at_source3)},           // check 5: source 3
      {k1, u32(at_zero)},              // check 6: +40 = 0
      {k1, u32(at_past)},              // check 6: 48 + t > osz
      {k1, u32(at_huge)},              // check 6: +40 = 0xFFFFFFFF
  };
  std::vector<entry_place> entries;
  std::vector<byte_vector> expected;
  for (const entry_place& h : hostile) {
    entries.push_back(h);
    entries.push_back(good);
    expected.push_back(g);
  }
  // A payload offset equal to the payload's length: the next container's
  // first object (G3).
  entries.push_back({k1, u32(c1.size())});
  expected.push_back(g3);
  f.close(entries);

  const enumerated e = enumerate(f.bytes());
  ASSERT_FALSE(e.failure) << describe(e);
  EXPECT_EQ(texts(e), expected) << describe(e);

  // Check 1 refuses before anything is read.
  metadata_file only;
  only.add(c0.bytes());
  only.add(c1.bytes());
  const std::uint64_t only_tail = only.b.size();
  only.close(std::vector<entry_place>{{100, 0}, {only_tail, 0}, {only_tail + 64, 0}});
  logging_source s(only.bytes());
  const enumerated none = scan_region(only.bytes(), s);
  ASSERT_FALSE(none.failure) << describe(none);
  EXPECT_EQ(none.documents.size(), 0u);
  EXPECT_EQ(s.reads.size(), 0u);
}

// A version-1 object's count field (@14) bounded by the object: objects of
// 59, 61 and 76 bytes with @14 16 below and above what they hold give
// min(claimed, room) entries; nothing is read past an object (each kept
// copy is its own allocation).
TEST(MetadataHostile, VersionOneCount) {
  const auto view_of = [](const byte_vector& bytes) {
    auto v = blfx::object_view::from_bytes(bytes);
    EXPECT_TRUE(v);
    return blfx::object(v.value());
  };
  const auto sized = [](std::size_t size, std::uint16_t count, bool first) {
    // Entries (k, k) for k = 1.. as far as the object holds them.
    const std::size_t base = first ? 60 : 48;
    std::vector<entry_place> places;
    for (std::size_t k = 1; base + 16 * k <= size; ++k) {
      places.push_back({k, u32(k)});
    }
    byte_vector o = blfx::test::list_object(places, first, count, size - base - 16 * places.size());
    return o;
  };
  struct row {
    std::size_t size;
    std::uint16_t count;
    std::size_t expected;
  };
  // 59: no list. 61: room 0. 76: room 1; claimed ⌊@14/16⌋ with @14 = 12 + 16n
  // (the first form) one entry below and above.
  for (const row& r : {row{61, 12 + 16, 0}, row{61, 12, 0}, row{76, 12, 0}, row{76, 12 + 16, 1}, row{76, 12 + 32, 1},
                       row{76, 0xFFFF, 1}}) {
    SCOPED_TRACE(std::to_string(r.size) + " " + std::to_string(r.count));
    std::vector<blfx::object> objects;
    objects.push_back(view_of(sized(r.size, r.count, true)));
    blfx::detail::metadata_entries list(objects);
    std::size_t n = 0;
    while (auto entry = list.next()) {
      EXPECT_EQ(entry->container_offset, n + 1);
      ++n;
    }
    EXPECT_EQ(n, r.expected);
  }
  // A later object: room (osz - 48) / 16.
  for (const row& r : {row{48, 16, 0}, row{64, 0, 0}, row{64, 16, 1}, row{64, 32, 1}, row{79, 0xFFFF, 1}}) {
    SCOPED_TRACE("later " + std::to_string(r.size) + " " + std::to_string(r.count));
    std::vector<blfx::object> objects;
    objects.push_back(view_of(sized(76, 12 + 16, true)));
    objects.push_back(view_of(sized(r.size, r.count, false)));
    blfx::detail::metadata_entries list(objects);
    std::size_t n = 0;
    while (list.next()) {
      ++n;
    }
    EXPECT_EQ(n, 1 + r.expected);
  }
  // 59 bytes, first: no list, and no later object is read.
  {
    byte_vector o = blfx::test::list_object(std::vector<entry_place>{}, true);
    o.resize(59);
    blfx::test::put_le(o, 8, 59, 4);
    std::vector<blfx::object> objects;
    objects.push_back(view_of(o));
    objects.push_back(view_of(sized(64, 16, false)));
    blfx::detail::metadata_entries list(objects);
    EXPECT_FALSE(list.next().has_value());
    EXPECT_FALSE(blfx::detail::metadata_list_has_entry(objects));
  }
}

// The list's forms: a first version-1 object of 59 bytes, then a
// well-formed later one, is no list (leading-run mode: [app2][CAN][D] gives
// app2, not D); a later object under 48 bytes gives no entries and the ones
// after it are read.
TEST(MetadataHostile, VersionOneForms) {
  const byte_vector a = doc_text(14, 8);
  const byte_vector d = doc_text(26, 9);
  object_run run;
  run.add(chunk(a, 1, 14));
  run.add(can_object());
  const std::size_t at_d = run.add_document(d, 2);
  {
    metadata_file f;
    const std::uint64_t c = f.add(run.bytes());
    byte_vector tail = blfx::test::empty_index_object();
    byte_vector first = blfx::test::list_object(std::vector<entry_place>{}, true);
    first.resize(59);
    blfx::test::put_le(first, 8, 59, 4);
    blfx::test::append(tail, first);
    blfx::test::append(tail, blfx::test::list_object(std::vector<entry_place>{{c, u32(at_d)}}, false));
    f.close_with(tail);
    auto r = blfx::reader::open(blfx::make_memory_source(f.bytes()));
    ASSERT_TRUE(r);
    EXPECT_FALSE(r.value().tail().metadata_index_decoded());
    const enumerated e = enumerate(f.bytes());
    ASSERT_FALSE(e.failure) << describe(e);
    EXPECT_EQ(texts(e), std::vector<byte_vector>{a}) << describe(e);
  }
  {
    const byte_vector d2 = doc_text(30, 10);
    object_run run2 = run;
    const std::size_t at_d2 = run2.add_document(d2, 3);
    metadata_file f;
    const std::uint64_t c = f.add(run2.bytes());
    byte_vector tail = blfx::test::empty_index_object();
    blfx::test::append(tail, blfx::test::list_object(std::vector<entry_place>{{c, u32(at_d)}}, true));
    byte_vector short_later = blfx::test::list_object(std::vector<entry_place>{}, false);
    short_later.resize(40);
    blfx::test::put_le(short_later, 8, 40, 4);
    blfx::test::append(tail, short_later);
    blfx::test::append(tail, blfx::test::list_object(std::vector<entry_place>{{c, u32(at_d2)}}, false));
    f.close_with(tail);
    const enumerated e = enumerate(f.bytes());
    ASSERT_FALSE(e.failure) << describe(e);
    EXPECT_EQ(texts(e), (std::vector<byte_vector>{d, d2})) << describe(e);
  }
}

// A chain whose next object is not a chunk is not delivered: a CAN object,
// and a type-66 object shaped as a chunk; the next entry is.
TEST(MetadataHostile, ChainBrokenByOtherObject) {
  const byte_vector g = doc_text(20, 11);
  const byte_vector part = doc_text(16, 12);
  chunk_fields other_type;
  other_type.object_type = 66;
  object_run run;
  const std::size_t at_g = run.add_document(g, 1);
  const std::size_t at_can = run.add(chunk(part, 1, 40));
  run.add(can_object());
  const std::size_t at_other = run.add(chunk(part, 1, 40));
  run.add(chunk(doc_text(24, 13), 1, 24, other_type));
  metadata_file f;
  const std::uint64_t c = f.add(run.bytes());
  f.close(std::vector<entry_place>{{c, u32(at_can)}, {c, u32(at_g)}, {c, u32(at_other)}, {c, u32(at_g)}});
  const enumerated e = enumerate(f.bytes());
  ASSERT_FALSE(e.failure) << describe(e);
  EXPECT_EQ(texts(e), (std::vector<byte_vector>{g, g})) << describe(e);
}

// A chain reaching 2^24 bytes is not delivered (no document is that long);
// one reaching the data region's end is not delivered; the next entry is.
TEST(MetadataHostile, ChainBounds) {
  const byte_vector g = doc_text(20, 14);
  const byte_vector piece = doc_text(2048, 15);
  object_run chain;
  // 8,193 chunks of 2048 bytes, each saying more remains, the last saying
  // it ends: 2^24 + 2048 bytes.
  for (int i = 0; i < 8192; ++i) {
    chain.add(chunk(piece, 1, 0xFFFFFF));
  }
  chain.add(chunk(piece, 1, 2048));
  const byte_vector& all = chain.bytes();
  const std::size_t half = (all.size() / 2) - (all.size() / 2) % (48 + 2048);
  metadata_file f;
  object_run first;
  const std::size_t at_g = first.add_document(g, 1);
  const std::uint64_t c0 = f.add(first.bytes());
  const std::uint64_t c1 = f.add(std::span<const std::byte>(all).first(half));
  f.add(std::span<const std::byte>(all).subspan(half));
  // A chain that runs to the end of the data region.
  object_run open;
  open.add(chunk(piece, 1, 0xFFFFFF));
  open.add(chunk(piece, 1, 0xFFFFFF));
  const std::uint64_t c3 = f.add(open.bytes());
  f.close(std::vector<entry_place>{{c1, 0}, {c0, u32(at_g)}, {c3, 0}, {c0, u32(at_g)}});
  const enumerated e = enumerate(f.bytes());
  ASSERT_FALSE(e.failure) << describe(e);
  ASSERT_EQ(e.documents.size(), 2u) << describe(e);
  EXPECT_EQ(e.documents[0].data, g);
  EXPECT_EQ(e.documents[1].data, g);
}

// [doc A][CAN, its stream damaged][doc B], one container each, entries A
// and B: both delivered, no error (each entry framed on its own).
TEST(MetadataHostile, EntriesFramedOnTheirOwn) {
  const byte_vector a = doc_text(30, 16);
  const byte_vector b = doc_text(31, 17);
  object_run ra;
  ra.add_document(a, 1);
  object_run rb;
  rb.add_document(b, 2);
  metadata_file f;
  const std::uint64_t ka = f.add(ra.bytes());
  blfx::test::container_options damaged;
  damaged.level = 6;
  damaged.method = 2;
  damaged.declared_length = 56;
  damaged.data = byte_vector(40, std::byte{0x5A});
  f.add(can_object(), damaged);
  const std::uint64_t kb = f.add(rb.bytes());
  f.close(std::vector<entry_place>{{ka, 0}, {kb, 0}});
  const enumerated e = enumerate(f.bytes());
  ASSERT_FALSE(e.failure) << describe(e);
  EXPECT_EQ(texts(e), (std::vector<byte_vector>{a, b})) << describe(e);
}

// A source error in the look past a document whose bytes were all read
// (the next container's header, read after the document's container ends):
// the document is delivered, then the error.
TEST(MetadataHostile, LookaheadErrorAfterDocument) {
  const byte_vector d = doc_text(24, 26);  // a 72-byte chunk, no pad
  metadata_file f;
  object_run r1;
  r1.add_document(d, 1);
  const std::uint64_t k1 = f.add(r1.bytes());
  object_run next;
  next.add(can_object());
  const std::uint64_t k2 = f.add(next.bytes());
  f.close(std::vector<entry_place>{{k1, 0}});
  logging_source s(f.bytes());
  s.fail_when = [&](std::uint64_t offset, std::size_t size) { return offset == k2 && size == 16; };
  const blfx::test::probed p = blfx::test::region_scan(f.bytes(), s);
  ASSERT_TRUE(p.got.failure.has_value()) << describe(p.got);
  EXPECT_EQ(p.got.failure->code, blfx::errc::io_error);
  EXPECT_EQ(p.got.failure->file_offset, k2);
  EXPECT_EQ(texts(p.got), std::vector<byte_vector>{d}) << describe(p.got);
  EXPECT_GE(s.failed, 1u);
}

// A type-115 object of 28 bytes reading header size 32, header version 1
// and object version 1 (+22, its last field read) is the first version-1
// object: under 60 bytes, no list (leading-run mode), so the well-formed
// list after it is not followed: [app2][CAN][D] gives app2, not D.
TEST(MetadataHostile, ShortVersionOneObject) {
  const byte_vector a = doc_text(14, 27);
  const byte_vector d = doc_text(26, 28);
  object_run run;
  run.add(chunk(a, 1, 14));
  run.add(can_object());
  const std::size_t at_d = run.add_document(d, 2);
  metadata_file f;
  const std::uint64_t c = f.add(run.bytes());
  byte_vector tail = blfx::test::empty_index_object();
  blfx::test::object_options o;
  o.flags = 0;
  o.timestamp = 0;
  o.object_version = 1;
  blfx::test::append(tail, blfx::test::make_object(115, 28, 3, o));
  blfx::test::append(tail, blfx::test::list_object(std::vector<entry_place>{{c, u32(at_d)}}, true));
  f.close_with(tail);
  auto r = blfx::reader::open(blfx::make_memory_source(f.bytes()));
  ASSERT_TRUE(r);
  EXPECT_EQ(r.value().tail().objects().size(), 3u);
  EXPECT_FALSE(r.value().tail().metadata_index_decoded());
  const enumerated e = enumerate(f.bytes());
  ASSERT_FALSE(e.failure) << describe(e);
  EXPECT_EQ(texts(e), std::vector<byte_vector>{a}) << describe(e);
}

// [doc][flush] x 1,000 at level 6: the 500th container's stream damaged ->
// every other document, no error; its header damaged instead -> the 499
// before it, and later entries refused at the chain's end with no read
// (the damaged header is read once).
TEST(MetadataHostile, DamageMidFile) {
  constexpr std::size_t n = 1000;
  constexpr std::size_t bad = 499;  // the 500th
  for (const bool header : {false, true}) {
    SCOPED_TRACE(header ? "header" : "stream");
    metadata_file f;
    std::vector<byte_vector> docs;
    std::vector<entry_place> entries;
    for (std::size_t i = 0; i < n; ++i) {
      docs.push_back(doc_text(20 + i % 7, u32(i + 100)));
      object_run r;
      r.add_document(docs.back(), 1);
      const std::uint64_t k = f.add(r.bytes(), 6);
      entries.push_back({k, 0});
    }
    f.close(entries);
    const byte_vector& honest = f.bytes();
    byte_vector file = honest;
    const std::uint64_t at = f.containers[bad];
    if (header) {
      file[static_cast<std::size_t>(at)] = std::byte{'X'};
    } else {
      for (std::size_t i = 34; i < 40; ++i) {
        file[static_cast<std::size_t>(at) + i] = std::byte{0xFF};
      }
    }
    // A damaged header refutes the claim at open (leading-run mode, which
    // stops there too); the bytes changed after an open of the honest file
    // keep the entries.
    logging_source s(file);
    const blfx::test::probed p = blfx::test::region_scan(file, s, {}, {}, 0, header ? &honest : nullptr);
    EXPECT_TRUE(p.probe.entry_mode);
    ASSERT_FALSE(p.got.failure) << describe(p.got);
    std::vector<byte_vector> expected;
    for (std::size_t i = 0; i < (header ? bad : n); ++i) {
      if (i != bad) {
        expected.push_back(docs[i]);
      }
    }
    EXPECT_EQ(texts(p.got), expected);
    if (header) {
      EXPECT_EQ(s.count(at, 16), 1u) << "at " << at;
    }
  }
}

// One container [CAN][doc A][doc B]; entries: the CAN object's middle, A,
// B -> A and B delivered, the container loaded once.
TEST(MetadataHostile, FramingErrorThenEntries) {
  const byte_vector a = doc_text(22, 18);
  const byte_vector b = doc_text(23, 19);
  object_run run;
  const std::size_t at_can = run.add(can_object());
  const std::size_t at_a = run.add_document(a, 1);
  const std::size_t at_b = run.add_document(b, 2);
  metadata_file f;
  const std::uint64_t k = f.add(run.bytes());
  f.close(std::vector<entry_place>{{k, u32(at_can + 28)}, {k, u32(at_a)}, {k, u32(at_b)}});
  logging_source s(f.bytes());
  const blfx::test::probed p = blfx::test::region_scan(f.bytes(), s);
  ASSERT_FALSE(p.got.failure) << describe(p.got);
  EXPECT_EQ(texts(p.got), (std::vector<byte_vector>{a, b}));
  std::size_t payload_reads = 0;
  for (const auto& r : s.reads) {
    payload_reads += r.offset == k + 32 ? 1 : 0;
  }
  EXPECT_EQ(payload_reads, 1u) << s.log();
}

// Container k [doc A][B's first bytes], B ending in k+1, k+2..k+4 holding
// CAN objects; entries A, (k+3 + 8, 0), B -> A and B, B's bytes as
// written. With 8 bytes of a CAN object after B in k+1 and a document C
// at k+4's start, entry C too: C delivered, k+2's header read once.
TEST(MetadataHostile, WalkThatDoesNotLand) {
  const byte_vector a = doc_text(40, 20);
  const byte_vector b = doc_text(200, 21);
  const byte_vector cdoc = doc_text(36, 22);
  for (const bool with_c : {false, true}) {
    SCOPED_TRACE(with_c);
    object_run stream;
    const std::size_t at_a = stream.add_document(a, 1);
    const std::size_t at_b = stream.add_document(b, 2);
    const std::size_t cut = at_b + 100;
    if (with_c) {
      stream.add(can_object());
    }
    const byte_vector& all = stream.bytes();
    metadata_file f;
    const std::uint64_t k = f.add(std::span<const std::byte>(all).first(cut));
    f.add(std::span<const std::byte>(all).subspan(cut));
    object_run can;
    can.add(can_object());
    const std::uint64_t k2 = f.add(can.bytes());
    const std::uint64_t k3 = f.add(can.bytes());
    object_run last;
    if (with_c) {
      last.add_document(cdoc, 3);
    } else {
      last.add(can_object());
    }
    const std::uint64_t k4 = f.add(last.bytes());
    std::vector<entry_place> entries{{k, u32(at_a)}, {k3 + 8, 0}, {k, u32(at_b)}};
    if (with_c) {
      entries.push_back({k4, 0});
    }
    f.close(entries);
    logging_source s(f.bytes());
    const blfx::test::probed p = blfx::test::region_scan(f.bytes(), s);
    ASSERT_FALSE(p.got.failure) << describe(p.got);
    std::vector<byte_vector> expected{a, b};
    if (with_c) {
      expected.push_back(cdoc);
    }
    EXPECT_EQ(texts(p.got), expected);
    if (with_c) {
      EXPECT_EQ(s.count(k2, 16), 1u) << s.log();
    }
  }
}

// A source error, whatever its code, ends the call with that error: in the
// load of the container an entry names (here the probe of the bytes after
// it, made while loading it), no document; in the walk to a middle entry,
// the documents before it are delivered and nothing after it. (The look
// past a document whose bytes were all read: LookaheadErrorAfterDocument.)
TEST(MetadataHostile, SourceErrorAfterDelivery) {
  const byte_vector d1 = doc_text(21, 23);  // a 69-byte chunk: one pad byte
  const byte_vector d2 = doc_text(25, 24);
  const byte_vector d3 = doc_text(26, 25);
  {
    metadata_file f;
    const std::uint64_t k1 = f.add(chunk(d1, 1, 21));
    byte_vector next{std::byte{0}};
    blfx::test::append(next, can_object());
    const std::uint64_t k2 = f.add(next);
    const std::uint64_t k3 = f.b.size();
    f.close(std::vector<entry_place>{{k1, 0}});
    logging_source s(f.bytes());
    s.fail_when = [&](std::uint64_t offset, std::size_t) { return offset >= k2 && offset < k3; };
    const blfx::test::probed p = blfx::test::region_scan(f.bytes(), s);
    ASSERT_TRUE(p.got.failure.has_value()) << describe(p.got);
    EXPECT_EQ(p.got.failure->code, blfx::errc::io_error);
    EXPECT_EQ(p.got.failure->message, s.failure.message);
    EXPECT_EQ(p.got.documents.size(), 0u) << describe(p.got);
  }
  {
    metadata_file f;
    object_run r1;
    r1.add_document(d1, 1);
    r1.add(can_object());  // the look past d1 stays in its container
    const std::uint64_t k1 = f.add(r1.bytes());
    object_run can;
    can.add(can_object());
    const std::uint64_t k2 = f.add(can.bytes());
    object_run r3;
    r3.add_document(d2, 2);
    const std::uint64_t k3 = f.add(r3.bytes());
    object_run r4;
    r4.add_document(d3, 3);
    const std::uint64_t k4 = f.add(r4.bytes());
    f.close(std::vector<entry_place>{{k1, 0}, {k3, 0}, {k4, 0}, {k1, 0}});
    logging_source s(f.bytes());
    s.failure.code = blfx::errc::too_large;  // whatever its code: the source's own error
    // k2's header (a 16-byte read), first read by the walk to k3.
    s.fail_when = [&](std::uint64_t offset, std::size_t size) { return offset == k2 && size == 16; };
    const blfx::test::probed p = blfx::test::region_scan(f.bytes(), s);
    ASSERT_TRUE(p.got.failure.has_value()) << describe(p.got);
    EXPECT_EQ(p.got.failure->code, blfx::errc::too_large);
    EXPECT_EQ(p.got.failure->message, s.failure.message);
    EXPECT_EQ(p.got.failure->file_offset, k2);
    EXPECT_FALSE(p.probe.tripped);
    EXPECT_EQ(texts(p.got), std::vector<byte_vector>{d1}) << describe(p.got);
  }
}

}  // namespace
