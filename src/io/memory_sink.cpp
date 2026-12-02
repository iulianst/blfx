// byte_sink's defaults and the in-memory sink.
#include <blfx/io.hpp>

#include "../result_util.hpp"
#include "append_bytes.hpp"

#include <cstring>

namespace blfx {

byte_sink::~byte_sink() = default;

result<void> byte_sink::truncate(std::uint64_t) {
  return detail::fail(errc::not_supported, "this sink cannot be truncated");
}

memory_sink::memory_sink() = default;
memory_sink::~memory_sink() = default;

result<void> memory_sink::write(std::span<const std::byte> data) {
  // `data` may be (part of) bytes(): append_bytes copies it before growing.
  if (!detail::append_bytes(bytes_, data)) {
    // Mirrors the file sink's "beyond the largest file offset".
    return detail::fail(errc::invalid_argument, "write beyond the largest memory sink", bytes_.size());
  }
  return {};
}

result<void> memory_sink::write_at(std::uint64_t offset, std::span<const std::byte> data) {
  // Compared in u64 without forming offset + data.size(), which could wrap.
  const std::uint64_t have = bytes_.size();
  if (offset > have || have - offset < data.size()) {
    return detail::fail(errc::invalid_argument, "rewrite past the end of the memory sink", offset);
  }
  if (data.empty()) {
    return {};
  }
  const auto start = static_cast<std::size_t>(offset);  // offset <= bytes_.size() here
  // memmove: `data` may overlap the range it replaces (a span over bytes()).
  std::memmove(bytes_.data() + start, data.data(), data.size());
  return {};
}

result<void> memory_sink::flush() { return {}; }

result<void> memory_sink::truncate(std::uint64_t new_size) {
  if (new_size > bytes_.size()) {
    return detail::fail(errc::invalid_argument, "truncate cannot grow the memory sink", new_size);
  }
  bytes_.resize(static_cast<std::size_t>(new_size));  // new_size <= bytes_.size() here
  return {};
}

std::uint64_t memory_sink::size() const noexcept { return bytes_.size(); }

const std::vector<std::byte>& memory_sink::bytes() const noexcept { return bytes_; }

}  // namespace blfx
