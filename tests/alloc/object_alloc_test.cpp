// Allocation bounds of the object stream and the reader (public API; the
// counting allocator of tests/support/counting_new records the window
// between reset() and snapshot()). An object's buffer grows only as its
// bytes arrive, never past its size, and an allocation failure at any point
// of a read changes nothing a retry of the same call can observe.
#include "blf_builder.hpp"
#include "counting_new.hpp"
#include "object_read.hpp"

#include "api/reader_access.hpp"

#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <new>
#include <optional>
#include <span>
#include <vector>

namespace {

using blfx::errc;
using blfx::reader_options;
using blfx::recovery_mode;
using blfx::test::append;
using blfx::test::blf_builder;
using blfx::test::container_options;
using blfx::test::make_object;
using blfx::test::object_options;
namespace cn = blfx::test::counting_new;

constexpr std::size_t slack = 64 * 1024;

// See container_alloc_test.cpp: MSVC's debug library allocates an
// iterator-debugging proxy in string's noexcept move constructor; failing
// it terminates the process, so that size is never failed there.
std::size_t debug_proxy_size() {
#if defined(_MSC_VER) && defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL != 0
  return sizeof(std::_Container_proxy);
#else
  return 0;
#endif
}

}  // namespace

// An object claiming 64 MiB (the default cap, so it passes the size check)
// in a file of about 1 KiB: the read ends as cut, and no allocation is near
// the claimed size.
TEST(ObjectAlloc, HugeOszSmallFile) {
  object_options o;
  o.object_size = 64u << 20;
  std::vector<std::byte> stream;
  append(stream, make_object(86, 56, 1));
  append(stream, make_object(300, 800, 2, o));
  blf_builder b;
  b.container(stream);
  ASSERT_LT(b.size(), 1100u);
  auto source = blfx::make_memory_source(b.bytes());
  cn::reset();
  auto opened = blfx::reader::open(std::move(source));
  ASSERT_TRUE(opened.has_value());
  const auto out = blfx::test::read_reader(opened.value());
  const cn::stats s = cn::snapshot();
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 2u);
  EXPECT_EQ(out.events[1].error.code, errc::truncated);
  EXPECT_GT(s.count, 0u);
  EXPECT_LE(s.largest, b.size() + slack);
}

// An object of 300067 bytes over three containers: its buffer never grows
// past the object's size.
TEST(ObjectAlloc, SpanningObjectBufferWithinItsSize) {
  const auto big = make_object(72, 300067, 3);
  std::vector<std::byte> stream;
  append(stream, big, 3);
  blf_builder b;
  b.split(stream, {131072, 131072});
  auto source = blfx::make_memory_source(b.bytes());
  auto opened = blfx::reader::open(std::move(source));
  ASSERT_TRUE(opened.has_value());
  auto& r = opened.value();
  // The object is compared where it lies: a copy of it here would be an
  // allocation of its size (and more, with MSVC's alignment of large blocks).
  cn::reset();
  auto first = r.next();
  const bool same = first.has_value() && first.value().has_value() &&
                    std::ranges::equal(first.value()->bytes(), big);
  auto end = r.next();
  const cn::stats s = cn::snapshot();
  EXPECT_TRUE(same);
  ASSERT_TRUE(end.has_value());
  EXPECT_FALSE(end.value().has_value());
  // One buffer of the object's size at most.
  EXPECT_LE(s.largest, 300067u);
}

// An object claiming 64 MiB in a file of five stored containers of 128 KiB
// (docs/format-notes.md §5: at most what the file can still give): the
// buffer never grows past the bytes the file still holds, although doubling
// the 512 KiB held would ask for 1 MiB.
TEST(ObjectAlloc, HugeOszStoredContainers) {
  object_options o;
  o.object_size = 64u << 20;
  const auto stream = make_object(300, 5 * 131072, 1, o);
  blf_builder b;
  b.split(stream, {131072, 131072, 131072, 131072});
  ASSERT_EQ(b.size(), 655664u);
  auto opened = blfx::reader::open(blfx::make_memory_source(b.bytes()));
  ASSERT_TRUE(opened.has_value());
  cn::reset();
  const auto out = blfx::test::read_reader(opened.value());
  const cn::stats s = cn::snapshot();
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 1u);
  EXPECT_EQ(out.events[0].error.code, errc::truncated);
  EXPECT_LE(s.largest, b.size() + slack);
}

