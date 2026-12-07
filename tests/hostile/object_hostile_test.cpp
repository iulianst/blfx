// Hostile objects inside the object stream (internal:
// src/format/object_stream.hpp; docs/format-notes.md §5, §6). Each test
// names the file-derived field it attacks. An object's size is checked
// against 16 and the object cap before anything is sized from it, and the
// stream's end before its bytes are used; in recovery mode a damaged object
// or container is reported once and the read goes on at the next plausible
// object header.
#include "blf_builder.hpp"
#include "object_read.hpp"

#include "format/container_reader.hpp"
#include "format/object_stream.hpp"

#include <blfx/object_type.hpp>
#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {

using blfx::errc;
using blfx::object_flags;
using blfx::reader_options;
using blfx::recovery_mode;
using blfx::test::append;
using blfx::test::blf_builder;
using blfx::test::container_options;
using blfx::test::make_object;
using blfx::test::object_options;
using blfx::test::read_all;

reader_options recovering() {
  reader_options o;
  o.recovery = recovery_mode::recover;
  return o;
}

std::vector<std::byte> one_container(const std::vector<std::byte>& stream) {
  blf_builder b;
  b.container(stream);
  return b.bytes();
}

std::vector<std::byte> can(std::uint32_t seed) { return make_object(86, 56, seed); }

// A CAN message, then an object whose size field says `osz`, then a CAN
// message; every object really is 56 bytes.
std::vector<std::byte> middle_osz(std::uint32_t osz) {
  object_options o;
  o.object_size = osz;
  std::vector<std::byte> stream;
  append(stream, can(1));
  append(stream, make_object(86, 56, 2, o));
  append(stream, can(3));
  return one_container(stream);
}

void expect_first_then(const blfx::test::read_outcome& out, errc code, std::uint64_t stream_offset,
                       std::uint64_t index) {
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 2u);
  EXPECT_FALSE(out.events[0].is_error);
  ASSERT_TRUE(out.events[1].is_error);
  EXPECT_EQ(out.events[1].error.code, code);
  EXPECT_EQ(out.events[1].error.stream_offset, stream_offset);
  EXPECT_EQ(out.events[1].error.object_index, index);
  EXPECT_EQ(out.events[1].error.file_offset, 144u);  // the container it lies in
}

// The internal stream over a file: objects and errors as the reader sees
// them, plus the recovery search's position count.
struct stream_run {
  blfx::test::read_outcome out;
  std::uint64_t positions = 0;
};

stream_run run_stream(const std::vector<std::byte>& file, const reader_options& o, std::uint64_t max_calls = 100000) {
  stream_run run;
  auto source = blfx::make_memory_source(file);
  auto cr = blfx::detail::container_reader::open(*source, 144, source->size(), o);
  EXPECT_TRUE(cr.has_value());
  if (!cr) {
    return run;
  }
  blfx::detail::object_stream s(std::move(cr).value(), o);
  while (run.out.calls < max_calls) {
    ++run.out.calls;
    blfx::test::read_event e;
    auto f = s.frame();
    if (!f) {
      e.is_error = true;
      e.error = f.error();
      run.out.events.push_back(e);
      continue;
    }
    if (!f.value()) {
      run.out.ended = true;
      break;
    }
    auto t = s.take();
    if (!t) {
      e.is_error = true;
      e.error = t.error();
      run.out.events.push_back(e);
      continue;
    }
    e.type = s.framed().type;
    e.flags = s.framed().flags;
    e.bytes.assign(t.value().begin(), t.value().end());
    s.release();
    run.out.events.push_back(e);
  }
  run.positions = s.search_positions();
  return run;
}

}  // namespace

TEST(ObjectHostile, Osz0) { expect_first_then(read_all(middle_osz(0)), errc::corrupt_object, 56, 1); }
TEST(ObjectHostile, Osz8) { expect_first_then(read_all(middle_osz(8)), errc::corrupt_object, 56, 1); }
TEST(ObjectHostile, Osz15) { expect_first_then(read_all(middle_osz(15)), errc::corrupt_object, 56, 1); }

// osz 16 is the smallest object: the header alone, then the next frame
// starts 40 bytes into the real object, which is no object.
TEST(ObjectHostile, Osz16IsAnObject) {
  const auto out = read_all(middle_osz(16));
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 3u);
  EXPECT_EQ(out.objects(), 2u);
  EXPECT_EQ(out.events[1].bytes.size(), 16u);
  EXPECT_EQ(out.events[2].error.code, errc::corrupt_object);
  EXPECT_EQ(out.events[2].error.stream_offset, 72u);
}

// The default cap is 64 MiB: 0x7fffffff is refused as corrupt before
// anything is sized from it.
TEST(ObjectHostile, Osz7fffffff) {
  expect_first_then(read_all(middle_osz(0x7fffffff)), errc::corrupt_object, 56, 1);
}

// A complete 8192-byte object under a cap of 4096: refused by the cap
// itself, not as a cut stream.
TEST(ObjectHostile, OszAboveCap) {
  std::vector<std::byte> stream;
  append(stream, can(1));
  append(stream, make_object(300, 8192, 2));
  append(stream, can(3));
  reader_options o;
  o.max_object_size = 4096;
  expect_first_then(read_all(one_container(stream), o), errc::corrupt_object, 56, 1);
  // At the cap exactly it is read.
  o.max_object_size = 8192;
  const auto out = read_all(one_container(stream), o);
  ASSERT_TRUE(out.ended);
  EXPECT_EQ(out.objects(), 3u);
}

// A size running past the end of the stream: the objects before it, then
// the cut.
TEST(ObjectHostile, OszBeyondStream) {
  std::vector<std::byte> stream;
  append(stream, can(1));
  append(stream, make_object(300, 200, 2));
  stream.resize(stream.size() - 100);
  expect_first_then(read_all(one_container(stream)), errc::truncated, 56, 1);
}

// Size 200000 within the cap, in a short file: cut.
TEST(ObjectHostile, Osz200000) { expect_first_then(read_all(middle_osz(200000)), errc::truncated, 56, 1); }

TEST(ObjectHostile, BadSignature) {
  object_options o;
  o.signature = "LOBX";
  std::vector<std::byte> stream;
  append(stream, can(1));
  append(stream, make_object(86, 56, 2, o));
  append(stream, can(3));
  expect_first_then(read_all(one_container(stream)), errc::corrupt_object, 56, 1);
}

