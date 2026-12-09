// Metadata documents as blfx's writer writes them (docs/format-notes.md
// §8, §12.1, §15): each document in chunks of at most 2048 bytes, each
// chunk a type-65 object of source 2 with +36 = the bytes from that chunk
// on with the type in the top byte and +40 = its length; every chunk
// counted in 0x20 and taken as the last object, none moving the seek
// index's placement; the document's first byte listed once in the closing
// tail's version-1 objects (the first with a 28-byte prefix and at most 124
// entries, every later one with a 16-byte prefix and at most 125); the
// refusals; and the tail cap, measured as blfx's reader measures a tail.
// Every expected byte is worked out here by hand from the reference
// library's observed layout; files are walked by the test's own walker.
// Uses the writer's internal seam that lists more documents without
// writing them (static builds only).
#include "api/writer_access.hpp"
#include "blf_builder.hpp"
#include "failing_sink.hpp"
#include "object_read.hpp"
#include "writer_helpers.hpp"

#include <blfx/error.hpp>
#include <blfx/io.hpp>
#include <blfx/metadata.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>
#include <blfx/system_time.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using blfx::errc;
using blfx::flush_mode;
using blfx::writer_options;
using blfx::test::closed_parts;
using blfx::test::make_object;
using blfx::test::make_sink_writer;
using blfx::test::read_le;
using blfx::test::walk_file;
using blfx::test::write_bytes;
using bytes = std::vector<std::byte>;

constexpr std::uint64_t lobj = 0x4A424F4Cu;

writer_options level(int l) {
  writer_options o;
  o.compression_level = l;
  return o;
}

std::uint64_t le(const bytes& b, std::size_t at, int width) { return read_le(b, at, width); }

// `n` document bytes, each byte a function of its index and `seed`.
bytes document(std::size_t n, std::uint32_t seed = 1) {
  bytes d(n);
  for (std::size_t i = 0; i < n; ++i) {
    d[i] = static_cast<std::byte>((i * 31 + seed * 7 + (i >> 8)) & 0xFF);
  }
  return d;
}

// One object of a stream: its offset in the joined payload, and its bytes.
struct framed {
  std::size_t at = 0;
  bytes object;
};

// The objects of a payload stream framed by hand: each by its size field,
// a type-65 object followed by its osz mod 4 pad (zero), every other type
// used here by none. Empty `problem` when the whole stream framed.
struct framed_stream {
  std::string problem;
  std::vector<framed> objects;
};

framed_stream frame(const bytes& stream) {
  framed_stream f;
  std::size_t at = 0;
  while (at < stream.size()) {
    if (stream.size() - at < 32 || le(stream, at, 4) != lobj) {
      f.problem = "no object at stream offset " + std::to_string(at);
      return f;
    }
    const auto osz = static_cast<std::size_t>(le(stream, at + 8, 4));
    if (osz < 32 || osz > stream.size() - at) {
      f.problem = "bad object size at stream offset " + std::to_string(at);
      return f;
    }
    f.objects.push_back(framed{at, bytes(stream.begin() + static_cast<std::ptrdiff_t>(at),
                                         stream.begin() + static_cast<std::ptrdiff_t>(at + osz))});
    std::size_t pad = le(stream, at + 12, 4) == 65 ? osz % 4 : 0;
    if (pad > stream.size() - at - osz) {
      f.problem = "pad past the stream at " + std::to_string(at);
      return f;
    }
    for (std::size_t i = 0; i < pad; ++i) {
      if (stream[at + osz + i] != std::byte{0}) {
        f.problem = "non-zero pad at " + std::to_string(at + osz + i);
        return f;
      }
    }
    at += osz + pad;
  }
  return f;
}

// A closed file's data region (its containers walked by hand) and tail
// region, each framed.
struct closed_file {
  std::string problem;
  blfx::test::walked_file data;
  framed_stream data_objects;
  std::vector<blfx::test::walked_container> tail_containers;
  framed_stream tail_objects;
};

closed_file read_closed(const bytes& file) {
  closed_file c;
  const auto parts = closed_parts(file);
  if (!parts.has_tail) {
    c.problem = "no tail";
    return c;
  }
  c.data = walk_file(parts.data);
  if (!c.data.clean) {
    c.problem = "data region: " + c.data.problem;
    return c;
  }
  c.data_objects = frame(c.data.stream);
  if (!c.data_objects.problem.empty()) {
    c.problem = "data objects: " + c.data_objects.problem;
    return c;
  }
  bytes padded(144);
  padded.insert(padded.end(), parts.tail.begin(), parts.tail.end());
  const auto t = walk_file(padded);
  if (!t.clean) {
    c.problem = "tail region: " + t.problem;
    return c;
  }
  c.tail_containers = t.containers;
  c.tail_objects = frame(t.stream);
  if (!c.tail_objects.problem.empty()) {
    c.problem = "tail objects: " + c.tail_objects.problem;
  }
  return c;
}

// A version-1 tail object's entries and prefix fields.
struct v1_object {
  std::size_t size = 0;
  std::uint64_t at14 = 0, at16 = 0, at20 = 0, at24 = 0;
  bool zeros_ok = true;  // the prefix's unused bytes and each entry's last 4 bytes are zero
  std::vector<std::pair<std::uint64_t, std::uint32_t>> entries;
};

