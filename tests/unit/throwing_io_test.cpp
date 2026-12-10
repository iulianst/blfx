// What a byte_sink or byte_source that throws leaves behind (blfx/writer.hpp,
// blfx/reader.hpp, blfx/io.hpp). The exception propagates out of the call.
// A writer is then failed, exactly as after an I/O error ("interrupted by
// an exception"): the sink is cut back to the end of the last container
// written whole, later writes and flushes return that error, and close()
// still rewrites the header to describe the containers kept; a throw from
// close() leaves the writer unclosed, and close() again finishes it and
// returns the failure. A reader whose next() or seek_time() throws is left
// as it was before the call (views excepted): the same call made again
// once the source stops throwing gives what it would have given without
// the throw, so no object is lost or read twice, and a seek that throws
// keeps a pending peek() or skip(). A skip() that throws is not undone: it
// stays pending, and the next call finishes it (one object passed over,
// not two) before doing its own work. Every read of the source is made to
// throw in turn. Public API only.
#include "blf_builder.hpp"
#include "failing_sink.hpp"
#include "object_read.hpp"
#include "writer_helpers.hpp"

#include <blfx/io.hpp>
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
#include <vector>

namespace {

using blfx::errc;
using blfx::flush_mode;
using blfx::test::make_object;
using blfx::test::read_le;
using blfx::test::write_bytes;
using bytes = std::vector<std::byte>;

blfx::writer_options stored() {
  blfx::writer_options o;
  o.compression_level = 0;
  return o;
}

// A writer at level 0 that has written A (one 56-byte object) in a whole
// container of its own and holds B in the next one; `kept` is where the
// sink ends after A's container.
struct one_container_kept {
  blfx::test::sink_writer s = blfx::test::make_sink_writer(stored());
  bytes a = make_object(86, 56, 1);
  bytes b = make_object(86, 56, 2);
  std::uint64_t kept = 0;

  one_container_kept() {
    EXPECT_TRUE(write_bytes(*s, a).has_value());
    EXPECT_TRUE(s->flush(flush_mode::container).has_value());
    kept = s.state->size;
    EXPECT_TRUE(write_bytes(*s, b).has_value());
  }
  // The sink's next write() throws.
  void throw_on_next_write() {
    s.state->fail_write = s.state->writes;
    s.state->throw_instead = true;
  }
};

// The failed state after a throw: the sink was cut back to A's container
// before the exception left the call; a write and a flush return
// errc::io_error naming the exception and change nothing; close() returns
// it too, and again on a second call; the closed file holds A alone, its
// header counting one object.
void expect_failed_after_throw(one_container_kept& t) {
  EXPECT_EQ(t.s.state->size, t.kept);
  auto again = write_bytes(*t.s, make_object(86, 56, 3));
  ASSERT_FALSE(again.has_value());
  EXPECT_EQ(again.error().code, errc::io_error);
  EXPECT_NE(again.error().message.find("exception"), std::string::npos) << again.error().message;
  auto flushed = t.s->flush(flush_mode::container);
  ASSERT_FALSE(flushed.has_value());
  EXPECT_EQ(flushed.error().code, errc::io_error);
  auto closed = t.s->close();
  ASSERT_FALSE(closed.has_value());
  EXPECT_EQ(closed.error().code, errc::io_error);
  auto closed_again = t.s->close();
  ASSERT_FALSE(closed_again.has_value());
  EXPECT_EQ(closed_again.error().code, errc::io_error);
  EXPECT_EQ(t.s.bytes().size(), t.kept);
  EXPECT_EQ(read_le(t.s.bytes(), 0x10, 8), t.kept);
  EXPECT_EQ(read_le(t.s.bytes(), 0x20, 4), 1u);
  const auto out = blfx::test::read_all(t.s.bytes());
  EXPECT_TRUE(out.ended);
  EXPECT_TRUE(out.errors().empty());
  ASSERT_EQ(out.objects(), 1u);
  EXPECT_EQ(out.events[0].bytes, t.a);
}

}  // namespace

