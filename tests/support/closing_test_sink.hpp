// A failing_sink that the writer treats as a file it opened (internal
// interface detail::closing_sink; tests built against a static blfx only):
// close() releases it once and can fail; after that every call but size()
// returns errc::io_error without touching the bytes, as a released file
// sink does.
#ifndef BLFX_TESTS_SUPPORT_CLOSING_TEST_SINK_HPP
#define BLFX_TESTS_SUPPORT_CLOSING_TEST_SINK_HPP

#include "failing_sink.hpp"
#include "io/closing_sink.hpp"

#include <blfx/error.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>

namespace blfx::test {

class closing_test_sink final : public blfx::detail::closing_sink {
public:
  explicit closing_test_sink(std::shared_ptr<sink_state> s) : inner_(s), s_(std::move(s)) {}
  closing_test_sink(const closing_test_sink&) = delete;
  closing_test_sink& operator=(const closing_test_sink&) = delete;
  ~closing_test_sink() override { s_->destroyed = true; }

  blfx::result<void> write(std::span<const std::byte> data) override {
    return released_ ? after_close() : inner_.write(data);
  }
  blfx::result<void> write_at(std::uint64_t offset, std::span<const std::byte> data) override {
    return released_ ? after_close() : inner_.write_at(offset, data);
  }
  blfx::result<void> flush() override { return released_ ? after_close() : inner_.flush(); }
  blfx::result<void> truncate(std::uint64_t n) override { return released_ ? after_close() : inner_.truncate(n); }
  std::uint64_t size() const noexcept override { return inner_.size(); }

  // Released first, the error (which allocates) made after, as the file
  // sinks do.
  blfx::result<void> close() override {
    if (released_) {
      return {};
    }
    released_ = true;
    ++s_->closes;
    if (s_->fail_close) {
      return failed(blfx::error{blfx::errc::io_error, 0, 0, 0, false, "closing_test_sink: close failed"});
    }
    return {};
  }

private:
  blfx::result<void> after_close() {
    ++s_->calls_after_close;
    return failed(blfx::error{blfx::errc::io_error, 0, 0, 0, false, "closing_test_sink: closed"});
  }

  failing_sink inner_;
  std::shared_ptr<sink_state> s_;
  bool released_ = false;
};

}  // namespace blfx::test

#endif