// 1 to 15 non-zero bytes after the last object are a cut stream; 1 to 15
// zero bytes are trailing padding.
TEST(ObjectHostile, TrailingNonZero1to15) {
  for (std::size_t n = 1; n <= 15; ++n) {
    SCOPED_TRACE(n);
    std::vector<std::byte> stream;
    append(stream, can(1), n, std::byte{0x22});
    expect_first_then(read_all(one_container(stream)), errc::truncated, 56, 1);
  }
}

TEST(ObjectHostile, TrailingZero1to15) {
  for (std::size_t n = 1; n <= 15; ++n) {
    SCOPED_TRACE(n);
    std::vector<std::byte> stream;
    append(stream, can(1), n);
    const auto out = read_all(one_container(stream));
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.events.size(), 1u);
    EXPECT_FALSE(out.events[0].is_error);
  }
}

// A size of 52 on a 56-byte object: the object is read with 52 bytes, and
// the next frame starts 4 bytes early, inside it: corrupt there, and
// nothing after it in strict mode. 60: 4 bytes late, inside the next object.
TEST(ObjectHostile, Osz52On56ByteObject) {
  const auto out = read_all(middle_osz(52));
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 3u);
  EXPECT_EQ(out.events[1].bytes.size(), 52u);
  ASSERT_TRUE(out.events[2].is_error);
  EXPECT_EQ(out.events[2].error.code, errc::corrupt_object);
  EXPECT_EQ(out.events[2].error.stream_offset, 108u);
  EXPECT_EQ(out.events[2].error.object_index, 2u);
}

TEST(ObjectHostile, Osz60On56ByteObject) {
  const auto out = read_all(middle_osz(60));
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 3u);
  EXPECT_EQ(out.events[1].bytes.size(), 60u);
  ASSERT_TRUE(out.events[2].is_error);
  EXPECT_EQ(out.events[2].error.code, errc::corrupt_object);
  EXPECT_EQ(out.events[2].error.stream_offset, 116u);
  EXPECT_EQ(out.events[2].error.object_index, 2u);
}

TEST(ObjectHostile, TypeChangedTo200) {
  std::vector<std::byte> stream;
  append(stream, can(1));
  append(stream, make_object(200, 56, 2));
  append(stream, can(3));
  const auto out = read_all(one_container(stream));
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.objects(), 3u);
  EXPECT_EQ(out.events[1].type, 200u);
}

// Type numbers at and far past the end of the type table (256, 0x80000000,
// 0xFFFFFFFF) are unknown types: each object is read as stored, unflagged,
// with no inner pad after its odd size, and the next object follows it.
TEST(ObjectHostile, TypeNumbersPastTheTableAreUnknown) {
  for (const std::uint32_t type : {256u, 0x80000000u, 0xFFFFFFFFu}) {
    SCOPED_TRACE(type);
    std::vector<std::byte> stream;
    const auto odd = make_object(type, 45, 2);
    append(stream, can(1));
    append(stream, odd);
    append(stream, can(3));
    const auto out = read_all(one_container(stream));
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.events.size(), 3u);
    ASSERT_EQ(out.objects(), 3u);
    EXPECT_EQ(out.events[1].type, type);
    EXPECT_EQ(out.events[1].flags, object_flags::none);
    EXPECT_EQ(out.events[1].bytes, odd);
    EXPECT_EQ(out.events[2].bytes, can(3));
    EXPECT_EQ(blfx::name(static_cast<blfx::object_type>(type)), "");
  }
}

// Header size and version are not used for framing.
TEST(ObjectHostile, HeaderSizeAndVersionIgnoredForFraming) {
  for (const std::uint16_t v : {std::uint16_t{0}, std::uint16_t{7}, std::uint16_t{0xFFFF}}) {
    for (const std::uint16_t hs : {std::uint16_t{0}, std::uint16_t{64}}) {
      object_options o;
      o.header_version = v;
      o.header_size = hs;
      std::vector<std::byte> stream;
      append(stream, can(1));
      append(stream, make_object(86, 56, 2, o));
      append(stream, can(3));
      const auto out = read_all(one_container(stream));
      ASSERT_TRUE(out.ended);
      EXPECT_EQ(out.objects(), 3u);
    }
  }
}

// Recovery: the damaged object is reported once, before the next object.
TEST(ObjectRecovery, SkipReportedBeforeNextObject) {
  object_options bad;
  bad.signature = "LOBX";
  std::vector<std::byte> stream;
  const auto c = can(3);
  append(stream, can(1));
  append(stream, make_object(86, 56, 2, bad));
  append(stream, c);
  const auto out = read_all(one_container(stream), recovering());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 3u);
  EXPECT_FALSE(out.events[0].is_error);
  ASSERT_TRUE(out.events[1].is_error);
  EXPECT_EQ(out.events[1].error.code, errc::corrupt_object);
  EXPECT_EQ(out.events[1].error.stream_offset, 56u);
  ASSERT_FALSE(out.events[2].is_error);
  EXPECT_EQ(out.events[2].bytes, c);
  // An object size out of bounds, too.
  for (const std::uint32_t osz : {0u, 15u, 0x7fffffffu}) {
    SCOPED_TRACE(osz);
    const auto r = read_all(middle_osz(osz), recovering());
    ASSERT_TRUE(r.ended);
    ASSERT_EQ(r.events.size(), 3u);
    EXPECT_EQ(r.events[1].error.code, errc::corrupt_object);
    EXPECT_EQ(r.events[2].bytes, can(3));
    EXPECT_EQ(r.events[2].bytes.size(), 56u);
  }
}

// A damaged region where every 4th byte starts "LOBJ", none of them a
// plausible header (header size "LO"), between two good objects. The search
// starts at the byte after the damaged object's start and examines each
// position up to the good object once: 4 x 500 positions.
TEST(ObjectRecovery, Every4thByteLobjImplausible) {
  constexpr std::size_t units = 500;
  std::vector<std::byte> stream;
  append(stream, can(1));
  for (std::size_t i = 0; i < units; ++i) {
    for (const char ch : {'L', 'O', 'B', 'J'}) {
      stream.push_back(static_cast<std::byte>(ch));
    }
  }
  const auto c = can(3);
  append(stream, c);
  const auto file = one_container(stream);
  const auto run = run_stream(file, recovering(), 100);
  ASSERT_TRUE(run.out.ended);
  ASSERT_EQ(run.out.events.size(), 3u);
  EXPECT_EQ(run.out.events[1].error.code, errc::corrupt_object);
  EXPECT_EQ(run.out.events[1].error.stream_offset, 56u);
  EXPECT_EQ(run.out.events[2].bytes, c);
  EXPECT_EQ(run.positions, 4 * units);
  // Strict mode stops at the damage.
  const auto strict = run_stream(file, {}, 100);
  ASSERT_TRUE(strict.out.ended);
  ASSERT_EQ(strict.out.events.size(), 2u);
  EXPECT_EQ(strict.positions, 0u);
}