// write(): an object that fills B's container, whose write to the sink
// throws.
TEST(ThrowingSink, WriteLeavesTheWriterFailed) {
  one_container_kept t;
  t.throw_on_next_write();
  EXPECT_THROW((void)write_bytes(*t.s, make_object(72, 140000, 4)), std::runtime_error);
  expect_failed_after_throw(t);
}

// flush(flush_mode::container): the write of B's container throws.
TEST(ThrowingSink, ContainerFlushLeavesTheWriterFailed) {
  one_container_kept t;
  t.throw_on_next_write();
  EXPECT_THROW((void)t.s->flush(flush_mode::container), std::runtime_error);
  expect_failed_after_throw(t);
}

// flush(flush_mode::file): the sink's flush() throws. B, held in the open
// container, is dropped with the cut.
TEST(ThrowingSink, FileFlushLeavesTheWriterFailed) {
  one_container_kept t;
  t.s.state->throw_flush_call = t.s.state->flushes;
  EXPECT_THROW((void)t.s->flush(flush_mode::file), std::runtime_error);
  expect_failed_after_throw(t);
}

// close(): the write of B's container throws. The writer is left unclosed
// and failed: a write returns the failure, and the next close() finishes
// it, returning the failure, as do later ones.
TEST(ThrowingSink, CloseLeavesTheWriterUnclosedAndFailed) {
  one_container_kept t;
  t.throw_on_next_write();
  EXPECT_THROW((void)t.s->close(), std::runtime_error);
  EXPECT_FALSE(t.s->statistics().closed);
  expect_failed_after_throw(t);
  EXPECT_TRUE(t.s->statistics().closed);
}

namespace {

// A memory source whose `throw_at`-th read_at() since the count was last
// reset throws std::runtime_error (once); 0 never.
struct source_state {
  std::uint64_t reads = 0;
  std::uint64_t throw_at = 0;
  bool threw = false;
};

class throwing_source final : public blfx::byte_source {
public:
  throwing_source(bytes file, std::shared_ptr<source_state> state)
      : inner_(blfx::make_memory_source(std::move(file))), state_(std::move(state)) {}
  std::uint64_t size() const noexcept override { return inner_->size(); }
  blfx::result<void> read_at(std::uint64_t offset, std::span<std::byte> out) override {
    if (++state_->reads == state_->throw_at) {
      state_->threw = true;
      throw std::runtime_error("throwing_source: read_at threw");
    }
    return inner_->read_at(offset, out);
  }

private:
  std::unique_ptr<blfx::byte_source> inner_;
  std::shared_ptr<source_state> state_;
};

constexpr std::uint64_t ms = 1000000;
constexpr std::uint32_t object_count = 6000;

// 6000 timed objects (object i, from 1, at i ms; 56 to 60 bytes), written by
// blfx at level 6 with its closing tail (a seek index): several compressed
// containers, objects crossing their ends.
const bytes& sample_file() {
  static const bytes file = [] {
    auto s = blfx::test::make_sink_writer();
    for (std::uint32_t i = 1; i <= object_count; ++i) {
      if (!write_bytes(*s, blfx::test::timed_object(86, 56 + i % 5, 2, i * ms, i))) {
        throw std::runtime_error("sample_file: a write failed");
      }
    }
    if (!s->close()) {
      throw std::runtime_error("sample_file: close failed");
    }
    return s.bytes();
  }();
  return file;
}

struct opened {
  std::shared_ptr<source_state> state = std::make_shared<source_state>();
  std::optional<blfx::reader> r;
  opened() {
    auto made = blfx::reader::open(std::make_unique<throwing_source>(sample_file(), state));
    EXPECT_TRUE(made.has_value());
    if (made) {
      r.emplace(std::move(made).value());
    }
    state->reads = 0;
  }
};

// The rest of the objects from `r`, by next(); a std::runtime_error from
// the source is caught and the same call made again (at most `retries`
// times). Errors are recorded as such.
blfx::test::read_outcome read_rest(blfx::reader& r, int retries) {
  blfx::test::read_outcome out;
  while (out.calls < 100000) {
    ++out.calls;
    try {
      if (blfx::test::record_next(r.next(), out)) {
        break;
      }
    } catch (const std::runtime_error&) {
      if (retries-- <= 0) {
        ADD_FAILURE() << "the source threw more often than armed";
        break;
      }
    }
  }
  return out;
}

std::vector<bytes> objects_of(const blfx::test::read_outcome& out) {
  std::vector<bytes> v;
  for (const auto& e : out.object_events()) {
    v.push_back(e.bytes);
  }
  return v;
}

bytes copy_next(blfx::reader& r) {
  auto got = r.next();
  if (!got || !got.value()) {
    ADD_FAILURE() << "no next object";
    return {};
  }
  const auto b = got.value()->bytes();
  return bytes(b.begin(), b.end());
}

// next(), made once more when the source throws; empty at the end or on
// an error (recorded as a failure).
std::optional<bytes> next_retried(blfx::reader& r) {
  for (int attempt = 0; attempt < 2; ++attempt) {
    try {
      auto got = r.next();
      if (!got) {
        ADD_FAILURE() << "next() failed: " << got.error().message;
        return std::nullopt;
      }
      if (!got.value()) {
        return std::nullopt;
      }
      const auto b = got.value()->bytes();
      return bytes(b.begin(), b.end());
    } catch (const std::runtime_error&) {
    }
  }
  ADD_FAILURE() << "the source threw more often than armed";
  return std::nullopt;
}

}  // namespace

