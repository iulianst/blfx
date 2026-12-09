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

#include <blfx/options.hpp>
#include <blfx/reader.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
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

// The closing tail after a failure (docs/format-notes.md §8, §15). Every row
// writes three 56-byte objects at level 0: the data end is 344 (header 144,
// one container of osz 200, no pad); close() writes that container (the
// sink's write 1), the tail container (write 2: osz 148, ending at 492)
// and the empty final container (write 3: osz 32, ending at 524).
namespace {

constexpr std::uint64_t tail_data_end = 344;
constexpr std::uint64_t tail_end = 344 + 148;
constexpr std::uint64_t tail_file_end = 344 + 148 + 32;

std::vector<std::vector<std::byte>> three_objects() {
  return {timed_object(86, 56, 2, 1000, 1), timed_object(86, 56, 2, 2000, 2), timed_object(86, 56, 2, 3000, 3)};
}

void write_three(blfx::writer& w) {
  for (const auto& o : three_objects()) {
    ASSERT_TRUE(write_bytes(w, o).has_value());
  }
}

// The header describes the data alone: no tail claimed, 0x10 as given,
// 0x18 the data's (144 + 200), three objects.
void expect_tailless_header(const std::vector<std::byte>& f, std::uint64_t file_length) {
  EXPECT_EQ(read_le(f, 0x48, 8), 0u);
  EXPECT_EQ(read_le(f, 0x50, 4), 0u);
  EXPECT_EQ(read_le(f, 0x54, 4), 0u);
  EXPECT_EQ(read_le(f, 0x10, 8), file_length);
  EXPECT_EQ(read_le(f, 0x18, 8), tail_data_end);
  EXPECT_EQ(read_le(f, 0x20, 4), 3u);
}

bool all_zero(const std::vector<std::byte>& f, std::uint64_t from, std::uint64_t to) {
  if (to > f.size()) {
    return false;
  }
  for (std::uint64_t i = from; i < to; ++i) {
    if (f[static_cast<std::size_t>(i)] != std::byte{0}) {
      return false;
    }
  }
  return true;
}

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

std::size_t occurrences(const std::string& text, const std::string& part) {
  std::size_t n = 0;
  for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) {
    ++n;
  }
  return n;
}

// Reads `f` (strict, or recovering) and returns the types of the objects
// read, with the first error's code and offset.
struct read_types {
  std::vector<std::uint32_t> types;
  std::optional<blfx::errc> first_error;
  std::uint64_t first_error_offset = 0;
};
read_types types_read(const std::vector<std::byte>& f, bool recover) {
  blfx::reader_options o;
  o.recovery = recover ? blfx::recovery_mode::recover : blfx::recovery_mode::strict;
  const auto out = blfx::test::read_all(f, o, 50);
  read_types t;
  for (const auto& e : out.events) {
    if (e.is_error) {
      if (!t.first_error) {
        t.first_error = e.error.code;
        t.first_error_offset = e.error.file_offset;
      }
    } else {
      t.types.push_back(e.type);
    }
  }
  return t;
}

const std::vector<std::uint32_t> data_types = {86, 86, 86};

}  // namespace

// A writer failed by a sink write error writes no tail: 0x48..0x57 zero.
TEST(WriterHostile, TailNotWrittenAfterFailure) {
  auto s = make_sink_writer(stored());
  write_three(*s);
  s.state->fail_write = 1;  // the data container close() writes
  ASSERT_FALSE(s->close().has_value());
  EXPECT_EQ(read_le(s.bytes(), 0x48, 8), 0u);
  EXPECT_EQ(read_le(s.bytes(), 0x50, 4), 0u);
  EXPECT_EQ(read_le(s.bytes(), 0x54, 4), 0u);
  EXPECT_EQ(s.bytes().size(), 144u);  // cut back to the header
}

// A sink write failing for the tail container, or (separately) for the
// final container: the sink is cut back to the data end, the header
// describes the data alone, and close() names the step.
TEST(WriterHostile, TailWriteFailsCutBack) {
  for (const int call : {2, 3}) {
    SCOPED_TRACE(call);
    auto s = make_sink_writer(stored());
    write_three(*s);
    s.state->fail_write = call;
    const auto r = s->close();
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, errc::io_error);
    EXPECT_TRUE(contains(r.error().message, "writing the closing tail")) << r.error().message;
    ASSERT_EQ(s.bytes().size(), tail_data_end);
    expect_tailless_header(s.bytes(), tail_data_end);
    EXPECT_EQ(types_read(s.bytes(), false).types, data_types);
    EXPECT_EQ(s->statistics().file_length, tail_data_end);
    EXPECT_EQ(s->statistics().tail_offset, 0u);
  }
}