std::vector<v1_object> version_one_objects(const closed_file& c) {
  std::vector<v1_object> out;
  for (const framed& f : c.tail_objects.objects) {
    const bytes& o = f.object;
    if (le(o, 12, 4) != 115 || le(o, 22, 2) != 1) {
      continue;
    }
    v1_object v;
    v.size = o.size();
    const bool first = out.empty();
    const std::size_t prefix = first ? 28 : 16;
    v.at14 = le(o, 32 + 14, 2);
    if (first) {
      v.at16 = le(o, 32 + 16, 2);
      v.at20 = le(o, 32 + 20, 4);
      v.at24 = le(o, 32 + 24, 4);
      v.zeros_ok = le(o, 32 + 18, 2) == 0;
    }
    for (std::size_t i = 0; i < 14; ++i) {
      v.zeros_ok = v.zeros_ok && o[32 + i] == std::byte{0};
    }
    for (std::size_t e = 32 + prefix; e + 16 <= o.size(); e += 16) {
      v.entries.emplace_back(le(o, e, 8), static_cast<std::uint32_t>(le(o, e + 8, 4)));
      v.zeros_ok = v.zeros_ok && le(o, e + 12, 4) == 0;
    }
    out.push_back(v);
  }
  return out;
}

// The places, in the data region, of the type-65 source-2 chunks whose +36
// low 24 bits equal their document's whole length at its first chunk
// (each document here is written in one call, its chunks in a row): the
// (container offset, payload offset) of each document's first byte.
std::vector<std::pair<std::uint64_t, std::uint32_t>> first_chunk_places(const closed_file& c) {
  std::vector<std::pair<std::uint64_t, std::uint32_t>> out;
  std::uint64_t remaining = 0;
  for (const framed& f : c.data_objects.objects) {
    if (le(f.object, 12, 4) != 65 || le(f.object, 32, 4) != 2) {
      continue;
    }
    const std::uint64_t left = le(f.object, 36, 4) & 0xFFFFFFu;
    if (remaining == 0) {
      std::size_t base = 0;
      for (const auto& k : c.data.containers) {
        if (f.at < base + k.payload.size()) {
          out.emplace_back(k.offset, static_cast<std::uint32_t>(f.at - base));
          break;
        }
        base += k.payload.size();
      }
      remaining = left;
    }
    remaining -= std::min<std::uint64_t>(remaining, le(f.object, 40, 4));
  }
  return out;
}

// The tail's cost as blfx's reader measures it with its default options
// (each tail object's bytes plus 128, at most 16 MiB), worked out here
// object by object: the version-0 objects at their largest (1000 entries:
// one object of 2048 bytes, eleven of 2040, one of 144), the version-1
// objects for `documents` documents (the first 60 + 16n bytes for n up to
// 124, each later one 48 + 16n for n up to 125).
std::uint64_t worked_tail_cost(std::uint64_t documents) {
  std::uint64_t cost = (2048 + 128) + 11 * (2040 + 128) + (144 + 128);
  std::uint64_t left = documents;
  const std::uint64_t in_first = std::min<std::uint64_t>(left, 124);
  cost += 60 + 16 * in_first + 128;
  left -= in_first;
  while (left > 0) {
    const std::uint64_t n = std::min<std::uint64_t>(left, 125);
    cost += 48 + 16 * n + 128;
    left -= n;
  }
  return cost;
}

// The most documents whose tail cost stays within 16 MiB.
std::uint64_t most_documents() {
  constexpr std::uint64_t cap = std::uint64_t{16} << 20;
  std::uint64_t d = 960000;
  EXPECT_LE(worked_tail_cost(d), cap);
  while (worked_tail_cost(d + 1) <= cap) {
    ++d;
  }
  return d;
}

// A 32-byte object of type 86 with header flags and timestamp.
bytes keyed(std::uint32_t flags, std::uint64_t ts, std::uint32_t seed = 1) {
  return blfx::test::timed_object(86, 32, flags, ts, seed);
}

blfx::result<void> write_doc(blfx::writer& w, const bytes& d, std::uint8_t type = 1) {
  return w.write_metadata(std::span<const std::byte>{d}, type);
}

}  // namespace

