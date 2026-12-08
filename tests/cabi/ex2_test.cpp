// The Ex2 create functions (docs/format-notes.md §19): BLCreateFileEx2 and
// BLCreateFileEx2W behave as BLCreateFileEx and BLCreateFileExW whatever
// callback they are given (none, one of the basic interface, one of the
// extended interface passed without a cast), and the callback is never
// called: not while writing, flushing, reading or closing, not on a refused
// write, a damaged file, a missing file or a refused create.
// BLCreateFileEx3W, which takes a provider-info pointer as well, behaves as
// BLCreateFileEx2W (tests at the end).
#include "blf_builder.hpp"
#include "cabi_files.hpp"
#include "seek_file.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace {

using blfx::test::file_bytes;
using blfx::test::narrow;
using blfx::test::scratch_dir;
using blfx::test::wide;

constexpr uint32_t read_mode = 0x80000000u;
constexpr uint32_t write_mode = 0x40000000u;

// Records every call it gets.
struct message_recorder : IBLCallback {
  int messages = 0;
  void OutputMessage(BLMessageType, BLMessageLevel, const char*) override { ++messages; }
};

struct event_recorder : IBLCallback2 {
  int messages = 0;
  int events = 0;
  void OutputMessage(BLMessageType, BLMessageLevel, const char*) override { ++messages; }
  void SignalEvent(BLHANDLE, BLEvent) override { ++events; }
};

// A CAN message (type 86, 56 bytes) at `ns` nanoseconds.
VBLCANMessage2 can_message(std::uint64_t ns, std::uint32_t id) {
  VBLCANMessage2 m;
  std::memset(&m, 0, sizeof m);
  m.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
  m.mHeader.mBase.mHeaderSize = 32;
  m.mHeader.mBase.mHeaderVersion = 1;
  m.mHeader.mBase.mObjectSize = sizeof m;
  m.mHeader.mBase.mObjectType = BL_OBJ_TYPE_CAN_MESSAGE2;
  m.mHeader.mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS;
  m.mHeader.mObjectTimeStamp = ns;
  m.mID = id;
  return m;
}

VBLObjectHeaderBase* base_of(VBLCANMessage2& m) { return &m.mHeader.mBase; }

// The same calls on a write handle `h`: a start time, the application, two
// objects and the close; 1 when each call returned what it returns on a
// write handle.
bool write_fixed_content(BLHANDLE h) {
  SYSTEMTIME t{2021, 3, 2, 9, 13, 14, 15, 678};
  auto a = can_message(1000000, 0x111);
  auto b = can_message(2000000, 0x222);
  return BLSetMeasurementStartTime(h, &t) == 1 && BLSetApplication(h, 5, 1, 2, 3) == 1 &&
         BLWriteObject(h, base_of(a)) == 1 && BLWriteObject(h, base_of(b)) == 1 && BLCloseHandle(h) == 1;
}

// Every object of a read handle, peeked and then read (or skipped, every
// third one) until the stream ends or fails; the number read or skipped.
int read_all(BLHANDLE h) {
  int n = 0;
  for (int i = 0; i < 100000; ++i) {
    VBLObjectHeaderBase base;
    std::memset(&base, 0, sizeof base);
    if (BLPeekObject(h, &base) != 1) {
      break;
    }
    if (i % 3 == 2) {
      if (BLSkipObject(h, &base) != 1) {
        break;
      }
      ++n;
      continue;
    }
    std::vector<std::uint64_t> buffer(1024);
    auto* object = reinterpret_cast<VBLObjectHeaderBase*>(buffer.data());
    std::memcpy(buffer.data(), &base, sizeof base);  // the read takes the peeked header
    if (BLReadObjectSecure(h, object, buffer.size() * sizeof(std::uint64_t)) != 1) {
      break;
    }
    BLFreeObject(h, object);
    ++n;
  }
  return n;
}

