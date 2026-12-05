// The seek key (docs/format-notes.md §16).
#include "seek_key.hpp"

#include <blfx/endian.hpp>

namespace blfx::detail {

namespace {
constexpr std::size_t flags_at = 16;      // CAN_and_General §3.1.4
constexpr std::size_t timestamp_at = 24;  // CAN_and_General §3.1.4
}  // namespace

std::optional<std::uint64_t> object_raw_timestamp(std::span<const std::byte> first,
                                                  std::uint32_t object_size) noexcept {
  if (object_size < seek_key_min_size || first.size() < seek_key_min_size) {
    return std::nullopt;
  }
  return load_le<std::uint64_t>(first, timestamp_at);
}

std::optional<std::uint64_t> object_seek_key(std::span<const std::byte> first, std::uint32_t object_size) noexcept {
  if (object_size < seek_key_min_size || first.size() < seek_key_min_size) {
    return std::nullopt;
  }
  const auto flags = load_le<std::uint32_t>(first, flags_at);
  const auto raw = load_le<std::uint64_t>(first, timestamp_at);
  if (!flags || !raw) {
    return std::nullopt;
  }
  return seek_key(*flags, *raw);
}

}  // namespace blfx::detail