// A sink that throws while the tail is written: close() propagates it; a
// second close() cuts the file back to the data end and writes the
// tail-less header; its error is the interruption, at the data end.
namespace {
void expect_throw_then_cut(blfx::test::sink_writer& s) {
  EXPECT_THROW((void)s->close(), std::runtime_error);
  const auto r = s->close();
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().file_offset, tail_data_end);
  EXPECT_TRUE(contains(r.error().message, "interrupted")) << r.error().message;
  ASSERT_EQ(s.bytes().size(), tail_data_end);
  expect_tailless_header(s.bytes(), tail_data_end);
  EXPECT_EQ(types_read(s.bytes(), false).types, data_types);
}
}  // namespace

TEST(WriterHostile, TailWriteThrowsCutBack_Tail) {
  auto s = make_sink_writer(stored());
  write_three(*s);
  s.state->fail_write = 2;
  s.state->throw_instead = true;
  expect_throw_then_cut(s);
}

TEST(WriterHostile, TailWriteThrowsCutBack_Final) {
  auto s = make_sink_writer(stored());
  write_three(*s);
  s.state->fail_write = 3;
  s.state->throw_instead = true;
  expect_throw_then_cut(s);
}

TEST(WriterHostile, TailWriteThrowsCutBack_Header) {
  auto s = make_sink_writer(stored());
  write_three(*s);
  s.state->tear[0] = {0, 0, true};  // the header rewrite after both regions throws
  expect_throw_then_cut(s);
}

// A flush that throws after a good header rewrite: the tail stays. (i) A
// second close() rewrites the same header, with the tail, and returns the
// interruption; (ii) under the destructor alone the file is whole, its
// header naming the tail.
TEST(WriterHostile, FlushThrowAfterTailKeepsIt) {
  {
    auto s = make_sink_writer(stored());
    write_three(*s);
    s.state->throw_flush_call = 0;
    EXPECT_THROW((void)s->close(), std::runtime_error);
    const auto r = s->close();
    ASSERT_FALSE(r.has_value());
    EXPECT_TRUE(contains(r.error().message, "interrupted")) << r.error().message;
    const auto& f = s.bytes();
    ASSERT_EQ(f.size(), tail_file_end);
    EXPECT_EQ(read_le(f, 0x10, 8), tail_file_end);
    EXPECT_EQ(read_le(f, 0x48, 8), tail_data_end);
    EXPECT_EQ(read_le(f, 0x50, 4), 148u);
    EXPECT_EQ(read_le(f, 0x54, 4), 32u);
  }
  {
    auto s = make_sink_writer(stored());
    write_three(*s);
    s.state->throw_flush_call = 0;
    s.w.reset();
    const auto& f = s.state->bytes;
    ASSERT_EQ(f.size(), tail_file_end);
    EXPECT_EQ(read_le(f, 0x10, 8), s.state->size);
    EXPECT_EQ(read_le(f, 0x48, 8), tail_data_end);
    auto r = blfx::reader::open(blfx::make_memory_source(f));
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r.value().info().tail, blfx::tail_status::valid);
  }
}

// A sink that cannot truncate (byte_sink's default): after a failure while
// the tail is written, the region containers written whole are overwritten
// with zeros, so no reader of blfx takes them for data (docs/format-notes.md
// §8). (a) The final container's write fails (an error): the tail
// container [344, 492) and the final one [492, 524) are zeroed, the header tail-less with 0x10 = 344; a
// strict read returns the data objects, then corrupt_container at 344, a
// recovering read the same objects. The 7 bytes the failed write left past
// the sink's size are overwritten too: the zeros run to the end of the
// final container that write reached for, [344, 524), 180 bytes.
TEST(WriterHostile, TailKeptBytesZeroed_A) {
  auto s = make_sink_writer(stored(), false);
  write_three(*s);
  s.state->fail_write = 3;
  const auto r = s->close();
  ASSERT_FALSE(r.has_value());
  EXPECT_TRUE(contains(r.error().message, "writing the closing tail")) << r.error().message;
  EXPECT_TRUE(contains(r.error().message, "truncating the sink to the last whole container (344 bytes) failed"))
      << r.error().message;
  EXPECT_TRUE(contains(r.error().message, "the 180 bytes after it were overwritten or filled with zeros"))
      << r.error().message;
  const auto& f = s.bytes();
  ASSERT_EQ(f.size(), tail_file_end);
  EXPECT_TRUE(all_zero(f, tail_data_end, tail_file_end));
  expect_tailless_header(f, tail_data_end);
  const auto strict = types_read(f, false);
  EXPECT_EQ(strict.types, data_types);
  ASSERT_TRUE(strict.first_error.has_value());
  EXPECT_EQ(*strict.first_error, errc::corrupt_container);
  EXPECT_EQ(strict.first_error_offset, tail_data_end);
  EXPECT_EQ(types_read(f, true).types, data_types);
}

