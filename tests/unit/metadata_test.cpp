// Enumerating metadata documents (blfx/metadata.hpp; docs/format-notes.md
// §15): the documents blfx's writer writes come back in the tail list's
// order with their bytes and types; the list's entries are followed as the
// reference library follows them (duplicates twice, an entry at any
// type-65 object of source 2, nothing for another object); chains of
// chunks joined by the observed rule, disagreements flagged; without a
// usable list, the leading run of type-65 objects of source 2; the
// callable's shapes; and the seek's key 0 for a document. Every expected
// value is worked out by hand from the observed layout. Public API only.
#include "blf_builder.hpp"
#include "metadata_file.hpp"
#include "tail_file.hpp"
#include "writer_helpers.hpp"

#include <blfx/error.hpp>
#include <blfx/io.hpp>
#include <blfx/metadata.hpp>
#include <blfx/object.hpp>
#include <blfx/objects/general.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>
#include <blfx/visit.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using blfx::metadata_document;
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
using blfx::test::metadata_file;
using blfx::test::object_run;

blfx::writer_options at_level(int level) {
  blfx::writer_options o;
  o.compression_level = level;
  return o;
}

// A file blfx's writer writes: `fill(writer)` then close().
template <class Fill>
byte_vector written(const blfx::writer_options& options, Fill&& fill) {
  auto s = blfx::test::make_sink_writer(options);
  fill(*s);
  auto closed = s->close();
  if (!closed) {
    throw std::runtime_error("close failed: " + closed.error().message);
  }
  return s.bytes();
}

void write_object(blfx::writer& w, const byte_vector& object) {
  auto r = blfx::test::write_bytes(w, object);
  if (!r) {
    throw std::runtime_error("write failed: " + r.error().message);
  }
}

void write_document(blfx::writer& w, const byte_vector& doc, std::uint8_t type) {
  auto r = w.write_metadata(std::span<const std::byte>{doc}, type);
  if (!r) {
    throw std::runtime_error("write_metadata failed: " + r.error().message);
  }
}

bool tail_lists_documents(const byte_vector& file) {
  auto r = blfx::reader::open(blfx::make_memory_source(file));
  return r && r.value().tail().metadata_index_decoded();
}

// [CAN][doc 23, type 1][doc 17, type 0x81][doc 5000, type 2][CAN], written
// by blfx at levels 0 and 6: the three documents in the order written, each
// with its bytes and type, none flagged.
TEST(MetadataEnum, WrittenDocuments) {
  const byte_vector d1 = doc_text(23, 1);
  const byte_vector d2 = doc_text(17, 2);
  const byte_vector d3 = doc_text(5000, 3);
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    const byte_vector file = written(at_level(level), [&](blfx::writer& w) {
      write_object(w, can_object(1000000));
      write_document(w, d1, 0x01);
      write_document(w, d2, 0x81);
      write_document(w, d3, 0x02);
      write_object(w, can_object(2000000, 4));
    });
    EXPECT_TRUE(tail_lists_documents(file));
    const enumerated e = enumerate(file);
    ASSERT_FALSE(e.failure) << describe(e);
    ASSERT_EQ(e.documents.size(), 3u) << describe(e);
    EXPECT_EQ(e.documents[0].data, d1);
    EXPECT_EQ(e.documents[0].type, 0x01);
    EXPECT_EQ(e.documents[1].data, d2);
    EXPECT_EQ(e.documents[1].type, 0x81);
    EXPECT_EQ(e.documents[2].data, d3);
    EXPECT_EQ(e.documents[2].type, 0x02);
    for (const auto& d : e.documents) {
      EXPECT_EQ(d.anomalies, object_flags::none);
    }
  }
}

