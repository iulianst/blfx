// object_header::timestamp_ns(): the reference library's bit-0 rule
// (docs/format-notes.md §9). Expected values are worked by hand: raw x 10000
// with flags bit 0 set, raw otherwise; 2^64 - 1 = 18446744073709551615.
#include "blf_builder.hpp"

#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/object_header.hpp>
#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace {

using blfx::test::make_object;
using blfx::test::object_options;

// The header of a type-86 object of `size` bytes with these header fields,
// decoded as the reader decodes it.
std::optional<std::uint64_t> ns_of(std::uint32_t size, std::uint32_t flags, std::uint64_t raw,
                                   std::uint16_t header_version = 1) {
  object_options o;
  o.flags = flags;
  o.timestamp = raw;
  o.header_version = header_version;
  o.header_size = header_version == 2 ? 40 : 32;
  const std::vector<std::byte> bytes = make_object(86, size, 1, o);
  auto view = blfx::object_view::from_bytes(bytes);
  if (!view) {
    ADD_FAILURE() << view.error().message;
    return std::nullopt;
  }
  return view.value().header().timestamp_ns();
}

}  // namespace

// Bit 0 alone decides the unit: any value without it is nanoseconds (0, 2,
// 4, 0x80000002), any value with it 10-microsecond units (1, 3, 0xFFFFFFFF).
TEST(Timestamp, BitZeroRuleCases) {
  for (const std::uint32_t flags : {2u, 0u, 4u, 0x80000002u}) {
    SCOPED_TRACE(flags);
    EXPECT_EQ(ns_of(56, flags, 2000000), std::optional<std::uint64_t>{2000000});
  }
  for (const std::uint32_t flags : {1u, 3u, 0xFFFFFFFFu}) {
    SCOPED_TRACE(flags);
    EXPECT_EQ(ns_of(56, flags, 2000000), std::optional<std::uint64_t>{20000000000});
  }
}

// 1844674407370955 x 10000 = 18446744073709550000 fits 64 bits;
// 1844674407370956 x 10000 = 18446744073709560000 does not: empty, never a
// wrapped value.
TEST(Timestamp, OverflowEmpty) {
  EXPECT_EQ(ns_of(56, 1, 1844674407370955), std::optional<std::uint64_t>{18446744073709550000u});
  EXPECT_EQ(ns_of(56, 1, 1844674407370956), std::nullopt);
  EXPECT_EQ(ns_of(56, 1, 0xFFFFFFFFFFFFFFFFu), std::nullopt);
  // Without bit 0 the largest raw value is the value.
  EXPECT_EQ(ns_of(56, 2, 0xFFFFFFFFFFFFFFFFu), std::optional<std::uint64_t>{0xFFFFFFFFFFFFFFFFu});
}

// An object shorter than 32 bytes holds no timestamp (16 bytes: the base
// header alone; 24: flags but no timestamp).
TEST(Timestamp, ShortObjectsEmpty) {
  EXPECT_EQ(ns_of(16, 2, 0), std::nullopt);
  EXPECT_EQ(ns_of(24, 2, 0), std::nullopt);
  EXPECT_EQ(ns_of(31, 2, 0), std::nullopt);
  EXPECT_EQ(ns_of(32, 2, 7), std::optional<std::uint64_t>{7});
}

// Header versions other than 1, 2 and 3 give no timestamp, even when the
// object is long enough to hold one.
TEST(Timestamp, UnknownHeaderVersionEmpty) {
  for (const std::uint16_t version : {std::uint16_t{0}, std::uint16_t{4}, std::uint16_t{0xFFFF}}) {
    SCOPED_TRACE(version);
    EXPECT_EQ(ns_of(48, 2, 2000000, version), std::nullopt);
  }
}

// A version-2 object of 32 to 39 bytes holds its flags and its timestamp
// (+16, +24) but not its original timestamp (+32): it has a timestamp, and
// its body still starts after the base header.
TEST(Timestamp, Version2From32Bytes) {
  EXPECT_EQ(ns_of(32, 2, 9, 2), std::optional<std::uint64_t>{9});
  EXPECT_EQ(ns_of(36, 2, 9, 2), std::optional<std::uint64_t>{9});
  EXPECT_EQ(ns_of(39, 1, 9, 2), std::optional<std::uint64_t>{90000});
  EXPECT_EQ(ns_of(40, 1, 5, 2), std::optional<std::uint64_t>{50000});
  EXPECT_EQ(ns_of(48, 2, 5, 2), std::optional<std::uint64_t>{5});
  object_options o;
  o.header_version = 2;
  o.header_size = 40;
  o.flags = 1;
  o.timestamp = 9;
  o.client_index = 0x0305;  // version 2: timestamp status 0x05, reserved 0x03
  o.object_version = 0x0102;
  const std::vector<std::byte> bytes = make_object(86, 36, 1, o);
  auto view = blfx::object_view::from_bytes(bytes);
  ASSERT_TRUE(view.has_value()) << view.error().message;
  const blfx::object_header& h = view.value().header();
  EXPECT_EQ(h.flags, 1u);
  EXPECT_EQ(h.timestamp, 9u);
  EXPECT_EQ(h.timestamp_status, 0x05u);
  EXPECT_EQ(h.object_version, 0x0102u);
  EXPECT_EQ(h.original_timestamp, std::nullopt);
  EXPECT_EQ(view.value().body().size(), 20u);  // from +16
}