// next(): each of the source's reads during a whole read, in turn, throws
// once; the call is made again and the read goes on. Every object comes
// exactly once, in order, as a read without a throw gives them, and the
// read ends cleanly.
TEST(ThrowingSource, NextIsRetriedWithNothingLostOrRepeated) {
  opened clean;
  ASSERT_TRUE(clean.r);
  const auto want = read_rest(*clean.r, 0);
  ASSERT_TRUE(want.ended);
  ASSERT_TRUE(want.errors().empty());
  ASSERT_EQ(want.objects(), object_count);
  const std::uint64_t reads = clean.state->reads;
  ASSERT_GE(reads, 3u);
  for (std::uint64_t k = 1; k <= reads; ++k) {
    SCOPED_TRACE(::testing::Message() << "read " << k << " of " << reads << " throws");
    opened o;
    ASSERT_TRUE(o.r);
    o.state->throw_at = k;
    const auto got = read_rest(*o.r, 1);
    EXPECT_TRUE(o.state->threw);
    EXPECT_TRUE(got.ended);
    EXPECT_TRUE(got.errors().empty());
    EXPECT_EQ(objects_of(got), objects_of(want));
  }
}

// skip() and next() in turn: each of the source's reads, in turn, throws
// once. A skip() that throws stays pending, and the next() after it
// finishes it and gives the object after the skipped one; a next() that
// throws is made again. The objects read are those a read without a throw
// gives: every second one, none lost or repeated, and the read ends
// cleanly.
TEST(ThrowingSource, ThrowingSkipIsFinishedByTheNextCall) {
  const auto alternate = [](blfx::reader& r) {
    std::vector<std::uint64_t> times;
    for (int round = 0; round < 100000; ++round) {
      try {
        (void)r.skip();
      } catch (const std::runtime_error&) {
        // left pending: the next() below finishes it
      }
      std::optional<blfx::result<std::optional<blfx::object_view>>> got;
      for (int attempt = 0; attempt < 2 && !got; ++attempt) {
        try {
          got.emplace(r.next());
        } catch (const std::runtime_error&) {
        }
      }
      if (!got || !*got || !got->value()) {
        EXPECT_TRUE(got && *got) << "an error or a second throw";
        return times;
      }
      const auto b = got->value()->bytes();
      times.push_back(read_le(bytes(b.begin(), b.end()), 24, 8) / ms);
    }
    return times;
  };
  opened clean;
  ASSERT_TRUE(clean.r);
  const auto want = alternate(*clean.r);
  ASSERT_EQ(want.size(), object_count / 2);
  ASSERT_EQ(want.front(), 2u);
  const std::uint64_t reads = clean.state->reads;
  for (std::uint64_t k = 1; k <= reads; ++k) {
    SCOPED_TRACE(::testing::Message() << "read " << k << " of " << reads << " throws");
    opened o;
    ASSERT_TRUE(o.r);
    o.state->throw_at = k;
    EXPECT_EQ(alternate(*o.r), want);
    EXPECT_TRUE(o.state->threw);
  }
}