// (b) The same write throwing, then a second close(): it writes the header
// only (the zeros are not written again), and its error is the
// interruption with the failed truncate and the overwrite named.
TEST(WriterHostile, TailKeptBytesZeroed_B) {
  auto s = make_sink_writer(stored(), false);
  write_three(*s);
  s.state->fail_write = 3;
  s.state->throw_instead = true;
  EXPECT_THROW((void)s->close(), std::runtime_error);
  const int rewrites = s.state->rewrites;
  const auto r = s->close();
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(s.state->rewrites, rewrites + 1);
  EXPECT_TRUE(contains(r.error().message, "interrupted")) << r.error().message;
  EXPECT_FALSE(contains(r.error().message, "writing the closing tail")) << r.error().message;
  EXPECT_TRUE(contains(r.error().message, "truncating the sink")) << r.error().message;
  EXPECT_TRUE(contains(r.error().message, "overwritten or filled with zeros")) << r.error().message;
  const auto& f = s.bytes();
  EXPECT_TRUE(all_zero(f, tail_data_end, tail_end));
  expect_tailless_header(f, tail_data_end);
  EXPECT_EQ(types_read(f, false).types, data_types);
  EXPECT_EQ(types_read(f, true).types, data_types);
}

// (c) As (a), every write_at at offset 144 or more failing (only the
// header's rewrites, at 0, succeed): the tail container is kept whole. The
// header is tail-less with 0x10 = 0 (the reader reports the file not
// closed; the writer's statistics keep closed), and the error names the
// overwrite's failure. blfx's reader still reads the kept tail container as
// data: the accepted residual of a sink whose cut and overwrite both fail,
// pinned here so a change to it shows.
TEST(WriterHostile, TailKeptBytesZeroed_C) {
  auto s = make_sink_writer(stored(), false);
  write_three(*s);
  s.state->fail_write = 3;
  s.state->fail_write_at_from = 144;
  const auto r = s->close();
  ASSERT_FALSE(r.has_value());
  EXPECT_TRUE(contains(r.error().message, "overwriting the 180 bytes after it with zeros failed (0 written)"))
      << r.error().message;
  const auto& f = s.bytes();
  EXPECT_FALSE(all_zero(f, tail_data_end, tail_end));
  expect_tailless_header(f, 0);
  EXPECT_TRUE(s->statistics().closed);
  EXPECT_EQ(s->statistics().file_length, 0u);
  auto opened = blfx::reader::open(blfx::make_memory_source(f));
  ASSERT_TRUE(opened.has_value());
  EXPECT_FALSE(opened.value().info().closed);
  EXPECT_EQ(types_read(f, false).types, (std::vector<std::uint32_t>{86, 86, 86, 115, 115}));
}

// (g) A region container whose write fails after the whole container and
// its pad reached the file (past the sink's size, as a file write can):
// the tail region's [344, 492), or the final region's container holding
// an attribute [492, 584). The sink cannot be cut, so everything from the
// data's end to the end of that container is overwritten with zeros (the
// part past the sink's size appended): neither a strict nor a recovering
// read returns a tail or attribute object as data.
TEST(WriterHostile, TailKeptBytesZeroed_G) {
  for (const int failing : {2, 3}) {
    SCOPED_TRACE(failing);
    auto s = make_sink_writer(stored(), false);
    write_three(*s);
    ASSERT_TRUE(s->set_comment_attribute(u"N1", u"V1").has_value());
    s.state->fail_write = failing;
    s.state->kept = std::size_t{1} << 20;  // the whole container and its pad
    const auto r = s->close();
    ASSERT_FALSE(r.has_value());
    const std::uint64_t end = failing == 2 ? tail_end : tail_file_end + 60;
    EXPECT_TRUE(contains(r.error().message, "the " + std::to_string(end - tail_data_end) +
                                                " bytes after it were overwritten or filled with zeros"))
        << r.error().message;
    const auto& f = s.bytes();
    ASSERT_EQ(f.size(), end);
    EXPECT_TRUE(all_zero(f, tail_data_end, end));
    expect_tailless_header(f, tail_data_end);
    EXPECT_EQ(types_read(f, false).types, data_types);
    EXPECT_EQ(types_read(f, true).types, data_types);
  }
}

