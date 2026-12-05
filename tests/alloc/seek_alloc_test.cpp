// seek_time() and allocation failures (public API; the counting allocator
// of tests/support/counting_new makes a chosen allocation throw). A seek
// that throws part-way leaves the reader where it was before the call: the
// object next() was about to give, and the read after it as without the
// seek (blfx/reader.hpp).
#include "blf_builder.hpp"
#include "counting_new.hpp"
#include "seek_file.hpp"

#include <blfx/options.hpp>
#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <new>
#include <utility>
#include <vector>

namespace {

using blfx::reader_options;
using blfx::recovery_mode;
using blfx::seek_options;
using blfx::test::index_object;
using blfx::test::index_point;
using blfx::test::indexed_file;
using blfx::test::timed_object;
using bytes = std::vector<std::byte>;
namespace cn = blfx::test::counting_new;

constexpr std::uint64_t ms = 1000000;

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

// 300 type-86 objects of 56 bytes, object i at (i + 1) ms, in stored
// containers of 1000 payload bytes (stored, so that no failure reaches
// zlib, which reports one as an error instead of a throw); entries for
// objects 0, 50, ..., 250.
indexed_file make_file() {
  std::vector<bytes> data;
  for (std::size_t i = 0; i < 300; ++i) {
    data.push_back(timed_object(2, (i + 1) * ms, static_cast<std::uint32_t>(i + 100)));
  }
  indexed_file f(std::move(data), 1000, 0);
  std::vector<index_point> entries;
  for (std::size_t i = 0; i < 300; i += 50) {
    entries.push_back(f.point(i, (i + 1) * ms));
  }
  f.close({index_object(entries), blfx::test::tail_v1_object()});
  return f;
}

bytes bytes_of(const blfx::object_view& v) { return {v.bytes().begin(), v.bytes().end()}; }

}  // namespace

// The reader has given object 0, and has peeked object 1 or not. A
// 200.5-ms seek, from an index entry or exact, made to throw at each
// allocation in turn: next() then gives object 1, and the read goes on to
// the last object. Every case meets at least one injected failure, and the
// seek retried after the throw lands on object 200.
TEST(SeekAlloc, ThrowLeavesReaderUnmoved) {
  struct exempt_guard {
    exempt_guard() { cn::never_fail_size(debug_proxy_size()); }
    ~exempt_guard() { cn::never_fail_size(0); }
  } exempt;
  const indexed_file f = make_file();
  for (const recovery_mode mode : {recovery_mode::strict, recovery_mode::recover}) {
    for (const bool exact : {false, true}) {
      for (const bool peeked : {false, true}) {
        reader_options options;
        options.recovery = mode;
        int failures = 0;
        for (int k = 0; k < 100000; ++k) {
          SCOPED_TRACE(testing::Message() << "mode " << static_cast<int>(mode) << " exact " << exact << " peeked "
                                          << peeked << " k " << k);
          auto opened = blfx::reader::open(blfx::make_memory_source(f.bytes()), options);
          ASSERT_TRUE(opened.has_value());
          auto& r = opened.value();
          ASSERT_TRUE(r.next().value().has_value());  // object 0
          if (peeked) {
            auto h = r.peek();  // object 1's header, pending
            ASSERT_TRUE(h.has_value() && h.value().has_value());
          }
          const int failed_before = cn::injected_failures();
          bool threw = false;
          try {
            cn::fail_after(k);
            (void)r.seek_time(200500000, seek_options{exact});
            cn::fail_after(-1);
          } catch (const std::bad_alloc&) {
            cn::fail_after(-1);
            threw = true;
          }
          if (cn::injected_failures() == failed_before) {
            EXPECT_FALSE(threw);
            break;
          }
          ASSERT_TRUE(threw);
          ++failures;
          // Where the reader was: object 1 is next.
          auto v = r.next();
          ASSERT_TRUE(v.has_value()) << v.error().message;
          ASSERT_TRUE(v.value().has_value());
          ASSERT_TRUE(bytes_of(*v.value()) == f.objects[1]);  // equal bytes, not printed
          std::size_t i = 2;
          for (;; ++i) {
            auto w = r.next();
            ASSERT_TRUE(w.has_value()) << w.error().message;
            if (!w.value().has_value()) {
              break;
            }
            ASSERT_LT(i, f.objects.size());
            ASSERT_TRUE(bytes_of(*w.value()) == f.objects[i]) << "object " << i;
          }
          EXPECT_EQ(i, f.objects.size());
          EXPECT_EQ(r.info().objects_read, f.objects.size());
          // The seek retried lands where it would have.
          auto s = r.seek_time(200500000, seek_options{exact});
          ASSERT_TRUE(s.has_value());
          ASSERT_TRUE(s.value());
          auto landed = r.next();
          ASSERT_TRUE(landed.has_value() && landed.value().has_value());
          EXPECT_TRUE(bytes_of(*landed.value()) == f.objects[200]);
        }
        EXPECT_GE(failures, 1);
      }
    }
  }
}

