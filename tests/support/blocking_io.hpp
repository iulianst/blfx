// A sink and a source whose calls can be parked (tests only): once a gate is
// armed, the next write() of the sink or read_at() of the source marks the
// gate entered and waits until the test releases it, so a thread is
// deterministically inside a call of a writer or reader while another thread
// calls it. Calls made before the gate is armed, or after its one parked
// call, pass straight through.
#ifndef BLFX_TESTS_SUPPORT_BLOCKING_IO_HPP
#define BLFX_TESTS_SUPPORT_BLOCKING_IO_HPP

#include "failing_sink.hpp"

#include <blfx/error.hpp>
#include <blfx/io.hpp>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <utility>
#include <vector>

namespace blfx::test {

class call_gate {
public:
  // The next call that reaches park() waits there.
  void arm() {
    const std::lock_guard<std::mutex> lock(m_);
    armed_ = true;
  }
  // Called by the sink or source: parks the first call after arm() until
  // release(), marking the gate entered first; any other call returns at
  // once.
  void park() {
    std::unique_lock<std::mutex> lock(m_);
    if (!armed_) {
      return;
    }
    armed_ = false;
    entered_ = true;
    cv_.notify_all();
    cv_.wait(lock, [this] { return released_; });
  }
  // Waits until a call is parked; false when none is within `limit`.
  bool wait_entered(std::chrono::seconds limit) {
    std::unique_lock<std::mutex> lock(m_);
    return cv_.wait_for(lock, limit, [this] { return entered_; });
  }
  // Lets the parked call (and every later one) go on.
  void release() {
    const std::lock_guard<std::mutex> lock(m_);
    released_ = true;
    cv_.notify_all();
  }

private:
  std::mutex m_;
  std::condition_variable cv_;
  bool armed_ = false;
  bool entered_ = false;
  bool released_ = false;
};

// A failing_sink whose write() parks at the gate first.
class blocking_sink : public failing_sink {
public:
  blocking_sink(std::shared_ptr<sink_state> s, std::shared_ptr<call_gate> gate)
      : failing_sink(std::move(s)), gate_(std::move(gate)) {}
  blfx::result<void> write(std::span<const std::byte> data) override {
    gate_->park();
    return failing_sink::write(data);
  }

private:
  std::shared_ptr<call_gate> gate_;
};

// A source over `bytes` whose read_at() parks at the gate first; a read past
// the end is an io_error.
class blocking_source : public blfx::byte_source {
public:
  blocking_source(std::vector<std::byte> bytes, std::shared_ptr<call_gate> gate)
      : bytes_(std::move(bytes)), gate_(std::move(gate)) {}
  std::uint64_t size() const noexcept override { return bytes_.size(); }
  blfx::result<void> read_at(std::uint64_t offset, std::span<std::byte> out) override {
    gate_->park();
    if (offset > bytes_.size() || bytes_.size() - offset < out.size()) {
      return failed(blfx::error{blfx::errc::io_error, offset, 0, 0, false, "blocking_source: read past the end"});
    }
    const auto from = bytes_.begin() + static_cast<std::ptrdiff_t>(offset);
    std::copy(from, from + static_cast<std::ptrdiff_t>(out.size()), out.begin());
    return {};
  }

private:
  std::vector<std::byte> bytes_;
  std::shared_ptr<call_gate> gate_;
};

}  // namespace blfx::test

#endif