// seek_time(), with the seek index and with an exact scan: after object 1
// was read and object 2 peeked, each of the seek's reads, in turn, throws.
// The reader is where it was. On one reader the seek is made again at
// once, from the state the throw left: it lands where a seek without a
// throw lands, on object 4000 (4000 ms), and the read goes on from there.
// On a twin reader the peek is still pending: next() gives object 2.
TEST(ThrowingSource, SeekLeavesTheReaderWhereItWas) {
  const std::uint64_t target = 4000 * ms;
  for (const bool exact : {false, true}) {
    SCOPED_TRACE(exact ? "exact" : "with the index");
    const blfx::seek_options options{exact};
    opened clean;
    ASSERT_TRUE(clean.r);
    const bytes first = copy_next(*clean.r);
    ASSERT_TRUE(clean.r->peek().has_value());
    clean.state->reads = 0;
    auto sought = clean.r->seek_time(target, options);
    ASSERT_TRUE(sought.has_value());
    ASSERT_TRUE(sought.value());
    const std::uint64_t reads = clean.state->reads;
    const bytes landing = copy_next(*clean.r);
    ASSERT_EQ(read_le(landing, 24, 8), target);
    const bytes after = copy_next(*clean.r);
    ASSERT_GE(reads, 1u);

    opened plain;
    ASSERT_TRUE(plain.r);
    (void)copy_next(*plain.r);
    const bytes second = copy_next(*plain.r);

    for (std::uint64_t k = 1; k <= reads; ++k) {
      SCOPED_TRACE(::testing::Message() << "read " << k << " of " << reads << " throws");
      opened retried;
      opened twin;
      for (opened* o : {&retried, &twin}) {
        ASSERT_TRUE(o->r);
        EXPECT_EQ(copy_next(*o->r), first);
        ASSERT_TRUE(o->r->peek().has_value());
        o->state->reads = 0;
        o->state->throw_at = k;
        EXPECT_THROW((void)o->r->seek_time(target, options), std::runtime_error);
        EXPECT_TRUE(o->state->threw);
      }
      auto again = retried.r->seek_time(target, options);
      ASSERT_TRUE(again.has_value());
      EXPECT_TRUE(again.value());
      EXPECT_EQ(copy_next(*retried.r), landing);
      EXPECT_EQ(copy_next(*retried.r), after);
      EXPECT_EQ(copy_next(*twin.r), second);
    }
  }
}

// A skip() left pending by a throw survives a seek_time() that throws
// (blfx/reader.hpp): skips are made, with the source's next read made to
// throw, until one throws; then a seek whose first read throws. The next()
// after them finishes the skip and gives the object after the skipped one.
TEST(ThrowingSource, PendingSkipSurvivesAThrowingSeek) {
  for (const bool exact : {false, true}) {
    SCOPED_TRACE(exact ? "exact" : "with the index");
    opened o;
    ASSERT_TRUE(o.r);
    std::uint64_t skipped = 0;  // skips made whole
    bool pending = false;
    while (!pending && skipped < object_count) {
      o.state->threw = false;
      o.state->throw_at = o.state->reads + 1;
      try {
        auto r = o.r->skip();
        ASSERT_TRUE(r.has_value());
        ASSERT_TRUE(r.value());
        ++skipped;
      } catch (const std::runtime_error&) {
        pending = true;
      }
    }
    ASSERT_TRUE(pending);
    o.state->threw = false;
    o.state->throw_at = o.state->reads + 1;
    EXPECT_THROW((void)o.r->seek_time(4000 * ms, blfx::seek_options{exact}), std::runtime_error);
    EXPECT_TRUE(o.state->threw);
    o.state->throw_at = 0;
    EXPECT_EQ(read_le(copy_next(*o.r), 24, 8), (skipped + 2) * ms);
  }
}

