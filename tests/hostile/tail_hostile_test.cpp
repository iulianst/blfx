// Hostile closing tails (docs/format-notes.md §15): the header's 0x48, 0x50
// and 0x54 are a claim, checked in a fixed order before use. Each case
// asserts the status and check offset of the first check that fails
// (blfx/file_info.hpp, tail_status), worked by hand from the standard file
// of tests/support/tail_file.hpp, and that no data object is lost: a claim
// that fails leaves the whole file to next(). Public API only.
#include "blf_builder.hpp"
#include "failing_sink.hpp"
#include "tail_file.hpp"

#include <blfx/error.hpp>
#include <blfx/file_info.hpp>
#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace {

using blfx::errc;
using blfx::reader;
using blfx::reader_options;
using blfx::tail_status;
using blfx::test::container_options;
using blfx::test::make_object;
using blfx::test::tail_file;
using blfx::test::tail_file_options;

constexpr std::uint64_t tail_at = 488;   // the standard file's tail container
constexpr std::uint64_t final_at = 636;  // its final container
constexpr std::uint64_t data_b = 344;    // its second data container

std::vector<std::byte> bytes_of(std::span<const std::byte> s) { return {s.begin(), s.end()}; }

struct outcome {
  tail_status status = tail_status::none;
  std::uint64_t offset = 0;
  std::vector<std::vector<std::byte>> objects;  // next()'s objects until the end or an error
  std::optional<errc> error;                    // the error that ended next(), if any
};

// `decide` first: the claim decided before the first read (check_tail()),
// and the status and offset taken then; else both after the read.
outcome read_once(const std::vector<std::byte>& file, const reader_options& o, bool decide) {
  outcome out;
  auto r = reader::open(blfx::make_memory_source(file), o);
  EXPECT_TRUE(r.has_value()) << (r.has_value() ? "" : r.error().message);
  if (!r.has_value()) {
    return out;
  }
  const auto note_status = [&] {
    out.status = r.value().info().tail;
    out.offset = r.value().info().tail_check_offset;
  };
  if (decide) {
    EXPECT_TRUE(r.value().check_tail().has_value());
    note_status();
  }
  for (;;) {
    auto v = r.value().next();
    if (!v.has_value()) {
      out.error = v.error().code;
      break;
    }
    if (!v.value().has_value()) {
      break;
    }
    out.objects.push_back(bytes_of(v.value()->bytes()));
  }
  if (!decide) {
    note_status();
  }
  return out;
}

// What the checks say of the file, and its objects. A read that finds out
// about the claim on its way gives the same objects and error.
outcome read(const std::vector<std::byte>& file, reader_options o = {}) {
  const outcome decided = read_once(file, o, true);
  const outcome found = read_once(file, o, false);
  EXPECT_EQ(found.objects, decided.objects);
  EXPECT_EQ(found.error, decided.error);
  return decided;
}

// The objects a reader of the whole file returns: data, the tail's type-115
// objects, the attribute objects.
std::vector<std::vector<std::byte>> everything(const tail_file& f) {
  auto all = f.data;
  all.insert(all.end(), f.tail.begin(), f.tail.end());
  all.insert(all.end(), f.attributes.begin(), f.attributes.end());
  return all;
}

std::vector<std::byte> patched(const tail_file& f, std::uint64_t at, std::uint64_t v, int width) {
  blfx::test::blf_builder b = f.builder;
  if (width == 8) {
    b.put_u64(at, v);
  } else {
    b.put_u32(at, static_cast<std::uint32_t>(v));
  }
  return b.bytes();
}

}  // namespace

// 0x48 at the first data container (144): the walk lands at once, but that
// container takes 200 bytes, not 0x50 = 148.
TEST(TailHostile, TailOffsetAtFirstContainer) {
  const tail_file f;
  const auto o = read(patched(f, 0x48, 144, 8));
  EXPECT_EQ(o.status, tail_status::bad_tail_container);
  EXPECT_EQ(o.offset, 144u);
  EXPECT_FALSE(o.error);
  EXPECT_EQ(o.objects, everything(f));
}

// 0x48 inside data container B (344 + 20): the walk steps from 344 to 488.
TEST(TailHostile, TailOffsetMidContainerNotABoundary) {
  const tail_file f;
  const auto o = read(patched(f, 0x48, 364, 8));
  EXPECT_EQ(o.status, tail_status::not_a_boundary);
  EXPECT_EQ(o.offset, data_b);
  EXPECT_EQ(o.objects, everything(f));
}

// 0x48 past the end of the file (1000 > 788).
TEST(TailHostile, TailOffsetBeyondFileEnd) {
  const tail_file f;
  const auto o = read(patched(f, 0x48, 1000, 8));
  EXPECT_EQ(o.status, tail_status::offset_out_of_range);
  EXPECT_EQ(o.offset, 1000u);
  EXPECT_EQ(o.objects, everything(f));
}

// 0x48 below the header length (100 < 144).
TEST(TailHostile, TailOffsetBelowHeaderLength) {
  const tail_file f;
  const auto o = read(patched(f, 0x48, 100, 8));
  EXPECT_EQ(o.status, tail_status::offset_out_of_range);
  EXPECT_EQ(o.offset, 100u);
  EXPECT_EQ(o.objects, everything(f));
}

// 0x48 at data container B (344): it takes 144 bytes, not 148.
TEST(TailHostile, TailOffsetAtSecondDataContainer) {
  const tail_file f;
  const auto o = read(patched(f, 0x48, data_b, 8));
  EXPECT_EQ(o.status, tail_status::bad_tail_container);
  EXPECT_EQ(o.offset, data_b);
  EXPECT_EQ(o.objects, everything(f));
}

// Version field 4010599, one below the threshold: 0x48 is not used.
TEST(TailHostile, VersionFieldBelowThreshold) {
  const tail_file f;
  const auto o = read(patched(f, 0x08, 4010599, 4));
  EXPECT_EQ(o.status, tail_status::version_too_old);
  EXPECT_EQ(o.offset, 8u);
  EXPECT_EQ(o.objects, everything(f));
  // 4010600 itself is enough.
  const auto ok = read(patched(f, 0x08, 4010600, 4));
  EXPECT_EQ(ok.status, tail_status::valid);
  EXPECT_EQ(ok.objects, f.data);
}

// The tail and final containers cut off, the header unchanged: 0x48 = 488
// is the file's end and 0x48 + 0x50 = 636 lies past it.
TEST(TailHostile, TailRemovedHeaderUnchanged) {
  const tail_file f;
  const std::vector<std::byte> cut(f.bytes().begin(), f.bytes().begin() + static_cast<std::ptrdiff_t>(tail_at));
  const auto o = read(cut);
  EXPECT_EQ(o.status, tail_status::offset_out_of_range);
  EXPECT_EQ(o.offset, tail_at);
  EXPECT_FALSE(o.error);
  EXPECT_EQ(o.objects, f.data);
}

// The same with 0x48..0x57 zeroed: no tail is claimed.
TEST(TailHostile, TailRemovedHeaderZeroed) {
  const tail_file f;
  blfx::test::blf_builder b = f.builder;
  b.set_tail_pointers(0, 0, 0);
  std::vector<std::byte> cut = b.bytes();
  cut.resize(tail_at);
  const auto o = read(cut);
  EXPECT_EQ(o.status, tail_status::none);
  EXPECT_EQ(o.offset, 0u);
  EXPECT_EQ(o.objects, f.data);
}

// Data container B's type changed to 11: the walk meets a damaged header at
// 344. The strict read returns container A's objects, then refuses B.
TEST(TailHostile, DamagedContainerHeaderBeforeTailOffset) {
  const tail_file f;
  const auto file = patched(f, data_b + 12, 11, 4);
  const auto o = read(file);
  EXPECT_EQ(o.status, tail_status::walk_failed);
  EXPECT_EQ(o.offset, data_b);
  const std::vector<std::vector<std::byte>> first_three(f.data.begin(), f.data.begin() + 3);
  EXPECT_EQ(o.objects, first_three);
  EXPECT_EQ(o.error, errc::corrupt_container);
  // The walk is strict in recovery mode too.
  reader_options rec;
  rec.recovery = blfx::recovery_mode::recover;
  EXPECT_EQ(read(file, rec).status, tail_status::walk_failed);
}

// 0x48 + 0x50 beyond 64 bits: 0x48 = 2^64 - 16 and 0x50 = 32 would wrap to
// 16, inside the file. Out of range, never wrapped.
TEST(TailHostile, TailOffsetPlusLengthOverflows) {
  const tail_file f;
  blfx::test::blf_builder b = f.builder;
  b.set_tail_pointers(~std::uint64_t{0} - 15, 32, 0);
  const auto o = read(b.bytes());
  EXPECT_EQ(o.status, tail_status::offset_out_of_range);
  EXPECT_EQ(o.offset, ~std::uint64_t{0} - 15);
  EXPECT_EQ(o.objects, everything(f));
}

// 0x50 = 16, below a container's 32 bytes (and 0x48 + 0x50 + 0x54 is no
// longer the file's size; the tail container check comes first).
TEST(TailHostile, TailLengthBelow32) {
  const tail_file f;
  const auto o = read(patched(f, 0x50, 16, 4));
  EXPECT_EQ(o.status, tail_status::bad_tail_container);
  EXPECT_EQ(o.offset, tail_at);
  EXPECT_EQ(o.objects, everything(f));
}

// A tail container holding a type-1 object (a CAN message, 48 bytes).
TEST(TailHostile, TailContainerHoldsOtherType) {
  tail_file_options to;
  to.tail_payload = make_object(1, 48, 3);
  const tail_file f(to);
  const auto o = read(f.bytes());
  EXPECT_EQ(o.status, tail_status::bad_tail_container);
  EXPECT_EQ(o.offset, tail_at);
  auto all = f.data;
  all.push_back(*to.tail_payload);
  all.insert(all.end(), f.attributes.begin(), f.attributes.end());
  EXPECT_EQ(o.objects, all);
}

// A tail container holding a type-115 object and then a type-65 one.
TEST(TailHostile, TailContainerTypeAfterIndex) {
  const tail_file plain;
  std::vector<std::byte> payload = plain.tail[0];
  const auto other = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string_view(u"A\0B\0", 4)));
  payload.insert(payload.end(), other.begin(), other.end());  // osz 56: no pad
  tail_file_options to;
  to.tail_payload = payload;
  const tail_file f(to);
  const auto o = read(f.bytes());
  EXPECT_EQ(o.status, tail_status::bad_tail_container);
  EXPECT_EQ(o.offset, tail_at);
}

// A tail container whose object runs past its payload (a cut object).
TEST(TailHostile, TailContainerObjectCut) {
  const tail_file plain;
  std::vector<std::byte> payload = plain.tail[0];
  payload.resize(40);
  tail_file_options to;
  to.tail_payload = payload;
  const tail_file f(to);
  const auto o = read(f.bytes());
  EXPECT_EQ(o.status, tail_status::bad_tail_container);
  EXPECT_EQ(o.offset, tail_at);
}

