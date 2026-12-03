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