// The search finds a header that crosses a container boundary.
TEST(ObjectRecovery, SearchFindsHeaderAcrossContainers) {
  object_options bad;
  bad.signature = "XOBJ";
  std::vector<std::byte> stream;
  append(stream, can(1));
  append(stream, make_object(86, 56, 2, bad));
  const auto c = can(3);
  append(stream, c);
  blf_builder b;
  b.split(stream, {56 + 56 + 6});  // c's header: 6 bytes, then the rest
  const auto run = run_stream(b.bytes(), recovering(), 100);
  ASSERT_TRUE(run.out.ended);
  ASSERT_EQ(run.out.events.size(), 3u);
  EXPECT_EQ(run.out.events[1].error.code, errc::corrupt_object);
  EXPECT_EQ(run.out.events[2].bytes, c);
  EXPECT_EQ(run.positions, 56u);  // positions 57 to 112
}

// A damaged container in the middle: strict mode ends with its error after
// the objects before it; recovery mode searches the bytes taken for the
// object cut by it (no object there), reports the container error, and goes
// on with the next container, searching past the rest of that object.
TEST(ObjectRecovery, BadContainerDropsPartialObject) {
  const auto a = can(1);
  const auto b86 = can(2);
  const auto d = can(4);
  std::vector<std::byte> first;
  append(first, a);
  first.insert(first.end(), b86.begin(), b86.begin() + 20);  // b starts here
  std::vector<std::byte> third(b86.begin() + 40, b86.end());  // b's last 16 bytes
  append(third, d);
  blf_builder f;
  f.container(first);
  container_options broken;
  broken.method = 3;  // an unknown method: refused
  f.container(std::vector<std::byte>(20, std::byte{0x33}), broken);
  f.container(third);
  {
    const auto out = read_all(f.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.events.size(), 2u);
    EXPECT_EQ(out.events[0].bytes, a);
    EXPECT_EQ(out.events[1].error.code, errc::unsupported_compression);
    EXPECT_EQ(out.events[1].error.object_index, 1u);
    EXPECT_EQ(out.events[1].error.stream_offset, 76u);
  }
  {
    const auto out = read_all(f.bytes(), recovering());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.events.size(), 3u);
    EXPECT_EQ(out.events[0].bytes, a);
    EXPECT_EQ(out.events[1].error.code, errc::unsupported_compression);
    EXPECT_EQ(out.events[2].bytes, d);
  }
}

// The same with the damaged container cutting an object's header: the 6
// header bytes held before it are dropped too, even though they and the
// bytes after the damage would make the whole object again.
TEST(ObjectRecovery, BadContainerDropsPartialHeader) {
  const auto a = can(1);
  const auto b86 = can(2);
  const auto d = can(4);
  std::vector<std::byte> first;
  append(first, a);
  first.insert(first.end(), b86.begin(), b86.begin() + 6);
  std::vector<std::byte> third(b86.begin() + 6, b86.end());
  append(third, d);
  blf_builder f;
  f.container(first);
  container_options broken;
  broken.method = 3;
  f.container(std::vector<std::byte>(20, std::byte{0x33}), broken);
  f.container(third);
  const auto out = read_all(f.bytes(), recovering());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 3u);
  EXPECT_EQ(out.events[0].bytes, a);
  EXPECT_EQ(out.events[1].error.code, errc::unsupported_compression);
  EXPECT_EQ(out.events[1].error.stream_offset, 62u);
  EXPECT_EQ(out.events[2].bytes, d);
}

// A wrong size that is within the cap but runs past the end of the stream
// (docs/format-notes.md §5: the bytes the stream holds bound an object's
// size, and such a size is searched past, as a container's is). Recovery
// mode searches from the byte after the object's start: errc::corrupt_object
// when a later object is found; strict mode reports the cut stream.
TEST(ObjectRecovery, WrongOszRunningPastTheEndSearches) {
  const auto out = read_all(middle_osz(1000), recovering());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 3u);
  EXPECT_EQ(out.events[0].bytes, can(1));
  ASSERT_TRUE(out.events[1].is_error);
  EXPECT_EQ(out.events[1].error.code, errc::corrupt_object);
  EXPECT_EQ(out.events[1].error.stream_offset, 56u);
  EXPECT_EQ(out.events[1].error.object_index, 1u);
  EXPECT_EQ(out.events[1].error.file_offset, 144u);
  EXPECT_EQ(out.events[2].bytes, can(3));
  // The next good object reports the same index as the error before it.
  const auto strict = read_all(middle_osz(1000));
  ASSERT_TRUE(strict.ended);
  ASSERT_EQ(strict.events.size(), 2u);
  EXPECT_EQ(strict.events[1].error.code, errc::truncated);
}

// With nothing after it, the object that runs past the end is a cut stream:
// errc::truncated in recovery mode too, at the object's start.
TEST(ObjectRecovery, CutLastObjectIsTruncated) {
  object_options o;
  o.object_size = 1000;
  std::vector<std::byte> stream;
  append(stream, can(1));
  append(stream, make_object(86, 56, 2, o));
  const auto out = read_all(one_container(stream), recovering());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 2u);
  EXPECT_EQ(out.events[1].error.code, errc::truncated);
  EXPECT_EQ(out.events[1].error.stream_offset, 56u);
  EXPECT_EQ(out.events[1].error.object_index, 1u);
}

