// Writing objects through the C interface, from inside (internal API: a
// static blfx only; docs/format-notes.md §18): the conversion writes the
// signature and type number the caller checked, not what the structure
// holds, and a type-118 text whose exact converted size passes the 64 MiB
// the reader takes is refused before the writer's fallback buffer grows. The
// disk form is built straight into the current container (or the writer's
// fallback buffer), which holds an earlier container's bytes: none of them
// reaches the object or its inner pad, whose fixed part is zeroed and whose
// parts cover the rest of it; a conversion that writes fewer units than
// were counted, or any refused build, writes nothing. A fixed-size object is
// copied once: a copy whose header the caller changed after the first read
// is refused, and a change after the copy reaches nothing.
#include "api/writer_access.hpp"
#include "cabi/handles.hpp"
#include "cabi/memory_form.hpp"

#include "blf_builder.hpp"
#include "cabi_files.hpp"
#include "writer_helpers.hpp"

#include <blfx/binlog_compat.h>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace {

using blfx::test::narrow;
using blfx::test::scratch_dir;

std::uint32_t le32(const std::vector<std::byte>& v, std::size_t at) {
  std::uint32_t r = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    r |= std::to_integer<std::uint32_t>(v[at + i]) << (8 * i);
  }
  return r;
}

// Every object of the file at `p`, as bytes, read with blfx's C++ reader.
std::vector<std::vector<std::byte>> objects_of(const std::filesystem::path& p) {
  auto r = blfx::reader::open(p);
  if (!r) {
    ADD_FAILURE() << r.error().message;
    return {};
  }
  std::vector<std::vector<std::byte>> out;
  for (;;) {
    auto next = r.value().next();
    if (!next) {
      ADD_FAILURE() << next.error().message;
      return out;
    }
    if (!next.value()) {
      return out;
    }
    const auto b = next.value()->bytes();
    out.emplace_back(b.begin(), b.end());
  }
}