// 125 and 5,000 documents (the split list: one version-1 object of 124
// entries, then objects of 125): every document, in order.
TEST(MetadataEnum, SplitForm) {
  for (const std::size_t count : {std::size_t{125}, std::size_t{5000}}) {
    SCOPED_TRACE(count);
    const byte_vector file = written(at_level(0), [&](blfx::writer& w) {
      for (std::size_t i = 0; i < count; ++i) {
        write_document(w, doc_text(8 + i % 11, static_cast<std::uint32_t>(i)), static_cast<std::uint8_t>(i & 0xFF));
      }
    });
    const enumerated e = enumerate(file);
    ASSERT_FALSE(e.failure) << describe(e);
    ASSERT_EQ(e.documents.size(), count);
    for (std::size_t i = 0; i < count; ++i) {
      ASSERT_EQ(e.documents[i].data, doc_text(8 + i % 11, static_cast<std::uint32_t>(i))) << i;
      ASSERT_EQ(e.documents[i].type, static_cast<std::uint8_t>(i & 0xFF)) << i;
    }
  }
}

// One stored container [doc X][CAN][a type-65 object of source 2 written as
// a plain object]; entries X, X, the CAN object, the plain object, and the
// container's offset + 8 (not a container): X twice and the plain object,
// as the reference library delivers them.
TEST(MetadataEnum, EntryTargets) {
  const byte_vector x = doc_text(30, 5);
  const byte_vector plain_text = doc_text(12, 6);
  object_run run;
  const std::size_t at_x = run.add_document(x, 0x03);
  const std::size_t at_can = run.add(can_object());
  const std::size_t at_plain = run.add(chunk(plain_text, 0x04, 12));
  metadata_file f;
  const std::uint64_t c = f.add(run.bytes());
  const std::vector<entry_place> entries{{c, static_cast<std::uint32_t>(at_x)},
                                         {c, static_cast<std::uint32_t>(at_x)},
                                         {c, static_cast<std::uint32_t>(at_can)},
                                         {c, static_cast<std::uint32_t>(at_plain)},
                                         {c + 8, 0}};
  f.close(entries);
  const enumerated e = enumerate(f.bytes());
  ASSERT_FALSE(e.failure) << describe(e);
  ASSERT_EQ(e.documents.size(), 3u) << describe(e);
  EXPECT_EQ(e.documents[0].data, x);
  EXPECT_EQ(e.documents[1].data, x);
  EXPECT_EQ(e.documents[2].data, plain_text);
  EXPECT_EQ(e.documents[2].type, 0x04);
}

// Chunks whose +36 or type bytes disagree are delivered as the reference
// library delivers them (the bytes joined by +40, the last chunk's type)
// and flagged malformed; an agreeing chain is not flagged.
TEST(MetadataEnum, ChainMismatchFlagged) {
  struct row {
    const char* name;
    std::vector<byte_vector> chunks;
    std::size_t length;
    std::uint8_t type;
    bool malformed;
  };
  const byte_vector a = doc_text(2048, 7);
  const byte_vector b = doc_text(952, 8);
  const byte_vector ten = doc_text(10, 9);
  chunk_fields first_short;
  first_short.info = 5u | (1u << 24);  // +36 says 5 bytes, +40 says 10
  std::vector<row> rows{
      {"agreeing", {chunk(a, 1, 3000), chunk(b, 1, 952)}, 3000, 1, false},
      {"+36 below +40", {chunk(ten, 1, 10, first_short)}, 10, 1, true},
      {"types differ", {chunk(a, 1, 3000), chunk(b, 2, 952)}, 3000, 2, true},
      {"later +36 off", {chunk(a, 1, 3000), chunk(b, 1, 900)}, 3000, 1, true},
      {"first +36 off", {chunk(a, 1, 3100), chunk(b, 1, 952)}, 3000, 1, true},
  };
  for (const row& r : rows) {
    SCOPED_TRACE(r.name);
    object_run run;
    const std::size_t at = run.add(r.chunks[0]);
    for (std::size_t i = 1; i < r.chunks.size(); ++i) {
      run.add(r.chunks[i]);
    }
    metadata_file f;
    const std::uint64_t c = f.add(run.bytes());
    f.close(std::vector<entry_place>{{c, static_cast<std::uint32_t>(at)}});
    const enumerated e = enumerate(f.bytes());
    ASSERT_FALSE(e.failure) << describe(e);
    ASSERT_EQ(e.documents.size(), 1u) << describe(e);
    EXPECT_EQ(e.documents[0].data.size(), r.length);
    EXPECT_EQ(e.documents[0].type, r.type);
    EXPECT_EQ(e.documents[0].anomalies, r.malformed ? object_flags::malformed : object_flags::none);
  }
}