namespace {

constexpr std::uint32_t flipped_osz = 56 + 0x100000;  // within the default cap

// 2000 CAN messages; the objects at `flipped` claim flipped_osz. The stream
// goes in containers of `piece` bytes (0: one container); the fourth
// container's length field is wrong (its objects are flagged).
std::vector<std::byte> can_run(const std::vector<std::size_t>& flipped, std::size_t piece) {
  std::vector<std::byte> stream;
  for (std::uint32_t i = 0; i < 2000; ++i) {
    object_options o;
    if (std::find(flipped.begin(), flipped.end(), i) != flipped.end()) {
      o.object_size = flipped_osz;
    }
    append(stream, make_object(86, 56, i + 1, o));
  }
  blf_builder b;
  if (piece == 0) {
    b.container(stream);
    return b.bytes();
  }
  for (std::size_t at = 0, k = 0; at < stream.size(); at += piece, ++k) {
    const std::size_t n = std::min(piece, stream.size() - at);
    container_options c;
    if (k == 3) {
      c.declared_length = static_cast<std::uint32_t>(n + 1);
    }
    b.container(std::span<const std::byte>{stream.data() + at, n}, c);
  }
  return b.bytes();
}

// The container that holds stream offset `at` with containers of `piece`
// bytes after the 144-byte file header (each 32 + piece bytes, no pad).
std::uint64_t container_of(std::uint64_t at, std::uint64_t piece) { return 144 + (at / piece) * (32 + piece); }

// `damaged` is `good` with an error in place of each object at `flipped`.
void expect_good_but(const blfx::test::read_outcome& damaged, const blfx::test::read_outcome& good,
                     const std::vector<std::size_t>& flipped, std::uint64_t piece) {
  ASSERT_TRUE(good.ended);
  ASSERT_TRUE(damaged.ended);
  ASSERT_EQ(good.events.size(), 2000u);
  ASSERT_EQ(damaged.events.size(), 2000u);
  for (std::size_t i = 0; i < 2000; ++i) {
    SCOPED_TRACE(i);
    const auto& d = damaged.events[i];
    if (std::find(flipped.begin(), flipped.end(), i) != flipped.end()) {
      ASSERT_TRUE(d.is_error);
      EXPECT_EQ(d.error.code, errc::corrupt_object);
      EXPECT_EQ(d.error.stream_offset, 56u * i);
      EXPECT_EQ(d.error.file_offset, piece == 0 ? 144u : container_of(56u * i, piece));
      continue;
    }
    ASSERT_FALSE(d.is_error);
    EXPECT_EQ(d.bytes, good.events[i].bytes);
    EXPECT_EQ(d.flags, good.events[i].flags);
  }
}

}  // namespace

// The probe: one flipped size among 2000 objects in one container. Recovery
// mode loses that object only.
TEST(ObjectRecovery, FlippedOszAmong2000Objects) {
  const auto out = read_all(can_run({10}, 0), recovering());
  ASSERT_TRUE(out.ended);
  EXPECT_EQ(out.objects(), 1999u);
  ASSERT_EQ(out.errors().size(), 1u);
  expect_good_but(out, read_all(can_run({}, 0)), {10}, 0);
  EXPECT_EQ(out.events[10].error.object_index, 10u);
}

// Two flipped sizes, the stream split over containers of 1000 bytes, one of
// them length-mismatched: every other object is read with its own flags; the
// errors name the container each damaged object starts in. The first is
// searched over the bytes kept for it, the second at its frame; the search
// looks at no position twice.
TEST(ObjectRecovery, TwoFlippedOszAcrossContainers) {
  constexpr std::size_t piece = 1000;
  const std::vector<std::size_t> flipped{10, 20};
  const auto file = can_run(flipped, piece);
  const auto good = read_all(can_run({}, piece));
  ASSERT_TRUE(good.ended);
  bool any_flagged = false;
  for (const auto& e : good.events) {
    any_flagged = any_flagged || e.flags == object_flags::container_length_mismatch;
  }
  ASSERT_TRUE(any_flagged);
  const auto run = run_stream(file, recovering());
  expect_good_but(run.out, good, flipped, piece);
  // 55 positions after each damaged start, and the next object's start.
  EXPECT_EQ(run.positions, 2u * 56u);
  // Strict mode stops at the first.
  const auto strict = read_all(file);
  ASSERT_TRUE(strict.ended);
  ASSERT_EQ(strict.events.size(), 11u);
  EXPECT_EQ(strict.events[10].error.code, errc::truncated);
}

// The same file passed over with skip(), and with a peek() before each
// next(): the same errors at the same places.
TEST(ObjectRecovery, FlippedOszThroughSkipAndPeek) {
  constexpr std::size_t piece = 1000;
  const auto file = can_run({10, 20}, piece);
  {
    auto opened = blfx::reader::open(blfx::make_memory_source(file), recovering());
    ASSERT_TRUE(opened.has_value());
    auto& r = opened.value();
    std::vector<std::uint64_t> errors_at;
    std::size_t skipped = 0;
    for (int calls = 0; calls < 3000; ++calls) {
      auto s = r.skip();
      if (!s) {
        EXPECT_EQ(s.error().code, errc::corrupt_object);
        errors_at.push_back(s.error().stream_offset);
        continue;
      }
      if (!s.value()) {
        break;
      }
      ++skipped;
    }
    EXPECT_EQ(skipped, 1998u);
    EXPECT_EQ(errors_at, (std::vector<std::uint64_t>{560, 1120}));
    EXPECT_EQ(r.info().objects_read, 1998u);
  }
  {
    auto opened = blfx::reader::open(blfx::make_memory_source(file), recovering());
    ASSERT_TRUE(opened.has_value());
    auto& r = opened.value();
    blfx::test::read_outcome out;
    for (int calls = 0; calls < 3000; ++calls) {
      auto h = r.peek();
      if (!h) {
        out.events.push_back(blfx::test::read_event{true, h.error(), 0, object_flags::none, {}});
        continue;
      }
      if (blfx::test::record_next(r.next(), out)) {
        break;
      }
    }
    expect_good_but(out, read_all(can_run({}, piece)), {10, 20}, piece);
  }
}

// A cut file (the last container ends early) in which a flipped size runs
// into the cut: the objects after it in the bytes held are found, then the
// cut is reported.
TEST(ObjectRecovery, FlippedOszBeforeACutContainer) {
  std::vector<std::byte> stream;
  object_options o;
  o.object_size = flipped_osz;
  append(stream, can(1));
  append(stream, make_object(86, 56, 2, o));
  append(stream, can(3));
  append(stream, can(4));
  append(stream, make_object(86, 300, 5));
  blf_builder b;
  b.split(stream, {60, 200});  // the third container holds the last 300-byte object's end
  auto file = b.bytes();
  file.resize(file.size() - 30);
  const auto out = read_all(file, recovering());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 5u);
  EXPECT_EQ(out.events[0].bytes, can(1));
  EXPECT_EQ(out.events[1].error.code, errc::corrupt_object);
  EXPECT_EQ(out.events[2].bytes, can(3));
  EXPECT_EQ(out.events[3].bytes, can(4));
  EXPECT_EQ(out.events[4].error.code, errc::truncated);
}

