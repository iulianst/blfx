// View lifetime (blfx/object.hpp): a view and the spans it gives are valid
// until the next next(), skip(), peek(), seek_time() or rewind(), or the
// reader's move or destruction. With BLFX_DEBUG_VIEWS each object handed out lives in its own
// allocation, freed at the next such call, so AddressSanitizer reports a
// span read after it; a view's own accessors check its stamp and abort.
// Built only with AddressSanitizer and BLFX_DEBUG_VIEWS on.
#include "blf_builder.hpp"

#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/objects/can.hpp>
#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <utility>
#include <vector>

namespace {

using blfx::test::append;
using blfx::test::blf_builder;
using blfx::test::make_object;

volatile unsigned sink = 0;

// Reads every byte through the span, so a freed buffer is touched.
void touch(std::span<const std::byte> s) {
  unsigned sum = 0;
  for (const std::byte b : s) {
    sum += static_cast<unsigned>(b);
  }
  sink = sum;
}

// Two objects, the second no larger than the first (an allocator could
// otherwise reuse the freed block for it and hide the error).
std::vector<std::byte> two_objects(bool spanning) {
  std::vector<std::byte> stream;
  append(stream, make_object(300, 400, 1));
  append(stream, make_object(300, 200, 2));
  blf_builder b;
  if (spanning) {
    b.split(stream, {150, 150});  // the first object over three containers
  } else {
    b.container(stream);
  }
  return b.bytes();
}

blfx::reader open(const std::vector<std::byte>& file) {
  auto r = blfx::reader::open(blfx::make_memory_source(file));
  if (!r) {
    std::abort();
  }
  return std::move(r).value();
}

void stale_span(bool spanning) {
  const auto file = two_objects(spanning);
  blfx::reader r = open(file);
  auto v = r.next();
  const std::span<const std::byte> bytes = v.value()->bytes();
  touch(bytes);  // valid here
  (void)r.next();
  touch(bytes);  // the object's storage is gone
}

}  // namespace

TEST(ViewLifetimeDeathTest, SingleContainerStaleSpan) {
  EXPECT_DEATH(stale_span(false), "heap-use-after-free");
}

TEST(ViewLifetimeDeathTest, SpanningStaleSpan) {
  EXPECT_DEATH(stale_span(true), "heap-use-after-free");
}

TEST(ViewLifetimeDeathTest, CheckAfterMove) {
  EXPECT_DEATH(
      {
        const auto file = two_objects(false);
        blfx::reader r = open(file);
        auto v = r.next();
        const blfx::object_view view = *v.value();
        touch(view.bytes());  // valid here
        blfx::reader moved = std::move(r);
        touch(view.bytes());
      },
      "stale object_view");
}

TEST(ViewLifetimeDeathTest, CheckAfterPeek) {
  EXPECT_DEATH(
      {
        const auto file = two_objects(false);
        blfx::reader r = open(file);
        auto v = r.next();
        const blfx::object_view view = *v.value();
        (void)r.peek();
        sink = view.type();
      },
      "stale object_view");
}

// seek_time() invalidates as next() does: a span read after it touches
// freed storage, and a view's accessor aborts.
TEST(ViewLifetimeDeathTest, StaleSpanAfterSeek) {
  EXPECT_DEATH(
      {
        const auto file = two_objects(false);
        blfx::reader r = open(file);
        auto v = r.next();
        const std::span<const std::byte> bytes = v.value()->bytes();
        touch(bytes);  // valid here
        (void)r.seek_time(0);
        touch(bytes);
      },
      "heap-use-after-free");
}

TEST(ViewLifetimeDeathTest, CheckAfterSeek) {
  EXPECT_DEATH(
      {
        const auto file = two_objects(false);
        blfx::reader r = open(file);
        auto v = r.next();
        const blfx::object_view view = *v.value();
        (void)r.seek_time(0);
        sink = view.type();
      },
      "stale object_view");
}

// A view's header is decoded once, when the view is made; changing its
// bytes under the live view is not supported. A typed decode checks, in
// this build, that the header it takes from the view is still what the
// bytes hold, and aborts when it is not. The same decode before the change
// passes.
TEST(ViewLifetimeDeathTest, TypedDecodeAfterBytesChanged) {
  std::vector<std::byte> bytes = make_object(86, 56, 1);
  const auto view = blfx::object_view::from_bytes(bytes);
  ASSERT_TRUE(view.has_value());
  ASSERT_TRUE(blfx::can_message2::decode(view.value()).has_value());
  EXPECT_DEATH(
      {
        bytes[24] = static_cast<std::byte>(static_cast<unsigned>(bytes[24]) ^ 0xFFu);  // the timestamp's low byte
        (void)blfx::can_message2::decode(view.value());
      },
      "an object view's bytes changed after its header was decoded");
}

// An owned copy is not tied to the reader: no check fires.
TEST(ViewLifetime, OwnedCopyHasNoStamp) {
  const auto file = two_objects(false);
  blfx::reader r = open(file);
  auto v = r.next();
  const blfx::object copy(*v.value());
  (void)r.next();
  touch(copy.view().bytes());
  EXPECT_EQ(copy.view().bytes().size(), 400u);
}
