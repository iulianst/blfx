// Runs blfx's container reader over a whole synthetic file and records what
// it returned, for the container tests (internal API: needs src/ on the
// include path).
#ifndef BLFX_TESTS_SUPPORT_CONTAINER_SCAN_HPP
#define BLFX_TESTS_SUPPORT_CONTAINER_SCAN_HPP

#include "format/container_reader.hpp"

#include <blfx/error.hpp>
#include <blfx/io.hpp>
#include <blfx/options.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace blfx::test {

// One call of next() that returned a container or an error.
struct scan_event {
  bool is_error = false;
  blfx::error error{blfx::errc::invalid_state, 0, 0, 0, false, {}};
  std::uint64_t file_offset = 0;
  std::uint16_t method = 0;
  bool length_mismatch = false;
  std::vector<std::byte> payload;
};

struct scan_outcome {
  std::optional<blfx::error> open_error;  // the open failed
  std::vector<scan_event> events;          // in order
  bool ended = false;                       // next() returned empty (the scan ended)
  std::uint64_t calls = 0;                  // calls of next()
  std::uint64_t positions = 0;              // positions_examined() at the end

  std::size_t containers() const {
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
};

// The header length at 0x04 of `file`, read by hand (0 when too short).
inline std::uint32_t header_length_of(const std::vector<std::byte>& file) {
  if (file.size() < 8) {
    return 0;
  }
  std::uint32_t v = 0;
  for (int i = 3; i >= 0; --i) {
    v = (v << 8) | std::to_integer<std::uint32_t>(file[static_cast<std::size_t>(4 + i)]);
  }
  return v;
}

// Opens a reader over [header_length, source size) of `source` and calls
// next() until it returns empty or `max_calls` calls were made.
inline scan_outcome scan_source(blfx::byte_source& source, std::uint32_t header_length,
                                const blfx::reader_options& options = {}, std::uint64_t max_calls = 1000000) {
  scan_outcome out;
  auto opened = blfx::detail::container_reader::open(source, header_length, source.size(), options);
  if (!opened) {
    out.open_error = opened.error();
    return out;
  }
  auto& reader = opened.value();
  while (out.calls < max_calls) {
    ++out.calls;
    auto r = reader.next();
    if (!r) {
      scan_event e;
      e.is_error = true;
      e.error = r.error();
      out.events.push_back(e);
      continue;
    }
    const auto& got = r.value();
    if (!got) {
      out.ended = true;
      break;
    }
    const auto& c = *got;
    scan_event e;
    e.file_offset = c.file_offset;
    e.method = c.method;
    e.length_mismatch = c.length_mismatch;
    e.payload.assign(c.payload.begin(), c.payload.end());
    out.events.push_back(e);
  }
  out.positions = reader.positions_examined();
  return out;
}

// The same over a memory copy of `file`, with its header length.
inline scan_outcome scan_containers(const std::vector<std::byte>& file, const blfx::reader_options& options = {},
                                    std::uint64_t max_calls = 1000000) {
  auto source = blfx::make_memory_source(file);
  return scan_source(*source, header_length_of(file), options, max_calls);
}

}  // namespace blfx::test

#endif