// An object of 8 MiB over 64 compressed containers of 128 KiB, a few hundred
// file bytes each: a compressed payload is longer than its file bytes, so
// the buffer still grows by doubling, and the bytes copied and allocated
// stay linear in the object's size (growing it by each container's bytes
// would allocate about 64 times 4 MiB).
TEST(ObjectAlloc, CompressedSpanningObjectGrowsGeometrically) {
  constexpr std::uint32_t size = 8u << 20;
  const auto big = make_object(300, size, 4);
  std::vector<std::size_t> pieces(63, 131072);
  blf_builder b;
  container_options z;
  z.level = 9;
  b.split(big, pieces, z);
  ASSERT_LT(b.size(), std::size_t{size} / 16);
  auto opened = blfx::reader::open(blfx::make_memory_source(b.bytes()));
  ASSERT_TRUE(opened.has_value());
  auto& r = opened.value();
  cn::reset();
  auto first = r.next();
  const cn::stats s = cn::snapshot();
  ASSERT_TRUE(first.has_value() && first.value().has_value());
  EXPECT_TRUE(std::ranges::equal(first.value()->bytes(), big));
  EXPECT_LE(s.total, 4u * size);
  EXPECT_LE(s.largest, size);
}

// Stored containers, then compressed ones, under an object that spans them:
// the growth bounded by the stored containers' file bytes is exceeded by a
// compressed payload and grows again; the object is read whole.
TEST(ObjectAlloc, StoredThenCompressedSpanningObject) {
  const auto big = make_object(300, 6 * 65536, 5);
  const auto c = make_object(86, 56, 6);
  blf_builder b;
  b.split(std::span<const std::byte>{big.data(), 2 * 65536}, {65536});
  std::vector<std::byte> rest(big.begin() + 2 * 65536, big.end());
  append(rest, c);
  container_options z;
  z.level = 9;
  b.split(rest, {65536, 65536, 65536}, z);
  const auto out = blfx::test::read_all(b.bytes());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 2u);
  EXPECT_EQ(out.events[0].bytes, big);
  EXPECT_EQ(out.events[1].bytes, c);
}

// Recovery mode records, for an object it assembles, where each container
// it spans starts (to search its bytes should it run past the end). An
// object of 16400 bytes over 16400 one-byte stored containers (34 file bytes
// each): that record, like the object's buffer, stays within the file size.
TEST(ObjectAlloc, OneByteContainersRecoveryWithinFileSize) {
  constexpr std::uint32_t size = 16400;
  const auto big = make_object(300, size, 7);
  const auto c = make_object(86, 56, 8);
  std::vector<std::byte> stream;
  append(stream, big);
  append(stream, c);
  blf_builder b;
  b.split(stream, std::vector<std::size_t>(size, 1));
  reader_options o;
  o.recovery = recovery_mode::recover;
  auto opened = blfx::reader::open(blfx::make_memory_source(b.bytes()), o);
  ASSERT_TRUE(opened.has_value());
  auto& r = opened.value();
  cn::reset();
  auto first = r.next();
  const cn::stats s = cn::snapshot();
  ASSERT_TRUE(first.has_value() && first.value().has_value());
  EXPECT_TRUE(std::ranges::equal(first.value()->bytes(), big));
  EXPECT_LE(s.largest, b.size() + slack);
  EXPECT_GT(b.size(), 34u * size);
}