// The bytes of the file at `p`.
std::vector<std::byte> file_bytes(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  const std::vector<char> chars((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  std::vector<std::byte> out(chars.size());
  for (std::size_t i = 0; i < chars.size(); ++i) {
    out[i] = static_cast<std::byte>(chars[i]);
  }
  return out;
}

// The offsets of `layout`'s fixed part its disk form holds as zero: every
// byte no member that is not a pointer covers (pointer slots, alignment
// gaps, tail padding).
std::vector<std::size_t> zero_written_offsets(const blfx::detail::cabi::memory_layout& layout) {
  std::vector<bool> covered(layout.start, false);
  for (const blfx::detail::member_row& r : layout.members) {
    if (r.kind == blfx::detail::member_kind::pointer) {
      continue;
    }
    for (std::uint32_t k = 0; k < r.size && r.disk_offset + k < layout.start; ++k) {
      covered[r.disk_offset + k] = true;
    }
  }
  std::vector<std::size_t> out;
  for (std::size_t i = 0; i < covered.size(); ++i) {
    if (!covered[i]) {
      out.push_back(i);
    }
  }
  return out;
}

VBLAppText app_text(char* text, std::uint32_t length) {
  VBLAppText s;
  std::memset(&s, 0, sizeof s);
  s.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
  s.mHeader.mBase.mHeaderSize = 32;
  s.mHeader.mBase.mHeaderVersion = 1;
  s.mHeader.mBase.mObjectSize = sizeof s;
  s.mHeader.mBase.mObjectType = BL_OBJ_TYPE_APP_TEXT;
  s.mHeader.mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS;
  s.mHeader.mObjectTimeStamp = 1000;
  s.mSource = 0x11111111u;
  s.mReserved = 0x22222222u;
  s.mText = text;
  s.mTextLength = length;
  return s;
}

VBLGlobalMarker global_marker(char* group, char* marker, char* description) {
  VBLGlobalMarker s;
  std::memset(&s, 0, sizeof s);
  s.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
  s.mHeader.mBase.mHeaderSize = 32;
  s.mHeader.mBase.mHeaderVersion = 1;
  s.mHeader.mBase.mObjectSize = sizeof s;
  s.mHeader.mBase.mObjectType = BL_OBJ_TYPE_GLOBAL_MARKER;
  s.mHeader.mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS;
  s.mHeader.mObjectTimeStamp = 2000;
  s.mCommentedEventType = 0x33333333u;
  s.mForegroundColor = 0x44444444u;
  s.mBackgroundColor = 0x55555555u;
  s.mIsRelocatable = 1;
  s.mGroupName = group;
  s.mGroupNameLength = 1;
  s.mMarkerName = marker;
  s.mMarkerNameLength = 2;
  s.mDescription = description;
  s.mDescriptionLength = 1;
  return s;
}

VBLTestStructure test_structure(wchar_t* text, std::uint32_t length) {
  VBLTestStructure s;
  std::memset(&s, 0, sizeof s);
  s.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
  s.mHeader.mBase.mHeaderSize = 32;
  s.mHeader.mBase.mHeaderVersion = 1;
  s.mHeader.mBase.mObjectSize = sizeof s;
  s.mHeader.mBase.mObjectType = BL_OBJ_TYPE_TEST_STRUCTURE;
  s.mText = text;
  s.mTextLength = length;
  return s;
}

// A converter that writes one unit less than the text holds (and reports
// what it wrote): a text that changed between counting and converting.
std::uint64_t one_unit_short(blfx::detail::wide_units in, int to_width, std::span<std::byte> out) noexcept {
  const std::size_t unit = to_width == 4 ? 4 : 2;
  if (out.size() < unit) {
    return 0;
  }
  return blfx::detail::convert_into(in, to_width, out.first(out.size() - unit));
}

// The signature and the type number come from the values the caller
// checked ("LOBJ", the layout's number), whatever the structure holds by
// the time the conversion copies its members: here a garbage signature and
// type 9 in a structure converted with type 8's layout.
TEST(CabiWriteInternal, SignatureAndTypeWrittenAsChecked) {
  const blfx::detail::cabi::memory_layout* layout = blfx::detail::cabi::find_memory_layout(8);
  ASSERT_NE(layout, nullptr);
  VBLEnvironmentVariable s;
  std::memset(&s, 0, sizeof s);
  s.mHeader.mBase.mSignature = 0x11223344u;
  s.mHeader.mBase.mHeaderSize = 32;
  s.mHeader.mBase.mHeaderVersion = 1;
  s.mHeader.mBase.mObjectSize = sizeof s;
  s.mHeader.mBase.mObjectType = 9;
  static const char name[3] = {'a', 'b', 'c'};
  s.mName = const_cast<char*>(name);
  s.mNameLength = 3;
  const auto plan = blfx::detail::cabi::plan_disk_form(*layout, reinterpret_cast<const unsigned char*>(&s), 2,
                                                       blfx::reader_options{}.max_object_size);
  ASSERT_TRUE(plan.has_value());
  ASSERT_EQ(plan->size, 48u + 3u);
  std::vector<std::byte> out(static_cast<std::size_t>(plan->size), std::byte{0xEE});
  ASSERT_TRUE(blfx::detail::cabi::fill_disk_form(*plan, *layout, reinterpret_cast<const unsigned char*>(&s), out));
  EXPECT_EQ(le32(out, 0), 0x4A424F4Cu);
  EXPECT_EQ(le32(out, 8), 51u);
  EXPECT_EQ(le32(out, 12), 8u);
}

// Type 118's text converted from 4-byte wchar_t (Linux) to the disk width
// 2: astral characters (U+1F600) whose 2-bytes-a-unit lower bound fits in
// 64 MiB but whose exact size, 4 bytes each on disk, passes it. The write
// returns 0, writes nothing, and the writer's fallback buffer has not grown
// past 64 MiB (the exact size is checked after counting, before the buffer
// is sized). About 64 MiB of wchar_t.
TEST(CabiWriteInternal, TestStructureConvertedSizeAboveLimitRefused) {
  if constexpr (sizeof(wchar_t) != 4) {
    GTEST_SKIP() << "wchar_t is 2 bytes here: type 118's text is copied, not converted";
  } else {
    const std::uint64_t limit = blfx::reader_options{}.max_object_size;
    constexpr std::uint64_t start = 60;  // type 118's disk fixed part
    const std::uint64_t n = (limit - start) / 4 + 1;  // the fewest units whose exact size passes the limit
    ASSERT_GT(start + 4 * n, limit);
    ASSERT_LE(start + 2 * n, limit);  // the lower bound passes
    std::vector<wchar_t> text(static_cast<std::size_t>(n), static_cast<wchar_t>(0x1F600));

    VBLTestStructure s;
    std::memset(&s, 0, sizeof s);
    s.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
    s.mHeader.mBase.mHeaderSize = 32;
    s.mHeader.mBase.mHeaderVersion = 1;
    s.mHeader.mBase.mObjectSize = sizeof s;
    s.mHeader.mBase.mObjectType = BL_OBJ_TYPE_TEST_STRUCTURE;
    s.mHeader.mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS;
    s.mText = text.data();
    s.mTextLength = static_cast<uint32_t>(n);

    scratch_dir dir;
    const auto path = dir / "w.blf";
    BLHANDLE h = BLCreateFile(narrow(path).c_str(), 0x40000000u);
    ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLWriteObject(h, reinterpret_cast<VBLObjectHeaderBase*>(&s)), 0);
    {
      blfx::detail::cabi::handle_entry* const entry = blfx::detail::cabi::registry().find(h);
      ASSERT_NE(entry, nullptr);
      const std::lock_guard lock(entry->mutex);
      ASSERT_TRUE(entry->write.has_value());
      EXPECT_LE(blfx::detail::writer_access::fallback_capacity(*entry->write), limit);
    }
    ASSERT_EQ(BLCloseHandle(h), 1);

    auto r = blfx::reader::open(path);
    ASSERT_TRUE(r) << r.error().message;
    auto next = r.value().next();
    ASSERT_TRUE(next) << next.error().message;
    EXPECT_FALSE(static_cast<bool>(next.value()));  // the file holds no object
  }
}

// find_memory_layout() finds a layout for the converted types and for no
// other number: 6 to 9, 32, 33, 65, 69, 71, 72, 76 to 81, 83 to 85, 92,
// 93, 96, 97, 102, 118 to 123, 128, 139 and 140 (docs/format-notes.md §11, §18),
// each layout its own type's; every number below 65536 is asked, the last
// entry and the numbers past it included, then the largest 32-bit ones.
TEST(CabiWriteInternal, LayoutFoundForTheConvertedTypesOnly) {
  const std::set<std::uint32_t> converted = {6,  7,  8,  9,  32, 33, 65, 69, 71, 72, 76,  77,  78,  79,  80,  81,
                                             83, 84, 85, 92, 93, 96, 97, 102, 118, 119, 120, 121, 122, 123, 128,
                                             139, 140};
  std::size_t found = 0;
  const auto check = [&](std::uint32_t n) {
    const blfx::detail::cabi::memory_layout* layout = blfx::detail::cabi::find_memory_layout(n);
    EXPECT_EQ(layout != nullptr, converted.count(n) == 1) << n;
    if (layout != nullptr) {
      EXPECT_EQ(layout->number, n);
      ++found;
    }
  };
  for (std::uint32_t n = 0; n < 0x10000u; ++n) {
    check(n);
  }
  for (const std::uint32_t n : {0x10000u, 0x7FFFFFFFu, 0x80000000u, 0x80000080u, 0xFFFFFF80u, 0xFFFFFFFFu}) {
    check(n);
  }
  EXPECT_EQ(found, converted.size());
}

// A handle whose first container was filled with type-65 objects of 0xFF
// text, then ended (BLFlushFileBuffers bit 0), and the file it wrote.
struct dirty_handle {
  BLHANDLE h = BLINVALID_HANDLE_VALUE;
  std::size_t ff_objects = 0;
};

constexpr std::uint32_t ff_text_length = 1000;  // each 0xFF object: 48 + 1000 bytes, no inner pad

// Writes `count` type-65 objects of 0xFF text on `h`, then ends the
// container. They fill most of it: 120 x 1048 = 125,760 of 131,072 bytes.
void fill_with_ff(BLHANDLE h, std::size_t count = 120) {
  std::vector<char> text(ff_text_length);
  std::memset(text.data(), 0xFF, text.size());
  VBLAppText ff = app_text(text.data(), ff_text_length);
  for (std::size_t i = 0; i < count; ++i) {
    ASSERT_EQ(BLWriteObject(h, reinterpret_cast<VBLObjectHeaderBase*>(&ff)), 1);
  }
  ASSERT_EQ(BLFlushFileBuffers(h, 1), 1);
}

// The type-96 object below: 72 + 1 + 2 + 2 = 77 bytes, so its type's inner
// pad is 1 byte (77 mod 4).
constexpr std::uint64_t marker_size = 77;

// A type-96 object is built straight into the second container, over the
// first container's bytes: 96's fixed part has zero bytes (pointer slots,
// gaps) where the 0xFF text lay, and its inner pad falls on 0xFF text too.
// The file holds the object, and its pad, exactly as a fresh handle writes
// them (docs/format-notes.md §7, §18: every other byte of the fixed part
// zero; the pad zero).
TEST(CabiWriteInternal, EarlierContainerBytesNeverReachTheNextObject) {
  const blfx::detail::cabi::memory_layout* text_layout = blfx::detail::cabi::find_memory_layout(65);
  const blfx::detail::cabi::memory_layout* marker_layout = blfx::detail::cabi::find_memory_layout(96);
  ASSERT_NE(text_layout, nullptr);
  ASSERT_NE(marker_layout, nullptr);
  const std::size_t text_start = text_layout->start;  // 48
  const std::size_t text_end = text_start + ff_text_length;
  std::vector<std::size_t> overlap;
  for (const std::size_t z : zero_written_offsets(*marker_layout)) {
    if (z >= text_start && z < text_end) {
      overlap.push_back(z);
    }
  }
  ASSERT_FALSE(overlap.empty()) << "type 96 writes no zero byte where type 65's text lies";
  ASSERT_GE(marker_size, text_start);  // the pad byte (offset 77) lies on the text too

  char group[1] = {'g'};
  char marker[2] = {'m', 'k'};
  char description[2] = {'d', 'e'};
  VBLGlobalMarker second = global_marker(group, marker, description);
  second.mDescriptionLength = 2;

  scratch_dir dir;
  std::vector<std::byte> alone;  // the fresh handle's payload: the object and its pad
  {
    const auto path = dir / "alone.blf";
    BLHANDLE h = BLCreateFile(narrow(path).c_str(), 0x40000000u);
    ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLWriteObject(h, reinterpret_cast<VBLObjectHeaderBase*>(&second)), 1);
    ASSERT_EQ(BLCloseHandle(h), 1);
    const auto walked = blfx::test::walk_file(blfx::test::data_region(file_bytes(path)));
    ASSERT_TRUE(walked.clean) << walked.problem;
    ASSERT_EQ(walked.containers.size(), 1u);
    alone = walked.containers[0].payload;
  }
  ASSERT_EQ(alone.size(), marker_size + 1);
  for (const std::size_t z : overlap) {
    EXPECT_EQ(alone[z], std::byte{0}) << z;
  }
  EXPECT_EQ(alone[marker_size], std::byte{0});

  const auto path = dir / "after.blf";
  BLHANDLE h = BLCreateFile(narrow(path).c_str(), 0x40000000u);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  fill_with_ff(h);
  EXPECT_EQ(BLWriteObject(h, reinterpret_cast<VBLObjectHeaderBase*>(&second)), 1);
  ASSERT_EQ(BLCloseHandle(h), 1);
  const auto walked = blfx::test::walk_file(blfx::test::data_region(file_bytes(path)));
  ASSERT_TRUE(walked.clean) << walked.problem;
  ASSERT_EQ(walked.containers.size(), 2u);
  // The precondition: the object is the first of the second container, and
  // the first container's bytes under its zero bytes and its pad are 0xFF.
  const std::vector<std::byte>& first = walked.containers[0].payload;
  ASSERT_GT(first.size(), marker_size);
  for (const std::size_t z : overlap) {
    ASSERT_EQ(first[z], std::byte{0xFF}) << z;
  }
  ASSERT_EQ(first[marker_size], std::byte{0xFF});
  EXPECT_EQ(walked.containers[1].payload, alone);
  EXPECT_EQ(objects_of(path).size(), 121u);
}