namespace {

// A CAN message, an object of 3001 bytes (type 72, 1 pad byte) split over
// three stored containers (payloads of 76, 1500 and the rest), and a CAN
// message; no tail.
struct split_file {
  bytes a, big, c, file;
  split_file() {
    a = blfx::test::make_object(86, 56, 1);
    big = blfx::test::make_object(72, 3001, 2);
    c = blfx::test::make_object(86, 56, 3);
    bytes stream;
    blfx::test::append(stream, a);
    blfx::test::append(stream, big, 1);
    blfx::test::append(stream, c);
    blfx::test::blf_builder b;
    b.split(stream, {76, 1500});
    file = b.bytes();
  }
};

}  // namespace

// A skip() of the split object that threw part-way leaves it pending; a seek
// that then throws keeps it pending: next() passes over the split object
// and gives c, counting both (three objects read), as without the seek.
TEST(SeekAlloc, ThrowKeepsPendingSkip) {
  struct exempt_guard {
    exempt_guard() { cn::never_fail_size(debug_proxy_size()); }
    ~exempt_guard() { cn::never_fail_size(0); }
  } exempt;
  const split_file f;
  // The first allocation of the skip that can be made to throw.
  int skip_k = -1;
  for (int k = 0; k < 1000 && skip_k < 0; ++k) {
    auto opened = blfx::reader::open(blfx::make_memory_source(f.file));
    ASSERT_TRUE(opened.has_value());
    auto& r = opened.value();
    ASSERT_TRUE(r.next().value().has_value());  // a
    const int failed_before = cn::injected_failures();
    try {
      cn::fail_after(k);
      (void)r.skip();
      cn::fail_after(-1);
    } catch (const std::bad_alloc&) {
      cn::fail_after(-1);
      skip_k = k;
    }
    if (cn::injected_failures() == failed_before) {
      break;
    }
  }
  ASSERT_GE(skip_k, 0) << "no allocation of the skip could be made to throw";
  int failures = 0;
  for (const bool exact : {false, true}) {
    for (int k = 0; k < 100000; ++k) {
      SCOPED_TRACE(testing::Message() << "exact " << exact << " k " << k);
      auto opened = blfx::reader::open(blfx::make_memory_source(f.file));
      ASSERT_TRUE(opened.has_value());
      auto& r = opened.value();
      ASSERT_TRUE(r.next().value().has_value());  // a
      try {
        cn::fail_after(skip_k);
        (void)r.skip();
        cn::fail_after(-1);
        FAIL() << "the skip did not throw";
      } catch (const std::bad_alloc&) {
        cn::fail_after(-1);
      }
      const int failed_before = cn::injected_failures();
      bool threw = false;
      try {
        cn::fail_after(k);
        (void)r.seek_time(0, seek_options{exact});
        cn::fail_after(-1);
      } catch (const std::bad_alloc&) {
        cn::fail_after(-1);
        threw = true;
      }
      if (cn::injected_failures() == failed_before) {
        break;
      }
      ASSERT_TRUE(threw);
      ++failures;
      auto v = r.next();
      ASSERT_TRUE(v.has_value()) << v.error().message;
      ASSERT_TRUE(v.value().has_value());
      EXPECT_TRUE(bytes_of(*v.value()) == f.c);
      EXPECT_EQ(r.info().objects_read, 3u);
      auto end = r.next();
      ASSERT_TRUE(end.has_value());
      EXPECT_FALSE(end.value().has_value());
    }
  }
  EXPECT_GE(failures, 2);
}