// A peek at an object whose size runs past the end while fewer than its 40
// header bytes are left, the stream's end not yet known when it is framed (an
// empty container follows): the peek reports the damage as a read would, and
// the 16-byte object found in its bytes is read next.
TEST(ObjectRecovery, PeekAtObjectCutInItsHeader) {
  object_options flipped;
  flipped.object_size = 1000;
  object_options bare;
  bare.header_size = 16;
  const auto y = make_object(300, 16, 3, bare);
  std::vector<std::byte> stream;
  append(stream, can(1));
  append(stream, make_object(86, 20, 2, flipped));
  append(stream, y);
  blf_builder b;
  b.container(stream);
  b.container(std::vector<std::byte>{});
  auto opened = blfx::reader::open(blfx::make_memory_source(b.bytes()), recovering());
  ASSERT_TRUE(opened.has_value());
  auto& r = opened.value();
  ASSERT_TRUE(r.next().value().has_value());
  auto h = r.peek();
  ASSERT_FALSE(h.has_value());
  EXPECT_EQ(h.error().code, errc::corrupt_object);
  EXPECT_EQ(h.error().stream_offset, 56u);
  auto v = r.next();
  ASSERT_TRUE(v.has_value() && v.value().has_value());
  EXPECT_TRUE(std::ranges::equal(v.value()->bytes(), y));
  auto end = r.next();
  ASSERT_TRUE(end.has_value());
  EXPECT_FALSE(end.value().has_value());
}

namespace {

// A damaged container recovery mode steps over by its size: an unknown
// method, or a zlib stream that fails.
enum class damage { unknown_method, bad_zlib };

errc code_of(damage d) { return d == damage::unknown_method ? errc::unsupported_compression : errc::corrupt_container; }

struct good_container {
  std::uint64_t stream_start = 0;
  std::uint64_t file_offset = 0;
  bool mismatched = false;
};

// 2000 CAN messages (object i made from seed i + 1, 56 bytes, so it starts
// at stream offset 56 i); the objects at `flipped` claim flipped_osz. Before
// object cuts[k] a damaged container of kind damages[k] is inserted; the
// objects between the cuts go in stored containers of `piece` bytes, those
// whose number (counting good containers from 0) is in `mismatched` with a
// wrong length field. A damaged container adds no bytes to the stream.
struct segmented_file {
  std::vector<std::byte> file;
  std::vector<std::uint64_t> damaged_at;
  std::vector<good_container> containers;

  const good_container& holding(std::uint64_t stream_offset) const {
    const good_container* last = &containers.front();
    for (const auto& c : containers) {
      if (c.stream_start <= stream_offset) {
        last = &c;
      }
    }
    return *last;
  }
};

segmented_file segmented(const std::vector<std::size_t>& flipped, const std::vector<std::size_t>& cuts,
                         const std::vector<damage>& damages, std::size_t piece,
                         const std::vector<std::size_t>& mismatched = {}) {
  segmented_file f;
  blf_builder b;
  std::vector<std::byte> stream;
  for (std::uint32_t i = 0; i < 2000; ++i) {
    object_options o;
    if (std::find(flipped.begin(), flipped.end(), i) != flipped.end()) {
      o.object_size = flipped_osz;
    }
    append(stream, make_object(86, 56, i + 1, o));
  }
  std::vector<std::size_t> bounds{0};
  bounds.insert(bounds.end(), cuts.begin(), cuts.end());
  bounds.push_back(2000);
  for (std::size_t s = 0; s + 1 < bounds.size(); ++s) {
    if (s != 0) {
      container_options bad;
      if (damages[s - 1] == damage::unknown_method) {
        bad.method = 3;
        bad.data = std::vector<std::byte>(20, std::byte{0x33});
      } else {
        bad.method = 2;
        bad.declared_length = 100;
        bad.data = std::vector<std::byte>(40, std::byte{0x33});
      }
      f.damaged_at.push_back(b.container({}, bad));
    }
    const std::size_t end = 56 * bounds[s + 1];
    for (std::size_t at = 56 * bounds[s]; at < end; at += piece) {
      const std::size_t n = std::min(piece, end - at);
      container_options c;
      const bool wrong = std::find(mismatched.begin(), mismatched.end(), f.containers.size()) != mismatched.end();
      if (wrong) {
        c.declared_length = static_cast<std::uint32_t>(n + 1);
      }
      const std::uint64_t off = b.container(std::span<const std::byte>{stream.data() + at, n}, c);
      f.containers.push_back({at, off, wrong});
    }
  }
  f.file = b.bytes();
  return f;
}

// What recovery mode reads from a segmented file, worked out from its
// layout: each object in order, except that a damaged container is reported
// before the object after it and a flipped object is reported as a corrupt
// object at its own start. An error's object index is the number of objects
// handed out before it.
void expect_segmented(const blfx::test::read_outcome& out, const segmented_file& f,
                      const std::vector<std::size_t>& flipped, const std::vector<std::size_t>& cuts,
                      const std::vector<damage>& damages) {
  ASSERT_TRUE(out.ended);
  std::size_t e = 0;
  std::uint64_t delivered = 0;
  for (std::size_t i = 0; i < 2000; ++i) {
    SCOPED_TRACE(testing::Message() << "object " << i << " event " << e);
    const auto cut = std::find(cuts.begin(), cuts.end(), i);
    if (cut != cuts.end()) {
      const auto k = static_cast<std::size_t>(cut - cuts.begin());
      ASSERT_LT(e, out.events.size());
      const auto& ev = out.events[e++];
      ASSERT_TRUE(ev.is_error);
      EXPECT_EQ(ev.error.code, code_of(damages[k]));
      EXPECT_EQ(ev.error.file_offset, f.damaged_at[k]);
      EXPECT_EQ(ev.error.stream_offset, 56u * i);
      EXPECT_EQ(ev.error.object_index, delivered);
    }
    ASSERT_LT(e, out.events.size());
    const auto& ev = out.events[e++];
    if (std::find(flipped.begin(), flipped.end(), i) != flipped.end()) {
      ASSERT_TRUE(ev.is_error);
      EXPECT_EQ(ev.error.code, errc::corrupt_object);
      EXPECT_EQ(ev.error.stream_offset, 56u * i);
      EXPECT_EQ(ev.error.file_offset, f.holding(56u * i).file_offset);
      EXPECT_EQ(ev.error.object_index, delivered);
      continue;
    }
    ASSERT_FALSE(ev.is_error) << ev.error.message;
    EXPECT_EQ(ev.bytes, make_object(86, 56, static_cast<std::uint32_t>(i + 1)));
    EXPECT_EQ(ev.flags, f.holding(56u * i).mismatched ? object_flags::container_length_mismatch : object_flags::none);
    ++delivered;
  }
  EXPECT_EQ(e, out.events.size());
}

}  // namespace

