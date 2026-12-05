// Reading the types whose structure holds pointers through the C interface
// (docs/format-notes.md §17, §18), type by type: the object check at the
// edge of the fixed part, the shared empty-part sentinel, and the size
// field a read returns. The structures' numbers are written here by hand
// from the measured layouts (format-notes §17; the variable parts' start
// from §11), never from sizeof or blfx's tables: the 64-bit numbers
// (Windows x64 and Linux x86-64) and the 32-bit Windows ones, chosen by
// the target. The reads with exact buffers, the refusals and the wide text
// are in secure_read_cases.inc.
#include "cabi_files.hpp"
#include "read_files.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using blfx::test::case_object;
using blfx::test::case_read;
using blfx::test::scratch_dir;
using blfx::test::slot_bytes;
using blfx::test::win32;

// A length member at `at` (`width` bytes) and its part's pointer slot in
// the 64-bit and the 32-bit structure.
struct part_row {
  std::size_t at;
  int width;
  std::size_t slot64;
  std::size_t slot32;
};

// A type whose structure holds pointers: its header version, the disk
// fixed part (where the variable parts start), whether its objects are
// followed by an inner pad (format-notes §7), its structure's size on
// 64-bit targets and on 32-bit Windows, whether a read's size field is the
// size on disk (else the structure's size plus the parts' bytes in memory,
// format-notes §18), and its parts in disk order.
struct pointer_type {
  std::uint32_t type;
  std::uint16_t version;
  std::size_t fixed;
  bool padded;
  std::size_t mem64;
  std::size_t mem32;
  bool size_is_disk;
  std::vector<part_row> parts;

  std::size_t mem() const { return win32 ? mem32 : mem64; }
  std::size_t slot(std::size_t j) const { return win32 ? parts[j].slot32 : parts[j].slot64; }
};

// Every pointer type (format-notes §11, §17, §18). Type 32 by its
// positional layout: its length at 56, its part at 64 (32-bit: 60).
const std::vector<pointer_type>& pointer_types() {
  static const std::vector<pointer_type> rows = {
      {6, 1, 48, true, 56, 48, false, {{32, 4, 40, 40}, {36, 4, 48, 44}}},
      {7, 1, 48, true, 56, 48, false, {{32, 4, 40, 40}, {36, 4, 48, 44}}},
      {8, 1, 48, true, 56, 48, false, {{32, 4, 40, 40}, {36, 4, 48, 44}}},
      {9, 1, 48, true, 56, 48, false, {{32, 4, 40, 40}, {36, 4, 48, 44}}},
      {32, 1, 64, true, 72, 64, false, {{56, 4, 64, 60}}},
      {33, 2, 72, true, 80, 72, false, {{64, 4, 72, 68}}},
      {65, 1, 48, true, 56, 48, false, {{40, 4, 48, 44}}},
      {69, 2, 48, true, 56, 48, false, {{42, 2, 48, 44}}},
      {71, 1, 64, true, 64, 64, true, {{54, 2, 56, 56}}},
      {72, 1, 64, true, 72, 64, false, {{48, 4, 56, 56}, {52, 4, 64, 60}}},
      {76, 2, 72, true, 80, 72, false, {{64, 4, 72, 68}}},
      {77, 2, 72, true, 80, 72, false, {{64, 4, 72, 68}}},
      {78, 2, 88, true, 88, 88, true, {{76, 4, 80, 80}}},
      {79, 2, 80, true, 88, 80, false, {{72, 4, 80, 76}}},
      {80, 2, 80, true, 88, 80, false, {{72, 4, 80, 76}}},
      {81, 2, 88, true, 96, 88, false, {{80, 4, 88, 84}}},
      {83, 2, 56, true, 56, 56, true, {{46, 2, 48, 48}}},
      {84, 2, 72, true, 80, 72, false, {{64, 4, 72, 68}}},
      {85, 2, 72, true, 80, 72, false, {{64, 4, 72, 68}}},
      {92, 1, 48, true, 48, 48, true, {{36, 4, 40, 40}}},
      {93, 1, 48, true, 56, 48, false, {{42, 2, 48, 44}}},
      {96, 1, 72, true, 88, 72, false, {{48, 4, 64, 60}, {52, 4, 72, 64}, {56, 4, 80, 68}}},
      {97, 1, 72, true, 80, 72, false, {{64, 2, 72, 68}}},
      {102, 1, 52, true, 64, 56, true, {{44, 2, 56, 52}}},
      {118, 1, 60, false, 88, 72, false, {{48, 4, 64, 60}, {52, 4, 72, 64}, {56, 4, 80, 68}}},
      {119, 1, 56, false, 80, 72, false, {{44, 4, 56, 56}, {48, 4, 64, 60}, {52, 4, 72, 64}}},
      {120, 1, 64, false, 72, 72, true, {{54, 2, 64, 64}}},
      {121, 1, 64, false, 72, 72, true, {{54, 2, 64, 64}}},
      {122, 1, 64, false, 72, 72, true, {{54, 2, 64, 64}}},
      {123, 1, 64, false, 72, 72, true, {{54, 2, 64, 64}}},
      {128, 3, 44, false, 64, 56, true, {{36, 4, 48, 44}, {40, 4, 56, 48}}},
  };
  return rows;
}