namespace {

// A sink with no working truncate whose failures are scripted: the write()
// call numbered `append_fails` fails without writing, or throws (before
// writing with `throw_before`, after writing with `throw_after`);
// truncate() fails, and
// with `shrink` first cuts the sink to `shrink` bytes below the size asked.
class scripted_sink : public blfx::byte_sink {
public:
  explicit scripted_sink(std::shared_ptr<blfx::test::sink_state> s) : s_(s), inner_(std::move(s)) {}
  int append_fails = -1;
  bool throw_before = false;
  bool throw_after = false;
  std::uint64_t shrink = 0;
  blfx::result<void> write(std::span<const std::byte> d) override {
    if (s_->writes == append_fails) {
      if (throw_after) {
        (void)inner_.write(d);
        throw std::runtime_error("scripted_sink: write threw after writing");
      }
      ++s_->writes;
      if (throw_before) {
        throw std::runtime_error("scripted_sink: write threw");
      }
      return blfx::test::failed(blfx::error{errc::io_error, 0, 0, 0, false, "scripted_sink: write failed"});
    }
    return inner_.write(d);
  }
  blfx::result<void> write_at(std::uint64_t o, std::span<const std::byte> d) override { return inner_.write_at(o, d); }
  blfx::result<void> flush() override { return inner_.flush(); }
  blfx::result<void> truncate(std::uint64_t n) override {
    ++s_->truncates;
    if (shrink != 0 && n >= shrink) {
      s_->size = n - shrink;
      s_->bytes.resize(static_cast<std::size_t>(s_->size));
    }
    return blfx::test::failed(blfx::error{errc::io_error, n, 0, 0, false, "scripted_sink: truncate failed"});
  }
  std::uint64_t size() const noexcept override { return inner_.size(); }

private:
  std::shared_ptr<blfx::test::sink_state> s_;
  blfx::test::failing_sink inner_;
};

}  // namespace

// (h) A truncate that cuts the sink below the data's end and then fails:
// the bytes to overwrite start past the sink's end, so the overwrite stops
// at once, appends nothing (an append would land below the data's end) and
// the removal stays kept; a second close() appends nothing either.
TEST(WriterHostile, TailKeptBytesZeroed_H) {
  auto state = std::make_shared<blfx::test::sink_state>();
  auto owned = std::make_unique<scripted_sink>(state);
  owned->shrink = 16;
  auto s = blfx::test::make_sink_writer_over(state, std::move(owned), stored());
  write_three(*s);
  s.state->fail_write = 3;  // the final container
  const auto r = s->close();
  ASSERT_FALSE(r.has_value());
  EXPECT_TRUE(contains(r.error().message, "overwriting the 180 bytes after it with zeros failed (0 written): the sink "
                                          "ends before the bytes to overwrite"))
      << r.error().message;
  EXPECT_EQ(s.state->writes, 4);  // header, data, tail, final: no append
  EXPECT_EQ(s.state->size, tail_data_end - 16);
  // A second close() appends nothing either.
  const auto again = s->close();
  ASSERT_FALSE(again.has_value());
  EXPECT_TRUE(contains(again.error().message, "the sink ends before the bytes to overwrite")) << again.error().message;
  EXPECT_EQ(s.state->writes, 4);
  EXPECT_EQ(s.state->size, tail_data_end - 16);
}

