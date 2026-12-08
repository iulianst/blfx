// Sizes, alignments and member offsets of the binlog-compatible C header's
// object headers (CAN_and_General §3.1.3 to §3.1.6), file statistics
// structures and system time, against the reference library's measured
// layouts, written out here by hand (docs/format-notes.md §17). The same on
// 64-bit Windows and Linux.
#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <type_traits>

TEST(CabiHeaders, Layout) {
  EXPECT_EQ(sizeof(VBLObjectHeaderBase), 16u);
  EXPECT_EQ(alignof(VBLObjectHeaderBase), 4u);
  EXPECT_EQ(offsetof(VBLObjectHeaderBase, mSignature), 0u);
  EXPECT_EQ(offsetof(VBLObjectHeaderBase, mHeaderSize), 4u);
  EXPECT_EQ(offsetof(VBLObjectHeaderBase, mHeaderVersion), 6u);
  EXPECT_EQ(offsetof(VBLObjectHeaderBase, mObjectSize), 8u);
  EXPECT_EQ(offsetof(VBLObjectHeaderBase, mObjectType), 12u);

  EXPECT_EQ(sizeof(VBLObjectHeader), 32u);
  EXPECT_EQ(alignof(VBLObjectHeader), 8u);
  EXPECT_EQ(offsetof(VBLObjectHeader, mBase), 0u);
  EXPECT_EQ(offsetof(VBLObjectHeader, mObjectFlags), 16u);
  EXPECT_EQ(offsetof(VBLObjectHeader, mClientIndex), 20u);
  EXPECT_EQ(offsetof(VBLObjectHeader, mObjectVersion), 22u);
  EXPECT_EQ(offsetof(VBLObjectHeader, mObjectTimeStamp), 24u);

  EXPECT_EQ(sizeof(VBLObjectHeader2), 40u);
  EXPECT_EQ(alignof(VBLObjectHeader2), 8u);
  EXPECT_EQ(offsetof(VBLObjectHeader2, mBase), 0u);
  EXPECT_EQ(offsetof(VBLObjectHeader2, mObjectFlags), 16u);
  EXPECT_EQ(offsetof(VBLObjectHeader2, mTimeStampStatus), 20u);
  EXPECT_EQ(offsetof(VBLObjectHeader2, mReserved1), 21u);
  EXPECT_EQ(offsetof(VBLObjectHeader2, mObjectVersion), 22u);
  EXPECT_EQ(offsetof(VBLObjectHeader2, mObjectTimeStamp), 24u);
  EXPECT_EQ(offsetof(VBLObjectHeader2, mOriginalTimeStamp), 32u);

  EXPECT_EQ(sizeof(VBLVarObjectHeader), 32u);
  EXPECT_EQ(alignof(VBLVarObjectHeader), 8u);
  EXPECT_EQ(offsetof(VBLVarObjectHeader, mBase), 0u);
  EXPECT_EQ(offsetof(VBLVarObjectHeader, mObjectFlags), 16u);
  EXPECT_EQ(offsetof(VBLVarObjectHeader, mObjectStaticSize), 20u);
  EXPECT_EQ(offsetof(VBLVarObjectHeader, mObjectVersion), 22u);
  EXPECT_EQ(offsetof(VBLVarObjectHeader, mObjectTimeStamp), 24u);
}

