// BLFX_DEBUG_VIEWS builds stop the program when a call that changes a reader
// or writer starts on one thread while such a call runs on another (calls
// that change one reader or writer must not run at the same time), when the
// reader or writer is moved from, assigned to or destroyed on another thread
// meanwhile, and when a reader is moved from, assigned to or destroyed from
// a callback of its own source. Death tests (fork) run on Linux only; the
// concurrent thread is parked inside the sink's write() or the source's
// read_at() (blocking_io.hpp), so the overlap is certain. What these builds
// must not stop is tests/unit/concurrent_call_test.cpp.
#include "blf_builder.hpp"
#include "blocking_io.hpp"
#include "failing_sink.hpp"
#include "seek_file.hpp"
#include "writer_helpers.hpp"

#include <blfx/io.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace {

using blfx::test::blocking_sink;
using blfx::test::blocking_source;
using blfx::test::call_gate;
using blfx::test::make_object;
using blfx::test::sink_state;
using blfx::test::write_bytes;

constexpr const char* writer_message =
    "blfx: a writer was called, moved from, assigned to or destroyed on one thread while a call that changes it was "
    "running on another thread \\(calls that change a reader or writer must not run at the same time\\)";
constexpr const char* reader_message =
    "blfx: a reader was called, moved from, assigned to or destroyed on one thread while a call that changes it was "
    "running on another thread \\(calls that change a reader or writer must not run at the same time\\)";

constexpr std::chrono::seconds park_limit{30};

// The call thread B makes while thread A is parked inside the writer's
// flush().
enum class writer_call { set_compression_level, write, flush, close };

void call_writer(blfx::writer& w, writer_call c) {
  switch (c) {
    case writer_call::set_compression_level:
      (void)w.set_compression_level(1);
      break;
    case writer_call::write:
      (void)write_bytes(w, make_object(86, 48, 2));
      break;
    case writer_call::flush:
      (void)w.flush(blfx::flush_mode::container);
      break;
    case writer_call::close:
      (void)w.close();
      break;
  }
}

// Thread A flushes the container one object is held in and parks in the
// sink's write(); this thread then makes `c`. Exits 0 when `c` returns (a
// build without the detector: the writer refuses it as busy); exit 2 when
// the writer cannot be made, 3 when thread A never parks.
void writer_overlap(writer_call c) {
  auto gate = std::make_shared<call_gate>();
  auto made = blfx::writer::create(std::make_unique<blocking_sink>(std::make_shared<sink_state>(), gate));
  if (!made) {
    std::_Exit(2);
  }
  blfx::writer w = std::move(made).value();
  if (!write_bytes(w, make_object(86, 40, 1))) {
    std::_Exit(2);
  }
  gate->arm();  // after create(), whose header was the sink's first write
  std::thread a([&w] { (void)w.flush(blfx::flush_mode::container); });
  if (!gate->wait_entered(park_limit)) {
    std::_Exit(3);
  }
  call_writer(w, c);
  gate->release();
  a.join();
  std::_Exit(0);  // not reached when the call aborts
}

// A file of one container holding three CAN messages.
std::vector<std::byte> small_file() {
  return blfx::test::one_container_file(
      {blfx::test::ns_object(1000, 1), blfx::test::ns_object(2000, 2), blfx::test::ns_object(3000, 3)});
}

enum class reader_call { next, peek, skip, rewind, seek_time, tail };

void call_reader(blfx::reader& r, reader_call c) {
  switch (c) {
    case reader_call::next:
      (void)r.next();
      break;
    case reader_call::peek:
      (void)r.peek();
      break;
    case reader_call::skip:
      (void)r.skip();
      break;
    case reader_call::rewind:
      (void)r.rewind();
      break;
    case reader_call::seek_time:
      (void)r.seek_time(2000);
      break;
    case reader_call::tail:
      (void)r.tail();
      break;
  }
}

// Thread A rewinds and reads the first object, which reads the container
// from the source, and parks there; this thread then makes `c`. Exits as
// writer_overlap() does.
void reader_overlap(reader_call c) {
  auto gate = std::make_shared<call_gate>();
  auto opened = blfx::reader::open(std::make_unique<blocking_source>(small_file(), gate));
  if (!opened) {
    std::_Exit(2);
  }
  blfx::reader r = std::move(opened).value();
  gate->arm();
  std::thread a([&r] {
    (void)r.rewind();
    (void)r.next();
  });
  if (!gate->wait_entered(park_limit)) {
    gate->release();
    a.join();
    std::_Exit(3);
  }
  call_reader(r, c);
  gate->release();
  a.join();
  std::_Exit(0);  // not reached when the call aborts
}

}  // namespace

