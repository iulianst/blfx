// Reads a whole synthetic file through blfx::reader and records what it
// returned, for the object stream and reader tests (public API only).
#ifndef BLFX_TESTS_SUPPORT_OBJECT_READ_HPP
#define BLFX_TESTS_SUPPORT_OBJECT_READ_HPP

#include <blfx/error.hpp>
#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace blfx::test {

// One call of next() that returned an object or an error.
struct read_event {
  bool is_error = false;
  blfx::error error{blfx::errc::invalid_state, 0, 0, 0, false, {}};
  std::uint32_t type = 0;
  blfx::object_flags flags = blfx::object_flags::none;
  std::vector<std::byte> bytes;
};

struct read_outcome {
  std::optional<blfx::error> open_error;
  std::vector<read_event> events;
  bool ended = false;  // next() returned empty
  std::uint64_t calls = 0;

  std::size_t objects() const {
    std::size_t n = 0;
    for (const auto& e : events) {
      n += e.is_error ? 0 : 1;
    }
    return n;
  }
  std::vector<blfx::errc> errors() const {
    std::vector<blfx::errc> v;
    for (const auto& e : events) {
      if (e.is_error) {
        v.push_back(e.error.code);
      }
    }
    return v;
  }
  // The objects only, in order.
  std::vector<read_event> object_events() const {
    std::vector<read_event> v;
    for (const auto& e : events) {
      if (!e.is_error) {
        v.push_back(e);
      }
    }
    return v;
  }
};

// Records the result of one next() call; true when it was the end.
inline bool record_next(const blfx::result<std::optional<blfx::object_view>>& r, read_outcome& out) {
  read_event e;
  if (!r) {
    e.is_error = true;
    e.error = r.error();
    out.events.push_back(e);
    return false;
  }
  const auto& got = r.value();
  if (!got) {
    out.ended = true;
    return true;
  }
  e.type = got->type();
  e.flags = got->anomalies();
  const auto bytes = got->bytes();
  e.bytes.assign(bytes.begin(), bytes.end());
  out.events.push_back(e);
  return false;
}

// Calls next() until it returns empty or `max_calls` calls were made.
inline read_outcome read_reader(blfx::reader& reader, std::uint64_t max_calls = 100000) {
  read_outcome out;
  while (out.calls < max_calls) {
    ++out.calls;
    if (record_next(reader.next(), out)) {
      break;
    }
  }
  return out;
}

inline read_outcome read_all(const std::vector<std::byte>& file, const blfx::reader_options& options = {},
                             std::uint64_t max_calls = 100000) {
  auto opened = blfx::reader::open(blfx::make_memory_source(file), options);
  if (!opened) {
    read_outcome out;
    out.open_error = opened.error();
    return out;
  }
  return read_reader(opened.value(), max_calls);
}

}  // namespace blfx::test

#endif
