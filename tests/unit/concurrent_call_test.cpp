// Calls on one reader or writer that BLFX_DEBUG_VIEWS builds must not stop
// (blfx/reader.hpp, blfx/writer.hpp): a call made again on the same thread
// from a sink or source callback (the writer refuses it with
// errc::invalid_state, as in every build), calls on several threads one
// after another, the reader or writer moved and closed on another thread,
// and a call ended by the sink's exception. The overlapping calls these
// builds stop are tests/death/concurrent_call_test.cpp. In a build without
// BLFX_DEBUG_VIEWS these run too and must pass the same.
#include "blf_builder.hpp"
#include "failing_sink.hpp"
#include "seek_file.hpp"
#include "writer_helpers.hpp"

#include <blfx/io.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace {

using blfx::test::make_object;
using blfx::test::sink_state;
using blfx::test::write_bytes;

// A file of one container holding three CAN messages.
std::vector<std::byte> small_file() {
  return blfx::test::one_container_file(
      {blfx::test::ns_object(1000, 1), blfx::test::ns_object(2000, 2), blfx::test::ns_object(3000, 3)});
}

// A sink whose write() calls set_compression_level() on its writer once, on
// the same thread, and keeps the answer.
class reentering_sink : public blfx::test::failing_sink {
public:
  using failing_sink::failing_sink;
  blfx::result<void> write(std::span<const std::byte> data) override {
    if (w != nullptr) {
      blfx::writer* const target = w;
      w = nullptr;
      answer.emplace(target->set_compression_level(3));
    }
    return failing_sink::write(data);
  }
  blfx::writer* w = nullptr;
  std::optional<blfx::result<void>> answer;
};

// A source whose read_at() calls tail() on its reader once, on the same
// thread.
class reentering_source : public blfx::byte_source {
public:
  explicit reentering_source(std::vector<std::byte> bytes) : bytes_(std::move(bytes)) {}
  std::uint64_t size() const noexcept override { return bytes_.size(); }
  blfx::result<void> read_at(std::uint64_t offset, std::span<std::byte> out) override {
    if (r != nullptr) {
      blfx::reader* const target = r;
      r = nullptr;
      (void)target->tail();
      ++reentered;
    }
    if (offset > bytes_.size() || bytes_.size() - offset < out.size()) {
      return blfx::test::failed(blfx::error{blfx::errc::io_error, offset, 0, 0, false, "read past the end"});
    }
    std::copy(bytes_.begin() + static_cast<std::ptrdiff_t>(offset),
              bytes_.begin() + static_cast<std::ptrdiff_t>(offset + out.size()), out.begin());
    return {};
  }
  blfx::reader* r = nullptr;
  int reentered = 0;

private:
  std::vector<std::byte> bytes_;
};

}  // namespace

// A call made again on the same thread from a sink callback is the writer's
// busy refusal, not a stop.
TEST(ConcurrentCalls, WriterSameThreadReentryIsRefused) {
  auto state = std::make_shared<sink_state>();
  auto sink = std::make_unique<reentering_sink>(state);
  reentering_sink* const s = sink.get();
  auto made = blfx::writer::create(std::move(sink));
  ASSERT_TRUE(made.has_value());
  blfx::writer& w = made.value();
  ASSERT_TRUE(write_bytes(w, make_object(86, 40, 1)).has_value());
  s->w = &w;
  ASSERT_TRUE(w.flush(blfx::flush_mode::container).has_value());
  ASSERT_TRUE(s->answer.has_value());
  ASSERT_FALSE(s->answer->has_value());
  EXPECT_EQ(s->answer->error().code, blfx::errc::invalid_state);
  // The flush's own mark was kept through the inner call and cleared after.
  EXPECT_TRUE(w.set_compression_level(2).has_value());
  EXPECT_TRUE(w.close().has_value());
}

// A reader called again on the same thread from a source callback goes on.
TEST(ConcurrentCalls, ReaderSameThreadReentryGoesOn) {
  auto source = std::make_unique<reentering_source>(small_file());
  reentering_source* const src = source.get();
  auto opened = blfx::reader::open(std::move(source));
  ASSERT_TRUE(opened.has_value());
  blfx::reader& r = opened.value();
  src->r = &r;
  ASSERT_TRUE(r.rewind().has_value());
  auto first = r.next();
  ASSERT_TRUE(first.has_value());
  EXPECT_TRUE(first.value().has_value());
  EXPECT_EQ(src->reentered, 1);
}

// Calls on several threads one after another, the writer moved and closed
// on another thread: never stopped. Each thread's calls come between calls
// of the main thread, which outlives them, so that a guard that left its
// mark behind would be caught: a joined thread's id may be reused by the
// next thread made, so hand-overs between threads alone would not show it.
TEST(ConcurrentCalls, WriterHandedOverBetweenThreads) {
  auto made = blfx::writer::create(std::make_unique<blfx::test::failing_sink>(std::make_shared<sink_state>()));
  ASSERT_TRUE(made.has_value());
  std::optional<blfx::writer> w;
  w.emplace(std::move(made).value());
  ASSERT_TRUE(write_bytes(*w, make_object(86, 40, 1)).has_value());
  bool ok1 = false;
  bool ok2 = false;
  std::thread([&] { ok1 = write_bytes(*w, make_object(86, 48, 2)) && w->flush(blfx::flush_mode::container); }).join();
  ASSERT_TRUE(ok1);
  ASSERT_TRUE(w->set_compression_level(1).has_value());
  std::optional<blfx::writer> moved;
  std::thread([&] {
    moved.emplace(std::move(*w));
    ok2 = moved->close().has_value();
  }).join();
  ASSERT_TRUE(ok2);
  EXPECT_EQ(moved->statistics().object_count, 2u);
}

TEST(ConcurrentCalls, ReaderHandedOverBetweenThreads) {
  auto opened = blfx::reader::open(blfx::make_memory_source(small_file()));
  ASSERT_TRUE(opened.has_value());
  std::optional<blfx::reader> r;
  r.emplace(std::move(opened).value());
  auto first = r->next();
  ASSERT_TRUE(first.has_value());
  ASSERT_TRUE(first.value().has_value());
  int read1 = 0;
  std::thread([&] {
    for (auto o = r->next(); o && o.value(); o = r->next()) {
      ++read1;
    }
  }).join();
  EXPECT_EQ(read1, 2);
  ASSERT_TRUE(r->rewind().has_value());
  int read2 = 0;
  std::optional<blfx::reader> moved;
  std::thread([&] {
    moved.emplace(std::move(*r));
    for (auto o = moved->next(); o && o.value(); o = moved->next()) {
      ++read2;
    }
  }).join();
  EXPECT_EQ(read2, 3);
}

// A call ended by the sink's exception clears its mark: the next call, on
// the main thread, goes on (the writer reports the interrupted call).
TEST(ConcurrentCalls, ExceptionFromTheSinkClearsTheMark) {
  auto state = std::make_shared<sink_state>();
  auto made = blfx::writer::create(std::make_unique<blfx::test::failing_sink>(state));
  ASSERT_TRUE(made.has_value());
  blfx::writer& w = made.value();
  ASSERT_TRUE(write_bytes(w, make_object(86, 40, 1)).has_value());
  state->fail_write = state->writes;  // the flush's container write
  state->throw_instead = true;
  bool threw = false;
  std::thread([&] {
    try {
      (void)w.flush(blfx::flush_mode::container);
    } catch (const std::runtime_error&) {
      threw = true;
    }
  }).join();
  ASSERT_TRUE(threw);
  (void)w.set_compression_level(1);  // stopped here if the mark were left
  (void)w.close();
}
