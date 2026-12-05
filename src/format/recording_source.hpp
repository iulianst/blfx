// A byte source that watches another's reads (internal): it counts the
// reads that failed and keeps the first failure. The object stream and the
// container reader pass a source's error on with its own code, and a
// source's errc::truncated (a file that became shorter while open) cannot
// be told from a cut container or object by its code, so a caller that
// must tell a source error from a property of the file asks here whether
// the source failed (docs/format-notes.md §15, §16).
#ifndef BLFX_SRC_FORMAT_RECORDING_SOURCE_HPP
#define BLFX_SRC_FORMAT_RECORDING_SOURCE_HPP

#include <blfx/error.hpp>
#include <blfx/io.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace blfx::detail {

class recording_source final : public byte_source {
public:
  // `inner` must outlive this source.
  explicit recording_source(byte_source& inner) noexcept : inner_(&inner) {}
  std::uint64_t size() const noexcept override { return inner_->size(); }
  result<void> read_at(std::uint64_t offset, std::span<std::byte> out) override {
    auto read = inner_->read_at(offset, out);
    if (!read) {
      ++failures_;
      if (!failure_) {
        failure_ = read.error();
      }
    }
    return read;
  }
  // The first failure the inner source reported, if any.
  [[nodiscard]] const std::optional<error>& failure() const noexcept { return failure_; }
  // How many reads of the inner source have failed so far: a caller
  // compares it before and after a step.
  [[nodiscard]] std::uint64_t failures() const noexcept { return failures_; }

private:
  byte_source* inner_;
  std::uint64_t failures_ = 0;
  std::optional<error> failure_;
};

}  // namespace blfx::detail

#endif
