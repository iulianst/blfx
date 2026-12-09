// The work bound of a metadata enumeration (internal; docs/format-notes.md
// §15): a meter at the I/O boundary of the enumeration's own container
// reader and object stream, and the byte source that feeds it.
//
// Entries may name any document any number of times and in any order, so an
// enumeration could read the same bytes again and again. Rather than charge
// each way a re-read can happen, the meter counts every byte the
// enumeration reads from its source (R), every byte it lets zlib inflate
// (I, the declared length of each zlib container it extracts, counted
// before the inflate, whether that succeeds or fails) and every byte it
// copies out of a payload already in memory (F, each object's size before
// it is taken). R and I have fixed allowances computed from D, the data
// bytes of the region the enumeration reads: A_R = 2·D + 16 MiB and
// A_I = 1032·D + 16 MiB (zlib's own limit is 1032 output bytes per input
// byte). F's allowance A_F = Y + 16 MiB grows with Y, the payload bytes the
// enumeration's loads have actually yielded. An honest file read once stays
// well inside all three (R at most about 1.25·D + 16; I at most 1032·D; F
// at most Y). A count that does not fit refuses its work, does nothing,
// and sets `tripped`, which stays set: every later count is refused too.
#ifndef BLFX_SRC_FORMAT_WORK_METER_HPP
#define BLFX_SRC_FORMAT_WORK_METER_HPP

#include "../bytes/checked.hpp"
#include "../result_util.hpp"

#include <blfx/error.hpp>
#include <blfx/io.hpp>

#include <cstddef>
#include <cstdint>
#include <span>

namespace blfx::detail {

// 2^64 - 1 when the sum or product does not fit.
[[nodiscard]] constexpr std::uint64_t saturating_add(std::uint64_t a, std::uint64_t b) noexcept {
  const auto s = checked_add(a, b);
  return s ? *s : u64_limit;
}
[[nodiscard]] constexpr std::uint64_t saturating_mul(std::uint64_t a, std::uint64_t b) noexcept {
  const auto p = checked_mul(a, b);
  return p ? *p : u64_limit;
}

inline constexpr std::uint64_t meter_slack = std::uint64_t{16} << 20;  // 16 MiB
inline constexpr std::uint64_t read_factor = 2;
inline constexpr std::uint64_t inflate_factor = 1032;  // zlib's largest output per input byte

class work_meter {
public:
  // The allowances for `data_bytes` (D), with the given slacks.
  work_meter(std::uint64_t data_bytes, std::uint64_t read_slack = meter_slack,
             std::uint64_t inflate_slack = meter_slack, std::uint64_t framed_slack = meter_slack) noexcept
      : read_allowance_(read_allowance(data_bytes, read_slack)),
        inflate_allowance_(inflate_allowance(data_bytes, inflate_slack)),
        framed_slack_(framed_slack) {}

  // A_R = 2·D + slack and A_I = 1032·D + slack, saturating at 2^64 - 1.
  [[nodiscard]] static constexpr std::uint64_t read_allowance(std::uint64_t d, std::uint64_t slack) noexcept {
    return saturating_add(saturating_mul(d, read_factor), slack);
  }
  [[nodiscard]] static constexpr std::uint64_t inflate_allowance(std::uint64_t d, std::uint64_t slack) noexcept {
    return saturating_add(saturating_mul(d, inflate_factor), slack);
  }

  // Counts `n` bytes about to be read: false, adding nothing and setting
  // tripped(), when they do not fit in what is left of A_R (or the meter has
  // tripped).
  [[nodiscard]] bool count_read(std::uint64_t n) noexcept { return count(read_, read_allowance_, n); }
  // The same for `n` bytes about to be inflated, against A_I.
  [[nodiscard]] bool count_inflate(std::uint64_t n) noexcept { return count(inflate_, inflate_allowance_, n); }
  // The gate before an object of `object_size` bytes is taken from the
  // payload: false, setting tripped(), when F already exceeds A_F (or the
  // meter has tripped); else F grows by the object's size (saturating) and
  // the take may run.
  [[nodiscard]] bool gate_take(std::uint64_t object_size) noexcept {
    if (tripped_ || framed_ > framed_allowance()) {
      tripped_ = true;
      return false;
    }
    framed_ = saturating_add(framed_, object_size);
    return true;
  }
  // A load yielded `n` payload bytes (a container read or inflated, not one
  // served from the cache): A_F grows by them.
  void yielded(std::uint64_t n) noexcept { yielded_ = saturating_add(yielded_, n); }
  // One container header was looked at (16 bytes read by a walk or a load).
  void header_step() noexcept { ++header_steps_; }

  [[nodiscard]] bool tripped() const noexcept { return tripped_; }
  [[nodiscard]] std::uint64_t read() const noexcept { return read_; }
  [[nodiscard]] std::uint64_t inflated() const noexcept { return inflate_; }
  [[nodiscard]] std::uint64_t framed() const noexcept { return framed_; }
  [[nodiscard]] std::uint64_t yielded_bytes() const noexcept { return yielded_; }
  [[nodiscard]] std::uint64_t header_steps() const noexcept { return header_steps_; }
  [[nodiscard]] std::uint64_t read_allowance() const noexcept { return read_allowance_; }
  [[nodiscard]] std::uint64_t inflate_allowance() const noexcept { return inflate_allowance_; }
  [[nodiscard]] std::uint64_t framed_allowance() const noexcept { return saturating_add(yielded_, framed_slack_); }

  // Tests only (the enumeration's probe): replace an allowance.
  void set_read_allowance(std::uint64_t a) noexcept { read_allowance_ = a; }
  void set_inflate_allowance(std::uint64_t a) noexcept { inflate_allowance_ = a; }

private:
  // `used` never passes `allowance`: n is compared with what is left before
  // it is added.
  bool count(std::uint64_t& used, std::uint64_t allowance, std::uint64_t n) noexcept {
    if (tripped_ || used > allowance || n > allowance - used) {
      tripped_ = true;
      return false;
    }
    used += n;
    return true;
  }

  std::uint64_t read_allowance_;
  std::uint64_t inflate_allowance_;
  std::uint64_t framed_slack_;
  std::uint64_t read_ = 0;
  std::uint64_t inflate_ = 0;
  std::uint64_t framed_ = 0;
  std::uint64_t yielded_ = 0;
  std::uint64_t header_steps_ = 0;
  bool tripped_ = false;
};

// A byte source that counts every read against a work_meter before it is
// passed on (the outermost wrapper of an enumeration's source). A read
// whose bytes do not fit is refused with errc::too_large: `out` is left
// untouched and the inner source is never called.
class metering_source final : public byte_source {
public:
  // `inner` and `meter` must outlive this source.
  metering_source(byte_source& inner, work_meter& meter) noexcept : inner_(&inner), meter_(&meter) {}
  std::uint64_t size() const noexcept override { return inner_->size(); }
  result<void> read_at(std::uint64_t offset, std::span<std::byte> out) override {
    if (!meter_->count_read(out.size())) {
      return fail(errc::too_large, "the enumeration's work bound was reached", offset);
    }
    return inner_->read_at(offset, out);
  }

private:
  byte_source* inner_;
  work_meter* meter_;
};

}  // namespace blfx::detail

#endif