// (i) The overwrite's append failing: [344, 492) is overwritten in place,
// then the 32-byte append past the sink's size fails (148 of 180 written).
// The same append throwing instead, before or after its bytes land: the
// second close() resumes from the sink's size it finds, so the file ends at
// 524, zero after 344, whether the first append landed or not (no second
// append).
TEST(WriterHostile, TailKeptBytesZeroed_I) {
  {
    SCOPED_TRACE("fails");
    auto state = std::make_shared<blfx::test::sink_state>();
    auto owned = std::make_unique<scripted_sink>(state);
    owned->append_fails = 4;
    auto s = blfx::test::make_sink_writer_over(state, std::move(owned), stored());
    write_three(*s);
    s.state->fail_write = 3;
    const auto r = s->close();
    ASSERT_FALSE(r.has_value());
    EXPECT_TRUE(contains(r.error().message, "overwriting the 180 bytes after it with zeros failed (148 written)"))
        << r.error().message;
    EXPECT_EQ(s.state->size, tail_end);
    EXPECT_TRUE(all_zero(s.bytes(), tail_data_end, tail_end));
  }
  for (const bool landed : {false, true}) {
    SCOPED_TRACE(landed ? "throws after writing" : "throws before writing");
    auto state = std::make_shared<blfx::test::sink_state>();
    auto owned = std::make_unique<scripted_sink>(state);
    owned->append_fails = 4;
    owned->throw_before = !landed;
    owned->throw_after = landed;
    auto s = blfx::test::make_sink_writer_over(state, std::move(owned), stored());
    write_three(*s);
    s.state->fail_write = 3;
    EXPECT_THROW((void)s->close(), std::runtime_error);
    const auto r = s->close();
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(s.state->size, tail_file_end);
    ASSERT_EQ(s.bytes().size(), tail_file_end);
    EXPECT_TRUE(all_zero(s.bytes(), tail_data_end, tail_file_end));
    expect_tailless_header(s.bytes(), tail_data_end);
  }
}

// (d) As (b) with a truncate that throws on every call: right after the
// first close() throws, the tail container is zeroed and the header is
// still the provisional one (no rewrite was reached).
TEST(WriterHostile, TailKeptBytesZeroed_D) {
  auto state = std::make_shared<blfx::test::sink_state>();
  auto s = blfx::test::make_sink_writer_over(state, std::make_unique<blfx::test::throwing_truncate_sink>(state),
                                             stored());
  write_three(*s);
  s.state->fail_write = 3;
  s.state->throw_instead = true;
  EXPECT_THROW((void)s->close(), std::runtime_error);
  const auto f = s.bytes();
  EXPECT_TRUE(all_zero(f, tail_data_end, tail_end));
  EXPECT_EQ(read_le(f, 0x10, 8), 0u);
  EXPECT_EQ(read_le(f, 0x48, 8), 0u);
  EXPECT_EQ(types_read(f, false).types, data_types);
  EXPECT_EQ(types_read(f, true).types, data_types);
  EXPECT_THROW((void)s->close(), std::runtime_error);
}

// (e) As (a), the overwrite's first write writing 16 bytes and then
// failing: those 16 bytes are zero, the rest of the tail container intact;
// the header (the next write_at) tail-less with 0x10 = 0; strict and
// recovering reads return the data objects only (the zeroed container
// header stops the strict read; the tail's objects hold no container
// header for the recovering search).
TEST(WriterHostile, TailKeptBytesZeroed_E) {
  auto s = make_sink_writer(stored(), false);
  write_three(*s);
  s.state->fail_write = 3;
  s.state->tear[0] = {0, 16, false};
  const auto r = s->close();
  ASSERT_FALSE(r.has_value());
  EXPECT_TRUE(contains(r.error().message, "overwriting the 180 bytes after it with zeros failed (0 written)"))
      << r.error().message;
  const auto& f = s.bytes();
  EXPECT_TRUE(all_zero(f, tail_data_end, tail_data_end + 16));
  EXPECT_EQ(read_le(f, tail_data_end + 32, 4), 0x4A424F4Cu);  // the first tail object, intact
  expect_tailless_header(f, 0);
  EXPECT_TRUE(s->statistics().closed);
  auto opened = blfx::reader::open(blfx::make_memory_source(f));
  ASSERT_TRUE(opened.has_value());
  EXPECT_FALSE(opened.value().info().closed);
  const auto strict = types_read(f, false);
  EXPECT_EQ(strict.types, data_types);
  ASSERT_TRUE(strict.first_error.has_value());
  EXPECT_EQ(*strict.first_error, errc::corrupt_container);
  EXPECT_EQ(strict.first_error_offset, tail_data_end);
  EXPECT_EQ(types_read(f, true).types, data_types);
}

// (f) As (d), the overwrite's first write writing 16 bytes and then
// failing: the first close() throws with the overwrite stopped; the second
// (its truncate throws again) resumes it from the data end and throws: the
// whole tail container is zero.
TEST(WriterHostile, TailKeptBytesZeroed_F) {
  auto state = std::make_shared<blfx::test::sink_state>();
  auto s = blfx::test::make_sink_writer_over(state, std::make_unique<blfx::test::throwing_truncate_sink>(state),
                                             stored());
  write_three(*s);
  s.state->fail_write = 3;
  s.state->throw_instead = true;
  s.state->tear[0] = {0, 16, false};
  EXPECT_THROW((void)s->close(), std::runtime_error);
  EXPECT_FALSE(all_zero(s.bytes(), tail_data_end, tail_end));
  EXPECT_THROW((void)s->close(), std::runtime_error);
  EXPECT_TRUE(all_zero(s.bytes(), tail_data_end, tail_end));
}

