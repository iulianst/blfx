// writer::set_sync_on_close (blfx/writer.hpp): whether close() has the
// operating system sync blfx's own file sinks (the file create(path) opens,
// a create_file_sink() sink given to create(sink)) to disk. Any other sink is
// flushed with its flush() at close, as before. blfx's file sinks are told
// from a caller's sink through a registry of the sinks create_file_sink()
// made, without RTTI.
//
// The tests under BLFX_TEST_INTERNAL reach blfx's internal seams (the count
// of operating-system syncs, the registry, a test closing sink): a static
// blfx only.
#include "blf_builder.hpp"
#include "failing_sink.hpp"
#include "object_read.hpp"
#include "writer_helpers.hpp"

#if BLFX_TEST_INTERNAL
#include "api/writer_access.hpp"
#include "closing_test_sink.hpp"
#include "io/closing_sink.hpp"
#include "io/file_sink_registry.hpp"
#endif

#include <blfx/io.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {

using blfx::errc;
using blfx::flush_mode;
using blfx::writer;
using blfx::test::make_object;

// A fresh directory under the system temporary directory, removed afterwards.
class temp_dir {
public:
  temp_dir() {
    std::random_device rd;
    const auto tag = std::to_string(rd()) + "_" + std::to_string(rd());
    path_ = fs::temp_directory_path() / ("blfx_sync_on_close_" + tag);
    fs::create_directories(path_);
  }
  temp_dir(const temp_dir&) = delete;
  temp_dir& operator=(const temp_dir&) = delete;
  ~temp_dir() {
    std::error_code ignored;
    fs::remove_all(path_, ignored);
  }
  fs::path operator/(const char* name) const { return path_ / name; }

private:
  fs::path path_;
};

// The objects a file holds, read back through blfx's file source and reader;
// -1 when it does not open or does not read to its end.
long long objects_in(const fs::path& path) {
  auto src = blfx::open_file_source(path);
  if (!src) {
    return -1;
  }
  std::vector<std::byte> bytes(static_cast<std::size_t>(src.value()->size()));
  if (!src.value()->read_at(0, bytes)) {
    return -1;
  }
  const auto out = blfx::test::read_all(bytes);
  return out.ended && out.errors().empty() ? static_cast<long long>(out.objects()) : -1;
}

std::unique_ptr<blfx::byte_sink> file_sink_at(const fs::path& path) {
  auto made = blfx::create_file_sink(path);
  if (!made) {
    throw std::runtime_error("create_file_sink failed: " + made.error().message);
  }
  return std::move(made).value();
}

writer writer_over(std::unique_ptr<blfx::byte_sink> sink) {
  auto made = writer::create(std::move(sink));
  if (!made) {
    throw std::runtime_error("writer::create failed: " + made.error().message);
  }
  return std::move(made).value();
}

writer writer_at(const fs::path& path) {
  auto made = writer::create(path);
  if (!made) {
    throw std::runtime_error("writer::create failed: " + made.error().message);
  }
  return std::move(made).value();
}

// A caller's wrapper around another sink: every call forwarded, its own
// flush() calls counted.
class wrapping_sink final : public blfx::byte_sink {
public:
  wrapping_sink(std::unique_ptr<blfx::byte_sink> inner, int& flushes) : inner_(std::move(inner)), flushes_(flushes) {}
  blfx::result<void> write(std::span<const std::byte> d) override { return inner_->write(d); }
  blfx::result<void> write_at(std::uint64_t o, std::span<const std::byte> d) override {
    return inner_->write_at(o, d);
  }
  blfx::result<void> flush() override {
    ++flushes_;
    return inner_->flush();
  }
  blfx::result<void> truncate(std::uint64_t n) override { return inner_->truncate(n); }
  std::uint64_t size() const noexcept override { return inner_->size(); }

private:
  std::unique_ptr<blfx::byte_sink> inner_;
  int& flushes_;
};

