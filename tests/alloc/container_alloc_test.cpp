// Allocation bounds of the container reader (internal:
// src/format/container_reader.hpp). The caps are checked before any buffer
// is sized from a file field, and a zlib stream never makes blfx allocate
// more than the declared length, itself capped. Each file is complete and
// really holds more than the lowered cap, so only the cap can refuse it.
//
// Allocations are recorded by the executable's replaced operator new
// (tests/support/counting_new) between reset() and snapshot().
#include "blf_builder.hpp"
#include "container_scan.hpp"
#include "counting_new.hpp"

#include "format/zlib_codec.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <new>
#include <optional>
#include <string>
#include <vector>

namespace {

using blfx::errc;
using blfx::reader_options;
using blfx::test::blf_builder;
using blfx::test::container_options;
using blfx::test::noise;
namespace cn = blfx::test::counting_new;

constexpr std::size_t cap = 1024;
constexpr std::size_t slack = 64 * 1024;  // room for small allocations beside a cap

// Scans `file` with the payload cap lowered to `cap`, recording allocations
// for the scan alone; expects exactly one event, a corrupt_container at 144.
cn::stats scan_refused(const std::vector<std::byte>& file) {
  reader_options o;
  o.max_container_payload = cap;
  auto source = blfx::make_memory_source(file);  // the file's copy, outside the window
  cn::reset();
  const auto out = blfx::test::scan_source(*source, 144, o);
  const cn::stats s = cn::snapshot();
  EXPECT_FALSE(out.open_error);
  EXPECT_EQ(out.events.size(), 1u);
  if (!out.events.empty()) {
    EXPECT_TRUE(out.events[0].is_error);
    EXPECT_EQ(out.events[0].error.code, errc::corrupt_container);
    EXPECT_EQ(out.events[0].error.file_offset, 144u);
  }
  EXPECT_GT(s.count, 0u) << "no allocation was recorded: the window saw nothing";
  return s;
}

}  // namespace

// A complete stored container of 2048 payload bytes under a cap of 1024: no
// buffer of its size is allocated.
TEST(ContainerAlloc, StoredPayloadAboveCap) {
  blf_builder b;
  b.container(noise(2048, 1));
  const auto s = scan_refused(b.bytes());
  EXPECT_LT(s.largest, 2048u);
}

// A complete method-2 container whose compressed bytes (100000: a valid
// stream of 1000 bytes, then zeros) exceed 2 x cap + 1024 while its declared
// length (1000) is within the cap: no buffer of the compressed size is
// allocated.
TEST(ContainerAlloc, CompressedInputAboveCap) {
  const auto payload = noise(1000, 2);
  const auto stream = blfx::test::zlib_compress(payload, 6);
  blf_builder b;
  container_options o;
  o.level = 6;
  o.after_data.assign(100000 - stream.size(), std::byte{0});
  b.container(payload, o);
  const auto s = scan_refused(b.bytes());
  EXPECT_LE(s.largest, cap + slack);
}

// A complete container declaring 1 MiB (above the cap) whose stream really
// holds 1 MiB: no output buffer of the declared size is allocated.
TEST(ContainerAlloc, DeclaredLengthAboveCap) {
  const std::vector<std::byte> mib(1u << 20, std::byte{0x5A});
  ASSERT_LE(blfx::test::zlib_compress(mib, 9).size(), 2 * cap + 1024);
  blf_builder b;
  container_options o;
  o.level = 9;
  b.container(mib, o);
  const auto s = scan_refused(b.bytes());
  EXPECT_LE(s.largest, cap + slack);
}

// A zlib bomb: the stream inflates to 1 MiB while its container declares
// 1024 bytes (the cap). The compressed stream is within the compressed cap,
// so only the declared-length bound on the output can refuse it.
TEST(ContainerAlloc, ZlibBomb) {
  const std::vector<std::byte> mib(1u << 20, std::byte{0});
  const auto stream = blfx::test::zlib_compress(mib, 9);
  ASSERT_LE(stream.size(), 2 * cap + 1024);
  blf_builder b;
  container_options o;
  o.method = 2;
  o.declared_length = static_cast<std::uint32_t>(cap);
  o.data = stream;
  b.container({}, o);
  const auto s = scan_refused(b.bytes());
  EXPECT_LE(s.largest, cap + slack);
}

