// blfx reads the seek index its own writer wrote (docs/format-notes.md §15,
// §16): the claim is valid, the index decoded, every entry passes the
// reader's check, and seek_time() lands where the exact scan lands, on
// files of increasing timestamps, one spike and one restart. Internal (the
// entry check is not public): built against a static blfx only.
#include "blf_builder.hpp"
#include "seek_file.hpp"
#include "writer_helpers.hpp"

#include "format/seek_index.hpp"

#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace {

using bytes = std::vector<std::byte>;

constexpr std::uint64_t objects = 300000;

// 56-byte CAN messages, flags 2 (nanoseconds), level 6, the timestamp of
// ordinal i given by `ts`.
bytes own_file(const std::function<std::uint64_t(std::uint64_t)>& ts) {
  auto s = blfx::test::make_sink_writer();
  for (std::uint64_t i = 0; i < objects; ++i) {
    blfx::test::object_options o;
    o.flags = 2;
    o.timestamp = ts(i);
    const bytes b = blfx::test::make_object(86, 56, static_cast<std::uint32_t>(i % 7 + 1), o);
    const auto view = blfx::object_view::from_bytes(b);
    EXPECT_TRUE(view.has_value());
    EXPECT_TRUE(s->write(view.value()).has_value());
  }
  EXPECT_TRUE(s->close().has_value());
  return s.bytes();
}

std::optional<bytes> landing(blfx::reader& r, std::uint64_t target, bool exact) {
  const auto sought = r.seek_time(target, blfx::seek_options{exact});
  EXPECT_TRUE(sought.has_value());
  auto v = r.next();
  EXPECT_TRUE(v.has_value());
  if (!v.has_value() || !v.value().has_value()) {
    return std::nullopt;
  }
  const auto b = v.value()->bytes();
  return bytes(b.begin(), b.end());
}

void check_own_index(const bytes& file, const std::vector<std::uint64_t>& targets) {
  auto opened = blfx::reader::open(blfx::make_memory_source(file));
  ASSERT_TRUE(opened.has_value());
  blfx::reader& r = opened.value();
  ASSERT_EQ(r.info().tail, blfx::tail_status::valid);
  ASSERT_TRUE(r.tail().index_decoded());

  // Every entry, checked on its own: an index holding that entry alone,
  // started past every timestamp, checks it.
  blfx::detail::seek_index all;
  all.decode(r.tail().objects());
  ASSERT_TRUE(all.decoded());
  ASSERT_GT(all.size(), 100u);
  auto source = blfx::make_memory_source(file);
  const blfx::reader_options options;
  const blfx::detail::index_place place{source.get(), 144, blfx::test::read_le(file, 0x48, 8), &options, nullptr};
  for (std::size_t i = 0; i < all.size(); ++i) {
    const blfx::detail::index_entry e = all.entry(i);
    const bytes one = blfx::test::index_object({blfx::test::index_point{e.timestamp, e.container_offset, e.object_offset, 0}});
    const std::vector<blfx::object> tail{blfx::object{blfx::object_view::from_bytes(one).value()}};
    blfx::detail::seek_index single;
    single.decode(tail);
    ASSERT_EQ(single.size(), 1u);
    if (e.timestamp == UINT64_MAX) {
      continue;  // not picked by any target
    }
    auto started = single.start(UINT64_MAX, place);
    ASSERT_TRUE(started.has_value()) << i;
    EXPECT_TRUE(started.value().has_value()) << i;
    EXPECT_TRUE(single.validated(0)) << "entry " << i << " at " << e.container_offset << "+" << e.object_offset;
  }

  // seek_time() lands where the exact scan lands.
  auto exact_opened = blfx::reader::open(blfx::make_memory_source(file));
  ASSERT_TRUE(exact_opened.has_value());
  for (const std::uint64_t t : targets) {
    EXPECT_EQ(landing(r, t, false), landing(exact_opened.value(), t, true)) << "target " << t;
  }
}

std::vector<std::uint64_t> targets_up_to(std::uint64_t last, std::vector<std::uint64_t> extra) {
  for (std::uint64_t k = 0; k <= 24; ++k) {
    extra.push_back(last / 24 * k);
    extra.push_back(last / 24 * k + 1);
  }
  return extra;
}

}  // namespace

TEST(WriterTail, OwnIndexValidatesAndSeeks) {
  {
    SCOPED_TRACE("increasing");
    check_own_index(own_file([](std::uint64_t i) { return 1000 * i; }), targets_up_to(1000 * objects, {}));
  }
  {
    SCOPED_TRACE("spike");
    constexpr std::uint64_t spike = 1000000000000;
    check_own_index(own_file([](std::uint64_t i) { return i == 150000 ? spike : 1000 * i; }),
                    targets_up_to(1000 * objects, {spike - 1, spike, spike + 1}));
  }
  {
    SCOPED_TRACE("restart");
    check_own_index(own_file([](std::uint64_t i) { return i < 150000 ? 1000 * i : 1000 * (i - 150000); }),
                    targets_up_to(1000 * 150000, {}));
  }
}