std::size_t pad_of(const pointer_type& t, std::size_t osz) { return t.padded ? osz % 4 : 0; }

// An object of type `t` with parts of `lengths` (bytes; for type 118 code
// units of `width` bytes): part j's byte (or unit) i holds 0xA0 + 0x10 j +
// i (units: 0x100 + 0x10 j + i); `content` receives each part as a read
// returns it in memory.
std::vector<std::byte> object_with_parts(const pointer_type& t, const std::vector<std::uint32_t>& lengths,
                                         std::vector<std::vector<unsigned char>>& content, int width = 2) {
  const bool wide = t.type == 118;
  std::size_t osz = t.fixed;
  for (const std::uint32_t n : lengths) {
    osz += n * (wide ? static_cast<std::size_t>(width) : 1u);
  }
  auto o = case_object(t.type, static_cast<std::uint32_t>(osz), t.version);
  std::size_t at = t.fixed;
  content.assign(lengths.size(), {});
  for (std::size_t j = 0; j < lengths.size(); ++j) {
    blfx::test::put_field(o, t.parts[j].at, lengths[j], t.parts[j].width);
    for (std::uint32_t i = 0; i < lengths[j]; ++i) {
      if (wide) {
        const std::uint32_t unit = 0x100 + 0x10 * static_cast<std::uint32_t>(j) + i;
        blfx::test::put_field(o, at, unit, width);
        at += static_cast<std::size_t>(width);
        const auto w = blfx::test::wchars({unit});
        content[j].insert(content[j].end(), w.begin(), w.end());
      } else {
        const auto b = static_cast<unsigned char>(0xA0 + 0x10 * j + i);
        o.at(at++) = static_cast<std::byte>(b);
        content[j].push_back(b);
      }
    }
  }
  return o;
}