// A document of L bytes is ceil(L / 2048) chunks (format-notes §12.1;
// observed: 2047 bytes -> one object of 2095, 2048 -> 2096, 2049 of type 5
// -> (0x05000801, 2048, 2096) then (0x05000001, 1, 49)): +32 = 2, +36 = the
// bytes from that chunk on | type << 24, +40 = that chunk's length,
// +44..+47 = 0, then the bytes; header size 32, version 1, flags 0, +20..+23
// zero, timestamp 0; the osz mod 4 pad after each.
TEST(MetadataWrite, Chunks) {
  struct shape {
    std::size_t length;
    std::uint8_t type;
    std::vector<std::uint32_t> sizes;  // each chunk's object size
  };
  const std::vector<shape> shapes = {
      {1, 1, {49}},
      {2047, 2, {2095}},
      {2048, 3, {2096}},
      {2049, 5, {2096, 49}},
      {6000, 0x80, {2096, 2096, 48 + 1904}},
      {(std::size_t{1} << 24) - 1, 0xFF, {}},
  };
  for (const shape& s : shapes) {
    SCOPED_TRACE(s.length);
    auto sw = make_sink_writer(level(0));
    const bytes d = document(s.length, static_cast<std::uint32_t>(s.length));
    const auto r = write_doc(*sw, d, s.type);
    ASSERT_TRUE(r.has_value()) << r.error().message;
    ASSERT_TRUE(sw->close().has_value());
    const closed_file c = read_closed(sw.bytes());
    ASSERT_TRUE(c.problem.empty()) << c.problem;
    const auto& objects = c.data_objects.objects;
    const std::size_t chunks = (s.length + 2047) / 2048;
    ASSERT_EQ(objects.size(), chunks);
    if (!s.sizes.empty()) {
      ASSERT_EQ(objects.size(), s.sizes.size());
    }
    bytes joined;
    for (std::size_t k = 0; k < chunks; ++k) {
      SCOPED_TRACE(k);
      const bytes& o = objects[k].object;
      const std::size_t n = std::min<std::size_t>(2048, s.length - 2048 * k);
      if (!s.sizes.empty()) {
        EXPECT_EQ(o.size(), s.sizes[k]);
      }
      ASSERT_EQ(o.size(), 48 + n);
      EXPECT_EQ(le(o, 0, 4), lobj);
      EXPECT_EQ(le(o, 4, 2), 32u);
      EXPECT_EQ(le(o, 6, 2), 1u);
      EXPECT_EQ(le(o, 8, 4), 48 + n);
      EXPECT_EQ(le(o, 12, 4), 65u);
      EXPECT_EQ(le(o, 16, 4), 0u);  // flags
      EXPECT_EQ(le(o, 20, 4), 0u);  // client index, object version
      EXPECT_EQ(le(o, 24, 8), 0u);  // timestamp
      EXPECT_EQ(le(o, 32, 4), 2u);  // source: metadata
      EXPECT_EQ(le(o, 36, 4), (s.length - 2048 * k) | (std::uint64_t{s.type} << 24));
      EXPECT_EQ(le(o, 40, 4), n);
      EXPECT_EQ(le(o, 44, 4), 0u);
      joined.insert(joined.end(), o.begin() + 48, o.end());
    }
    EXPECT_EQ(joined, d);
    EXPECT_EQ(read_le(sw.bytes(), 0x20, 4), chunks);
  }
}

// An empty document and one of 2^24 bytes are refused, writing nothing
// (its length would reach +36's type byte); the string_view form writes
// the same bytes as the span form.
TEST(MetadataWrite, Refusals) {
  auto sw = make_sink_writer(level(0));
  const auto empty = sw->write_metadata(std::span<const std::byte>{}, 1);
  ASSERT_FALSE(empty.has_value());
  EXPECT_EQ(empty.error().code, errc::invalid_argument);
  const auto empty_text = sw->write_metadata(std::string_view{}, 1);
  ASSERT_FALSE(empty_text.has_value());
  EXPECT_EQ(empty_text.error().code, errc::invalid_argument);
  const bytes big(std::size_t{1} << 24, std::byte{'x'});
  const auto too_long = write_doc(*sw, big, 1);
  ASSERT_FALSE(too_long.has_value());
  EXPECT_EQ(too_long.error().code, errc::invalid_argument);
  EXPECT_EQ(sw.state->size, 144u) << "a refused document wrote bytes";
  EXPECT_EQ(sw->statistics().object_count, 0u);
  ASSERT_TRUE(sw->write_metadata(std::string_view{"<doc/>"}, blfx::metadata_type::general).has_value());
  ASSERT_TRUE(sw->close().has_value());
  const closed_file c = read_closed(sw.bytes());
  ASSERT_TRUE(c.problem.empty()) << c.problem;
  ASSERT_EQ(c.data_objects.objects.size(), 1u);
  const bytes& o = c.data_objects.objects[0].object;
  EXPECT_EQ(le(o, 36, 4), 6u | (1u << 24));
  EXPECT_EQ(std::string(reinterpret_cast<const char*>(o.data() + 48), 6), "<doc/>");
  const auto v1 = version_one_objects(c);
  ASSERT_EQ(v1.size(), 1u);
  EXPECT_EQ(v1[0].at20, 1u) << "a refused document was listed";
}

// A writer whose version field is below 4010600 writes no closing tail, so
// no tail would list a document: refused, nothing written.
TEST(MetadataWrite, RefusedBelowVersion4010600) {
  writer_options o = level(0);
  o.version_field = 4010599;
  auto sw = make_sink_writer(o);
  const auto r = write_doc(*sw, document(10));
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_argument);
  EXPECT_EQ(sw.state->size, 144u);
  ASSERT_TRUE(sw->close().has_value());
  EXPECT_EQ(read_le(sw.bytes(), 0x20, 4), 0u);
  EXPECT_EQ(read_le(sw.bytes(), 0x48, 8), 0u);
  o.version_field = 4010600;
  auto ok = make_sink_writer(o);
  EXPECT_TRUE(write_doc(*ok, document(10)).has_value());
}