TEST(ConcurrentCallDeathTest, WriterCallFromAnotherThreadAborts) {
  for (const writer_call c :
       {writer_call::set_compression_level, writer_call::write, writer_call::flush, writer_call::close}) {
    EXPECT_EXIT(writer_overlap(c), testing::KilledBySignal(SIGABRT), writer_message) << static_cast<int>(c);
  }
}

TEST(ConcurrentCallDeathTest, ReaderCallFromAnotherThreadAborts) {
  for (const reader_call c : {reader_call::next, reader_call::peek, reader_call::skip, reader_call::rewind,
                              reader_call::seek_time, reader_call::tail}) {
    EXPECT_EXIT(reader_overlap(c), testing::KilledBySignal(SIGABRT), reader_message) << static_cast<int>(c);
  }
}

namespace {

constexpr const char* reader_in_call_message =
    "blfx: a reader was destroyed, assigned to or moved from during one of its own calls \\(from a byte source "
    "callback\\)";

enum class special { move_from, assign_to, assign_from, destroy };

// Thread A parks in the writer's flush(); this thread then does `act` to
// the writer. Exits as writer_overlap() does. The writers made to receive
// it are leaked: one destroyed later would abort for its own reason.
void writer_special(special act) {
  auto gate = std::make_shared<call_gate>();
  auto made = blfx::writer::create(std::make_unique<blocking_sink>(std::make_shared<sink_state>(), gate));
  if (!made) {
    std::_Exit(2);
  }
  std::optional<blfx::writer> w;
  w.emplace(std::move(made).value());
  if (!write_bytes(*w, make_object(86, 40, 1))) {
    std::_Exit(2);
  }
  gate->arm();
  blfx::writer* const target = &*w;
  std::thread a([target] { (void)target->flush(blfx::flush_mode::container); });
  if (!gate->wait_entered(park_limit)) {
    std::_Exit(3);
  }
  switch (act) {
    case special::move_from:
      (void)new blfx::writer(std::move(*w));
      break;
    case special::assign_to: {
      auto other = blfx::writer::create(std::make_unique<blfx::test::failing_sink>(std::make_shared<sink_state>()));
      if (!other) {
        std::_Exit(2);
      }
      *w = std::move(other).value();
      break;
    }
    case special::assign_from: {
      auto other = blfx::writer::create(std::make_unique<blfx::test::failing_sink>(std::make_shared<sink_state>()));
      if (!other) {
        std::_Exit(2);
      }
      auto* receiver = new blfx::writer(std::move(other).value());
      *receiver = std::move(*w);
      break;
    }
    case special::destroy:
      w.reset();
      break;
  }
  std::_Exit(0);  // not reached when the writer aborts
}

// Thread A parks in the reader's read; this thread then does `act` to the
// reader. Exits as reader_overlap() does.
void reader_special(special act) {
  auto gate = std::make_shared<call_gate>();
  auto opened = blfx::reader::open(std::make_unique<blocking_source>(small_file(), gate));
  if (!opened) {
    std::_Exit(2);
  }
  std::optional<blfx::reader> r;
  r.emplace(std::move(opened).value());
  gate->arm();
  blfx::reader* const target = &*r;
  std::thread a([target] {
    (void)target->rewind();
    (void)target->next();
  });
  if (!gate->wait_entered(park_limit)) {
    std::_Exit(3);
  }
  switch (act) {
    case special::move_from:
      (void)new blfx::reader(std::move(*r));
      break;
    case special::assign_to: {
      auto other = blfx::reader::open(blfx::make_memory_source(small_file()));
      if (!other) {
        std::_Exit(2);
      }
      *r = std::move(other).value();
      break;
    }
    case special::assign_from: {
      auto other = blfx::reader::open(blfx::make_memory_source(small_file()));
      if (!other) {
        std::_Exit(2);
      }
      auto* receiver = new blfx::reader(std::move(other).value());
      *receiver = std::move(*r);
      break;
    }
    case special::destroy:
      r.reset();
      break;
  }
  std::_Exit(0);  // not reached when the reader aborts
}

// A source whose read_at() does `act` to its own reader, once, on the same
// thread (the receiving readers are leaked, as above).
class acting_source : public blfx::byte_source {
public:
  acting_source(std::vector<std::byte> bytes, special act) : bytes_(std::move(bytes)), act_(act) {}
  std::uint64_t size() const noexcept override { return bytes_.size(); }
  blfx::result<void> read_at(std::uint64_t offset, std::span<std::byte> out) override {
    if (r != nullptr) {
      std::optional<blfx::reader>* const target = r;
      r = nullptr;
      switch (act_) {
        case special::move_from:
          (void)new blfx::reader(std::move(**target));
          break;
        case special::assign_to: {
          auto other = blfx::reader::open(blfx::make_memory_source(small_file()));
          if (other) {
            **target = std::move(other).value();
          }
          break;
        }
        case special::assign_from: {
          auto other = blfx::reader::open(blfx::make_memory_source(small_file()));
          if (other) {
            auto* receiver = new blfx::reader(std::move(other).value());
            *receiver = std::move(**target);
          }
          break;
        }
        case special::destroy:
          target->reset();
          break;
      }
    }
    if (offset > bytes_.size() || bytes_.size() - offset < out.size()) {
      return blfx::test::failed(blfx::error{blfx::errc::io_error, offset, 0, 0, false, "read past the end"});
    }
    std::copy(bytes_.begin() + static_cast<std::ptrdiff_t>(offset),
              bytes_.begin() + static_cast<std::ptrdiff_t>(offset + out.size()), out.begin());
    return {};
  }
  std::optional<blfx::reader>* r = nullptr;

private:
  std::vector<std::byte> bytes_;
  special act_;
};

void reader_acted_on_in_own_call(special act) {
  auto source = std::make_unique<acting_source>(small_file(), act);
  acting_source* const src = source.get();
  auto opened = blfx::reader::open(std::move(source));
  if (!opened) {
    std::_Exit(2);
  }
  std::optional<blfx::reader> r;
  r.emplace(std::move(opened).value());
  src->r = &r;
  if (r) {
    (void)r->rewind();
  }
  if (r) {
    (void)r->next();
  }
  std::_Exit(0);  // not reached when the reader aborts
}

constexpr const char* writer_busy_message =
    "blfx: a writer was destroyed, assigned to or moved from while it was busy writing an object \\(from "
    "encode_to, encode_with or a sink callback\\)";

// A sink whose write() does `act` to its own writer, once, on the same
// thread (the receiving writers are leaked, as above).
class acting_sink : public blfx::test::failing_sink {
public:
  acting_sink(std::shared_ptr<sink_state> state, special act) : failing_sink(std::move(state)), act_(act) {}
  blfx::result<void> write(std::span<const std::byte> data) override {
    if (w != nullptr) {
      std::optional<blfx::writer>* const target = w;
      w = nullptr;
      switch (act_) {
        case special::move_from:
          (void)new blfx::writer(std::move(**target));
          break;
        case special::assign_to: {
          auto other =
              blfx::writer::create(std::make_unique<blfx::test::failing_sink>(std::make_shared<sink_state>()));
          if (other) {
            **target = std::move(other).value();
          }
          break;
        }
        case special::assign_from: {
          auto other =
              blfx::writer::create(std::make_unique<blfx::test::failing_sink>(std::make_shared<sink_state>()));
          if (other) {
            auto* receiver = new blfx::writer(std::move(other).value());
            *receiver = std::move(**target);
          }
          break;
        }
        case special::destroy:
          target->reset();
          break;
      }
    }
    return failing_sink::write(data);
  }
  std::optional<blfx::writer>* w = nullptr;

private:
  special act_;
};

// The sink's write() during flush() acts on the writer flushing.
void writer_acted_on_in_own_call(special act) {
  auto sink = std::make_unique<acting_sink>(std::make_shared<sink_state>(), act);
  acting_sink* const s = sink.get();
  auto made = blfx::writer::create(std::move(sink));
  if (!made) {
    std::_Exit(2);
  }
  std::optional<blfx::writer> w;
  w.emplace(std::move(made).value());
  if (!write_bytes(*w, make_object(86, 40, 1))) {
    std::_Exit(2);
  }
  s->w = &w;
  (void)w->flush(blfx::flush_mode::container);
  std::_Exit(0);  // not reached when the writer aborts
}

constexpr special all_specials[] = {special::move_from, special::assign_to, special::assign_from, special::destroy};

}  // namespace