namespace {

// A file exercising every path that allocates: objects split across stored
// and compressed containers, a padding anomaly, a damaged object and a
// damaged container (recovery mode), an object whose size runs past the
// end, then a cut end.
std::vector<std::byte> busy_file() {
  std::vector<std::byte> stream;
  append(stream, make_object(86, 56, 1));
  append(stream, make_object(72, 3001, 2), 1);  // padded, 1 byte
  append(stream, make_object(300, 49, 3), 3);   // a pad where none belongs
  object_options bad;
  bad.signature = "LOBX";
  append(stream, make_object(86, 56, 4, bad));
  append(stream, make_object(86, 56, 5));
  append(stream, make_object(120, 4000, 6));
  blf_builder b;
  container_options z;
  z.level = 6;
  b.split(stream, {100, 1500}, z);
  container_options broken;
  broken.method = 3;
  b.container(std::vector<std::byte>(40, std::byte{0x33}), broken);
  // An object whose size runs past the end of the stream: recovery mode
  // keeps its bytes and finds the two objects after it in them.
  object_options flipped;
  flipped.object_size = 56 + 0x100000;
  std::vector<std::byte> after;
  append(after, make_object(86, 56, 7));
  append(after, make_object(86, 56, 9, flipped));
  append(after, make_object(86, 56, 10));
  append(after, make_object(86, 56, 11));
  append(after, make_object(86, 300, 8));
  b.split(after, {60, 200});
  auto file = b.bytes();
  file.resize(file.size() - 30);  // the last container is cut
  return file;
}

struct run_result {
  blfx::test::read_outcome out;
  std::uint64_t objects_read = 0;
  int throws = 0;
};

// Reads `file`; in the call numbered `call` (from 0) allocation k of that
// call fails (k < 0: none). A call that throws is retried once with no
// failure. Only the reader's calls are failed, never the recording here.
run_result run_failing(const std::vector<std::byte>& file, const reader_options& o, int call, int k) {
  run_result rr;
  auto opened = blfx::reader::open(blfx::make_memory_source(file), o);
  EXPECT_TRUE(opened.has_value());
  if (!opened) {
    return rr;
  }
  auto& r = opened.value();
  for (int calls = 0; calls < 1000; ++calls) {
    bool done = false;
    try {
      cn::fail_after(calls == call ? k : -1);
      auto got = r.next();
      cn::fail_after(-1);
      done = blfx::test::record_next(got, rr.out);
    } catch (const std::bad_alloc&) {
      cn::fail_after(-1);
      ++rr.throws;
      done = blfx::test::record_next(r.next(), rr.out);
    }
    if (done) {
      break;
    }
  }
  rr.objects_read = r.info().objects_read;
  return rr;
}

void expect_same(const run_result& got, const run_result& want) {
  EXPECT_EQ(got.out.ended, want.out.ended);
  EXPECT_EQ(got.objects_read, want.objects_read);
  ASSERT_EQ(got.out.events.size(), want.out.events.size());
  for (std::size_t i = 0; i < want.out.events.size(); ++i) {
    SCOPED_TRACE(i);
    const auto& g = got.out.events[i];
    const auto& w = want.out.events[i];
    ASSERT_EQ(g.is_error, w.is_error);
    if (w.is_error) {
      EXPECT_EQ(g.error.code, w.error.code);
      EXPECT_EQ(g.error.file_offset, w.error.file_offset);
      EXPECT_EQ(g.error.stream_offset, w.error.stream_offset);
      EXPECT_EQ(g.error.object_index, w.error.object_index);
      EXPECT_EQ(g.error.message, w.error.message);
    } else {
      EXPECT_EQ(g.type, w.type);
      EXPECT_EQ(g.flags, w.flags);
      EXPECT_EQ(g.bytes, w.bytes);
    }
  }
}

}  // namespace