// peek() then next() in turn: each of the source's reads, in turn, throws
// once, and the call that threw is made again. Each peek names the object
// the next() after it gives, and the objects come exactly once, in order,
// as a read without a throw gives them.
TEST(ThrowingSource, PeekIsRetriedWithNothingLostOrRepeated) {
  const auto walk = [](blfx::reader& r) {
    std::vector<std::uint64_t> times;
    for (int round = 0; round < 100000; ++round) {
      std::optional<blfx::result<std::optional<blfx::object_header>>> peeked;
      for (int attempt = 0; attempt < 2 && !peeked; ++attempt) {
        try {
          peeked.emplace(r.peek());
        } catch (const std::runtime_error&) {
        }
      }
      if (!peeked || !*peeked) {
        ADD_FAILURE() << "an error or a second throw";
        return times;
      }
      if (!peeked->value()) {
        return times;  // the end
      }
      const std::uint64_t named = peeked->value()->timestamp / ms;
      const auto got = next_retried(r);
      if (!got) {
        ADD_FAILURE() << "no object after a peek";
        return times;
      }
      times.push_back(read_le(*got, 24, 8) / ms);
      EXPECT_EQ(times.back(), named);
    }
    return times;
  };
  opened clean;
  ASSERT_TRUE(clean.r);
  const auto want = walk(*clean.r);
  ASSERT_EQ(want.size(), object_count);
  const std::uint64_t reads = clean.state->reads;
  for (std::uint64_t k = 1; k <= reads; ++k) {
    SCOPED_TRACE(::testing::Message() << "read " << k << " of " << reads << " throws");
    opened o;
    ASSERT_TRUE(o.r);
    o.state->throw_at = k;
    EXPECT_EQ(walk(*o.r), want);
    EXPECT_TRUE(o.state->threw);
  }
}

// rewind(): a file whose header is longer than 144 bytes, so that the
// restart reads the source (it checks that a container starts at the
// header's end; after a 144-byte header it reads nothing). After three
// objects were read and the fourth peeked, each of the rewind's reads, in
// turn, throws. The reader is where it was: next() gives object 4. A
// rewind() then made without a throw goes back to object 1.
TEST(ThrowingSource, RewindLeavesTheReaderWhereItWas) {
  blfx::test::blf_builder b(160);
  bytes stream;
  for (std::uint32_t i = 1; i <= 6; ++i) {
    const bytes o = blfx::test::timed_object(86, 56, 2, i * ms, i);
    stream.insert(stream.end(), o.begin(), o.end());
  }
  b.container(stream);
  const auto open = [&](std::shared_ptr<source_state> state) {
    auto made = blfx::reader::open(std::make_unique<throwing_source>(b.bytes(), std::move(state)));
    EXPECT_TRUE(made.has_value());
    return made ? std::optional<blfx::reader>(std::move(made).value()) : std::nullopt;
  };
  auto clean_state = std::make_shared<source_state>();
  auto clean = open(clean_state);
  ASSERT_TRUE(clean);
  clean_state->reads = 0;
  ASSERT_TRUE(clean->rewind().has_value());
  const std::uint64_t reads = clean_state->reads;
  ASSERT_GE(reads, 1u);
  for (std::uint64_t k = 1; k <= reads; ++k) {
    SCOPED_TRACE(::testing::Message() << "read " << k << " of " << reads << " throws");
    auto state = std::make_shared<source_state>();
    auto r = open(state);
    ASSERT_TRUE(r);
    for (int i = 0; i < 3; ++i) {
      (void)copy_next(*r);
    }
    ASSERT_TRUE(r->peek().has_value());
    state->throw_at = state->reads + k;
    EXPECT_THROW((void)r->rewind(), std::runtime_error);
    EXPECT_TRUE(state->threw);
    EXPECT_EQ(read_le(copy_next(*r), 24, 8), 4 * ms);
    ASSERT_TRUE(r->rewind().has_value());
    EXPECT_EQ(read_le(copy_next(*r), 24, 8), 1 * ms);
  }
}

