// Hostile tail and final regions of several containers (internal:
// src/format/tail.hpp, src/format/container_reader.hpp;
// docs/format-notes.md §15). Each region is walked by container size and
// pad alone, the walk landing exactly on its end, before any payload byte
// is read or inflated; then each pass over it (its payload's size and first
// bytes, its objects) yields at most the payload cap from all its
// containers together, so a region of many containers that each inflate to
// the cap costs one cap per pass. The passes' yields are read through
// check_tail_with_stats().
#include "blf_builder.hpp"
#include "tail_file.hpp"

#include "format/container_reader.hpp"
#include "format/file_header.hpp"
#include "format/tail.hpp"

#include <blfx/file_info.hpp>
#include <blfx/io.hpp>
#include <blfx/options.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace {

using blfx::reader_options;
using blfx::tail_status;
using blfx::detail::container_reader;
using blfx::detail::region_stats;
using blfx::detail::walk_stop;
using blfx::test::blf_builder;
using blfx::test::container_options;
using blfx::test::region_options;
using blfx::test::tail_file;
using blfx::test::tail_file_options;

constexpr std::uint64_t tail_at = 488;  // the standard file's tail region (tail_file.hpp)
constexpr std::uint64_t mib = std::uint64_t{1} << 20;

struct checked {
  tail_status status = tail_status::none;
  std::uint64_t offset = 0;
  region_stats stats;
};

// check_tail_with_stats() over `file`, its header parsed as the reader
// parses it.
checked check(const std::vector<std::byte>& file, const reader_options& o = {}) {
  checked out;
  auto source = blfx::make_memory_source(file);
  const std::size_t n = file.size() < 144 ? file.size() : 144;
  auto header = blfx::detail::parse_file_header(std::span<const std::byte>{file.data(), n}, file.size());
  EXPECT_TRUE(header.has_value());
  if (!header.has_value()) {
    return out;
  }
  auto r = blfx::detail::check_tail_with_stats(*source, header.value(), file.size(), o, out.stats);
  EXPECT_TRUE(r.has_value()) << (r.has_value() ? "" : r.error().message);
  if (r.has_value()) {
    out.status = r.value().status;
    out.offset = r.value().check_offset;
  }
  return out;
}

region_options cut_at(std::vector<std::size_t> pieces) { return region_options{std::move(pieces), 0, {}, std::nullopt, 0}; }

// The standard file with its tail region cut 30 + 86 (osz 62 + 2 pad, then
// osz 118 + 2 pad: 184 bytes), edited by `edit`.
std::vector<std::byte> cut_tail(void (*edit)(tail_file_options&) = nullptr) {
  tail_file_options to;
  to.tail_region = cut_at({30});
  if (edit != nullptr) {
    edit(to);
  }
  const tail_file f(to);
  return f.bytes();
}

std::vector<std::byte> patched(std::vector<std::byte> file, std::uint64_t at, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) {
    file.at(static_cast<std::size_t>(at) + static_cast<std::size_t>(i)) = static_cast<std::byte>((v >> (8 * i)) & 0xFF);
  }
  return file;
}

// The refused regions of the public rows (tail_hostile_test.cpp), each
// refused with nothing read beyond 16 bytes of each container's header:
// no pass has yielded a payload byte.
struct refused_case {
  const char* name;
  std::vector<std::byte> file;
};

std::vector<refused_case> refused_cases() {
  std::vector<refused_case> out;
  // The second container runs past 0x50 = 64 + 100.
  out.push_back({"straddles the end", patched(cut_tail(), 0x50, 64 + 100)});
  // The first container (osz 62) has no pad.
  out.push_back({"missing pad", cut_tail([](tail_file_options& o) { o.tail_region->unpadded = 0; })});
  // Three zero bytes after the last pad, inside 0x50.
  out.push_back({"trailing zeros", cut_tail([](tail_file_options& o) { o.tail_region->trailing_zeros = 3; })});
  // The last container (osz 118) has no pad, the region ending at its end.
  out.push_back({"last pad missing", cut_tail([](tail_file_options& o) { o.tail_region->unpadded = 1; })});
  // The second container's size field reads 0xFFFFFFF0.
  out.push_back({"overruns", patched(cut_tail(), tail_at + 64 + 8, 0xFFFFFFF0u)});
  return out;
}

}  // namespace

