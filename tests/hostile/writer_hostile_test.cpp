// The writer after a failing or throwing sink: the torn container is cut
// off inside the failing call, the writer stays failed, and close() writes
// a header that describes exactly the objects of the containers kept
// (docs/format-notes.md §3, §8). The sink is the tests' failing_sink, whose
// failing write leaves part of its bytes physically past its size, as a
// file can.
#include "blf_builder.hpp"
#include "failing_sink.hpp"
#include "object_read.hpp"
#include "writer_helpers.hpp"

#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using blfx::errc;
using blfx::flush_mode;
using blfx::system_time;
using blfx::writer_options;
using blfx::test::make_object;
using blfx::test::make_sink_writer;
using blfx::test::read_le;
using blfx::test::read_time;
using blfx::test::time_text;
using blfx::test::timed_object;
using blfx::test::write_bytes;

const system_time start_tuesday{2021, 3, 2, 9, 13, 14, 15, 678};

// Level 0, so container sizes are known: a full container is 32 + 131072
// bytes, no pad.
constexpr std::uint64_t first_container_end = 144 + 32 + 131072;

writer_options stored() {
  writer_options o;
  o.compression_level = 0;
  return o;
}

// The objects read back, which must be the first ones written, in order.
void expect_prefix(const blfx::test::read_outcome& out, const std::vector<std::vector<std::byte>>& written,
                   std::size_t count) {
  const auto objects = out.object_events();
  ASSERT_EQ(objects.size(), count);
  for (std::size_t i = 0; i < count; ++i) {
    ASSERT_EQ(objects[i].bytes, written[i]) << i;
  }
}

// 56-byte objects, unpadded: container 1 (131072 bytes) ends 32 bytes into
// object 2341, so 2340 objects end in it; the second container is first
// written by object 4682 (56 x 4681 = 262136).
struct torn_run {
  blfx::test::sink_writer s;
  std::vector<std::vector<std::byte>> written;
  std::size_t failed_at = 0;  // 1-based index of the write that failed
  blfx::error error{errc::invalid_state, 0, 0, 0, false, {}};
  std::size_t bytes_after_failure = 0;
};

torn_run write_until_second_container_fails(bool throw_instead) {
  torn_run t;
  t.s = make_sink_writer(stored());
  t.s.state->fail_write = t.s.state->writes + 1;
  t.s.state->throw_instead = throw_instead;
  for (std::uint32_t i = 1; i <= 5000; ++i) {
    t.written.push_back(make_object(86, 56, i));
    if (throw_instead) {
      try {
        (void)write_bytes(*t.s, t.written.back());
      } catch (const std::runtime_error&) {
        t.failed_at = i;
        t.bytes_after_failure = t.s.bytes().size();
        break;
      }
    } else {
      auto r = write_bytes(*t.s, t.written.back());
      if (!r) {
        t.failed_at = i;
        t.error = r.error();
        t.bytes_after_failure = t.s.bytes().size();
        break;
      }
    }
  }
  return t;
}

}  // namespace

// The second container's write fails part-way. Before the failing call
// returns, the sink is cut back to the end of the first container; later
// writes return the same error; close() writes a header counting the 2340
// objects that end in the first container, which is all blfx reads back
// (then the 32-byte start of the cut object, reported truncated).
TEST(WriterHostile, TornContainerTruncatedAtFailure) {
  auto t = write_until_second_container_fails(false);
  ASSERT_EQ(t.failed_at, 4682u);
  EXPECT_EQ(t.error.code, errc::io_error);
  EXPECT_EQ(t.bytes_after_failure, first_container_end);
  EXPECT_EQ(t.s.state->size, first_container_end);
  auto again = write_bytes(*t.s, make_object(86, 56, 9));
  ASSERT_FALSE(again.has_value());
  EXPECT_EQ(again.error().code, errc::io_error);
  EXPECT_EQ(again.error().message, t.error.message);
  EXPECT_EQ(t.s->flush(flush_mode::container).error().code, errc::io_error);
  auto closed = t.s->close();
  ASSERT_FALSE(closed.has_value());
  EXPECT_EQ(closed.error().code, errc::io_error);
  EXPECT_EQ(t.s.bytes().size(), first_container_end);
  EXPECT_EQ(read_le(t.s.bytes(), 0x10, 8), first_container_end);
  EXPECT_EQ(read_le(t.s.bytes(), 0x18, 8), first_container_end);
  EXPECT_EQ(read_le(t.s.bytes(), 0x20, 4), 2340u);
  const auto out = blfx::test::read_all(t.s.bytes());
  expect_prefix(out, t.written, 2340);
  EXPECT_EQ(out.errors(), std::vector<errc>{errc::truncated});
}