// place_converted takes a conversion only when it writes exactly the units
// planned for its destination: the real conversion does; one that writes a
// unit less (the text changed since it was counted) is refused.
TEST(CabiWriteInternal, PlaceConvertedRefusesAShortConversion) {
  const std::vector<wchar_t> text = {L'a', L'b', L'c'};
  const blfx::detail::wide_units units{
      std::span<const std::byte>(reinterpret_cast<const std::byte*>(text.data()), text.size() * sizeof(wchar_t)),
      static_cast<int>(sizeof(wchar_t))};
  for (const int width : {2, 4}) {
    SCOPED_TRACE(width);
    std::vector<std::byte> dest(text.size() * static_cast<std::size_t>(width), std::byte{0xEE});
    EXPECT_TRUE(blfx::detail::cabi::place_converted(dest, units, width));
    EXPECT_EQ(dest[0], std::byte{'a'});
    EXPECT_EQ(dest[dest.size() - static_cast<std::size_t>(width)], std::byte{'c'});
    std::vector<std::byte> shorter(dest.size(), std::byte{0xEE});
    EXPECT_FALSE(blfx::detail::cabi::place_converted(shorter, units, width, &one_unit_short));
  }
}

// The fill refuses a type-118 object whose text converts to fewer units
// than were counted (the width the conversion runs at is the one that
// differs from wchar_t's): BLWriteObject then writes nothing. The same plan
// filled with the real conversion is taken, and so is a span of exactly the
// planned size only.
TEST(CabiWriteInternal, FillDiskFormRefusesAShortConversion) {
  const blfx::detail::cabi::memory_layout* layout = blfx::detail::cabi::find_memory_layout(118);
  ASSERT_NE(layout, nullptr);
  const int width = sizeof(wchar_t) == 4 ? 2 : 4;  // a conversion on every platform
  wchar_t text[3] = {L'x', L'y', L'z'};
  VBLTestStructure s = test_structure(text, 3);
  const auto* const object = reinterpret_cast<const unsigned char*>(&s);
  const std::uint64_t limit = blfx::reader_options{}.max_object_size;
  const auto plan = blfx::detail::cabi::plan_disk_form(*layout, object, width, limit);
  ASSERT_TRUE(plan.has_value());
  EXPECT_EQ(plan->size, layout->start + 3u * static_cast<std::uint32_t>(width));
  std::vector<std::byte> out(static_cast<std::size_t>(plan->size));
  ASSERT_TRUE(blfx::detail::cabi::fill_disk_form(*plan, *layout, object, out));
  EXPECT_EQ(le32(out, 8), plan->size);
  EXPECT_FALSE(blfx::detail::cabi::fill_disk_form(*plan, *layout, object, out, &one_unit_short));
  std::vector<std::byte> longer(out.size() + 1);
  EXPECT_FALSE(blfx::detail::cabi::fill_disk_form(*plan, *layout, object, longer));
  std::vector<std::byte> shorter(out.size() - 1);
  EXPECT_FALSE(blfx::detail::cabi::fill_disk_form(*plan, *layout, object, shorter));
}