// A sink whose write() calls set_sync_on_close on its writer, once one is
// given, and keeps the result.
class setting_sink final : public blfx::byte_sink {
public:
  blfx::result<void> write(std::span<const std::byte> d) override {
    if (target != nullptr && !answer) {
      answer.emplace(target->set_sync_on_close(false));
    }
    size_ += d.size();
    return {};
  }
  blfx::result<void> write_at(std::uint64_t, std::span<const std::byte>) override { return {}; }
  blfx::result<void> flush() override { return {}; }
  std::uint64_t size() const noexcept override { return size_; }

  writer* target = nullptr;
  std::optional<blfx::result<void>> answer;

private:
  std::uint64_t size_ = 0;
};

void expect_invalid_state(const blfx::result<void>& r, const char* message) {
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_state);
  EXPECT_EQ(r.error().message, message);
}

}  // namespace

// The setter's states, as set_compression_level's: refused on a moved-from,
// busy or closed writer; accepted before close, on a failed writer too.
TEST(SyncOnClose, SetterStates) {
  auto s = blfx::test::make_sink_writer();
  EXPECT_TRUE(s->set_sync_on_close(false).has_value());
  EXPECT_TRUE(s->set_sync_on_close(true).has_value());

  writer moved = std::move(*s.w);
  expect_invalid_state(s->set_sync_on_close(false), "the writer was moved from");
  ASSERT_TRUE(moved.close().has_value());
  expect_invalid_state(moved.set_sync_on_close(false), "the writer is closed");

  // From a sink callback, while the writer is busy writing a container.
  {
    auto sink = std::make_unique<setting_sink>();
    setting_sink& callbacks = *sink;
    writer w = writer_over(std::move(sink));
    callbacks.target = &w;
    ASSERT_TRUE(blfx::test::write_bytes(w, make_object(86, 56, 1)).has_value());
    ASSERT_TRUE(w.flush(flush_mode::container).has_value());
    ASSERT_TRUE(callbacks.answer.has_value());
    expect_invalid_state(*callbacks.answer,
                         "the writer is busy writing an object (a call from encode_to, encode_with or a sink "
                         "callback)");
    callbacks.target = nullptr;
  }

  // A failed writer accepts it.
  auto f = blfx::test::make_sink_writer();
  ASSERT_TRUE(blfx::test::write_bytes(*f, make_object(86, 56, 1)).has_value());
  f.state->fail_write = f.state->writes;
  ASSERT_FALSE(f->flush(flush_mode::container).has_value());
  EXPECT_TRUE(f->set_sync_on_close(false).has_value());
  EXPECT_FALSE(f->close().has_value());
}

// A caller's sink is flushed with its flush() at close, the option off too,
// after the header rewrite; its flush's failure is close()'s result.
TEST(SyncOnClose, CallerSinkFlushedOnceWithOptionOff) {
  for (const bool on : {true, false}) {
    SCOPED_TRACE(on ? "on" : "off");
    auto s = blfx::test::make_sink_writer();
    ASSERT_TRUE(s->set_sync_on_close(on).has_value());
    ASSERT_TRUE(blfx::test::write_bytes(*s, make_object(86, 56, 1)).has_value());
    ASSERT_TRUE(s->close().has_value());
    EXPECT_EQ(s.state->flushes, 1);
    // The last container, the header rewrite, then the flush.
    EXPECT_EQ(s.state->last_calls(3), "waf");
  }
  auto s = blfx::test::make_sink_writer();
  ASSERT_TRUE(s->set_sync_on_close(false).has_value());
  s.state->fail_flush = true;
  const auto c = s->close();
  ASSERT_FALSE(c.has_value());
  EXPECT_EQ(c.error().code, errc::io_error);
  EXPECT_EQ(c.error().message, "failing_sink: flush failed");
  EXPECT_EQ(s.state->flushes, 1);
}