TEST(CabiHeaders, SystemTime) {
  EXPECT_EQ(sizeof(SYSTEMTIME), 16u);
  EXPECT_EQ(alignof(SYSTEMTIME), 2u);
  // The members in their measured order. The names are the Windows SDK's on
  // every target, so this compiles against both definitions.
  SYSTEMTIME t{};
  t.wYear = 2021;
  t.wMonth = 3;
  t.wDayOfWeek = 2;
  t.wDay = 9;
  t.wHour = 13;
  t.wMinute = 14;
  t.wSecond = 15;
  t.wMilliseconds = 678;
  EXPECT_EQ(offsetof(SYSTEMTIME, wYear), 0u);
  EXPECT_EQ(offsetof(SYSTEMTIME, wMonth), 2u);
  EXPECT_EQ(offsetof(SYSTEMTIME, wDayOfWeek), 4u);
  EXPECT_EQ(offsetof(SYSTEMTIME, wDay), 6u);
  EXPECT_EQ(offsetof(SYSTEMTIME, wHour), 8u);
  EXPECT_EQ(offsetof(SYSTEMTIME, wMinute), 10u);
  EXPECT_EQ(offsetof(SYSTEMTIME, wSecond), 12u);
  EXPECT_EQ(offsetof(SYSTEMTIME, wMilliseconds), 14u);
  EXPECT_EQ(sizeof(t.wYear), 2u);
  EXPECT_EQ(t.wMilliseconds, 678);
  // Each member is an unsigned short, on both definitions.
  static_assert(std::is_same_v<decltype(t.wYear), unsigned short>);
  static_assert(std::is_same_v<decltype(t.wMonth), unsigned short>);
  static_assert(std::is_same_v<decltype(t.wDayOfWeek), unsigned short>);
  static_assert(std::is_same_v<decltype(t.wDay), unsigned short>);
  static_assert(std::is_same_v<decltype(t.wHour), unsigned short>);
  static_assert(std::is_same_v<decltype(t.wMinute), unsigned short>);
  static_assert(std::is_same_v<decltype(t.wSecond), unsigned short>);
  static_assert(std::is_same_v<decltype(t.wMilliseconds), unsigned short>);
  static_assert(std::is_same_v<PSYSTEMTIME, SYSTEMTIME*>);
  static_assert(std::is_same_v<LPSYSTEMTIME, SYSTEMTIME*>);
}

TEST(CabiHeaders, FileStatistics) {
  EXPECT_EQ(sizeof(VBLFileStatistics), 32u);
  EXPECT_EQ(alignof(VBLFileStatistics), 8u);
  EXPECT_EQ(offsetof(VBLFileStatistics, mStatisticsSize), 0u);
  EXPECT_EQ(offsetof(VBLFileStatistics, mApplicationID), 4u);
  EXPECT_EQ(offsetof(VBLFileStatistics, mApplicationMajor), 5u);
  EXPECT_EQ(offsetof(VBLFileStatistics, mApplicationMinor), 6u);
  EXPECT_EQ(offsetof(VBLFileStatistics, mApplicationBuild), 7u);
  EXPECT_EQ(offsetof(VBLFileStatistics, mFileSize), 8u);
  EXPECT_EQ(offsetof(VBLFileStatistics, mUncompressedFileSize), 16u);
  EXPECT_EQ(offsetof(VBLFileStatistics, mObjectCount), 24u);
  EXPECT_EQ(offsetof(VBLFileStatistics, mObjectsRead), 28u);

  EXPECT_EQ(sizeof(VBLFileStatisticsEx), 136u);
  EXPECT_EQ(alignof(VBLFileStatisticsEx), 8u);
  EXPECT_EQ(offsetof(VBLFileStatisticsEx, mStatisticsSize), 0u);
  EXPECT_EQ(offsetof(VBLFileStatisticsEx, mApplicationID), 4u);
  EXPECT_EQ(offsetof(VBLFileStatisticsEx, mApplicationMajor), 5u);
  EXPECT_EQ(offsetof(VBLFileStatisticsEx, mApplicationMinor), 6u);
  EXPECT_EQ(offsetof(VBLFileStatisticsEx, mApplicationBuild), 7u);
  EXPECT_EQ(offsetof(VBLFileStatisticsEx, mFileSize), 8u);
  EXPECT_EQ(offsetof(VBLFileStatisticsEx, mUncompressedFileSize), 16u);
  EXPECT_EQ(offsetof(VBLFileStatisticsEx, mObjectCount), 24u);
  EXPECT_EQ(offsetof(VBLFileStatisticsEx, mObjectsRead), 28u);
  EXPECT_EQ(offsetof(VBLFileStatisticsEx, mMeasurementStartTime), 32u);
  EXPECT_EQ(offsetof(VBLFileStatisticsEx, mLastObjectTime), 48u);
  EXPECT_EQ(offsetof(VBLFileStatisticsEx, mReserved), 64u);
  EXPECT_EQ(sizeof(VBLFileStatisticsEx{}.mReserved), 72u);
  // binlog 5.9.2's spelling of the same 72 bytes (docs/format-notes.md §17).
  EXPECT_EQ(offsetof(VBLFileStatisticsEx, mMeasurementStartTimeNs), 64u);
  EXPECT_EQ(offsetof(VBLFileStatisticsEx, mTimezoneInfoValid), 68u);
  EXPECT_EQ(offsetof(VBLFileStatisticsEx, mIsDST), 69u);
  EXPECT_EQ(offsetof(VBLFileStatisticsEx, mUTCOffset), 70u);
  EXPECT_EQ(offsetof(VBLFileStatisticsEx, mLastObjectTimeNs), 72u);
  EXPECT_EQ(offsetof(VBLFileStatisticsEx, blfx_reserved_tail), 76u);
  EXPECT_EQ(sizeof(VBLFileStatisticsEx{}.blfx_reserved_tail), 60u);
  static_assert(std::is_same_v<decltype(VBLFileStatisticsEx{}.mMeasurementStartTimeNs), std::uint32_t>);
  static_assert(std::is_same_v<decltype(VBLFileStatisticsEx{}.mTimezoneInfoValid), std::uint8_t>);
  static_assert(std::is_same_v<decltype(VBLFileStatisticsEx{}.mIsDST), std::uint8_t>);
  static_assert(std::is_same_v<decltype(VBLFileStatisticsEx{}.mUTCOffset), std::int16_t>);
  static_assert(std::is_same_v<decltype(VBLFileStatisticsEx{}.mLastObjectTimeNs), std::uint32_t>);
  static_assert(std::is_standard_layout_v<VBLFileStatisticsEx>);
  static_assert(std::is_trivially_copyable_v<VBLFileStatisticsEx>);
}