// A planned type-118 object and the conversion its fill runs with.
struct planned_fill {
  const blfx::detail::cabi::disk_plan* plan;
  const blfx::detail::cabi::memory_layout* layout;
  const unsigned char* object;
  blfx::detail::cabi::convert_fn convert;

  static bool run(const void* context, std::span<std::byte> out) noexcept {
    const auto* f = static_cast<const planned_fill*>(context);
    return blfx::detail::cabi::fill_disk_form(*f->plan, *f->layout, f->object, out, f->convert);
  }
};

// The real fill refusing in place: a type-118 object whose conversion comes
// up one unit short (through BLWriteObject only a caller changing the text
// during the call can cause it) is built straight into the second
// container, over the first container's 0xFF text, and refused
// (errc::invalid_object); then a type-96 object is written on the handle.
// The file is the one the same handle writes without the refused call.
TEST(CabiWriteInternal, RefusedFillInPlaceWritesNothing) {
  const blfx::detail::cabi::memory_layout* text_layout = blfx::detail::cabi::find_memory_layout(118);
  ASSERT_NE(text_layout, nullptr);
  const int width = sizeof(wchar_t) == 4 ? 2 : 4;  // a conversion on every platform
  std::vector<wchar_t> text(20, L'q');
  VBLTestStructure refused = test_structure(text.data(), static_cast<uint32_t>(text.size()));
  const auto* const refused_bytes = reinterpret_cast<const unsigned char*>(&refused);
  const auto plan = blfx::detail::cabi::plan_disk_form(*text_layout, refused_bytes, width,
                                                       blfx::reader_options{}.max_object_size);
  ASSERT_TRUE(plan.has_value());
  const planned_fill fill{&*plan, text_layout, refused_bytes, &one_unit_short};

  char group[1] = {'g'};
  char marker[2] = {'m', 'k'};
  char description[1] = {'d'};
  VBLGlobalMarker good = global_marker(group, marker, description);

  scratch_dir dir;
  std::vector<std::vector<std::byte>> files;
  for (const bool with_refused : {false, true}) {
    SCOPED_TRACE(with_refused);
    const auto path = dir / (with_refused ? "refused.blf" : "plain.blf");
    BLHANDLE h = BLCreateFile(narrow(path).c_str(), 0x40000000u);
    ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
    fill_with_ff(h);
    if (with_refused) {
      blfx::detail::cabi::handle_entry* const entry = blfx::detail::cabi::registry().find(h);
      ASSERT_NE(entry, nullptr);
      const std::lock_guard lock(entry->mutex);
      ASSERT_TRUE(entry->write.has_value());
      // In place: the first container is written whole and the second is
      // empty, so the object would be its first.
      ASSERT_EQ(entry->write->statistics().uncompressed_size, 144u + 32u + 120u * 1048u);
      const auto r = blfx::detail::writer_access::write_disk_form(*entry->write, plan->size,
                                                                  {&fill, &planned_fill::run});
      ASSERT_FALSE(r.has_value());
      EXPECT_EQ(r.error().code, blfx::errc::invalid_object);
    }
    EXPECT_EQ(BLWriteObject(h, reinterpret_cast<VBLObjectHeaderBase*>(&good)), 1);
    ASSERT_EQ(BLCloseHandle(h), 1);
    files.push_back(file_bytes(path));
  }
  EXPECT_EQ(files[0], files[1]);
}

