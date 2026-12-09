// A byte sink for the writer tests whose storage outlives the writer and
// which can fail or throw on a chosen call (tests only).
//
// It behaves like a file sink: bytes() is what a file would hold
// physically, size() is the sink's logical size. A failing write() keeps a
// prefix of its bytes physically past size() (as a file can after a failed
// write) and returns errc::io_error with size() unchanged; truncate(n)
// drops everything past n. Calls are counted from 0; a test arms a failure
// with the count of calls made so far plus n (after create(), whose header
// is the first write).
#ifndef BLFX_TESTS_SUPPORT_FAILING_SINK_HPP
#define BLFX_TESTS_SUPPORT_FAILING_SINK_HPP

#include <blfx/config.hpp>
#include <blfx/error.hpp>
#include <blfx/io.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace blfx::test {

// An error result, spelled as each result type takes it.
inline blfx::result<void> failed(blfx::error e) {
#if BLFX_RESULT_IS_STD_EXPECTED
  return std::unexpected<blfx::error>(std::move(e));
#else
  return e;
#endif
}

struct sink_state {
  std::vector<std::byte> bytes;  // physical content
  std::uint64_t size = 0;        // logical size
  int writes = 0;                // write() calls so far
  int flushes = 0;
  int rewrites = 0;              // write_at() calls
  int truncates = 0;
  int fail_write = -1;           // the write() call that fails (-1: none)
  std::size_t kept = 7;          // bytes of the failing write kept physically (at most its size)
  bool throw_instead = false;    // the failing write() throws std::runtime_error
  bool fail_flush = false;       // every flush() fails
  bool fail_write_at = false;    // every write_at() fails
  bool throw_write_at = false;   // every write_at() throws
  bool fail_truncate = false;    // every truncate() fails
  // Up to two write_at() calls, chosen by index (counted from 0, as
  // `rewrites` counts them), that write the first `keep` bytes of their data
  // (as far as the sink's size reaches) and then return errc::io_error, or
  // throw std::runtime_error; later calls behave normally. -1: none.
  struct torn_write_at {
    int call = -1;
    std::size_t keep = 0;
    bool throws = false;
  };
  torn_write_at tear[2];
  // Every write_at() at an offset at or past this fails (errc::io_error).
  std::uint64_t fail_write_at_from = UINT64_MAX;
  int throw_flush_call = -1;     // the flush() call (counted from 0) that throws std::runtime_error
  // For closing_test_sink (closing_test_sink.hpp) only:
  int closes = 0;                // close() calls that released the "file"
  bool fail_close = false;       // that close() returns an error
  bool throw_close = false;      // that close() throws std::runtime_error (after releasing)
  int calls_after_close = 0;     // write, write_at, flush, flush_for_close and truncate calls after it
  int skipped_syncs = 0;         // flush_for_close(false) calls before it
  bool destroyed = false;        // the sink object was destroyed

  // The sink's calls in order, one letter each: w write, a write_at, f flush
  // (flush_for_close(true) included), t truncate; closing_test_sink adds n
  // for flush_for_close(false) and c for close. A fixed ring of the last 64:
  // recording allocates nothing.
  char call_ring[64] = {};
  int calls = 0;
  void note(char c) noexcept {
    call_ring[calls % 64] = c;
    ++calls;
  }
  // The last `n` calls (at most 64), oldest first.
  std::string last_calls(int n) const {
    n = n < calls ? n : calls;
    n = n < 64 ? n : 64;
    std::string out;
    for (int i = calls - n; i < calls; ++i) {
      out += call_ring[i % 64];
    }
    return out;
  }
};

class failing_sink : public blfx::byte_sink {
public:
  explicit failing_sink(std::shared_ptr<sink_state> s) : s_(std::move(s)) {}