// Each pointer type at the edge of its fixed part: one byte short → 0;
// exactly the fixed part with its first length 1 → 0 (the part would run
// past the object); exactly the fixed part with every length 0 → 1, read
// with a buffer of its structure's size: every slot names the same non-null
// address outside the buffer (the empty-part sentinel), and the size field
// is the size on disk or the structure's size, by the type's rule.
TEST(CabiReadPtr, EveryPointerType) {
  scratch_dir dir;
  std::set<const unsigned char*> sentinels;
  for (const pointer_type& t : pointer_types()) {
    const std::string name = "type_" + std::to_string(t.type);
    SCOPED_TRACE(name);
    const std::size_t short_osz = t.fixed - 1;
    blfx::test::expect_refused(dir, name + "_short",
                               case_object(t.type, static_cast<std::uint32_t>(short_osz), t.version),
                               pad_of(t, short_osz), t.mem() + 64);

    auto first_one = case_object(t.type, static_cast<std::uint32_t>(t.fixed), t.version);
    for (std::size_t j = 0; j < t.parts.size(); ++j) {
      blfx::test::put_field(first_one, t.parts[j].at, j == 0 ? 1 : 0, t.parts[j].width);
    }
    blfx::test::expect_refused(dir, name + "_first_length_1", first_one, pad_of(t, t.fixed), t.mem() + 64);

    std::vector<std::vector<unsigned char>> content;
    const auto empty = object_with_parts(t, std::vector<std::uint32_t>(t.parts.size(), 0), content);
    ASSERT_EQ(empty.size(), t.fixed);
    case_read r(dir, name + "_empty.blf", blfx::test::around_padded(empty, pad_of(t, t.fixed)), t.mem());
    ASSERT_EQ(r.returned(), 1);
    EXPECT_EQ(blfx::test::u32_at(r.buffer(), 8), t.size_is_disk ? t.fixed : t.mem());
    for (std::size_t j = 0; j < t.parts.size(); ++j) {
      const unsigned char* p = blfx::test::slot_at(r.buffer(), t.slot(j));
      EXPECT_NE(p, nullptr) << "slot " << j;
      EXPECT_TRUE(blfx::test::outside(r.buffer(), p, 1)) << "slot " << j;
      sentinels.insert(p);
    }
    EXPECT_TRUE(r.buffer().guard_intact());
    blfx::test::expect_next_is(r.handle(), blfx::test::id_s);
  }
  EXPECT_EQ(sentinels.size(), 1u);
}

// The empty-part sentinel is one address, aligned to 8 (so it is a valid
// char*, uint8_t* and wchar_t* on every target), the same for every empty
// part of every read and of every handle: here an environment variable, a
// global marker and a test structure with all parts empty, each on its own
// handle, and an environment variable whose name is empty and data not.
TEST(CabiReadPtr, SentinelAligned) {
  scratch_dir dir;
  std::set<const unsigned char*> seen;
  const auto& types = pointer_types();
  for (const std::uint32_t type : {6u, 96u, 118u}) {
    for (const pointer_type& t : types) {
      if (t.type != type) {
        continue;
      }
      std::vector<std::vector<unsigned char>> content;
      const auto o = object_with_parts(t, std::vector<std::uint32_t>(t.parts.size(), 0), content);
      case_read r(dir, "sentinel_" + std::to_string(type) + ".blf", blfx::test::around_padded(o, pad_of(t, o.size())),
                  t.mem());
      ASSERT_EQ(r.returned(), 1);
      for (std::size_t j = 0; j < t.parts.size(); ++j) {
        seen.insert(blfx::test::slot_at(r.buffer(), t.slot(j)));
      }
    }
  }
  {
    const pointer_type& t = types.front();  // type 6
    std::vector<std::vector<unsigned char>> content;
    const auto o = object_with_parts(t, {0, 5}, content);
    case_read r(dir, "sentinel_mixed.blf", blfx::test::around_padded(o, pad_of(t, o.size())), t.mem());
    ASSERT_EQ(r.returned(), 1);
    seen.insert(blfx::test::slot_at(r.buffer(), t.slot(0)));
    const unsigned char* data = blfx::test::slot_at(r.buffer(), t.slot(1));
    EXPECT_EQ(seen.count(data), 0u);
    EXPECT_EQ(blfx::test::part_bytes(data, 5), content[1]);
  }
  ASSERT_EQ(seen.size(), 1u);
  const auto* sentinel = *seen.begin();
  ASSERT_NE(sentinel, nullptr);
  EXPECT_EQ(reinterpret_cast<std::uintptr_t>(sentinel) % 8, 0u);
}