// A stored tail container above a lowered payload cap (one type-115 object
// of 2048 bytes, cap 1024): refused under the cap. The whole file is then
// read; the strict read refuses the same container when it reaches it.
TEST(TailHostile, TailStoredPayloadAboveCap) {
  tail_file_options to;
  to.tail_payload = make_object(115, 2048, 5);
  const tail_file f(to);
  reader_options ro;
  ro.max_container_payload = 1024;
  const auto o = read(f.bytes(), ro);
  EXPECT_EQ(o.status, tail_status::bad_tail_container);
  EXPECT_EQ(o.offset, tail_at);
  EXPECT_EQ(o.objects, f.data);
  EXPECT_EQ(o.error, errc::corrupt_container);
  // The default cap reads the same tail.
  const auto ok = read(f.bytes());
  EXPECT_EQ(ok.status, tail_status::valid);
  EXPECT_EQ(ok.objects, f.data);
}

// A compressed tail container whose stream inflates to more than its
// declared length (116 bytes of objects, declared 100).
TEST(TailHostile, TailZlibInflatesPastDeclaredLength) {
  tail_file_options to;
  to.tail_container.level = 6;
  to.tail_container.declared_length = 100;
  const tail_file f(to);
  const auto o = read(f.bytes());
  EXPECT_EQ(o.status, tail_status::bad_tail_container);
  EXPECT_EQ(o.offset, tail_at);
  EXPECT_EQ(o.objects, f.data);
  EXPECT_EQ(o.error, errc::corrupt_container);
}

// A compressed tail container read correctly (level 6): valid.
TEST(TailHostile, TailZlibContainerValid) {
  tail_file_options to;
  to.tail_container.level = 6;
  to.final_container.level = 6;
  const tail_file f(to);
  const auto o = read(f.bytes());
  EXPECT_EQ(o.status, tail_status::valid);
  EXPECT_EQ(o.objects, f.data);
}

// 0x54 four bytes too long: 488 + 148 + 156 = 792, not 788, and 0x48 +
// 0x50 = 636 is not the file's end either.
TEST(TailHostile, SizesMatchNeitherCase) {
  const tail_file f;
  const auto o = read(patched(f, 0x54, 156, 4));
  EXPECT_EQ(o.status, tail_status::size_mismatch);
  EXPECT_EQ(o.offset, final_at);
  EXPECT_EQ(o.objects, everything(f));
}

// 0x54 = 0 while the final container is there: 488 + 148 + 0 = 636, not
// 788 (and 0x54 = 0 is never the missing case).
TEST(TailHostile, FinalLengthZeroWithFinalContainer) {
  const tail_file f;
  const auto o = read(patched(f, 0x54, 0, 4));
  EXPECT_EQ(o.status, tail_status::size_mismatch);
  EXPECT_EQ(o.offset, final_at);
  EXPECT_EQ(o.objects, everything(f));
}

// A final container followed by 4 more bytes, 0x54 = 156 to match the
// file's size: the container takes 152 bytes, not 156.
TEST(TailHostile, FinalContainerLengthMismatch) {
  const tail_file f;
  blfx::test::blf_builder b = f.builder;
  b.zeros(4);
  b.put_u32(0x54, 156);
  const auto o = read(b.bytes());
  EXPECT_EQ(o.status, tail_status::bad_final_container);
  EXPECT_EQ(o.offset, final_at);
  EXPECT_EQ(o.objects, everything(f));
}

// A final container holding a type-1 object.
TEST(TailHostile, FinalContainerHoldsOtherType) {
  tail_file_options to;
  to.final_payload = make_object(1, 48, 4);
  const tail_file f(to);
  const auto o = read(f.bytes());
  EXPECT_EQ(o.status, tail_status::bad_final_container);
  EXPECT_EQ(o.offset, final_at);
  auto all = f.data;
  all.insert(all.end(), f.tail.begin(), f.tail.end());
  all.push_back(*to.final_payload);
  EXPECT_EQ(o.objects, all);
}

// The order of the checks, on files that fail two of them: the first in
// the order is reported.
TEST(TailHostile, OrderVersionBeforeRange) {
  const tail_file f;
  blfx::test::blf_builder b = f.builder;
  b.put_u32(0x08, 4010599);
  b.put_u64(0x48, 1000);
  const auto o = read(b.bytes());
  EXPECT_EQ(o.status, tail_status::version_too_old);
  EXPECT_EQ(o.offset, 8u);
}

TEST(TailHostile, OrderRangeBeforeWalk) {
  const tail_file f;
  blfx::test::blf_builder b = f.builder;
  b.put_u32(data_b + 12, 11);  // the walk would fail at 344
  b.put_u64(0x48, 1000);
  const auto o = read(b.bytes());
  EXPECT_EQ(o.status, tail_status::offset_out_of_range);
  EXPECT_EQ(o.offset, 1000u);
}

// 0x48 inside container B and 0x50 = 16: the walk's failure comes before
// the tail length's.
TEST(TailHostile, OrderWalkBeforeTailLength) {
  const tail_file f;
  blfx::test::blf_builder b = f.builder;
  b.put_u64(0x48, 364);
  b.put_u32(0x50, 16);
  const auto o = read(b.bytes());
  EXPECT_EQ(o.status, tail_status::not_a_boundary);
  EXPECT_EQ(o.offset, data_b);
}

// A tail container of another type and 0x54 wrong: the tail container's
// failure comes before the sizes'.
TEST(TailHostile, OrderTailContainerBeforeSizes) {
  tail_file_options to;
  to.tail_payload = make_object(1, 48, 3);
  const tail_file f(to);
  blfx::test::blf_builder b = f.builder;
  b.put_u32(0x54, 7);
  const auto o = read(b.bytes());
  EXPECT_EQ(o.status, tail_status::bad_tail_container);
  EXPECT_EQ(o.offset, tail_at);
}

// A final container of another type and 0x54 four bytes too long: the
// sizes' failure comes before the final container's.
TEST(TailHostile, OrderSizesBeforeFinalContainer) {
  tail_file_options to;
  to.final_payload = make_object(1, 48, 4);
  const tail_file f(to);
  blfx::test::blf_builder b = f.builder;
  b.put_u32(0x54, 84);  // the container takes 80
  const auto o = read(b.bytes());
  EXPECT_EQ(o.status, tail_status::size_mismatch);
  EXPECT_EQ(o.offset, final_at);
}

// 0x48 inside the pad after a container: a data container of osz 147 (one
// type-115 object of 115 bytes, unpadded inside; 3 pad bytes after the
// container), 0x48 at its end, before the pad. The walk takes the pad, as the scan does, and steps
// past 0x48.
TEST(TailHostile, TailOffsetInsidePadNotABoundary) {
  blfx::test::blf_builder b;
  const auto a = make_object(86, 56, 1);
  const auto odd = make_object(115, 115, 2);
  b.container(a);                                   // 144: osz 88, ends 232
  const std::uint64_t at_b = b.container(odd);      // 232: osz 147, 3 pad bytes, ends 382
  const auto t = make_object(115, 56, 7);
  const std::uint64_t at_t = b.add_tail_container(t);  // 382: osz 88
  b.set_tail_pointers();
  ASSERT_EQ(at_b, 232u);
  ASSERT_EQ(at_t, 382u);
  // 0x48 at 379, the end of B's object size; 0x50 still 88 (379 + 88 lies
  // inside the 470-byte file).
  b.put_u64(0x48, 379);
  const auto o = read(b.bytes());
  EXPECT_EQ(o.status, tail_status::not_a_boundary);
  EXPECT_EQ(o.offset, 232u);
  ASSERT_EQ(o.objects.size(), 3u);  // a, the odd one, the tail's object
}

// The last data container's pad missing before the tail container (a
// writer that wrote the tail without it): the walk lands on 0x48 by the
// scan's missing-pad rule, and the data region ends cleanly there.
TEST(TailHostile, MissingPadBeforeTailStillLands) {
  blfx::test::blf_builder b;
  const auto odd = make_object(115, 115, 2);
  container_options no_pad;
  no_pad.pad = 0;
  b.container(odd, no_pad);  // 144: osz 147, ends 291, no pad
  const auto t = make_object(115, 56, 7);
  ASSERT_EQ(b.add_tail_container(t), 291u);
  b.set_tail_pointers();
  const auto o = read(b.bytes());
  EXPECT_EQ(o.status, tail_status::valid);
  EXPECT_EQ(o.offset, 291u);
  EXPECT_FALSE(o.error);
  ASSERT_EQ(o.objects.size(), 1u);
  EXPECT_EQ(o.objects[0], odd);
}

// A walk that meets fewer than 16 bytes, all zero, before 0x48: not a
// container header.
TEST(TailHostile, ZeroBytesBeforeTailOffsetWalkFailed) {
  blfx::test::blf_builder b;
  b.container(make_object(86, 56, 1));  // 144: osz 88, ends 232
  b.zeros(8);                           // 232..240
  const auto t = make_object(115, 56, 7);
  ASSERT_EQ(b.add_tail_container(t), 240u);
  b.set_tail_pointers();
  const auto o = read(b.bytes());
  EXPECT_EQ(o.status, tail_status::walk_failed);
  EXPECT_EQ(o.offset, 232u);
}

// Comment attribute text without its terminators ("ABCD" in UTF-16): kept
// as malformed, its raw bytes in `name`; the tail is still valid.
TEST(TailHostile, AttributeWithoutTerminators) {
  const auto text = blfx::test::utf16_bytes(u"ABCD");
  tail_file_options to;
  to.final_payload = blfx::test::attribute_object(text);  // osz 56
  const tail_file f(to);
  auto r = reader::open(blfx::make_memory_source(f.bytes()));
  ASSERT_TRUE(r.has_value());
  EXPECT_EQ(r.value().info().tail, tail_status::valid);
  const auto attrs = r.value().tail().comment_attributes();
  ASSERT_EQ(attrs.size(), 1u);
  EXPECT_TRUE(attrs[0].malformed);
  EXPECT_EQ(attrs[0].width, 0);
  EXPECT_EQ(attrs[0].name, text);
  EXPECT_TRUE(attrs[0].value.empty());
  EXPECT_EQ(attrs[0].name_utf8(), "");
  EXPECT_EQ(attrs[0].value_utf16(), u"");
}

// One terminator only ("AB\0" in UTF-16), and three: malformed.
TEST(TailHostile, AttributeTerminatorCountWrong) {
  for (const auto& text : {blfx::test::utf16_bytes(std::u16string_view(u"AB\0", 3)),
                           blfx::test::utf16_bytes(std::u16string_view(u"A\0B\0C\0", 6))}) {
    tail_file_options to;
    to.final_payload = blfx::test::attribute_object(text);
    to.final_payload->resize(to.final_payload->size() + to.final_payload->size() % 4);  // the pad
    const tail_file f(to);
    auto r = reader::open(blfx::make_memory_source(f.bytes()));
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r.value().info().tail, tail_status::valid);
    const auto attrs = r.value().tail().comment_attributes();
    ASSERT_EQ(attrs.size(), 1u);
    EXPECT_TRUE(attrs[0].malformed);
    EXPECT_EQ(attrs[0].name, text);
  }
}