namespace {

// A caller's type whose encode_to, or encode_with, writes a document
// through the writer that is writing it.
struct doc_from_encode_to {
  blfx::writer* w = nullptr;
  std::optional<blfx::result<void>>* seen = nullptr;
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return std::uint64_t{56}; }
  blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options&) const {
    *seen = w->write_metadata(std::string_view{"doc"}, 1);
    const auto o = make_object(86, 56, 3);
    std::copy(o.begin(), o.end(), out.begin());
    return {};
  }
};

struct doc_from_encode_with {
  blfx::writer* w = nullptr;
  std::optional<blfx::result<void>>* seen = nullptr;
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return std::uint64_t{56}; }
  blfx::result<void> encode_to(std::span<std::byte>, const blfx::encode_options&) const {
    ADD_FAILURE() << "encode_to called for a type with encode_with";
    return {};
  }
  blfx::result<void> encode_with(const blfx::encode_options&, const blfx::output_provider& output) const {
    *seen = w->write_metadata(std::string_view{"doc"}, 1);
    auto r = output.request(56);
    if (!r) {
      return blfx::test::failed(r.error());
    }
    const auto o = make_object(86, 56, 4);
    std::copy(o.begin(), o.end(), r.value().begin());
    return {};
  }
};

// A sink whose first write() after it is armed writes a document through
// the writer writing to it.
class doc_from_sink : public blfx::test::failing_sink {
public:
  doc_from_sink(std::shared_ptr<blfx::test::sink_state> s, blfx::writer** w, std::optional<blfx::result<void>>* seen)
      : failing_sink(std::move(s)), w_(w), seen_(seen) {}
  blfx::result<void> write(std::span<const std::byte> data) override {
    if (*w_ != nullptr) {
      blfx::writer* back = *w_;
      *w_ = nullptr;
      *seen_ = back->write_metadata(std::string_view{"doc"}, 1);
    }
    return failing_sink::write(data);
  }

private:
  blfx::writer** w_;
  std::optional<blfx::result<void>>* seen_;
};

}  // namespace

// From encode_to, encode_with, a sink callback during write() and one
// during write_metadata()'s own chunks the writer is busy:
// errc::invalid_state, nothing written; a closed and a moved-from writer
// refuse as write() does.
TEST(MetadataWrite, BusyAndState) {
  {
    auto sw = make_sink_writer(level(0));
    std::optional<blfx::result<void>> seen;
    ASSERT_TRUE(sw->write(doc_from_encode_to{&*sw, &seen}).has_value());
    ASSERT_TRUE(seen.has_value());
    ASSERT_FALSE(seen->has_value());
    EXPECT_EQ(seen->error().code, errc::invalid_state);
    ASSERT_TRUE(sw->close().has_value());
    EXPECT_EQ(read_le(sw.bytes(), 0x20, 4), 1u);
  }
  {
    auto sw = make_sink_writer(level(0));
    std::optional<blfx::result<void>> seen;
    ASSERT_TRUE(sw->write(doc_from_encode_with{&*sw, &seen}).has_value());
    ASSERT_TRUE(seen.has_value());
    ASSERT_FALSE(seen->has_value());
    EXPECT_EQ(seen->error().code, errc::invalid_state);
    ASSERT_TRUE(sw->close().has_value());
    EXPECT_EQ(read_le(sw.bytes(), 0x20, 4), 1u);
  }
  {
    auto state = std::make_shared<blfx::test::sink_state>();
    blfx::writer* armed = nullptr;
    std::optional<blfx::result<void>> seen;
    auto sw = blfx::test::make_sink_writer_over(state, std::make_unique<doc_from_sink>(state, &armed, &seen),
                                                level(0));
    const auto filler = make_object(86, 131072, 5);  // fills the container: its write calls the sink
    armed = &*sw;
    ASSERT_TRUE(write_bytes(*sw, filler).has_value());
    ASSERT_TRUE(seen.has_value());
    ASSERT_FALSE(seen->has_value());
    EXPECT_EQ(seen->error().code, errc::invalid_state);
    ASSERT_TRUE(sw->close().has_value());
    EXPECT_EQ(read_le(sw.bytes(), 0x20, 4), 1u);
    const closed_file c = read_closed(sw.bytes());
    ASSERT_TRUE(c.problem.empty()) << c.problem;
    EXPECT_EQ(version_one_objects(c)[0].at20, 0u);
  }
  {
    // From the sink write a document's own chunks make (a 3000-byte
    // document after 130000 bytes of objects crosses the container's end):
    // the document is written, the one from the sink is not.
    auto state = std::make_shared<blfx::test::sink_state>();
    blfx::writer* armed = nullptr;
    std::optional<blfx::result<void>> seen;
    auto sw = blfx::test::make_sink_writer_over(state, std::make_unique<doc_from_sink>(state, &armed, &seen),
                                                level(0));
    ASSERT_TRUE(write_bytes(*sw, make_object(86, 130000, 5)).has_value());
    armed = &*sw;
    ASSERT_TRUE(write_doc(*sw, document(3000)).has_value());
    ASSERT_TRUE(seen.has_value()) << "the document's chunks did not call the sink";
    ASSERT_FALSE(seen->has_value());
    EXPECT_EQ(seen->error().code, errc::invalid_state);
    ASSERT_TRUE(sw->close().has_value());
    EXPECT_EQ(read_le(sw.bytes(), 0x20, 4), 3u);
    const closed_file c = read_closed(sw.bytes());
    ASSERT_TRUE(c.problem.empty()) << c.problem;
    EXPECT_EQ(version_one_objects(c)[0].at20, 1u);
  }
  {
    auto sw = make_sink_writer(level(0));
    ASSERT_TRUE(sw->close().has_value());
    const auto r = sw->write_metadata(std::string_view{"doc"}, 1);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, errc::invalid_state);
    blfx::writer moved = std::move(*sw);
    const auto m = sw->write_metadata(std::string_view{"doc"}, 1);
    ASSERT_FALSE(m.has_value());
    EXPECT_EQ(m.error().code, errc::invalid_state);
  }
}

