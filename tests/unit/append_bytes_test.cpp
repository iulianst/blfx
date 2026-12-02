// The memory sink's append (internal: src/io/append_bytes.hpp).
#include "io/append_bytes.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <memory>
#include <span>
#include <vector>

namespace {

// std::allocator with a max_size of 8, so a vector using it reaches its
// max_size() with a few bytes (on a 64-bit host std::vector<std::byte>'s
// own max_size() cannot be reached with real memory).
template <class T>
struct small_allocator {
  using value_type = T;
  small_allocator() = default;
  template <class U>
  small_allocator(const small_allocator<U>&) noexcept {}
  T* allocate(std::size_t n) { return std::allocator<T>{}.allocate(n); }
  void deallocate(T* p, std::size_t n) noexcept { std::allocator<T>{}.deallocate(p, n); }
  std::size_t max_size() const noexcept { return 8; }
  friend bool operator==(const small_allocator&, const small_allocator&) noexcept { return true; }
};

std::vector<std::byte> bytes_of(std::initializer_list<unsigned> values) {
  std::vector<std::byte> out;
  for (const unsigned v : values) {
    out.push_back(static_cast<std::byte>(v));
  }
  return out;
}

}  // namespace

// Up to max_size() bytes append; one more is refused with nothing changed
// (std::vector itself would throw std::length_error).
TEST(AppendBytes, RefusesPastMaxSize) {
  std::vector<std::byte, small_allocator<std::byte>> v;
  ASSERT_EQ(v.max_size(), 8u);
  const auto five = bytes_of({1, 2, 3, 4, 5});
  ASSERT_TRUE(blfx::detail::append_bytes(v, five));
  const auto four = bytes_of({6, 7, 8, 9});
  EXPECT_FALSE(blfx::detail::append_bytes(v, four));
  EXPECT_EQ(v.size(), 5u);
  const auto three = bytes_of({6, 7, 8});
  ASSERT_TRUE(blfx::detail::append_bytes(v, three));
  EXPECT_EQ(v.size(), 8u);
  EXPECT_FALSE(blfx::detail::append_bytes(v, std::span<const std::byte>{three}.first(1)));
  EXPECT_TRUE(blfx::detail::append_bytes(v, std::span<const std::byte>{}));
  EXPECT_EQ(v.size(), 8u);
  EXPECT_EQ(v[7], std::byte{8});
}

// Appending a vector's own bytes while it must grow: the bytes are taken
// before the old storage is freed (append_bytes copies with memcpy after the
// resize, so a read of the freed storage is a use-after-free that
// AddressSanitizer reports).
TEST(AppendBytes, OwnBytesWhileGrowing) {
  std::vector<std::byte> v = bytes_of({1, 2, 3});
  v.shrink_to_fit();
  for (int round = 0; round < 8; ++round) {
    const std::vector<std::byte> before = v;
    ASSERT_TRUE(blfx::detail::append_bytes(v, std::span<const std::byte>{v}));
    std::vector<std::byte> expected = before;
    expected.insert(expected.end(), before.begin(), before.end());
    ASSERT_EQ(v, expected) << "round " << round;
    v.shrink_to_fit();  // the next append must reallocate again
  }
}
