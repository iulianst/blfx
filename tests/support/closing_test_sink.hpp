// A failing_sink that the writer treats as a file it opened (internal
// interface detail::closing_sink; tests built against a static blfx only):
// close() releases it once and can fail; after that every call but size()
// returns errc::io_error without touching the bytes, as a released file
// sink does. flush_for_close(true) is flush(); flush_for_close(false) only
// counts (sink_state::skipped_syncs) and records n in the call log.
#ifndef BLFX_TESTS_SUPPORT_CLOSING_TEST_SINK_HPP
#define BLFX_TESTS_SUPPORT_CLOSING_TEST_SINK_HPP

#include "failing_sink.hpp"
#include "io/closing_sink.hpp"
#include "io/file_sink_registry.hpp"

#include <blfx/error.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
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
  blfx::result<void> flush_for_close(bool durable) override {
    if (released_) {
      return after_close();
    }
    if (durable) {
      return inner_.flush();
    }
    ++s_->skipped_syncs;
    s_->note('n');
    return {};
  }
  std::uint64_t size() const noexcept override { return inner_.size(); }

  // Released first, the error (which allocates) made after, as the file
  // sinks do.
  blfx::result<void> close() override {
    if (released_) {
      return {};
    }
    released_ = true;
    ++s_->closes;
    s_->note('c');
    if (s_->throw_close) {
      throw std::runtime_error("closing_test_sink: close threw");
    }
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

// A closing_test_sink put in the file-sink registry as create_file_sink()
// puts its sinks: a writer given it by writer::create(sink) treats it as one
// of blfx's own file sinks (flush_for_close at close, never close()). It
// leaves the registry when destroyed.
class registered_test_sink final : public blfx::detail::closing_sink {
public:
  explicit registered_test_sink(std::shared_ptr<sink_state> s) : inner_(std::move(s)) {
    blfx::detail::file_sink_registry::get().insert(hook_, *this);
  }
  registered_test_sink(const registered_test_sink&) = delete;
  registered_test_sink& operator=(const registered_test_sink&) = delete;
  ~registered_test_sink() override { hook_.unregister(); }

  blfx::result<void> write(std::span<const std::byte> data) override { return inner_.write(data); }
  blfx::result<void> write_at(std::uint64_t offset, std::span<const std::byte> data) override {
    return inner_.write_at(offset, data);
  }
  blfx::result<void> flush() override { return inner_.flush(); }
  blfx::result<void> truncate(std::uint64_t n) override { return inner_.truncate(n); }
  std::uint64_t size() const noexcept override { return inner_.size(); }
  blfx::result<void> flush_for_close(bool durable) override { return inner_.flush_for_close(durable); }
  blfx::result<void> close() override { return inner_.close(); }

private:
  closing_test_sink inner_;
  blfx::detail::file_sink_hook hook_;
};

}  // namespace blfx::test

#endif