// skip(), made again when it throws, then next(): each of the source's
// reads, in turn, throws once. The skip() made again finishes the pending
// one and passes over nothing more, so each round passes over exactly one
// object: the objects read are every second one, as without a throw.
TEST(ThrowingSource, SkipMadeAgainPassesOverOneObject) {
  const auto alternate = [](blfx::reader& r) {
    std::vector<std::uint64_t> times;
    for (int round = 0; round < 100000; ++round) {
      try {
        (void)r.skip();
      } catch (const std::runtime_error&) {
        auto again = r.skip();  // armed once: this one does not throw
        EXPECT_TRUE(again.has_value() && again.value());
      }
      const auto got = next_retried(r);
      if (!got) {
        return times;
      }
      times.push_back(read_le(*got, 24, 8) / ms);
    }
    return times;
  };
  opened clean;
  ASSERT_TRUE(clean.r);
  const auto want = alternate(*clean.r);
  ASSERT_EQ(want.size(), object_count / 2);
  const std::uint64_t reads = clean.state->reads;
  for (std::uint64_t k = 1; k <= reads; ++k) {
    SCOPED_TRACE(::testing::Message() << "read " << k << " of " << reads << " throws");
    opened o;
    ASSERT_TRUE(o.r);
    o.state->throw_at = k;
    EXPECT_EQ(alternate(*o.r), want);
    EXPECT_TRUE(o.state->threw);
  }
}

namespace {

// A source and a sink that record their destruction. The source holds
// `file` and throws from its first read when `throw_read` is set; the sink
// holds `held` bytes and throws from write() when `throw_write` is set.
class counted_source final : public blfx::byte_source {
public:
  counted_source(bytes file, bool throw_read, bool* destroyed)
      : inner_(blfx::make_memory_source(std::move(file))), throw_(throw_read), destroyed_(destroyed) {}
  ~counted_source() override { *destroyed_ = true; }
  std::uint64_t size() const noexcept override { return inner_->size(); }
  blfx::result<void> read_at(std::uint64_t offset, std::span<std::byte> out) override {
    if (throw_) {
      throw std::runtime_error("counted_source: read_at threw");
    }
    return inner_->read_at(offset, out);
  }

private:
  std::unique_ptr<blfx::byte_source> inner_;
  bool throw_;
  bool* destroyed_;
};

class counted_sink final : public blfx::byte_sink {
public:
  counted_sink(std::uint64_t held, bool throw_write, bool* destroyed)
      : held_(held), throw_(throw_write), destroyed_(destroyed) {}
  ~counted_sink() override { *destroyed_ = true; }
  blfx::result<void> write(std::span<const std::byte> b) override {
    if (throw_) {
      throw std::runtime_error("counted_sink: write threw");
    }
    held_ += b.size();
    return {};
  }
  blfx::result<void> write_at(std::uint64_t, std::span<const std::byte>) override { return {}; }
  blfx::result<void> flush() override { return {}; }
  std::uint64_t size() const noexcept override { return held_; }

private:
  std::uint64_t held_;
  bool throw_;
  bool* destroyed_;
};

}  // namespace

// reader::open and writer::create destroy the source or sink they were
// given when they fail, by an error (a file too short for its header; a
// sink holding bytes) or by an exception from it (the header's read; the
// provisional header's write), before they return.
TEST(ThrowingSource, FailedOpenOrCreateDestroysTheSourceOrSink) {
  for (const bool throws : {false, true}) {
    SCOPED_TRACE(throws ? "by an exception" : "by an error");
    bool source_gone = false;
    auto open = [&] {
      const bytes file = throws ? sample_file() : bytes(10, std::byte{0});
      return blfx::reader::open(std::make_unique<counted_source>(file, throws, &source_gone));
    };
    if (throws) {
      EXPECT_THROW((void)open(), std::runtime_error);
    } else {
      EXPECT_FALSE(open().has_value());
    }
    EXPECT_TRUE(source_gone);
    bool sink_gone = false;
    auto create = [&] {
      return blfx::writer::create(std::make_unique<counted_sink>(throws ? 0 : 1, throws, &sink_gone));
    };
    if (throws) {
      EXPECT_THROW((void)create(), std::runtime_error);
    } else {
      EXPECT_FALSE(create().has_value());
    }
    EXPECT_TRUE(sink_gone);
  }
}
