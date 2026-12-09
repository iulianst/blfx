// write(object_view) of an object whose bytes lie in memory the sink changes
// or frees when it is written to (blfx/writer.hpp, write(object_view)): a
// memory_sink's own bytes(), and a caller's sink that moves the memory the
// object lies in on every write(), freeing or overwriting the old block. The
// object makes the writer end one or more containers while it is placed, so
// the sink runs in the middle of the write. The file must be byte for byte
// the file written by the same steps from a copy of the object that nothing
// changes: the object's bytes, its inner pad, the header's object count and
// last object time (0x38) included. Each object read back is also compared
// with the bytes written, and 0x38 with the time worked out by hand, since
// the reference file goes through the same writer code. A sink that fails
// or throws while such a write ends a container leaves the writer failed,
// with nothing read from the freed memory. Public API only.
#include "blf_builder.hpp"
#include "failing_sink.hpp"
#include "object_read.hpp"
#include "writer_helpers.hpp"

#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/system_time.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using blfx::test::make_sink_writer;
using blfx::test::read_le;
using blfx::test::read_time;
using blfx::test::same_time;
using blfx::test::timed_object;
using blfx::test::write_bytes;

// Every case starts its measurement at 2026-12-08 (a Tuesday) 10:20:30.400.
blfx::writer_options options_at(int level) {
  blfx::writer_options o;
  o.compression_level = level;
  o.measurement_start = blfx::system_time{2026, 12, 2, 8, 10, 20, 30, 400};
  return o;
}

// The object written from moving memory is of type 72, a padded type
// (format-notes §7): a size that is not a multiple of 4 is followed by 1 to
// 3 pad bytes. The objects written before it are of type 86, which has no
// pad, so they can leave any number of bytes held. Each object carries its
// own timestamp (flags 2: nanoseconds), so a wrong one read for 0x38 shows
// in the header.
std::vector<std::byte> object_of(std::uint32_t size, std::uint64_t timestamp, std::uint32_t seed) {
  return timed_object(72, size, 2, timestamp, seed);
}
std::vector<std::byte> filler_of(std::uint32_t size, std::uint64_t timestamp, std::uint32_t seed) {
  return timed_object(86, size, 2, timestamp, seed);
}

// The steps of one case: `before` written first, at the level the writer was
// made with, then the level switched to `level_after`, then `object` written
// from wherever the case puts it, then the writer closed.
struct steps {
  std::vector<std::vector<std::byte>> before;
  int level_after = 0;
  std::vector<std::byte> object;
};

// 0x38 for a last object whose nanosecond timestamp is `ns`: the start plus
// the offset, cut to whole milliseconds (format-notes §3). Every timestamp
// here keeps the sum inside the start's minute.
blfx::system_time start_plus(std::uint64_t ns) {
  const std::uint64_t ms = 30400 + ns / 1000000;  // 30.400 s into the minute
  return blfx::system_time{2026, 12, 2, 8, 10, 20, static_cast<std::uint16_t>(ms / 1000),
                           static_cast<std::uint16_t>(ms % 1000)};
}

// The same steps through a sink that never moves anything, from a copy of
// the object: the file the case must produce.
std::vector<std::byte> reference_file(const steps& s, int level) {
  auto w = make_sink_writer(options_at(level));
  for (const auto& b : s.before) {
    EXPECT_TRUE(write_bytes(*w, b).has_value());
  }
  EXPECT_TRUE(w->set_compression_level(s.level_after).has_value());
  const std::vector<std::byte> copy = s.object;
  EXPECT_TRUE(write_bytes(*w, copy).has_value());
  EXPECT_TRUE(w->close().has_value());
  return w.bytes();
}

// `got` equals the reference file, reads back as the objects of `s` in
// order, byte for byte, and its 0x38 is the start plus `last_ns`.
void expect_same_file(const std::vector<std::byte>& got, const std::vector<std::byte>& want, const steps& s,
                      std::uint64_t last_ns) {
  ASSERT_EQ(got.size(), want.size());
  const auto at = std::mismatch(got.begin(), got.end(), want.begin()).first;
  EXPECT_TRUE(at == got.end()) << "first difference at file offset " << (at - got.begin());
  std::vector<std::vector<std::byte>> objects = s.before;
  objects.push_back(s.object);
  const auto out = blfx::test::read_all(got);
  EXPECT_TRUE(out.ended);
  const auto events = out.object_events();
  ASSERT_EQ(events.size(), objects.size());
  for (std::size_t i = 0; i < objects.size(); ++i) {
    EXPECT_TRUE(events[i].bytes == objects[i]) << "object " << i << " read back differs";
  }
  EXPECT_EQ(read_le(got, 0x20, 4), objects.size());
  EXPECT_TRUE(same_time(read_time(got, 0x38), start_plus(last_ns))) << "0x38";
}

// ---------------------------------------------------------------- memory_sink

