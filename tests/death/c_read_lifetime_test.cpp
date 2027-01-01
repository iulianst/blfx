// View lifetime of the C interface's read (reader_access::next_for_read;
// docs/format-notes.md §18): the view it gives, of an object of the stream
// or of a tail object, is valid until the next peek, read or skip. With
// BLFX_DEBUG_VIEWS each object handed out lives in its own allocation,
// freed at the next such call, so AddressSanitizer reports a span read
// after it, and the view's own accessors check its stamp and abort. Built
// only with AddressSanitizer and BLFX_DEBUG_VIEWS on, against a static blfx.
#include "blf_builder.hpp"
#include "seek_file.hpp"

#include "api/reader_access.hpp"

#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace {

using blfx::detail::reader_access;

volatile unsigned sink = 0;

// Reads every byte through the span, so a freed buffer is touched.
void touch(std::span<const std::byte> s) {
  unsigned sum = 0;
  for (const std::byte b : s) {
    sum += static_cast<unsigned>(b);
  }
  sink = sum;
}

// Two data objects (1 and 2 ms), then a closing tail holding a seek index
// and the tail's version object, served after the data with
// return_tail_objects.
std::vector<std::byte> tailed_file() {
  blfx::test::indexed_file f({blfx::test::ns_object(1000000, 1), blfx::test::ns_object(2000000, 2)}, 4000, 0);
  f.close({blfx::test::index_object({f.point(0, 1000000)}), blfx::test::tail_v1_object()});
  return f.bytes();
}

blfx::reader open(const std::vector<std::byte>& file) {
  blfx::reader_options o;
  o.return_tail_objects = true;
  auto r = blfx::reader::open(blfx::make_memory_source(file), o);
  if (!r) {
    std::abort();
  }
  return std::move(r).value();
}

// The C read's view of the first object of the stream (`tail` false) or of
// the tail's first object (`tail` true), after a C peek.
blfx::object_view c_read(blfx::reader& r, bool tail) {
  std::optional<blfx::object_header> h;
  if (tail) {
    for (int i = 0; i < 2; ++i) {
      if (!reader_access::peek_for_read(r, h).value() || !reader_access::next_for_read(r).value()) {
        std::abort();
      }
    }
  }
  if (!reader_access::peek_for_read(r, h).value()) {
    std::abort();
  }
  auto v = reader_access::next_for_read(r);
  if (!v || !v.value()) {
    std::abort();
  }
  return *v.value();
}

// The C call after the read: a peek, or a skip (with no peek before it).
void next_c_call(blfx::reader& r, bool skip) {
  if (skip) {
    (void)reader_access::skip_for_read(r);
    return;
  }
  std::optional<blfx::object_header> h;
  (void)reader_access::peek_for_read(r, h);
}

// A span of the C read's object, read after the next C peek or skip.
void stale_span(bool tail, bool skip = false) {
  const auto file = tailed_file();
  blfx::reader r = open(file);
  const blfx::object_view view = c_read(r, tail);
  const std::span<const std::byte> bytes = view.bytes();
  touch(bytes);  // valid here
  next_c_call(r, skip);
  touch(bytes);  // the object's storage is gone
}

// The C read's view itself, used after the next C peek or skip.
void stale_view(bool tail, bool skip = false) {
  const auto file = tailed_file();
  blfx::reader r = open(file);
  const blfx::object_view view = c_read(r, tail);
  sink = static_cast<unsigned>(view.bytes().size());  // valid here
  next_c_call(r, skip);
  sink = static_cast<unsigned>(view.bytes().size());
}

}  // namespace

TEST(CReadLifetimeDeathTest, StreamObjectStaleSpan) {
  EXPECT_DEATH(stale_span(false), "heap-use-after-free");
}

TEST(CReadLifetimeDeathTest, TailObjectStaleSpan) {
  EXPECT_DEATH(stale_span(true), "heap-use-after-free");
}

TEST(CReadLifetimeDeathTest, StreamObjectCheckAfterPeek) {
  EXPECT_DEATH(stale_view(false), "stale object_view");
}

TEST(CReadLifetimeDeathTest, TailObjectCheckAfterPeek) {
  EXPECT_DEATH(stale_view(true), "stale object_view");
}

TEST(CReadLifetimeDeathTest, StreamObjectStaleSpanAfterSkip) {
  EXPECT_DEATH(stale_span(false, true), "heap-use-after-free");
}

TEST(CReadLifetimeDeathTest, StreamObjectCheckAfterSkip) {
  EXPECT_DEATH(stale_view(false, true), "stale object_view");
}