TEST(ConcurrentCallDeathTest, WriterMovedOrDestroyedFromAnotherThreadAborts) {
  for (const special act : all_specials) {
    EXPECT_EXIT(writer_special(act), testing::KilledBySignal(SIGABRT), writer_message) << static_cast<int>(act);
  }
}

TEST(ConcurrentCallDeathTest, ReaderMovedOrDestroyedFromAnotherThreadAborts) {
  for (const special act : all_specials) {
    EXPECT_EXIT(reader_special(act), testing::KilledBySignal(SIGABRT), reader_message) << static_cast<int>(act);
  }
}

TEST(ConcurrentCallDeathTest, ReaderMovedOrDestroyedInItsOwnSourceCallbackAborts) {
  for (const special act : all_specials) {
    EXPECT_EXIT(reader_acted_on_in_own_call(act), testing::KilledBySignal(SIGABRT), reader_in_call_message)
        << static_cast<int>(act);
  }
}

TEST(ConcurrentCallDeathTest, WriterMovedOrDestroyedInItsOwnSinkCallbackAborts) {
  for (const special act : all_specials) {
    EXPECT_EXIT(writer_acted_on_in_own_call(act), testing::KilledBySignal(SIGABRT), writer_busy_message)
        << static_cast<int>(act);
  }
}