// A text length of 100 in an attribute object that holds 12 text bytes:
// malformed, the 12 bytes kept; nothing is read past the object.
TEST(TailHostile, AttributeTextLongerThanObject) {
  const auto text = blfx::test::utf16_bytes(std::u16string_view(u"N1\0X1\0", 6));
  tail_file_options to;
  to.final_payload = blfx::test::attribute_object(text, 100);  // osz 60
  const tail_file f(to);
  auto r = reader::open(blfx::make_memory_source(f.bytes()));
  ASSERT_TRUE(r.has_value());
  EXPECT_EQ(r.value().info().tail, tail_status::valid);
  const auto attrs = r.value().tail().comment_attributes();
  ASSERT_EQ(attrs.size(), 1u);
  EXPECT_TRUE(attrs[0].malformed);
  EXPECT_EQ(attrs[0].name, text);
  EXPECT_TRUE(attrs[0].value.empty());
  // 0xFFFFFFFF: the same, no wrap.
  tail_file_options big;
  big.final_payload = blfx::test::attribute_object(text, 0xFFFFFFFFu);
  const tail_file g(big);
  auto s = reader::open(blfx::make_memory_source(g.bytes()));
  ASSERT_TRUE(s.has_value());
  ASSERT_EQ(s.value().tail().comment_attributes().size(), 1u);
  EXPECT_TRUE(s.value().tail().comment_attributes()[0].malformed);
  EXPECT_EQ(s.value().tail().comment_attributes()[0].name, text);
}

// An attribute object too short for its text (osz 44: the text length
// field and nothing after it; osz 40: not even that): malformed, empty.
TEST(TailHostile, AttributeObjectShorterThanText) {
  for (const std::uint32_t size : {40u, 44u, 47u}) {
    blfx::test::object_options oo;
    oo.flags = 0;
    tail_file_options to;
    to.final_payload = make_object(65, size, 6, oo);
    to.final_payload->resize(size + size % 4);
    const tail_file f(to);
    auto r = reader::open(blfx::make_memory_source(f.bytes()));
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r.value().info().tail, tail_status::valid) << size;
    const auto attrs = r.value().tail().comment_attributes();
    ASSERT_EQ(attrs.size(), 1u) << size;
    EXPECT_TRUE(attrs[0].malformed) << size;
    EXPECT_TRUE(attrs[0].name.empty()) << size;
  }
}

// A tail container of 32 type-115 objects of 16 bytes (512 payload bytes)
// under a payload cap of 1024: the copies with their bookkeeping exceed
// the cap, so the tail is refused and the whole file read. The standard
// tail fits the same cap.
TEST(TailHostile, TailCopiesAboveCap) {
  std::vector<std::byte> payload;
  std::vector<std::vector<std::byte>> tiny;
  for (std::uint32_t i = 0; i < 32; ++i) {
    tiny.push_back(make_object(115, 16, i));
    blfx::test::append(payload, tiny.back());
  }
  tail_file_options to;
  to.tail_payload = payload;
  const tail_file f(to);
  reader_options ro;
  ro.max_container_payload = 1024;
  const auto o = read(f.bytes(), ro);
  EXPECT_EQ(o.status, tail_status::bad_tail_container);
  EXPECT_EQ(o.offset, tail_at);
  auto all = f.data;
  all.insert(all.end(), tiny.begin(), tiny.end());
  all.insert(all.end(), f.attributes.begin(), f.attributes.end());
  EXPECT_EQ(o.objects, all);
  const tail_file plain;
  EXPECT_EQ(read(plain.bytes(), ro).status, tail_status::valid);
}

// A tail claim that splits a data object. The last data container ends with
// the first bytes of object D, and the tail container's payload is D's
// remaining bytes, which happen to form one whole type-115 object; the
// final container holds two comment attributes. Every check of the claim
// passes at open (valid), but reading the data region meets D cut at 0x48:
// the claim has proved false. The reader then reads on to the file's end as
// a read of the whole file does (D whole, then the attribute objects), and
// reports not_a_boundary at 0x48 with an empty tail(). Layouts:
// - head_32: D is 88 bytes, its first 32 in data container B; T (56 bytes,
//   type 115) is D's bytes from +32.
// - head_12: fewer than 16 bytes of D before 0x48: D's first 12 bytes, its
//   type field "LOBJ" (0x4A424F4C), so that D's bytes from +12 are T; D is
//   12 + 56 bytes.
// - after_zeros: data container B ends with object X (type 86, 56 bytes, no
//   inner pad), two zero bytes, then D's first 4 bytes "LOBJ"; D is "LOBJ"
//   followed by T, a type-115 object of 65564 bytes, so that D's header
//   size, version, size and type fields are T's first 16 bytes (D's size
//   field reads T's header size 32 and version 1: 0x00010020 = 65568 =
//   4 + 65564). A read of the whole file takes the two zero bytes as a
//   missing pad (padding_anomaly on X, format-notes §7) and reads D.
namespace {

enum class split_layout { head_32, head_12, after_zeros };

struct split_file {
  std::vector<std::byte> bytes;
  std::vector<std::vector<std::byte>> expected;  // every object a whole-file read returns, in order
  std::uint64_t tail_offset = 0;
};

// `damaged`: a 24-byte object whose signature is "XOBJ" lies between the
// last whole data object and D, so that recovery mode reaches D by its
// search (format-notes §5); `junk`: that many bytes 0x11 lie there instead;
// `oversized`: a type-86 object of 56 bytes whose size field reads 456
// lies there, running past 0x48 and past the file's end, and D's first
// bytes are in a container of their own. None is in
// `expected`. `final_mismatch`: the final container (stored) declares 4
// bytes more than it holds, so its objects carry container_length_mismatch.
// `head_split` (with `oversized`): D's first bytes are split in half
// between the container before (which declares 4 bytes more than it holds,
// so that D, starting there, carries container_length_mismatch) and one of
// their own.
split_file make_split(split_layout layout, bool damaged = false, std::size_t junk = 0, bool oversized = false,
                      bool final_mismatch = false, bool head_split = false) {
  split_file s;
  blfx::test::blf_builder b;
  std::vector<std::vector<std::byte>> data;
  for (std::uint32_t i = 0; i < 3; ++i) {
    data.push_back(make_object(86, 56, i + 1));
  }
  blfx::test::object_options tv;
  tv.object_version = 0;
  std::vector<std::byte> t;
  std::vector<std::byte> d;
  std::size_t head = 0;
  std::size_t zeros = 0;
  switch (layout) {
    case split_layout::head_32:
      t = make_object(115, 56, 7, tv);
      d = make_object(200, 32 + 56, 4);
      head = 32;
      break;
    case split_layout::head_12:
      t = make_object(115, 56, 7, tv);
      d = make_object(0x4A424F4Cu, 12 + 56, 4);
      head = 12;
      break;
    case split_layout::after_zeros:
      t = make_object(115, 65564, 7, tv);
      d = make_object(65564, 4 + 65564, 4);
      head = 4;
      zeros = 2;
      break;
  }
  std::copy(t.begin(), t.end(), d.begin() + static_cast<std::ptrdiff_t>(head));
  std::vector<std::byte> a;
  blfx::test::append(a, data[0]);
  blfx::test::append(a, data[1]);
  std::vector<std::byte> last;
  blfx::test::append(last, data[2], zeros);
  if (damaged) {
    blfx::test::object_options bad;
    bad.signature = "XOBJ";
    blfx::test::append(last, make_object(86, 24, 9, bad));
  }
  last.insert(last.end(), junk, std::byte{0x11});
  if (oversized) {
    blfx::test::object_options big;
    big.object_size = 456;
    blfx::test::append(last, make_object(86, 56, 9, big));
  }
  last.insert(last.end(), d.begin(), d.begin() + static_cast<std::ptrdiff_t>(head));
  b.container(a);
  if (oversized) {
    // D's first bytes in a container of their own: the oversized object is
    // framed before the data region's end is known, so it is read, and its
    // bytes up to 0x48 are searched as a replay.
    const std::span<const std::byte> all(last);
    const std::size_t own = head_split ? head / 2 : head;
    container_options before;
    if (head_split) {
      before.declared_length = static_cast<std::uint32_t>(last.size() - own + 4);
    }
    b.container(all.first(last.size() - own), before);
    b.container(all.subspan(last.size() - own));
  } else {
    b.container(last);
  }
  s.tail_offset = b.add_tail_container(t);
  const auto a1 = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string_view(u"N1\0X1\0", 6)));
  const auto a2 = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string_view(u"AB\0C\0", 5)));
  std::vector<std::byte> fp;
  blfx::test::append(fp, a1);     // osz 60: no pad
  blfx::test::append(fp, a2, 2);  // osz 58: 2 pad bytes
  container_options fo;
  if (final_mismatch) {
    fo.declared_length = static_cast<std::uint32_t>(fp.size() + 4);
  }
  b.add_final_container(fp, fo);
  b.set_tail_pointers();
  s.bytes = b.bytes();
  s.expected = data;
  s.expected.push_back(d);
  s.expected.push_back(a1);
  s.expected.push_back(a2);
  return s;
}

// The objects and their anomalies, read to the end.
struct full_read {
  std::vector<std::vector<std::byte>> objects;
  std::vector<blfx::object_flags> flags;
  std::optional<errc> error;
};

full_read read_to_end(reader& r) {
  full_read out;
  for (;;) {
    auto v = r.next();
    if (!v.has_value()) {
      out.error = v.error().code;
      return out;
    }
    if (!v.value().has_value()) {
      return out;
    }
    out.objects.push_back(bytes_of(v.value()->bytes()));
    out.flags.push_back(v.value()->anomalies());
  }
}

reader open_split(const std::vector<std::byte>& file, reader_options o) {
  auto r = reader::open(blfx::make_memory_source(file), o);
  EXPECT_TRUE(r.has_value()) << (r.has_value() ? "" : r.error().message);
  return std::move(r).value();
}

}  // namespace

TEST(TailHostile, ClaimSplittingDataObjectKeepsItWhole) {
  for (const split_layout layout : {split_layout::head_32, split_layout::head_12, split_layout::after_zeros}) {
    const split_file s = make_split(layout);
    // The same file with 0x48..0x57 zeroed: no claim, the whole file read.
    std::vector<std::byte> unclaimed = s.bytes;
    std::fill(unclaimed.begin() + 0x48, unclaimed.begin() + 0x58, std::byte{0});
    for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
      for (const bool with_tail : {false, true}) {
        SCOPED_TRACE(::testing::Message() << "layout " << static_cast<int>(layout) << " mode "
                                          << static_cast<int>(mode) << " return_tail_objects " << with_tail);
        reader_options o;
        o.recovery = mode;
        o.return_tail_objects = with_tail;
        reader whole = open_split(unclaimed, o);
        EXPECT_EQ(whole.info().tail, tail_status::none);
        const full_read want = read_to_end(whole);
        EXPECT_FALSE(want.error);
        EXPECT_EQ(want.objects, s.expected);

        reader r = open_split(s.bytes, o);
        EXPECT_EQ(r.info().tail, tail_status::valid);
        EXPECT_EQ(r.info().tail_check_offset, s.tail_offset);
        const auto held = r.tail().objects();  // taken while the claim stands
        ASSERT_EQ(held.size(), 1u);
        const full_read got = read_to_end(r);
        EXPECT_FALSE(got.error);
        EXPECT_EQ(got.objects, s.expected);
        EXPECT_EQ(got.flags, want.flags);
        EXPECT_EQ(r.info().tail, tail_status::not_a_boundary);
        EXPECT_EQ(r.info().tail_check_offset, s.tail_offset);
        EXPECT_EQ(r.info().objects_read, s.expected.size());
        EXPECT_TRUE(r.tail().objects().empty());
        EXPECT_TRUE(r.tail().comment_attributes().empty());
        // What tail() handed out before is still there (no use after free).
        EXPECT_EQ(held[0].view().type(), 115u);
        if (layout == split_layout::after_zeros) {
          ASSERT_GE(got.flags.size(), 3u);
          EXPECT_TRUE(blfx::has(got.flags[2], blfx::object_flags::padding_anomaly));
        }
      }
    }
  }
}