// Scans `file` (strict, default caps) without copying any payload, recording
// allocations for the scan alone; returns the number of containers read.
std::size_t scan_counting(const std::vector<std::byte>& file, cn::stats& s) {
  auto source = blfx::make_memory_source(file);  // the file's copy, outside the window
  std::size_t containers = 0;
  cn::reset();
  {
    auto opened = blfx::detail::container_reader::open(*source, 144, source->size(), reader_options{});
    EXPECT_TRUE(opened.has_value());
    if (opened.has_value()) {
      for (;;) {
        auto r = opened.value().next();
        if (!r.has_value() || !r.value().has_value()) {
          EXPECT_TRUE(r.has_value());
          break;
        }
        ++containers;
      }
    }
  }
  s = cn::snapshot();
  return containers;
}

// Buffers grow by exactly what a container needs, never geometrically: two
// stored containers of n and n + 1 payload bytes allocate no more than
// n + 1, and two zlib containers likewise allocate no more than the larger
// compressed size or n + 1. (The scan copies no payload, so the test's own
// copies, which a standard allocator may round up, are not recorded.)
TEST(ContainerAlloc, BuffersAllocatedExactly) {
  constexpr std::size_t n = 100000;
  {
    SCOPED_TRACE("stored");
    blf_builder b;
    b.container(noise(n, 5));
    b.container(noise(n + 1, 6));
    cn::stats s;
    EXPECT_EQ(scan_counting(b.bytes(), s), 2u);
    EXPECT_EQ(s.largest, n + 1);
  }
  {
    SCOPED_TRACE("zlib");
    const auto p1 = noise(n, 7);
    const auto p2 = noise(n + 1, 8);
    const std::size_t c1 = blfx::test::zlib_compress(p1, 6).size();
    const std::size_t c2 = blfx::test::zlib_compress(p2, 6).size();
    ASSERT_GT(c2, c1);
    blf_builder b;
    container_options o;
    o.level = 6;
    b.container(p1, o);
    b.container(p2, o);
    cn::stats s;
    EXPECT_EQ(scan_counting(b.bytes(), s), 2u);
    EXPECT_EQ(s.largest, std::max(c2, n + 1));
  }
}

// ---------------------------------------------------------------------------
// An allocation failure inside next() changes nothing a retry can observe:
// every error is built before the state it reports is committed. For each
// allocation k of the first next() on a file, that allocation is made to
// fail; calling next() again from there must give exactly the events (code,
// offset, message, payload), the end and the positions_examined() count of a
// run with no failure.
// ---------------------------------------------------------------------------