// The walk runs first, so a region it refuses costs no payload read or
// inflation (both passes yield nothing).
TEST(TailRegionHostile, RegionRefusedBeforeAnyPayload) {
  for (const auto& c : refused_cases()) {
    SCOPED_TRACE(c.name);
    const checked got = check(c.file);
    EXPECT_EQ(got.status, tail_status::bad_tail_container);
    EXPECT_EQ(got.offset, tail_at);
    EXPECT_EQ(got.stats.tail_first_pass, 0u);
    EXPECT_EQ(got.stats.tail_object_pass, 0u);
  }
  // The same file uncut: both passes read its 116 payload bytes.
  const checked ok = check(cut_tail());
  EXPECT_EQ(ok.status, tail_status::valid);
  EXPECT_EQ(ok.stats.tail_first_pass, 116u);
  EXPECT_EQ(ok.stats.tail_object_pass, 116u);
  EXPECT_EQ(ok.stats.final_first_pass, 120u);
  EXPECT_EQ(ok.stats.final_object_pass, 120u);
}

// The strict region walk on its own: an honest region lands on its end;
// each refused case stops short of it (passed or damaged), never landed.
TEST(TailRegionHostile, StrictWalkRefuses) {
  const reader_options o;
  const auto walk = [&o](const std::vector<std::byte>& file) -> std::optional<walk_stop> {
    auto source = blfx::make_memory_source(file);
    const std::uint64_t length = blfx::test::read_le(file, 0x50, 4);
    auto reader = container_reader::open_strict_region(*source, tail_at, tail_at + length, o, o.max_container_payload);
    EXPECT_TRUE(reader.has_value());
    if (!reader.has_value()) {
      return std::nullopt;
    }
    auto stop = reader.value().walk_to(tail_at + length);
    EXPECT_TRUE(stop.has_value());
    if (!stop.has_value()) {
      return std::nullopt;
    }
    return stop.value();
  };
  const auto honest = walk(cut_tail());
  ASSERT_TRUE(honest);
  EXPECT_EQ(honest->what, walk_stop::kind::landed);
  for (const auto& c : refused_cases()) {
    SCOPED_TRACE(c.name);
    const auto stop = walk(c.file);
    ASSERT_TRUE(stop);
    EXPECT_NE(stop->what, walk_stop::kind::landed);
  }
}

// A tail region of 1000 zlib containers, each one inflating to 16 MiB of
// zeros (the default payload cap): the first pass inflates the first one
// (16 MiB, the cap) and refuses the second before inflating it, since it
// would pass the cap the region's containers share. bad_tail_container;
// each pass yielded at most one cap. (A cap per container alone would
// inflate all 1000: 16000 MiB.)
TEST(TailRegionHostile, RegionInflationBounded) {
  const reader_options o;
  ASSERT_EQ(o.max_container_payload, 16 * mib);
  const std::vector<std::byte> zeros(static_cast<std::size_t>(16 * mib), std::byte{0});
  container_options zc;
  zc.level = 6;
  zc.data = blfx::test::zlib_compress(zeros, 6);
  zc.declared_length = static_cast<std::uint32_t>(16 * mib);
  blf_builder b;
  b.container(blfx::test::make_object(86, 56, 1));
  const std::uint64_t at = b.size();
  for (int i = 0; i < 1000; ++i) {
    b.container({}, zc);
  }
  b.set_tail_pointers(at, static_cast<std::uint32_t>(b.size() - at), 0);
  b.put_u64(0x10, b.size());
  const checked got = check(b.bytes());
  EXPECT_EQ(got.status, tail_status::bad_tail_container);
  EXPECT_EQ(got.offset, at);
  EXPECT_EQ(got.stats.tail_first_pass, 16 * mib);
  EXPECT_LE(got.stats.tail_object_pass, 16 * mib);
}

// A tail region of three stored containers of 6 MiB of zeros each, each
// declaring a length of 0 (+24): the bytes a stored container yields are
// its stored bytes, whatever it declares. The first pass reads two (12
// MiB) and refuses the third (12 + 6 > 16 MiB) before reading it.
TEST(TailRegionHostile, RegionStoredPayloadBounded) {
  const reader_options o;
  const std::vector<std::byte> zeros(static_cast<std::size_t>(6 * mib), std::byte{0});
  container_options sc;
  sc.declared_length = 0;
  blf_builder b;
  b.container(blfx::test::make_object(86, 56, 1));
  const std::uint64_t at = b.size();
  for (int i = 0; i < 3; ++i) {
    b.container(zeros, sc);
  }
  b.set_tail_pointers(at, static_cast<std::uint32_t>(b.size() - at), 0);
  b.put_u64(0x10, b.size());
  const checked got = check(b.bytes());
  EXPECT_EQ(got.status, tail_status::bad_tail_container);
  EXPECT_EQ(got.offset, at);
  EXPECT_EQ(got.stats.tail_first_pass, 12 * mib);
  EXPECT_LE(got.stats.tail_first_pass, o.max_container_payload);
  EXPECT_LE(got.stats.tail_object_pass, o.max_container_payload);
}