// Recovery mode reaching D by its search after a damaged object: D's
// header is found with fewer bytes than D before 0x48 (head_32), or with
// fewer than 16 (head_12); either way D comes back whole, after the damaged
// object's error, as a read of the whole file gives them.
TEST(TailHostile, ClaimSplittingDataObjectFoundBySearch) {
  for (const split_layout layout : {split_layout::head_32, split_layout::head_12}) {
    SCOPED_TRACE(static_cast<int>(layout));
    const split_file s = make_split(layout, true);
    std::vector<std::byte> unclaimed = s.bytes;
    std::fill(unclaimed.begin() + 0x48, unclaimed.begin() + 0x58, std::byte{0});
    reader_options o;
    o.recovery = blfx::recovery_mode::recover;
    // Objects and error codes in order, reading on after each error.
    const auto events = [](reader& r) {
      std::vector<std::pair<std::optional<errc>, std::vector<std::byte>>> out;
      for (int guard = 0; guard < 64; ++guard) {
        auto v = r.next();
        if (!v.has_value()) {
          out.emplace_back(v.error().code, std::vector<std::byte>{});
          continue;
        }
        if (!v.value().has_value()) {
          break;
        }
        out.emplace_back(std::nullopt, bytes_of(v.value()->bytes()));
      }
      return out;
    };
    reader whole = open_split(unclaimed, o);
    const auto want = events(whole);
    ASSERT_EQ(want.size(), s.expected.size() + 1);
    EXPECT_EQ(want[3].first, errc::corrupt_object);
    EXPECT_EQ(want[4].second, s.expected[3]);  // D, whole

    reader r = open_split(s.bytes, o);
    EXPECT_EQ(r.info().tail, tail_status::valid);
    EXPECT_EQ(events(r), want);
    EXPECT_EQ(r.info().tail, tail_status::not_a_boundary);
    EXPECT_EQ(r.info().tail_check_offset, s.tail_offset);
  }
}

// One byte 0x11 before D's first 12 bytes, at the frame position: strict
// mode can frame nothing there, but the recovery search tries the next
// position, where D starts. In recovery mode the claim falls at the frame
// and D comes back whole, after the error at the junk byte, as a read of
// the whole file gives them.
TEST(TailHostile, ClaimSplittingDataObjectAfterJunkByteRecover) {
  const split_file s = make_split(split_layout::head_12, false, 1);
  std::vector<std::byte> unclaimed = s.bytes;
  std::fill(unclaimed.begin() + 0x48, unclaimed.begin() + 0x58, std::byte{0});
  reader_options o;
  o.recovery = blfx::recovery_mode::recover;
  const auto events = [](reader& r) {
    std::vector<std::pair<std::optional<errc>, std::vector<std::byte>>> out;
    for (int guard = 0; guard < 64; ++guard) {
      auto v = r.next();
      if (!v.has_value()) {
        out.emplace_back(v.error().code, std::vector<std::byte>{});
        continue;
      }
      if (!v.value().has_value()) {
        break;
      }
      out.emplace_back(std::nullopt, bytes_of(v.value()->bytes()));
    }
    return out;
  };
  reader whole = open_split(unclaimed, o);
  const auto want = events(whole);
  ASSERT_EQ(want.size(), s.expected.size() + 1);
  EXPECT_EQ(want[3].first, errc::corrupt_object);
  EXPECT_EQ(want[4].second, s.expected[3]);  // D, whole

  reader r = open_split(s.bytes, o);
  EXPECT_EQ(r.info().tail, tail_status::valid);
  EXPECT_EQ(events(r), want);
  EXPECT_EQ(r.info().tail, tail_status::not_a_boundary);

  // Strict mode frames at the junk byte only, where no object starts: D
  // cannot come back whole and the claim stands. The data region's read
  // ends as the region's alone does (errc::truncated), with
  // return_tail_objects either way.
  for (const bool with_tail : {false, true}) {
    SCOPED_TRACE(with_tail);
    reader_options so;
    so.return_tail_objects = with_tail;
    reader strict = open_split(s.bytes, so);
    const full_read got = read_to_end(strict);
    EXPECT_EQ(got.objects, std::vector<std::vector<std::byte>>(s.expected.begin(), s.expected.begin() + 3));
    EXPECT_EQ(got.error, errc::truncated);
    EXPECT_EQ(strict.info().tail, tail_status::valid);
    EXPECT_EQ(strict.tail().objects().size(), 1u);
    EXPECT_EQ(strict.tail().comment_attributes().size(), 2u);
  }
}

// Recovery mode, an object before D whose size field runs it past the
// file's end (oversized): it cannot come back whole, and its bytes are
// searched; D's header lies in their last 12 bytes before 0x48 (head_12),
// or D's first 32 bytes are there (head_32). The search finds D, which
// comes back whole past 0x48: the claim falls, with return_tail_objects
// either way, and the events (errors and objects with their flags, the
// attribute objects' container_length_mismatch included) are a read of the
// whole file's.
TEST(TailHostile, ClaimSplittingDataObjectAfterOversizedObjectRecover) {
  for (const split_layout layout : {split_layout::head_12, split_layout::head_32}) {
    const split_file s = make_split(layout, false, 0, true, true);
    std::vector<std::byte> unclaimed = s.bytes;
    std::fill(unclaimed.begin() + 0x48, unclaimed.begin() + 0x58, std::byte{0});
    const auto events = [](reader& r) {
      std::vector<std::tuple<std::optional<errc>, std::vector<std::byte>, blfx::object_flags>> out;
      for (int guard = 0; guard < 64; ++guard) {
        auto v = r.next();
        if (!v.has_value()) {
          out.emplace_back(v.error().code, std::vector<std::byte>{}, blfx::object_flags::none);
          continue;
        }
        if (!v.value().has_value()) {
          break;
        }
        out.emplace_back(std::nullopt, bytes_of(v.value()->bytes()), v.value()->anomalies());
      }
      return out;
    };
    for (const bool with_tail : {false, true}) {
      SCOPED_TRACE(::testing::Message() << "layout " << static_cast<int>(layout) << " return_tail_objects "
                                        << with_tail);
      reader_options o;
      o.recovery = blfx::recovery_mode::recover;
      o.return_tail_objects = with_tail;
      reader whole = open_split(unclaimed, o);
      const auto want = events(whole);
      ASSERT_EQ(want.size(), s.expected.size() + 1);
      EXPECT_EQ(std::get<0>(want[3]), errc::corrupt_object);
      EXPECT_EQ(std::get<1>(want[4]), s.expected[3]);  // D, whole
      EXPECT_TRUE(blfx::has(std::get<2>(want[5]), blfx::object_flags::container_length_mismatch));

      reader r = open_split(s.bytes, o);
      EXPECT_EQ(r.info().tail, tail_status::valid);
      EXPECT_EQ(events(r), want);
      EXPECT_EQ(r.info().tail, tail_status::not_a_boundary);
      EXPECT_EQ(r.info().tail_check_offset, s.tail_offset);
      EXPECT_TRUE(r.tail().objects().empty());
    }
  }
}

// Bytes before 0x48 that cannot start an object (three bytes 0x11, 0x22,
// 0x33 after the last data object) leave a valid claim standing: the data
// region's read reports them as too few for an object (errc::truncated,
// format-notes §5), in both modes, and the tail stays in tail(). A read of
// the whole file could only report them as damage.
TEST(TailHostile, JunkBeforeTailOffsetKeepsClaim) {
  blfx::test::blf_builder b;
  const auto d1 = make_object(86, 56, 1);
  const auto d2 = make_object(86, 56, 2);
  std::vector<std::byte> last = d2;
  last.push_back(std::byte{0x11});
  last.push_back(std::byte{0x22});
  last.push_back(std::byte{0x33});
  b.container(d1);
  b.container(last);
  const auto t = make_object(115, 56, 7);
  const std::uint64_t at = b.add_tail_container(t);
  b.set_tail_pointers();
  for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
    SCOPED_TRACE(static_cast<int>(mode));
    reader_options o;
    o.recovery = mode;
    reader r = open_split(b.bytes(), o);
    const full_read got = read_to_end(r);
    ASSERT_EQ(got.objects.size(), 2u);
    EXPECT_EQ(got.objects[0], d1);
    EXPECT_EQ(got.objects[1], d2);
    EXPECT_EQ(got.error, errc::truncated);
    EXPECT_EQ(r.info().tail, tail_status::valid);
    EXPECT_EQ(r.info().tail_check_offset, at);
    ASSERT_EQ(r.tail().objects().size(), 1u);
    EXPECT_EQ(bytes_of(r.tail().objects()[0].view().bytes()), t);
  }
}

// The same split read by peek(), skip() and rewind(): peek() at D gives D's
// header, skip() passes D whole, and rewind() goes back to the first object,
// before the claim fell (reading it again finds the same) and after (the
// whole file read again).
TEST(TailHostile, ClaimSplittingDataObjectPeekSkipRewind) {
  const split_file s = make_split(split_layout::head_32);
  for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
    SCOPED_TRACE(static_cast<int>(mode));
    reader_options o;
    o.recovery = mode;
    {
      reader r = open_split(s.bytes, o);
      for (int i = 0; i < 3; ++i) {
        ASSERT_TRUE(r.next().has_value());
      }
      auto p = r.peek();
      ASSERT_TRUE(p.has_value());
      ASSERT_TRUE(p.value().has_value());
      EXPECT_EQ(p.value()->object_size, 88u);
      EXPECT_EQ(p.value()->object_type_raw, 200u);
      EXPECT_EQ(r.info().tail, tail_status::not_a_boundary);
      auto d = r.next();
      ASSERT_TRUE(d.has_value());
      ASSERT_TRUE(d.value().has_value());
      EXPECT_EQ(bytes_of(d.value()->bytes()), s.expected[3]);
    }
    {
      reader r = open_split(s.bytes, o);
      for (int i = 0; i < 3; ++i) {
        ASSERT_TRUE(r.next().has_value());
      }
      auto k = r.skip();
      ASSERT_TRUE(k.has_value());
      EXPECT_TRUE(k.value());
      EXPECT_EQ(r.info().tail, tail_status::not_a_boundary);
      auto a = r.next();
      ASSERT_TRUE(a.has_value());
      ASSERT_TRUE(a.value().has_value());
      EXPECT_EQ(bytes_of(a.value()->bytes()), s.expected[4]);
      EXPECT_EQ(r.info().objects_read, 5u);
    }
    {
      reader r = open_split(s.bytes, o);
      ASSERT_TRUE(r.next().has_value());
      ASSERT_TRUE(r.next().has_value());
      ASSERT_TRUE(r.rewind().has_value());
      EXPECT_EQ(r.info().tail, tail_status::valid);
      EXPECT_EQ(read_to_end(r).objects, s.expected);
      EXPECT_EQ(r.info().tail, tail_status::not_a_boundary);
      ASSERT_TRUE(r.rewind().has_value());
      const full_read again = read_to_end(r);
      EXPECT_FALSE(again.error);
      EXPECT_EQ(again.objects, s.expected);
      EXPECT_EQ(r.info().tail, tail_status::not_a_boundary);
      EXPECT_EQ(r.info().objects_read, 2u + 2u * s.expected.size());
    }
  }
}

