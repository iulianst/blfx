// The object stream: objects framed across container payloads and their
// inner padding (docs/format-notes.md §4, §6, §7). Files come from the
// test-side hand assembler; expected bytes are the objects the test built.
// The padded type list is written here by hand, independently of the
// type table (src/types/type_table.cpp) that inner padding reads.
#include "blf_builder.hpp"
#include "object_read.hpp"

#include "format/inner_padding.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace {

using blfx::errc;
using blfx::object_flags;
using blfx::test::append;
using blfx::test::blf_builder;
using blfx::test::container_options;
using blfx::test::make_object;
using blfx::test::read_all;

// The padded types (osz mod 4 pad bytes after the object): the observed
// list, docs/format-notes.md §7.
const std::vector<std::uint32_t> padded = {6,  7,  8,  9,  32, 33, 65, 69, 71, 72, 76, 77, 78,
                                           79, 80, 81, 83, 84, 85, 90, 92, 93, 96, 97, 102};

bool listed_padded(std::uint32_t type) { return std::find(padded.begin(), padded.end(), type) != padded.end(); }

std::vector<std::byte> one_container(const std::vector<std::byte>& stream, int level = 0) {
  blf_builder b;
  container_options o;
  o.level = level;
  b.container(stream, o);
  return b.bytes();
}

// A CAN message (type 86, 56 bytes) as the object after the one under test.
std::vector<std::byte> can(std::uint32_t seed = 9) { return make_object(86, 56, seed); }

// An object of `type` carrying the header its type's objects carry
// (docs/format-notes.md §9, written here by hand): version 2 for the MOST
// types 33 to 39, 67 to 70, 76 to 85 and 95, version 3 for 128, else 1; so
// the reader has no header_mismatch to flag.
std::vector<std::byte> typed_header_object(std::uint32_t type, std::uint32_t size, std::uint32_t seed) {
  blfx::test::object_options o;
  if ((type >= 33 && type <= 39) || (type >= 67 && type <= 70) || (type >= 76 && type <= 85) || type == 95) {
    o.header_version = 2;
    o.header_size = 40;
  } else if (type == 128) {
    o.header_version = 3;
  }
  return make_object(type, size, seed, o);
}

}  // namespace

// One object of 300067 bytes (type 72, padded: 3 pad bytes, 300070 bytes in
// the stream) split 131072 + 131072 + 37926 over three containers, stored
// and compressed: read whole, byte for byte.
TEST(ObjectStream, SplitAcrossThreeContainers) {
  const auto big = make_object(72, 300067, 3);
  std::vector<std::byte> stream;
  append(stream, big, 3);
  ASSERT_EQ(stream.size(), 300070u);
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    blf_builder b;
    container_options o;
    o.level = level;
    const auto offsets = b.split(stream, {131072, 131072}, o);
    ASSERT_EQ(offsets.size(), 3u);
    const auto out = read_all(b.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.events.size(), 1u);
    ASSERT_FALSE(out.events[0].is_error);
    EXPECT_EQ(out.events[0].type, 72u);
    EXPECT_TRUE(out.events[0].bytes == big);
    EXPECT_EQ(out.events[0].flags, object_flags::none);
  }
}

// Objects whose headers and bodies cross container boundaries at every
// byte: each byte of the stream in its own container, with empty containers
// between them.
TEST(ObjectStream, OneByteContainers) {
  const auto a = make_object(86, 56, 1);
  const auto b71 = make_object(71, 69, 2);  // padded: 1 pad byte
  const auto c = make_object(300, 33, 3);   // unpadded
  std::vector<std::byte> stream;
  append(stream, a);
  append(stream, b71, 1);
  append(stream, c);
  blf_builder b;
  for (std::size_t i = 0; i < stream.size(); ++i) {
    b.container(std::span<const std::byte>{&stream[i], 1});
    if (i % 5 == 0) {
      b.container({});
    }
  }
  const auto out = read_all(b.bytes());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 3u);
  EXPECT_TRUE(out.events[0].bytes == a);
  EXPECT_TRUE(out.events[1].bytes == b71);
  EXPECT_TRUE(out.events[2].bytes == c);
  for (const auto& e : out.events) {
    EXPECT_EQ(e.flags, object_flags::none);
  }
}