// A caller's wrapper around a create_file_sink() sink is a caller's sink:
// its flush() is called at close with the option off.
TEST(SyncOnClose, WrapperAroundAFileSinkIsFlushed) {
  temp_dir dir;
  int flushes = 0;
  writer w = writer_over(std::make_unique<wrapping_sink>(file_sink_at(dir / "w.blf"), flushes));
  ASSERT_TRUE(w.set_sync_on_close(false).has_value());
  ASSERT_TRUE(blfx::test::write_bytes(w, make_object(86, 56, 1)).has_value());
  ASSERT_TRUE(w.close().has_value());
  EXPECT_EQ(flushes, 1);
  EXPECT_EQ(objects_in(dir / "w.blf"), 1);
}

// create_file_sink() sinks made and destroyed on some threads while others
// give theirs to writers (each writer::create looks its sink up in the
// registry): the registry's lock orders every access (ThreadSanitizer
// reports a race without it).
TEST(SyncOnClose, RegistryUnderConcurrentUse) {
  temp_dir dir;
  constexpr int rounds = 60;
  std::atomic<int> failures{0};
  const auto makers = [&](int id) {
    const fs::path path = dir / ("m" + std::to_string(id) + ".blf").c_str();
    for (int i = 0; i < rounds; ++i) {
      auto sink = blfx::create_file_sink(path);
      if (!sink) {
        ++failures;
      }
    }
  };
  const auto writers = [&](int id) {
    const fs::path path = dir / ("w" + std::to_string(id) + ".blf").c_str();
    for (int i = 0; i < rounds; ++i) {
      auto sink = blfx::create_file_sink(path);
      if (!sink) {
        ++failures;
        continue;
      }
      auto w = writer::create(std::move(sink).value());
      if (!w || !w.value().set_sync_on_close(false) || !w.value().close()) {
        ++failures;
      }
    }
  };
  std::vector<std::thread> threads;
  for (int id = 0; id < 2; ++id) {
    threads.emplace_back(makers, id);
    threads.emplace_back(writers, id);
  }
  for (auto& t : threads) {
    t.join();
  }
  EXPECT_EQ(failures.load(), 0);
}

#if BLFX_TEST_INTERNAL

namespace {

using blfx::detail::file_sink_registry;
using blfx::detail::file_sink_syncs;

// A writer over a closing_test_sink, treated as a file it opened (close()
// syncs it through flush_for_close, then closes it).
writer closing_writer(const std::shared_ptr<blfx::test::sink_state>& state) {
  blfx::writer_options o;
  o.compression_level = 0;
  auto made = blfx::detail::writer_access::create_closing(std::make_unique<blfx::test::closing_test_sink>(state), o);
  if (!made) {
    throw std::runtime_error("create_closing failed: " + made.error().message);
  }
  return std::move(made).value();
}

// A writer over a registered_test_sink: one of blfx's own file sinks given
// to writer::create(sink).
writer registered_writer(const std::shared_ptr<blfx::test::sink_state>& state) {
  blfx::writer_options o;
  o.compression_level = 0;
  auto made = writer::create(std::make_unique<blfx::test::registered_test_sink>(state), o);
  if (!made) {
    throw std::runtime_error("writer::create failed: " + made.error().message);
  }
  return std::move(made).value();
}

std::size_t registry_size() { return file_sink_registry::get().size(); }

}  // namespace

// The file writer::create(path) opens: one operating-system sync at close by
// default, none with the option off; an explicit flush(file) syncs either
// way. The file is complete in every case. The writer's own file is never
// put in the registry.
TEST(SyncOnClose, WriterOpenedFileSyncs) {
  struct row {
    std::optional<bool> on;  // empty: never set
    bool flush_file;
    std::uint64_t syncs;
  };
  for (const row r : {row{{}, false, 1}, row{true, false, 1}, row{false, false, 0}, row{true, true, 2},
                      row{false, true, 1}}) {
    SCOPED_TRACE(std::string(r.on ? (*r.on ? "on" : "off") : "default") + (r.flush_file ? ", flush(file)" : ""));
    temp_dir dir;
    const std::size_t registered = registry_size();
    const std::uint64_t before = file_sink_syncs();
    writer w = writer_at(dir / "f.blf");
    EXPECT_EQ(registry_size(), registered);
    if (r.on) {
      ASSERT_TRUE(w.set_sync_on_close(*r.on).has_value());
    }
    ASSERT_TRUE(blfx::test::write_bytes(w, make_object(86, 56, 1)).has_value());
    if (r.flush_file) {
      ASSERT_TRUE(w.flush(flush_mode::both).has_value());
    }
    ASSERT_TRUE(w.close().has_value());
    EXPECT_EQ(file_sink_syncs() - before, r.syncs);
    EXPECT_EQ(registry_size(), registered);
    EXPECT_EQ(objects_in(dir / "f.blf"), 1);
  }
}