// The copies' bound with its fixed costs (blfx/file_info.hpp): each
// type-115 object costs its bytes plus 128, each attribute its bytes plus
// 128 + 128 plus its text. The standard tail (objects of 56 and 60 bytes)
// costs 116 + 2 x 128 = 372; its attributes (osz 60, text 12; osz 58,
// text 10) cost 118 + 4 x 128 + 22 = 652. At each bound the tail is valid,
// one byte below it is refused, whatever the build.
TEST(TailHostile, TailCopiesBoundFixedCosts) {
  tail_file_options no_final;
  no_final.with_final = false;
  const tail_file f(no_final);
  reader_options ro;
  ro.max_container_payload = 372;
  EXPECT_EQ(read(f.bytes(), ro).status, tail_status::valid);
  ro.max_container_payload = 371;
  const auto refused = read(f.bytes(), ro);
  EXPECT_EQ(refused.status, tail_status::bad_tail_container);
  EXPECT_EQ(refused.offset, tail_at);
  auto all = f.data;
  all.insert(all.end(), f.tail.begin(), f.tail.end());
  EXPECT_EQ(refused.objects, all);

  const tail_file standard;
  ro.max_container_payload = 652;
  EXPECT_EQ(read(standard.bytes(), ro).status, tail_status::valid);
  ro.max_container_payload = 651;
  const auto refused_final = read(standard.bytes(), ro);
  EXPECT_EQ(refused_final.status, tail_status::bad_final_container);
  EXPECT_EQ(refused_final.offset, final_at);
  EXPECT_EQ(refused_final.objects, everything(standard));
}

// A valid closing tail (one type-115 object T, two comment attributes)
// after two data containers, the second ending with `trailing` bytes after
// its last object `last` (default: a type-86 object of 56 bytes, which has
// no inner pad).
namespace {

struct trailing_file {
  std::vector<std::byte> bytes;
  std::vector<std::byte> first;  // the first data object
  std::vector<std::byte> last;   // the last data object
  std::vector<std::byte> tail_object;
  std::uint64_t tail_offset = 0;
};

trailing_file make_trailing(const std::vector<std::byte>& trailing, std::vector<std::byte> last = {},
                            std::vector<std::byte> tail_payload_after = {}) {
  trailing_file f;
  blfx::test::blf_builder b;
  f.first = make_object(86, 56, 1);
  f.last = last.empty() ? make_object(86, 56, 2) : std::move(last);
  std::vector<std::byte> second = f.last;
  second.insert(second.end(), trailing.begin(), trailing.end());
  b.container(f.first);
  b.container(second);
  f.tail_object = make_object(115, 56, 7);
  std::vector<std::byte> tp = f.tail_object;
  tp.insert(tp.end(), tail_payload_after.begin(), tail_payload_after.end());
  f.tail_offset = b.add_tail_container(tp);
  const auto a1 = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string_view(u"N1\0X1\0", 6)));
  const auto a2 = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string_view(u"AB\0C\0", 5)));
  std::vector<std::byte> fp;
  blfx::test::append(fp, a1);     // osz 60: no pad
  blfx::test::append(fp, a2, 2);  // osz 58: 2 pad bytes
  b.add_final_container(fp);
  b.set_tail_pointers();
  f.bytes = b.bytes();
  return f;
}

std::vector<std::byte> chars(std::string_view s) {
  std::vector<std::byte> out;
  for (const char c : s) {
    out.push_back(static_cast<std::byte>(c));
  }
  return out;
}

}  // namespace

// One to three bytes before 0x48 that match "LOBJ" as far as they go, after
// the last data object (alone or after zero bytes), with a valid tail: the
// tail container's payload starts with "LOBJ" (a type-115 object), so they
// can never complete a signature. Also 12 bytes of a header whose
// signature is "XOBJ" (size 40, so it would end within the payload after
// 0x48), and one byte 0x11 followed by 12 bytes of a "LOBJ" header with
// header size 99 (which the recovery search does not take). No object
// starting before 0x48 can come back whole when read on past it, and the
// claim stands (format-notes §15).
// In both modes and with return_tail_objects either way the status stays
// valid at 0x48, tail() keeps T and both attributes, and every data object
// is returned. The data region's read ends as a read of the data region
// alone does: the bytes are too few for an object (errc::truncated,
// format-notes §5).
TEST(TailHostile, LobjPrefixBeforeTailKeepsClaim) {
  const std::string_view xobj("XOBJ\x20\0\x01\0\x28\0\0\0", 12);
  const std::string_view bad_header("\x11LOBJ\x63\0\x01\0\x28\0\0\0", 13);
  for (const std::string_view junk : {std::string_view("L"), std::string_view("LO"), std::string_view("LOB"),
                                      std::string_view("\0L", 2), std::string_view("\0\0LO", 4), xobj,
                                      bad_header}) {
    const trailing_file f = make_trailing(chars(junk));
    for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
      std::optional<tail_status> other;
      for (const bool with_tail : {false, true}) {
        SCOPED_TRACE(::testing::Message() << "junk size " << junk.size() << " mode " << static_cast<int>(mode)
                                          << " return_tail_objects " << with_tail);
        reader_options o;
        o.recovery = mode;
        o.return_tail_objects = with_tail;
        reader r = open_split(f.bytes, o);
        const full_read got = read_to_end(r);
        ASSERT_EQ(got.objects.size(), 2u);
        EXPECT_EQ(got.objects[0], f.first);
        EXPECT_EQ(got.objects[1], f.last);
        EXPECT_EQ(got.error, errc::truncated);
        EXPECT_EQ(r.info().objects_read, 2u);
        EXPECT_EQ(r.info().tail, tail_status::valid);
        EXPECT_EQ(r.info().tail_check_offset, f.tail_offset);
        ASSERT_EQ(r.tail().objects().size(), 1u);
        EXPECT_EQ(bytes_of(r.tail().objects()[0].view().bytes()), f.tail_object);
        EXPECT_EQ(r.tail().comment_attributes().size(), 2u);
        if (other) {
          EXPECT_EQ(r.info().tail, *other);  // the same status with the option either way
        }
        other = r.info().tail;
      }
    }
  }
}

// The last data object's size field reads 400 bytes more than it holds: it
// runs past 0x48, but the bytes after 0x48 (T, 56 bytes, and the two
// attribute objects, 120 bytes with their pad) are too few for it, so it
// cannot come back whole and the claim stands (format-notes §15): in both
// modes, with return_tail_objects either way, the status stays valid and
// tail() keeps T and both attributes. The data region's read ends as a
// read of the region alone does: after the first data object, the object
// is cut by its end (errc::truncated; in recovery mode its bytes hold no
// other object).
TEST(TailHostile, CorruptSizeBeforeTailKeepsClaim) {
  blfx::test::object_options big;
  big.object_size = 56 + 400;
  const trailing_file f = make_trailing({}, make_object(86, 56, 2, big));
  for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
    for (const bool with_tail : {false, true}) {
      SCOPED_TRACE(::testing::Message() << "mode " << static_cast<int>(mode) << " return_tail_objects "
                                        << with_tail);
      reader_options o;
      o.recovery = mode;
      o.return_tail_objects = with_tail;
      reader r = open_split(f.bytes, o);
      const full_read got = read_to_end(r);
      ASSERT_EQ(got.objects.size(), 1u);
      EXPECT_EQ(got.objects[0], f.first);
      EXPECT_EQ(got.error, errc::truncated);
      EXPECT_EQ(r.info().tail, tail_status::valid);
      EXPECT_EQ(r.info().tail_check_offset, f.tail_offset);
      ASSERT_EQ(r.tail().objects().size(), 1u);
      EXPECT_EQ(r.tail().comment_attributes().size(), 2u);
    }
  }
}

// Zero bytes between the last data object and a valid tail (one to three
// after an object with no inner pad; none or one where a type-65 object of
// 58 bytes wants two): the data region ends there, so the last data object
// carries no padding_anomaly, with return_tail_objects either way
// (format-notes §7, §15). The tail's own object, followed by two zero bytes
// in its container, comes back from next() with the option with the flags
// its copy in tail() carries (none).
TEST(TailHostile, ZerosBeforeTailNoAnomalyEitherOption) {
  struct gap_case {
    std::vector<std::byte> last;
    std::size_t zeros;
  };
  std::vector<gap_case> cases;
  for (std::size_t z = 1; z <= 3; ++z) {
    cases.push_back({make_object(86, 56, 2), z});
  }
  cases.push_back({make_object(65, 58, 2), 0});
  cases.push_back({make_object(65, 58, 2), 1});
  for (const gap_case& c : cases) {
    const trailing_file f =
        make_trailing(std::vector<std::byte>(c.zeros, std::byte{0}), c.last, std::vector<std::byte>(2, std::byte{0}));
    for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
      std::optional<blfx::object_flags> other;
      for (const bool with_tail : {false, true}) {
        SCOPED_TRACE(::testing::Message() << "last size " << c.last.size() << " zeros " << c.zeros << " mode "
                                          << static_cast<int>(mode) << " return_tail_objects " << with_tail);
        reader_options o;
        o.recovery = mode;
        o.return_tail_objects = with_tail;
        reader r = open_split(f.bytes, o);
        const full_read got = read_to_end(r);
        EXPECT_FALSE(got.error);
        ASSERT_GE(got.objects.size(), 2u);
        EXPECT_EQ(got.objects[1], c.last);
        EXPECT_FALSE(blfx::has(got.flags[1], blfx::object_flags::padding_anomaly));
        if (other) {
          EXPECT_EQ(got.flags[1], *other);
        }
        other = got.flags[1];
        EXPECT_EQ(r.info().tail, tail_status::valid);
        ASSERT_EQ(r.tail().objects().size(), 1u);
        if (with_tail) {
          ASSERT_GE(got.objects.size(), 3u);
          EXPECT_EQ(got.objects[2], f.tail_object);
          EXPECT_EQ(got.flags[2], r.tail().objects()[0].view().anomalies());
        }
      }
    }
  }
}

// The last data object's size field runs it to the end of the payload after
// 0x48 exactly (56 bytes of its own, then T's 56 and the attributes' 120):
// read on past 0x48 it comes back whole, so the claim falls, with
// return_tail_objects either way, and the object is returned whole. One
// byte more and it cannot come back whole: the claim stands (format-notes
// §15).
TEST(TailHostile, ObjectEndingAtPayloadEndFallsOneMoreStands) {
  for (const std::uint32_t extra : {176u, 177u}) {
    blfx::test::object_options sized;
    sized.object_size = 56 + extra;
    const trailing_file f = make_trailing({}, make_object(86, 56, 2, sized));
    for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
      for (const bool with_tail : {false, true}) {
        SCOPED_TRACE(::testing::Message() << "extra " << extra << " mode " << static_cast<int>(mode)
                                          << " return_tail_objects " << with_tail);
        reader_options o;
        o.recovery = mode;
        o.return_tail_objects = with_tail;
        reader r = open_split(f.bytes, o);
        const full_read got = read_to_end(r);
        ASSERT_GE(got.objects.size(), 1u);
        EXPECT_EQ(got.objects[0], f.first);
        if (extra == 176) {
          EXPECT_FALSE(got.error);
          ASSERT_EQ(got.objects.size(), 2u);
          EXPECT_EQ(got.objects[1].size(), 56u + 176u);
          EXPECT_TRUE(std::equal(f.last.begin(), f.last.end(), got.objects[1].begin()));
          EXPECT_EQ(r.info().tail, tail_status::not_a_boundary);
          EXPECT_EQ(r.info().tail_check_offset, f.tail_offset);
          EXPECT_TRUE(r.tail().objects().empty());
          EXPECT_EQ(r.info().objects_read, 2u);
        } else {
          EXPECT_EQ(r.info().tail, tail_status::valid);
          EXPECT_EQ(r.tail().objects().size(), 1u);
          EXPECT_EQ(r.tail().comment_attributes().size(), 2u);
        }
      }
    }
  }
}