// 0x20 counts each chunk (observed: [CAN][a 6000-byte document][CAN] -> 5).
TEST(MetadataWrite, CountsEveryChunk) {
  auto sw = make_sink_writer(level(0));
  ASSERT_TRUE(write_bytes(*sw, keyed(2, 1)).has_value());
  ASSERT_TRUE(write_doc(*sw, document(6000)).has_value());
  ASSERT_TRUE(write_bytes(*sw, keyed(2, 2)).has_value());
  EXPECT_EQ(sw->statistics().object_count, 5u);
  ASSERT_TRUE(sw->close().has_value());
  EXPECT_EQ(read_le(sw.bytes(), 0x20, 4), 5u);
}

// Chunks do not move the seek index's placement (observed: a three-chunk
// document shifts no entry): 999 objects, a three-chunk document, 2000
// more objects -> the entries are at the objects' ordinals 1000 and 2001,
// counted without the chunks, each keyed by its own object's timestamp and
// placed at it.
TEST(MetadataWrite, ChunksNotPlaced) {
  auto sw = make_sink_writer(level(0));
  std::uint32_t n = 0;
  for (; n < 999; ++n) {
    ASSERT_TRUE(write_bytes(*sw, keyed(2, n, n)).has_value());
  }
  ASSERT_TRUE(write_doc(*sw, document(5000)).has_value());
  for (; n < 2999; ++n) {
    ASSERT_TRUE(write_bytes(*sw, keyed(2, n, n)).has_value());
  }
  ASSERT_TRUE(sw->close().has_value());
  const closed_file c = read_closed(sw.bytes());
  ASSERT_TRUE(c.problem.empty()) << c.problem;
  std::vector<std::pair<std::uint64_t, std::pair<std::uint64_t, std::uint32_t>>> entries;  // key, place
  for (const framed& f : c.tail_objects.objects) {
    const bytes& o = f.object;
    if (le(o, 22, 2) != 0) {
      continue;
    }
    for (std::size_t e = 32 + 24; e + 24 <= o.size(); e += 24) {
      entries.push_back({le(o, e, 8), {le(o, e + 8, 8), static_cast<std::uint32_t>(le(o, e + 16, 4))}});
    }
  }
  ASSERT_EQ(entries.size(), 2u);
  EXPECT_EQ(entries[0].first, 1000u);
  EXPECT_EQ(entries[1].first, 2001u);
  for (const auto& [key, place] : entries) {
    SCOPED_TRACE(key);
    bool found = false;
    for (const auto& k : c.data.containers) {
      if (k.offset == place.first) {
        ASSERT_LE(std::size_t{place.second} + 32, k.payload.size());
        const bytes head(k.payload.begin() + place.second, k.payload.begin() + place.second + 32);
        EXPECT_EQ(le(head, 12, 4), 86u);
        EXPECT_EQ(le(head, 24, 8), key) << "the entry does not name its object";
        found = true;
      }
    }
    EXPECT_TRUE(found);
  }
}

// A document written last is the last object (observed: 0x38 = the start
// + 0, 0x5C = 0, every tail object's header flags 0 and timestamp 0).
TEST(MetadataWrite, DocumentLastObject) {
  writer_options o = level(0);
  o.measurement_start = blfx::system_time{2026, 3, 2, 10, 12, 30, 15, 250};
  auto sw = make_sink_writer(o);
  ASSERT_TRUE(write_bytes(*sw, keyed(2, 5000000)).has_value());
  ASSERT_TRUE(write_doc(*sw, document(3000)).has_value());
  ASSERT_TRUE(sw->close().has_value());
  const bytes& file = sw.bytes();
  EXPECT_TRUE(blfx::test::same_time(blfx::test::read_time(file, 0x38), *o.measurement_start))
      << blfx::test::time_text(blfx::test::read_time(file, 0x38));
  EXPECT_EQ(read_le(file, 0x5C, 4), 0u);
  const closed_file c = read_closed(file);
  ASSERT_TRUE(c.problem.empty()) << c.problem;
  ASSERT_GE(c.tail_objects.objects.size(), 2u);
  for (const framed& f : c.tail_objects.objects) {
    EXPECT_EQ(le(f.object, 16, 4), 0u);
    EXPECT_EQ(le(f.object, 24, 8), 0u);
  }
}