// The 72 bytes from +64 are one union whose first member is binlog 5.5.6's
// mReserved[18]: {} zeroes all of them (C's {0}: blfx_cabi_layout_c), and
// the two spellings name the same bytes.
TEST(CabiHeaders, StatisticsUnionZeroedAndShared) {
  unsigned char zero[72] = {};
  {
    VBLFileStatisticsEx x;
    std::memset(&x, 0xCC, sizeof x);
    new (&x) VBLFileStatisticsEx{};
    EXPECT_EQ(std::memcmp(reinterpret_cast<const unsigned char*>(&x) + 64, zero, 72), 0);
  }
  VBLFileStatisticsEx x{};
  const std::uint32_t ns = 123456789u;
  std::memcpy(&x.mReserved[0], &ns, 4);
  EXPECT_EQ(x.mMeasurementStartTimeNs, ns);
  const unsigned char tz[4] = {1, 1, 0x78, 0x00};
  std::memcpy(&x.mReserved[1], tz, 4);
  EXPECT_EQ(x.mTimezoneInfoValid, 1);
  EXPECT_EQ(x.mIsDST, 1);
  EXPECT_EQ(x.mUTCOffset, 120);
  x.mReserved[17] = 7u;
  EXPECT_EQ(x.blfx_reserved_tail[14], 7u);
}

// The handle and the pointer type names: the exact types, and macros, so
// that const in front of one qualifies the pointee. BL_PLONGLONG is the
// platform's int64_t*: long* on Linux, long long* on Windows.
TEST(CabiHeaders, TypeNames) {
  static_assert(std::is_same_v<BLHANDLE, void*>);
  static_assert(std::is_same_v<BL_LPBYTE, unsigned char*>);
  static_assert(std::is_same_v<BL_LPBYTE, std::uint8_t*>);
  static_assert(std::is_same_v<BL_LPSTR, char*>);
  static_assert(std::is_same_v<BL_LPWSTR, wchar_t*>);
  static_assert(std::is_same_v<BL_PLONGLONG, std::int64_t*>);
#if defined(_WIN32)
  static_assert(std::is_same_v<BL_PLONGLONG, long long*>);
#else
  static_assert(std::is_same_v<BL_PLONGLONG, long*>);
#endif
  static_assert(std::is_same_v<const BL_LPSTR, const char*>);
  static_assert(std::is_same_v<const BL_PLONGLONG, const std::int64_t*>);
  EXPECT_EQ(sizeof(BLHANDLE), sizeof(void*));
  BL_LPBYTE bytes = nullptr;
  BL_LPSTR text = nullptr;
  BL_LPWSTR wide = nullptr;
  BL_PLONGLONG longlong = nullptr;
  EXPECT_EQ(sizeof(*bytes), 1u);
  EXPECT_EQ(sizeof(*text), 1u);
  EXPECT_EQ(sizeof(*wide), sizeof(wchar_t));
  EXPECT_EQ(sizeof(*longlong), 8u);
}