// The destructor and the move assignment call a close() that threw once
// more: the header rewrite after the regions writes 0x50 bytes and throws;
// the second call cuts the sink back and writes the tail-less header over
// the torn one.
TEST(WriterHostile, SingleCloseRetriesAfterThrow) {
  {
    SCOPED_TRACE("destructor");
    auto s = make_sink_writer(stored());
    write_three(*s);
    s.state->tear[0] = {0, 0x50, true};
    s.w.reset();
    ASSERT_EQ(s.state->size, tail_data_end);
    expect_tailless_header(s.state->bytes, tail_data_end);
  }
  {
    SCOPED_TRACE("move assignment");
    auto s = make_sink_writer(stored());
    write_three(*s);
    s.state->tear[0] = {0, 0x50, true};
    auto other = make_sink_writer(stored());
    *s.w = std::move(*other.w);
    ASSERT_EQ(s.state->size, tail_data_end);
    expect_tailless_header(s.state->bytes, tail_data_end);
  }
}

// The header rewrite failing (an error) after the regions: the sink is cut
// back to the data end, the rewrite's error returned (named once), and the
// tail-less header written once more; statistics() describe the cut file.
// When that second write fails too, its error is named after the first.
TEST(WriterHostile, HeaderRewriteFailsAfterTail) {
  {
    auto s = make_sink_writer(stored());
    write_three(*s);
    s.state->tear[0] = {0, 0x50, false};  // writes 0x50 bytes of the header naming the tail
    const auto r = s->close();
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(occurrences(r.error().message, "failing_sink: write_at tore"), 1u) << r.error().message;
    EXPECT_FALSE(contains(r.error().message, "after the cut")) << r.error().message;
    ASSERT_EQ(s.bytes().size(), tail_data_end);
    expect_tailless_header(s.bytes(), tail_data_end);
    const blfx::file_info fi = s->statistics();
    EXPECT_EQ(fi.file_length, tail_data_end);
    EXPECT_EQ(fi.uncompressed_size, tail_data_end);
    EXPECT_EQ(fi.tail_offset, 0u);
  }
  {
    auto s = make_sink_writer(stored());
    write_three(*s);
    s.state->tear[0] = {0, 0x50, false};
    s.state->tear[1] = {1, 0, false};
    const auto r = s->close();
    ASSERT_FALSE(r.has_value());
    EXPECT_TRUE(contains(r.error().message, "rewriting the file header after the cut failed")) << r.error().message;
    EXPECT_EQ(s.bytes().size(), tail_data_end);
  }
}

// The same with a sink that cannot truncate: the tail and final containers
// are overwritten with zeros, and blfx's reader (strict and recovering)
// returns the data objects only.
TEST(WriterHostile, HeaderRewriteFailsAfterTail_NoTruncate) {
  auto s = make_sink_writer(stored(), false);
  write_three(*s);
  s.state->tear[0] = {0, 0, false};
  const auto r = s->close();
  ASSERT_FALSE(r.has_value());
  const auto& f = s.bytes();
  ASSERT_EQ(s.state->size, tail_file_end);
  EXPECT_TRUE(all_zero(f, tail_data_end, tail_file_end));
  expect_tailless_header(f, tail_data_end);
  EXPECT_EQ(types_read(f, false).types, data_types);
  EXPECT_EQ(types_read(f, true).types, data_types);
}

// statistics() from a sink callback while close() writes the tail: during
// the tail container's write and during the final container's (the tail
// container then written), the data alone (0x10 the data end, 0x18 its
// containers, tail fields 0, the held tail payload not counted); during the
// header rewrite after the regions, the header being written (tail fields
// set, 0x10 the whole file).
namespace {
class asking_sink : public blfx::test::failing_sink {
public:
  using failing_sink::failing_sink;
  blfx::writer* w = nullptr;
  int ask_at_write = -1;
  std::optional<blfx::file_info> during_write;
  std::optional<blfx::file_info> during_next_write;
  std::optional<blfx::file_info> during_write_at;
  int writes_seen = 0;
  blfx::result<void> write(std::span<const std::byte> d) override {
    if (w != nullptr) {
      const int at = writes_seen++;
      if (at == ask_at_write) {
        during_write = w->statistics();
      } else if (at == ask_at_write + 1) {
        during_next_write = w->statistics();
      }
    }
    return failing_sink::write(d);
  }
  blfx::result<void> write_at(std::uint64_t o, std::span<const std::byte> d) override {
    if (w != nullptr && !during_write_at) {
      during_write_at = w->statistics();
    }
    return failing_sink::write_at(o, d);
  }
};
}  // namespace

