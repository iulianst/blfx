// The object stream: objects framed across container payloads and their
// inner padding (docs/format-notes.md §4, §6, §7). Files come from the
// test-side hand assembler; expected bytes are the objects the test built.
// The padded type list is written here by hand, independently of the
// type table (src/types/type_table.cpp) that inner padding reads.
#include "blf_builder.hpp"
#include "object_read.hpp"

#include "format/container_reader.hpp"
#include "format/inner_padding.hpp"
#include "format/object_stream.hpp"

#include <blfx/io.hpp>
#include <blfx/options.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

namespace blfx::detail {

// The stream's position as its members hold it: what a call may change.
struct object_stream_probe {
  struct position {
    int state = 0;
    std::uint64_t front = 0;    // stream offset of the front
    std::size_t held = 0;       // bytes held: the carry, then the payload's rest
    std::size_t carried = 0;    // of them, in the carry
    bool crossed = false;
    bool refuted = false;
    bool claim_loaded = false;  // the payload at a claimed tail's 0x48 was loaded
    bool stream_end = false;
    bool barrier = false;
    std::uint64_t framed_offset = 0;
    std::uint32_t framed_size = 0;
    std::uint64_t framed_index = 0;
    blfx::object_flags flags = blfx::object_flags::none;
    bool operator==(const position&) const = default;
  };
  static position of(const object_stream& s) {
    return {static_cast<int>(s.state_),
            s.stream_pos_,
            s.buffered(),
            s.carry_end_ - s.carry_begin_,
            s.crossed_,
            s.refuted_,
            s.claim_stream_offset_.has_value(),
            s.stream_end_,
            s.barrier_.has_value(),
            s.framed_.stream_offset,
            s.framed_.object_size,
            s.framed_.index,
            s.framed_.flags};
  }
  // header_bytes() gave a view of the stream's own bytes, not its copy.
  static bool in_place(const object_stream& s, std::span<const std::byte> h) { return h.data() != s.head_.data(); }
  // The view lies in the recovery replay.
  static bool in_replay(const object_stream& s, std::span<const std::byte> h) {
    if (!s.replay_) {
      return false;
    }
    const auto at = reinterpret_cast<std::uintptr_t>(h.data());
    const auto begin = reinterpret_cast<std::uintptr_t>(s.replay_.get());
    return at >= begin && at - begin < s.cur_.size();
  }
};

}  // namespace blfx::detail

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
  } else if (type == 128 || type == 139 || type == 140) {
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
  std::vector<std::uint32_t> types = {118, 119, 120, 121, 122, 123, 128, 139, 140, 115, 82, 10, 0, 200, 300, 65535};
  // Fixed-size types of the published documents (CAN_and_General).
  for (const std::uint32_t t : {1u, 2u, 3u, 4u, 5u, 31u, 44u, 73u, 86u, 101u, 104u}) {
    types.push_back(t);
  }
  // Fixed-size types of the 2026 editions (CAN_and_General, Ethernet).
  for (const std::uint32_t t : {108u, 134u, 136u, 137u, 138u, 141u}) {
    types.push_back(t);
  }
  // No-layout and undocumented types other than 90.
  for (const std::uint32_t t : {26u, 27u, 28u, 29u, 30u, 45u, 51u, 52u, 53u, 55u, 56u, 91u, 99u, 100u, 116u, 124u,
                                130u, 131u, 132u}) {
    types.push_back(t);
  }
  for (const std::uint32_t type : types) {
    ASSERT_FALSE(listed_padded(type));
    for (const std::uint32_t osz : {57u, 49u, 50u, 51u, 41u, 141u, 149u}) {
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

// peek() reads an object's base header (16 bytes, at the frame position,
// after its predecessor's pad) and its common header (up to 40 bytes) from
// the bytes held, which may lie in the carry, in the current payload or
// across both (served where they lie, or copied out). A stream of objects
// of 16 to 69 bytes, padded and unpadded, header versions 1 and 2
// (CAN_and_General §3.1.3 to §3.1.5; padding docs/format-notes.md §7), is
// split into containers of every size from 1 to 100 bytes, each followed by
// an empty container on alternate runs: each object peeked gives the header
// the test wrote, and the same header and bytes as next() then gives for
// it, or is passed over by skip().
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

namespace {

using blfx::detail::object_stream;
using blfx::detail::object_stream_probe;

// The object under test in HeaderBytesInPlaceOrCopied and where its
// containers are cut.
struct header_layout {
  const char* name;
  std::vector<std::size_t> cuts;        // stream offsets where a container ends
  std::vector<int> empties;             // empty containers (their levels) at every cut
  std::optional<bool> served_in_place;  // where the layout decides it by itself
};

std::vector<std::byte> layout_file(std::span<const std::byte> stream, const header_layout& l, int level) {
  blf_builder b;
  container_options o;
  o.level = level;
  std::size_t at = 0;
  for (const std::size_t cut : l.cuts) {
    b.container(stream.subspan(at, cut - at), o);
    for (const int e : l.empties) {
      container_options empty;
      empty.level = e;
      b.container({}, empty);
    }
    at = cut;
  }
  b.container(stream.subspan(at), o);
  return b.bytes();
}

}  // namespace

// header_bytes() gives a framed object's first min(osz, 40) bytes
// (CAN_and_General §3.1.3 to §3.1.5: the base header and the common header
// of version 1 or 2). Before take(), with the carry empty and the current
// payload holding them all, they are served where they lie; else they are
// copied from the carry and the payloads after it. Objects of 16 to 69
// bytes (fewer than 40: want = osz; those of 16 to 33, and 36 with a
// version-2 header, are shorter than their header size on purpose: the
// stream frames any size from 16) after a CAN message, in one container,
// with their header ending exactly at a payload's end, one byte short of
// it, cut at every point inside it, starting a payload, and with zero-length
// stored and compressed containers (docs/format-notes.md §4) at the cut:
// each gives the bytes the test wrote; served in place, the call leaves the
// stream's position as it was (front, bytes held, carry, state, flags), and
// copied, the front, state, framed object and flags as they were; the
// object and the one after it then read as written. The header ending a
// payload sits in the file's first and largest payload, so nothing of the
// payload buffer lies after it.
TEST(ObjectStream, HeaderBytesInPlaceOrCopied) {
  struct sample {
    std::uint32_t type;
    std::uint32_t size;
    std::size_t pad;
    std::uint16_t version;
  };
  const std::vector<sample> samples = {{300, 16, 0, 1}, {300, 20, 0, 1}, {300, 33, 0, 1}, {77, 36, 0, 2},
                                       {300, 39, 0, 1}, {77, 40, 0, 2},  {86, 56, 0, 1},  {77, 48, 0, 2},
                                       {71, 69, 1, 1}};
  std::size_t in_place_seen = 0;
  std::size_t copied_seen = 0;
  for (const sample& smp : samples) {
    blfx::test::object_options oo;
    oo.header_version = smp.version;
    oo.header_size = smp.version == 2 ? 40 : 32;
    oo.flags = 5;
    oo.object_version = 3;
    oo.timestamp = 0x0102030405060708u;
    oo.original_timestamp = 0x1112131415161718u;
    const auto object = make_object(smp.type, smp.size, 7, oo);
    std::vector<std::byte> stream;
    append(stream, can(1));
    const std::size_t at = stream.size();
    append(stream, object, smp.pad);
    append(stream, can(2));
    const std::size_t want = std::min<std::size_t>(smp.size, 40);

    std::vector<header_layout> layouts;
    layouts.push_back({"one container", {}, {}, true});
    layouts.push_back({"header ends the payload", {at + want}, {}, true});
    layouts.push_back({"one byte short", {at + want - 1}, {}, false});
    layouts.push_back({"starts a payload", {at}, {}, true});
    for (const std::vector<int>& e : std::vector<std::vector<int>>{{0}, {6}, {0, 6, 0}}) {
      layouts.push_back({"one byte short, empty containers", {at + want - 1}, e, false});
      layouts.push_back({"cut at 4, empty containers", {at + 4}, e, false});
      layouts.push_back({"starts a payload, empty containers", {at}, e, true});
    }
    for (std::size_t k = 1; k < want; ++k) {
      layouts.push_back({"cut inside", {at + k}, {}, false});
    }
    for (const header_layout& l : layouts) {
      for (const int level : {0, 6}) {
        SCOPED_TRACE(::testing::Message() << "osz " << smp.size << ", " << l.name << " "
                                          << (l.cuts.empty() ? 0 : l.cuts.front() - at) << ", level " << level);
        const auto file = layout_file(stream, l, level);
        auto source = blfx::make_memory_source(file);
        const blfx::reader_options o;
        auto cr = blfx::detail::container_reader::open(*source, 144, source->size(), o);
        ASSERT_TRUE(cr);
        object_stream s(std::move(cr).value(), o);
        auto f = s.frame();
        ASSERT_TRUE(f && f.value());
        ASSERT_TRUE(s.take());
        s.release();
        f = s.frame();
        ASSERT_TRUE(f && f.value());
        const auto before = object_stream_probe::of(s);
        auto h = s.header_bytes();
        ASSERT_TRUE(h);
        const auto after = object_stream_probe::of(s);
        EXPECT_TRUE(std::equal(h.value().begin(), h.value().end(), object.begin(),
                               object.begin() + static_cast<std::ptrdiff_t>(want)));
        EXPECT_EQ(h.value().size(), want);
        const bool in_place = object_stream_probe::in_place(s, h.value());
        EXPECT_EQ(in_place, before.carried == 0 && before.held >= want);
        if (l.served_in_place) {
          EXPECT_EQ(in_place, *l.served_in_place);
        }
        if (in_place) {
          ++in_place_seen;
          EXPECT_TRUE(after == before);
        } else {
          ++copied_seen;
          EXPECT_EQ(after.state, before.state);
          EXPECT_EQ(after.front, before.front);
          EXPECT_EQ(after.framed_offset, before.framed_offset);
          EXPECT_EQ(after.framed_size, before.framed_size);
          EXPECT_EQ(after.framed_index, before.framed_index);
          EXPECT_EQ(after.flags, before.flags);
          EXPECT_EQ(after.crossed, before.crossed);
          EXPECT_EQ(after.refuted, before.refuted);
          EXPECT_GE(after.held, want);
        }
        auto t = s.take();
        ASSERT_TRUE(t);
        EXPECT_TRUE(std::equal(t.value().begin(), t.value().end(), object.begin(), object.end()));
        s.release();
        f = s.frame();
        ASSERT_TRUE(f && f.value());
        t = s.take();
        ASSERT_TRUE(t);
        const auto next = can(2);
        EXPECT_TRUE(std::equal(t.value().begin(), t.value().end(), next.begin(), next.end()));
        s.release();
        f = s.frame();
        ASSERT_TRUE(f);
        EXPECT_FALSE(f.value());
      }
    }
  }
  EXPECT_GT(in_place_seen, 0u);
  EXPECT_GT(copied_seen, 0u);
}

// Recovery mode: an object whose size field (1000) runs past the end of the
// stream is taken across two containers, then searched (docs/format-notes.md
// §5); the objects found in its bytes are framed in that replay, and their
// headers are served from it: each gives the bytes the test wrote, and
// take() then gives the whole object.
TEST(ObjectStream, HeaderBytesInARecoveryReplay) {
  blfx::test::object_options bad;
  bad.object_size = 1000;
  std::vector<std::byte> first;
  append(first, can(1));
  append(first, make_object(86, 56, 2, bad));
  append(first, can(3));
  std::vector<std::byte> second;
  append(second, can(4));
  append(second, can(5));
  blf_builder b;
  b.container(first);
  b.container(second);
  auto source = blfx::make_memory_source(b.bytes());
  blfx::reader_options o;
  o.recovery = blfx::recovery_mode::recover;
  auto cr = blfx::detail::container_reader::open(*source, 144, source->size(), o);
  ASSERT_TRUE(cr);
  object_stream s(std::move(cr).value(), o);
  auto f = s.frame();
  ASSERT_TRUE(f && f.value());
  ASSERT_TRUE(s.take());
  s.release();
  f = s.frame();
  ASSERT_TRUE(f && f.value());
  auto cut = s.take();
  ASSERT_FALSE(cut);
  EXPECT_EQ(cut.error().code, errc::corrupt_object);
  std::size_t from_replay = 0;
  for (const std::uint32_t seed : {3u, 4u, 5u}) {
    SCOPED_TRACE(seed);
    const auto expected = can(seed);
    f = s.frame();
    ASSERT_TRUE(f && f.value());
    auto h = s.header_bytes();
    ASSERT_TRUE(h);
    EXPECT_TRUE(std::equal(h.value().begin(), h.value().end(), expected.begin(), expected.begin() + 40));
    if (object_stream_probe::in_replay(s, h.value())) {
      ++from_replay;
    }
    auto t = s.take();
    ASSERT_TRUE(t);
    EXPECT_TRUE(std::equal(t.value().begin(), t.value().end(), expected.begin(), expected.end()));
    s.release();
  }
  EXPECT_EQ(from_replay, 3u);
  f = s.frame();
  ASSERT_TRUE(f);
  EXPECT_FALSE(f.value());
}

// start_inside() at an offset equal to its container's payload size names
// the first byte of the containers after it (docs/format-notes.md §16): the
// payload is consumed whole and the first object framed is the next
// container's first, at stream offset = that size. One byte more is refused
// (false, nothing read past the payload). At the end of the last container
// it starts and frames nothing. Containers: [two CAN messages, 112 bytes]
// [empty] [one CAN message], stored and compressed.
TEST(ObjectStream, StartInsideAtPayloadEnd) {
  const auto a = can(1);
  const auto b = can(2);
  const auto c = can(3);
  std::vector<std::byte> first;
  append(first, a);
  append(first, b);
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    blf_builder f;
    container_options o;
    o.level = level;
    const std::uint64_t c0 = f.container(first, o);
    f.container({}, o);
    const std::uint64_t c2 = f.container(c, o);
    auto source = blfx::make_memory_source(f.bytes());
    const blfx::reader_options ro;
    const auto stream_at = [&](std::uint64_t container) {
      auto containers = blfx::detail::container_reader::open_region(*source, container, f.size(), ro);
      EXPECT_TRUE(containers.has_value());
      return blfx::detail::object_stream(std::move(containers).value(), ro);
    };

    auto at_end = stream_at(c0);
    auto started = at_end.start_inside(c0, first.size());
    ASSERT_TRUE(started.has_value());
    EXPECT_TRUE(started.value());
    auto framed = at_end.frame();
    ASSERT_TRUE(framed.has_value());
    ASSERT_TRUE(framed.value());
    EXPECT_EQ(at_end.framed().stream_offset, first.size());
    auto taken = at_end.take();
    ASSERT_TRUE(taken.has_value());
    EXPECT_TRUE(std::equal(taken.value().begin(), taken.value().end(), c.begin(), c.end()));

    auto past = stream_at(c0);
    auto refused = past.start_inside(c0, first.size() + 1);
    ASSERT_TRUE(refused.has_value());
    EXPECT_FALSE(refused.value());
    EXPECT_TRUE(past.ended());

    auto last = stream_at(c2);
    auto at_last = last.start_inside(c2, c.size());
    ASSERT_TRUE(at_last.has_value());
    EXPECT_TRUE(at_last.value());
    auto none = last.frame();
    ASSERT_TRUE(none.has_value());
    EXPECT_FALSE(none.value());
  }
}

// restart() after a stream ended in error (a damaged container's barrier):
// the stream frames as a fresh one over the new containers, at the same
// position a fresh stream reaches.
TEST(ObjectStream, RestartIsFresh) {
  container_options damaged;
  damaged.method = 2;
  damaged.declared_length = 56;
  damaged.data = std::vector<std::byte>(40, std::byte{0x5A});
  blf_builder bad;
  bad.container(can(1), damaged);
  std::vector<std::byte> good_stream;
  append(good_stream, make_object(300, 100, 2));
  append(good_stream, can(3));
  const std::vector<std::byte> good = one_container(good_stream);
  auto bad_source = blfx::make_memory_source(bad.bytes());
  auto good_source = blfx::make_memory_source(good);
  const blfx::reader_options options;
  auto broken = blfx::detail::container_reader::open(*bad_source, 144, bad.bytes().size(), options);
  ASSERT_TRUE(broken);
  blfx::detail::object_stream s(std::move(broken).value(), options);
  EXPECT_FALSE(s.frame());
  auto fresh_reader = blfx::detail::container_reader::open(*good_source, 144, good.size(), options);
  ASSERT_TRUE(fresh_reader);
  blfx::detail::object_stream fresh(std::move(fresh_reader).value(), options);
  auto again = blfx::detail::container_reader::open(*good_source, 144, good.size(), options);
  ASSERT_TRUE(again);
  s.restart(std::move(again).value());
  for (int i = 0; i < 2; ++i) {
    SCOPED_TRACE(i);
    auto a = s.frame();
    auto b = fresh.frame();
    ASSERT_TRUE(a);
    ASSERT_TRUE(b);
    ASSERT_TRUE(a.value());
    EXPECT_EQ(blfx::detail::object_stream_probe::of(s), blfx::detail::object_stream_probe::of(fresh));
    auto ta = s.take();
    auto tb = fresh.take();
    ASSERT_TRUE(ta);
    ASSERT_TRUE(tb);
    EXPECT_TRUE(std::equal(ta.value().begin(), ta.value().end(), tb.value().begin(), tb.value().end()));
    s.release();
    fresh.release();
  }
}

// Making a stream and restarting one can allocate (the reader parts they
// make, under a debug build's checked iterators): neither is noexcept, so
// a bad_alloc propagates instead of ending the process.
TEST(ObjectStream, MakingAndRestartingMayThrow) {
  using blfx::detail::container_reader;
  using blfx::detail::object_stream;
  EXPECT_FALSE((std::is_nothrow_constructible_v<object_stream, container_reader, const blfx::reader_options&>));
  EXPECT_FALSE(noexcept(std::declval<object_stream&>().restart(std::declval<container_reader>())));
}

namespace {

// Runs one stream with whole_ahead() and whole_pass(), and another over the
// same file with the steps they stand for, which must agree at every object:
// where whole_ahead() says true, on the bytes, the type and the flags, and
// on where both streams stand afterwards; where it says false, both take the
// steps. Returns, object by object, what whole_ahead() said.
std::vector<bool> whole_against_steps(const std::vector<std::byte>& file, const blfx::reader_options& o = {}) {
  std::vector<bool> said;
  auto source_a = blfx::make_memory_source(file);
  auto source_b = blfx::make_memory_source(file);
  auto ra = blfx::detail::container_reader::open(*source_a, 144, source_a->size(), o);
  auto rb = blfx::detail::container_reader::open(*source_b, 144, source_b->size(), o);
  if (!ra || !rb) {
    ADD_FAILURE() << "the file did not open";
    return said;
  }
  object_stream fast(std::move(ra).value(), o);
  object_stream steps(std::move(rb).value(), o);
  for (;;) {
    SCOPED_TRACE(::testing::Message() << "object " << said.size());
    const auto before = object_stream_probe::of(fast);
    blfx::detail::whole_object w;
    const bool whole = fast.whole_ahead(w);
    EXPECT_TRUE(object_stream_probe::of(fast) == before);  // it only looks
    auto f = steps.frame();
    if (!whole) {
      auto g = fast.frame();
      EXPECT_EQ(bool(f), bool(g));
      if (!f || !g || !f.value() || !g.value()) {
        EXPECT_TRUE(!f || !g || f.value() == g.value());
        return said;
      }
      auto tg = fast.take();
      auto tf = steps.take();
      EXPECT_EQ(bool(tf), bool(tg));
      if (!tf || !tg) {
        return said;
      }
      fast.release();
      steps.release();
      said.push_back(false);
      continue;
    }
    if (!f || !f.value()) {
      ADD_FAILURE() << "whole_ahead() found an object frame() does not";
      return said;
    }
    EXPECT_EQ(w.type, steps.framed().type);
    EXPECT_EQ(w.bytes.size(), steps.framed().object_size);
    auto t = steps.take();
    if (!t) {
      ADD_FAILURE() << "whole_ahead() found an object take() does not";
      return said;
    }
    EXPECT_TRUE(std::equal(w.bytes.begin(), w.bytes.end(), t.value().begin(), t.value().end()));
    EXPECT_EQ(w.flags, steps.framed().flags);
    steps.release();
    fast.whole_pass(w);
    auto a = object_stream_probe::of(fast);
    const auto b = object_stream_probe::of(steps);
    // What the steps remember of the object they framed is theirs alone.
    a.framed_offset = b.framed_offset;
    a.framed_size = b.framed_size;
    a.framed_index = b.framed_index;
    a.flags = b.flags;
    EXPECT_TRUE(a == b);
    said.push_back(true);
  }
}

}  // namespace

// whole_ahead() gives what frame(), take() and release() give, or says false:
// every pad residue of padded and unpadded types, one container or the
// stream cut at every byte, stored and compressed.
TEST(ObjectStream, WholeAheadIsTheSteps) {
  std::vector<std::byte> stream;
  std::size_t objects = 0;
  for (std::uint32_t size = 48; size < 52; ++size) {
    for (const std::uint32_t type : {72u, 86u, 300u}) {
      append(stream, make_object(type, size, size + type), listed_padded(type) ? size % 4 : 0);
      ++objects;
    }
  }
  append(stream, can(3));
  ++objects;
  for (const int level : {0, 6}) {
    const auto said = whole_against_steps(one_container(stream, level));
    ASSERT_EQ(said.size(), objects);
    for (std::size_t i = 0; i < objects; ++i) {
      EXPECT_EQ(said[i], i > 0 && i + 1 < objects) << i;  // no payload yet; no object after it
    }
    for (std::size_t cut = 1; cut < stream.size(); ++cut) {
      SCOPED_TRACE(cut);
      blf_builder b;
      container_options o;
      o.level = level;
      b.container(std::span<const std::byte>{stream}.first(cut), o);
      b.container(std::span<const std::byte>{stream}.subspan(cut), o);
      EXPECT_EQ(whole_against_steps(b.bytes()).size(), objects);
    }
  }
}

// Each thing whole_ahead() leaves to the steps, one at a time: a signature or
// size that is none, an object over the cap, one whose successor does not
// follow its pad, and fewer than 7 bytes after the object.
TEST(ObjectStream, WholeAheadLeavesTheRestToTheSteps) {
  const auto first_said = [](const std::vector<std::byte>& stream, const blfx::reader_options& o = {}) {
    const auto file = one_container(stream);
    (void)whole_against_steps(file, o);
    auto source = blfx::make_memory_source(file);
    auto r = blfx::detail::container_reader::open(*source, 144, source->size(), o);
    EXPECT_TRUE(r);
    object_stream s(std::move(r).value(), o);
    EXPECT_TRUE(s.frame());  // loads the first payload
    EXPECT_TRUE(s.take());
    s.release();
    blfx::detail::whole_object w;
    return s.whole_ahead(w);
  };
  const auto three = [](const std::vector<std::byte>& middle, std::size_t pad = 0) {
    std::vector<std::byte> stream;
    append(stream, can(1));
    append(stream, middle, pad);
    append(stream, can(2));
    return stream;
  };
  const auto good = can(5);
  EXPECT_TRUE(first_said(three(good)));
  auto signature = good;
  signature[3] = std::byte{'X'};
  EXPECT_FALSE(first_said(three(signature)));
  for (const unsigned size : {0u, 15u, 57u, 0xFFFFFFFFu, 0xFFFFFFF0u}) {
    SCOPED_TRACE(size);
    auto damaged = good;
    for (int i = 0; i < 4; ++i) {
      damaged[8 + static_cast<std::size_t>(i)] = static_cast<std::byte>(size >> (8 * i));
    }
    EXPECT_FALSE(first_said(three(damaged)));
  }
  blfx::reader_options cap;
  cap.max_object_size = 56;
  EXPECT_TRUE(first_said(three(good), cap));
  EXPECT_FALSE(first_said(three(make_object(86, 57, 5)), cap));
  EXPECT_FALSE(first_said(three(make_object(72, 57, 5))));  // its pad byte is missing
  EXPECT_TRUE(first_said(three(make_object(72, 57, 5), 1)));
  EXPECT_FALSE(first_said(three(good, 4)));  // zeros between: the tolerance
  for (std::size_t after = 0; after < 9; ++after) {
    SCOPED_TRACE(after);
    auto stream = three(good);
    stream.resize(112 + after);
    EXPECT_EQ(first_said(stream), after >= 7);
  }
}

// A container whose declared length was wrong flags the objects in it.
TEST(ObjectStream, WholeAheadFlagsALengthMismatch) {
  std::vector<std::byte> stream;
  for (std::uint32_t i = 0; i < 4; ++i) {
    append(stream, can(i));
  }
  container_options bad;
  bad.declared_length = 12345;
  blf_builder b;
  b.container(stream, bad);
  const auto said = whole_against_steps(b.bytes());
  EXPECT_EQ(said, (std::vector<bool>{false, true, true, false}));
}

// Bytes held from the container before are the stream's front: a payload
// that starts with a whole object does not hide the junk before it.
TEST(ObjectStream, WholeAheadNeverPassesHeldBytes) {
  for (std::size_t junk = 1; junk < 7; ++junk) {
    SCOPED_TRACE(junk);
    std::vector<std::byte> first;
    append(first, can(1));
    first.resize(first.size() + junk, std::byte{0x5A});
    std::vector<std::byte> second;
    append(second, can(2));
    append(second, can(3));
    blf_builder b;
    b.container(first);
    b.container(second);
    auto source = blfx::make_memory_source(b.bytes());
    const blfx::reader_options o;
    auto r = blfx::detail::container_reader::open(*source, 144, source->size(), o);
    ASSERT_TRUE(r);
    object_stream s(std::move(r).value(), o);
    ASSERT_TRUE(s.frame());
    ASSERT_TRUE(s.take());
    s.release();
    blfx::detail::whole_object w;
    EXPECT_FALSE(s.whole_ahead(w));
    auto f = s.frame();
    ASSERT_FALSE(f);
    EXPECT_EQ(f.error().code, errc::corrupt_object);
  }
}

// After damage, recovery mode resumes at a plausible header only (a known
// header size and version): an object right after the damage whose header
// version is none is passed by, though its size and successor fit.
TEST(ObjectStream, WholeAheadLeavesARecoverySearchAlone) {
  std::vector<std::byte> stream;
  append(stream, can(1));
  stream.push_back(std::byte{0x5A});
  blfx::test::object_options odd;
  odd.header_version = 9;
  append(stream, make_object(86, 56, 2, odd));
  const auto wanted = can(3);
  append(stream, wanted);
  append(stream, can(4));
  const auto file = one_container(stream);
  auto source = blfx::make_memory_source(file);
  blfx::reader_options o;
  o.recovery = blfx::recovery_mode::recover;
  auto r = blfx::detail::container_reader::open(*source, 144, source->size(), o);
  ASSERT_TRUE(r);
  object_stream s(std::move(r).value(), o);
  ASSERT_TRUE(s.frame());
  ASSERT_TRUE(s.take());
  s.release();
  ASSERT_FALSE(s.frame());  // the damage, reported; the search starts at the odd object
  blfx::detail::whole_object w;
  EXPECT_FALSE(s.whole_ahead(w));
  auto f = s.frame();
  ASSERT_TRUE(f && f.value());
  auto t = s.take();
  ASSERT_TRUE(t);
  EXPECT_TRUE(std::equal(t.value().begin(), t.value().end(), wanted.begin(), wanted.end()));
}