// Every event of a read to its end, reading on after each error: an error
// (code, file offset, stream offset, object index) or an object (bytes,
// anomalies). `skip_from` > 0: from that event on, skip() is used instead
// of next() (a skipped object is recorded with its index only).
namespace {

struct event {
  std::optional<errc> code;
  std::uint64_t file_offset = 0, stream_offset = 0, object_index = 0;
  std::vector<std::byte> bytes;
  blfx::object_flags flags = blfx::object_flags::none;
  bool skipped = false;
  bool operator==(const event&) const = default;
};

event error_event(const blfx::error& e) {
  event ev;
  ev.code = e.code;
  ev.file_offset = e.file_offset;
  ev.stream_offset = e.stream_offset;
  ev.object_index = e.object_index;
  return ev;
}

std::vector<event> all_events(reader& r, bool by_skip = false) {
  std::vector<event> out;
  for (int guard = 0; guard < 256; ++guard) {
    if (by_skip) {
      auto k = r.skip();
      if (!k.has_value()) {
        out.push_back(error_event(k.error()));
        continue;
      }
      if (!k.value()) {
        break;
      }
      event ev;
      ev.skipped = true;
      out.push_back(ev);
      continue;
    }
    auto v = r.next();
    if (!v.has_value()) {
      out.push_back(error_event(v.error()));
      continue;
    }
    if (!v.value().has_value()) {
      break;
    }
    event ev;
    ev.bytes = bytes_of(v.value()->bytes());
    ev.flags = v.value()->anomalies();
    out.push_back(ev);
  }
  return out;
}

event object_event(std::span<const std::byte> bytes, blfx::object_flags flags) {
  event ev;
  ev.bytes = bytes_of(bytes);
  ev.flags = flags;
  return ev;
}

// A memory source whose reads fail with errc::io_error from `fail_from` on
// while armed (a file cut or a disk failing after open()); with `garble`,
// they return every byte from `fail_from` on inverted instead (a file
// changed under the reader).
class toggle_source final : public blfx::byte_source {
public:
  toggle_source(std::vector<std::byte> bytes, std::uint64_t fail_from)
      : bytes_(std::move(bytes)), fail_from_(fail_from) {}
  std::uint64_t size() const noexcept override { return bytes_.size(); }
  blfx::result<void> read_at(std::uint64_t offset, std::span<std::byte> out) override {
    if (armed && !garble && offset + out.size() > fail_from_) {
      return blfx::test::failed(blfx::error{errc::io_error, offset, 0, 0, false, "the source failed"});
    }
    std::copy_n(bytes_.begin() + static_cast<std::ptrdiff_t>(offset), out.size(), out.begin());
    for (std::size_t i = 0; armed && garble && i < out.size(); ++i) {
      if (offset + i >= fail_from_) {
        out[i] = ~out[i];
      }
    }
    return {};
  }
  bool armed = false;
  bool garble = false;

private:
  std::vector<std::byte> bytes_;
  std::uint64_t fail_from_;
};

}  // namespace

// With return_tail_objects, the data region is read exactly as without it
// (the same objects, flags and errors, the claim standing), and once that
// read has ended next() returns the tail container's object and then the
// final container's two attribute objects, as tail() holds them
// (format-notes §15). The bytes before 0x48 after the last data object: 1
// to 15 zero bytes (the region ends cleanly), or "L", "LO" or "LOB" after 0
// to 3 zero bytes (too few for an object: errc::truncated, format-notes §5),
// in both modes.
TEST(TailHostile, ReturnTailObjectsAfterRegionRead) {
  std::vector<std::vector<std::byte>> suffixes;
  for (std::size_t z = 1; z <= 15; ++z) {
    suffixes.emplace_back(z, std::byte{0});
  }
  for (const std::string_view prefix : {std::string_view("L"), std::string_view("LO"), std::string_view("LOB")}) {
    for (std::size_t z = 0; z <= 3; ++z) {
      std::vector<std::byte> s(z, std::byte{0});
      const auto c = chars(prefix);
      s.insert(s.end(), c.begin(), c.end());
      suffixes.push_back(s);
    }
  }
  const auto a1 = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string_view(u"N1\0X1\0", 6)));
  const auto a2 = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string_view(u"AB\0C\0", 5)));
  for (const auto& suffix : suffixes) {
    const trailing_file f = make_trailing(suffix);
    for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
      SCOPED_TRACE(::testing::Message() << "suffix size " << suffix.size() << " last byte "
                                        << std::to_integer<int>(suffix.back()) << " mode " << static_cast<int>(mode));
      reader_options o;
      o.recovery = mode;
      reader off = open_split(f.bytes, o);
      const auto want_data = all_events(off);
      ASSERT_GE(want_data.size(), 2u);
      EXPECT_EQ(want_data[0].bytes, f.first);
      EXPECT_EQ(want_data[1].bytes, f.last);
      EXPECT_EQ(want_data.size(), std::to_integer<int>(suffix.back()) == 0 ? 2u : 3u);
      EXPECT_EQ(off.info().tail, tail_status::valid);

      o.return_tail_objects = true;
      reader on = open_split(f.bytes, o);
      ASSERT_EQ(on.tail().objects().size(), 1u);
      auto want = want_data;
      want.push_back(object_event(f.tail_object, on.tail().objects()[0].view().anomalies()));
      EXPECT_EQ(on.tail().objects()[0].view().anomalies(), blfx::object_flags::none);
      want.push_back(object_event(a1, blfx::object_flags::none));
      want.push_back(object_event(a2, blfx::object_flags::none));
      EXPECT_EQ(all_events(on), want);
      EXPECT_EQ(on.info().tail, tail_status::valid);
      EXPECT_EQ(on.info().objects_read, off.info().objects_read);
      EXPECT_EQ(on.tail().objects().size(), 1u);
      EXPECT_EQ(on.tail().comment_attributes().size(), 2u);
      // rewind() replays the same sequence, and the tail objects are still
      // not counted.
      ASSERT_TRUE(on.rewind().has_value());
      EXPECT_EQ(all_events(on), want);
      EXPECT_EQ(on.info().objects_read, 2 * off.info().objects_read);
    }
  }
}

// peek() and skip() over the objects return_tail_objects adds: peek()
// gives each one's header without moving on, skip() passes it, uncounted.
TEST(TailHostile, ReturnTailObjectsPeekSkip) {
  const trailing_file f = make_trailing(chars("LO"));
  reader_options o;
  o.return_tail_objects = true;
  reader r = open_split(f.bytes, o);
  ASSERT_TRUE(r.skip().has_value());
  ASSERT_TRUE(r.skip().has_value());
  auto cut = r.skip();
  ASSERT_FALSE(cut.has_value());
  EXPECT_EQ(cut.error().code, errc::truncated);
  for (const std::uint32_t size : {56u, 60u, 58u}) {
    for (int twice = 0; twice < 2; ++twice) {
      auto p = r.peek();
      ASSERT_TRUE(p.has_value());
      ASSERT_TRUE(p.value().has_value());
      EXPECT_EQ(p.value()->object_size, size);
      EXPECT_EQ(p.value()->object_type_raw, size == 56u ? 115u : 65u);
    }
    if (size == 60u) {
      auto v = r.next();
      ASSERT_TRUE(v.has_value());
      ASSERT_TRUE(v.value().has_value());
      EXPECT_EQ(v.value()->bytes().size(), 60u);
    } else {
      auto k = r.skip();
      ASSERT_TRUE(k.has_value());
      EXPECT_TRUE(k.value());
    }
  }
  auto p = r.peek();
  ASSERT_TRUE(p.has_value());
  EXPECT_FALSE(p.value().has_value());
  auto k = r.skip();
  ASSERT_TRUE(k.has_value());
  EXPECT_FALSE(k.value());
  EXPECT_EQ(r.info().objects_read, 2u);
  EXPECT_EQ(r.info().tail, tail_status::valid);
}

// The last data object's size field runs it 100 bytes past 0x48, into the
// first attribute object (T is 56 bytes): read on past 0x48 it would come
// back whole. The source fails from the final container's offset + 1 on
// after open(): the object cannot be read whole, so the claim stands, and
// the read ends with the source's error, the same in both modes and by
// next() or skip(); no byte at or past 0x48 starts an object of the data
// region (no type-115 object, no error for one). With return_tail_objects
// the tail's objects follow. rewind() with the source still failing gives
// the same; with the source healthy again the object comes back whole and
// the claim falls, as in a read of the whole file.
TEST(TailHostile, SourceErrorPastTailOffsetKeepsClaim) {
  blfx::test::object_options sized;
  sized.object_size = 56 + 100;
  const trailing_file f = make_trailing({}, make_object(86, 56, 2, sized));
  const std::uint64_t final_offset = f.tail_offset + 32 + 56;
  ASSERT_EQ(final_offset + 32 + 120, f.bytes.size());
  std::vector<std::byte> unclaimed = f.bytes;
  std::fill(unclaimed.begin() + 0x48, unclaimed.begin() + 0x58, std::byte{0});
  std::optional<event> strict_error;
  for (const bool with_tail : {false, true}) {
    for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
      for (const bool by_skip : {false, true}) {
        SCOPED_TRACE(::testing::Message() << "mode " << static_cast<int>(mode) << " return_tail_objects "
                                          << with_tail << " skip " << by_skip);
        reader_options o;
        o.recovery = mode;
        o.return_tail_objects = with_tail;
        auto src = std::make_unique<toggle_source>(f.bytes, final_offset + 1);
        toggle_source* raw = src.get();
        auto opened = reader::open(std::move(src), o);
        ASSERT_TRUE(opened.has_value());
        reader r = std::move(opened).value();
        raw->armed = true;
        for (int pass = 0; pass < 2; ++pass) {
          const auto got = all_events(r, by_skip);
          ASSERT_GE(got.size(), 2u);
          if (by_skip) {
            EXPECT_TRUE(got[0].skipped);
          } else {
            EXPECT_EQ(got[0].bytes, f.first);
          }
          ASSERT_TRUE(got[1].code.has_value());
          EXPECT_EQ(*got[1].code, errc::io_error);
          EXPECT_EQ(got[1].file_offset, final_offset);
          EXPECT_EQ(got[1].object_index, 1u);
          if (!strict_error) {
            strict_error = got[1];
          }
          EXPECT_EQ(got[1], *strict_error);
          EXPECT_EQ(got.size(), with_tail ? 5u : 2u);
          if (with_tail && got.size() == 5u && !by_skip) {
            EXPECT_EQ(got[2].bytes, f.tail_object);
            EXPECT_EQ(got[3].bytes.size(), 60u);
            EXPECT_EQ(got[4].bytes.size(), 58u);
          }
          EXPECT_EQ(r.info().tail, tail_status::valid);
          EXPECT_EQ(r.info().objects_read, 1u + static_cast<std::uint64_t>(pass));
          EXPECT_EQ(r.tail().objects().size(), 1u);
          ASSERT_TRUE(r.rewind().has_value());
        }
        raw->armed = false;
        reader whole = open_split(unclaimed, o);
        const auto want = all_events(whole, by_skip);
        EXPECT_EQ(all_events(r, by_skip), want);
        EXPECT_EQ(r.info().tail, tail_status::not_a_boundary);
        EXPECT_TRUE(r.tail().objects().empty());
      }
    }
  }
}