// The same with a sink that throws: the exception propagates, the writer is
// failed exactly as after an I/O error.
TEST(WriterHostile, ThrowingSinkLeavesReadableFile) {
  auto t = write_until_second_container_fails(true);
  ASSERT_EQ(t.failed_at, 4682u);
  EXPECT_EQ(t.bytes_after_failure, first_container_end);
  auto again = write_bytes(*t.s, make_object(86, 56, 9));
  ASSERT_FALSE(again.has_value());
  EXPECT_EQ(again.error().code, errc::io_error);
  EXPECT_NE(again.error().message.find("exception"), std::string::npos) << again.error().message;
  auto closed = t.s->close();
  ASSERT_FALSE(closed.has_value());
  EXPECT_EQ(closed.error().code, errc::io_error);
  EXPECT_EQ(read_le(t.s.bytes(), 0x10, 8), first_container_end);
  EXPECT_EQ(read_le(t.s.bytes(), 0x20, 4), 2340u);
  const auto out = blfx::test::read_all(t.s.bytes());
  expect_prefix(out, t.written, 2340);
  EXPECT_EQ(out.errors(), std::vector<errc>{errc::truncated});
}

// The last object counted is 16 bytes long: 0x38 = start + 0, not the time
// of an earlier timed object nor of the lost one (format-notes §3).
TEST(WriterHostile, TornLastCountedObjectShort) {
  writer_options o = stored();
  o.measurement_start = start_tuesday;
  auto s = make_sink_writer(o);
  ASSERT_TRUE(write_bytes(*s, timed_object(86, 56, 2, 1500000)).has_value());
  ASSERT_TRUE(write_bytes(*s, make_object(200, 16, 2)).has_value());
  ASSERT_TRUE(s->flush(flush_mode::container).has_value());
  ASSERT_TRUE(write_bytes(*s, timed_object(86, 56, 2, 5000000000, 3)).has_value());
  s.state->fail_write = s.state->writes;
  ASSERT_FALSE(s->flush(flush_mode::container).has_value());
  ASSERT_FALSE(s->close().has_value());
  EXPECT_EQ(read_le(s.bytes(), 0x20, 4), 2u);
  EXPECT_EQ(time_text(read_time(s.bytes(), 0x38)), time_text(start_tuesday));
  const auto out = blfx::test::read_all(s.bytes());
  EXPECT_TRUE(out.ended);
  EXPECT_EQ(out.objects(), 2u);
  EXPECT_TRUE(out.errors().empty());
}

// No object counted (the first container's write fails): 0x20 = 0, 0x38 =
// the start with its day of week recomputed, or zeros for a start that
// fails the check; 0x28 as set.
TEST(WriterHostile, TornNoObjectCounted) {
  struct row {
    system_time start;
    system_time want;
  };
  const row rows[] = {{system_time{2021, 3, 5, 9, 13, 14, 15, 678}, start_tuesday},
                      {system_time{2021, 13, 5, 9, 13, 14, 15, 678}, blfx::test::zero_time}};
  for (const row& r : rows) {
    SCOPED_TRACE(time_text(r.start));
    writer_options o = stored();
    o.measurement_start = r.start;
    auto s = make_sink_writer(o);
    ASSERT_TRUE(write_bytes(*s, timed_object(86, 56, 2, 1000000)).has_value());
    s.state->fail_write = s.state->writes;
    ASSERT_FALSE(s->flush(flush_mode::container).has_value());
    EXPECT_EQ(s.bytes().size(), 144u);
    ASSERT_FALSE(s->close().has_value());
    EXPECT_EQ(read_le(s.bytes(), 0x10, 8), 144u);
    EXPECT_EQ(read_le(s.bytes(), 0x20, 4), 0u);
    EXPECT_EQ(time_text(read_time(s.bytes(), 0x28)), time_text(r.start));
    EXPECT_EQ(time_text(read_time(s.bytes(), 0x38)), time_text(r.want));
  }
}