// With no callback, one of the basic interface and one of the extended
// interface, the Ex2 create functions give what the Ex ones give on the
// same arguments: the same opened handles, the same refusals (nothing made
// or changed), and the same bytes from the same calls on a write handle.
TEST(CabiEx2, NullCallbackBehavesAsEx) {
  message_recorder basic;
  event_recorder extended;
  IBLCallback* const callbacks[] = {nullptr, &basic, &extended};
  int round = 0;
  for (IBLCallback* const callback : callbacks) {
    SCOPED_TRACE(round);
    scratch_dir dir;
    blfx::test::write_empty_blf(dir / "e.blf");
    const auto existing = narrow(dir / "e.blf");
    const std::wstring existing_w = wide(dir / "e.blf");
    const auto before = file_bytes(dir / "e.blf");

    // Opened for reading, narrow and wide, with and without an empty
    // provider and a host: a read handle, as with the Ex functions.
    for (BLHANDLE h : {BLCreateFileEx2(existing.c_str(), read_mode, nullptr, nullptr, callback),
                       BLCreateFileEx2(existing.c_str(), read_mode | write_mode, "", "some host", callback),
                       BLCreateFileEx2W(existing_w.c_str(), read_mode, nullptr, nullptr, callback),
                       BLCreateFileEx2W(existing_w.c_str(), read_mode, L"", L"some host", callback)}) {
      ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
      uint32_t count = 7;
      EXPECT_EQ(BLGetNumCommentAttributes(h, &count), 1);
      EXPECT_EQ(count, 0u);
      EXPECT_EQ(BLSetApplication(h, 1, 1, 1, 1), 0);
      EXPECT_EQ(BLCloseHandle(h), 1);
    }
    EXPECT_EQ(file_bytes(dir / "e.blf"), before);

    // A write handle: the same calls make the same file as through the Ex
    // functions.
    BLHANDLE ex = BLCreateFileEx(narrow(dir / "ex.blf").c_str(), write_mode, nullptr, nullptr);
    ASSERT_NE(ex, BLINVALID_HANDLE_VALUE);
    ASSERT_TRUE(write_fixed_content(ex));
    BLHANDLE ex2 = BLCreateFileEx2(narrow(dir / "ex2.blf").c_str(), write_mode, "", nullptr, callback);
    ASSERT_NE(ex2, BLINVALID_HANDLE_VALUE);
    ASSERT_TRUE(write_fixed_content(ex2));
    BLHANDLE ex2w = BLCreateFileEx2W(wide(dir / "ex2w.blf").c_str(), write_mode, nullptr, L"h", callback);
    ASSERT_NE(ex2w, BLINVALID_HANDLE_VALUE);
    ASSERT_TRUE(write_fixed_content(ex2w));
    const auto made = file_bytes(dir / "ex.blf");
    EXPECT_GT(made.size(), 144u);
    EXPECT_EQ(file_bytes(dir / "ex2.blf"), made);
    EXPECT_EQ(file_bytes(dir / "ex2w.blf"), made);

    // Refused as the Ex functions refuse, before any file is touched: a
    // non-empty provider, an access mode other than the three, no name, an
    // empty name, a missing file for reading, a missing directory.
    const auto fresh = narrow(dir / "fresh.blf");
    const std::wstring fresh_w = wide(dir / "fresh.blf");
    const auto missing = narrow(dir / "missing.blf");
    const auto in_missing_dir = narrow(dir / "no_such_dir" / "x.blf");
    EXPECT_EQ(BLCreateFileEx(existing.c_str(), write_mode, "provider", "host"), BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLCreateFileEx2(existing.c_str(), write_mode, "provider", "host", callback), BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLCreateFileEx2(fresh.c_str(), write_mode, " ", "", callback), BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLCreateFileEx2W(existing_w.c_str(), read_mode, L"x", nullptr, callback), BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLCreateFileEx2W(fresh_w.c_str(), write_mode, L" ", L"", callback), BLINVALID_HANDLE_VALUE);
    for (const uint32_t mode : {0u, 0x20000000u, 0x80000001u, 0xFFFFFFFFu, 1u}) {
      EXPECT_EQ(BLCreateFileEx(fresh.c_str(), mode, nullptr, nullptr), BLINVALID_HANDLE_VALUE);
      EXPECT_EQ(BLCreateFileEx2(fresh.c_str(), mode, nullptr, nullptr, callback), BLINVALID_HANDLE_VALUE)
          << std::hex << mode;
      EXPECT_EQ(BLCreateFileEx2W(fresh_w.c_str(), mode, nullptr, nullptr, callback), BLINVALID_HANDLE_VALUE)
          << std::hex << mode;
    }
    EXPECT_EQ(BLCreateFileEx2(nullptr, write_mode, nullptr, nullptr, callback), BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLCreateFileEx2W(nullptr, read_mode, nullptr, nullptr, callback), BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLCreateFileEx(missing.c_str(), read_mode, nullptr, nullptr), BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLCreateFileEx2(missing.c_str(), read_mode, nullptr, nullptr, callback), BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLCreateFileEx2W(wide(dir / "missing.blf").c_str(), read_mode, nullptr, nullptr, callback),
              BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLCreateFileEx(in_missing_dir.c_str(), write_mode, nullptr, nullptr), BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLCreateFileEx2(in_missing_dir.c_str(), write_mode, nullptr, nullptr, callback),
              BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(file_bytes(dir / "e.blf"), before);
    EXPECT_FALSE(std::filesystem::exists(dir / "fresh.blf"));
    EXPECT_FALSE(std::filesystem::exists(dir / "missing.blf"));
    ++round;
  }
  EXPECT_EQ(basic.messages, 0);
  EXPECT_EQ(extended.messages, 0);
  EXPECT_EQ(extended.events, 0);
}

// A scripted session through handles made with a recording callback of each
// interface: writes (refused ones included), flushes, reads, seeks and
// closes of normal and damaged files, failed opens and refused creates. No
// call reaches either callback.
TEST(CabiEx2, RecordingCallbackNeverCalled) {
  message_recorder basic;
  event_recorder extended;
  scratch_dir dir;

  // Writing, narrow with the extended interface and wide with the basic one.
  const auto written = narrow(dir / "w.blf");
  BLHANDLE handles[] = {BLCreateFileEx2(written.c_str(), write_mode, nullptr, nullptr, &extended),
                        BLCreateFileEx2W(wide(dir / "ww.blf").c_str(), write_mode, L"", nullptr, &basic)};
  for (BLHANDLE w : handles) {
    ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLSetApplication(w, 5, 1, 2, 3), 1);
    EXPECT_EQ(BLSetWriteOptions(w, 6, 0), 1);
    for (std::uint32_t i = 0; i < 3000; ++i) {
      auto m = can_message(std::uint64_t{1000000} * (i + 1), i & 0x7FFu);
      ASSERT_EQ(BLWriteObject(w, base_of(m)), 1);
      if (i == 1500) {
        EXPECT_EQ(BLFlushFileBuffers(w, BL_FLUSH_STREAM | BL_FLUSH_FILE), 1);
      }
    }
    // Refused writes: a bad signature, a size below 16, a log container.
    auto bad = can_message(1, 1);
    bad.mHeader.mBase.mSignature = 0x4A424F4Du;
    EXPECT_EQ(BLWriteObject(w, base_of(bad)), 0);
    auto tiny = can_message(1, 1);
    tiny.mHeader.mBase.mObjectSize = 15;
    EXPECT_EQ(BLWriteObject(w, base_of(tiny)), 0);
    auto container = can_message(1, 1);
    container.mHeader.mBase.mObjectType = BL_OBJ_TYPE_LOG_CONTAINER;
    EXPECT_EQ(BLWriteObject(w, base_of(container)), 0);
    EXPECT_EQ(BLWriteObject(w, nullptr), 0);
    // Read calls on a write handle fail.
    VBLObjectHeaderBase base;
    EXPECT_EQ(BLPeekObject(w, &base), 0);
    EXPECT_EQ(BLCloseHandle(w), 1);
    EXPECT_EQ(BLCloseHandle(w), 0);
  }

  // The write the reference library refuses: a type-120 object (5 frame
  // bytes, disk size 69) whose size field holds the structure's 72. blfx
  // writes the well-formed object (docs/format-notes.md §18); a size field
  // below 16 is refused.
  {
    BLHANDLE w = BLCreateFileEx2(narrow(dir / "eth.blf").c_str(), write_mode, nullptr, nullptr, &extended);
    ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
    std::uint8_t frame[5] = {1, 2, 3, 4, 5};
    VBLEthernetFrameEx ex;
    std::memset(&ex, 0, sizeof ex);
    ex.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
    ex.mHeader.mBase.mHeaderSize = 32;
    ex.mHeader.mBase.mHeaderVersion = 1;
    ex.mHeader.mBase.mObjectSize = sizeof ex;
    ex.mHeader.mBase.mObjectType = 120;
    ex.mHeader.mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS;
    ex.mHeader.mObjectTimeStamp = 1000000;
    ex.mStructLength = 30;
    ex.mFrameLength = sizeof frame;
    ex.mFrameData = frame;
    EXPECT_EQ(BLWriteObject(w, &ex.mHeader.mBase), 1);
    ex.mHeader.mBase.mObjectSize = 15;
    EXPECT_EQ(BLWriteObject(w, &ex.mHeader.mBase), 0);
    EXPECT_EQ(BLCloseHandle(w), 1);
  }

  // Reading the written file through both interfaces, a seek and the
  // statistics included.
  for (IBLCallback* const callback : {static_cast<IBLCallback*>(&basic), static_cast<IBLCallback*>(&extended)}) {
    BLHANDLE r = BLCreateFileEx2(written.c_str(), read_mode, nullptr, nullptr, callback);
    ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
    VBLFileStatisticsEx statistics;
    std::memset(&statistics, 0, sizeof statistics);
    statistics.mStatisticsSize = sizeof statistics;
    EXPECT_EQ(BLGetFileStatisticsEx(r, &statistics), 1);
    EXPECT_EQ(statistics.mObjectCount, 3000u);
    EXPECT_EQ(BLSeekTime(r, 2000000000u, nullptr, nullptr, 0), 1);
    EXPECT_GT(read_all(r), 0);
    EXPECT_EQ(BLSetApplication(r, 1, 1, 1, 1), 0);
    EXPECT_EQ(BLCloseHandle(r), 1);
  }

  // Damaged files: a container cut short, a container whose zlib stream is
  // not one, a short file whose sixth object claims 200000 bytes, a tail
  // offset past the end of the file, and a file that is not BLF; a missing
  // file.
  std::vector<std::vector<std::byte>> objects;
  for (std::uint64_t i = 1; i <= 20; ++i) {
    objects.push_back(blfx::test::timed_object(2, i * 1000000, 1, 56));
  }
  auto cut = blfx::test::one_container_file(objects);
  cut.resize(cut.size() - 100);
  blfx::test::write_file(dir / "cut.blf", cut);
  std::vector<std::byte> payload;
  for (const auto& o : objects) {
    blfx::test::append(payload, o);
  }
  blfx::test::blf_builder bad_zlib;
  blfx::test::container_options as_zlib;
  as_zlib.method = 2;  // stored bytes claimed to be a zlib stream
  bad_zlib.container(payload, as_zlib);
  blfx::test::write_file(dir / "zlib.blf", bad_zlib.bytes());
  auto big_objects = objects;
  blfx::test::put_field(big_objects[5], 8, 200000, 4);
  blfx::test::write_file(dir / "big.blf", blfx::test::one_container_file(big_objects));
  auto tail = blfx::test::one_container_file(objects);
  blfx::test::put_field(tail, 0x48, tail.size() + 4096, 8);
  blfx::test::put_field(tail, 0x50, 148, 4);
  blfx::test::write_file(dir / "tail.blf", tail);
  blfx::test::write_file(dir / "junk.blf", std::vector<std::byte>(200, std::byte{0x41}));
  // Each opens; the objects passed: none in a cut or undecodable
  // container (strict reading), the five before the object running past the
  // stream's end, and all twenty when the tail claim fails (§15).
  const struct {
    const char* name;
    int objects;
  } damaged[] = {{"cut.blf", 0}, {"zlib.blf", 0}, {"big.blf", 5}, {"tail.blf", 20}};
  for (const auto& d : damaged) {
    SCOPED_TRACE(d.name);
    BLHANDLE r = BLCreateFileEx2(narrow(dir / d.name).c_str(), read_mode, nullptr, nullptr, &extended);
    ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(read_all(r), d.objects);
    EXPECT_EQ(BLCloseHandle(r), 1);
    BLHANDLE rw = BLCreateFileEx2W(wide(dir / d.name).c_str(), read_mode, nullptr, nullptr, &basic);
    ASSERT_NE(rw, BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(read_all(rw), d.objects);
    EXPECT_EQ(BLCloseHandle(rw), 1);
  }
  EXPECT_EQ(BLCreateFileEx2(narrow(dir / "junk.blf").c_str(), read_mode, nullptr, nullptr, &extended),
            BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLCreateFileEx2(narrow(dir / "missing.blf").c_str(), read_mode, nullptr, nullptr, &extended),
            BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLCreateFileEx2W(wide(dir / "missing.blf").c_str(), read_mode, nullptr, nullptr, &basic),
            BLINVALID_HANDLE_VALUE);

  // Refused creates: a provider, a missing directory, a bad access mode.
  EXPECT_EQ(BLCreateFileEx2(narrow(dir / "p.blf").c_str(), write_mode, "provider", nullptr, &extended),
            BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLCreateFileEx2W(wide(dir / "p.blf").c_str(), write_mode, L"provider", nullptr, &basic),
            BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLCreateFileEx2(narrow(dir / "no_such_dir" / "x.blf").c_str(), write_mode, nullptr, nullptr, &extended),
            BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLCreateFileEx2(narrow(dir / "p.blf").c_str(), 0u, nullptr, nullptr, &extended), BLINVALID_HANDLE_VALUE);

  EXPECT_EQ(basic.messages, 0);
  EXPECT_EQ(extended.messages, 0);
  EXPECT_EQ(extended.events, 0);
}

}  // namespace

