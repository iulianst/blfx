// A sink whose callbacks call back into the writer that is calling them
// (blfx/writer.hpp, the busy paragraph): from write(), write_at(), flush(),
// truncate() and size(), during write(object_view), a typed write that fills
// the container, flush(), close() and the close of the destructor and of a
// move assignment, at level 0 (the sink is given the container's payload
// buffer itself) and at a compressed level. Every call but statistics() is
// refused with the busy error and changes nothing: the file is byte for byte
// the file written by the same steps with a sink that does not call back,
// and its header counts exactly the objects read back. Public API only.
#include "blf_builder.hpp"
#include "failing_sink.hpp"
#include "object_read.hpp"
#include "writer_helpers.hpp"

#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/system_time.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace {

using blfx::errc;
using blfx::flush_mode;
using blfx::test::make_object;
using blfx::test::read_le;
using blfx::test::write_bytes;

constexpr const char* busy_message =
    "the writer is busy writing an object (a call from encode_to, encode_with or a sink callback)";

// A caller's type written through encoded_size() and encode_to(): a 56-byte
// object of type 86.
struct small_typed {
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return std::uint64_t{56}; }
  blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options&) const {
    const auto o = make_object(86, 56, 7);
    std::copy(o.begin(), o.end(), out.begin());
    return {};
  }
};

// A caller's type of 131,072 bytes (a whole container's payload): a header,
// the rest left zero.
struct container_sized {
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return std::uint64_t{131072}; }
  blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options&) const {
    const auto o = make_object(86, 32, 8);
    std::copy(o.begin(), o.end(), out.begin());
    out[8] = std::byte{0x00};
    out[9] = std::byte{0x00};
    out[10] = std::byte{0x02};  // size field 131072
    out[11] = std::byte{0x00};
    return {};
  }
};

enum hook : unsigned { on_write = 1, on_write_at = 2, on_flush = 4, on_truncate = 8, on_size = 16 };

// What the sink's calls back did; it outlives the sink (destroyed with its
// writer on the destructor and move-assignment paths).
struct reentry_log {
  blfx::writer* w = nullptr;  // armed while set; cleared by the first call back
  unsigned hooks = 0;
  std::vector<blfx::result<void>> results;
  int acted = 0;
};

// The first callback among the log's hooks made while the log's writer is
// set calls that writer back, once: write(object_view), a typed write,
// flush(), a setter and close(), then statistics() (allowed).
class reentering_sink : public blfx::test::failing_sink {
public:
  reentering_sink(std::shared_ptr<blfx::test::sink_state> s, std::shared_ptr<reentry_log> log)
      : failing_sink(std::move(s)), log_(std::move(log)) {}

  blfx::result<void> write(std::span<const std::byte> data) override {
    act(on_write);
    return failing_sink::write(data);
  }
  blfx::result<void> write_at(std::uint64_t offset, std::span<const std::byte> data) override {
    act(on_write_at);
    return failing_sink::write_at(offset, data);
  }
  blfx::result<void> flush() override {
    act(on_flush);
    return failing_sink::flush();
  }
  blfx::result<void> truncate(std::uint64_t n) override {
    act(on_truncate);
    return failing_sink::truncate(n);
  }
  std::uint64_t size() const noexcept override {
    act(on_size);
    return failing_sink::size();
  }

private:
  void act(hook h) const noexcept {
    reentry_log& log = *log_;
    if (log.w == nullptr || (log.hooks & h) == 0) {
      return;
    }
    blfx::writer& back = *log.w;
    log.w = nullptr;
    ++log.acted;
    log.results.push_back(write_bytes(back, make_object(86, 48, 9)));
    log.results.push_back(back.write(small_typed{}));
    log.results.push_back(back.flush(flush_mode::both));
    log.results.push_back(back.set_measurement_start(blfx::system_time{2020, 1, 3, 1, 0, 0, 0, 0}));
    log.results.push_back(back.set_measurement_start(blfx::system_time{2020, 1, 3, 1, 0, 0, 0, 0}, 5,
                                                     blfx::time_zone_info{-60, false}));
    log.results.push_back(back.close());
    (void)back.statistics();  // allowed
  }
  std::shared_ptr<reentry_log> log_;
};

enum class path {
  write_view_exact,  // write(object_view) of an object that fills the container
  write_view_span,   // write(object_view) of an object that crosses into the next container
  typed_fills,       // a typed write that fills the container
  flush_container,
  flush_file,
  flush_failed,      // flush(container) whose container write fails: the truncate
  write_throw,       // write(object_view) filling the container, whose write throws: the truncate
  close_write,
  close_write_at,
  close_flush,
  close_size,
  destructor,
  move_assignment,
};