namespace {

// The seek key's rule (docs/format-notes.md §9): an object of 32 bytes
// or more has flags at +16 and a timestamp at +24, whatever its header
// version; bit 0 of the flags selects 10-microsecond units. timestamp_ns()
// gives that value exactly when the header version is also 1, 2 or 3 (and
// the product fits, which every value here does).
std::optional<std::uint64_t> expected_ns(std::uint32_t osz, std::uint16_t version, std::uint32_t flags,
                                         std::uint64_t raw) {
  if (osz < 32 || (version != 1 && version != 2 && version != 3)) {
    return std::nullopt;
  }
  return (flags & 1u) != 0 ? raw * 10000 : raw;
}

std::vector<std::byte> keyed_object(std::uint32_t osz, std::uint16_t version, std::uint32_t flags,
                                    std::uint64_t raw) {
  object_options o;
  o.header_version = version;
  o.header_size = version == 2 ? 40 : 32;
  std::vector<std::byte> bytes = make_object(86, osz, 1, o);
  // The flags and the timestamp written by hand, whatever the version, as
  // far as the object reaches.
  for (std::size_t i = 0; i < 4 && 16 + i < bytes.size(); ++i) {
    bytes[16 + i] = static_cast<std::byte>((flags >> (8 * i)) & 0xFF);
  }
  for (std::size_t i = 0; i < 8 && 24 + i < bytes.size(); ++i) {
    bytes[24 + i] = static_cast<std::byte>((raw >> (8 * i)) & 0xFF);
  }
  return bytes;
}

}  // namespace

// timestamp_ns() against the seek key's rule over objects of 16 to 48
// bytes and header versions 0 to 4 and 0xFFFF, both flags units, through
// object_view::from_bytes and through the reader.
TEST(Timestamp, AgreesWithSeekKeyRule) {
  const std::uint16_t versions[] = {0, 1, 2, 3, 4, 0xFFFF};
  std::vector<std::byte> stream;
  std::vector<std::optional<std::uint64_t>> expected;
  for (std::uint32_t osz = 16; osz <= 48; ++osz) {
    for (const std::uint16_t version : versions) {
      for (const std::uint32_t flags : {1u, 2u}) {
        SCOPED_TRACE(testing::Message() << "osz " << osz << " version " << version << " flags " << flags);
        const std::uint64_t raw = 1000 + osz;
        const std::vector<std::byte> bytes = keyed_object(osz, version, flags, raw);
        auto view = blfx::object_view::from_bytes(bytes);
        ASSERT_TRUE(view.has_value()) << view.error().message;
        EXPECT_EQ(view.value().header().timestamp_ns(), expected_ns(osz, version, flags, raw));
        blfx::test::append(stream, bytes);
        expected.push_back(expected_ns(osz, version, flags, raw));
      }
    }
  }
  blfx::test::blf_builder b;
  b.container(stream);
  auto r = blfx::reader::open(blfx::make_memory_source(b.bytes()));
  ASSERT_TRUE(r.has_value()) << r.error().message;
  for (std::size_t i = 0; i < expected.size(); ++i) {
    SCOPED_TRACE(i);
    auto peeked = r.value().peek();
    ASSERT_TRUE(peeked.has_value() && peeked.value().has_value());
    EXPECT_EQ(peeked.value()->timestamp_ns(), expected[i]);
    auto n = r.value().next();
    ASSERT_TRUE(n.has_value() && n.value().has_value());
    EXPECT_EQ(n.value()->header().timestamp_ns(), expected[i]);
  }
}

// Version 3 reads as version 1.
TEST(Timestamp, Version3) {
  EXPECT_EQ(ns_of(52, 2, 7, 3), std::optional<std::uint64_t>{7});
  EXPECT_EQ(ns_of(52, 1, 7, 3), std::optional<std::uint64_t>{70000});
}
