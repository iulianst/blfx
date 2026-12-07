// A typed write's span (blfx/writer.hpp, the encodable_object contract) is
// valid during encode_to only. With BLFX_DEBUG_VIEWS each typed write
// encodes into an allocation of its own, freed when the write returns, so
// AddressSanitizer reports a span kept and written through by the next
// encode_to. The same holds for encode_with (the encodable_with contract):
// its span is an allocation of exactly the size asked for, so a write past
// it is reported, and the writer's provider is an allocation of its own,
// freed when the write returns, so a provider kept and asked again by the
// next encode_with is reported. Built only with AddressSanitizer and
// BLFX_DEBUG_VIEWS on.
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

// Asks for 56 bytes and writes 57 through the span's data pointer.
struct overrunning_with {
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return std::uint64_t{56}; }
  blfx::result<void> encode_to(std::span<std::byte>, const blfx::encode_options&) const { return {}; }
  blfx::result<void> encode_with(const blfx::encode_options&, const blfx::output_provider& output) const {
    auto out = output.request(56);
    if (!out) {
      return blfx::test::failed(out.error());
    }
    const auto object = blfx::test::make_object(86, 56, 1);
    std::byte* const p = out.value().data();
    std::copy(object.begin(), object.end(), p);
    p[56] = std::byte{0xEE};  // one past the span
    return {};
  }
};

void overrun() {
  auto made =
      blfx::writer::create(std::make_unique<blfx::test::failing_sink>(std::make_shared<blfx::test::sink_state>()));
  if (!made) {
    std::abort();
  }
  (void)made.value().write(overrunning_with{});
  std::exit(0);
}

const blfx::output_provider* kept_provider = nullptr;  // the first encode_with's provider

// Keeps its provider, and asks the kept one when it has one.
struct keeping_with {
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return std::uint64_t{56}; }
  blfx::result<void> encode_to(std::span<std::byte>, const blfx::encode_options&) const { return {}; }
  blfx::result<void> encode_with(const blfx::encode_options&, const blfx::output_provider& output) const {
    const blfx::output_provider& use = kept_provider != nullptr ? *kept_provider : output;  // the last write's: gone
    kept_provider = &output;
    auto out = use.request(56);
    if (!out) {
      return blfx::test::failed(out.error());
    }
    const auto object = blfx::test::make_object(86, 56, 1);
    std::copy(object.begin(), object.end(), out.value().begin());
    return {};
  }
};

void kept_provider_asked() {
  auto made =
      blfx::writer::create(std::make_unique<blfx::test::failing_sink>(std::make_shared<blfx::test::sink_state>()));
  if (!made) {
    std::abort();
  }
  blfx::writer& w = made.value();
  (void)w.write(keeping_with{});
  (void)w.write(keeping_with{});
  std::exit(0);
}

std::span<std::byte> kept_with;  // the span the first encode_with was granted

// Keeps its granted span, and writes through the kept one when it has one.
struct keeping_span_with {
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return std::uint64_t{56}; }
  blfx::result<void> encode_to(std::span<std::byte>, const blfx::encode_options&) const { return {}; }
  blfx::result<void> encode_with(const blfx::encode_options&, const blfx::output_provider& output) const {
    if (!kept_with.empty()) {
      std::fill(kept_with.begin(), kept_with.end(), std::byte{0xEE});  // the last write's span: gone
    }
    auto out = output.request(56);
    if (!out) {
      return blfx::test::failed(out.error());
    }
    kept_with = out.value();
    const auto object = blfx::test::make_object(86, 56, 1);
    std::copy(object.begin(), object.end(), kept_with.begin());
    return {};
  }
};

void kept_span_with() {
  auto made =
      blfx::writer::create(std::make_unique<blfx::test::failing_sink>(std::make_shared<blfx::test::sink_state>()));
  if (!made) {
    std::abort();
  }
  blfx::writer& w = made.value();
  (void)w.write(keeping_span_with{});
  (void)w.write(keeping_span_with{});
  std::exit(0);
}

}  // namespace

TEST(TypedSpanLifetimeDeathTest, KeptSpanIsUseAfterFree) { EXPECT_DEATH(kept_span(), "heap-use-after-free"); }

TEST(TypedSpanLifetimeDeathTest, KeptEncodeWithSpanIsUseAfterFree) {
  EXPECT_DEATH(kept_span_with(), "heap-use-after-free");
}

TEST(TypedSpanLifetimeDeathTest, EncodeWithOverrunIsReported) { EXPECT_DEATH(overrun(), "heap-buffer-overflow"); }

TEST(TypedSpanLifetimeDeathTest, KeptProviderIsUseAfterFree) {
  EXPECT_DEATH(kept_provider_asked(), "heap-use-after-free");
}