// A fill that writes a header write(object_view) would take ("LOBJ", header
// size 32, version 1, the span's size, type 65), 0xEE over the rest, and
// refuses the object.
bool refusing_fill(const void*, std::span<std::byte> out) noexcept {
  std::memset(out.data(), 0xEE, out.size());
  const auto put = [&](std::size_t at, std::uint64_t v, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) {
      out[at + i] = static_cast<std::byte>((v >> (8 * i)) & 0xFF);
    }
  };
  put(0, 0x4A424F4Cu, 4);
  put(4, 32, 2);
  put(6, 1, 2);
  put(8, out.size(), 4);
  put(12, 65, 4);
  return false;
}

// The window between BLWriteObject's first read of a fixed-size object's
// header and the writer's one copy of it (write_given's copy seam): the
// change the caller makes to its object, before or after the copy.
struct race_state {
  std::byte* object = nullptr;
  int change = 0;
  bool after = false;
};
race_state race;

constexpr int changes_refused = 6;  // changes 0 to 5 refuse a copy that has them
constexpr int changes = 8;

void put32(std::byte* o, std::size_t at, std::uint32_t v) {
  for (std::size_t i = 0; i < 4; ++i) {
    o[at + i] = static_cast<std::byte>((v >> (8 * i)) & 0xFF);
  }
}