// The size field a read returns (format-notes §18). The reference library's
// observed values with parts of 3 and 4 bytes (type 8) or 3, 5 and 7 (bytes,
// or code units for type 118 in a 2-byte file): an environment variable of
// 55 bytes reads back as 63 (32-bit Windows 55), a global marker of 87 as
// 103 (87), a test structure of 90 as 148 on Linux and 118 on Windows x64
// (32-bit Windows 102), a diagnostic request of 71 as 95 (87), and an
// Ethernet frame of 69 bytes with 5 frame bytes as 69. Then every pointer
// type with parts of 3, 5 and 7: the size on disk, or the structure's size
// plus the parts' bytes in memory, each part's bytes in its slot.
TEST(CabiReadPtr, SizeFieldRules) {
  scratch_dir dir;
  const auto& types = pointer_types();
  const auto type_row = [&](std::uint32_t type) -> const pointer_type& {
    for (const pointer_type& t : types) {
      if (t.type == type) {
        return t;
      }
    }
    throw std::runtime_error("no row");
  };
  struct observed {
    std::uint32_t type;
    std::vector<std::uint32_t> lengths;
    std::size_t disk;
    std::uint32_t size_field;
  };
#if defined(_WIN32) && !defined(_WIN64)
  const std::uint32_t wide_field = 102;
#elif defined(_WIN32)
  const std::uint32_t wide_field = 118;
#else
  const std::uint32_t wide_field = 148;
#endif
  const std::vector<observed> cases = {
      {8, {3, 4}, 55, win32 ? 55u : 63u},          {96, {3, 5, 7}, 87, win32 ? 87u : 103u},
      {118, {3, 5, 7}, 90, wide_field},            {119, {3, 5, 7}, 71, win32 ? 87u : 95u},
      {120, {5}, 69, 69},
  };
  for (const observed& c : cases) {
    SCOPED_TRACE(c.type);
    const pointer_type& t = type_row(c.type);
    std::vector<std::vector<unsigned char>> content;
    const auto o = object_with_parts(t, c.lengths, content);
    ASSERT_EQ(o.size(), c.disk);
    case_read r(dir, "observed_" + std::to_string(c.type) + ".blf", blfx::test::around_padded(o, pad_of(t, o.size())),
                t.mem());
    ASSERT_EQ(r.returned(), 1);
    EXPECT_EQ(blfx::test::u32_at(r.buffer(), 8), c.size_field);
  }

  for (const pointer_type& t : types) {
    SCOPED_TRACE(t.type);
    const std::vector<std::uint32_t> all = {3, 5, 7};
    const std::vector<std::uint32_t> lengths(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(t.parts.size()));
    std::vector<std::vector<unsigned char>> content;
    const auto o = object_with_parts(t, lengths, content);
    std::size_t in_memory = 0;
    for (const auto& part : content) {
      in_memory += part.size();
    }
    case_read r(dir, "rule_" + std::to_string(t.type) + ".blf", blfx::test::around_padded(o, pad_of(t, o.size())),
                t.mem() + 64);
    ASSERT_EQ(r.returned(), 1);
    EXPECT_EQ(blfx::test::u32_at(r.buffer(), 8), t.size_is_disk ? o.size() : t.mem() + in_memory);
    for (std::size_t j = 0; j < t.parts.size(); ++j) {
      EXPECT_EQ(blfx::test::part_bytes(blfx::test::slot_at(r.buffer(), t.slot(j)), content[j].size()), content[j])
          << "part " << j;
    }
    EXPECT_TRUE(r.buffer().guard_intact());
    blfx::test::expect_next_is(r.handle(), blfx::test::id_s);
  }
}