// A chunk whose +36 (50) exceeds its +40 (1), followed by a document of 40
// bytes of type 2: the chain takes that document as its next chunk (41
// bytes, type 2, flagged), and the document's own entry delivers it again.
TEST(MetadataEnum, ChainSwallowsNextDocument) {
  const byte_vector one = doc_text(1, 10);
  const byte_vector forty = doc_text(40, 11);
  object_run run;
  const std::size_t at1 = run.add(chunk(one, 1, 50));
  const std::size_t at2 = run.add(chunk(forty, 2, 40));
  metadata_file f;
  const std::uint64_t c = f.add(run.bytes());
  f.close(std::vector<entry_place>{{c, static_cast<std::uint32_t>(at1)}, {c, static_cast<std::uint32_t>(at2)}});
  const enumerated e = enumerate(f.bytes());
  ASSERT_FALSE(e.failure) << describe(e);
  ASSERT_EQ(e.documents.size(), 2u) << describe(e);
  byte_vector joined = one;
  joined.insert(joined.end(), forty.begin(), forty.end());
  EXPECT_EQ(e.documents[0].data, joined);
  EXPECT_EQ(e.documents[0].type, 2);
  EXPECT_EQ(e.documents[0].anomalies, object_flags::malformed);
  EXPECT_EQ(e.documents[1].data, forty);
  EXPECT_EQ(e.documents[1].type, 2);
  EXPECT_EQ(e.documents[1].anomalies, object_flags::none);
}

// The leading run (no usable list): from the data region's first object,
// type-65 objects of source 2 delivered, of another source passed over,
// stopping at the first object of another type.
TEST(MetadataEnum, LeadingRun) {
  const byte_vector t2 = doc_text(14, 12);
  const byte_vector t0 = doc_text(16, 13);
  const byte_vector t2b = doc_text(18, 14);
  chunk_fields source0;
  source0.source = 0;
  const byte_vector app2 = chunk(t2, 1, 14);
  const byte_vector app0 = chunk(t0, 1, 16, source0);
  const byte_vector app2b = chunk(t2b, 3, 18);

  // How the file ends: no tail, a tail cut (0x48..0x57 zeroed), a list with
  // no entry, a version field of 4010599. Every file goes on with a CAN
  // object and a document D in a container of their own; with a cut tail
  // and a version field of 4010599, the tail lists D (a list that must not
  // be followed: D is never delivered).
  enum class ending { no_tail, cut_tail, empty_list, old_version };
  const auto make = [&](const std::vector<byte_vector>& objects, ending how) {
    object_run run;
    for (const byte_vector& o : objects) {
      run.add(o);
    }
    object_run after;
    after.add(can_object(5000000, 9));
    const std::size_t at_d = after.add_document(doc_text(33, 19), 7);
    metadata_file f;
    f.add(run.bytes());
    const std::uint64_t c = f.add(after.bytes());
    if (how == ending::cut_tail || how == ending::old_version) {
      f.close(std::vector<entry_place>{{c, static_cast<std::uint32_t>(at_d)}});
    } else if (how == ending::empty_list) {
      f.close(std::vector<entry_place>{});
    }
    byte_vector file = f.bytes();
    if (how == ending::cut_tail) {
      std::fill(file.begin() + 0x48, file.begin() + 0x58, std::byte{0});
    }
    if (how == ending::old_version) {
      blfx::test::put_le(file, 8, 4010599, 4);
    }
    return file;
  };
  for (const ending how : {ending::no_tail, ending::cut_tail, ending::empty_list, ending::old_version}) {
    SCOPED_TRACE(static_cast<int>(how));
    {
      const enumerated e = enumerate(make({app2, app0, app2b, can_object()}, how));
      ASSERT_FALSE(e.failure) << describe(e);
      ASSERT_EQ(e.documents.size(), 2u) << describe(e);
      EXPECT_EQ(e.documents[0].data, t2);
      EXPECT_EQ(e.documents[1].data, t2b);
      EXPECT_EQ(e.documents[1].type, 3);
    }
    {
      const enumerated e = enumerate(make({app2, app2b}, how));
      ASSERT_FALSE(e.failure) << describe(e);
      EXPECT_EQ(e.documents.size(), 2u) << describe(e);
    }
    {
      const enumerated e = enumerate(make({can_object(), app2, app2b}, how));
      ASSERT_FALSE(e.failure) << describe(e);
      EXPECT_EQ(e.documents.size(), 0u) << describe(e);
    }
    {
      const enumerated e = enumerate(make({app2, can_object(), app2b}, how));
      ASSERT_FALSE(e.failure) << describe(e);
      ASSERT_EQ(e.documents.size(), 1u) << describe(e);
      EXPECT_EQ(e.documents[0].data, t2);
    }
  }

  // A file as blfx 0.2 wrote it (no tail: here a version field below
  // 4010600) starting with app_text objects of source 2 written through
  // write(): enumerated as the reference library would.
  {
    blfx::writer_options o;
    o.version_field = 4010599;
    const byte_vector file = written(o, [&](blfx::writer& w) {
      write_object(w, app2);
      write_object(w, app2b);
      write_object(w, can_object());
    });
    const enumerated e = enumerate(file);
    ASSERT_FALSE(e.failure) << describe(e);
    ASSERT_EQ(e.documents.size(), 2u) << describe(e);
    EXPECT_EQ(e.documents[0].data, t2);
    EXPECT_EQ(e.documents[1].data, t2b);
  }

  // With an entry, the leading run is not delivered: [app2][CAN][doc] with
  // one entry naming the document gives the document only.
  {
    const byte_vector doc = doc_text(21, 15);
    object_run run;
    run.add(app2);
    run.add(can_object());
    const std::size_t at = run.add_document(doc, 5);
    metadata_file f;
    const std::uint64_t c = f.add(run.bytes());
    f.close(std::vector<entry_place>{{c, static_cast<std::uint32_t>(at)}});
    const enumerated e = enumerate(f.bytes());
    ASSERT_FALSE(e.failure) << describe(e);
    ASSERT_EQ(e.documents.size(), 1u) << describe(e);
    EXPECT_EQ(e.documents[0].data, doc);
  }
}