void change_object(std::byte* o, int change) {
  switch (change) {
    case 0: o[0] = std::byte{'X'}; break;    // the signature
    case 1: put32(o, 8, 57 + 4); break;      // the size field, larger
    case 2: put32(o, 8, 57 - 4); break;      // the size field, smaller
    case 3: put32(o, 12, 65); break;         // a converted (and padded) type
    case 4: put32(o, 12, 10); break;         // a log container
    case 5: put32(o, 12, 87); break;         // another type that is not converted
    case 6: put32(o, 24, 0x01020304); break; // the timestamp
    default: o[40] ^= std::byte{0x5A}; break; // a body byte
  }
}

void racing_copy(void* out, const void* in, std::size_t n) noexcept {
  if (!race.after) {
    change_object(race.object, race.change);
  }
  std::memcpy(out, in, n);
  if (race.after) {
    change_object(race.object, race.change);
  }
}

// A fixed-size object (type 86, 57 bytes) that the caller changes between
// BLWriteObject's first read of its header and the writer's copy: a copy
// whose signature, size field or type is not the first read's is refused
// (false, nothing written; a type changed to a converted one would put the
// caller's pointer values on disk); a change to another byte is written as
// the copy found it. A change after the copy reaches nothing: the object,
// its inner pad and the header's last object time are the copy's (the
// object written is the file's last). A refused write leaves the writer
// usable: a later object is written. In place, in place after a larger one,
// and in the fallback buffer;
// each file equals the one written without the race (docs/format-notes.md
// §18).
TEST(CabiWriteInternal, FixedObjectChangedAroundTheCopy) {
  blfx::test::object_options timed;
  timed.timestamp = 5'000'000'000;  // 5 s, in nanoseconds (flags 2)
  const std::vector<std::byte> original = blfx::test::make_object(86, 57, 7, timed);
  const std::vector<std::byte> larger = blfx::test::make_object(86, 300, 4, timed);
  const auto last_object_time = [](const std::vector<std::byte>& file) {
    return blfx::test::time_text(blfx::test::read_time(file, 0x38));
  };
  // 0: the writer's first object, built in the container; 1: one after a
  // larger one, with room left (as nearly every object is written); 2: one
  // that goes to the fallback buffer.
  for (const int way : {0, 1, 2}) {
    for (const bool after : {false, true}) {
      for (int change = 0; change < changes; ++change) {
        SCOPED_TRACE(::testing::Message() << "way " << way << " after " << after << " change " << change);
        const bool refused = !after && change < changes_refused;
        std::vector<std::byte> expected_object = original;
        if (!after) {
          change_object(expected_object.data(), change);
        }
        std::vector<std::vector<std::byte>> files;
        for (const bool raced : {false, true}) {
          blfx::writer_options o;
          o.compression_level = 0;
          o.measurement_start = blfx::system_time{2026, 12, 1, 7, 10, 0, 0, 0};
          auto s = blfx::test::make_sink_writer(o);
          if (way == 1) {
            ASSERT_TRUE(blfx::detail::cabi::write_given(
                *s, reinterpret_cast<const unsigned char*>(larger.data()), 300, 86));
          } else if (way == 2) {
            // 40 bytes of room left: the 57-byte object goes to the
            // writer's fallback buffer.
            ASSERT_TRUE(blfx::test::write_bytes(*s, blfx::test::make_object(86, 131072 - 40, 1)).has_value());
          }
          std::vector<std::byte> object = original;
          const auto* const bytes = reinterpret_cast<const unsigned char*>(object.data());
          if (raced) {
            race = race_state{object.data(), change, after};
            EXPECT_EQ(blfx::detail::cabi::write_given(*s, bytes, 57, 86, &racing_copy), !refused);
            race = race_state{};
          } else if (!refused) {
            ASSERT_TRUE(blfx::test::write_bytes(*s, expected_object).has_value());
          }
          if (refused) {
            ASSERT_TRUE(blfx::test::write_bytes(*s, blfx::test::make_object(86, 56, 2)).has_value());
          }
          ASSERT_TRUE(s->close().has_value());
          files.push_back(s.bytes());
        }
        EXPECT_EQ(files[0], files[1]);
        if (after && change == 6) {
          // The header's last object time follows the timestamp: the changed
          // object, written, gives another one.
          blfx::writer_options o;
          o.compression_level = 0;
          o.measurement_start = blfx::system_time{2026, 12, 1, 7, 10, 0, 0, 0};
          auto t = blfx::test::make_sink_writer(o);
          std::vector<std::byte> changed = original;
          change_object(changed.data(), change);
          ASSERT_TRUE(blfx::test::write_bytes(*t, changed).has_value());
          ASSERT_TRUE(t->close().has_value());
          EXPECT_NE(last_object_time(t.bytes()), last_object_time(files[1]));
        }
      }
    }
  }
}