// An object written whole into the first container of a memory_sink, then
// written again from the sink's bytes() while that container's bytes are the
// only copy: the write ends the current container, the sink's vector grows
// to a new block and frees the one the object lies in. At level 0 the
// stored container holds the object verbatim; the level may change before
// the second write (the container it ends and the one it crosses into are
// then compressed).
TEST(SinkAlias, MemorySinkObjectFromItsOwnBytes) {
  for (const int level_after : {0, 6}) {
    SCOPED_TRACE(level_after);
    steps s;
    s.object = object_of(100001, 4886718345, 5);  // pad 3; 4.886718345 s
    s.before = {s.object, filler_of(70000, 4886718346, 6)};
    s.level_after = level_after;
    // After `before` the first container is written (100004 + 70000 stream
    // bytes) and 38932 bytes are held: the object does not fit the room
    // left (92140 bytes).

    auto owned = std::make_unique<blfx::memory_sink>();
    blfx::memory_sink* const sink = owned.get();
    auto made = blfx::writer::create(std::move(owned), options_at(0));
    ASSERT_TRUE(made.has_value());
    blfx::writer& w = made.value();
    for (const auto& b : s.before) {
      ASSERT_TRUE(write_bytes(w, b).has_value());
    }
    ASSERT_TRUE(w.set_compression_level(level_after).has_value());

    const std::vector<std::byte>& held = sink->bytes();
    const auto found = std::search(held.begin(), held.end(), s.object.begin(), s.object.end());
    ASSERT_TRUE(found != held.end()) << "the object is not in the sink's bytes";
    // The container this write ends adds more bytes than the vector has room
    // for, so it must move to a new block: otherwise the case proves nothing.
    ASSERT_LT(held.capacity() - held.size(), std::size_t{131072});
    const std::byte* const block = held.data();
    const std::span<const std::byte> in_sink{&*found, s.object.size()};
    auto view = blfx::object_view::from_bytes(in_sink);
    ASSERT_TRUE(view.has_value());
    const auto r = w.write(view.value());
    ASSERT_TRUE(r.has_value()) << r.error().message;
    EXPECT_NE(sink->bytes().data(), block) << "the sink's vector did not move";
    ASSERT_TRUE(w.close().has_value());

    expect_same_file(sink->bytes(), reference_file(s, 0), s, 4886718345);
  }
}

// ---------------------------------------------------------- a moving sink

// The memory an object can be parked in, owned by the sink. Each write()
// moves it to a new block (as a vector that grows does), and either frees
// the old block (a sanitizer reports a later read of it) or fills it with
// 0xEE and keeps it alive (a later read gets the wrong bytes in any build).
struct moving_state {
  std::vector<std::byte> file;  // everything written, in order
  std::unique_ptr<std::byte[]> area;
  std::size_t area_size = 0;
  bool free_old = true;
  std::vector<std::unique_ptr<std::byte[]>> kept;  // old blocks, when not freed
  int moves = 0;
  int fail_move = 0;           // the move (counted from 1) whose write fails, after moving; 0: none
  bool throw_instead = false;  // that write throws std::runtime_error instead of returning an error

  std::span<const std::byte> park(const std::vector<std::byte>& object) {
    area = std::make_unique<std::byte[]>(object.size());
    area_size = object.size();
    std::copy(object.begin(), object.end(), area.get());
    return {area.get(), area_size};
  }
};

class moving_sink : public blfx::byte_sink {
public:
  explicit moving_sink(std::shared_ptr<moving_state> s) : s_(std::move(s)) {}
  blfx::result<void> write(std::span<const std::byte> data) override {
    if (s_->area) {
      auto moved = std::make_unique<std::byte[]>(s_->area_size);
      std::copy(s_->area.get(), s_->area.get() + s_->area_size, moved.get());
      if (!s_->free_old) {
        std::fill(s_->area.get(), s_->area.get() + s_->area_size, std::byte{0xEE});
        s_->kept.push_back(std::move(s_->area));
      }
      s_->area = std::move(moved);  // frees the old block when not kept
      if (++s_->moves == s_->fail_move) {
        if (s_->throw_instead) {
          throw std::runtime_error("moving_sink: write threw");
        }
        return blfx::test::failed(blfx::error{blfx::errc::io_error, 0, 0, 0, false, "moving_sink: write failed"});
      }
    }
    s_->file.insert(s_->file.end(), data.begin(), data.end());
    return {};
  }
  blfx::result<void> truncate(std::uint64_t n) override {
    if (n > s_->file.size()) {
      return blfx::test::failed(blfx::error{blfx::errc::invalid_argument, n, 0, 0, false, "truncate cannot grow"});
    }
    s_->file.resize(static_cast<std::size_t>(n));
    return {};
  }
  blfx::result<void> write_at(std::uint64_t offset, std::span<const std::byte> data) override {
    if (offset > s_->file.size() || s_->file.size() - offset < data.size()) {
      return blfx::test::failed(blfx::error{blfx::errc::invalid_argument, offset, 0, 0, false, "past the end"});
    }
    std::copy(data.begin(), data.end(), s_->file.begin() + static_cast<std::ptrdiff_t>(offset));
    return {};
  }
  blfx::result<void> flush() override { return {}; }
  std::uint64_t size() const noexcept override { return s_->file.size(); }

private:
  std::shared_ptr<moving_state> s_;
};