// ---------------------------------------------------------------------------
// BLCreateFileEx3W (C++ only; BINLOG manual §2.8): BLCreateFileEx2W with a
// provider-info pointer between the provider and the host. blfx never reads
// through that pointer (an invalid, non-null one opens the file normally;
// the sanitizer legs report any read through it), refuses any non-empty
// provider string as the Ex functions do, ignores the host, and keeps the
// callback without calling it (docs/format-notes.md §19).
TEST(CabiEx3, BehavesAsEx2W) {
  message_recorder basic;
  event_recorder extended;
  IBLCallback* const callbacks[] = {nullptr, &basic, &extended};
  void* const infos[] = {nullptr, reinterpret_cast<void*>(std::uintptr_t{1})};
  int round = 0;
  for (IBLCallback* const callback : callbacks) {
    for (void* const info : infos) {
      SCOPED_TRACE(round++);
      scratch_dir dir;
      blfx::test::write_empty_blf(dir / "e.blf");
      const std::wstring existing_w = wide(dir / "e.blf");
      const auto before = file_bytes(dir / "e.blf");

      // Opened for reading with no provider, an empty one and a host.
      for (BLHANDLE h : {BLCreateFileEx3W(existing_w.c_str(), read_mode, nullptr, info, nullptr, callback),
                         BLCreateFileEx3W(existing_w.c_str(), read_mode, L"", info, L"somehost", callback),
                         BLCreateFileEx3W(existing_w.c_str(), read_mode, nullptr, info, L"somehost", callback)}) {
        ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
        uint32_t count = 7;
        EXPECT_EQ(BLGetNumCommentAttributes(h, &count), 1);
        EXPECT_EQ(count, 0u);
        EXPECT_EQ(BLSetApplication(h, 1, 1, 1, 1), 0);
        EXPECT_EQ(BLCloseHandle(h), 1);
      }
      EXPECT_EQ(file_bytes(dir / "e.blf"), before);

      // A write handle, with and without a host: the same file as through
      // BLCreateFileEx.
      BLHANDLE ex = BLCreateFileEx(narrow(dir / "ex.blf").c_str(), write_mode, nullptr, nullptr);
      ASSERT_NE(ex, BLINVALID_HANDLE_VALUE);
      ASSERT_TRUE(write_fixed_content(ex));
      BLHANDLE ex3 = BLCreateFileEx3W(wide(dir / "ex3.blf").c_str(), write_mode, nullptr, info, nullptr, callback);
      ASSERT_NE(ex3, BLINVALID_HANDLE_VALUE);
      ASSERT_TRUE(write_fixed_content(ex3));
      BLHANDLE ex3h = BLCreateFileEx3W(wide(dir / "ex3h.blf").c_str(), write_mode, L"", info, L"somehost", callback);
      ASSERT_NE(ex3h, BLINVALID_HANDLE_VALUE);
      ASSERT_TRUE(write_fixed_content(ex3h));
      const auto made = file_bytes(dir / "ex.blf");
      EXPECT_GT(made.size(), 144u);
      EXPECT_EQ(file_bytes(dir / "ex3.blf"), made);
      EXPECT_EQ(file_bytes(dir / "ex3h.blf"), made);

      // Provider strings refused for writing and reading, nothing created:
      // a GUID and a library name, an empty GUID part, no separator.
      const std::wstring fresh_w = wide(dir / "fresh.blf");
      for (const wchar_t* provider : {L"{00000000-0000-0000-0000-000000000000}|x.dll", L"|x", L"garbage"}) {
        EXPECT_EQ(BLCreateFileEx3W(fresh_w.c_str(), write_mode, provider, info, nullptr, callback),
                  BLINVALID_HANDLE_VALUE);
        EXPECT_EQ(BLCreateFileEx3W(fresh_w.c_str(), write_mode, provider, info, L"somehost", callback),
                  BLINVALID_HANDLE_VALUE);
        EXPECT_EQ(BLCreateFileEx3W(existing_w.c_str(), read_mode, provider, info, nullptr, callback),
                  BLINVALID_HANDLE_VALUE);
      }
      // Other refusals of the Ex functions: no name, a bad access mode, a
      // missing file for reading.
      EXPECT_EQ(BLCreateFileEx3W(nullptr, write_mode, nullptr, info, nullptr, callback), BLINVALID_HANDLE_VALUE);
      EXPECT_EQ(BLCreateFileEx3W(fresh_w.c_str(), 0x20000000u, nullptr, info, nullptr, callback),
                BLINVALID_HANDLE_VALUE);
      EXPECT_EQ(BLCreateFileEx3W(wide(dir / "missing.blf").c_str(), read_mode, nullptr, info, nullptr, callback),
                BLINVALID_HANDLE_VALUE);
      EXPECT_FALSE(std::filesystem::exists(dir / "fresh.blf"));
      EXPECT_FALSE(std::filesystem::exists(dir / "missing.blf"));
      EXPECT_EQ(file_bytes(dir / "e.blf"), before);
    }
  }
  EXPECT_EQ(basic.messages, 0);
  EXPECT_EQ(extended.messages, 0);
  EXPECT_EQ(extended.events, 0);
}

