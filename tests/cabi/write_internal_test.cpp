// Writing objects through the C interface, from inside (internal API: a
// static blfx only; docs/format-notes.md §18): the conversion writes the
// signature and type number the caller checked, not what the structure
// holds, and a type-118 text whose exact converted size passes the 64 MiB
// the reader takes is refused before the handle's write buffer grows.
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
#include <memory>
#include <mutex>
#include <set>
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

}  // namespace