const char* name_of(path p) {
  switch (p) {
    case path::write_view_exact: return "write_view_exact";
    case path::write_view_span: return "write_view_span";
    case path::typed_fills: return "typed_fills";
    case path::flush_container: return "flush_container";
    case path::flush_file: return "flush_file";
    case path::flush_failed: return "flush_failed";
    case path::write_throw: return "write_throw";
    case path::close_write: return "close_write";
    case path::close_write_at: return "close_write_at";
    case path::close_flush: return "close_flush";
    case path::close_size: return "close_size";
    case path::destructor: return "destructor";
    case path::move_assignment: return "move_assignment";
  }
  return "?";
}

unsigned hooks_of(path p) {
  switch (p) {
    case path::flush_file:
    case path::close_flush: return on_flush;
    case path::flush_failed:
    case path::write_throw: return on_truncate;
    case path::close_write_at: return on_write_at;
    case path::close_size: return on_size;
    default: return on_write;
  }
}

struct outcome {
  std::vector<std::byte> bytes;
  std::vector<blfx::result<void>> results;
  int acted = 0;
  bool writer_closed = false;
};

// Writes two small objects, then takes `p` with the sink armed (`armed`) or
// not, then closes (unless `p` closed or destroyed the writer).
outcome run(path p, int level, bool armed) {
  auto state = std::make_shared<blfx::test::sink_state>();
  auto log = std::make_shared<reentry_log>();
  log->hooks = hooks_of(p);
  auto sink = std::make_unique<reentering_sink>(state, log);
  blfx::writer_options o;
  o.compression_level = level;
  auto made = blfx::writer::create(std::move(sink), o);
  EXPECT_TRUE(made.has_value());
  std::optional<blfx::writer> w;
  w.emplace(std::move(made).value());
  EXPECT_TRUE(write_bytes(*w, make_object(86, 40, 1)).has_value());
  EXPECT_TRUE(write_bytes(*w, make_object(65, 61, 2)).has_value());
  if (p == path::write_view_exact || p == path::typed_fills || p == path::write_throw) {
    EXPECT_TRUE(w->flush(flush_mode::container).has_value());  // an empty container next
  }
  if (p == path::flush_failed) {
    state->fail_write = state->writes;  // the container flush() writes
  }
  if (p == path::write_throw) {
    state->fail_write = state->writes;  // the container the write fills
    state->throw_instead = true;
  }
  if (armed) {
    log->w = &*w;
  }
  outcome out;
  switch (p) {
    case path::write_view_exact:
      EXPECT_TRUE(write_bytes(*w, make_object(86, 131072, 3)).has_value());
      break;
    case path::write_view_span:
      EXPECT_TRUE(write_bytes(*w, make_object(86, 131072, 3)).has_value());
      break;
    case path::typed_fills:
      EXPECT_TRUE(w->write(container_sized{}).has_value());
      break;
    case path::flush_container:
      EXPECT_TRUE(w->flush(flush_mode::container).has_value());
      break;
    case path::flush_file:
      EXPECT_TRUE(w->flush(flush_mode::file).has_value());
      break;
    case path::flush_failed: {
      const auto r = w->flush(flush_mode::container);
      EXPECT_FALSE(r.has_value());
      break;
    }
    case path::write_throw:
      EXPECT_THROW((void)write_bytes(*w, make_object(86, 131072, 3)), std::runtime_error);
      break;
    case path::close_write:
    case path::close_write_at:
    case path::close_flush:
    case path::close_size:
      EXPECT_TRUE(w->close().has_value());
      break;
    case path::destructor:
      w.reset();
      break;
    case path::move_assignment: {
      auto other = blfx::writer::create(std::make_unique<blfx::test::failing_sink>(
          std::make_shared<blfx::test::sink_state>()));
      EXPECT_TRUE(other.has_value());
      *w = std::move(other).value();  // closes the writer first
      break;
    }
  }
  log->w = nullptr;
  if (w && p != path::move_assignment) {
    const auto closed = w->close();
    EXPECT_EQ(closed.has_value(), p != path::flush_failed && p != path::write_throw);
    out.writer_closed = true;
  }
  out.results = log->results;
  out.acted = log->acted;
  out.bytes = state->bytes;
  return out;
}

class SinkReentry : public ::testing::TestWithParam<std::tuple<path, int>> {};