// Type 10 and type 115 objects inside the stream are returned as objects
// and reading goes on after them (type 115 is unpadded at osz 57).
TEST(ObjectStream, Type10And115InStream) {
  const auto a = can(1);
  const auto t10 = make_object(10, 48, 2);
  const auto t115 = make_object(115, 57, 3);
  const auto d = can(4);
  std::vector<std::byte> stream;
  append(stream, a);
  append(stream, t10);
  append(stream, t115);
  append(stream, d);
  const auto out = read_all(one_container(stream));
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 4u);
  ASSERT_EQ(out.objects(), 4u);
  EXPECT_EQ(out.events[1].type, 10u);
  EXPECT_TRUE(out.events[1].bytes == t10);
  EXPECT_EQ(out.events[2].type, 115u);
  EXPECT_TRUE(out.events[2].bytes == t115);
  EXPECT_TRUE(out.events[3].bytes == d);
}

// A stored container whose declared length (+24) differs from its stored
// bytes: every object that starts in it is flagged, and an object that
// starts in another container is not, whichever way an object crosses
// between them.
TEST(ObjectStream, StoredLengthMismatchFlagsObjects) {
  const auto a = can(1);
  const auto b86 = can(2);
  const auto c = can(3);
  std::vector<std::byte> stream;
  append(stream, a);
  append(stream, b86);
  append(stream, c);
  container_options bad;
  bad.declared_length = 12345;
  // a and the first 20 bytes of b in the mismatched container, the rest of
  // b and c in a good one: a and b flagged, c not.
  {
    blf_builder f;
    f.container(std::span<const std::byte>{stream.data(), 76}, bad);
    f.container(std::span<const std::byte>{stream.data() + 76, stream.size() - 76});
    const auto out = read_all(f.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.objects(), 3u);
    EXPECT_EQ(out.events[0].flags, object_flags::container_length_mismatch);
    EXPECT_EQ(out.events[1].flags, object_flags::container_length_mismatch);
    EXPECT_EQ(out.events[2].flags, object_flags::none);
    EXPECT_TRUE(out.events[1].bytes == b86);
  }
  // The reverse: a and the first 7 bytes of b's header in a good container,
  // the rest in the mismatched one: only c is flagged.
  {
    blf_builder f;
    f.container(std::span<const std::byte>{stream.data(), 63});
    f.container(std::span<const std::byte>{stream.data() + 63, stream.size() - 63}, bad);
    const auto out = read_all(f.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.objects(), 3u);
    EXPECT_EQ(out.events[0].flags, object_flags::none);
    EXPECT_EQ(out.events[1].flags, object_flags::none);
    EXPECT_EQ(out.events[2].flags, object_flags::container_length_mismatch);
    EXPECT_TRUE(out.events[1].bytes == b86);
  }
}

// The pad rule as a function, against the hand-written list.
TEST(InnerPadding, PadFunctionMatchesList) {
  for (std::uint32_t type = 0; type < 400; ++type) {
    SCOPED_TRACE(type);
    EXPECT_EQ(blfx::detail::is_padded_type(type), listed_padded(type));
    for (std::uint32_t osz : {52u, 53u, 54u, 55u}) {
      EXPECT_EQ(blfx::detail::inner_pad(type, osz), listed_padded(type) ? osz % 4 : 0u);
    }
  }
  EXPECT_FALSE(blfx::detail::is_padded_type(0xFFFFFFFFu));
}