namespace {

using blfx::recovery_mode;
using blfx::test::scan_event;

struct retry_run {
  std::vector<scan_event> events;
  bool ended = false;
  std::uint64_t positions = 0;
};

// Records one result of next(); returns true when it was the end.
bool record(const blfx::result<std::optional<blfx::detail::container_info>>& r, retry_run& out) {
  scan_event e;
  if (!r) {
    e.is_error = true;
    e.error = r.error();
    out.events.push_back(e);
    return false;
  }
  if (!r.value()) {
    out.ended = true;
    return true;
  }
  const auto& c = *r.value();
  e.file_offset = c.file_offset;
  e.method = c.method;
  e.length_mismatch = c.length_mismatch;
  e.payload.assign(c.payload.begin(), c.payload.end());
  out.events.push_back(e);
  return false;
}

// Scans `file` with allocation k of the first next() failing (k < 0: none
// fails); `threw` tells whether that call threw std::bad_alloc. The calls
// after it run with no failure.
retry_run run_failing_first(const std::vector<std::byte>& file, const reader_options& o, int k, bool& threw) {
  retry_run out;
  threw = false;
  auto source = blfx::make_memory_source(file);
  auto opened = blfx::detail::container_reader::open(*source, 144, source->size(), o);
  EXPECT_TRUE(opened.has_value());
  if (!opened.has_value()) {
    return out;
  }
  auto& reader = opened.value();
  bool ended = false;
  {
    cn::fail_after(k);
    try {
      const auto r = reader.next();
      cn::fail_after(-1);
      ended = record(r, out);
    } catch (const std::bad_alloc&) {
      cn::fail_after(-1);
      threw = true;
    }
  }
  for (int calls = 0; !ended && calls < 1000; ++calls) {
    ended = record(reader.next(), out);
  }
  out.positions = reader.positions_examined();
  return out;
}

void expect_same(const retry_run& got, const retry_run& want) {
  EXPECT_EQ(got.ended, want.ended);
  EXPECT_EQ(got.positions, want.positions);
  ASSERT_EQ(got.events.size(), want.events.size());
  for (std::size_t i = 0; i < want.events.size(); ++i) {
    SCOPED_TRACE(i);
    const auto& g = got.events[i];
    const auto& w = want.events[i];
    ASSERT_EQ(g.is_error, w.is_error);
    if (w.is_error) {
      EXPECT_EQ(g.error.code, w.error.code);
      EXPECT_EQ(g.error.file_offset, w.error.file_offset);
      EXPECT_EQ(g.error.message, w.error.message);
    } else {
      EXPECT_EQ(g.file_offset, w.file_offset);
      EXPECT_EQ(g.method, w.method);
      EXPECT_EQ(g.length_mismatch, w.length_mismatch);
      EXPECT_EQ(g.payload, w.payload);
    }
  }
}

// The size of the iterator-debugging proxy MSVC's debug library allocates
// for every string, also in its noexcept move constructor, 0 elsewhere.
// Failing it there terminates the process whatever blfx does, so allocations
// of that size are never failed in that build (proxies made by throwing
// string constructors are skipped with them; the strings' own buffers and
// blfx's buffers on these files are other sizes). Other builds fail every
// allocation. The exemption is keyed on size alone, so expect_retry_unchanged
// checks that no request of that size came through the forms blfx's own
// buffers use (operator new[], nothrow new): such a buffer would never be
// made to fail. A plain-form allocation of that size (a string's or a
// standard container's) cannot be told from the proxy and is not checked.
std::size_t debug_proxy_size() {
#if defined(_MSC_VER) && defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL != 0
  return sizeof(std::_Container_proxy);
#else
  return 0;
#endif
}

// Fails each allocation of the first next() in turn, until a call makes no
// allocation fail; expects at least `min_failures` of them, and at least
// `min_zlib_failures` made inside zlib (through blfx's zlib allocator, the
// only user of the nothrow operator new: an injected Z_MEM_ERROR).
void expect_retry_unchanged(const std::vector<std::byte>& file, const reader_options& o, int min_failures = 1,
                            int min_zlib_failures = 0) {
  struct exempt_guard {
    exempt_guard() { cn::never_fail_size(debug_proxy_size()); }
    ~exempt_guard() { cn::never_fail_size(0); }
  } exempt;
  bool threw = false;
  const retry_run want = run_failing_first(file, o, -1, threw);
  ASSERT_FALSE(threw);
  ASSERT_TRUE(want.ended);
  const int zlib_before = cn::injected_nothrow_failures();
  int failures = 0;
  for (int k = 0; k < 10000; ++k) {
    SCOPED_TRACE(k);
    const int before = cn::injected_failures();
    const retry_run got = run_failing_first(file, o, k, threw);
    if (cn::injected_failures() == before) {
      EXPECT_FALSE(threw);
      break;
    }
    ASSERT_TRUE(threw) << "an injected failure did not reach the caller";
    ++failures;
    expect_same(got, want);
  }
  EXPECT_GE(failures, min_failures) << "the first next() allocated nothing that could fail";
  EXPECT_GE(cn::injected_nothrow_failures() - zlib_before, min_zlib_failures)
      << "too few failures were injected into zlib's allocations";
  EXPECT_EQ(cn::exempt_hits_outside_plain_new(), 0u)
      << "a buffer of blfx's has the exempt size " << debug_proxy_size() << " and was never made to fail";
}

reader_options recovering() {
  reader_options o;
  o.recovery = recovery_mode::recover;
  return o;
}

std::vector<std::byte> osz_past_end_file(bool container_after) {
  blf_builder b;
  container_options huge;
  huge.object_size = 0x7fffffff;
  b.container(noise(100, 60), huge);  // at 144, 132 bytes
  if (container_after) {
    EXPECT_EQ(b.container(noise(40, 61)), 276u);
  }
  return b.bytes();
}

}  // namespace