// A sink without truncate(): the torn bytes stay, and both the failing
// call's error and close()'s name the failed truncate. blfx still reads the
// objects before the torn container.
TEST(WriterHostile, CustomSinkWithoutTruncate) {
  auto s = make_sink_writer(stored(), false);
  ASSERT_TRUE(write_bytes(*s, make_object(86, 56, 1)).has_value());
  ASSERT_TRUE(s->flush(flush_mode::container).has_value());
  ASSERT_TRUE(write_bytes(*s, make_object(86, 56, 2)).has_value());
  s.state->fail_write = s.state->writes;
  auto f = s->flush(flush_mode::container);
  ASSERT_FALSE(f.has_value());
  EXPECT_EQ(f.error().code, errc::io_error);
  EXPECT_NE(f.error().message.find("truncat"), std::string::npos) << f.error().message;
  EXPECT_EQ(s.bytes().size(), 144u + 88u + 7u);  // the torn bytes kept
  auto c = s->close();
  ASSERT_FALSE(c.has_value());
  EXPECT_EQ(c.error().code, errc::io_error);
  EXPECT_NE(c.error().message.find("failing_sink: write failed"), std::string::npos) << c.error().message;
  EXPECT_NE(c.error().message.find("truncat"), std::string::npos) << c.error().message;
  EXPECT_EQ(read_le(s.bytes(), 0x10, 8), 144u + 88u);
  EXPECT_EQ(read_le(s.bytes(), 0x20, 4), 1u);
  const auto out = blfx::test::read_all(s.bytes());
  EXPECT_EQ(out.objects(), 1u);
}

// An object whose last byte is the first container's last byte counts once
// that container is written, which happens before the call that placed it
// returns.
TEST(WriterHostile, ObjectEndingAtContainerEndCounted) {
  auto s = make_sink_writer(stored());
  for (std::uint32_t i = 1; i <= 2048; ++i) {  // 2048 x 64 = 131072
    ASSERT_TRUE(write_bytes(*s, make_object(86, 64, i)).has_value());
  }
  EXPECT_EQ(s.bytes().size(), first_container_end);
  ASSERT_TRUE(write_bytes(*s, make_object(86, 64, 5000)).has_value());
  s.state->fail_write = s.state->writes;
  ASSERT_FALSE(s->flush(flush_mode::container).has_value());
  ASSERT_FALSE(s->close().has_value());
  EXPECT_EQ(read_le(s.bytes(), 0x20, 4), 2048u);
  const auto out = blfx::test::read_all(s.bytes());
  EXPECT_TRUE(out.ended);
  EXPECT_EQ(out.objects(), 2048u);
  EXPECT_TRUE(out.errors().empty());

  // The writer fails right after the call that wrote that container (a
  // failing sink flush): the object still counts.
  auto t = make_sink_writer(stored());
  for (std::uint32_t i = 1; i <= 2048; ++i) {
    ASSERT_TRUE(write_bytes(*t, make_object(86, 64, i)).has_value());
  }
  t.state->fail_flush = true;
  ASSERT_FALSE(t->flush(flush_mode::file).has_value());
  ASSERT_FALSE(t->close().has_value());
  EXPECT_EQ(read_le(t.bytes(), 0x20, 4), 2048u);
}

// An object whose pad crosses into the lost container still counts: its
// last byte is in the first container.
TEST(WriterHostile, PadCrossingContainerEndCounted) {
  auto s = make_sink_writer(stored());
  std::vector<std::vector<std::byte>> written;
  for (std::uint32_t i = 1; i <= 2047; ++i) {  // 2047 x 64 = 131008
    written.push_back(make_object(86, 64, i));
    ASSERT_TRUE(write_bytes(*s, written.back()).has_value());
  }
  written.push_back(make_object(72, 63, 9000));  // [131008, 131071), then 3 pad bytes
  ASSERT_TRUE(write_bytes(*s, written.back()).has_value());
  EXPECT_EQ(s.bytes().size(), first_container_end);
  s.state->fail_write = s.state->writes;
  ASSERT_FALSE(s->flush(flush_mode::container).has_value());
  ASSERT_FALSE(s->close().has_value());
  EXPECT_EQ(read_le(s.bytes(), 0x20, 4), 2048u);
  const auto out = blfx::test::read_all(s.bytes());
  EXPECT_TRUE(out.ended);
  expect_prefix(out, written, 2048);
}