// As ClaimSplittingDataObjectAfterOversizedObjectRecover (head_12), with
// D's 12 bytes before 0x48 split 6 and 6 between two containers, the first
// declaring 4 bytes more than it holds: the bytes the search kept carry
// their own containers into the read past 0x48, so D, which starts in the
// first, carries container_length_mismatch, as in a read of the whole file.
TEST(TailHostile, ClaimSplittingSearchedObjectKeepsItsContainer) {
  const split_file s = make_split(split_layout::head_12, false, 0, true, false, true);
  std::vector<std::byte> unclaimed = s.bytes;
  std::fill(unclaimed.begin() + 0x48, unclaimed.begin() + 0x58, std::byte{0});
  reader_options o;
  o.recovery = blfx::recovery_mode::recover;
  reader whole = open_split(unclaimed, o);
  const auto want = all_events(whole);
  ASSERT_EQ(want.size(), s.expected.size() + 1);
  EXPECT_EQ(want[3].code, errc::corrupt_object);
  EXPECT_EQ(want[4].bytes, s.expected[3]);  // D, whole
  EXPECT_TRUE(blfx::has(want[4].flags, blfx::object_flags::container_length_mismatch));
  reader r = open_split(s.bytes, o);
  EXPECT_EQ(r.info().tail, tail_status::valid);
  EXPECT_EQ(all_events(r), want);
  EXPECT_EQ(r.info().tail, tail_status::not_a_boundary);
}

// Recovery mode, the source failing from the final container's offset + 1
// after open(). After data object d1, container A (which declares 4 bytes
// more than it holds, so its objects carry container_length_mismatch)
// holds X, a type-86 object of 56 bytes whose size field reads 456, then
// the first 32 bytes of D; container B holds D's next 8 bytes (zero), up to
// 0x48. D's size field reads 140: read on past 0x48 it would end within
// the first attribute object. Bytes 16 to 31 of D are a whole 16-byte
// object Q. X runs past the file's end: its bytes up to 0x48 are searched
// and D is found; D's read meets the source's error past 0x48, so its bytes
// up to there are searched in turn and Q is found, in container A, and
// carries A's container_length_mismatch. The read then ends at 0x48 with
// the source's error; the claim stands (format-notes §5, §15).
TEST(TailHostile, SearchInsideCutObjectKeepsContainers) {
  blfx::test::blf_builder b;
  const auto d1 = make_object(86, 56, 1);
  blfx::test::object_options big;
  big.object_size = 456;
  const auto x = make_object(86, 56, 9, big);
  blfx::test::object_options small;
  small.header_size = 16;
  const auto q = make_object(86, 16, 5, small);
  std::vector<std::byte> d = make_object(86, 140, 4);
  std::copy(q.begin(), q.end(), d.begin() + 16);
  std::fill(d.begin() + 32, d.begin() + 40, std::byte{0});
  std::vector<std::byte> a = x;
  a.insert(a.end(), d.begin(), d.begin() + 32);
  const std::uint64_t at_d1 = b.container(d1);
  container_options mismatch;
  mismatch.declared_length = static_cast<std::uint32_t>(a.size() + 4);
  const std::uint64_t at_a = b.container(a, mismatch);
  const std::uint64_t at_b = b.container(std::span<const std::byte>(d).subspan(32, 8));
  ASSERT_EQ(at_d1, 144u);
  const auto t = make_object(115, 56, 7);
  const std::uint64_t tail_offset = b.add_tail_container(t);
  const auto a1 = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string_view(u"N1\0X1\0", 6)));
  const auto a2 = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string_view(u"AB\0C\0", 5)));
  std::vector<std::byte> fp;
  blfx::test::append(fp, a1);
  blfx::test::append(fp, a2, 2);
  const std::uint64_t final_offset = b.add_final_container(fp);
  b.set_tail_pointers();
  for (const bool with_tail : {false, true}) {
    SCOPED_TRACE(with_tail);
    reader_options o;
    o.recovery = blfx::recovery_mode::recover;
    o.return_tail_objects = with_tail;
    auto src = std::make_unique<toggle_source>(b.bytes(), final_offset + 1);
    toggle_source* raw = src.get();
    auto opened = reader::open(std::move(src), o);
    ASSERT_TRUE(opened.has_value());
    reader r = std::move(opened).value();
    EXPECT_EQ(r.info().tail, tail_status::valid);
    EXPECT_EQ(r.info().tail_check_offset, tail_offset);
    raw->armed = true;
    const auto got = all_events(r);
    ASSERT_EQ(got.size(), with_tail ? 9u : 6u);
    EXPECT_EQ(got[0].bytes, d1);
    EXPECT_EQ(got[1].code, errc::corrupt_object);  // X
    EXPECT_EQ(got[1].file_offset, at_a);
    EXPECT_EQ(got[2].code, errc::corrupt_object);  // D
    EXPECT_EQ(got[2].file_offset, at_a);
    EXPECT_EQ(got[3].bytes, q);
    EXPECT_EQ(got[3].flags, blfx::object_flags::container_length_mismatch);
    EXPECT_EQ(got[4].code, errc::corrupt_object);  // the zero bytes after Q, in B
    EXPECT_EQ(got[4].file_offset, at_b);
    EXPECT_EQ(got[5].code, errc::io_error);
    EXPECT_EQ(got[5].file_offset, final_offset);
    if (with_tail && got.size() == 9u) {
      EXPECT_EQ(got[6].bytes, t);
      EXPECT_EQ(got[7].bytes, a1);
      EXPECT_EQ(got[8].bytes, a2);
    }
    EXPECT_EQ(r.info().tail, tail_status::valid);
    EXPECT_EQ(r.tail().objects().size(), 1u);
    EXPECT_EQ(r.info().objects_read, 2u);
  }
}

// Recovery mode, after open() the source fails (or returns other bytes)
// from the final container's offset on. The last data object X (50 bytes
// before 0x48, its size field reading 150, so that read on past 0x48 it
// would end within the first attribute object) holds a whole 16-byte
// object Q at +32, then two zero bytes up to 0x48. X's read meets the
// failure, X's bytes before 0x48 are searched and Q is found. After Q, the
// padding tolerance does not take 0x48 (where T's signature lies) as a
// start: Q carries no padding_anomaly, as in a read of the data region
// alone, and the read ends at 0x48 with the source's error (or the damaged
// container's): no object at or past 0x48 comes back while the claim
// stands (format-notes §7, §15).
TEST(TailHostile, SourceFailurePastTailOffsetEndsSearchAtIt) {
  blfx::test::object_options sized;
  sized.object_size = 150;
  std::vector<std::byte> x = make_object(86, 150, 3, sized);
  x.resize(50);
  blfx::test::object_options small;
  small.header_size = 16;
  const auto q = make_object(86, 16, 5, small);
  std::copy(q.begin(), q.end(), x.begin() + 32);
  x[48] = std::byte{0};
  x[49] = std::byte{0};
  const trailing_file f = make_trailing({}, x);
  const std::uint64_t final_offset = f.tail_offset + 32 + 56;
  for (const bool garble : {false, true}) {
    for (const bool with_tail : {false, true}) {
      SCOPED_TRACE(::testing::Message() << "garble " << garble << " return_tail_objects " << with_tail);
      reader_options o;
      o.recovery = blfx::recovery_mode::recover;
      o.return_tail_objects = with_tail;
      auto src = std::make_unique<toggle_source>(f.bytes, final_offset);
      toggle_source* raw = src.get();
      auto opened = reader::open(std::move(src), o);
      ASSERT_TRUE(opened.has_value());
      reader r = std::move(opened).value();
      ASSERT_EQ(r.info().tail, tail_status::valid);
      raw->armed = true;
      raw->garble = garble;
      const auto got = all_events(r);
      ASSERT_EQ(got.size(), with_tail ? 7u : 4u);
      EXPECT_EQ(got[0].bytes, f.first);
      EXPECT_EQ(got[1].code, errc::corrupt_object);  // X
      EXPECT_EQ(got[2].bytes, q);
      EXPECT_EQ(got[2].flags, blfx::object_flags::none);
      EXPECT_EQ(got[3].code, garble ? errc::corrupt_container : errc::io_error);
      if (with_tail && got.size() == 7u) {
        EXPECT_EQ(got[4].bytes, f.tail_object);
        EXPECT_EQ(got[5].bytes.size(), 60u);
        EXPECT_EQ(got[6].bytes.size(), 58u);
      }
      EXPECT_EQ(r.info().tail, tail_status::valid);
      EXPECT_EQ(r.info().objects_read, 2u);
    }
  }
}

// Two zero bytes and the signature "LOBJ" after the last data object, up to
// 0x48: six bytes, too few for a read of the data region alone to apply the
// padding tolerance (it ends at the zero bytes, errc::truncated). Judged
// over the bytes on both sides of 0x48, the tolerance takes the signature's
// position (the header it starts, completed by T's first bytes, reads a
// size of 65568, far past the bytes after 0x48, so it cannot come back whole
// and the claim stands): the last data object carries padding_anomaly and
// errc::truncated names the signature's stream offset, 56 + 56 + 2, in both
// modes and with return_tail_objects either way (format-notes §7, §15).
TEST(TailHostile, ZerosAndSignatureBeforeTailTakenAsPadding) {
  const trailing_file f = make_trailing({std::byte{0}, std::byte{0}, std::byte{'L'}, std::byte{'O'}, std::byte{'B'},
                                         std::byte{'J'}});
  for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
    for (const bool with_tail : {false, true}) {
      SCOPED_TRACE(::testing::Message() << "mode " << static_cast<int>(mode) << " return_tail_objects " << with_tail);
      reader_options o;
      o.recovery = mode;
      o.return_tail_objects = with_tail;
      reader r = open_split(f.bytes, o);
      const auto got = all_events(r);
      ASSERT_EQ(got.size(), with_tail ? 6u : 3u);
      EXPECT_EQ(got[0].bytes, f.first);
      EXPECT_EQ(got[1].bytes, f.last);
      EXPECT_EQ(got[1].flags, blfx::object_flags::padding_anomaly);
      EXPECT_EQ(got[2].code, errc::truncated);
      EXPECT_EQ(got[2].stream_offset, 56u + 56u + 2u);
      EXPECT_EQ(r.info().tail, tail_status::valid);
    }
  }
}