bool count_function(const metadata_document&) { return true; }

// The callable's shapes: a const lvalue callable, a mutable lambda, a
// function pointer lvalue and a function name; false stops the
// enumeration (a success); an exception propagates; the callable may read
// the same file with its own reader; the documents remain type-65 objects
// to next() and decode<app_text>(); comment attributes are not documents.
TEST(MetadataEnum, CallableShapes) {
  const byte_vector d1 = doc_text(20, 16);
  const byte_vector d2 = doc_text(25, 17);
  const byte_vector file = written(at_level(0), [&](blfx::writer& w) {
    write_document(w, d1, 1);
    write_document(w, d2, 2);
  });
  auto source = blfx::make_memory_source(file);

  struct counter {
    int* n;
    bool operator()(const metadata_document&) const {
      ++*n;
      return true;
    }
  };
  int n = 0;
  const counter c{&n};
  ASSERT_TRUE(blfx::for_each_metadata(*source, c));
  EXPECT_EQ(n, 2);

  int m = 0;
  ASSERT_TRUE(blfx::for_each_metadata(*source, [m](const metadata_document&) mutable {
    ++m;
    return m < 100;
  }));

  bool (*pointer)(const metadata_document&) = &count_function;
  ASSERT_TRUE(blfx::for_each_metadata(*source, pointer));
  ASSERT_TRUE(blfx::for_each_metadata(*source, count_function));

  int seen = 0;
  ASSERT_TRUE(blfx::for_each_metadata(*source, [&](const metadata_document&) {
    ++seen;
    return false;
  }));
  EXPECT_EQ(seen, 1);

  EXPECT_THROW((void)blfx::for_each_metadata(*source,
                                             [](const metadata_document&) -> bool { throw std::runtime_error("x"); }),
               std::runtime_error);

  // The callable reads the same file with its own reader.
  int inner_objects = 0;
  ASSERT_TRUE(blfx::for_each_metadata(*source, [&](const metadata_document&) {
    auto r = blfx::reader::open(blfx::make_memory_source(file));
    if (r) {
      while (auto v = r.value().next()) {
        if (!v.value()) {
          break;
        }
        ++inner_objects;
      }
    }
    return true;
  }));
  EXPECT_EQ(inner_objects, 4);

  // The documents are type-65 objects of source 2 to the reader.
  auto r = blfx::reader::open(blfx::make_memory_source(file));
  ASSERT_TRUE(r);
  int texts = 0;
  while (true) {
    auto v = r.value().next();
    ASSERT_TRUE(v);
    if (!v.value()) {
      break;
    }
    auto t = blfx::decode<blfx::app_text>(*v.value());
    ASSERT_TRUE(t);
    EXPECT_EQ(t.value().source, std::optional<std::uint32_t>{2});
    ++texts;
  }
  EXPECT_EQ(texts, 2);

  // The path overload: the same documents from a file on disk; a missing
  // file is an error.
  {
    std::random_device rd;
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / ("blfx_metadata_test_" + std::to_string(rd()) + "_" + std::to_string(rd()));
    std::filesystem::create_directories(dir);
    const std::filesystem::path path = dir / "documents.blf";
    {
      std::ofstream out(path, std::ios::binary);
      out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
    }
    std::vector<byte_vector> got;
    const auto from_path = blfx::for_each_metadata(path, [&](const metadata_document& d) {
      got.emplace_back(d.data.begin(), d.data.end());
      return true;
    });
    EXPECT_TRUE(from_path);
    EXPECT_EQ(got, (std::vector<byte_vector>{d1, d2}));
    EXPECT_FALSE(blfx::for_each_metadata(dir / "missing.blf", count_function));
    std::error_code ignored;
    std::filesystem::remove_all(dir, ignored);
  }

  // A file whose final region holds comment attributes (not documents) and
  // no list: no document.
  blfx::test::tail_file tf;
  const blfx::test::enumerated e = enumerate(tf.builder.bytes());
  ASSERT_FALSE(e.failure) << describe(e);
  EXPECT_EQ(e.documents.size(), 0u);
}