  blfx::result<void> write(std::span<const std::byte> data) override {
    s_->note('w');
    const int call = s_->writes++;
    s_->bytes.resize(static_cast<std::size_t>(s_->size));
    if (call == s_->fail_write) {
      const std::size_t kept = data.size() < s_->kept ? data.size() : s_->kept;
      s_->bytes.insert(s_->bytes.end(), data.begin(), data.begin() + static_cast<std::ptrdiff_t>(kept));
      if (s_->throw_instead) {
        throw std::runtime_error("failing_sink: write threw");
      }
      return io_error("failing_sink: write failed");
    }
    s_->bytes.insert(s_->bytes.end(), data.begin(), data.end());
    s_->size += data.size();
    return {};
  }
  blfx::result<void> write_at(std::uint64_t offset, std::span<const std::byte> data) override {
    s_->note('a');
    const int call = s_->rewrites++;
    for (const sink_state::torn_write_at& t : s_->tear) {
      if (t.call == call) {
        for (std::size_t i = 0; i < t.keep && i < data.size() && offset + i < s_->size; ++i) {
          s_->bytes[static_cast<std::size_t>(offset + i)] = data[i];
        }
        if (t.throws) {
          throw std::runtime_error("failing_sink: write_at tore and threw");
        }
        return io_error("failing_sink: write_at tore");
      }
    }
    if (offset >= s_->fail_write_at_from) {
      return io_error("failing_sink: write_at past the chosen offset failed");
    }
    if (s_->throw_write_at) {
      throw std::runtime_error("failing_sink: write_at threw");
    }
    if (s_->fail_write_at) {
      return io_error("failing_sink: write_at failed");
    }
    if (offset > s_->size || s_->size - offset < data.size()) {
      return failed(blfx::error{blfx::errc::invalid_argument, offset, 0, 0, false, "failing_sink: rewrite past the end"});
    }
    for (std::size_t i = 0; i < data.size(); ++i) {
      s_->bytes[static_cast<std::size_t>(offset) + i] = data[i];
    }
    return {};
  }
  blfx::result<void> flush() override {
    s_->note('f');
    const int call = s_->flushes++;
    if (call == s_->throw_flush_call) {
      throw std::runtime_error("failing_sink: flush threw");
    }
    if (s_->fail_flush) {
      return io_error("failing_sink: flush failed");
    }
    return {};
  }
  blfx::result<void> truncate(std::uint64_t n) override {
    s_->note('t');
    ++s_->truncates;
    if (s_->fail_truncate) {
      return io_error("failing_sink: truncate failed");
    }
    if (n > s_->size) {
      return failed(blfx::error{blfx::errc::invalid_argument, n, 0, 0, false, "failing_sink: truncate cannot grow"});
    }
    s_->bytes.resize(static_cast<std::size_t>(n));
    s_->size = n;
    return {};
  }
  std::uint64_t size() const noexcept override { return s_->size; }

private:
  static blfx::result<void> io_error(const char* what) {
    return failed(blfx::error{blfx::errc::io_error, 0, 0, 0, false, what});
  }
  std::shared_ptr<sink_state> s_;
};

// The same without truncate(): byte_sink's default, errc::not_supported.
class untruncatable_sink : public blfx::byte_sink {
public:
  explicit untruncatable_sink(std::shared_ptr<sink_state> s) : inner_(std::move(s)) {}
  blfx::result<void> write(std::span<const std::byte> d) override { return inner_.write(d); }
  blfx::result<void> write_at(std::uint64_t o, std::span<const std::byte> d) override { return inner_.write_at(o, d); }
  blfx::result<void> flush() override { return inner_.flush(); }
  std::uint64_t size() const noexcept override { return inner_.size(); }

private:
  failing_sink inner_;
};

// The same, with a truncate() that throws std::runtime_error on every call
// (counted in `truncates`).
class throwing_truncate_sink : public untruncatable_sink {
public:
  explicit throwing_truncate_sink(std::shared_ptr<sink_state> s) : untruncatable_sink(s), s_(std::move(s)) {}
  blfx::result<void> truncate(std::uint64_t) override {
    s_->note('t');
    ++s_->truncates;
    throw std::runtime_error("throwing_truncate_sink: truncate threw");
  }

private:
  std::shared_ptr<sink_state> s_;
};

}  // namespace blfx::test

#endif