// Every padded type at osz residues 1 to 3, followed by its pad and a CAN
// message: both read, no anomaly.
TEST(InnerPadding, EachPaddedTypeResidues) {
  for (const std::uint32_t type : padded) {
    for (std::uint32_t r = 1; r <= 3; ++r) {
      SCOPED_TRACE(testing::Message() << "type " << type << " residue " << r);
      const auto obj = typed_header_object(type, 48 + r, type);
      const auto next = can();
      std::vector<std::byte> stream;
      append(stream, obj, r);
      append(stream, next);
      const auto out = read_all(one_container(stream));
      ASSERT_TRUE(out.ended);
      ASSERT_EQ(out.events.size(), 2u);
      ASSERT_EQ(out.objects(), 2u);
      EXPECT_TRUE(out.events[0].bytes == obj);
      EXPECT_EQ(out.events[0].flags, object_flags::none);
      EXPECT_TRUE(out.events[1].bytes == next);
    }
  }
}

// Unpadded types at odd sizes, followed directly by a CAN message: both
// read, no anomaly.
TEST(InnerPadding, UnpaddedTypes) {
  std::vector<std::uint32_t> types = {118, 119, 120, 121, 122, 123, 128, 115, 82, 10, 0, 200, 300, 65535};
  // Fixed-size types of the published documents (CAN_and_General).
  for (const std::uint32_t t : {1u, 2u, 3u, 4u, 5u, 31u, 44u, 73u, 86u, 101u, 104u}) {
    types.push_back(t);
  }
  // No-layout and undocumented types other than 90.
  for (const std::uint32_t t : {26u, 27u, 28u, 29u, 30u, 45u, 51u, 52u, 53u, 55u, 56u, 91u, 99u, 100u, 108u, 116u,
                                124u, 130u, 131u, 132u}) {
    types.push_back(t);
  }
  for (const std::uint32_t type : types) {
    ASSERT_FALSE(listed_padded(type));
    for (const std::uint32_t osz : {57u, 49u, 50u, 51u}) {
      SCOPED_TRACE(testing::Message() << "type " << type << " osz " << osz);
      const auto obj = typed_header_object(type, osz, type + 1);
      const auto next = can();
      std::vector<std::byte> stream;
      append(stream, obj);
      append(stream, next);
      const auto out = read_all(one_container(stream));
      ASSERT_TRUE(out.ended);
      ASSERT_EQ(out.objects(), 2u);
      ASSERT_EQ(out.events.size(), 2u);
      EXPECT_TRUE(out.events[0].bytes == obj);
      EXPECT_EQ(out.events[0].flags, object_flags::none);
      EXPECT_TRUE(out.events[1].bytes == next);
    }
  }
}

// The observed examples: type 71 osz 69 -> 1 pad byte, type 120 osz 69 ->
// none, type 8 osz 55 -> 3, type 90 osz 69 -> 1, types 124 and 130 osz 55
// -> none, type 115 osz 57 -> none.
TEST(InnerPadding, ObservedExamples) {
  struct example {
    std::uint32_t type, osz;
    std::size_t pad;
  };
  for (const example& x : {example{71, 69, 1}, example{120, 69, 0}, example{8, 55, 3}, example{90, 69, 1},
                           example{124, 55, 0}, example{130, 55, 0}, example{115, 57, 0}}) {
    SCOPED_TRACE(testing::Message() << "type " << x.type);
    const auto obj = make_object(x.type, x.osz, 7);
    std::vector<std::byte> stream;
    append(stream, obj, x.pad);
    append(stream, can());
    const auto out = read_all(one_container(stream, 6));
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.events.size(), 2u);
    ASSERT_EQ(out.objects(), 2u);
    EXPECT_EQ(out.events[0].flags, object_flags::none);
  }
}