TEST_P(SinkReentry, RefusedAndTheFileUnchanged) {
  const path p = std::get<0>(GetParam());
  const int level = std::get<1>(GetParam());
  const outcome plain = run(p, level, false);
  const outcome armed = run(p, level, true);
  ASSERT_EQ(plain.acted, 0);
  ASSERT_EQ(armed.acted, 1) << "the sink was not called back on this path";
  ASSERT_EQ(armed.results.size(), 6u);
  for (std::size_t i = 0; i < armed.results.size(); ++i) {
    if (armed.results[i].has_value()) {
      ADD_FAILURE() << "call " << i << " from the sink was accepted";
      continue;  // the file checks below still run
    }
    EXPECT_EQ(armed.results[i].error().code, errc::invalid_state) << i;
    EXPECT_EQ(armed.results[i].error().message, busy_message) << i;
  }
  EXPECT_TRUE(armed.bytes == plain.bytes) << "the file differs from the one written without the calls back";
  // The header counts exactly the objects read back.
  const auto read = blfx::test::read_all(armed.bytes);
  ASSERT_FALSE(read.open_error.has_value());
  EXPECT_TRUE(read.ended);
  EXPECT_TRUE(read.errors().empty());
  EXPECT_EQ(read_le(armed.bytes, 0x20, 4), read.objects());
  EXPECT_EQ(read_le(armed.bytes, 0x0D, 1), static_cast<std::uint64_t>(level));
}

INSTANTIATE_TEST_SUITE_P(
    EveryPath, SinkReentry,
    ::testing::Combine(::testing::Values(path::write_view_exact, path::write_view_span, path::typed_fills,
                                         path::flush_container, path::flush_file, path::flush_failed, path::write_throw,
                                         path::close_write, path::close_write_at, path::close_flush,
                                         path::close_size, path::destructor, path::move_assignment),
                       ::testing::Values(0, 6)),
    [](const ::testing::TestParamInfo<std::tuple<path, int>>& i) {
      return std::string(name_of(std::get<0>(i.param))) + "_level" + std::to_string(std::get<1>(i.param));
    });

// statistics() called from a sink callback leaves the writer busy: a call
// after it, from the same callback, is still refused.
TEST(SinkReentryStatistics, FromASinkCallbackKeepsTheWriterBusy) {
  struct stats_sink : blfx::test::failing_sink {
    using failing_sink::failing_sink;
    blfx::writer* w = nullptr;
    std::vector<blfx::result<void>> results;
    blfx::result<void> write(std::span<const std::byte> data) override {
      if (w != nullptr) {
        blfx::writer& back = *w;
        w = nullptr;
        (void)back.statistics();
        results.push_back(write_bytes(back, make_object(86, 48, 9)));
        results.push_back(back.close());
      }
      return failing_sink::write(data);
    }
  };
  for (const int level : {0, 6}) {
    auto state = std::make_shared<blfx::test::sink_state>();
    auto sink = std::make_unique<stats_sink>(state);
    stats_sink* const back = sink.get();
    blfx::writer_options o;
    o.compression_level = level;
    auto made = blfx::writer::create(std::move(sink), o);
    ASSERT_TRUE(made.has_value());
    blfx::writer& w = made.value();
    ASSERT_TRUE(write_bytes(w, make_object(86, 40, 1)).has_value());
    back->w = &w;
    ASSERT_TRUE(w.flush(flush_mode::container).has_value());
    ASSERT_EQ(back->results.size(), 2u) << level;
    for (std::size_t i = 0; i < back->results.size(); ++i) {
      ASSERT_FALSE(back->results[i].has_value()) << level << " " << i;
      EXPECT_EQ(back->results[i].error().message, busy_message) << level << " " << i;
    }
    ASSERT_TRUE(w.close().has_value());
    EXPECT_EQ(w.statistics().object_count, 1u) << level;
  }
}

// A top-level statistics() whose sink's size() calls the writer back: every
// call is refused with the busy error and changes nothing; the writer is
// not busy once statistics() returns.
TEST(SinkReentryStatistics, CallsFromSizeAreRefused) {
  for (const int level : {0, 6}) {
    auto state = std::make_shared<blfx::test::sink_state>();
    auto log = std::make_shared<reentry_log>();
    log->hooks = on_size;
    blfx::writer_options o;
    o.compression_level = level;
    auto made = blfx::writer::create(std::make_unique<reentering_sink>(state, log), o);
    ASSERT_TRUE(made.has_value());
    blfx::writer& w = made.value();
    ASSERT_TRUE(write_bytes(w, make_object(86, 40, 1)).has_value());
    log->w = &w;
    const auto before = w.statistics();
    ASSERT_EQ(log->acted, 1) << level;
    ASSERT_EQ(log->results.size(), 6u) << level;
    for (std::size_t i = 0; i < log->results.size(); ++i) {
      if (log->results[i].has_value()) {
        ADD_FAILURE() << "call " << i << " from size() was accepted";
        continue;
      }
      EXPECT_EQ(log->results[i].error().code, errc::invalid_state) << i;
      EXPECT_EQ(log->results[i].error().message, busy_message) << i;
    }
    EXPECT_EQ(before.object_count, 1u) << level;
    EXPECT_FALSE(before.closed) << level;
    // Not busy afterwards.
    ASSERT_TRUE(write_bytes(w, make_object(86, 48, 2)).has_value());
    ASSERT_TRUE(w.close().has_value());
    EXPECT_EQ(w.statistics().object_count, 2u) << level;
    const auto read = blfx::test::read_all(state->bytes);
    EXPECT_EQ(read.objects(), 2u) << level;
  }
}