// The second of two containers one write() emits fails, by an error or by a
// throw from the sink: the first stays, and the header counts the objects
// that end in it, 0x38 from the last of them (object 10, at 10 ms; §3).
TEST(WriterHostile, SecondContainerFailsInsideOneWrite) {
  for (const bool throw_instead : {false, true}) {
    SCOPED_TRACE(throw_instead ? "throwing sink" : "failing sink");
    writer_options o = stored();
    o.measurement_start = start_tuesday;
    auto s = make_sink_writer(o);
    std::vector<std::vector<std::byte>> written;
    for (std::uint32_t i = 1; i <= 10; ++i) {
      written.push_back(timed_object(86, 56, 2, std::uint64_t{i} * 1000000, i));
      ASSERT_TRUE(write_bytes(*s, written.back()).has_value());
    }
    s.state->fail_write = s.state->writes + 1;
    s.state->throw_instead = throw_instead;
    if (throw_instead) {
      EXPECT_THROW((void)write_bytes(*s, make_object(72, 300067, 77)), std::runtime_error);
    } else {
      auto r = write_bytes(*s, make_object(72, 300067, 77));
      ASSERT_FALSE(r.has_value());
      EXPECT_EQ(r.error().code, errc::io_error);
    }
    EXPECT_EQ(s.bytes().size(), first_container_end);
    ASSERT_FALSE(s->close().has_value());
    EXPECT_EQ(read_le(s.bytes(), 0x10, 8), first_container_end);
    EXPECT_EQ(read_le(s.bytes(), 0x20, 4), 10u);
    EXPECT_EQ(time_text(read_time(s.bytes(), 0x38)), time_text(system_time{2021, 3, 2, 9, 13, 14, 15, 688}));
    const auto out = blfx::test::read_all(s.bytes());
    expect_prefix(out, written, 10);
    EXPECT_EQ(out.errors(), std::vector<errc>{errc::truncated});
  }
}

// A failed writer whose header rewrite and sink flush fail at close too:
// close() returns the first error with both later failures named in its
// message.
TEST(WriterHostile, CloseNamesLaterFailures) {
  auto s = make_sink_writer(stored());
  ASSERT_TRUE(write_bytes(*s, make_object(86, 56, 1)).has_value());
  s.state->fail_write = s.state->writes;
  ASSERT_FALSE(s->flush(flush_mode::container).has_value());
  s.state->fail_write_at = true;
  s.state->fail_flush = true;
  auto c = s->close();
  ASSERT_FALSE(c.has_value());
  EXPECT_EQ(c.error().code, errc::io_error);
  const std::string m = c.error().message;
  EXPECT_EQ(m.find("failing_sink: write failed"), 0u) << m;
  EXPECT_NE(m.find("failing_sink: write_at failed"), std::string::npos) << m;
  EXPECT_NE(m.find("failing_sink: flush failed"), std::string::npos) << m;
  auto again = s->close();
  ASSERT_FALSE(again.has_value());
  EXPECT_EQ(again.error().message, m);

  // A writer that had not failed: the rewrite's error first, the flush's
  // named after it.
  auto t = make_sink_writer(stored());
  ASSERT_TRUE(write_bytes(*t, make_object(86, 56, 1)).has_value());
  t.state->fail_write_at = true;
  t.state->fail_flush = true;
  auto d = t->close();
  ASSERT_FALSE(d.has_value());
  EXPECT_EQ(d.error().code, errc::io_error);
  EXPECT_EQ(d.error().message.find("failing_sink: write_at failed"), 0u) << d.error().message;
  EXPECT_NE(d.error().message.find("failing_sink: flush failed"), std::string::npos) << d.error().message;
}

// A failing sink flush fails the writer too; the containers written stay
// counted.
TEST(WriterHostile, FlushFailureFailsWriter) {
  auto s = make_sink_writer(stored());
  for (std::uint32_t i = 1; i <= 3; ++i) {
    ASSERT_TRUE(write_bytes(*s, make_object(86, 56, i)).has_value());
  }
  s.state->fail_flush = true;
  auto f = s->flush(flush_mode::both);
  ASSERT_FALSE(f.has_value());
  EXPECT_EQ(f.error().code, errc::io_error);
  EXPECT_EQ(write_bytes(*s, make_object(86, 56, 4)).error().code, errc::io_error);
  ASSERT_FALSE(s->close().has_value());
  EXPECT_EQ(read_le(s.bytes(), 0x20, 4), 3u);
  const auto out = blfx::test::read_all(s.bytes());
  EXPECT_TRUE(out.ended);
  EXPECT_EQ(out.objects(), 3u);
}

