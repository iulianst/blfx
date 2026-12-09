// C interface statistics (docs/format-notes.md §18): BLGetFileStatistics and
// BLGetFileStatisticsEx fill every member that lies wholly within the
// smaller of the size the caller states in the first four bytes and the
// function's own structure size (32 and 136 bytes), never write the size
// field, and fail for a stated size below 4. The member offsets and the
// expected values are written by hand (docs/format-notes.md §2, §17).
#include "blf_builder.hpp"
#include "cabi_files.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <memory>
#include <vector>

namespace {

using blfx::test::narrow;
using blfx::test::scratch_dir;

constexpr uint32_t read_mode = 0x80000000u;
constexpr uint32_t write_mode = 0x40000000u;

// The members of the statistics structures: offset and width.
struct member {
  std::size_t offset, size;
};
constexpr member basic_members[] = {{4, 1}, {5, 1}, {6, 1}, {7, 1}, {8, 8}, {16, 8}, {24, 4}, {28, 4}};
constexpr member ex_members[] = {{4, 1},  {5, 1},  {6, 1},  {7, 1},  {8, 8},  {16, 8}, {24, 4},
                                 {28, 4}, {32, 16}, {48, 16}, {64, 4}, {68, 1}, {69, 1}, {70, 2},
                                 {72, 4}, {76, 60}};

void put_le(std::vector<unsigned char>& b, std::size_t offset, std::uint64_t v, std::size_t size) {
  for (std::size_t i = 0; i < size; ++i) {
    b[offset + i] = static_cast<unsigned char>(v >> (8 * i));
  }
}

// A read-side file whose header carries distinct values (docs/format-notes.md
// §2): application id 7 (0x0C), major 8 (0x0E), minor 9 (0x0F), build 10
// (0x24), file length 0x0102030405060708 (0x10), uncompressed size
// 0x1112131415161718 (0x18), object count 0x21222324 (0x20), start time
// 2020-01-02 (Thursday) 04:05:06.007 (0x28) and last object time 2021-12-31
// (Friday) 23:59:58.999 (0x38); one stored container with three objects.
// The start-time-2 bytes as binlog 5.9.2 wrote them for a start of
// 123456789 ns, time zone valid, daylight saving, UTC+120 minutes and an
// object 1 ms later (docs/format-notes.md §2): 0x25 `tz_flags` (default
// 0x03), 0x26 `utc_offset` (two bytes, default 0x0078), 0x58 123456789 and
// 0x5C 456789.
void write_read_file(const std::filesystem::path& p, std::uint8_t tz_flags = 0x03,
                     std::uint16_t utc_offset = 0x0078) {
  blfx::test::blf_builder b;
  b.put_u32(0x0C, 7u | (6u << 8) | (8u << 16) | (9u << 24));
  b.put_u64(0x10, 0x0102030405060708ull);
  b.put_u64(0x18, 0x1112131415161718ull);
  b.put_u32(0x20, 0x21222324u);
  b.put_u32(0x24, 10u | (std::uint32_t{tz_flags} << 8) | (std::uint32_t{utc_offset} << 16));
  b.put_u32(0x58, 123456789u);
  b.put_u32(0x5C, 456789u);
  const std::uint16_t start[8] = {2020, 1, 4, 2, 4, 5, 6, 7};
  const std::uint16_t last[8] = {2021, 12, 5, 31, 23, 59, 58, 999};
  for (std::uint64_t i = 0; i < 8; ++i) {
    b.put_u16(0x28 + 2 * i, start[i]);
    b.put_u16(0x38 + 2 * i, last[i]);
  }
  std::vector<std::byte> payload;
  for (std::uint32_t i = 0; i < 3; ++i) {
    const auto o = blfx::test::make_object(86, 56, i + 1);
    payload.insert(payload.end(), o.begin(), o.end());
  }
  b.container(payload);
  blfx::test::write_file(p, b.bytes());
}

// The 136 bytes the read-side file's handle reports, by hand.
std::vector<unsigned char> read_file_image() {
  std::vector<unsigned char> b(136, 0);
  b[4] = 7;
  b[5] = 8;
  b[6] = 9;
  b[7] = 10;
  put_le(b, 8, 0x0102030405060708ull, 8);
  put_le(b, 16, 0x1112131415161718ull, 8);
  put_le(b, 24, 0x21222324u, 4);
  put_le(b, 28, 0, 4);
  const std::uint16_t start[8] = {2020, 1, 4, 2, 4, 5, 6, 7};
  const std::uint16_t last[8] = {2021, 12, 5, 31, 23, 59, 58, 999};
  for (std::size_t i = 0; i < 8; ++i) {
    put_le(b, 32 + 2 * i, start[i], 2);
    put_le(b, 48 + 2 * i, last[i], 2);
  }
  // +64..+75 as binlog 5.9.2 reported them for those header bytes
  // (docs/format-notes.md §18): 15 cd 5b 07 01 01 78 00 55 f8 06 00.
  const unsigned char start_time_2[12] = {0x15, 0xcd, 0x5b, 0x07, 0x01, 0x01, 0x78, 0x00, 0x55, 0xf8, 0x06, 0x00};
  std::memcpy(b.data() + 64, start_time_2, sizeof start_time_2);
  return b;
}

class read_handle {
public:
  explicit read_handle(std::uint8_t tz_flags = 0x03, std::uint16_t utc_offset = 0x0078) {
    write_read_file(dir_ / "r.blf", tz_flags, utc_offset);
    h_ = BLCreateFile(narrow(dir_ / "r.blf").c_str(), read_mode);
  }
  read_handle(const read_handle&) = delete;
  read_handle& operator=(const read_handle&) = delete;
  ~read_handle() { BLCloseHandle(h_); }
  BLHANDLE get() const noexcept { return h_; }

private:
  scratch_dir dir_;
  BLHANDLE h_ = nullptr;
};

// A buffer of `size` + 64 guard bytes of 0xCC with `stated` in its first four
// bytes (when it holds them).
std::vector<unsigned char> canary_buffer(std::size_t size, std::uint32_t stated) {
  std::vector<unsigned char> b(size + 64, 0xCC);
  if (size >= 4) {
    std::memcpy(b.data(), &stated, 4);
  }
  return b;
}

// What a call with `stated` must leave in a buffer of `size` + 64 guard
// bytes: the members within min(stated, own) from `image`, every other byte
// as it was.
std::vector<unsigned char> expected_after(std::size_t size, std::uint32_t stated, std::size_t own,
                                          const std::vector<unsigned char>& image, const member* members,
                                          std::size_t n) {
  std::vector<unsigned char> b = canary_buffer(size, stated);
  const std::size_t limit = stated < own ? stated : own;
  for (std::size_t i = 0; i < n; ++i) {
    if (members[i].offset + members[i].size <= limit) {
      std::memcpy(b.data() + members[i].offset, image.data() + members[i].offset, members[i].size);
    }
  }
  return b;
}

// Red-first (mutation: the basic call capped at 136): a basic call whose
// size field claims 136 writes 32 bytes, not 136, into a 32-byte structure.
TEST(CabiStats, Size136On32ByteBufferCanary) {
  read_handle r;
  ASSERT_NE(r.get(), BLINVALID_HANDLE_VALUE);
  struct {
    VBLFileStatistics s;
    unsigned char canary[128];
  } buf;
  std::memset(&buf, 0xCC, sizeof buf);
  buf.s.mStatisticsSize = 136;
  ASSERT_EQ(BLGetFileStatistics(r.get(), &buf.s), 1);
  for (std::size_t i = 0; i < sizeof buf.canary; ++i) {
    ASSERT_EQ(buf.canary[i], 0xCC) << "canary byte " << i;
  }
  EXPECT_EQ(buf.s.mStatisticsSize, 136u);  // not rewritten
  EXPECT_EQ(buf.s.mApplicationID, 7);
  EXPECT_EQ(buf.s.mApplicationMajor, 8);
  EXPECT_EQ(buf.s.mApplicationMinor, 9);
  EXPECT_EQ(buf.s.mApplicationBuild, 10);
  EXPECT_EQ(buf.s.mFileSize, 0x0102030405060708ull);
  EXPECT_EQ(buf.s.mUncompressedFileSize, 0x1112131415161718ull);
  EXPECT_EQ(buf.s.mObjectCount, 0x21222324u);
  EXPECT_EQ(buf.s.mObjectsRead, 0u);
}

// The same on exact-size heap blocks, so AddressSanitizer reports any byte
// written past them: a 32-byte block claiming 136 and 0xFFFFFFFF for the
// basic call, a 136-byte block claiming 0xFFFFFFFF for the extended one.
TEST(CabiStats, ExactSizeHeapBuffers) {
  read_handle r;
  ASSERT_NE(r.get(), BLINVALID_HANDLE_VALUE);
  for (const std::uint32_t stated : {136u, 0xFFFFFFFFu}) {
    auto basic = std::make_unique<VBLFileStatistics>();
    basic->mStatisticsSize = stated;
    EXPECT_EQ(BLGetFileStatistics(r.get(), basic.get()), 1);
    EXPECT_EQ(basic->mObjectCount, 0x21222324u);
    auto ex = std::make_unique<VBLFileStatisticsEx>();
    ex->mStatisticsSize = stated;
    EXPECT_EQ(BLGetFileStatisticsEx(r.get(), ex.get()), 1);
    EXPECT_EQ(ex->mLastObjectTime.wMilliseconds, 999);
  }
  // Exact-size blocks cutting the start-time-2 members: 70 bytes (the
  // offset at +70 cut), 64 (all of them cut), 72 and 76.
  for (const std::uint32_t stated : {64u, 70u, 72u, 76u}) {
    auto heap = std::make_unique<unsigned char[]>(stated);
    std::memcpy(heap.get(), &stated, 4);
    EXPECT_EQ(BLGetFileStatisticsEx(r.get(), reinterpret_cast<VBLFileStatisticsEx*>(heap.get())), 1);
  }
}

// The read rules for +64..+75 (docs/format-notes.md §18): +64 and +72 as the
// header's 0x58 and 0x5C hold them; +68 bit 0 of 0x25; +69 bit 1 and +70 the
// two-byte offset at 0x26 only when bit 0 is set, else 0; bits 2 to 7 of
// 0x25 ignored.
TEST(CabiStats, StartTime2ReadRules) {
  struct row {
    std::uint8_t flags;
    std::uint16_t offset;
    unsigned char want[12];
  };
  const row rows[] = {
      {0x03, 0x0078, {0x15, 0xcd, 0x5b, 0x07, 1, 1, 0x78, 0x00, 0x55, 0xf8, 0x06, 0x00}},
      {0x01, 0xFFC4, {0x15, 0xcd, 0x5b, 0x07, 1, 0, 0xC4, 0xFF, 0x55, 0xf8, 0x06, 0x00}},
      {0x02, 0x0078, {0x15, 0xcd, 0x5b, 0x07, 0, 0, 0x00, 0x00, 0x55, 0xf8, 0x06, 0x00}},
      {0x00, 0x0078, {0x15, 0xcd, 0x5b, 0x07, 0, 0, 0x00, 0x00, 0x55, 0xf8, 0x06, 0x00}},
      {0xFD, 0xFF4A, {0x15, 0xcd, 0x5b, 0x07, 1, 0, 0x4A, 0xFF, 0x55, 0xf8, 0x06, 0x00}},
      {0xFE, 0xFF4A, {0x15, 0xcd, 0x5b, 0x07, 0, 0, 0x00, 0x00, 0x55, 0xf8, 0x06, 0x00}},
  };
  for (const row& t : rows) {
    SCOPED_TRACE(static_cast<unsigned>(t.flags));
    read_handle r(t.flags, t.offset);
    ASSERT_NE(r.get(), BLINVALID_HANDLE_VALUE);
    auto b = canary_buffer(136, 136);
    ASSERT_EQ(BLGetFileStatisticsEx(r.get(), reinterpret_cast<VBLFileStatisticsEx*>(b.data())), 1);
    EXPECT_EQ(std::vector<unsigned char>(b.begin() + 64, b.begin() + 76),
              std::vector<unsigned char>(std::begin(t.want), std::end(t.want)));
    EXPECT_EQ(std::vector<unsigned char>(b.begin() + 76, b.begin() + 136), std::vector<unsigned char>(60, 0));
    VBLFileStatisticsEx x{};
    std::memcpy(&x, b.data(), sizeof x);
    EXPECT_EQ(x.mMeasurementStartTimeNs, 123456789u);
    EXPECT_EQ(x.mLastObjectTimeNs, 456789u);
    EXPECT_EQ(x.mTimezoneInfoValid, t.want[4]);
    EXPECT_EQ(x.mIsDST, t.want[5]);
  }
}

TEST(CabiStats, SizeBelow4) {
  read_handle r;
  ASSERT_NE(r.get(), BLINVALID_HANDLE_VALUE);
  for (std::uint32_t stated = 0; stated < 4; ++stated) {
    auto b = canary_buffer(136, stated);
    EXPECT_EQ(BLGetFileStatistics(r.get(), reinterpret_cast<VBLFileStatistics*>(b.data())), 0);
    EXPECT_EQ(b, canary_buffer(136, stated)) << stated;
    EXPECT_EQ(BLGetFileStatisticsEx(r.get(), reinterpret_cast<VBLFileStatisticsEx*>(b.data())), 0);
    EXPECT_EQ(b, canary_buffer(136, stated)) << stated;
  }
}

// Every stated size around a member boundary: exactly the whole members
// within min(stated, own size) are written, nothing else, and the size
// field keeps the caller's value.
TEST(CabiStats, FillsWholeMembersWithinStatedSize) {
  read_handle r;
  ASSERT_NE(r.get(), BLINVALID_HANDLE_VALUE);
  const auto image = read_file_image();
  const std::uint32_t sizes[] = {4,  5,  6,  7,  8,  9,  15, 16, 17, 23, 24,  27,  28,  31,  32,  33,
                                 47, 48, 63, 64, 65, 67, 68, 69, 70, 71, 72,  75,  76,  77,  100, 135,
                                 136, 137, 200, 0xFFFFFFFFu};
  for (const std::uint32_t stated : sizes) {
    auto b = canary_buffer(136, stated);
    ASSERT_EQ(BLGetFileStatistics(r.get(), reinterpret_cast<VBLFileStatistics*>(b.data())), 1);
    EXPECT_EQ(b, expected_after(136, stated, 32, image, basic_members, std::size(basic_members)))
        << "basic, stated " << stated;
    b = canary_buffer(136, stated);
    ASSERT_EQ(BLGetFileStatisticsEx(r.get(), reinterpret_cast<VBLFileStatisticsEx*>(b.data())), 1);
    EXPECT_EQ(b, expected_after(136, stated, 136, image, ex_members, std::size(ex_members)))
        << "extended, stated " << stated;
  }
}

TEST(CabiStats, NullStructure) {
  read_handle r;
  ASSERT_NE(r.get(), BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLGetFileStatistics(r.get(), nullptr), 0);
  EXPECT_EQ(BLGetFileStatisticsEx(r.get(), nullptr), 0);
}

// A write handle reports the header as close would write it now
// (docs/format-notes.md §2, §8): the setters' values, the provisional
// header's 144 bytes as the file and uncompressed sizes, no objects, and
// with no object written the last object time equal to the start time.
TEST(CabiStats, WriteHandleValues) {
  scratch_dir dir;
  BLHANDLE w = BLCreateFile(narrow(dir / "w.blf").c_str(), write_mode);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  ASSERT_EQ(BLSetApplication(w, 5, 1, 2, 3), 1);
  SYSTEMTIME t{2021, 3, 2, 9, 13, 14, 15, 678};  // a Tuesday
  ASSERT_EQ(BLSetMeasurementStartTime(w, &t), 1);

  VBLFileStatisticsEx x;
  std::memset(&x, 0xCC, sizeof x);
  x.mStatisticsSize = 136;
  ASSERT_EQ(BLGetFileStatisticsEx(w, &x), 1);
  EXPECT_EQ(x.mStatisticsSize, 136u);
  EXPECT_EQ(x.mApplicationID, 5);
  EXPECT_EQ(x.mApplicationMajor, 1);
  EXPECT_EQ(x.mApplicationMinor, 2);
  EXPECT_EQ(x.mApplicationBuild, 3);
  EXPECT_EQ(x.mFileSize, 144u);
  EXPECT_EQ(x.mUncompressedFileSize, 144u);
  EXPECT_EQ(x.mObjectCount, 0u);
  EXPECT_EQ(x.mObjectsRead, 0u);
  const std::uint16_t expected_time[8] = {2021, 3, 2, 9, 13, 14, 15, 678};
  const auto* start = reinterpret_cast<const unsigned char*>(&x) + 32;
  const auto* last = reinterpret_cast<const unsigned char*>(&x) + 48;
  for (std::size_t i = 0; i < 8; ++i) {
    std::uint16_t s = 0;
    std::uint16_t l = 0;
    std::memcpy(&s, start + 2 * i, 2);
    std::memcpy(&l, last + 2 * i, 2);
    EXPECT_EQ(s, expected_time[i]) << "start field " << i;
    EXPECT_EQ(l, expected_time[i]) << "last field " << i;
  }
  for (const uint32_t v : x.mReserved) {
    EXPECT_EQ(v, 0u);
  }

  VBLFileStatistics s;
  std::memset(&s, 0xCC, sizeof s);
  s.mStatisticsSize = 32;
  ASSERT_EQ(BLGetFileStatistics(w, &s), 1);
  EXPECT_EQ(s.mApplicationID, 5);
  EXPECT_EQ(s.mFileSize, 144u);
  EXPECT_EQ(s.mObjectCount, 0u);
  EXPECT_EQ(BLCloseHandle(w), 1);
}

// A write handle reports the start-time-2 values close() will write (+64..+75,
// docs/format-notes.md §2, §3, §18): after BLSetMeasurementStartTime2(start,
// 123456789, valid, UTC+120, daylight saving) and a CAN message at 1 ms,
// +64 123456789, +68 1, +69 1, +70 120 and +72 456789; the last object time
// .802; +76.. zero.
TEST(CabiStats, WriteHandleStartTime2) {
  scratch_dir dir;
  BLHANDLE w = BLCreateFile(narrow(dir / "w.blf").c_str(), write_mode);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  SYSTEMTIME t{2021, 3, 2, 9, 13, 14, 15, 678};
  ASSERT_EQ(BLSetMeasurementStartTime2(w, &t, 123456789u, 1, 120, 1), 1);
  VBLCANMessage2 m;
  std::memset(&m, 0, sizeof m);
  m.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
  m.mHeader.mBase.mHeaderSize = 32;
  m.mHeader.mBase.mHeaderVersion = 1;
  m.mHeader.mBase.mObjectSize = sizeof m;
  m.mHeader.mBase.mObjectType = BL_OBJ_TYPE_CAN_MESSAGE2;
  m.mHeader.mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS;
  m.mHeader.mObjectTimeStamp = 1000000;
  ASSERT_EQ(BLWriteObject(w, &m.mHeader.mBase), 1);
  auto b = canary_buffer(136, 136);
  ASSERT_EQ(BLGetFileStatisticsEx(w, reinterpret_cast<VBLFileStatisticsEx*>(b.data())), 1);
  const unsigned char want[12] = {0x15, 0xcd, 0x5b, 0x07, 1, 1, 0x78, 0x00, 0x55, 0xf8, 0x06, 0x00};
  EXPECT_EQ(std::vector<unsigned char>(b.begin() + 64, b.begin() + 76),
            std::vector<unsigned char>(std::begin(want), std::end(want)));
  EXPECT_EQ(std::vector<unsigned char>(b.begin() + 76, b.begin() + 136), std::vector<unsigned char>(60, 0));
  std::uint16_t ms = 0;
  std::memcpy(&ms, b.data() + 48 + 14, 2);
  EXPECT_EQ(ms, 802u);
  EXPECT_EQ(BLCloseHandle(w), 1);
}

// A write handle before BLCloseHandle (docs/format-notes.md §8, §18): the
// statistics describe the data written so far, the held container
// included and no closing tail counted (3 CAN messages: 144 + 32 + 168
// uncompressed); after the close the file holds the tail, which the
// statistics did not count.
TEST(CabiStats, WriteHandleBeforeClose) {
  scratch_dir dir;
  const auto path = dir / "w.blf";
  BLHANDLE w = BLCreateFile(narrow(path).c_str(), write_mode);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  for (std::uint64_t i = 0; i < 3; ++i) {
    VBLCANMessage2 m;
    std::memset(&m, 0, sizeof m);
    m.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
    m.mHeader.mBase.mHeaderSize = 32;
    m.mHeader.mBase.mHeaderVersion = 1;
    m.mHeader.mBase.mObjectSize = sizeof m;
    m.mHeader.mBase.mObjectType = BL_OBJ_TYPE_CAN_MESSAGE2;
    m.mHeader.mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS;
    m.mHeader.mObjectTimeStamp = 1000000 * (i + 1);
    ASSERT_EQ(BLWriteObject(w, &m.mHeader.mBase), 1);
  }
  VBLFileStatisticsEx x;
  std::memset(&x, 0xCC, sizeof x);
  x.mStatisticsSize = 136;
  ASSERT_EQ(BLGetFileStatisticsEx(w, &x), 1);
  EXPECT_EQ(x.mUncompressedFileSize, 144u + 32u + 3u * 56u);
  EXPECT_EQ(x.mObjectCount, 3u);
  EXPECT_EQ(BLCloseHandle(w), 1);
  const auto f = blfx::test::file_bytes(path);
  ASSERT_GE(f.size(), 144u);
  EXPECT_NE(blfx::test::read_le(f, 0x48, 8), 0u);
  EXPECT_GT(blfx::test::read_le(f, 0x18, 8), 144u + 32u + 3u * 56u);
  EXPECT_EQ(blfx::test::read_le(f, 0x20, 4), 3u);
}

}  // namespace