struct moving_case {
  const char* name;
  std::vector<std::uint32_t> before;  // sizes of the objects written first
  std::uint32_t object;               // size of the parked object
  int moves;                          // sink writes made during its write: containers it ends
};

// The moved object's timestamp: 12.884901888 s.
constexpr std::uint64_t last_ns = 12884901888ull;

void run_moving(const moving_case& c, int level, bool free_old) {
  SCOPED_TRACE(std::string(c.name) + " level " + std::to_string(level) + (free_old ? " freed" : " overwritten"));
  steps s;
  std::uint32_t seed = 11;
  for (const std::uint32_t n : c.before) {
    s.before.push_back(filler_of(n, 8000000000ull + seed, seed));
    ++seed;
  }
  s.level_after = level;
  s.object = object_of(c.object, last_ns, 99);

  auto state = std::make_shared<moving_state>();
  state->free_old = free_old;
  auto made = blfx::writer::create(std::make_unique<moving_sink>(state), options_at(level));
  ASSERT_TRUE(made.has_value());
  blfx::writer& w = made.value();
  for (const auto& b : s.before) {
    ASSERT_TRUE(write_bytes(w, b).has_value());
  }
  auto view = blfx::object_view::from_bytes(state->park(s.object));
  ASSERT_TRUE(view.has_value());
  const auto r = w.write(view.value());
  ASSERT_TRUE(r.has_value()) << r.error().message;
  EXPECT_EQ(state->moves, c.moves) << "containers ended during the write";
  state->area.reset();  // nothing may read the object after write() returned
  ASSERT_TRUE(w.close().has_value());

  expect_same_file(state->file, reference_file(s, level), s, last_ns);
}

// Stream bytes: a type-86 object takes its size, the type-72 object of
// size n takes n + n % 4 (its pad).
const moving_case moving_cases[] = {
    // 40000 held; the object ends the container once.
    {"crosses one container", {40000}, 100001, 1},
    // 40000 held; 300067 + 3 more bytes end two containers on the way and
    // the object's last byte lies in a third.
    {"crosses into a third container", {40000}, 300067, 2},
    // Nothing held: the object ends one container and fills the next
    // exactly; the container it fills is written after it is counted.
    {"from an empty container, ending full", {}, 262144, 2},
    // 1 byte of room left: the object's first byte fills the container.
    {"one byte of room", {131071}, 5001, 1},
    // The object fills the room exactly: no container ends while its bytes
    // are placed; its pad ends the container after it.
    {"exact fit, pad in the next container", {31075}, 99997, 1},
    // The object fills the room exactly and has no pad: the container is
    // written after it, at the end of the write.
    {"exact fit, no pad", {31072}, 100000, 1},
};

TEST(SinkAlias, MovingSinkFreesTheObjectsMemory) {
  for (const auto& c : moving_cases) {
    for (const int level : {0, 6}) {
      run_moving(c, level, true);
    }
  }
}

TEST(SinkAlias, MovingSinkOverwritesTheObjectsMemory) {
  for (const auto& c : moving_cases) {
    for (const int level : {0, 6}) {
      run_moving(c, level, false);
    }
  }
}

// A failure while the write ends a container, after the sink has freed the
// memory the object lies in: the object crosses into a third container and
// the sink's second write (which would end the second) fails or throws
// after moving. The rest of the object is never read from the freed block,
// the write reports the failure, the writer is failed, and close() leaves
// the file cut back to the first container: the object written before
// counts, the one cut does not.
TEST(SinkAlias, MovingSinkFailingWhileTheObjectIsPlaced) {
  for (const bool throws : {false, true}) {
    for (const int level : {0, 6}) {
      SCOPED_TRACE(std::string(throws ? "throws" : "fails") + " level " + std::to_string(level));
      const auto filler = filler_of(40000, 8000000001ull, 3);
      const auto object = object_of(300067, last_ns, 4);
      auto state = std::make_shared<moving_state>();
      state->fail_move = 2;
      state->throw_instead = throws;
      auto made = blfx::writer::create(std::make_unique<moving_sink>(state), options_at(level));
      ASSERT_TRUE(made.has_value());
      blfx::writer& w = made.value();
      ASSERT_TRUE(write_bytes(w, filler).has_value());
      auto view = blfx::object_view::from_bytes(state->park(object));
      ASSERT_TRUE(view.has_value());
      if (throws) {
        EXPECT_THROW((void)w.write(view.value()), std::runtime_error);
      } else {
        const auto r = w.write(view.value());
        ASSERT_FALSE(r.has_value());
        EXPECT_EQ(r.error().code, blfx::errc::io_error);
      }
      EXPECT_EQ(state->moves, 2);
      state->area.reset();
      const auto again = write_bytes(w, filler);
      ASSERT_FALSE(again.has_value());
      EXPECT_EQ(again.error().code, blfx::errc::io_error);
      (void)w.close();
      const auto out = blfx::test::read_all(state->file);
      const auto events = out.object_events();
      ASSERT_EQ(events.size(), 1u);
      EXPECT_TRUE(events[0].bytes == filler);
      EXPECT_EQ(read_le(state->file, 0x20, 4), 1u);
    }
  }
}

}  // namespace
