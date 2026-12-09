// The metadata enumeration's allocations (blfx/metadata.hpp;
// docs/format-notes.md §15): the document buffer is kept from one document
// to the next, so duplicates of one document allocate no more than one
// delivery does; a callable that throws leaves nothing allocated.
#include "blf_builder.hpp"
#include "counting_new.hpp"
#include "metadata_file.hpp"

#include <blfx/config.hpp>
#include <blfx/io.hpp>
#include <blfx/metadata.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace {

namespace cn = blfx::test::counting_new;
using blfx::test::entry_place;

// A file whose tail lists one 3000-byte document `n` times.
std::vector<std::byte> duplicates(std::size_t n) {
  blfx::test::object_run r;
  r.add_document(blfx::test::doc_text(3000, 1), 1);
  blfx::test::metadata_file f;
  const std::uint64_t k = f.add(r.bytes());
  f.close(std::vector<entry_place>(n, {k, 0}));
  return f.bytes();
}

cn::stats enumerate_counted(const std::vector<std::byte>& file) {
  auto source = blfx::make_memory_source(file);
  std::size_t n = 0;
  cn::reset();
  const auto r = blfx::for_each_metadata(*source, [&](const blfx::metadata_document&) {
    ++n;
    return true;
  });
  const cn::stats s = cn::snapshot();
  EXPECT_TRUE(r.has_value());
  return s;
}

}  // namespace

// blfx's buffers come through the array form (counting_new.hpp); the
// plain form also carries MSVC's iterator-debugging proxies, which a debug
// library allocates per container constructed. A BLFX_DEBUG_VIEWS build
// gives each document its own block (blfx/metadata.hpp): one per delivery.
TEST(MetadataAlloc, FlatOverDuplicates) {
  const cn::stats few = enumerate_counted(duplicates(20));
  const cn::stats many = enumerate_counted(duplicates(120));
#if BLFX_DEBUG_VIEWS
  EXPECT_EQ(many.array_count, few.array_count + 100);
#else
  EXPECT_EQ(many.array_count, few.array_count);
#endif
#if !(defined(_MSC_VER) && defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL != 0) && !BLFX_DEBUG_VIEWS
  EXPECT_EQ(many.count, few.count);
#endif
  EXPECT_EQ(many.live, 0);
  EXPECT_EQ(few.live, 0);
}

TEST(MetadataAlloc, ThrowingCallableLeavesNothing) {
  const std::vector<std::byte> file = duplicates(5);
  auto source = blfx::make_memory_source(file);
  cn::reset();
  EXPECT_THROW((void)blfx::for_each_metadata(*source,
                                             [](const blfx::metadata_document&) -> bool {
                                               throw std::runtime_error("stop");
                                             }),
               std::runtime_error);
  EXPECT_EQ(cn::snapshot().live, 0);
}