// The version-1 objects (observed): 1 document -> one object of 76 bytes;
// 124 -> 2044; 125 -> 2044 then 64 (@14 = 16); 5000 -> 2044, 39 x 2048,
// 64. The first's prefix: @14 = 12 + 16n, @16 = 12, @20 = the documents in
// the file, @24 = 16; a later one's: @14 = 16n. Entries in the order
// written, each naming its document's first chunk.
TEST(MetadataWrite, VersionOneForms) {
  for (const std::size_t docs : {std::size_t{1}, std::size_t{124}, std::size_t{125}, std::size_t{5000}}) {
    SCOPED_TRACE(docs);
    auto sw = make_sink_writer(level(0));
    for (std::size_t i = 0; i < docs; ++i) {
      ASSERT_TRUE(write_doc(*sw, document(40 + i % 3000, static_cast<std::uint32_t>(i))).has_value()) << i;
    }
    ASSERT_TRUE(sw->close().has_value());
    const closed_file c = read_closed(sw.bytes());
    ASSERT_TRUE(c.problem.empty()) << c.problem;
    const auto v1 = version_one_objects(c);
    std::vector<std::size_t> sizes;
    std::vector<std::pair<std::uint64_t, std::uint32_t>> entries;
    for (const v1_object& v : v1) {
      sizes.push_back(v.size);
      EXPECT_TRUE(v.zeros_ok);
      entries.insert(entries.end(), v.entries.begin(), v.entries.end());
    }
    std::vector<std::size_t> expected;
    if (docs == 1) {
      expected = {76};
    } else if (docs == 124) {
      expected = {2044};
    } else if (docs == 125) {
      expected = {2044, 64};
    } else {
      expected = {2044};
      expected.insert(expected.end(), 39, 2048);
      expected.push_back(64);
    }
    EXPECT_EQ(sizes, expected);
    ASSERT_FALSE(v1.empty());
    EXPECT_EQ(v1[0].at14, 12 + 16 * std::min<std::size_t>(docs, 124));
    EXPECT_EQ(v1[0].at16, 12u);
    EXPECT_EQ(v1[0].at20, docs);
    EXPECT_EQ(v1[0].at24, 16u);
    for (std::size_t i = 1; i < v1.size(); ++i) {
      EXPECT_EQ(v1[i].at14, 16 * v1[i].entries.size()) << i;
    }
    EXPECT_EQ(entries, first_chunk_places(c));
  }
}

// A tail past 131072 bytes is several containers (observed): 7,000 8-byte
// documents at level 0 -> one tail container of payload 114,804 (56 +
// 2044 + 55 x 2048 + 64; osz 114,836 = 0x50); 20,000 -> three of payloads
// 131072, 131072 and 65,652, 0x50 = 327,892 (no pad at level 0). blfx's
// reader takes the claim, every tail object kept.
TEST(MetadataWrite, TailOfSeveralContainers) {
  struct shape {
    std::size_t docs;
    std::vector<std::size_t> payloads;
    std::uint64_t length;
    std::size_t objects;
  };
  for (const shape& s : {shape{7000, {114804}, 114836, 58}, shape{20000, {131072, 131072, 65652}, 327892, 162}}) {
    SCOPED_TRACE(s.docs);
    auto sw = make_sink_writer(level(0));
    for (std::size_t i = 0; i < s.docs; ++i) {
      ASSERT_TRUE(write_doc(*sw, document(8, static_cast<std::uint32_t>(i))).has_value()) << i;
    }
    ASSERT_TRUE(sw->close().has_value());
    const bytes& file = sw.bytes();
    const closed_file c = read_closed(file);
    ASSERT_TRUE(c.problem.empty()) << c.problem;
    std::vector<std::size_t> payloads;
    for (const auto& k : c.tail_containers) {
      payloads.push_back(k.payload.size());
    }
    EXPECT_EQ(payloads, s.payloads);
    EXPECT_EQ(read_le(file, 0x50, 4), s.length);
    EXPECT_EQ(c.tail_objects.objects.size(), s.objects);
    auto opened = blfx::reader::open(blfx::make_memory_source(file));
    ASSERT_TRUE(opened.has_value()) << opened.error().message;
    EXPECT_EQ(opened.value().info().tail, blfx::tail_status::valid);
    EXPECT_EQ(opened.value().tail().objects().size(), s.objects);
    const auto out = blfx::test::read_all(file);
    ASSERT_TRUE(out.ended);
    EXPECT_EQ(out.objects(), s.docs);
  }
}