// A wrong size that runs into a damaged container recovery mode steps over
// (docs/format-notes.md §5): the bytes taken for the object are searched
// from the byte after its start, as at the end of the stream, before the
// container error is reported. The probe: 2000 CAN messages in 56 KiB stored
// containers, object 10's size 56 + 0x100000, a container with an unknown
// method after the first 1000 objects. Only object 10 is lost; its size is
// reported as a corrupt object at stream offset 560, then the objects in its
// span, the container error, and the objects after it. The search looks at
// 55 positions after the damaged start and the next object's start, then,
// after the container error, at the next payload's first byte.
TEST(ObjectRecovery, FlippedOszIntoUnknownMethodContainer) {
  const std::vector<std::size_t> flipped{10};
  const std::vector<std::size_t> cuts{1000};
  const std::vector<damage> damages{damage::unknown_method};
  const auto f = segmented(flipped, cuts, damages, 56 * 1024);
  ASSERT_EQ(f.damaged_at, (std::vector<std::uint64_t>{144 + 32 + 56000}));
  const auto run = run_stream(f.file, recovering());
  EXPECT_EQ(run.out.objects(), 1999u);
  ASSERT_EQ(run.out.events.size(), 2001u);
  EXPECT_EQ(run.out.events[10].error.code, errc::corrupt_object);
  EXPECT_EQ(run.out.events[10].error.stream_offset, 560u);
  EXPECT_EQ(run.out.events[1000].error.code, errc::unsupported_compression);
  EXPECT_EQ(run.out.events[1000].error.object_index, 999u);
  expect_segmented(run.out, f, flipped, cuts, damages);
  EXPECT_EQ(run.positions, 56u + 1u);
  // The public reader gives the same.
  expect_segmented(read_all(f.file, recovering()), f, flipped, cuts, damages);
}

// The same with a container whose zlib stream fails.
TEST(ObjectRecovery, FlippedOszIntoCorruptContainer) {
  const std::vector<std::size_t> flipped{10};
  const std::vector<std::size_t> cuts{1000};
  const std::vector<damage> damages{damage::bad_zlib};
  const auto f = segmented(flipped, cuts, damages, 56 * 1024);
  const auto run = run_stream(f.file, recovering());
  EXPECT_EQ(run.out.objects(), 1999u);
  ASSERT_EQ(run.out.events.size(), 2001u);
  EXPECT_EQ(run.out.events[1000].error.code, errc::corrupt_container);
  expect_segmented(run.out, f, flipped, cuts, damages);
  EXPECT_EQ(run.positions, 56u + 1u);
}

namespace {

// Three wrong sizes: two run into damaged containers of both kinds, the
// third into the end of the stream. The stream lies in containers of 10000
// bytes, so each search runs over bytes taken from several containers; some
// have a wrong length field (inside the first two spans, and the one the
// first wrong size starts in), and the objects keep their own container's
// flag. Each span is searched once, in turn (56 positions each), and the
// first byte after each damaged container once.
struct three_cuts {
  std::vector<std::size_t> flipped{10, 710, 1405};
  std::vector<std::size_t> cuts{700, 1400};
  std::vector<damage> damages{damage::unknown_method, damage::bad_zlib};
  segmented_file f = segmented(flipped, cuts, damages, 10000, {0, 2, 5, 10});
};

}  // namespace

TEST(ObjectRecovery, SeveralFlippedOszIntoSeveralDamagedContainers) {
  const three_cuts t;
  ASSERT_TRUE(t.f.containers[2].mismatched && t.f.containers[2].stream_start > 560);
  const auto run = run_stream(t.f.file, recovering());
  EXPECT_EQ(run.out.objects(), 1997u);
  expect_segmented(run.out, t.f, t.flipped, t.cuts, t.damages);
  EXPECT_EQ(run.positions, 3u * 56u + 2u);
  // Strict mode stops at the first wrong size, which runs into the damaged
  // container: its error ends the read.
  const auto strict = read_all(t.f.file);
  ASSERT_TRUE(strict.ended);
  ASSERT_EQ(strict.events.size(), 11u);
  EXPECT_EQ(strict.events[10].error.code, errc::unsupported_compression);
}

// A second wrong size inside the bytes kept for the first: refused at its
// frame (it cannot fit in the bytes kept), searched there, and the read goes
// on in the same bytes.
TEST(ObjectRecovery, FlippedOszInsideTheBytesKeptForAnother) {
  const std::vector<std::size_t> flipped{10, 500};
  const std::vector<std::size_t> cuts{1000};
  const std::vector<damage> damages{damage::unknown_method};
  const auto f = segmented(flipped, cuts, damages, 56 * 1024);
  const auto run = run_stream(f.file, recovering());
  EXPECT_EQ(run.out.objects(), 1998u);
  expect_segmented(run.out, f, flipped, cuts, damages);
  EXPECT_EQ(run.positions, 2u * 56u + 1u);
}

// The three-cut file passed over with skip(), and with a peek() before each
// next(): the same errors at the same places.
TEST(ObjectRecovery, FlippedOszIntoDamagedContainersThroughSkipAndPeek) {
  const three_cuts t;
  {
    auto opened = blfx::reader::open(blfx::make_memory_source(t.f.file), recovering());
    ASSERT_TRUE(opened.has_value());
    auto& r = opened.value();
    std::vector<std::pair<errc, std::uint64_t>> errors;
    std::size_t skipped = 0;
    for (int calls = 0; calls < 3000; ++calls) {
      auto s = r.skip();
      if (!s) {
        errors.emplace_back(s.error().code, s.error().stream_offset);
        continue;
      }
      if (!s.value()) {
        break;
      }
      ++skipped;
    }
    EXPECT_EQ(skipped, 1997u);
    EXPECT_EQ(errors, (std::vector<std::pair<errc, std::uint64_t>>{{errc::corrupt_object, 560},
                                                                    {errc::unsupported_compression, 39200},
                                                                    {errc::corrupt_object, 39760},
                                                                    {errc::corrupt_container, 78400},
                                                                    {errc::corrupt_object, 78680}}));
    EXPECT_EQ(r.info().objects_read, 1997u);
  }
  {
    auto opened = blfx::reader::open(blfx::make_memory_source(t.f.file), recovering());
    ASSERT_TRUE(opened.has_value());
    auto& r = opened.value();
    blfx::test::read_outcome out;
    for (int calls = 0; calls < 3000; ++calls) {
      auto h = r.peek();
      if (!h) {
        out.events.push_back(blfx::test::read_event{true, h.error(), 0, object_flags::none, {}});
        continue;
      }
      if (blfx::test::record_next(r.next(), out)) {
        break;
      }
    }
    expect_segmented(out, t.f, t.flipped, t.cuts, t.damages);
  }
}