// Each allocation of each next() call made to fail in turn: the call that
// threw, retried, gives what a read without failures gives, and so does the
// rest of the read.
TEST(ObjectAlloc, RetryAfterFailureGivesSameObjects) {
  struct exempt_guard {
    exempt_guard() { cn::never_fail_size(debug_proxy_size()); }
    ~exempt_guard() { cn::never_fail_size(0); }
  } exempt;
  const auto file = busy_file();
  reader_options o;
  o.recovery = recovery_mode::recover;
  const run_result want = run_failing(file, o, -1, -1);
  ASSERT_TRUE(want.out.ended);
  ASSERT_EQ(want.throws, 0);
  // The reference read itself: eight objects (the damaged ones are skipped),
  // four errors.
  EXPECT_EQ(want.out.objects(), 8u);
  ASSERT_EQ(want.out.errors().size(), 4u);
  EXPECT_EQ(want.out.errors()[0], errc::corrupt_object);
  EXPECT_EQ(want.out.errors()[1], errc::unsupported_compression);
  EXPECT_EQ(want.out.errors()[2], errc::corrupt_object);
  EXPECT_EQ(want.out.errors()[3], errc::truncated);
  const int calls = static_cast<int>(want.out.events.size()) + 1;  // the last call returns the end
  int failures = 0;
  int split_failures = 0;  // in call 1, which assembles the object split over three containers
  const int zlib_before = cn::injected_nothrow_failures();
  for (int call = 0; call < calls; ++call) {
    for (int k = 0; k < 100000; ++k) {
      SCOPED_TRACE(testing::Message() << "call " << call << " allocation " << k);
      const int before = cn::injected_failures();
      const run_result got = run_failing(file, o, call, k);
      if (cn::injected_failures() == before) {
        break;
      }
      ASSERT_EQ(got.throws, 1) << "an injected failure did not reach the caller";
      ++failures;
      split_failures += call == 1 ? 1 : 0;
      expect_same(got, want);
    }
  }
  EXPECT_GE(failures, 10);
  EXPECT_GE(split_failures, 2) << "no failure hit the assembly of the split object";
  EXPECT_GE(cn::injected_nothrow_failures() - zlib_before, 1) << "no failure was injected into zlib";
  EXPECT_EQ(cn::exempt_hits_outside_plain_new(), 0u)
      << "a buffer of blfx's has the exempt size " << debug_proxy_size() << " and was never made to fail";
}

namespace {

// A CAN message, an object of 3001 bytes (type 72, 1 pad byte) split over
// three compressed containers, its header too, and a CAN message.
struct split_file {
  std::vector<std::byte> a, big, c, file;
  // first: the first container's payload, 56 + 10 (the split object's
  // header crosses the boundary, so framing it loads a container) or
  // 56 + 20 (its base header lies in the first container).
  explicit split_file(std::size_t first = 76) {
    a = make_object(86, 56, 1);
    big = make_object(72, 3001, 2);
    c = make_object(86, 56, 3);
    std::vector<std::byte> stream;
    append(stream, a);
    append(stream, big, 1);
    append(stream, c);
    blf_builder b;
    container_options z;
    z.level = 6;
    b.split(stream, {first, 1500}, z);
    file = b.bytes();
  }
};

// c_peek, c_next and c_skip: the C interface's peek, read and skip
// (reader_access); c_peek_skip: its skip of an object its peek framed (the
// peek made before any failure is injected).
enum class then { skip, next, peek, c_peek, c_next, c_skip, c_peek_skip };

bool is_skip(then t) { return t == then::skip || t == then::c_skip || t == then::c_peek_skip; }

}  // namespace