// The objects-read count (the statistics' +28, format-notes §18) around a
// refusal. An object shorter than its fixed part is refused from its
// header, before the reader moves: it is counted when the skip passes over
// it. An object whose part runs past its end is refused once the read has
// taken its bytes from the reader: it is counted by that read, and the
// skip, which then moves nothing, does not count it again.
TEST(CabiReadPtr, RefusedObjectCountedOnce) {
  scratch_dir dir;
  const auto objects_read = [](BLHANDLE h) {
    VBLFileStatistics st{};
    st.mStatisticsSize = 32;
    EXPECT_EQ(BLGetFileStatistics(h, &st), 1);
    return st.mObjectsRead;
  };
  struct count_case {
    const char* name;
    std::vector<std::byte> object;
    std::uint32_t after_refusal;
    std::uint32_t after_skip;
  };
  auto past_end = blfx::test::ethernet_frame_ex_reference();
  blfx::test::put_field(past_end, 54, 11, 2);
  const std::vector<count_case> cases = {{"short", case_object(120, 32), 1, 2}, {"past_end", past_end, 2, 2}};
  for (const count_case& c : cases) {
    SCOPED_TRACE(c.name);
    blfx::test::read_handle h(dir, std::string("count_") + c.name + ".blf",
                              blfx::test::one_container_file(blfx::test::around(c.object)));
    blfx::test::expect_next_is(h.get(), blfx::test::id_a);
    EXPECT_EQ(objects_read(h.get()), 1u);
    VBLObjectHeaderBase base;
    ASSERT_TRUE(blfx::test::peek(h.get(), base));
    blfx::test::guarded_buffer b(72 + 64);
    b.put_base(base);
    EXPECT_EQ(BLReadObjectSecure(h.get(), b.object(), 72 + 64), 0);
    EXPECT_EQ(objects_read(h.get()), c.after_refusal);
    EXPECT_EQ(BLSkipObject(h.get(), &base), 1);
    EXPECT_EQ(objects_read(h.get()), c.after_skip);
    blfx::test::expect_next_is(h.get(), blfx::test::id_s);
    EXPECT_EQ(objects_read(h.get()), 3u);
  }
}

// A refused object held while the statistics calls and the comment-attribute
// count run (format-notes §18): it stays announced and held, so a peek
// fails, the timestamp peek answers for it, a repeated read refuses it again
// with nothing written, the count of objects read does not move, and a skip
// passes over it without counting it again.
TEST(CabiReadPtr, HeldObjectSurvivesStatisticsAndAttributeCount) {
  scratch_dir dir;
  auto past_end = blfx::test::ethernet_frame_ex_reference();
  blfx::test::put_field(past_end, 54, 11, 2);
  blfx::test::read_handle h(dir, "held.blf", blfx::test::one_container_file(blfx::test::around(past_end)));
  blfx::test::expect_next_is(h.get(), blfx::test::id_a);
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  blfx::test::guarded_buffer b(72 + 64);
  b.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), 72 + 64), 0);

  VBLFileStatistics st{};
  st.mStatisticsSize = 32;
  ASSERT_EQ(BLGetFileStatistics(h.get(), &st), 1);
  EXPECT_EQ(st.mObjectsRead, 2u);  // counted by the read that refused it
  EXPECT_EQ(BLReadObjectSecure(h.get(), b.object(), 72 + 64), 0);
  EXPECT_EQ(b.changed_from(16), 0u);

  VBLFileStatisticsEx ex{};
  ex.mStatisticsSize = 136;
  ASSERT_EQ(BLGetFileStatisticsEx(h.get(), &ex), 1);
  std::uint32_t count = 7;
  ASSERT_EQ(BLGetNumCommentAttributes(h.get(), &count), 1);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(BLReadObjectSecure(h.get(), b.object(), 72 + 64), 0);
  EXPECT_EQ(b.changed_from(16), 0u);

  VBLObjectHeaderBase again = blfx::test::filled_base();
  EXPECT_EQ(BLPeekObject(h.get(), &again), 0);  // still announced
  std::uint64_t ns = 0;
  EXPECT_EQ(BLPeekTimestamp(h.get(), &base, &ns), 1);
  EXPECT_EQ(ns, 2000000u);
  st.mObjectsRead = 0;
  ASSERT_EQ(BLGetFileStatistics(h.get(), &st), 1);
  EXPECT_EQ(st.mObjectsRead, 2u);
  EXPECT_EQ(BLSkipObject(h.get(), &base), 1);
  ASSERT_EQ(BLGetFileStatistics(h.get(), &st), 1);
  EXPECT_EQ(st.mObjectsRead, 2u);  // the skip moved nothing
  blfx::test::expect_next_is(h.get(), blfx::test::id_s);
}

}  // namespace