// The read tolerance: a pad where the type has none, or no pad where it has
// one, with zero bytes skipped, still reads the next object, and the object
// whose padding is off carries padding_anomaly.
TEST(InnerPadding, ToleranceFlagsAnomaly) {
  // An unknown type written as if padded: osz 49, 3 zero bytes.
  {
    const auto obj = make_object(300, 49, 1);
    std::vector<std::byte> stream;
    append(stream, obj, 3);
    append(stream, can());
    const auto out = read_all(one_container(stream));
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.events.size(), 2u);
    ASSERT_EQ(out.objects(), 2u);
    EXPECT_EQ(out.events[0].flags, object_flags::padding_anomaly);
    EXPECT_EQ(out.events[1].flags, object_flags::none);
  }
  // A padded type without its pad byte.
  {
    const auto obj = make_object(71, 69, 2);
    std::vector<std::byte> stream;
    append(stream, obj);
    append(stream, can());
    const auto out = read_all(one_container(stream));
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.objects(), 2u);
    EXPECT_EQ(out.events[0].flags, object_flags::padding_anomaly);
    EXPECT_EQ(out.events[1].flags, object_flags::none);
  }
  // The irregular bytes in the next container: the object ends its
  // container, its 2 extra zero bytes start the next one.
  {
    const auto obj = make_object(300, 50, 3);
    std::vector<std::byte> tail;
    tail.assign(2, std::byte{0});
    const auto next = can();
    tail.insert(tail.end(), next.begin(), next.end());
    blf_builder b;
    b.container(obj);
    b.container(tail);
    const auto out = read_all(b.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.objects(), 2u);
    EXPECT_TRUE(out.events[0].bytes == obj);
    EXPECT_EQ(out.events[0].flags, object_flags::padding_anomaly);
    EXPECT_TRUE(out.events[1].bytes == next);
  }
}

// The tolerance skips only zero bytes: a non-zero byte where no pad belongs
// is a damaged stream.
TEST(InnerPadding, ToleranceNeedsZeroBytes) {
  const auto obj = make_object(300, 49, 1);
  std::vector<std::byte> stream;
  append(stream, obj, 1, std::byte{0x11});
  append(stream, can());
  const auto out = read_all(one_container(stream));
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 2u);
  EXPECT_FALSE(out.events[0].is_error);
  ASSERT_TRUE(out.events[1].is_error);
  EXPECT_EQ(out.events[1].error.code, errc::corrupt_object);
  EXPECT_EQ(out.events[1].error.stream_offset, 49u);
}

// An object that ends fewer than 7 bytes before the end of its container's
// payload, with another container after it: looking at the bytes after it
// loads that container into the same payload buffer (its payload is no
// longer), so the object is copied out first. Each object of two one-object
// containers, stored and compressed, is read as it was written.
TEST(ObjectStream, ObjectEndingItsPayloadIsCopiedOut) {
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    const auto first = make_object(86, 56, 1);
    const auto second = make_object(86, 56, 2);
    blf_builder b;
    container_options o;
    o.level = level;
    b.container(first, o);
    b.container(second, o);
    const auto out = read_all(b.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.events.size(), 2u);
    EXPECT_TRUE(out.events[0].bytes == first);
    EXPECT_TRUE(out.events[1].bytes == second);
  }
}

