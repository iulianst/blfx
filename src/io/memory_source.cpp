// byte_source over an owned memory buffer.
#include <blfx/io.hpp>

#include "../result_util.hpp"

#include <algorithm>
#include <memory>
#include <utility>

namespace blfx {

byte_source::~byte_source() = default;

namespace {

class memory_source final : public byte_source {
public:
  explicit memory_source(std::vector<std::byte> bytes) : bytes_(std::move(bytes)) {}

  std::uint64_t size() const noexcept override { return bytes_.size(); }

  result<void> read_at(std::uint64_t offset, std::span<std::byte> out) override {
    // Compared in u64 without forming offset + out.size(), which could wrap.
    const std::uint64_t have = bytes_.size();
    if (offset > have || have - offset < out.size()) {
      return detail::fail(errc::truncated, "read past the end of the memory source", offset);
    }
    const auto start = static_cast<std::size_t>(offset);  // offset <= bytes_.size() here
    std::copy_n(bytes_.data() + start, out.size(), out.data());
    return {};
  }

private:
  std::vector<std::byte> bytes_;
};

}  // namespace

std::unique_ptr<byte_source> make_memory_source(std::vector<std::byte> bytes) {
  return std::make_unique<memory_source>(std::move(bytes));
}

}  // namespace blfx