// The last object found in the bytes kept for a wrong size is handed out
// where it lies in them; its view stays valid through framed() and
// release(), until the next call drops those bytes.
TEST(ObjectRecovery, ViewIntoKeptBytesValidUntilNextCall) {
  const auto f = segmented({10}, {1000}, {damage::unknown_method}, 56 * 1024);
  auto source = blfx::make_memory_source(f.file);
  auto cr = blfx::detail::container_reader::open(*source, 144, source->size(), recovering());
  ASSERT_TRUE(cr.has_value());
  blfx::detail::object_stream s(std::move(cr).value(), recovering());
  std::size_t objects = 0;
  for (int calls = 0; calls < 1100 && objects < 999; ++calls) {
    auto fr = s.frame();
    if (!fr) {
      continue;
    }
    ASSERT_TRUE(fr.value());
    auto t = s.take();
    if (!t) {
      continue;  // object 10's wrong size
    }
    ++objects;
    if (objects == 999) {  // object 999, the last in the kept bytes
      const std::span<const std::byte> view = t.value();
      EXPECT_EQ(s.framed().stream_offset, 56u * 999);
      s.release();
      EXPECT_TRUE(std::ranges::equal(view, make_object(86, 56, 1000)));
      break;
    }
    s.release();
  }
  ASSERT_EQ(objects, 999u);
  auto next = s.frame();
  ASSERT_FALSE(next.has_value());
  EXPECT_EQ(next.error().code, errc::unsupported_compression);
}

// A peek at an object whose size is wrong, framed before the damaged
// container after it is known, with fewer than its 40 header bytes before
// that container: the peek meets the damage, keeps the bytes and searches
// them as a read would, so the 16-byte object in them is found and read
// next, then the container error, then the object after it.
TEST(ObjectRecovery, PeekAtObjectCutInItsHeaderByADamagedContainer) {
  object_options flipped;
  flipped.object_size = 1000;
  object_options bare;
  bare.header_size = 16;
  const auto y = make_object(300, 16, 3, bare);
  const auto d = can(4);
  std::vector<std::byte> stream;
  append(stream, can(1));
  append(stream, make_object(86, 20, 2, flipped));
  append(stream, y);
  blf_builder b;
  b.container(stream);
  container_options broken;
  broken.method = 3;
  const std::uint64_t at_bad = b.container(std::vector<std::byte>(20, std::byte{0x33}), broken);
  b.container(d);
  for (const bool peek_first : {true, false}) {
    SCOPED_TRACE(peek_first ? "peek" : "next");
    auto opened = blfx::reader::open(blfx::make_memory_source(b.bytes()), recovering());
    ASSERT_TRUE(opened.has_value());
    auto& r = opened.value();
    ASSERT_TRUE(r.next().value().has_value());
    if (peek_first) {
      auto h = r.peek();
      ASSERT_FALSE(h.has_value());
      EXPECT_EQ(h.error().code, errc::corrupt_object);
      EXPECT_EQ(h.error().stream_offset, 56u);
      EXPECT_EQ(h.error().object_index, 1u);
    } else {
      auto v = r.next();
      ASSERT_FALSE(v.has_value());
      EXPECT_EQ(v.error().code, errc::corrupt_object);
      EXPECT_EQ(v.error().stream_offset, 56u);
    }
    auto v = r.next();
    ASSERT_TRUE(v.has_value() && v.value().has_value());
    EXPECT_TRUE(std::ranges::equal(v.value()->bytes(), y));
    auto bad = r.next();
    ASSERT_FALSE(bad.has_value());
    EXPECT_EQ(bad.error().code, errc::unsupported_compression);
    EXPECT_EQ(bad.error().file_offset, at_bad);
    EXPECT_EQ(bad.error().stream_offset, 92u);
    EXPECT_EQ(bad.error().object_index, 2u);
    auto last = r.next();
    ASSERT_TRUE(last.has_value() && last.value().has_value());
    EXPECT_TRUE(std::ranges::equal(last.value()->bytes(), d));
    auto end = r.next();
    ASSERT_TRUE(end.has_value());
    EXPECT_FALSE(end.value().has_value());
  }
}

// The object signature (CAN_and_General §3.1.3; docs/format-notes.md §6
// step 2) at each place the stream checks it, with each of its 4 bytes
// damaged in turn and intact, the bytes in one payload or split across
// container payloads at every point: at the frame position, at the padding
// positions after an object (§7) and at a recovery search position (§5).
namespace {

// A CAN message whose signature has byte `damaged` replaced (-1: intact).
std::vector<std::byte> can_signed(std::uint32_t seed, int damaged) {
  object_options o;
  if (damaged >= 0) {
    o.signature[static_cast<std::size_t>(damaged)] = 'X';
  }
  return make_object(86, 56, seed, o);
}

// The file: `stream` in one container (cut < 0), or in two split at `cut`.
std::vector<std::byte> stream_file(const std::vector<std::byte>& stream, std::ptrdiff_t cut) {
  if (cut < 0) {
    return one_container(stream);
  }
  blf_builder b;
  b.split(stream, {static_cast<std::size_t>(cut)});
  return b.bytes();
}

}  // namespace

// At the frame position: the signature in one payload, wholly in the carry
// (cut 4 and 8 bytes into it), split 1+3, 2+2 and 3+1, and starting the
// next payload (cut 0).
TEST(ObjectSignature, AtTheFramePosition) {
  for (const int damaged : {-1, 0, 1, 2, 3}) {
    for (const std::ptrdiff_t cut : {-1, 0, 1, 2, 3, 4, 8}) {
      SCOPED_TRACE(::testing::Message() << "damaged " << damaged << " cut " << cut);
      const auto mid = can_signed(2, damaged);
      std::vector<std::byte> stream;
      append(stream, can(1));
      append(stream, mid);
      append(stream, can(3));
      const auto out = read_all(stream_file(stream, cut < 0 ? -1 : 56 + cut));
      ASSERT_TRUE(out.ended);
      if (damaged < 0) {
        ASSERT_EQ(out.events.size(), 3u);
        EXPECT_EQ(out.objects(), 3u);
        EXPECT_EQ(out.events[1].bytes, mid);
        EXPECT_EQ(out.events[2].bytes, can(3));
        continue;
      }
      ASSERT_EQ(out.events.size(), 2u);
      EXPECT_EQ(out.events[0].bytes, can(1));
      ASSERT_TRUE(out.events[1].is_error);
      EXPECT_EQ(out.events[1].error.code, errc::corrupt_object);
      EXPECT_EQ(out.events[1].error.stream_offset, 56u);
    }
  }
}

