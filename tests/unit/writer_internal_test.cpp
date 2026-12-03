// The writer's own object checks, the header's object count and the
// closing of a file the writer opened (internal API: object views made
// directly, bypassing object_view::from_bytes, so that the writer's checks
// are tested on their own; a writer made over a test sink it closes as its
// own file; docs/format-notes.md §8).
#include "api/view_access.hpp"
#include "api/writer_access.hpp"
#include "blf_builder.hpp"
#include "closing_test_sink.hpp"
#include "format/object_writer.hpp"
#include "writer_helpers.hpp"

#include <blfx/object.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using blfx::errc;
using blfx::flush_mode;
using blfx::test::make_object;
using blfx::test::make_sink_writer;
using blfx::test::read_le;
using blfx::test::write_bytes;

blfx::object_view raw_view(const std::vector<std::byte>& bytes) {
  return blfx::detail::view_access::make(blfx::object_header{}, bytes, 0, blfx::object_flags::none, nullptr, 0);
}

// A writer over a closing_test_sink, closed by the writer as its own file.
blfx::writer own_file_writer(const std::shared_ptr<blfx::test::sink_state>& state) {
  blfx::writer_options o;
  o.compression_level = 0;
  auto made = blfx::detail::writer_access::create_closing(std::make_unique<blfx::test::closing_test_sink>(state), o);
  if (!made) {
    throw std::runtime_error("create_closing failed: " + made.error().message);
  }
  return std::move(made).value();
}

}  // namespace

// write() refuses, writing nothing, a view whose bytes do not hold a
// well-formed object, whatever made the view.
TEST(Writer, RefusesBadSignatureAndOszBelow16) {
  auto s = make_sink_writer();
  auto bad_sig = make_object(86, 56, 1);
  bad_sig[0] = std::byte{'X'};
  blfx::test::object_options size_8;
  size_8.object_size = 8;
  const auto osz8 = make_object(200, 16, 1, size_8);
  blfx::test::object_options size_20;
  size_20.object_size = 20;
  const auto osz20 = make_object(200, 16, 1, size_20);
  blfx::test::object_options size_12;
  size_12.object_size = 12;
  const auto osz12_long = make_object(200, 40, 1, size_12);
  for (const std::vector<std::byte>* bytes : {static_cast<const std::vector<std::byte>*>(&bad_sig), &osz8, &osz20, &osz12_long}) {
    auto r = s->write(raw_view(*bytes));
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, errc::invalid_object);
  }
  const auto short_object = make_object(200, 16, 1);
  const std::vector<std::byte> cut(short_object.begin(), short_object.begin() + 15);
  auto r = s->write(raw_view(cut));
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_object);
  EXPECT_EQ(s->statistics().object_count, 0u);
  EXPECT_EQ(s->statistics().uncompressed_size, 144u);
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(s.bytes().size(), 144u);
  // A size field of 16 on a 16-byte object is written.
  auto t = make_sink_writer();
  EXPECT_TRUE(t->write(raw_view(short_object)).has_value());
}

// The header's 32-bit object count saturates at 2^32 - 1, never wraps.
TEST(Writer, HeaderObjectCountSaturates) {
  using blfx::detail::header_object_count;
  EXPECT_EQ(header_object_count(0), 0u);
  EXPECT_EQ(header_object_count(4294967294u), 4294967294u);
  EXPECT_EQ(header_object_count(4294967295u), 4294967295u);
  EXPECT_EQ(header_object_count(4294967296u), 4294967295u);
  EXPECT_EQ(header_object_count(4294967297u), 4294967295u);
  EXPECT_EQ(header_object_count(~std::uint64_t{0}), 4294967295u);
}

// The writer's header counts through header_object_count: 2^32 + 1 objects
// read as 2^32 - 1 in statistics() and in the closed file's 0x20, not as 1.
TEST(Writer, HeaderObjectCountSaturatesInHeader) {
  auto s = make_sink_writer();
  ASSERT_TRUE(write_bytes(*s, make_object(86, 56, 1)).has_value());
  blfx::detail::writer_access::count_more_objects(*s, std::uint64_t{1} << 32);
  EXPECT_EQ(s->statistics().object_count, 4294967295u);
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(read_le(s.bytes(), 0x20, 4), 4294967295u);
}

// A file the writer opened is closed by close(), once, after the header was
// rewritten and flushed; the sink is then destroyed. A failing close is
// close()'s error (named after the writer's own error when it had failed),
// and a second close() returns it again.
TEST(Writer, OwnFileClosedOnceAndItsErrorReported) {
  {
    auto state = std::make_shared<blfx::test::sink_state>();
    auto w = own_file_writer(state);
    ASSERT_TRUE(write_bytes(w, make_object(86, 56, 1)).has_value());
    ASSERT_TRUE(w.close().has_value());
    EXPECT_EQ(state->closes, 1);
    EXPECT_EQ(state->calls_after_close, 0);
    EXPECT_TRUE(state->destroyed);
    EXPECT_EQ(read_le(state->bytes, 0x20, 4), 1u);
    EXPECT_TRUE(w.close().has_value());
  }
  {
    auto state = std::make_shared<blfx::test::sink_state>();
    auto w = own_file_writer(state);
    ASSERT_TRUE(write_bytes(w, make_object(86, 56, 1)).has_value());
    state->fail_close = true;
    auto c = w.close();
    ASSERT_FALSE(c.has_value());
    EXPECT_EQ(c.error().code, errc::io_error);
    EXPECT_NE(c.error().message.find("closing_test_sink: close failed"), std::string::npos) << c.error().message;
    EXPECT_EQ(state->closes, 1);
    EXPECT_EQ(state->calls_after_close, 0);
    EXPECT_TRUE(state->destroyed);
    EXPECT_EQ(read_le(state->bytes, 0x20, 4), 1u);  // the header was rewritten before the close
    auto again = w.close();
    ASSERT_FALSE(again.has_value());
    EXPECT_EQ(again.error().message, c.error().message);
  }
  {
    auto state = std::make_shared<blfx::test::sink_state>();
    auto w = own_file_writer(state);
    ASSERT_TRUE(write_bytes(w, make_object(86, 56, 1)).has_value());
    state->fail_write = state->writes;
    ASSERT_FALSE(w.flush(flush_mode::container).has_value());
    state->fail_close = true;
    auto c = w.close();
    ASSERT_FALSE(c.has_value());
    const std::string& m = c.error().message;
    EXPECT_EQ(m.find("failing_sink: write failed"), 0u) << m;
    EXPECT_NE(m.find("closing the file failed: closing_test_sink: close failed"), std::string::npos) << m;
    EXPECT_EQ(state->closes, 1);
    EXPECT_TRUE(state->destroyed);
  }
}