// A document's entry (observed) names the container of its first byte: one
// whose first chunk follows an exactly full container -> (that container,
// 131072), as for an object, also when it is several chunks; after a flush
// -> (the next container, 0); a 58-byte chunk placed at payload offset
// 131068 and crossing the container's end -> (0x90, 131068). Levels 0, 6.
TEST(MetadataWrite, EntryPlaces) {
  for (const int l : {0, 6}) {
    for (const std::size_t length : {std::size_t{10}, std::size_t{5000}}) {
      for (const bool flush : {false, true}) {
        SCOPED_TRACE(std::to_string(l) + " " + std::to_string(length) + (flush ? " flush" : ""));
        auto sw = make_sink_writer(level(l));
        ASSERT_TRUE(write_bytes(*sw, make_object(86, 131072, 1)).has_value());  // fills the container
        if (flush) {
          ASSERT_TRUE(sw->flush(flush_mode::container).has_value());
        }
        ASSERT_TRUE(write_doc(*sw, document(length)).has_value());
        ASSERT_TRUE(sw->close().has_value());
        const closed_file c = read_closed(sw.bytes());
        ASSERT_TRUE(c.problem.empty()) << c.problem;
        ASSERT_GE(c.data.containers.size(), 2u);
        const auto v1 = version_one_objects(c);
        ASSERT_EQ(v1.size(), 1u);
        ASSERT_EQ(v1[0].entries.size(), 1u);
        const auto e = v1[0].entries[0];
        if (flush) {
          EXPECT_EQ(e.first, c.data.containers[1].offset);
          EXPECT_EQ(e.second, 0u);
        } else {
          EXPECT_EQ(e.first, 0x90u);
          EXPECT_EQ(e.second, 131072u);
        }
      }
    }
    SCOPED_TRACE(std::to_string(l) + " straddling");
    auto sw = make_sink_writer(level(l));
    ASSERT_TRUE(write_bytes(*sw, make_object(86, 131068, 1)).has_value());
    ASSERT_TRUE(write_doc(*sw, document(10)).has_value());  // a 58-byte chunk at 131068
    ASSERT_TRUE(sw->close().has_value());
    const closed_file c = read_closed(sw.bytes());
    ASSERT_TRUE(c.problem.empty()) << c.problem;
    const auto v1 = version_one_objects(c);
    ASSERT_EQ(v1.size(), 1u);
    ASSERT_EQ(v1[0].entries.size(), 1u);
    EXPECT_EQ(v1[0].entries[0].first, 0x90u);
    EXPECT_EQ(v1[0].entries[0].second, 131068u);
    EXPECT_EQ(c.data.containers[0].payload.size(), 131072u);
  }
}

// The tail cap: a document is refused, writing nothing, when the tail
// would cost blfx's reader more than its default 16 MiB, measured as the
// reader measures it (each tail object's bytes plus 128, the version-0
// objects at their largest). Up to the most documents that stay within it
// (worked out here object by object), accepted; one more refused; the file
// then reads with a valid tail. The documents past the first are listed
// through the writer's test seam, without their bytes.
TEST(MetadataWrite, TailCap) {
  const std::uint64_t most = most_documents();
  auto sw = make_sink_writer(level(0));
  ASSERT_TRUE(write_doc(*sw, document(8)).has_value());
  blfx::detail::writer_access::append_metadata_entries_for_testing(*sw, static_cast<std::size_t>(most - 2));
  const auto last = write_doc(*sw, document(8, 2));
  ASSERT_TRUE(last.has_value()) << "the last document within the cap: " << last.error().message;
  const std::uint64_t size = sw.state->size;
  const std::uint64_t count = sw->statistics().object_count;
  const auto over = write_doc(*sw, document(8, 3));
  ASSERT_FALSE(over.has_value()) << "a document past the cap was accepted";
  EXPECT_EQ(over.error().code, errc::invalid_argument);
  EXPECT_EQ(sw.state->size, size);
  EXPECT_EQ(sw->statistics().object_count, count);
  ASSERT_TRUE(sw->close().has_value());
  const bytes& file = sw.bytes();
  auto opened = blfx::reader::open(blfx::make_memory_source(file));
  ASSERT_TRUE(opened.has_value()) << opened.error().message;
  EXPECT_EQ(opened.value().info().tail, blfx::tail_status::valid);
  const closed_file c = read_closed(file);
  ASSERT_TRUE(c.problem.empty()) << c.problem;
  EXPECT_EQ(version_one_objects(c)[0].at20, most);
}

// The cap counts the version-0 index at its largest, whatever it holds
// when the document is written: the cap reached (documents written until
// one is refused) while the index is short, then 1,001,000 objects (the
// index grows to 1000 entries) -> the tail still reads valid.
TEST(MetadataWrite, TailCapCountsFullIndex) {
  const std::uint64_t most = most_documents();
  auto sw = make_sink_writer(level(0));
  ASSERT_TRUE(write_doc(*sw, document(8)).has_value());
  blfx::detail::writer_access::append_metadata_entries_for_testing(*sw, static_cast<std::size_t>(most - 3000));
  std::uint64_t listed = most - 2999;
  for (;;) {
    const auto r = write_doc(*sw, document(8, static_cast<std::uint32_t>(listed)));
    if (!r) {
      EXPECT_EQ(r.error().code, errc::invalid_argument);
      break;
    }
    ++listed;
    ASSERT_LT(listed, most + 5000) << "no document was refused";
  }
  const auto object = make_object(86, 32, 1);
  const auto view = blfx::object_view::from_bytes(object).value();
  for (int i = 0; i < 1001000; ++i) {
    ASSERT_TRUE(sw->write(view).has_value()) << i;
  }
  ASSERT_TRUE(sw->close().has_value());
  const bytes& file = sw.bytes();
  auto opened = blfx::reader::open(blfx::make_memory_source(file));
  ASSERT_TRUE(opened.has_value()) << opened.error().message;
  EXPECT_EQ(opened.value().info().tail, blfx::tail_status::valid);
  const closed_file c = read_closed(file);
  ASSERT_TRUE(c.problem.empty()) << c.problem;
  std::size_t v0 = 0;
  for (const framed& f : c.tail_objects.objects) {
    v0 += le(f.object, 22, 2) == 0 ? std::size_t{1} : std::size_t{0};
  }
  EXPECT_EQ(v0, 13u) << "the index did not grow to 1000 entries";
}