// A create_file_sink() sink given to writer::create(sink): the same counts.
// It is in the registry while it lives, and leaves it when destroyed.
TEST(SyncOnClose, CreateFileSinkSyncs) {
  struct row {
    std::optional<bool> on;
    bool flush_file;
    std::uint64_t syncs;
  };
  for (const row r : {row{{}, false, 1}, row{true, false, 1}, row{false, false, 0}, row{true, true, 2},
                      row{false, true, 1}}) {
    SCOPED_TRACE(std::string(r.on ? (*r.on ? "on" : "off") : "default") + (r.flush_file ? ", flush(file)" : ""));
    temp_dir dir;
    const std::size_t registered = registry_size();
    const std::uint64_t before = file_sink_syncs();
    auto sink = file_sink_at(dir / "f.blf");
    const blfx::byte_sink* const address = sink.get();
    EXPECT_EQ(registry_size(), registered + 1);
    EXPECT_TRUE(file_sink_registry::get().contains(address));
    {
      writer w = writer_over(std::move(sink));
      if (r.on) {
        ASSERT_TRUE(w.set_sync_on_close(*r.on).has_value());
      }
      ASSERT_TRUE(blfx::test::write_bytes(w, make_object(86, 56, 1)).has_value());
      if (r.flush_file) {
        ASSERT_TRUE(w.flush(flush_mode::both).has_value());
      }
      ASSERT_TRUE(w.close().has_value());
      EXPECT_EQ(file_sink_syncs() - before, r.syncs);
      // A sink given to create() lives until the writer is destroyed.
      EXPECT_TRUE(file_sink_registry::get().contains(address));
    }
    EXPECT_EQ(registry_size(), registered);
    EXPECT_FALSE(file_sink_registry::get().contains(address));
    EXPECT_EQ(objects_in(dir / "f.blf"), 1);
  }
}

// A caller's wrapper around a create_file_sink() sink is durable: the
// wrapped file sink's flush() syncs, the option off too.
TEST(SyncOnClose, WrapperAroundAFileSinkSyncs) {
  temp_dir dir;
  int flushes = 0;
  const std::uint64_t before = file_sink_syncs();
  writer w = writer_over(std::make_unique<wrapping_sink>(file_sink_at(dir / "w.blf"), flushes));
  ASSERT_TRUE(w.set_sync_on_close(false).has_value());
  ASSERT_TRUE(w.close().has_value());
  EXPECT_EQ(file_sink_syncs() - before, 1u);
}

// A released file sink refuses flush_for_close either way, as every call but
// size() after close().
TEST(SyncOnClose, ReleasedFileSinkRefusesFlushForClose) {
  temp_dir dir;
  auto made = blfx::detail::create_closing_file_sink(dir / "r.blf");
  ASSERT_TRUE(made.has_value());
  blfx::detail::closing_sink& sink = *made.value();
  ASSERT_TRUE(sink.flush_for_close(false).has_value());
  ASSERT_TRUE(sink.close().has_value());
  const std::uint64_t before = file_sink_syncs();
  for (const bool durable : {false, true}) {
    const auto r = sink.flush_for_close(durable);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, errc::io_error);
    EXPECT_EQ(r.error().message, "the file is closed");
  }
  EXPECT_EQ(file_sink_syncs(), before);
}

