// The differential test's inputs (tests/support/oracle_inputs.hpp), checked
// in the default build, where the differential test itself is not built.
//
// 1. Every object that test hands to the other library's read calls passes
//    blfx's object check for the C interface's sized read
//    (docs/format-notes.md §18): read from a file holding it, after a peek,
//    with its structure's size + 64, it returns 1. An object that fails the
//    check is one the reference library reads past, and its type-118 cases
//    corrupt that library's heap: such an object must never reach it.
// 2. Every header time case compared with the Linux library lies where its
//    arithmetic and the Windows library's agree (docs/format-notes.md §3):
//    the predicate below is written here from that rule, by hand, and shares
//    nothing with the list or with blfx's own computation. A case closed
//    with no object is never compared.
// 3. The pointer members of every listed object (the slots that test skips
//    when it compares two reads, and follows to the parts) are those of the
//    structure binlog_compat.h declares for its type: offsets, length
//    widths and units taken from the structures here with offsetof.
// 4. Every type-118 object that test hands to the libraries holds its text
//    at this platform's wchar_t width, the only width the platform's library
//    reads (docs/format-notes.md §14).
#include "oracle_inputs.hpp"

#include "../cabi/cabi_files.hpp"
#include "blf_builder.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace oracle = blfx::test::oracle;

constexpr std::uint32_t read_mode = 0x80000000u;  // GENERIC_READ

std::uint64_t le(const std::vector<std::byte>& b, std::size_t at, std::size_t width) {
  std::uint64_t v = 0;
  for (std::size_t i = 0; i < width; ++i) {
    v |= std::uint64_t{std::to_integer<std::uint8_t>(b.at(at + i))} << (8 * i);
  }
  return v;
}

// ---------------------------------------------------------------------------
// The pointer members of binlog_compat.h's structures, by type: each
// pointer's offset, its length member's offset and width, and the size of
// the unit it points to.

// The pointer member `ptr` of `S`, counted by its member `len`.
#define BLFX_SLOT(S, ptr, len)                                                                   \
  oracle::pointer_slot {                                                                         \
    offsetof(S, ptr), offsetof(S, len), sizeof(std::declval<S&>().len), sizeof(*std::declval<S&>().ptr) \
  }
#define BLFX_LAYOUT(T, ...) \
  expected_layout { sizeof(T), { __VA_ARGS__ } }

struct expected_layout {
  std::size_t memory_size;
  std::vector<oracle::pointer_slot> pointers;
};