// A skip(), peek() or next() of the split object that throws part-way, in
// strict mode (a skip keeps no bytes) and in recovery mode (it keeps them):
// retried with skip(), next() or peek(), the reader passes over the split
// object, or hands it out, exactly as without the failure, and counts it
// once. The same with the C interface's peek, read and skip
// (reader_access::peek_for_read, next_for_read, skip_for_read; the skip
// also of the object a peek framed) as the call that throws and as the
// retry: they finish an interrupted skip as peek(), next() and skip() do.
// Every pair of calls meets at least one injected failure.
TEST(ObjectAlloc, InterruptedSkipOrPeekResumes) {
  struct exempt_guard {
    exempt_guard() { cn::never_fail_size(debug_proxy_size()); }
    ~exempt_guard() { cn::never_fail_size(0); }
  } exempt;
  for (const recovery_mode mode : {recovery_mode::strict, recovery_mode::recover}) {
  reader_options options;
  options.recovery = mode;
  for (const std::size_t layout : {std::size_t{66}, std::size_t{76}}) {
  const split_file f(layout);
  for (const then first :
       {then::skip, then::peek, then::next, then::c_peek, then::c_next, then::c_skip, then::c_peek_skip}) {
    for (const then retry : {then::skip, then::next, then::peek, then::c_peek, then::c_next, then::c_skip}) {
      int failures = 0;
      for (int k = 0; k < 10000; ++k) {
        SCOPED_TRACE(testing::Message() << "mode " << static_cast<int>(mode) << " layout " << layout << " first " << static_cast<int>(first) << " retry "
                                        << static_cast<int>(retry) << " k " << k);
        auto opened = blfx::reader::open(blfx::make_memory_source(f.file), options);
        ASSERT_TRUE(opened.has_value());
        auto& r = opened.value();
        ASSERT_TRUE(r.next().value().has_value());  // a
        if (first == then::c_peek_skip) {
          std::optional<blfx::object_header> h;
          ASSERT_TRUE(blfx::detail::reader_access::peek_for_read(r, h).value());  // the split object, framed
        }
        const int before = cn::injected_failures();
        bool threw = false;
        try {
          cn::fail_after(k);
          switch (first) {
            case then::skip:
              (void)r.skip();
              break;
            case then::peek:
              (void)r.peek();
              break;
            case then::next:
              (void)r.next();
              break;
            case then::c_peek: {
              std::optional<blfx::object_header> h;
              (void)blfx::detail::reader_access::peek_for_read(r, h);
              break;
            }
            case then::c_next:
              (void)blfx::detail::reader_access::next_for_read(r);
              break;
            case then::c_skip:
            case then::c_peek_skip:
              (void)blfx::detail::reader_access::skip_for_read(r);
              break;
          }
          cn::fail_after(-1);
        } catch (const std::bad_alloc&) {
          cn::fail_after(-1);
          threw = true;
        }
        if (cn::injected_failures() == before) {
          EXPECT_FALSE(threw);
          break;
        }
        ASSERT_TRUE(threw);
        ++failures;
        // What the interrupted call leaves: a skip has passed over the split
        // object; a peek or a next that threw (the C interface's included)
        // has handed nothing out, so the split object is still next.
        const bool big_next = !is_skip(first);
        switch (retry) {
          case then::skip:
          case then::c_skip:
          case then::c_peek_skip: {
            auto s = retry == then::skip ? r.skip() : blfx::detail::reader_access::skip_for_read(r);
            ASSERT_TRUE(s.has_value());
            EXPECT_TRUE(s.value());
            EXPECT_EQ(r.info().objects_read, 2u);
            auto v = r.next();
            ASSERT_TRUE(v.has_value() && v.value().has_value());
            EXPECT_TRUE(std::ranges::equal(v.value()->bytes(), f.c));
            break;
          }
          case then::next:
          case then::c_next: {
            auto v = retry == then::next ? r.next() : blfx::detail::reader_access::next_for_read(r);
            ASSERT_TRUE(v.has_value() && v.value().has_value());
            EXPECT_TRUE(std::ranges::equal(v.value()->bytes(), big_next ? f.big : f.c));
            EXPECT_EQ(r.info().objects_read, big_next ? 2u : 3u);
            break;
          }
          case then::c_peek: {
            std::optional<blfx::object_header> h;
            auto p = blfx::detail::reader_access::peek_for_read(r, h);
            ASSERT_TRUE(p.has_value() && p.value() && h.has_value());
            EXPECT_EQ(h->object_size, big_next ? 3001u : 56u);
            EXPECT_EQ(h->object_type_raw, big_next ? 72u : 86u);
            EXPECT_EQ(h->flags, 2u);
            EXPECT_EQ(r.info().objects_read, big_next ? 1u : 2u);
            auto v = blfx::detail::reader_access::next_for_read(r);
            ASSERT_TRUE(v.has_value() && v.value().has_value());
            EXPECT_TRUE(std::ranges::equal(v.value()->bytes(), big_next ? f.big : f.c));
            break;
          }
          case then::peek: {
            auto h = r.peek();
            ASSERT_TRUE(h.has_value() && h.value().has_value());
            EXPECT_EQ(h.value()->object_size, big_next ? 3001u : 56u);
            EXPECT_EQ(h.value()->object_type_raw, big_next ? 72u : 86u);
            EXPECT_EQ(h.value()->flags, 2u);
            EXPECT_EQ(r.info().objects_read, big_next ? 1u : 2u);
            auto v = r.next();
            ASSERT_TRUE(v.has_value() && v.value().has_value());
            EXPECT_TRUE(std::ranges::equal(v.value()->bytes(), big_next ? f.big : f.c));
            break;
          }
        }
        // The rest of the read: c, unless it was read above.
        const auto rest = blfx::test::read_reader(r);
        ASSERT_TRUE(rest.ended);
        EXPECT_EQ(rest.objects(), big_next && !is_skip(retry) ? 1u : 0u);
        EXPECT_EQ(r.info().objects_read, 3u);
      }
      EXPECT_GE(failures, 1) << "first " << static_cast<int>(first) << " retry " << static_cast<int>(retry);
    }
  }
  }
  }
}