// A document is an object with seek key 0 (its flags and timestamp are 0):
// [CAN 1 ms][doc][CAN 3 ms]: seek_time(0) lands on the first CAN object,
// seek_time(2 ms) on the 3 ms one; [doc][CAN 1 ms]: seek_time(0) lands on
// the document.
TEST(MetadataEnum, SeekKeyZero) {
  const byte_vector doc = doc_text(19, 18);
  const auto land = [](const byte_vector& file, std::uint64_t ns) {
    auto r = blfx::reader::open(blfx::make_memory_source(file));
    if (!r) {
      return std::uint32_t{0xFFFFFFFF};
    }
    auto found = r.value().seek_time(ns);
    if (!found || !found.value()) {
      return std::uint32_t{0xFFFFFFFE};
    }
    auto v = r.value().next();
    if (!v || !v.value()) {
      return std::uint32_t{0xFFFFFFFD};
    }
    return v.value()->type();
  };
  const byte_vector a = written(at_level(0), [&](blfx::writer& w) {
    write_object(w, can_object(1000000));
    write_document(w, doc, 1);
    write_object(w, can_object(3000000, 4));
  });
  EXPECT_EQ(land(a, 0), 86u);
  EXPECT_EQ(land(a, 2000000), 86u);
  auto r = blfx::reader::open(blfx::make_memory_source(a));
  ASSERT_TRUE(r);
  ASSERT_TRUE(r.value().seek_time(2000000));
  auto v = r.value().next();
  ASSERT_TRUE(v && v.value());
  EXPECT_EQ(v.value()->header().timestamp, 3000000u);

  const byte_vector b = written(at_level(0), [&](blfx::writer& w) {
    write_document(w, doc, 1);
    write_object(w, can_object(1000000));
  });
  EXPECT_EQ(land(b, 0), 65u);
}

}  // namespace