// Strict mode, a container size of 0x7fffffff past the data end: the retry
// reports the cut file, not a clean end.
TEST(ContainerAlloc, RetryAfterFailureOszPastEndStrict) {
  expect_retry_unchanged(osz_past_end_file(false), reader_options{});
}

// Strict mode, 5 non-zero bytes after the header: the retry reports the cut
// file, not a clean end.
TEST(ContainerAlloc, RetryAfterFailureTrailingNonZero) {
  blf_builder b;
  const std::vector<std::byte> five{std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}, std::byte{5}};
  b.raw(five);
  expect_retry_unchanged(b.bytes(), reader_options{});
}

// Recovery mode, a size past the data end at 144 and a container at 276: the
// retry still reports the damaged container at 144 before the one at 276.
TEST(ContainerAlloc, RetryAfterFailureOszPastEndRecovery) {
  const auto file = osz_past_end_file(true);
  expect_retry_unchanged(file, recovering());
}

// The other paths of the first next(): a damaged header (strict and
// recovery), good stored and zlib containers, a zlib stream holding more than
// declared (failures injected into zlib's own allocations, at inflateInit and
// inside inflate), and a failing payload stepped over in recovery mode.
TEST(ContainerAlloc, RetryAfterFailureOtherPaths) {
  {
    SCOPED_TRACE("damaged header");
    blf_builder b;
    b.raw(noise(37, 62));
    b.container(noise(40, 63));
    expect_retry_unchanged(b.bytes(), reader_options{});
    expect_retry_unchanged(b.bytes(), recovering());
  }
  {
    SCOPED_TRACE("stored and zlib");
    blf_builder b;
    b.container(noise(300, 64));
    container_options z;
    z.level = 6;
    b.container(noise(300, 65), z);
    expect_retry_unchanged(b.bytes(), reader_options{});
  }
  {
    SCOPED_TRACE("zlib first");
    blf_builder b;
    container_options z;
    z.level = 6;
    b.container(noise(300, 66), z);
    b.container(noise(30, 67));
    // The first next() allocates the compressed and the payload buffer
    // (blfx's), then the library's allocations at inflate's init, through
    // blfx's zlib allocator: 3, one in zlib (zlib: its inflate state;
    // zlib-ng: its state and window together). (The stream ends in the first
    // inflate call, so zlib allocates no window here.) None in zlib means
    // zlib's allocations bypass operator new again and the Z_MEM_ERROR ->
    // std::bad_alloc path at init goes untested.
    const auto zlib = blfx::detail::zlib_traits();
    expect_retry_unchanged(b.bytes(), reader_options{}, 2 + zlib.allocations_at_init, zlib.allocations_at_init);
  }
  {
    // A stream holding more than its container declares (300 bytes, 200
    // declared): the first inflate call fills the 200 and returns before the
    // stream's end, so zlib's inflate allocates its window inside that call.
    // Two failures in zlib: the state (inflateInit) and the window (inflate),
    // so both Z_MEM_ERROR -> std::bad_alloc paths are injected. zlib-ng
    // allocates both at init, so there the one failure at init is all.
    SCOPED_TRACE("zlib holding more than declared");
    blf_builder b;
    container_options z;
    z.level = 6;
    z.declared_length = 200;
    b.container(noise(300, 69), z);
    const auto zlib = blfx::detail::zlib_traits();
    expect_retry_unchanged(b.bytes(), reader_options{}, 3, zlib.allocations_at_init + (zlib.window_in_inflate ? 1 : 0));
  }
  {
    SCOPED_TRACE("failing payload");
    blf_builder b;
    container_options bad;
    bad.method = 2;
    bad.declared_length = 100;
    bad.data = std::vector<std::byte>(64, std::byte{0});
    b.container({}, bad);
    b.container(noise(40, 68));
    expect_retry_unchanged(b.bytes(), recovering());
    expect_retry_unchanged(b.bytes(), reader_options{});
  }
}