// The close from the destructor and from a move assignment honours the
// option.
TEST(SyncOnClose, DestructorAndAssignmentCloseHonourTheOption) {
  for (const bool on : {true, false}) {
    SCOPED_TRACE(on ? "on" : "off");
    const std::uint64_t want = on ? 1 : 0;
    temp_dir dir;
    std::uint64_t before = file_sink_syncs();
    {
      writer w = writer_at(dir / "d.blf");
      ASSERT_TRUE(w.set_sync_on_close(on).has_value());
      ASSERT_TRUE(blfx::test::write_bytes(w, make_object(86, 56, 1)).has_value());
    }
    EXPECT_EQ(file_sink_syncs() - before, want);
    EXPECT_EQ(objects_in(dir / "d.blf"), 1);

    before = file_sink_syncs();
    {
      writer w = writer_over(file_sink_at(dir / "a.blf"));
      ASSERT_TRUE(w.set_sync_on_close(on).has_value());
      ASSERT_TRUE(blfx::test::write_bytes(w, make_object(86, 56, 1)).has_value());
      auto s = blfx::test::make_sink_writer();
      w = std::move(*s.w);  // closes the file's writer
      EXPECT_EQ(file_sink_syncs() - before, want);
    }
    EXPECT_EQ(objects_in(dir / "a.blf"), 1);
  }
}

// The steps of close() in order: the last container, the header rewrite, the
// close-time flush (a sync with the option on, none off), then the file's
// release; for a writer's own file and for a registered file sink (which the
// writer never releases).
TEST(SyncOnClose, CloseStepsInOrder) {
  for (const bool on : {true, false}) {
    SCOPED_TRACE(on ? "on" : "off");
    {
      auto state = std::make_shared<blfx::test::sink_state>();
      writer w = closing_writer(state);
      ASSERT_TRUE(w.set_sync_on_close(on).has_value());
      ASSERT_TRUE(blfx::test::write_bytes(w, make_object(86, 56, 1)).has_value());
      ASSERT_TRUE(w.close().has_value());
      EXPECT_EQ(state->last_calls(4), on ? "wafc" : "wanc");
      EXPECT_EQ(state->flushes, on ? 1 : 0);
      EXPECT_EQ(state->skipped_syncs, on ? 0 : 1);
      EXPECT_EQ(state->calls_after_close, 0);
    }
    {
      auto state = std::make_shared<blfx::test::sink_state>();
      writer w = registered_writer(state);
      ASSERT_TRUE(w.set_sync_on_close(on).has_value());
      ASSERT_TRUE(blfx::test::write_bytes(w, make_object(86, 56, 1)).has_value());
      ASSERT_TRUE(w.close().has_value());
      EXPECT_EQ(state->last_calls(3), on ? "waf" : "wan");
      EXPECT_EQ(state->closes, 0);
    }
  }
}

// A failed writer's close and the close of a writer whose flush failed
// (the container it held kept and written by close) still finish the file,
// with the option on and off, and apply it.
TEST(SyncOnClose, FailedAndHeldClosesFinishTheFile) {
  for (const bool on : {true, false}) {
    SCOPED_TRACE(on ? "on" : "off");
    {
      // Failed by a container write: the file keeps the first container.
      auto state = std::make_shared<blfx::test::sink_state>();
      writer w = closing_writer(state);
      ASSERT_TRUE(blfx::test::write_bytes(w, make_object(86, 56, 1)).has_value());
      ASSERT_TRUE(w.flush(flush_mode::container).has_value());
      ASSERT_TRUE(blfx::test::write_bytes(w, make_object(86, 56, 2)).has_value());
      state->fail_write = state->writes;
      ASSERT_FALSE(w.flush(flush_mode::container).has_value());
      ASSERT_TRUE(w.set_sync_on_close(on).has_value());
      EXPECT_FALSE(w.close().has_value());
      EXPECT_EQ(state->skipped_syncs, on ? 0 : 1);
      EXPECT_EQ(state->flushes, on ? 1 : 0);
      const auto out = blfx::test::read_all(state->bytes);
      EXPECT_TRUE(out.ended);
      EXPECT_EQ(out.objects(), 1u);
      EXPECT_EQ(blfx::test::read_le(state->bytes, 0x10, 8), state->bytes.size());  // header rewritten
    }
    {
      // Failed by a flush: the held container is written by close().
      auto state = std::make_shared<blfx::test::sink_state>();
      writer w = closing_writer(state);
      ASSERT_TRUE(blfx::test::write_bytes(w, make_object(86, 56, 1)).has_value());
      state->fail_flush = true;
      ASSERT_FALSE(w.flush(flush_mode::file).has_value());
      state->fail_flush = false;
      ASSERT_TRUE(w.set_sync_on_close(on).has_value());
      EXPECT_FALSE(w.close().has_value());
      EXPECT_EQ(state->skipped_syncs, on ? 0 : 1);
      EXPECT_EQ(state->flushes, on ? 2 : 1);
      const auto out = blfx::test::read_all(state->bytes);
      EXPECT_TRUE(out.ended);
      EXPECT_EQ(out.objects(), 1u);
      EXPECT_EQ(blfx::test::read_le(state->bytes, 0x10, 8), state->bytes.size());
    }
  }
}

