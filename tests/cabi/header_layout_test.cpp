// Sizes, alignments and member offsets of the binlog-compatible C header's
// object headers (CAN_and_General §3.1.3 to §3.1.6), file statistics
// structures and system time, against the reference library's measured
// layouts, written out here by hand (docs/format-notes.md §17). The same on
// 64-bit Windows and Linux.
#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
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