// A failing sink flush with the current container held (flush_mode::file
// leaves it open) tears nothing: the writer is failed (later writes return
// the flush's error) but nothing is cut, and close() still writes the held
// container, so the file holds and counts the three objects; close()
// returns the flush's error. statistics() counts them before the close.
TEST(WriterHostile, FlushFailureKeepsHeldContainer) {
  auto s = make_sink_writer(stored());
  for (std::uint32_t i = 1; i <= 3; ++i) {
    ASSERT_TRUE(write_bytes(*s, make_object(86, 56, i)).has_value());
  }
  const std::size_t before = s.bytes().size();
  s.state->fail_flush = true;
  auto f = s->flush(flush_mode::file);
  ASSERT_FALSE(f.has_value());
  EXPECT_EQ(f.error().code, errc::io_error);
  EXPECT_EQ(f.error().message.find("truncat"), std::string::npos) << f.error().message;
  EXPECT_EQ(s.bytes().size(), before);  // nothing cut
  EXPECT_EQ(write_bytes(*s, make_object(86, 56, 4)).error().code, errc::io_error);
  EXPECT_EQ(s->statistics().object_count, 3u);
  s.state->fail_flush = false;
  auto c = s->close();
  ASSERT_FALSE(c.has_value());
  EXPECT_EQ(c.error().message, f.error().message);
  EXPECT_EQ(read_le(s.bytes(), 0x20, 4), 3u);
  const auto out = blfx::test::read_all(s.bytes());
  EXPECT_TRUE(out.ended);
  EXPECT_EQ(out.objects(), 3u);
  EXPECT_TRUE(out.errors().empty());
}

// A failing header rewrite is close()'s error, and a second close()
// returns it again.
TEST(WriterHostile, HeaderRewriteFailureReported) {
  auto s = make_sink_writer(stored());
  ASSERT_TRUE(write_bytes(*s, make_object(86, 56, 1)).has_value());
  s.state->fail_write_at = true;
  auto c = s->close();
  ASSERT_FALSE(c.has_value());
  EXPECT_EQ(c.error().code, errc::io_error);
  auto again = s->close();
  ASSERT_FALSE(again.has_value());
  EXPECT_EQ(again.error().message, c.error().message);
  // The provisional header stayed; the container was written: blfx reads it
  // as a file that was never closed.
  const auto out = blfx::test::read_all(s.bytes());
  EXPECT_TRUE(out.ended);
  EXPECT_EQ(out.objects(), 1u);
}

// A sink that throws while close() rewrites the header: the exception
// leaves close(), the writer stays unclosed and failed, and a second close()
// writes the header (every object counted: their container was written
// whole before the throw) and returns the failure.
TEST(WriterHostile, ThrowFromCloseThenCloseAgain) {
  auto s = make_sink_writer(stored());
  for (std::uint32_t i = 1; i <= 3; ++i) {
    ASSERT_TRUE(write_bytes(*s, make_object(86, 56, i)).has_value());
  }
  s.state->throw_write_at = true;
  EXPECT_THROW((void)s->close(), std::runtime_error);
  EXPECT_FALSE(s->statistics().closed);
  EXPECT_EQ(read_le(s.bytes(), 0x20, 4), 0u);  // still the provisional header
  s.state->throw_write_at = false;
  auto c = s->close();
  ASSERT_FALSE(c.has_value());
  EXPECT_EQ(c.error().code, errc::io_error);
  EXPECT_NE(c.error().message.find("exception"), std::string::npos) << c.error().message;
  EXPECT_TRUE(s->statistics().closed);
  EXPECT_EQ(read_le(s.bytes(), 0x10, 8), 144u + 200u);
  EXPECT_EQ(read_le(s.bytes(), 0x20, 4), 3u);
  auto again = s->close();
  ASSERT_FALSE(again.has_value());
  EXPECT_EQ(again.error().message, c.error().message);
  const auto out = blfx::test::read_all(s.bytes());
  EXPECT_TRUE(out.ended);
  EXPECT_EQ(out.objects(), 3u);
}