// At a frame position after a padded object's pad: type 71 at osz 69 has 1
// pad byte (docs/format-notes.md §7), so the next frame is at 70 (skip 1).
// An intact signature there is read; a damaged one is a corrupt object at
// stream offset 70, in one payload and with the payload cut at the pad, in
// the signature (2+2) and past it.
TEST(ObjectSignature, AtTheFramePositionAfterAPad) {
  const auto padded71 = make_object(71, 69, 1);
  for (const int damaged : {-1, 0, 1, 2, 3}) {
    for (const std::ptrdiff_t cut : {-1, 69, 70, 72, 78}) {
      SCOPED_TRACE(::testing::Message() << "damaged " << damaged << " cut " << cut);
      const auto mid = can_signed(2, damaged);
      std::vector<std::byte> stream;
      append(stream, padded71, 1);
      append(stream, mid);
      append(stream, can(3));
      const auto out = read_all(stream_file(stream, cut));
      ASSERT_TRUE(out.ended);
      ASSERT_FALSE(out.events.empty());
      EXPECT_EQ(out.events[0].bytes, padded71);
      EXPECT_EQ(out.events[0].flags, object_flags::none);
      if (damaged < 0) {
        ASSERT_EQ(out.events.size(), 3u);
        EXPECT_EQ(out.objects(), 3u);
        EXPECT_EQ(out.events[1].bytes, mid);
        EXPECT_EQ(out.events[2].bytes, can(3));
        continue;
      }
      ASSERT_EQ(out.events.size(), 2u);
      ASSERT_TRUE(out.events[1].is_error);
      EXPECT_EQ(out.events[1].error.code, errc::corrupt_object);
      EXPECT_EQ(out.events[1].error.stream_offset, 70u);
    }
  }
}

// At the padding positions: an unpadded object (type 300) followed by 1 to
// 3 zero bytes, then the next object. Read on from there (flagged) when its
// signature is intact; otherwise the frame at the pad (0 bytes on) meets the
// zero bytes. The payload is cut at the object's end (carry empty), inside
// the zero bytes (carry holding only zeros, the signature wholly in the next
// payload), inside the signature at each of its 3 points, and past it (the
// signature wholly in the carry).
TEST(ObjectSignature, AtThePaddingPositions) {
  const auto first = make_object(300, 49, 1);
  for (const std::size_t zeros : {1u, 2u, 3u}) {
    for (const int damaged : {-1, 0, 1, 2, 3}) {
      for (std::ptrdiff_t cut = -1; cut <= 6; ++cut) {
        SCOPED_TRACE(::testing::Message() << "zeros " << zeros << " damaged " << damaged << " cut " << cut);
        const auto mid = can_signed(2, damaged);
        std::vector<std::byte> stream;
        append(stream, first, zeros);
        append(stream, mid);
        append(stream, can(3));
        const auto out = read_all(stream_file(stream, cut < 0 ? -1 : 49 + cut));
        ASSERT_TRUE(out.ended);
        ASSERT_FALSE(out.events.empty());
        EXPECT_EQ(out.events[0].bytes, first);
        if (damaged < 0) {
          ASSERT_EQ(out.events.size(), 3u);
          EXPECT_EQ(out.objects(), 3u);
          EXPECT_EQ(out.events[0].flags, object_flags::padding_anomaly);
          EXPECT_EQ(out.events[1].bytes, mid);
          EXPECT_EQ(out.events[1].flags, object_flags::none);
          EXPECT_EQ(out.events[2].bytes, can(3));
          continue;
        }
        EXPECT_EQ(out.events[0].flags, object_flags::none);
        ASSERT_EQ(out.events.size(), 2u);
        ASSERT_TRUE(out.events[1].is_error);
        EXPECT_EQ(out.events[1].error.code, errc::corrupt_object);
        EXPECT_EQ(out.events[1].error.stream_offset, 49u);
      }
    }
  }
}

// At a recovery search position: after a damaged object, the search finds
// the next object when its signature is intact, else searches on to the one
// after it. The payload is cut at that object's start (carry empty), inside
// its signature at each of the 3 points, and past it (the signature wholly
// in the carry).
TEST(ObjectSignature, AtARecoverySearchPosition) {
  object_options bad;
  bad.signature = "LOBX";
  for (const int damaged : {-1, 0, 1, 2, 3}) {
    for (const std::ptrdiff_t cut : {-1, 0, 1, 2, 3, 4, 8}) {
      SCOPED_TRACE(::testing::Message() << "damaged " << damaged << " cut " << cut);
      const auto target = can_signed(3, damaged);
      const auto last = can(4);
      std::vector<std::byte> stream;
      append(stream, can(1));
      append(stream, make_object(86, 56, 2, bad));
      append(stream, target);
      append(stream, last);
      const auto run = run_stream(stream_file(stream, cut < 0 ? -1 : 112 + cut), recovering(), 100);
      ASSERT_TRUE(run.out.ended);
      ASSERT_GE(run.out.events.size(), 3u);
      EXPECT_EQ(run.out.events[0].bytes, can(1));
      ASSERT_TRUE(run.out.events[1].is_error);
      EXPECT_EQ(run.out.events[1].error.code, errc::corrupt_object);
      EXPECT_EQ(run.out.events[1].error.stream_offset, 56u);
      if (damaged < 0) {
        ASSERT_EQ(run.out.events.size(), 4u);
        EXPECT_EQ(run.out.events[2].bytes, target);
        EXPECT_EQ(run.out.events[3].bytes, last);
        EXPECT_EQ(run.positions, 56u);  // positions 57 to 112
        continue;
      }
      ASSERT_EQ(run.out.events.size(), 3u);
      EXPECT_EQ(run.out.events[2].bytes, last);
      EXPECT_EQ(run.positions, 112u);  // positions 57 to 168
    }
  }
}