// A skip() that threw while framing its object, then rewind(): the skip is
// dropped with the position it applied to, and the read starts over with
// the first object.
TEST(ObjectAlloc, RewindDropsInterruptedSkip) {
  struct exempt_guard {
    exempt_guard() { cn::never_fail_size(debug_proxy_size()); }
    ~exempt_guard() { cn::never_fail_size(0); }
  } exempt;
  const split_file f(66);
  int failures = 0;
  for (int k = 0; k < 10000; ++k) {
    SCOPED_TRACE(k);
    auto opened = blfx::reader::open(blfx::make_memory_source(f.file));
    ASSERT_TRUE(opened.has_value());
    auto& r = opened.value();
    ASSERT_TRUE(r.next().value().has_value());  // a
    const int before = cn::injected_failures();
    bool threw = false;
    try {
      cn::fail_after(k);
      (void)r.skip();
      cn::fail_after(-1);
    } catch (const std::bad_alloc&) {
      cn::fail_after(-1);
      threw = true;
    }
    if (cn::injected_failures() == before) {
      break;
    }
    ASSERT_TRUE(threw);
    ++failures;
    ASSERT_TRUE(r.rewind().has_value());
    const auto out = blfx::test::read_reader(r);
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.events.size(), 3u);
    EXPECT_EQ(out.events[0].bytes, f.a);
    EXPECT_EQ(out.events[1].bytes, f.big);
    EXPECT_EQ(out.events[2].bytes, f.c);
  }
  EXPECT_GE(failures, 1);
}

