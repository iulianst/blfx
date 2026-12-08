// Built without RTTI (tests/CMakeLists.txt): see no_rtti_sink.hpp.
#include "no_rtti_sink.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

namespace blfx::test {

namespace {

class no_rtti_sink final : public blfx::byte_sink {
public:
  explicit no_rtti_sink(no_rtti_state& s) noexcept : s_(s) {}

  blfx::result<void> write(std::span<const std::byte> data) override {
    ++s_.writes;
    s_.size += data.size();
    return {};
  }
  blfx::result<void> write_at(std::uint64_t, std::span<const std::byte>) override {
    ++s_.rewrites;
    return {};
  }
  blfx::result<void> flush() override {
    ++s_.flushes;
    return {};
  }
  std::uint64_t size() const noexcept override { return s_.size; }

private:
  no_rtti_state& s_;
};

}  // namespace

std::unique_ptr<blfx::byte_sink> make_no_rtti_sink(no_rtti_state& state) {
  return std::make_unique<no_rtti_sink>(state);
}

}  // namespace blfx::test