std::map<std::uint32_t, expected_layout> expected_layouts() {
  using trigger_static = decltype(VBLTriggerCondition::mStatic);
  using trigger_dynamic = decltype(VBLTriggerCondition::mDynamic);
  constexpr std::size_t static_at = offsetof(VBLTriggerCondition, mStatic);
  constexpr std::size_t dynamic_at = offsetof(VBLTriggerCondition, mDynamic);
  std::map<std::uint32_t, expected_layout> m;
  for (const std::uint32_t t : {6u, 7u, 8u, 9u}) {
    m[t] = BLFX_LAYOUT(VBLEnvironmentVariable, BLFX_SLOT(VBLEnvironmentVariable, mName, mNameLength),
                       BLFX_SLOT(VBLEnvironmentVariable, mData, mDataLength));
  }
  m[32] = BLFX_LAYOUT(VBLMOSTPkt, BLFX_SLOT(VBLMOSTPkt, mPktData, mPktDataLength));
  m[33] = BLFX_LAYOUT(VBLMOSTPkt2, BLFX_SLOT(VBLMOSTPkt2, mPktData, mPktDataLength));
  m[65] = BLFX_LAYOUT(VBLAppText, BLFX_SLOT(VBLAppText, mText, mTextLength));
  m[69] = BLFX_LAYOUT(VBLMOSTAllocTab, BLFX_SLOT(VBLMOSTAllocTab, mTableData, mLength));
  m[71] = BLFX_LAYOUT(VBLEthernetFrame, BLFX_SLOT(VBLEthernetFrame, mPayLoad, mPayLoadLength));
  m[72] = BLFX_LAYOUT(VBLSystemVariable, BLFX_SLOT(VBLSystemVariable, mName, mNameLength),
                      BLFX_SLOT(VBLSystemVariable, mData, mDataLength));
  m[76] = BLFX_LAYOUT(VBLMOST150Message, BLFX_SLOT(VBLMOST150Message, mMsg, mMsgLen));
  m[77] = BLFX_LAYOUT(VBLMOST150Pkt, BLFX_SLOT(VBLMOST150Pkt, mPktData, mPktDataLength));
  m[78] = BLFX_LAYOUT(VBLMOSTEthernetPkt, BLFX_SLOT(VBLMOSTEthernetPkt, mPktData, mPktDataLength));
  m[79] = BLFX_LAYOUT(VBLMOST150MessageFragment, BLFX_SLOT(VBLMOST150MessageFragment, mFirstData, mFirstDataLen));
  m[80] = BLFX_LAYOUT(VBLMOST150PktFragment, BLFX_SLOT(VBLMOST150PktFragment, mFirstData, mFirstDataLen));
  m[81] = BLFX_LAYOUT(VBLMOSTEthernetPktFragment,
                      BLFX_SLOT(VBLMOSTEthernetPktFragment, mFirstData, mFirstDataLen));
  m[83] = BLFX_LAYOUT(VBLMOST150AllocTab, BLFX_SLOT(VBLMOST150AllocTab, mTableData, mLength));
  m[84] = BLFX_LAYOUT(VBLMOST50Message, BLFX_SLOT(VBLMOST50Message, mMsg, mMsgLen));
  m[85] = BLFX_LAYOUT(VBLMOST50Pkt, BLFX_SLOT(VBLMOST50Pkt, mPktData, mPktDataLength));
  m[92] = BLFX_LAYOUT(VBLEventComment, BLFX_SLOT(VBLEventComment, mText, mTextLength));
  m[93] = BLFX_LAYOUT(VBLWlanFrame, BLFX_SLOT(VBLWlanFrame, mFrameData, mFrameLength));
  m[96] = BLFX_LAYOUT(VBLGlobalMarker, BLFX_SLOT(VBLGlobalMarker, mGroupName, mGroupNameLength),
                      BLFX_SLOT(VBLGlobalMarker, mMarkerName, mMarkerNameLength),
                      BLFX_SLOT(VBLGlobalMarker, mDescription, mDescriptionLength));
  m[97] = BLFX_LAYOUT(VBLAfdxFrame, BLFX_SLOT(VBLAfdxFrame, mPayLoad, mPayLoadLength));
  m[102] = BLFX_LAYOUT(VBLEthernetRxError, BLFX_SLOT(VBLEthernetRxError, mFrameData, mFrameDataLength));
  m[118] = BLFX_LAYOUT(VBLTestStructure,
                       BLFX_SLOT(VBLTestStructure, mExecutingObjectName, mExecutingObjectNameLength),
                       BLFX_SLOT(VBLTestStructure, mName, mNameLength),
                       BLFX_SLOT(VBLTestStructure, mText, mTextLength));
  m[119] = BLFX_LAYOUT(VBLDiagRequestInterpretation,
                       BLFX_SLOT(VBLDiagRequestInterpretation, mEcuQualifier, mEcuQualifierLength),
                       BLFX_SLOT(VBLDiagRequestInterpretation, mVariantQualifier, mVariantQualifierLength),
                       BLFX_SLOT(VBLDiagRequestInterpretation, mServiceQualifier, mServiceQualifierLength));
  for (const std::uint32_t t : {120u, 121u}) {
    m[t] = BLFX_LAYOUT(VBLEthernetFrameEx, BLFX_SLOT(VBLEthernetFrameEx, mFrameData, mFrameLength));
  }
  for (const std::uint32_t t : {122u, 123u}) {
    m[t] = BLFX_LAYOUT(VBLEthernetErrorEx, BLFX_SLOT(VBLEthernetErrorEx, mFrameData, mFrameLength));
  }
  // Type 128's lengths and pointers sit in two nested structures: each
  // slot's offset is the nested structure's plus the member's.
  const auto trigger = [&](std::size_t ptr, std::size_t len, std::size_t width, std::size_t unit) {
    return oracle::pointer_slot{dynamic_at + ptr, static_at + len, width, unit};
  };
  m[128] = BLFX_LAYOUT(
      VBLTriggerCondition,
      trigger(offsetof(trigger_dynamic, mTriggerBlockName), offsetof(trigger_static, mTriggerBlockNameLength),
              sizeof(std::declval<trigger_static&>().mTriggerBlockNameLength),
              sizeof(*std::declval<trigger_dynamic&>().mTriggerBlockName)),
      trigger(offsetof(trigger_dynamic, mTriggerCondition), offsetof(trigger_static, mTriggerConditionLength),
              sizeof(std::declval<trigger_static&>().mTriggerConditionLength),
              sizeof(*std::declval<trigger_dynamic&>().mTriggerCondition)));
  return m;
}

