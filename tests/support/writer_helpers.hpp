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

// A writer over `sink`, whose storage is `state`; throws when create() fails.
inline sink_writer make_sink_writer_over(std::shared_ptr<sink_state> state, std::unique_ptr<blfx::byte_sink> sink,
                                         const blfx::writer_options& options = {}) {
  sink_writer s;
  s.state = std::move(state);
  auto made = blfx::writer::create(std::move(sink), options);
  if (!made) {
    throw std::runtime_error("writer::create failed: " + made.error().message);
  }
  s.w.emplace(std::move(made).value());
  return s;
}

// The parts of a closed file (docs/format-notes.md §8, §15): the data region
// [0, 0x48), then the tail region (0x50 bytes) and the final region (0x54
// bytes) the header's 0x48, 0x50 and 0x54 name. A file whose 0x48 is 0 (no
// tail: a failed writer, a version field below 4010600, or a file never
// closed) is all data. Throws std::runtime_error when the three fields do
// not describe the file exactly (0x48 below 144 or past the end, or 0x48 +
// 0x50 + 0x54 other than its size).
struct closed_file_parts {
  std::vector<std::byte> data;
  std::vector<std::byte> tail;
  std::vector<std::byte> final_region;
  bool has_tail = false;
};

inline closed_file_parts closed_parts(const std::vector<std::byte>& file) {
  if (file.size() < 144) {
    throw std::runtime_error("closed_parts: shorter than the file header");
  }
  const std::uint64_t at = read_le(file, 0x48, 8);
  const std::uint64_t tail = read_le(file, 0x50, 4);
  const std::uint64_t fin = read_le(file, 0x54, 4);
  closed_file_parts p;
  if (at == 0) {
    if (tail != 0 || fin != 0) {
      throw std::runtime_error("closed_parts: 0x50 or 0x54 set without 0x48");
    }
    p.data = file;
    return p;
  }
  const std::uint64_t size = file.size();
  if (at < 144 || at > size || tail > size - at || fin != size - at - tail) {
    throw std::runtime_error("closed_parts: 0x48, 0x50 and 0x54 do not describe the file");
  }
  const auto a = static_cast<std::ptrdiff_t>(at);
  const auto t = static_cast<std::ptrdiff_t>(at + tail);
  p.data.assign(file.begin(), file.begin() + a);
  p.tail.assign(file.begin() + a, file.begin() + t);
  p.final_region.assign(file.begin() + t, file.end());
  p.has_tail = true;
  return p;
}

// closed_parts(file).data.
inline std::vector<std::byte> data_region(const std::vector<std::byte>& file) { return closed_parts(file).data; }

// The data region past the 144-byte header: the data containers.
inline std::vector<std::byte> data_containers(const std::vector<std::byte>& file) {
  const std::vector<std::byte> d = data_region(file);
  return std::vector<std::byte>(d.begin() + 144, d.end());
}

// Empty when `file` is a closed file holding no object, as a writer with no
// object accepted writes it at close (docs/format-notes.md §8): 0x20 = 0, a
// data region of one empty container (payload length 0, at any level), a
// closing tail and a final region; else what differs.
inline std::string no_object_file_problem(const std::vector<std::byte>& file) {
  closed_file_parts p;
  try {
    p = closed_parts(file);
  } catch (const std::exception& e) {
    return e.what();
  }
  if (!p.has_tail) {
    return "no closing tail";
  }
  if (read_le(file, 0x20, 4) != 0) {
    return "0x20 is not 0";
  }
  const walked_file w = walk_file(p.data);
  if (!w.clean) {
    return "data region: " + w.problem;
  }
  if (w.containers.size() != 1 || w.containers[0].declared_length != 0) {
    return "the data region is not one empty container";
  }
  return {};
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

// The time offset rule's cases (docs/format-notes.md §3 step 2, §8): flags
// and a raw timestamp for an object of 32 bytes or more, and whether the
// writer refuses it because its exact time offset reaches 2^63 ns =
// 9223372036854775808 ns. Worked by hand: under bit 0 the offset is raw x
// 10000 ns, so 922337203685477 gives 9223372036854770000 (below) and
// 922337203685478 gives 9223372036854780000 (reached); 10^17 gives 10^21,
// which a 64-bit product would wrap to 3875820019684212736 (below 2^63:
// 10^21 - 54 x 2^64), and 1844674407370956 gives 2^64 + 8384 (wrapped:
// 8384); under bit 1 (bit 0 clear) the offset is raw ns; with neither bit
// (0, 4, 0x80000000) there is none, whatever raw holds.
struct time_offset_case {
  std::uint32_t flags;
  std::uint64_t raw;
  bool refused;
};

inline std::vector<time_offset_case> time_offset_cases() {
  constexpr std::uint64_t two_63 = std::uint64_t{1} << 63;
  constexpr std::uint64_t max64 = ~std::uint64_t{0};
  constexpr std::uint64_t e17 = 100000000000000000u;
  return {
      {1u, e17, true},
      {1u, 922337203685477u, false},
      {1u, 922337203685478u, true},
      {1u, 1844674407370956u, true},
      {1u, max64, true},
      {3u, e17, true},
      {0xFFFFFFFFu, e17, true},
      {2u, two_63 - 1, false},
      {2u, two_63, true},
      {2u, max64, true},
      {0x80000002u, two_63, true},
      {0u, two_63, false},
      {0u, max64, false},
      {4u, two_63, false},
      {4u, max64, false},
      {0x80000000u, two_63, false},
      {0x80000000u, max64, false},
  };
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