// statistics() calls on other threads at the same time as each other (no
// other call meanwhile): each asks the sink its size, whose size() yields
// to widen the window. None leaves the writer marked busy: a write after
// the threads join is accepted.
TEST(SinkReentryStatistics, ConcurrentCallsDoNotStrandTheWriterBusy) {
  struct yielding_sink : blfx::test::failing_sink {
    using failing_sink::failing_sink;
    std::uint64_t size() const noexcept override {
      std::this_thread::yield();
      return failing_sink::size();
    }
  };
  constexpr int threads = 4;
  constexpr int rounds = 20;
  constexpr int calls = 500;
  for (int round = 0; round < rounds; ++round) {
    auto state = std::make_shared<blfx::test::sink_state>();
    auto made = blfx::writer::create(std::make_unique<yielding_sink>(state));
    ASSERT_TRUE(made.has_value());
    blfx::writer& w = made.value();
    ASSERT_TRUE(write_bytes(w, make_object(86, 40, 1)).has_value());
    std::vector<std::thread> pool;
    for (int t = 0; t < threads; ++t) {
      pool.emplace_back([&w] {
        for (int i = 0; i < calls; ++i) {
          (void)w.statistics();
        }
      });
    }
    for (auto& th : pool) {
      th.join();
    }
    const auto after = write_bytes(w, make_object(86, 48, 2));
    ASSERT_TRUE(after.has_value()) << "round " << round << ": " << after.error().message;
    ASSERT_TRUE(w.close().has_value());
    EXPECT_EQ(w.statistics().object_count, 2u);
  }
}

// statistics() on several threads at once, one of whose sink size() calls
// try writes on the writer (the other threads' size() only yields): every
// such write is refused with the busy error while the other threads count
// up and down on the same busy word. Afterwards the writer is not busy and
// the file holds exactly the objects written outside the threads.
TEST(SinkReentryStatistics, ConcurrentCallsWithAReenteringSize) {
  struct reentering_size_sink : blfx::test::failing_sink {
    using failing_sink::failing_sink;
    blfx::writer* w = nullptr;
    mutable std::atomic<int> refused{0};
    mutable std::atomic<int> accepted{0};
    std::uint64_t size() const noexcept override {
      if (reenter_here() && w != nullptr) {
        const auto r = write_bytes(*w, make_object(86, 48, 9));
        (r.has_value() ? accepted : refused).fetch_add(1);
      } else {
        std::this_thread::yield();
      }
      return failing_sink::size();
    }
    static bool& reenter_here() {
      thread_local bool on = false;
      return on;
    }
  };
  constexpr int threads = 4;
  constexpr int rounds = 10;
  constexpr int calls = 300;
  for (int round = 0; round < rounds; ++round) {
    auto state = std::make_shared<blfx::test::sink_state>();
    auto sink = std::make_unique<reentering_size_sink>(state);
    reentering_size_sink* const back = sink.get();
    auto made = blfx::writer::create(std::move(sink));
    ASSERT_TRUE(made.has_value());
    blfx::writer& w = made.value();
    ASSERT_TRUE(write_bytes(w, make_object(86, 40, 1)).has_value());
    back->w = &w;
    std::vector<std::thread> pool;
    for (int t = 0; t < threads; ++t) {
      pool.emplace_back([&w, t] {
        reentering_size_sink::reenter_here() = t == 0;
        for (int i = 0; i < calls; ++i) {
          (void)w.statistics();
        }
      });
    }
    for (auto& th : pool) {
      th.join();
    }
    back->w = nullptr;
    EXPECT_EQ(back->accepted.load(), 0) << "round " << round;
    EXPECT_EQ(back->refused.load(), calls) << "round " << round;
    const auto after = write_bytes(w, make_object(86, 56, 2));
    ASSERT_TRUE(after.has_value()) << "round " << round << ": " << after.error().message;
    ASSERT_TRUE(w.close().has_value());
    EXPECT_EQ(w.statistics().object_count, 2u);
    const auto read = blfx::test::read_all(state->bytes);
    EXPECT_EQ(read.objects(), 2u);
    EXPECT_EQ(read_le(state->bytes, 0x20, 4), 2u);
  }
}

}  // namespace