// After a throw out of close() once the header is rewritten and the sink
// flushed (here from the file's release), the setter is refused (closing),
// and close() called again finishes without syncing again.
TEST(SyncOnClose, ClosingStateAndRetriedClose) {
  for (const bool on : {true, false}) {
    SCOPED_TRACE(on ? "on" : "off");
    auto state = std::make_shared<blfx::test::sink_state>();
    writer w = closing_writer(state);
    ASSERT_TRUE(w.set_sync_on_close(on).has_value());
    ASSERT_TRUE(blfx::test::write_bytes(w, make_object(86, 56, 1)).has_value());
    state->throw_close = true;
    EXPECT_THROW((void)w.close(), std::runtime_error);
    expect_invalid_state(w.set_sync_on_close(!on), "the writer is closing; call close() again");
    const int flushes = state->flushes;
    const int skipped = state->skipped_syncs;
    EXPECT_EQ(flushes + skipped, 1);
    const auto again = w.close();
    ASSERT_FALSE(again.has_value());
    EXPECT_EQ(again.error().message, "closing the file was interrupted by an exception");
    EXPECT_EQ(state->flushes, flushes);
    EXPECT_EQ(state->skipped_syncs, skipped);
    EXPECT_EQ(state->calls_after_close, 0);
    expect_invalid_state(w.set_sync_on_close(on), "the writer is closed");
  }
}

// Each file sink's constructor runs to its end before the sink is put in
// the registry (create_file_sink() registers it after construction), and
// create_closing_file_sink() never registers.
namespace {
std::size_t size_seen_in_constructor = 0;
void record_registry_size() noexcept { size_seen_in_constructor = file_sink_registry::get().size(); }
}  // namespace

TEST(SyncOnClose, RegisteredOnlyAfterConstruction) {
  temp_dir dir;
  const std::size_t registered = registry_size();
  blfx::detail::set_file_sink_constructed_hook(&record_registry_size);
  size_seen_in_constructor = ~std::size_t{0};
  auto sink = blfx::create_file_sink(dir / "c.blf");
  const std::size_t seen = size_seen_in_constructor;
  size_seen_in_constructor = ~std::size_t{0};
  auto closing = blfx::detail::create_closing_file_sink(dir / "d.blf");
  const std::size_t seen_closing = size_seen_in_constructor;
  blfx::detail::set_file_sink_constructed_hook(nullptr);
  ASSERT_TRUE(sink.has_value());
  ASSERT_TRUE(closing.has_value());
  EXPECT_EQ(seen, registered);
  EXPECT_EQ(seen_closing, registered + 1);
  EXPECT_EQ(registry_size(), registered + 1);
  EXPECT_TRUE(file_sink_registry::get().contains(sink.value().get()));
  EXPECT_FALSE(file_sink_registry::get().contains(closing.value().get()));
}

#endif  // BLFX_TEST_INTERNAL
