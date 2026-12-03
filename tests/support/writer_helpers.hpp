// Helpers for the writer tests: a writer over a failing_sink whose bytes
// outlive it, objects made by the hand assembler, and the header fields
// read back by hand (tests only, public API).
#ifndef BLFX_TESTS_SUPPORT_WRITER_HELPERS_HPP
#define BLFX_TESTS_SUPPORT_WRITER_HELPERS_HPP

#include "blf_builder.hpp"
#include "failing_sink.hpp"

#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/system_time.hpp>
#include <blfx/writer.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace blfx::test {

// A writer and the storage of its sink.
struct sink_writer {
  std::shared_ptr<sink_state> state;
  std::optional<blfx::writer> w;

  const std::vector<std::byte>& bytes() const { return state->bytes; }
  blfx::writer& operator*() { return *w; }
  blfx::writer* operator->() { return &*w; }
};

// A writer over a fresh failing_sink (no failure armed); throws when
// create() fails.
inline sink_writer make_sink_writer(const blfx::writer_options& options = {}, bool truncatable = true) {
  sink_writer s;
  s.state = std::make_shared<sink_state>();
  std::unique_ptr<blfx::byte_sink> sink;
  if (truncatable) {
    sink = std::make_unique<failing_sink>(s.state);
  } else {
    sink = std::make_unique<untruncatable_sink>(s.state);
  }
  auto made = blfx::writer::create(std::move(sink), options);
  if (!made) {
    throw std::runtime_error("writer::create failed: " + made.error().message);
  }
  s.w.emplace(std::move(made).value());
  return s;
}

// Writes `object` (all its bytes) through object_view::from_bytes.
inline blfx::result<void> write_bytes(blfx::writer& w, const std::vector<std::byte>& object) {
  auto view = blfx::object_view::from_bytes(object);
  if (!view) {
    return failed(view.error());
  }
  return w.write(view.value());
}

// An object with a version-1 header holding `flags` and `timestamp`.
inline std::vector<std::byte> timed_object(std::uint32_t type, std::uint32_t size, std::uint32_t flags,
                                           std::uint64_t timestamp, std::uint32_t seed = 1) {
  object_options o;
  o.flags = flags;
  o.timestamp = timestamp;
  return make_object(type, size, seed, o);
}

inline blfx::system_time read_time(const std::vector<std::byte>& file, std::uint64_t offset) {
  const auto f = [&](int i) { return static_cast<std::uint16_t>(read_le(file, offset + 2 * static_cast<std::uint64_t>(i), 2)); };
  return blfx::system_time{f(0), f(1), f(2), f(3), f(4), f(5), f(6), f(7)};
}

inline bool same_time(const blfx::system_time& a, const blfx::system_time& b) {
  return a.year == b.year && a.month == b.month && a.day_of_week == b.day_of_week && a.day == b.day &&
         a.hour == b.hour && a.minute == b.minute && a.second == b.second && a.millisecond == b.millisecond;
}

inline const blfx::system_time zero_time{0, 0, 0, 0, 0, 0, 0, 0};

// "Y-M-D dow h:m:s.ms", for comparisons that print what differs.
inline std::string time_text(const blfx::system_time& t) {
  return std::to_string(t.year) + "-" + std::to_string(t.month) + "-" + std::to_string(t.day) + " dow" +
         std::to_string(t.day_of_week) + " " + std::to_string(t.hour) + ":" + std::to_string(t.minute) + ":" +
         std::to_string(t.second) + "." + std::to_string(t.millisecond);
}

}  // namespace blfx::test

#endif