namespace {

// A wrong size that runs into a damaged container (recovery mode,
// docs/format-notes.md §5): a CAN message, an object claiming 56 + 0x100000
// bytes, three CAN messages, all over three containers (the second
// compressed), a container with an unknown method, two CAN messages. The
// bytes taken for the wrong size are searched before the container error.
std::vector<std::byte> into_damaged_file() {
  object_options flipped;
  flipped.object_size = 56 + 0x100000;
  std::vector<std::byte> stream;
  append(stream, make_object(86, 56, 1));
  append(stream, make_object(86, 56, 2, flipped));
  append(stream, make_object(86, 56, 3));
  append(stream, make_object(86, 56, 4));
  append(stream, make_object(86, 56, 5));
  blf_builder b;
  b.container(std::span<const std::byte>{stream.data(), 100});
  container_options z;
  z.level = 6;
  b.container(std::span<const std::byte>{stream.data() + 100, 100}, z);
  b.container(std::span<const std::byte>{stream.data() + 200, stream.size() - 200});
  container_options broken;
  broken.method = 3;
  b.container(std::vector<std::byte>(40, std::byte{0x33}), broken);
  std::vector<std::byte> after;
  append(after, make_object(86, 56, 6));
  append(after, make_object(86, 56, 7));
  b.container(after);
  return b.bytes();
}

enum class step_kind { next, skip, peek_next };

// One call of the reader (a peek, then next(), for peek_next); true at the
// end. A skip is recorded as an event without bytes. Allocation k of the
// reader's calls fails (k < 0: none); the recording here never fails.
bool step(blfx::reader& r, step_kind kind, blfx::test::read_outcome& out, int k) {
  cn::fail_after(k);
  switch (kind) {
    case step_kind::next: {
      auto got = r.next();
      cn::fail_after(-1);
      return blfx::test::record_next(got, out);
    }
    case step_kind::skip: {
      auto s = r.skip();
      cn::fail_after(-1);
      if (!s) {
        out.events.push_back(blfx::test::read_event{true, s.error(), 0, blfx::object_flags::none, {}});
        return false;
      }
      if (!s.value()) {
        out.ended = true;
        return true;
      }
      out.events.push_back(blfx::test::read_event{});
      return false;
    }
    case step_kind::peek_next: {
      auto h = r.peek();
      if (!h) {
        cn::fail_after(-1);
        out.events.push_back(blfx::test::read_event{true, h.error(), 0, blfx::object_flags::none, {}});
        return false;
      }
      auto got = r.next();
      cn::fail_after(-1);
      return blfx::test::record_next(got, out);
    }
  }
  cn::fail_after(-1);
  return true;
}

// As run_failing, with each call made by `kind`; a call that throws is
// retried once the same way with no failure.
run_result run_failing_steps(const std::vector<std::byte>& file, const reader_options& o, step_kind kind, int call,
                             int k) {
  run_result rr;
  auto opened = blfx::reader::open(blfx::make_memory_source(file), o);
  EXPECT_TRUE(opened.has_value());
  if (!opened) {
    return rr;
  }
  auto& r = opened.value();
  for (int calls = 0; calls < 1000; ++calls) {
    bool done = false;
    try {
      done = step(r, kind, rr.out, calls == call ? k : -1);
    } catch (const std::bad_alloc&) {
      cn::fail_after(-1);
      ++rr.throws;
      done = step(r, kind, rr.out, -1);
    }
    if (done) {
      break;
    }
  }
  rr.objects_read = r.info().objects_read;
  return rr;
}

}  // namespace

