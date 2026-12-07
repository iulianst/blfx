// Writing objects through the C interface, from inside (internal API: a
// static blfx only; docs/format-notes.md §18): the conversion writes the
// signature and type number the caller checked, not what the structure
// holds, and a type-118 text whose exact converted size passes the 64 MiB
// the reader takes is refused before the handle's write buffer grows. The
// handle's write buffer only grows, so it holds an earlier object's bytes:
// none of them reaches the next object, whose fixed part is zeroed and
// whose parts cover the rest of it; a conversion that writes fewer units
// than were counted refuses the object.
#include "cabi/handles.hpp"
#include "cabi/memory_form.hpp"

#include "cabi_files.hpp"

#include <blfx/binlog_compat.h>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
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

// The handle's write buffer, read under its lock.
std::vector<std::byte> write_buffer_of(BLHANDLE h) {
  const std::shared_ptr<blfx::detail::cabi::handle_entry> entry = blfx::detail::cabi::registry().find(h);
  if (entry == nullptr) {
    ADD_FAILURE() << "no handle entry";
    return {};
  }
  const std::lock_guard<std::mutex> lock(entry->mutex);
  return entry->write_buffer;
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
  std::vector<std::byte> out;
  ASSERT_TRUE(blfx::detail::cabi::build_disk_form(*layout, reinterpret_cast<const unsigned char*>(&s), 2,
                                                  blfx::reader_options{}.max_object_size, out));
  ASSERT_EQ(out.size(), 48u + 3u);
  EXPECT_EQ(le32(out, 0), 0x4A424F4Cu);
  EXPECT_EQ(le32(out, 8), 51u);
  EXPECT_EQ(le32(out, 12), 8u);
}

// Type 118's text converted from 4-byte wchar_t (Linux) to the disk width
// 2: astral characters (U+1F600) whose 2-bytes-a-unit lower bound fits in
// 64 MiB but whose exact size, 4 bytes each on disk, passes it. The write
// returns 0, writes nothing, and the handle's write buffer has not grown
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
      const std::shared_ptr<blfx::detail::cabi::handle_entry> entry = blfx::detail::cabi::registry().find(h);
      ASSERT_NE(entry, nullptr);
      const std::lock_guard<std::mutex> lock(entry->mutex);
      EXPECT_LE(entry->write_buffer.capacity(), limit);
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
// 93, 96, 97, 102, 118 to 123 and 128 (docs/format-notes.md §11, §18),
// each layout its own type's; every number below 65536 is asked, the last
// entry and the numbers past it included, then the largest 32-bit ones.
TEST(CabiWriteInternal, LayoutFoundForTheConvertedTypesOnly) {
  const std::set<std::uint32_t> converted = {6,  7,  8,  9,  32, 33, 65, 69, 71, 72, 76,  77,  78,  79,  80,  81,
                                             83, 84, 85, 92, 93, 96, 97, 102, 118, 119, 120, 121, 122, 123, 128};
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

// The handle's write buffer keeps a type-65 object's text when a smaller
// type-96 object follows on the same handle; the type-96 object's fixed
// part has zero bytes (pointer slots, gaps) where that text lies in the
// buffer, and the file holds the type-96 object exactly as a fresh handle
// writes it (docs/format-notes.md §18: every other byte of the fixed part
// zero).
TEST(CabiWriteInternal, EarlierObjectBytesNeverReachTheNext) {
  const blfx::detail::cabi::memory_layout* text_layout = blfx::detail::cabi::find_memory_layout(65);
  const blfx::detail::cabi::memory_layout* marker_layout = blfx::detail::cabi::find_memory_layout(96);
  ASSERT_NE(text_layout, nullptr);
  ASSERT_NE(marker_layout, nullptr);
  char text[40];
  std::memset(text, 'T', sizeof text);
  const std::size_t text_start = text_layout->start;  // 48
  const std::size_t text_end = text_start + sizeof text;
  const std::vector<std::size_t> zeros = zero_written_offsets(*marker_layout);
  std::vector<std::size_t> overlap;
  for (const std::size_t z : zeros) {
    if (z >= text_start && z < text_end) {
      overlap.push_back(z);
    }
  }
  ASSERT_FALSE(overlap.empty()) << "type 96 writes no zero byte where type 65's text lies";

  char group[1] = {'g'};
  char marker[2] = {'m', 'k'};
  char description[1] = {'d'};
  VBLAppText first = app_text(text, sizeof text);
  VBLGlobalMarker second = global_marker(group, marker, description);
  const std::uint64_t second_size = std::uint64_t{marker_layout->start} + 1 + 2 + 1;
  ASSERT_LT(second_size, text_end);  // the buffer does not grow for it

  scratch_dir dir;
  std::vector<std::byte> alone;
  {
    const auto path = dir / "alone.blf";
    BLHANDLE h = BLCreateFile(narrow(path).c_str(), 0x40000000u);
    ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLWriteObject(h, reinterpret_cast<VBLObjectHeaderBase*>(&second)), 1);
    ASSERT_EQ(BLCloseHandle(h), 1);
    const auto objects = objects_of(path);
    ASSERT_EQ(objects.size(), 1u);
    alone = objects[0];
  }
  ASSERT_EQ(alone.size(), second_size);
  for (const std::size_t z : overlap) {
    EXPECT_EQ(alone[z], std::byte{0}) << z;
  }

  const auto path = dir / "after.blf";
  BLHANDLE h = BLCreateFile(narrow(path).c_str(), 0x40000000u);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLWriteObject(h, reinterpret_cast<VBLObjectHeaderBase*>(&first)), 1);
  {
    // The buffer holds the text where type 96 has zero bytes.
    const std::vector<std::byte> held = write_buffer_of(h);
    ASSERT_GE(held.size(), text_end);
    for (const std::size_t z : overlap) {
      EXPECT_EQ(held[z], std::byte{'T'}) << z;
    }
  }
  EXPECT_EQ(BLWriteObject(h, reinterpret_cast<VBLObjectHeaderBase*>(&second)), 1);
  ASSERT_EQ(BLCloseHandle(h), 1);
  const auto objects = objects_of(path);
  ASSERT_EQ(objects.size(), 2u);
  EXPECT_EQ(objects[0].size(), text_end);
  EXPECT_EQ(objects[1], alone);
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

