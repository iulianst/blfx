// The memory the C interface's reads hand out (internal API: a static blfx
// only; docs/format-notes.md §18, src/cabi/read_blocks.hpp): every block
// held until it is released, whatever the order; one released block kept
// for the next read, within its bounds; only held blocks released.
#include "cabi/read_blocks.hpp"

#include <blfx/config.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <random>
#include <set>
#include <utility>
#include <vector>

#if defined(__SANITIZE_ADDRESS__)
#define BLFX_TEST_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define BLFX_TEST_ASAN 1
#endif
#endif
#ifndef BLFX_TEST_ASAN
#define BLFX_TEST_ASAN 0
#endif

namespace {

using blfx::detail::cabi::read_block;
using blfx::detail::cabi::read_blocks;

// Takes a block for `size` bytes, writes `fill` over them and holds it.
std::byte* read_one(read_blocks& blocks, std::size_t size, int fill = 0x5A) {
  read_block b = blocks.take(size);
  EXPECT_GE(b.capacity, size);
  std::byte* const at = b.bytes.get();
  std::memset(at, fill, size);
  blocks.hold(b);
  return at;
}

// Leaves `blocks` with a kept block of `capacity` bytes.
void keep_one(read_blocks& blocks, std::size_t capacity) {
  read_block b;
  b.bytes = std::make_unique<std::byte[]>(capacity);
  b.capacity = capacity;
  const std::byte* const at = b.bytes.get();
  blocks.hold(b);
  ASSERT_TRUE(blocks.release(at));
  ASSERT_EQ(blocks.kept(), capacity);
}

TEST(CabiReadBlocks, AReleasedBlockServesTheNextRead) {
  read_blocks blocks(true);
  const std::byte* const first = read_one(blocks, 100);
  EXPECT_EQ(blocks.kept(), 0u);
  ASSERT_TRUE(blocks.release(first));
  EXPECT_EQ(blocks.held(), 0u);
  EXPECT_EQ(blocks.kept(), 100u);
  EXPECT_EQ(read_one(blocks, 60), first);
  EXPECT_EQ(blocks.held(), 1u);
  EXPECT_EQ(blocks.kept(), 0u);  // held, so no other read gets it
  EXPECT_NE(read_one(blocks, 60), first);
}

// A read larger than the kept block gets a block with room to spare, so
// that sizes going up and down soon fit one block; without a kept block
// (nothing freed) a block has the bytes asked for.
TEST(CabiReadBlocks, TheKeptBlockGrowsWithTheReads) {
  read_blocks blocks(true);
  EXPECT_EQ(blocks.take(700).capacity, 700u);
  keep_one(blocks, 100);
  EXPECT_EQ(blocks.take(700).capacity, 1024u);
  EXPECT_EQ(blocks.take(3000).capacity, 4096u);
  EXPECT_EQ(blocks.take(4096).capacity, 4096u);
  EXPECT_EQ(blocks.take(4097).capacity, 4097u);
}

// The bound: a block above largest_kept goes back to the allocator at its
// release, and the block kept before stays kept.
TEST(CabiReadBlocks, ALargeBlockIsNotKept) {
  read_blocks blocks(true);
  for (const std::size_t size : {read_blocks::largest_kept + 1, std::size_t{1} << 24}) {
    ASSERT_TRUE(blocks.release(read_one(blocks, size)));
    EXPECT_EQ(blocks.kept(), 0u);
  }
  keep_one(blocks, read_blocks::largest_kept);
  ASSERT_TRUE(blocks.release(read_one(blocks, read_blocks::largest_kept + 1)));
  EXPECT_EQ(blocks.kept(), read_blocks::largest_kept);
}

// A caller that holds many blocks does not hold a large one for a small
// part: with few_held held, the kept block serves only a read that needs
// at least half of it, and a new block has the bytes asked for.
TEST(CabiReadBlocks, ManyHeldBlocksTakeWhatTheyNeed) {
  read_blocks blocks(true);
  for (std::size_t i = 0; i < read_blocks::few_held - 1; ++i) {
    read_one(blocks, 10);
  }
  keep_one(blocks, 4096);
  EXPECT_EQ(blocks.take(10).capacity, 4096u);  // few: taken
  keep_one(blocks, 4096);
  read_block last;
  last.bytes = std::make_unique<std::byte[]>(10);
  last.capacity = 10;
  blocks.hold(last);
  ASSERT_EQ(blocks.held(), read_blocks::few_held);
  EXPECT_EQ(blocks.take(10).capacity, 10u);
  EXPECT_EQ(blocks.take(2047).capacity, 2047u);
  EXPECT_EQ(blocks.kept(), 4096u);
  EXPECT_EQ(blocks.take(2048).capacity, 4096u);
  keep_one(blocks, 100);
  EXPECT_EQ(blocks.take(700).capacity, 700u);
}

// Only the start of a held block releases it: not null (with nothing held
// too, where the place of the latest block is null), not an address inside
// it, one blfx never gave, or a block released before, kept or not.
TEST(CabiReadBlocks, OnlyAHeldBlockIsReleased) {
  for (const bool keep : {true, false}) {
    SCOPED_TRACE(keep);
    read_blocks blocks(keep);
    EXPECT_FALSE(blocks.release(nullptr));
    const std::byte* const a = read_one(blocks, 32);
    const std::byte* const b = read_one(blocks, 32);
    std::byte own{};
    for (const void* const p : {static_cast<const void*>(nullptr), static_cast<const void*>(a + 8),
                                static_cast<const void*>(b + 8), static_cast<const void*>(&own)}) {
      EXPECT_FALSE(blocks.release(p));
    }
    EXPECT_EQ(blocks.held(), 2u);
    EXPECT_TRUE(blocks.release(a));
    EXPECT_FALSE(blocks.release(a));
    EXPECT_TRUE(blocks.release(b));
    EXPECT_FALSE(blocks.release(b));
    EXPECT_FALSE(blocks.release(nullptr));
    EXPECT_EQ(blocks.held(), 0u);
    EXPECT_EQ(blocks.kept(), keep ? 32u : 0u);
  }
}

// Reads and releases in any order: no two held blocks share a byte, each
// keeps its contents while it is held, and exactly the held ones are
// listed.
TEST(CabiReadBlocks, HeldBlocksKeepTheirContents) {
  struct held_one {
    std::byte* at;
    std::size_t size;
    int fill;
  };
  for (const bool keep : {true, false}) {
    SCOPED_TRACE(keep);
    std::mt19937 random(2027);
    read_blocks blocks(keep);
    std::vector<held_one> held;
    const auto intact = [](const held_one& h) {
      for (std::size_t i = 0; i < h.size; ++i) {
        if (h.at[i] != static_cast<std::byte>(h.fill)) {
          return false;
        }
      }
      return true;
    };
    for (int i = 0; i < 20000; ++i) {
      const std::size_t most = (i / 2000) % 2 == 0 ? 3 : 40;  // few held, then many
      if (held.size() < most && random() % 2 == 0) {
        const std::size_t size = 1 + random() % (random() % 8 == 0 ? 6000 : 300);
        const int fill = static_cast<int>(random() % 256);
        held.push_back({read_one(blocks, size, fill), size, fill});
      } else if (!held.empty()) {
        const std::size_t k = random() % held.size();
        ASSERT_TRUE(intact(held[k]));
        ASSERT_TRUE(blocks.release(held[k].at));
        held.erase(held.begin() + static_cast<std::ptrdiff_t>(k));
      }
      ASSERT_LE(blocks.kept(), read_blocks::largest_kept);
      ASSERT_EQ(blocks.held(), held.size());
    }
    std::set<std::uintptr_t> listed;
    std::set<std::uintptr_t> expected;
    blocks.for_each([&](std::uintptr_t key) { listed.insert(key); });
    for (const held_one& h : held) {
      EXPECT_TRUE(intact(h));
      expected.insert(reinterpret_cast<std::uintptr_t>(h.at));
    }
    EXPECT_EQ(listed, expected);
  }
}

// Nothing is kept where a memory checker looks for uses of freed memory.
TEST(CabiReadBlocks, NothingKeptUnderAMemoryChecker) {
#if BLFX_DEBUG_VIEWS || BLFX_TEST_ASAN
  EXPECT_FALSE(blfx::detail::cabi::keeps_freed_blocks());
  read_blocks blocks;
  ASSERT_TRUE(blocks.release(read_one(blocks, 100)));
  EXPECT_EQ(blocks.kept(), 0u);
#else
  GTEST_SKIP() << "needs a BLFX_DEBUG_VIEWS or AddressSanitizer build";
#endif
}

}  // namespace