// Each allocation of each call over a wrong size that runs into a damaged
// container made to fail in turn, with next(), skip() and a peek() before
// next(): the call that threw, retried, gives what a read without failures
// gives, and so does the rest of the read. At least one failure lands in
// the call that searches the bytes kept for the wrong size.
TEST(ObjectAlloc, RetryOverBytesKeptBeforeADamagedContainer) {
  struct exempt_guard {
    exempt_guard() { cn::never_fail_size(debug_proxy_size()); }
    ~exempt_guard() { cn::never_fail_size(0); }
  } exempt;
  const auto file = into_damaged_file();
  reader_options o;
  o.recovery = recovery_mode::recover;
  for (const step_kind kind : {step_kind::next, step_kind::skip, step_kind::peek_next}) {
    SCOPED_TRACE(testing::Message() << "kind " << static_cast<int>(kind));
    const run_result want = run_failing_steps(file, o, kind, -1, -1);
    ASSERT_TRUE(want.out.ended);
    ASSERT_EQ(want.throws, 0);
    // a, the wrong size, the three objects in its span, the container error,
    // the two objects after it.
    ASSERT_EQ(want.out.events.size(), 8u);
    EXPECT_EQ(want.out.objects(), 6u);
    EXPECT_EQ(want.out.errors(), (std::vector<errc>{errc::corrupt_object, errc::unsupported_compression}));
    EXPECT_EQ(want.out.events[1].error.stream_offset, 56u);
    EXPECT_EQ(want.out.events[5].error.stream_offset, 280u);
    EXPECT_EQ(want.out.events[5].error.object_index, 4u);
    if (kind != step_kind::skip) {
      for (const std::size_t i : {std::size_t{2}, std::size_t{3}, std::size_t{4}}) {
        EXPECT_EQ(want.out.events[i].bytes, make_object(86, 56, static_cast<std::uint32_t>(i + 1)));
      }
    }
    const int calls = static_cast<int>(want.out.events.size()) + 1;
    int failures = 0;
    int replay_failures = 0;  // in call 1, which takes the wrong size's bytes and searches them
    for (int call = 0; call < calls; ++call) {
      for (int k = 0; k < 100000; ++k) {
        SCOPED_TRACE(testing::Message() << "call " << call << " allocation " << k);
        const int before = cn::injected_failures();
        const run_result got = run_failing_steps(file, o, kind, call, k);
        if (cn::injected_failures() == before) {
          break;
        }
        ASSERT_EQ(got.throws, 1) << "an injected failure did not reach the caller";
        ++failures;
        replay_failures += call == 1 ? 1 : 0;
        expect_same(got, want);
      }
    }
    EXPECT_GE(failures, 5);
    EXPECT_GE(replay_failures, 2) << "no failure hit the search of the kept bytes";
  }
  EXPECT_EQ(cn::exempt_hits_outside_plain_new(), 0u);
}

namespace {

// 2000 CAN messages in one stored container, the objects at `flipped`
// claiming 56 + 0x100000 bytes, then a container with an unknown method
// and one more CAN message.
std::vector<std::byte> flipped_before_damage(const std::vector<std::uint32_t>& flipped) {
  std::vector<std::byte> stream;
  for (std::uint32_t i = 0; i < 2000; ++i) {
    object_options o;
    if (std::find(flipped.begin(), flipped.end(), i) != flipped.end()) {
      o.object_size = 56 + 0x100000;
    }
    append(stream, make_object(86, 56, i + 1, o));
  }
  blf_builder b;
  b.container(stream);
  container_options broken;
  broken.method = 3;
  b.container(std::vector<std::byte>(20, std::byte{0x33}), broken);
  b.container(make_object(86, 56, 2001));
  return b.bytes();
}

}  // namespace

// A second wrong size inside the bytes kept for the first is searched at
// its frame, in the kept bytes: none of them is copied again, so the read
// allocates no more than with the first wrong size alone (the second error's
// message aside), where a copy would add about 61600 bytes.
TEST(ObjectAlloc, WrongSizeInsideKeptBytesNotCopiedAgain) {
  std::uint64_t totals[2] = {};
  std::size_t objects[2] = {};
  const std::vector<std::uint32_t> cases[2] = {{10}, {10, 900}};
  for (int c = 0; c < 2; ++c) {
    auto opened = blfx::reader::open(blfx::make_memory_source(flipped_before_damage(cases[c])), [] {
      reader_options o;
      o.recovery = recovery_mode::recover;
      return o;
    }());
    ASSERT_TRUE(opened.has_value());
    auto& r = opened.value();
    cn::reset();
    std::size_t n = 0;
    for (int calls = 0; calls < 3000; ++calls) {
      auto got = r.next();
      if (got && !got.value()) {
        break;
      }
      if (got) {
        ++n;
      }
    }
    totals[c] = cn::snapshot().total;
    objects[c] = n;
  }
  EXPECT_EQ(objects[0], 2000u);
  EXPECT_EQ(objects[1], 1999u);
  EXPECT_LT(totals[1], totals[0] + 4096) << totals[0] << " then " << totals[1];
}