// An application-text object of source 2 written as an object is data, not
// a listed document (observed: the reference library lists only what its
// metadata call writes).
TEST(MetadataWrite, WrittenObjectsNotListed) {
  auto sw = make_sink_writer(level(0));
  auto text = make_object(65, 56, 1);
  for (std::size_t i = 32; i < 48; ++i) {
    text[i] = std::byte{0};
  }
  text[32] = std::byte{2};   // source: metadata
  text[36] = std::byte{8};   // 8 bytes from here on
  text[39] = std::byte{1};   // type 1
  text[40] = std::byte{8};   // 8 bytes
  ASSERT_TRUE(write_bytes(*sw, text).has_value());
  ASSERT_TRUE(sw->close().has_value());
  EXPECT_EQ(read_le(sw.bytes(), 0x20, 4), 1u);
  const closed_file c = read_closed(sw.bytes());
  ASSERT_TRUE(c.problem.empty()) << c.problem;
  const auto v1 = version_one_objects(c);
  ASSERT_EQ(v1.size(), 1u);
  EXPECT_EQ(v1[0].size, 60u);
  EXPECT_EQ(v1[0].at20, 0u);
}

// copy() writes a source's document chunks as plain objects: the copy's
// tail lists no document, and the chunks are in its data.
TEST(MetadataWrite, CopyRelistsNothing) {
  auto src = make_sink_writer(level(0));
  ASSERT_TRUE(write_bytes(*src, keyed(2, 1)).has_value());
  ASSERT_TRUE(write_doc(*src, document(5000)).has_value());
  ASSERT_TRUE(write_doc(*src, document(20, 2)).has_value());
  ASSERT_TRUE(src->close().has_value());
  auto opened = blfx::reader::open(blfx::make_memory_source(src.bytes()));
  ASSERT_TRUE(opened.has_value());
  auto dst = make_sink_writer(level(0));
  ASSERT_TRUE(blfx::copy(opened.value(), *dst).has_value());
  ASSERT_TRUE(dst->close().has_value());
  const closed_file a = read_closed(src.bytes());
  const closed_file b = read_closed(dst.bytes());
  ASSERT_TRUE(a.problem.empty()) << a.problem;
  ASSERT_TRUE(b.problem.empty()) << b.problem;
  ASSERT_EQ(b.data_objects.objects.size(), 5u);
  for (std::size_t i = 0; i < 5; ++i) {
    EXPECT_EQ(b.data_objects.objects[i].object, a.data_objects.objects[i].object) << i;
  }
  EXPECT_EQ(version_one_objects(a)[0].at20, 2u);
  const auto v1 = version_one_objects(b);
  ASSERT_EQ(v1.size(), 1u);
  EXPECT_EQ(v1[0].at20, 0u);
  EXPECT_EQ(v1[0].size, 60u);
}

// A document lying in memory the sink changes or frees when it is written
// to (a memory_sink's own bytes()): its chunks do not fit the room left,
// so a container ends while they are placed and the sink's vector moves to
// a new block, freeing the one the document lies in. The document is
// copied before anything is placed: the chunks hold its bytes as they were
// when the call began.
TEST(MetadataWrite, DocumentInTheSinksOwnBytes) {
  auto owned = std::make_unique<blfx::memory_sink>();
  blfx::memory_sink* const sink = owned.get();
  auto made = blfx::writer::create(std::move(owned), level(0));
  ASSERT_TRUE(made.has_value());
  blfx::writer& w = made.value();
  const bytes carrier = make_object(86, 100000, 7);
  ASSERT_TRUE(write_bytes(w, carrier).has_value());
  ASSERT_TRUE(write_bytes(w, make_object(86, 31072, 8)).has_value());  // the first container ends full
  ASSERT_TRUE(write_bytes(w, make_object(86, 120000, 9)).has_value());  // 11072 bytes of room left
  const bytes want(carrier.begin() + 1000, carrier.begin() + 21000);
  const std::vector<std::byte>& held = sink->bytes();
  const auto found = std::search(held.begin(), held.end(), want.begin(), want.end());
  ASSERT_TRUE(found != held.end()) << "the document is not in the sink's bytes";
  ASSERT_LT(held.capacity() - held.size(), std::size_t{131072}) << "the sink's vector would not move";
  const std::byte* const block = held.data();
  const auto r = w.write_metadata(std::span<const std::byte>{&*found, want.size()}, 1);
  ASSERT_TRUE(r.has_value()) << r.error().message;
  EXPECT_NE(sink->bytes().data(), block) << "the sink's vector did not move";
  ASSERT_TRUE(w.close().has_value());
  const closed_file c = read_closed(sink->bytes());
  ASSERT_TRUE(c.problem.empty()) << c.problem;
  bytes joined;
  for (const framed& f : c.data_objects.objects) {
    if (le(f.object, 12, 4) == 65) {
      joined.insert(joined.end(), f.object.begin() + 48, f.object.end());
    }
  }
  EXPECT_TRUE(joined == want) << "the document written differs from the bytes given";
}