// build_disk_form refuses a type-118 object whose text converts to fewer
// units than were counted (the width the conversion runs at is the one that
// differs from wchar_t's): BLWriteObject then writes nothing. The same
// object with the real conversion is taken.
TEST(CabiWriteInternal, BuildDiskFormRefusesAShortConversion) {
  const blfx::detail::cabi::memory_layout* layout = blfx::detail::cabi::find_memory_layout(118);
  ASSERT_NE(layout, nullptr);
  const int width = sizeof(wchar_t) == 4 ? 2 : 4;  // a conversion on every platform
  wchar_t text[3] = {L'x', L'y', L'z'};
  VBLTestStructure s;
  std::memset(&s, 0, sizeof s);
  s.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
  s.mHeader.mBase.mHeaderSize = 32;
  s.mHeader.mBase.mHeaderVersion = 1;
  s.mHeader.mBase.mObjectSize = sizeof s;
  s.mHeader.mBase.mObjectType = BL_OBJ_TYPE_TEST_STRUCTURE;
  s.mText = text;
  s.mTextLength = 3;
  const auto* const object = reinterpret_cast<const unsigned char*>(&s);
  const std::uint64_t limit = blfx::reader_options{}.max_object_size;
  std::vector<std::byte> out;
  ASSERT_TRUE(blfx::detail::cabi::build_disk_form(*layout, object, width, limit, out));
  ASSERT_GE(out.size(), 12u);
  const std::uint32_t taken_size = le32(out, 8);
  EXPECT_EQ(taken_size, layout->start + 3u * static_cast<std::uint32_t>(width));
  EXPECT_FALSE(blfx::detail::cabi::build_disk_form(*layout, object, width, limit, out, &one_unit_short));
}

// A refused build leaves the handle writing: a type-118 object whose
// conversion comes up one unit short is refused in the handle's own write
// buffer (the conversion seam; through BLWriteObject only a caller changing
// the text during the call can cause it), then a smaller type-96 object is
// written on that handle. The write succeeds and the file holds only the
// type-96 object, exactly as a fresh handle writes it.
TEST(CabiWriteInternal, HandleWritesAfterARefusedBuild) {
  const blfx::detail::cabi::memory_layout* text_layout = blfx::detail::cabi::find_memory_layout(118);
  ASSERT_NE(text_layout, nullptr);
  const int width = sizeof(wchar_t) == 4 ? 2 : 4;  // a conversion on every platform
  std::vector<wchar_t> text(20, L'q');
  VBLTestStructure refused;
  std::memset(&refused, 0, sizeof refused);
  refused.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
  refused.mHeader.mBase.mHeaderSize = 32;
  refused.mHeader.mBase.mHeaderVersion = 1;
  refused.mHeader.mBase.mObjectSize = sizeof refused;
  refused.mHeader.mBase.mObjectType = BL_OBJ_TYPE_TEST_STRUCTURE;
  refused.mText = text.data();
  refused.mTextLength = static_cast<uint32_t>(text.size());

  char group[1] = {'g'};
  char marker[2] = {'m', 'k'};
  char description[1] = {'d'};
  VBLGlobalMarker good = global_marker(group, marker, description);
  const std::uint64_t refused_size = std::uint64_t{text_layout->start} + text.size() * static_cast<std::size_t>(width);

  scratch_dir dir;
  std::vector<std::byte> alone;
  {
    const auto path = dir / "alone.blf";
    BLHANDLE h = BLCreateFile(narrow(path).c_str(), 0x40000000u);
    ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLWriteObject(h, reinterpret_cast<VBLObjectHeaderBase*>(&good)), 1);
    ASSERT_EQ(BLCloseHandle(h), 1);
    const auto objects = objects_of(path);
    ASSERT_EQ(objects.size(), 1u);
    alone = objects[0];
  }
  ASSERT_LT(alone.size(), refused_size);  // the good object is the smaller

  const auto path = dir / "after.blf";
  BLHANDLE h = BLCreateFile(narrow(path).c_str(), 0x40000000u);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  {
    const std::shared_ptr<blfx::detail::cabi::handle_entry> entry = blfx::detail::cabi::registry().find(h);
    ASSERT_NE(entry, nullptr);
    const std::lock_guard<std::mutex> lock(entry->mutex);
    EXPECT_FALSE(blfx::detail::cabi::build_disk_form(*text_layout, reinterpret_cast<const unsigned char*>(&refused),
                                                     width, blfx::reader_options{}.max_object_size,
                                                     entry->write_buffer, &one_unit_short));
    EXPECT_GE(entry->write_buffer.size(), refused_size);  // the refused form's bytes stay in the buffer
  }
  EXPECT_EQ(BLWriteObject(h, reinterpret_cast<VBLObjectHeaderBase*>(&good)), 1);
  ASSERT_EQ(BLCloseHandle(h), 1);
  const auto objects = objects_of(path);
  ASSERT_EQ(objects.size(), 1u);
  EXPECT_EQ(objects[0], alone);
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

}  // namespace