// Writing, flushing, reading, a seek and closing through Ex3W handles made
// with a recording callback of each interface: no call reaches either.
TEST(CabiEx3, CallbackNeverCalled) {
  message_recorder basic;
  event_recorder extended;
  scratch_dir dir;
  const std::wstring written = wide(dir / "w.blf");
  for (IBLCallback* const callback : {static_cast<IBLCallback*>(&basic), static_cast<IBLCallback*>(&extended)}) {
    BLHANDLE w = BLCreateFileEx3W(written.c_str(), write_mode, nullptr, nullptr, L"somehost", callback);
    ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
    for (std::uint32_t i = 0; i < 2000; ++i) {
      auto m = can_message(std::uint64_t{1000000} * (i + 1), i & 0x7FFu);
      ASSERT_EQ(BLWriteObject(w, base_of(m)), 1);
      if (i == 1000) {
        EXPECT_EQ(BLFlushFileBuffers(w, BL_FLUSH_STREAM | BL_FLUSH_FILE), 1);
      }
    }
    auto bad = can_message(1, 1);
    bad.mHeader.mBase.mSignature = 0x4A424F4Du;
    EXPECT_EQ(BLWriteObject(w, base_of(bad)), 0);
    EXPECT_EQ(BLCloseHandle(w), 1);

    BLHANDLE r = BLCreateFileEx3W(written.c_str(), read_mode, L"", nullptr, nullptr, callback);
    ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLSeekTime(r, 1000000000u, nullptr, nullptr, 0), 1);
    EXPECT_GT(read_all(r), 0);
    EXPECT_EQ(BLCloseHandle(r), 1);
  }
  EXPECT_EQ(basic.messages, 0);
  EXPECT_EQ(extended.messages, 0);
  EXPECT_EQ(extended.events, 0);
}