#undef BLFX_SLOT
#undef BLFX_LAYOUT

// The file of `objects` in one stored container, each followed by its pad.
std::vector<std::byte> file_of(const std::vector<oracle::object_entry>& objects) {
  std::vector<std::byte> stream;
  for (const auto& o : objects) {
    blfx::test::append(stream, o.bytes, o.pad);
  }
  blfx::test::blf_builder b;
  b.container(stream);
  return b.bytes();
}

// ---------------------------------------------------------------------------
// The agreement range of the two libraries' header time arithmetic: the
// start passes the start check and falls on a day after 1601-01-01; the
// offset in nanoseconds is the raw value x 10000 (flags bit 0; no product
// past 2^64 - 1), else the raw value (bit 1), else 0, and 0 for a last
// object shorter than 32 bytes (the other library is given zeros past it);
// the offset is below 2^63 (not negative taken as signed), and the offset
// plus the start's nanoseconds since 1970-01-01 lies in [0, 2^63).

bool leap(unsigned y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

unsigned month_days(unsigned y, unsigned m) {
  static const unsigned days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return m == 2 && leap(y) ? 29u : days[m - 1];
}

bool start_passes(const oracle::start_time& s) {
  return s.year >= 1601 && s.year <= 30827 && s.month >= 1 && s.month <= 12 && s.day >= 1 &&
         s.day <= month_days(s.year, s.month) && s.hour <= 23 && s.minute <= 59 && s.second <= 59 &&
         s.millisecond <= 999;
}

// Days from 1970-01-01 to the date, counted year by year and month by month.
std::int64_t days_since_1970(unsigned y, unsigned m, unsigned d) {
  std::int64_t days = 0;
  for (unsigned year = 1970; year < y; ++year) {
    days += leap(year) ? 366 : 365;
  }
  for (unsigned year = y; year < 1970; ++year) {
    days -= leap(year) ? 366 : 365;
  }
  for (unsigned month = 1; month < m; ++month) {
    days += month_days(y, month);
  }
  return days + static_cast<std::int64_t>(d) - 1;
}

bool linux_agrees(const oracle::header_time_case& c) {
  if (!c.has_object || !start_passes(c.start)) {
    return false;
  }
  if (c.start.year == 1601 && c.start.month == 1 && c.start.day == 1) {
    return false;
  }
  constexpr std::uint64_t max64 = std::numeric_limits<std::uint64_t>::max();
  std::uint64_t offset = 0;
  if (c.last_size >= 32) {
    if ((c.flags & 1u) != 0) {
      if (c.raw > max64 / 10000) {
        return false;  // the x 10000 product passes 64 bits
      }
      offset = c.raw * 10000;
    } else if ((c.flags & 2u) != 0) {
      offset = c.raw;
    }
  }
  constexpr std::uint64_t two_63 = std::uint64_t{1} << 63;
  if (offset >= two_63) {
    return false;  // negative taken as signed
  }
  const std::int64_t start_ms = days_since_1970(c.start.year, c.start.month, c.start.day) * 86400000 +
                                std::int64_t{c.start.hour} * 3600000 + std::int64_t{c.start.minute} * 60000 +
                                std::int64_t{c.start.second} * 1000 + std::int64_t{c.start.millisecond};
  constexpr std::uint64_t ns_per_ms = 1000000;
  if (start_ms >= 0) {
    const auto m = static_cast<std::uint64_t>(start_ms);
    if (m > max64 / ns_per_ms || m * ns_per_ms >= two_63) {
      return false;
    }
    return offset < two_63 - m * ns_per_ms;
  }
  const auto m = static_cast<std::uint64_t>(-start_ms);
  if (m > max64 / ns_per_ms) {
    return false;
  }
  const std::uint64_t before = m * ns_per_ms;
  return offset >= before && offset - before < two_63;  // on or after 1970-01-01, below 2^63
}

}  // namespace