// Tail and final regions of several containers (docs/format-notes.md §15):
// each region is walked from its start by container size and pad only, and
// the walk must land exactly on its end; anything else refuses the region,
// and the whole file is read as data. The standard file's regions, cut as
// each case says: the tail region's payload is the two type-115 objects
// (56 + 60 = 116 bytes), the final region's the two attributes and the
// second one's pad (60 + 58 + 2 = 120 bytes).
namespace {

using blfx::test::region_options;

region_options cut_at(std::vector<std::size_t> pieces) { return region_options{std::move(pieces), 0, {}, std::nullopt, 0}; }

}  // namespace

// A container that runs past the region's end. Tail: the region cut 30 +
// 86 (osz 62 + 2 pad, then osz 118 + 2 pad: 184 bytes), 0x50 = 64 + 100,
// ending inside the second container. Final: the region cut 10 + 110
// (osz 42 + 2, then osz 142 + 2: 188 bytes), the file cut 8 bytes short
// and 0x54 = 188 - 8, so the region ends where the file does, inside its
// second container.
TEST(TailHostile, RegionContainerStraddlesEnd) {
  {
    tail_file_options to;
    to.tail_region = cut_at({30});
    const tail_file f(to);
    ASSERT_EQ(blfx::test::read_le(f.bytes(), 0x50, 4), 184u);
    const auto o = read(patched(f, 0x50, 64 + 100, 4));
    EXPECT_EQ(o.status, tail_status::bad_tail_container);
    EXPECT_EQ(o.offset, tail_at);
    EXPECT_EQ(o.objects, everything(f));
  }
  {
    tail_file_options to;
    to.final_region = cut_at({10});
    const tail_file f(to);
    ASSERT_EQ(blfx::test::read_le(f.bytes(), 0x54, 4), 188u);
    blfx::test::blf_builder b = f.builder;
    b.put_u32(0x54, 188 - 8);
    std::vector<std::byte> cut = b.bytes();
    cut.resize(cut.size() - 8);
    const auto o = read(cut);
    EXPECT_EQ(o.status, tail_status::bad_final_container);
    EXPECT_EQ(o.offset, final_at);
  }
}

// A container written without its pad, the next one at its unpadded end:
// the tail region cut 30 + 86, the first container (osz 62) with no pad, so
// the second starts at 488 + 62 and the region is 62 + 120 bytes long. The
// scan of the data takes such a missing pad (format-notes §4); a region
// does not.
TEST(TailHostile, RegionMissingPad) {
  tail_file_options to;
  to.tail_region = cut_at({30});
  to.tail_region->unpadded = 0;
  const tail_file f(to);
  ASSERT_EQ(blfx::test::read_le(f.bytes(), 0x50, 4), 62u + 120u);
  const auto o = read(f.bytes());
  EXPECT_EQ(o.status, tail_status::bad_tail_container);
  EXPECT_EQ(o.offset, tail_at);
  EXPECT_EQ(o.objects, everything(f));
}

// 1 to 15 zero bytes after the region's last container and its pad,
// counted in 0x50 (or 0x54): too few for a container; not taken as stray
// padding, as the scan of the data would take them.
TEST(TailHostile, RegionTrailingZeros) {
  for (std::size_t n = 1; n <= 15; ++n) {
    SCOPED_TRACE(n);
    {
      tail_file_options to;
      to.tail_region = cut_at({30});
      to.tail_region->trailing_zeros = n;
      const tail_file f(to);
      ASSERT_EQ(blfx::test::read_le(f.bytes(), 0x50, 4), 184u + n);
      const auto o = read(f.bytes());
      EXPECT_EQ(o.status, tail_status::bad_tail_container);
      EXPECT_EQ(o.offset, tail_at);
    }
    {
      tail_file_options to;
      to.final_region = cut_at({10});
      to.final_region->trailing_zeros = n;
      const tail_file f(to);
      const auto o = read(f.bytes());
      EXPECT_EQ(o.status, tail_status::bad_final_container);
      EXPECT_EQ(o.offset, final_at);
    }
  }
}

// The region's last container (osz mod 4 = 2) ends at the region's end
// without its pad: the tail region cut 30 + 86, the second container (osz
// 118) unpadded, 0x50 = 64 + 118; the final region cut 10 + 110, its second
// container (osz 142) unpadded at the file's end, 0x54 = 44 + 142.
TEST(TailHostile, RegionLastPadMissing) {
  {
    tail_file_options to;
    to.tail_region = cut_at({30});
    to.tail_region->unpadded = 1;
    const tail_file f(to);
    ASSERT_EQ(blfx::test::read_le(f.bytes(), 0x50, 4), 64u + 118u);
    const auto o = read(f.bytes());
    EXPECT_EQ(o.status, tail_status::bad_tail_container);
    EXPECT_EQ(o.offset, tail_at);
  }
  {
    tail_file_options to;
    to.final_region = cut_at({10});
    to.final_region->unpadded = 1;
    const tail_file f(to);
    ASSERT_EQ(blfx::test::read_le(f.bytes(), 0x54, 4), 44u + 142u);
    const auto o = read(f.bytes());
    EXPECT_EQ(o.status, tail_status::bad_final_container);
    EXPECT_EQ(o.offset, final_at);
  }
}

// The containers' sizes step past the region's end: the tail region cut 30
// + 86, the second container's size field edited to 0xFFFFFFF0 (its step,
// summed in 64 bits, passes the region's and the file's end).
TEST(TailHostile, RegionWalkOverruns) {
  tail_file_options to;
  to.tail_region = cut_at({30});
  const tail_file f(to);
  const auto o = read(patched(f, tail_at + 64 + 8, 0xFFFFFFF0u, 4));
  EXPECT_EQ(o.status, tail_status::bad_tail_container);
  EXPECT_EQ(o.offset, tail_at);
}

// 0x50 = 0 with 0x48 at a container boundary (the end of the data, which is
// the file's end, 0x54 = 0): a region holds at least one container, so no
// empty tail is accepted at any boundary the walk reaches.
TEST(TailHostile, EmptyTailRegion) {
  const tail_file f;
  blfx::test::blf_builder b = f.builder;
  b.set_tail_pointers(tail_at, 0, 0);
  b.put_u64(0x10, tail_at);
  std::vector<std::byte> cut = b.bytes();
  cut.resize(tail_at);
  const auto o = read(cut);
  EXPECT_EQ(o.status, tail_status::bad_tail_container);
  EXPECT_EQ(o.offset, tail_at);
  EXPECT_FALSE(o.error);
  EXPECT_EQ(o.objects, f.data);
}

// An object split between the tail region and the final region: the tail
// region holds the first type-115 object and the second one's first 20
// bytes, the final region the second one's other 40 bytes and then the two
// attributes. Each region is framed on its own and must end at an object
// boundary: bad_tail_container.
TEST(TailHostile, ObjectAcrossRegionBoundary) {
  const tail_file plain;
  std::vector<std::byte> tp = plain.tail[0];
  tp.insert(tp.end(), plain.tail[1].begin(), plain.tail[1].begin() + 20);
  std::vector<std::byte> fp(plain.tail[1].begin() + 20, plain.tail[1].end());
  blfx::test::append(fp, plain.attributes[0]);
  blfx::test::append(fp, plain.attributes[1], 2);
  tail_file_options to;
  to.tail_payload = tp;
  to.final_payload = fp;
  const tail_file f(to);
  const auto o = read(f.bytes());
  EXPECT_EQ(o.status, tail_status::bad_tail_container);
  EXPECT_EQ(o.offset, tail_at);
}

// The final region's second attribute cut by the region's (and the file's)
// end: the final region holds the first attribute and the second one's
// first 30 bytes, in two containers.
TEST(TailHostile, ObjectCutByFinalEnd) {
  const tail_file plain;
  std::vector<std::byte> fp = plain.attributes[0];
  fp.insert(fp.end(), plain.attributes[1].begin(), plain.attributes[1].begin() + 30);
  tail_file_options to;
  to.final_payload = fp;
  to.final_region = cut_at({60});
  const tail_file f(to);
  const auto o = read(f.bytes());
  EXPECT_EQ(o.status, tail_status::bad_final_container);
  EXPECT_EQ(o.offset, final_at);
}

// Zero bytes after a region's last object: up to 15 end the region cleanly
// (too few for an object header), 16 or more are read as an object header
// without its signature and refuse the region (format-notes §15, checks 5
// and 7). Each region is cut so that the zeros are a container of their
// own, or follow the last object inside its container.
TEST(TailHostile, ZerosAfterRegionsLastObject) {
  const tail_file plain;
  std::vector<std::byte> tp;
  blfx::test::append(tp, plain.tail[0]);
  blfx::test::append(tp, plain.tail[1]);
  std::vector<std::byte> fp;
  blfx::test::append(fp, plain.attributes[0]);
  blfx::test::append(fp, plain.attributes[1], 2);  // osz 58: its 2 pad bytes, then the zeros
  for (const std::size_t z : {std::size_t{8}, std::size_t{15}, std::size_t{16}, std::size_t{24}}) {
    for (const bool own_container : {true, false}) {
      SCOPED_TRACE(::testing::Message() << "zeros " << z << " own container " << own_container);
      const tail_status want_tail = z < 16 ? tail_status::valid : tail_status::bad_tail_container;
      const tail_status want_final = z < 16 ? tail_status::valid : tail_status::bad_final_container;
      {
        std::vector<std::byte> payload = tp;
        payload.resize(payload.size() + z, std::byte{0});
        tail_file_options to;
        to.tail_payload = payload;
        to.tail_region = cut_at({own_container ? tp.size() : std::size_t{56}});
        const tail_file f(to);
        const auto o = read(f.bytes());
        EXPECT_EQ(o.status, want_tail);
        if (z >= 16) {
          EXPECT_EQ(o.offset, tail_at);
        }
      }
      {
        std::vector<std::byte> payload = fp;
        payload.resize(payload.size() + z, std::byte{0});
        tail_file_options to;
        to.final_payload = payload;
        to.final_region = cut_at({own_container ? fp.size() : std::size_t{60}});
        const tail_file f(to);
        const auto o = read(f.bytes());
        EXPECT_EQ(o.status, want_final);
        if (z >= 16) {
          EXPECT_EQ(o.offset, final_at);
        }
      }
    }
  }
}

// 0x50 or 0x54 near the top of 32 bits: 0x48 + 0x50 and 0x48 + 0x50 + 0x54
// are summed in 64 bits, never wrapped. 0x50 = 0xFFFFFFF0: 488 + 0x50 lies
// past the file (out of range; in 32 bits it would wrap to 472). 0x54 =
// 0xFFFFFFF0 with 0x50 right: 636 + 0x54 is neither the file's size nor
// 636 the file's end (size_mismatch).
TEST(TailHostile, RegionSumsNearU32Limit) {
  const tail_file f;
  const auto tail = read(patched(f, 0x50, 0xFFFFFFF0u, 4));
  EXPECT_EQ(tail.status, tail_status::offset_out_of_range);
  EXPECT_EQ(tail.offset, tail_at);
  EXPECT_EQ(tail.objects, everything(f));
  const auto fin = read(patched(f, 0x54, 0xFFFFFFF0u, 4));
  EXPECT_EQ(fin.status, tail_status::size_mismatch);
  EXPECT_EQ(fin.offset, final_at);
  EXPECT_EQ(fin.objects, everything(f));
}
