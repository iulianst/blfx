// The typed-access entry points through the public API only, so that a
// shared blfx is checked to export them: name(), visit() on an opaque
// object and on one whose typed decode fails, writer::write(const T&)
// refusing an oversized struct, and the reader's header_mismatch flag.
#include "blf_builder.hpp"
#include "writer_helpers.hpp"

#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/object_type.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>
#include <blfx/visit.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <type_traits>
#include <vector>

TEST(ObjectType, PublicNames) {
  EXPECT_EQ(blfx::name(blfx::object_type::can_message), "VBLCANMessage");
  EXPECT_EQ(blfx::name(blfx::object_type::most150_pkt), "VBLMOST150Pkt");
  EXPECT_EQ(blfx::name(blfx::object_type::ethernet_frame_forwarded), "VBLEthernetFrameForwarded");
  EXPECT_EQ(blfx::name(blfx::object_type::tail_index), "");
  EXPECT_EQ(blfx::name(static_cast<blfx::object_type>(300)), "");
}

// No typed struct exists for type 300: visit passes the view itself.
TEST(ObjectType, VisitOpaque) {
  const auto bytes = blfx::test::make_object(300, 48);
  auto view = blfx::object_view::from_bytes(bytes);
  ASSERT_TRUE(view.has_value());
  const std::size_t seen = blfx::visit(view.value(), [](const auto& x) -> std::size_t {
    if constexpr (std::is_same_v<std::decay_t<decltype(x)>, blfx::object_view>) {
      return x.bytes().size();
    } else {
      return 0;
    }
  });
  EXPECT_EQ(seen, 48u);
}

namespace {
// A struct whose encoded size passes the writer's 64 MiB object cap.
struct oversized {
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const {
    return std::uint64_t{(64u << 20) + 1};
  }
  blfx::result<void> encode_to(std::span<std::byte>, const blfx::encode_options&) const { return {}; }
};
}  // namespace

TEST(ObjectType, TypedWriteRefusesOversized) {
  auto sw = blfx::test::make_sink_writer();
  auto r = sw->write(oversized{});
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, blfx::errc::invalid_argument);
  EXPECT_TRUE(sw->close().has_value());
}

namespace {
// A typed struct for type 300 whose decode always fails as a corrupt
// object would.
struct always_corrupt {
  static constexpr blfx::object_type type = static_cast<blfx::object_type>(300);
  static blfx::result<always_corrupt> decode(blfx::object_view) {
    return blfx::detail::error_result<always_corrupt>(
        blfx::error{blfx::errc::corrupt_object, 0, 0, 0, false, "lengths past the object"});
  }
};
}  // namespace

// A failed typed decode reaches the visitor as the object_view itself,
// flagged typed_decode_failed.
TEST(ObjectType, VisitFailedDecodeFlagged) {
  const auto bytes = blfx::test::make_object(300, 48);
  auto view = blfx::object_view::from_bytes(bytes);
  ASSERT_TRUE(view.has_value());
  const blfx::object_flags seen =
      blfx::detail::visit_as<always_corrupt>(view.value(), [](const auto& x) -> blfx::object_flags {
        if constexpr (std::is_same_v<std::decay_t<decltype(x)>, blfx::object_view>) {
          return x.anomalies();
        } else {
          return blfx::object_flags::none;
        }
      });
  EXPECT_TRUE(blfx::has(seen, blfx::object_flags::typed_decode_failed));
  EXPECT_FALSE(blfx::has(seen, blfx::object_flags::typed_unavailable));
}

// The reader flags header_mismatch on an object whose header version field
// differs from the one its type's objects carry (the type table); not for a
// type without a known header (90) or without a row (300).
TEST(ObjectType, ReaderFlagsHeaderMismatch) {
  struct sample {
    std::uint32_t type;
    std::uint32_t size;
    std::uint16_t version;
    bool mismatch;
  };
  const sample samples[] = {
      {86, 56, 1, false},    // a version-1 type
      {86, 56, 2, true},
      {86, 24, 0, true},     // a short object still has its version field
      {33, 48, 2, false},    // a MOST type: version 2
      {33, 48, 1, true},
      {128, 48, 3, false},   // version 3
      {128, 48, 1, true},
      {90, 48, 1, false},    // no known header
      {90, 48, 7, false},
      {300, 48, 5, false},   // no row
  };
  std::vector<std::byte> stream;
  for (const sample& x : samples) {
    blfx::test::object_options o;
    o.header_version = x.version;
    o.header_size = x.version == 2 ? 40 : 32;
    const auto bytes = blfx::test::make_object(x.type, x.size, 1, o);
    auto view = blfx::object_view::from_bytes(bytes);
    ASSERT_TRUE(view.has_value());
    EXPECT_EQ(blfx::has(view.value().anomalies(), blfx::object_flags::header_mismatch), x.mismatch)
        << "from_bytes, type " << x.type << " version " << x.version;
    const std::size_t pad = x.type == 90 || x.type == 33 ? x.size % 4 : 0;
    blfx::test::append(stream, bytes, pad);
  }
  blfx::test::blf_builder b;
  b.container(stream);
  auto r = blfx::reader::open(blfx::make_memory_source(b.bytes()));
  ASSERT_TRUE(r.has_value()) << r.error().message;
  for (const sample& x : samples) {
    auto n = r.value().next();
    ASSERT_TRUE(n.has_value() && n.value().has_value()) << "type " << x.type;
    EXPECT_EQ(n.value()->type(), x.type);
    EXPECT_EQ(blfx::has(n.value()->anomalies(), blfx::object_flags::header_mismatch), x.mismatch)
        << "reader, type " << x.type << " version " << x.version;
    const blfx::object copy(*n.value());
    EXPECT_EQ(copy.view().anomalies(), n.value()->anomalies());
  }
  auto end = r.value().next();
  ASSERT_TRUE(end.has_value());
  EXPECT_FALSE(end.value().has_value());
}