TEST(WriterHostile, StatisticsDuringTail) {
  auto state = std::make_shared<blfx::test::sink_state>();
  auto owned = std::make_unique<asking_sink>(state);
  asking_sink* sink = owned.get();
  auto s = blfx::test::make_sink_writer_over(state, std::move(owned), stored());
  write_three(*s);
  sink->w = &*s;
  sink->writes_seen = 1;   // the header was write 0
  sink->ask_at_write = 2;  // the tail container, then the final container
  ASSERT_TRUE(s->close().has_value());
  ASSERT_TRUE(sink->during_write.has_value());
  EXPECT_EQ(sink->during_write->file_length, tail_data_end);
  EXPECT_EQ(sink->during_write->uncompressed_size, tail_data_end);
  EXPECT_EQ(sink->during_write->tail_offset, 0u);
  EXPECT_EQ(sink->during_write->tail_length, 0u);
  EXPECT_EQ(sink->during_write->final_length, 0u);
  ASSERT_TRUE(sink->during_next_write.has_value());
  EXPECT_EQ(sink->during_next_write->file_length, tail_data_end);
  EXPECT_EQ(sink->during_next_write->uncompressed_size, tail_data_end);
  EXPECT_EQ(sink->during_next_write->tail_offset, 0u);
  ASSERT_TRUE(sink->during_write_at.has_value());
  EXPECT_EQ(sink->during_write_at->file_length, tail_file_end);
  EXPECT_EQ(sink->during_write_at->tail_offset, tail_data_end);
  EXPECT_EQ(sink->during_write_at->tail_length, 148u);
  EXPECT_EQ(sink->during_write_at->final_length, 32u);
}

// Comment attributes are written only with a closing tail
// (docs/format-notes.md §15): a writer that fails writes none, and close()'s
// error names them as not written: (a) failed before close() (the data
// container's write fails): a set after the failure is refused with it;
// (b) the final container's write fails, the sink cut back to the data. (c)
// Once the header naming the tail is on disk, a later failure (the flush
// throws) keeps them: the file lists the attribute and the error does not
// name it.
TEST(WriterHostile, NoAttributesAfterFailure) {
  {
    SCOPED_TRACE("a");
    auto s = make_sink_writer(stored());
    write_three(*s);
    ASSERT_TRUE(s->set_comment_attribute(u"N1", u"V1").has_value());
    s.state->fail_write = 1;
    const auto flushed = s->flush(flush_mode::container);
    ASSERT_FALSE(flushed.has_value());
    // A set on the failed writer: its failure, nothing stored.
    const auto later = s->set_comment_attribute(u"M", u"x");
    ASSERT_FALSE(later.has_value());
    EXPECT_EQ(later.error().code, flushed.error().code);
    EXPECT_EQ(later.error().message, flushed.error().message);
    const auto r = s->close();
    ASSERT_FALSE(r.has_value());
    EXPECT_TRUE(contains(r.error().message, "the 1 comment attribute(s) set were not written")) << r.error().message;
    EXPECT_EQ(read_le(s.bytes(), 0x48, 8), 0u);
    EXPECT_EQ(read_le(s.bytes(), 0x54, 4), 0u);
    EXPECT_EQ(s.bytes().size(), 144u);
  }
  {
    SCOPED_TRACE("b");
    auto s = make_sink_writer(stored());
    write_three(*s);
    ASSERT_TRUE(s->set_comment_attribute(u"N1", u"V1").has_value());
    s.state->fail_write = 3;  // the final container
    const auto r = s->close();
    ASSERT_FALSE(r.has_value());
    EXPECT_TRUE(contains(r.error().message, "writing the closing tail")) << r.error().message;
    EXPECT_TRUE(contains(r.error().message, "the 1 comment attribute(s) set were not written")) << r.error().message;
    ASSERT_EQ(s.bytes().size(), tail_data_end);
    expect_tailless_header(s.bytes(), tail_data_end);
    EXPECT_EQ(types_read(s.bytes(), false).types, data_types);
  }
  {
    SCOPED_TRACE("c");
    auto s = make_sink_writer(stored());
    write_three(*s);
    ASSERT_TRUE(s->set_comment_attribute(u"N1", u"V1").has_value());
    s.state->throw_flush_call = 0;
    EXPECT_THROW((void)s->close(), std::runtime_error);
    const auto r = s->close();
    ASSERT_FALSE(r.has_value());
    EXPECT_FALSE(contains(r.error().message, "comment attribute")) << r.error().message;
    auto opened = blfx::reader::open(blfx::make_memory_source(s.bytes()));
    ASSERT_TRUE(opened.has_value());
    EXPECT_EQ(opened.value().info().tail, blfx::tail_status::valid);
    EXPECT_EQ(opened.value().tail().comment_attributes().size(), 1u);
  }
}