// A refused fill writes nothing (errc::invalid_object), in place and when
// the object does not fit the container (built in the writer's fallback
// buffer), and the writer goes on: the file equals the one written without
// the refused call.
TEST(CabiWriteInternal, RefusedFillWritesNothing) {
  for (const bool in_place : {true, false}) {
    SCOPED_TRACE(in_place);
    std::vector<std::vector<std::byte>> files;
    for (const bool with_refused : {false, true}) {
      blfx::writer_options o;
      o.compression_level = 0;
      auto s = blfx::test::make_sink_writer(o);
      if (!in_place) {
        // 100 bytes of room left: the 200-byte object goes to the fallback.
        ASSERT_TRUE(blfx::test::write_bytes(*s, blfx::test::make_object(86, 131072 - 100, 1)).has_value());
      }
      if (with_refused) {
        const auto r = blfx::detail::writer_access::write_disk_form(*s, 200, {nullptr, &refusing_fill});
        ASSERT_FALSE(r.has_value());
        EXPECT_EQ(r.error().code, blfx::errc::invalid_object);
      }
      ASSERT_TRUE(blfx::test::write_bytes(*s, blfx::test::make_object(86, 56, 2)).has_value());
      ASSERT_TRUE(s->close().has_value());
      files.push_back(s.bytes());
    }
    EXPECT_EQ(files[0], files[1]);
  }
}

// place_parts writes the parts back to back from the fixed part's end and
// returns where the last ends: here three parts of 1, 3 and 5 bytes after
// a 72-byte fixed part, and an empty one between them; every byte of the
// parts is a part's.
TEST(CabiWriteInternal, PlacePartsEndsWhereTheLastPartEnds) {
  const unsigned char a[1] = {1};
  const unsigned char b[3] = {2, 3, 4};
  const unsigned char c[5] = {5, 6, 7, 8, 9};
  std::vector<blfx::detail::cabi::disk_part> parts(4);
  parts[0] = {a, 1, 1, 1};
  parts[1] = {nullptr, 0, 0, 0};
  parts[2] = {b, 3, 3, 3};
  parts[3] = {c, 5, 5, 5};
  std::vector<std::byte> out(72 + 9, std::byte{0xEE});
  const std::optional<std::uint64_t> at = blfx::detail::cabi::place_parts(parts, 72, false, 2, out);
  ASSERT_TRUE(at.has_value());
  EXPECT_EQ(*at, 81u);
  for (std::size_t i = 0; i < 9; ++i) {
    EXPECT_EQ(out[72 + i], static_cast<std::byte>(i + 1)) << i;
  }
  EXPECT_EQ(out[71], std::byte{0xEE});
}

// Little-endian `value` into `width` bytes of `out` at `at`.
void put_le_bytes(unsigned char* out, std::size_t at, std::uint64_t value, std::size_t width) {
  for (std::size_t i = 0; i < width; ++i) {
    out[at + i] = static_cast<unsigned char>((value >> (8 * i)) & 0xFFu);
  }
}

