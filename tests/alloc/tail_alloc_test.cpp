// Allocation bounds of the closing tail's checks (docs/format-notes.md §15):
// the walk from the header length to 0x48 keeps nothing per container, and
// the tail container is read under the reader's payload cap, whatever its
// claim. Allocations are recorded by the executable's replaced operator new
// (tests/support/counting_new) around reader::open alone; each file and its
// memory source are made before the window.
#include "blf_builder.hpp"
#include "counting_new.hpp"
#include "tail_file.hpp"

#include <blfx/file_info.hpp>
#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace {

using blfx::reader;
using blfx::reader_options;
using blfx::tail_status;
using blfx::test::blf_builder;
using blfx::test::make_object;
using blfx::test::tail_file;
using blfx::test::tail_file_options;
namespace cn = blfx::test::counting_new;

constexpr std::size_t cap = 1024;
constexpr std::size_t slack = 64 * 1024;  // room for small allocations beside a cap

// A file of n empty stored containers (32 bytes each, no pad), then a valid
// tail container holding one type-115 object of 56 bytes (0x54 = 0).
std::vector<std::byte> many_containers(std::size_t n) {
  blf_builder b;
  for (std::size_t i = 0; i < n; ++i) {
    b.container({});
  }
  b.add_tail_container(make_object(115, 56, 7));
  b.set_tail_pointers();
  return b.bytes();
}

struct opened {
  cn::stats stats;
  tail_status status = tail_status::none;
};

opened open_counted(const std::vector<std::byte>& file, reader_options o = {}) {
  auto source = blfx::make_memory_source(file);  // the file's copy, outside the window
  opened out;
  cn::reset();
  auto r = reader::open(std::move(source), o);
  out.stats = cn::snapshot();
  EXPECT_TRUE(r.has_value());
  if (r.has_value()) {
    out.status = r.value().info().tail;
  }
  return out;
}

}  // namespace

// 100 000 containers before the tail cost open() exactly the allocations
// 1 000 do: the walk stores nothing per container.
TEST(TailAlloc, HundredThousandContainersWalk) {
  const auto small = many_containers(1000);
  const auto large = many_containers(100000);
  ASSERT_EQ(large.size(), 144u + 100000u * 32u + 32u + 56u);
  const opened a = open_counted(small);
  const opened b = open_counted(large);
  EXPECT_EQ(a.status, tail_status::valid);
  EXPECT_EQ(b.status, tail_status::valid);
  EXPECT_GT(a.stats.count, 0u) << "no allocation was recorded: the window saw nothing";
  EXPECT_EQ(a.stats.count, b.stats.count);
  EXPECT_EQ(a.stats.largest, b.stats.largest);
}

// A stored tail container of 200 000 payload bytes (one type-115 object)
// under a payload cap of 1024: refused, and no buffer of its size is
// allocated.
TEST(TailAlloc, StoredTailPayloadAboveCap) {
  tail_file_options to;
  to.tail_payload = make_object(115, 200000, 5);
  const tail_file f(to);
  reader_options o;
  o.max_container_payload = cap;
  const opened r = open_counted(f.bytes(), o);
  EXPECT_EQ(r.status, tail_status::bad_tail_container);
  EXPECT_LE(r.stats.largest, cap + slack);
}

// A compressed tail container declaring 512 bytes whose stream inflates to
// 200 000 (one type-115 object of that size): refused, and nothing larger
// than the cap is allocated for it.
TEST(TailAlloc, ZlibTailInflatesPastDeclared) {
  tail_file_options to;
  to.tail_payload = make_object(115, 200000, 5);
  to.tail_container.level = 6;
  to.tail_container.declared_length = 512;
  const tail_file f(to);
  reader_options o;
  o.max_container_payload = cap;
  const opened r = open_counted(f.bytes(), o);
  EXPECT_EQ(r.status, tail_status::bad_tail_container);
  EXPECT_LE(r.stats.largest, cap + slack);
}

// A compressed tail container within a 1 MiB payload cap holding 65 536
// type-115 objects of 16 bytes: their copies would cost several times the
// payload, so the tail is refused, and no allocation reaches twice the cap.
TEST(TailAlloc, ManyTinyTailObjectsRefused) {
  constexpr std::size_t big_cap = 1u << 20;
  std::vector<std::byte> payload;
  for (std::uint32_t i = 0; i < 65536; ++i) {
    blfx::test::append(payload, make_object(115, 16, i));
  }
  ASSERT_EQ(payload.size(), big_cap);
  tail_file_options to;
  to.tail_payload = payload;
  to.tail_container.level = 6;
  const tail_file f(to);
  reader_options o;
  o.max_container_payload = big_cap;
  const opened r = open_counted(f.bytes(), o);
  EXPECT_EQ(r.status, tail_status::bad_tail_container);
  EXPECT_LE(r.stats.largest, 2 * big_cap + slack);
}

// The same in the final container: 65 536 type-65 objects of 16 bytes.
TEST(TailAlloc, ManyTinyAttributesRefused) {
  constexpr std::size_t big_cap = 1u << 20;
  std::vector<std::byte> payload;
  for (std::uint32_t i = 0; i < 65536; ++i) {
    blfx::test::append(payload, make_object(65, 16, i));  // 16 mod 4 = 0: no pad
  }
  tail_file_options to;
  to.final_payload = payload;
  to.final_container.level = 6;
  const tail_file f(to);
  reader_options o;
  o.max_container_payload = big_cap;
  const opened r = open_counted(f.bytes(), o);
  EXPECT_EQ(r.status, tail_status::bad_final_container);
  EXPECT_LE(r.stats.largest, 2 * big_cap + slack);
}