// Metadata documents are listed only by a closing tail: a writer that
// fails before the tail is on disk names them in close()'s error, (a)
// failed before close(), (b) the final container's write failing; (c) with
// the header naming the tail on disk (the flush throws) they are listed
// and not named.
TEST(WriterHostile, UnlistedDocumentsNamed) {
  const std::vector<std::byte> document(10, std::byte{'d'});
  for (const char c : {'a', 'b', 'c'}) {
    SCOPED_TRACE(c);
    auto s = make_sink_writer(stored());
    write_three(*s);
    ASSERT_TRUE(s->write_metadata(document, 1).has_value());
    ASSERT_TRUE(s->write_metadata(document, 2).has_value());
    if (c == 'a') {
      s.state->fail_write = s.state->writes;
      ASSERT_FALSE(s->flush(flush_mode::container).has_value());
    } else if (c == 'b') {
      s.state->fail_write = s.state->writes + 2;  // the data container, the tail, then the final one
    } else {
      s.state->throw_flush_call = s.state->flushes;
      EXPECT_THROW((void)s->close(), std::runtime_error);
    }
    const auto r = s->close();
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(contains(r.error().message, "the 2 metadata document(s) written are not listed (any of their chunks "
                                          "still in the data read as type-65 objects)"),
              c != 'c')
        << r.error().message;
  }
}

// The accepted residual of a sink whose cut and overwrite both fail, with
// an attribute in the final container (osz 92 at [492, 584)): the sink has
// no truncate; the header rewrite after the regions fails (write_at call
// 0), the overwrite's first write (call 1) writes 16 bytes and fails, the
// second header rewrite (call 2) works. The region containers are kept,
// the header tail-less with 0x10 = 0: blfx's reader reports the file not
// closed (the writer's statistics keep closed); a strict read returns the
// data objects, then corrupt_container at the data end; a recovering read
// returns them, then the attribute's type-65 object from the whole final
// container.
TEST(WriterHostile, AttributesKeptAfterFailedFill) {
  auto s = make_sink_writer(stored(), false);
  write_three(*s);
  ASSERT_TRUE(s->set_comment_attribute(u"N1", u"V1").has_value());
  s.state->tear[0] = {0, 0, false};
  s.state->tear[1] = {1, 16, false};
  const auto r = s->close();
  ASSERT_FALSE(r.has_value());
  EXPECT_TRUE(contains(r.error().message, "overwriting the 240 bytes after it with zeros failed (0 written)"))
      << r.error().message;
  EXPECT_TRUE(contains(r.error().message, "the 1 comment attribute(s) set are not part of the file's closing tail"))
      << r.error().message;
  const auto& f = s.bytes();
  ASSERT_EQ(s.state->size, tail_file_end + 60);
  EXPECT_TRUE(all_zero(f, tail_data_end, tail_data_end + 16));
  EXPECT_EQ(read_le(f, tail_end, 4), 0x4A424F4Cu);  // the final container, whole
  expect_tailless_header(f, 0);
  EXPECT_TRUE(s->statistics().closed);
  EXPECT_EQ(s->statistics().file_length, 0u);
  auto opened = blfx::reader::open(blfx::make_memory_source(f));
  ASSERT_TRUE(opened.has_value());
  EXPECT_FALSE(opened.value().info().closed);
  const auto strict = types_read(f, false);
  EXPECT_EQ(strict.types, data_types);
  ASSERT_TRUE(strict.first_error.has_value());
  EXPECT_EQ(*strict.first_error, errc::corrupt_container);
  EXPECT_EQ(strict.first_error_offset, tail_data_end);
  EXPECT_EQ(types_read(f, true).types, (std::vector<std::uint32_t>{86, 86, 86, 65}));
}