// Byte identity of every converted type's disk form with the form its rows
// give member by member (docs/format-notes.md §11, §18): a structure whose
// every byte is non-zero and differs from its neighbours (gaps, pointer
// bytes and tail padding included; the header size and version are filler,
// which the C write does not check), each part 3 units long, is written
// with BLWriteObject after an earlier container of 0xFF text; a second file
// gets, through the writer's raw write, the disk form this test builds
// from the rows: the fixed part zero, each member that is not a pointer or a
// length copied from the structure, "LOBJ", the type and the size, the
// structure length 30 (types 120 to 123), the static size (version-3
// types), the length members, then the parts. The two closed files, tail
// and final regions included, are equal byte for byte: a member the fill
// leaves out, or a gap or pointer slot it copies, makes them differ. A run
// widened onto a length member, the static size (+20) or the structure
// length (+32) is written over after the copies and does not show here:
// the static_assert on the runs in memory_form.cpp refuses it at build
// time.
TEST(CabiWriteInternal, ConvertedObjectsMatchTheirRowsByteForByte) {
  using blfx::detail::cabi::memory_layout;
  constexpr std::uint64_t part_units = 3;
  std::size_t checked = 0;
  for (std::uint32_t number = 0; number < 0x10000u; ++number) {
    const memory_layout* const m = blfx::detail::cabi::find_memory_layout(number);
    if (m == nullptr) {
      continue;
    }
    SCOPED_TRACE("type " + std::to_string(number));
    ++checked;
    alignas(16) unsigned char s[blfx::detail::cabi::max_memory_size];
    for (std::size_t k = 0; k < sizeof s; ++k) {
      s[k] = static_cast<unsigned char>(1u + (k * 7u + number) % 251u);
    }
    put_le_bytes(s, 0, BL_OBJ_SIGNATURE, 4);
    put_le_bytes(s, 8, 0xFFFFu, 4);  // a size field the write does not use
    put_le_bytes(s, 12, number, 4);
    put_le_bytes(s, 16, BL_OBJ_FLAG_TIME_ONE_NANS, 4);
    put_le_bytes(s, 24, 1000 + number, 8);

    // The parts: wide text as wchar_t units in memory, 2-byte units on
    // disk (the writer's default width); any other part as its bytes.
    const std::size_t part_count = m->parts.size();
    std::vector<std::vector<wchar_t>> wide(part_count);
    std::vector<std::vector<unsigned char>> narrow_parts(part_count);
    std::vector<std::vector<std::byte>> disk_parts(part_count);
    for (std::size_t j = 0; j < part_count; ++j) {
      const blfx::detail::member_row& length_row = m->members[m->length_rows[j]];
      put_le_bytes(s, length_row.disk_offset, part_units, length_row.size);
      const void* data = nullptr;
      for (std::uint64_t u = 0; u < part_units; ++u) {
        const auto value = static_cast<unsigned>(0x41u + 8u * j + u);
        if (m->wide_text) {
          wide[j].push_back(static_cast<wchar_t>(value));
          disk_parts[j].push_back(static_cast<std::byte>(value));
          disk_parts[j].push_back(std::byte{0});
        } else {
          narrow_parts[j].push_back(static_cast<unsigned char>(value));
          disk_parts[j].push_back(static_cast<std::byte>(value));
        }
      }
      data = m->wide_text ? static_cast<const void*>(wide[j].data()) : static_cast<const void*>(narrow_parts[j].data());
      const std::uint32_t slot =
          sizeof(void*) == 8 ? m->parts[j].pointer_mem64_offset : m->parts[j].pointer_mem32_offset;
      std::memcpy(s + slot, &data, sizeof data);
    }

    // The disk form from the rows.
    std::uint64_t size = m->start;
    for (const auto& part : disk_parts) {
      size += part.size();
    }
    std::vector<unsigned char> expected(static_cast<std::size_t>(size), 0);
    for (std::size_t i = 0; i < m->members.size(); ++i) {
      const blfx::detail::member_row& r = m->members[i];
      bool length = false;
      for (std::size_t j = 0; j < part_count; ++j) {
        length = length || m->length_rows[j] == i;
      }
      if (r.kind != blfx::detail::member_kind::pointer && !length) {
        std::memcpy(expected.data() + r.disk_offset, s + r.disk_offset, r.size);
      }
    }
    put_le_bytes(expected.data(), 0, BL_OBJ_SIGNATURE, 4);
    put_le_bytes(expected.data(), 8, size, 4);
    put_le_bytes(expected.data(), 12, number, 4);
    if (number >= 120 && number <= 123) {
      put_le_bytes(expected.data(), 32, 30, 2);
    }
    if (m->static_size != 0) {
      put_le_bytes(expected.data(), 20, m->static_size, 2);
    }
    std::size_t at = m->start;
    for (std::size_t j = 0; j < part_count; ++j) {
      put_le_bytes(expected.data(), m->parts[j].length_disk_offset, part_units, m->parts[j].length_width);
      std::memcpy(expected.data() + at, disk_parts[j].data(), disk_parts[j].size());
      at += disk_parts[j].size();
    }

    scratch_dir dir;
    std::vector<std::vector<std::byte>> files;
    for (const bool through_fill : {true, false}) {
      const auto path = dir / (through_fill ? "fill.blf" : "rows.blf");
      BLHANDLE h = BLCreateFile(narrow(path).c_str(), 0x40000000u);
      ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
      fill_with_ff(h);
      if (through_fill) {
        EXPECT_EQ(BLWriteObject(h, reinterpret_cast<VBLObjectHeaderBase*>(s)), 1);
      } else {
        blfx::detail::cabi::handle_entry* const entry = blfx::detail::cabi::registry().find(h);
        ASSERT_NE(entry, nullptr);
        const std::lock_guard lock(entry->mutex);
        ASSERT_TRUE(entry->write.has_value());
        const auto bytes = std::as_bytes(std::span<const unsigned char>(expected));
        EXPECT_TRUE(blfx::detail::writer_access::write_bytes(*entry->write, bytes).has_value());
      }
      ASSERT_EQ(BLCloseHandle(h), 1);
      files.push_back(file_bytes(path));
    }
    ASSERT_FALSE(files[0].empty());
    EXPECT_EQ(files[0], files[1]);
  }
  EXPECT_EQ(checked, 33u);
}

}  // namespace