// peek() copies an object's base header (16 bytes, at the frame position,
// after its predecessor's pad) and its common header (up to 40 bytes) out
// of the bytes held, which may lie in the carry, in the current payload or
// across both. A stream of objects of 16 to 69 bytes, padded and unpadded,
// header versions 1 and 2 (CAN_and_General §3.1.3 to §3.1.5; padding
// docs/format-notes.md §7), is split into containers of every size from 1
// to 100 bytes, each followed by an empty container on alternate runs: each
// object peeked gives the header the test wrote, and the same header and
// bytes as next() then gives for it, or is passed over by skip().
TEST(ObjectStream, PeekedHeadersAtEveryContainerSplit) {
  struct built {
    std::vector<std::byte> bytes;
    std::uint32_t type;
    std::size_t pad;
    blfx::test::object_options options;
  };
  std::vector<built> objects;
  const auto add = [&](std::uint32_t type, std::uint32_t size, std::size_t pad, std::uint16_t version,
                       std::uint64_t timestamp) {
    blfx::test::object_options o;
    o.header_version = version;
    o.header_size = version == 2 ? 40 : 32;
    o.flags = 1 + static_cast<std::uint32_t>(objects.size());
    o.object_version = static_cast<std::uint16_t>(7 + objects.size());
    o.timestamp = timestamp;
    o.original_timestamp = timestamp + 5;
    objects.push_back({make_object(type, size, static_cast<std::uint32_t>(objects.size()) + 1, o), type, pad, o});
  };
  add(86, 56, 0, 1, 0x0102030405060708u);
  add(71, 69, 1, 1, 0x1112131415161718u);  // padded: 69 % 4 = 1 pad byte
  add(300, 33, 0, 1, 0x2122232425262728u);
  add(77, 48, 0, 2, 0x3132333435363738u);  // version 2: a 40-byte header
  add(300, 16, 0, 1, 0);                   // a base header only
  add(300, 20, 0, 1, 0);
  add(72, 34, 2, 1, 0x4142434445464748u);  // padded: 2 pad bytes
  add(77, 36, 0, 2, 0x5152535455565758u);  // version 2 cut at 36: no original timestamp
  add(86, 56, 0, 1, 0x6162636465666768u);
  std::vector<std::byte> stream;
  for (const built& o : objects) {
    append(stream, o.bytes, o.pad);
  }

  for (std::size_t piece = 1; piece <= 100; ++piece) {
    for (const bool empties : {false, true}) {
      SCOPED_TRACE(::testing::Message() << "piece " << piece << (empties ? " with empty containers" : ""));
      blf_builder b;
      for (std::size_t at = 0; at < stream.size(); at += piece) {
        b.container(std::span<const std::byte>{stream}.subspan(at, std::min(piece, stream.size() - at)));
        if (empties) {
          b.container({});
        }
      }
      auto opened = blfx::reader::open(blfx::make_memory_source(b.bytes()));
      ASSERT_TRUE(opened);
      blfx::reader& r = opened.value();
      for (std::size_t i = 0; i < objects.size(); ++i) {
        SCOPED_TRACE(i);
        const built& o = objects[i];
        const auto size = static_cast<std::uint32_t>(o.bytes.size());
        auto peeked = r.peek();
        ASSERT_TRUE(peeked);
        ASSERT_TRUE(peeked.value().has_value());
        const blfx::object_header h = *peeked.value();
        EXPECT_EQ(h.signature, 0x4A424F4Cu);
        EXPECT_EQ(h.header_size, o.options.header_size);
        EXPECT_EQ(h.header_version, o.options.header_version);
        EXPECT_EQ(h.object_size, size);
        EXPECT_EQ(h.object_type_raw, o.type);
        if (size >= 32) {
          EXPECT_EQ(h.flags, o.options.flags);
          EXPECT_EQ(h.object_version, o.options.object_version);
          EXPECT_EQ(h.timestamp, o.options.timestamp);
        } else {
          EXPECT_EQ(h.flags, 0u);
          EXPECT_EQ(h.timestamp, 0u);
        }
        if (o.options.header_version == 2 && size >= 40) {
          EXPECT_EQ(h.original_timestamp, o.options.original_timestamp);
        } else {
          EXPECT_FALSE(h.original_timestamp.has_value());
        }
        if (i % 3 == 2) {
          auto skipped = r.skip();
          ASSERT_TRUE(skipped);
          EXPECT_TRUE(skipped.value());
          continue;
        }
        auto next = r.next();
        ASSERT_TRUE(next);
        ASSERT_TRUE(next.value().has_value());
        const blfx::object_view& v = *next.value();
        EXPECT_TRUE(std::equal(v.bytes().begin(), v.bytes().end(), o.bytes.begin(), o.bytes.end()));
        const blfx::object_header& n = v.header();
        EXPECT_EQ(n.signature, h.signature);
        EXPECT_EQ(n.header_size, h.header_size);
        EXPECT_EQ(n.header_version, h.header_version);
        EXPECT_EQ(n.object_size, h.object_size);
        EXPECT_EQ(n.object_type_raw, h.object_type_raw);
        EXPECT_EQ(n.flags, h.flags);
        EXPECT_EQ(n.client_index_or_static_size, h.client_index_or_static_size);
        EXPECT_EQ(n.timestamp_status, h.timestamp_status);
        EXPECT_EQ(n.object_version, h.object_version);
        EXPECT_EQ(n.timestamp, h.timestamp);
        EXPECT_EQ(n.original_timestamp, h.original_timestamp);
      }
      auto end = r.peek();
      ASSERT_TRUE(end);
      EXPECT_FALSE(end.value().has_value());
    }
  }
}

