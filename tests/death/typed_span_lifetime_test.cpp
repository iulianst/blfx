// A typed write's span (blfx/writer.hpp, the encodable_object contract) is
// valid during encode_to only. With BLFX_DEBUG_VIEWS each typed write
// encodes into an allocation of its own, freed when the write returns, so
// AddressSanitizer reports a span kept and written through by the next
// encode_to. Built only with AddressSanitizer and BLFX_DEBUG_VIEWS on.
#include "blf_builder.hpp"
#include "failing_sink.hpp"

#include <blfx/options.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <span>
#include <utility>

namespace {

std::span<std::byte> kept;  // the span the first encode_to was given

// Keeps its span, and writes through the kept one when it has one.
struct keeping_encode {
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return std::uint64_t{56}; }
  blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options&) const {
    if (!kept.empty()) {
      std::fill(kept.begin(), kept.end(), std::byte{0xEE});  // the last write's span: gone
    }
    kept = out;
    const auto object = blfx::test::make_object(86, 56, 1);
    std::copy(object.begin(), object.end(), out.begin());
    return {};
  }
};

void kept_span() {
  auto made =
      blfx::writer::create(std::make_unique<blfx::test::failing_sink>(std::make_shared<blfx::test::sink_state>()));
  if (!made) {
    std::abort();
  }
  blfx::writer& w = made.value();
  (void)w.write(keeping_encode{});
  (void)w.write(keeping_encode{});
  std::exit(0);
}

}  // namespace

TEST(TypedSpanLifetimeDeathTest, KeptSpanIsUseAfterFree) { EXPECT_DEATH(kept_span(), "heap-use-after-free"); }