TEST(OracleInputs, NoRefusedCaseReachesBinlog) {
  const auto files = oracle::oracle_files();
  ASSERT_FALSE(files.empty());
  blfx::test::scratch_dir dir;
  std::size_t checked = 0;
  for (const auto& f : files) {
    SCOPED_TRACE(f.name);
    ASSERT_FALSE(f.objects.empty());
    const auto path = dir / (f.name + ".blf").c_str();
    blfx::test::write_file(path, file_of(f.objects));
    BLHANDLE h = BLCreateFile(blfx::test::narrow(path).c_str(), read_mode);
    ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
    for (const auto& o : f.objects) {
      SCOPED_TRACE(o.name);
      ASSERT_GE(o.bytes.size(), 16u);
      ASSERT_GT(o.memory_size, 0u);
      VBLObjectHeaderBase base;
      std::memset(&base, 0xCC, sizeof base);
      ASSERT_EQ(BLPeekObject(h, &base), 1);
      ASSERT_EQ(base.mObjectSize, o.bytes.size());
      const std::size_t size = o.memory_size + 64;
      std::vector<std::uint64_t> buffer((size + 7) / 8, 0xCCCCCCCCCCCCCCCCull);
      auto* object = reinterpret_cast<VBLObjectHeaderBase*>(buffer.data());
      std::memcpy(object, &base, sizeof base);
      EXPECT_EQ(BLReadObjectSecure(h, object, size), 1) << "the object check refuses it";
      if (!o.pointers.empty()) {
        EXPECT_EQ(BLFreeObject(h, object), 1);
      }
      ++checked;
    }
    VBLObjectHeaderBase end;
    EXPECT_EQ(BLPeekObject(h, &end), 0);
    EXPECT_EQ(BLCloseHandle(h), 1);
  }
  EXPECT_GT(checked, 0u);

  const auto cases = oracle::header_time_cases();
  ASSERT_FALSE(cases.empty());
  std::size_t linux_compared = 0;
  for (const auto& c : cases) {
    SCOPED_TRACE(c.name);
    if (!c.has_object) {
      EXPECT_FALSE(c.compare_windows) << "a file closed with no object is compared";
      EXPECT_FALSE(c.compare_linux) << "a file closed with no object is compared";
    }
    if (c.compare_linux) {
      EXPECT_TRUE(linux_agrees(c)) << "compared with the Linux library outside the agreement range";
      ++linux_compared;
    }
  }
  EXPECT_GT(linux_compared, 0u);
}

TEST(OracleInputs, PointerLayoutsAreTheStructures) {
  const auto expected = expected_layouts();
  std::map<std::uint32_t, std::size_t> seen;
  for (const auto& f : oracle::oracle_files()) {
    for (const auto& o : f.objects) {
      SCOPED_TRACE(f.name + "/" + o.name);
      ASSERT_GE(o.bytes.size(), 16u);
      const auto type = static_cast<std::uint32_t>(le(o.bytes, 12, 4));
      const auto it = expected.find(type);
      if (it == expected.end()) {
        EXPECT_TRUE(o.pointers.empty()) << "pointer members listed for type " << type;
        continue;
      }
      ++seen[type];
      EXPECT_EQ(o.memory_size, it->second.memory_size) << "type " << type;
      ASSERT_EQ(o.pointers.size(), it->second.pointers.size()) << "type " << type;
      for (std::size_t i = 0; i < o.pointers.size(); ++i) {
        const auto& got = o.pointers[i];
        const auto& want = it->second.pointers[i];
        EXPECT_EQ(got.slot, want.slot) << "type " << type << ", pointer " << i;
        EXPECT_EQ(got.length_at, want.length_at) << "type " << type << ", pointer " << i;
        EXPECT_EQ(got.length_width, want.length_width) << "type " << type << ", pointer " << i;
        EXPECT_EQ(got.unit, want.unit) << "type " << type << ", pointer " << i;
      }
    }
  }
  for (const auto& [type, layout] : expected) {
    EXPECT_GT(seen[type], 0u) << "no listed object of type " << type;
  }
}

TEST(OracleInputs, WideTextAtThePlatformWidth) {
  const auto files = oracle::oracle_files();
  std::size_t checked = 0;
  for (const auto& o : oracle::written_objects(files)) {
    if (le(o.bytes, 12, 4) != 118) {
      continue;
    }
    SCOPED_TRACE(o.name);
    // The text follows the 60-byte fixed part; the three length members
    // (+48, +52, +56) count its units.
    const std::uint64_t units = le(o.bytes, 48, 4) + le(o.bytes, 52, 4) + le(o.bytes, 56, 4);
    ASSERT_GT(units, 0u);
    ASSERT_GE(o.bytes.size(), 60u);
    EXPECT_EQ(o.bytes.size() - 60, units * sizeof(wchar_t)) << "the text is not at wchar_t's width";
    for (const auto& p : o.pointers) {
      EXPECT_EQ(p.unit, sizeof(wchar_t));
    }
    ++checked;
  }
  EXPECT_GT(checked, 0u);
}