// Empty containers in the stream: a zero-length stored container and a
// zero-length compressed one (a valid zlib stream of no bytes, method 2;
// docs/format-notes.md §4) hold no stream bytes, so an object around them
// is framed and read as without them. They lie between two objects, and
// inside an object's signature (the carry spans them) at the frame
// position, at a padding position after an unpadded object followed by
// two zero bytes (§7), and at a recovery search position after a damaged
// object (§5).
TEST(ObjectStream, EmptyContainersInsideAndBetweenObjects) {
  blfx::test::object_options bad;
  bad.signature = "LOBX";
  struct layout {
    const char* name;
    std::vector<std::byte> stream;
    std::size_t cut;  // where the empty containers go
    bool recover;
  };
  std::vector<layout> layouts;
  {
    std::vector<std::byte> s;
    append(s, can(1));
    append(s, can(2));
    append(s, can(3));
    layouts.push_back({"between", s, 56, false});
    layouts.push_back({"frame position", s, 58, false});
  }
  {
    std::vector<std::byte> s;
    append(s, make_object(300, 49, 1), 2);
    append(s, can(2));
    append(s, can(3));
    layouts.push_back({"padding position", s, 53, false});
  }
  {
    std::vector<std::byte> s;
    append(s, can(1));
    append(s, make_object(86, 56, 2, bad));
    append(s, can(3));
    append(s, can(4));
    layouts.push_back({"recovery search position", s, 114, true});
  }
  for (const layout& l : layouts) {
    blfx::reader_options o;
    if (l.recover) {
      o.recovery = blfx::recovery_mode::recover;
    }
    const auto whole = read_all(one_container(l.stream), o);
    ASSERT_TRUE(whole.ended);
    ASSERT_GE(whole.objects(), 3u);
    if (l.recover) {
      // The damaged object at 56 (after the first, 56 bytes) is reported
      // once, then the search finds the next object.
      ASSERT_EQ(whole.events.size(), 4u);
      ASSERT_TRUE(whole.events[1].is_error);
      EXPECT_EQ(whole.events[1].error.code, errc::corrupt_object);
      EXPECT_EQ(whole.events[1].error.stream_offset, 56u);
    }
    for (const std::vector<int>& empties : std::vector<std::vector<int>>{{0}, {6}, {0, 6, 0}}) {
      SCOPED_TRACE(::testing::Message() << l.name << ", " << empties.size() << " empty containers, first level "
                                        << empties.front());
      blf_builder b;
      const std::span<const std::byte> s{l.stream};
      b.container(s.first(l.cut));
      for (const int level : empties) {
        container_options e;
        e.level = level;
        b.container({}, e);
      }
      b.container(s.subspan(l.cut));
      const auto out = read_all(b.bytes(), o);
      ASSERT_TRUE(out.ended);
      ASSERT_EQ(out.events.size(), whole.events.size());
      for (std::size_t i = 0; i < out.events.size(); ++i) {
        SCOPED_TRACE(i);
        EXPECT_EQ(out.events[i].is_error, whole.events[i].is_error);
        EXPECT_EQ(out.events[i].error.code, whole.events[i].error.code);
        EXPECT_EQ(out.events[i].error.stream_offset, whole.events[i].error.stream_offset);
        EXPECT_EQ(out.events[i].type, whole.events[i].type);
        EXPECT_EQ(out.events[i].flags, whole.events[i].flags);
        EXPECT_TRUE(out.events[i].bytes == whole.events[i].bytes);
      }
    }
  }
}
