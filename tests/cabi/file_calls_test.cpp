// C interface file calls (docs/format-notes.md §18): the create functions'
// access modes, names and provider argument; the writer's setters on write
// and read handles; flushing; the comment-attribute calls and the read
// without a buffer size. Expected header bytes are hand-written from the
// header map of docs/format-notes.md §2.
#include "cabi_files.hpp"
#include "tail_file.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <clocale>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace {

using blfx::test::file_bytes;
using blfx::test::le;
using blfx::test::narrow;
using blfx::test::scratch_dir;
using blfx::test::wide;

constexpr uint32_t read_mode = 0x80000000u;
constexpr uint32_t write_mode = 0x40000000u;

TEST(CabiFile, AccessModes) {
  scratch_dir dir;
  blfx::test::write_empty_blf(dir / "e.blf");
  const auto existing = narrow(dir / "e.blf");
  const auto before = file_bytes(dir / "e.blf");

  // Read.
  BLHANDLE r = BLCreateFile(existing.c_str(), read_mode);
  ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
  uint32_t count = 7;
  EXPECT_EQ(BLGetNumCommentAttributes(r, &count), 1);  // a read handle
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(BLSetApplication(r, 1, 1, 1, 1), 0);       // not a write handle
  EXPECT_EQ(BLCloseHandle(r), 1);

  // Read and write together open for reading; the file is not touched.
  BLHANDLE rw = BLCreateFile(existing.c_str(), read_mode | write_mode);
  ASSERT_NE(rw, BLINVALID_HANDLE_VALUE);
  count = 7;
  EXPECT_EQ(BLGetNumCommentAttributes(rw, &count), 1);
  EXPECT_EQ(BLSetApplication(rw, 1, 1, 1, 1), 0);
  EXPECT_EQ(BLCloseHandle(rw), 1);
  EXPECT_EQ(file_bytes(dir / "e.blf"), before);

  // Write creates the file.
  const auto created = narrow(dir / "w.blf");
  BLHANDLE w = BLCreateFile(created.c_str(), write_mode);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLSetApplication(w, 1, 1, 1, 1), 1);
  count = 7;
  EXPECT_EQ(BLGetNumCommentAttributes(w, &count), 1);  // the attributes set: none
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(BLCloseHandle(w), 1);
  EXPECT_GE(file_bytes(dir / "w.blf").size(), 144u);

  // Every other mode is refused, and refused before any file is touched: an
  // existing file keeps its bytes, a missing one is not made.
  const uint32_t refused[] = {0u,          0x20000000u, 0x10000000u, 0x80000001u, 0x40000001u,
                              0xC0000001u, 0xE0000000u, 0x60000000u, 0xFFFFFFFFu, 1u};
  const auto missing = narrow(dir / "missing.blf");
  for (const uint32_t mode : refused) {
    EXPECT_EQ(BLCreateFile(existing.c_str(), mode), BLINVALID_HANDLE_VALUE) << std::hex << mode;
    EXPECT_EQ(BLCreateFile(missing.c_str(), mode), BLINVALID_HANDLE_VALUE) << std::hex << mode;
    EXPECT_EQ(BLCreateFileEx(existing.c_str(), mode, nullptr, nullptr), BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLCreateFileW(wide(dir / "e.blf").c_str(), mode), BLINVALID_HANDLE_VALUE);
  }
  EXPECT_EQ(file_bytes(dir / "e.blf"), before);
  EXPECT_FALSE(std::filesystem::exists(dir / "missing.blf"));

  // A missing file does not open for reading; a null name opens nothing.
  EXPECT_EQ(BLCreateFile(missing.c_str(), read_mode), BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLCreateFile(nullptr, read_mode), BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLCreateFile(nullptr, write_mode), BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLCreateFileW(nullptr, read_mode), BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLCreateFileEx(nullptr, write_mode, nullptr, nullptr), BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLCreateFileExW(nullptr, write_mode, nullptr, nullptr), BLINVALID_HANDLE_VALUE);
  // A file that is not BLF does not open for reading.
  blfx::test::write_file(dir / "junk.blf", std::vector<std::byte>(200, std::byte{0x41}));
  EXPECT_EQ(BLCreateFile(narrow(dir / "junk.blf").c_str(), read_mode), BLINVALID_HANDLE_VALUE);
}

// An empty name, narrow or wide, names no file: every create fails in every
// mode and nothing is made. The calls run with the scratch directory as the
// working directory, so a file made under a name relative to it would show.
TEST(CabiFile, EmptyNameOpensNothing) {
  scratch_dir dir;
  const std::filesystem::path previous = std::filesystem::current_path();
  std::filesystem::current_path(dir.path());
  for (const uint32_t mode : {read_mode, write_mode, read_mode | write_mode}) {
    EXPECT_EQ(BLCreateFile("", mode), BLINVALID_HANDLE_VALUE) << std::hex << mode;
    EXPECT_EQ(BLCreateFileEx("", mode, nullptr, nullptr), BLINVALID_HANDLE_VALUE) << std::hex << mode;
    EXPECT_EQ(BLCreateFileW(L"", mode), BLINVALID_HANDLE_VALUE) << std::hex << mode;
    EXPECT_EQ(BLCreateFileExW(L"", mode, nullptr, nullptr), BLINVALID_HANDLE_VALUE) << std::hex << mode;
  }
  const std::size_t made = dir.entries();
  std::filesystem::current_path(previous);
  EXPECT_EQ(made, 0u);
}

// The non-ASCII name "blfx_" U+00E9 U+4E2D U+1F600 ".blf", given as wide
// characters, names exactly that file: on Linux the UTF-8 bytes below, on
// Windows the UTF-16 units below (both written by hand).
TEST(CabiFile, WideNameNonAscii) {
  scratch_dir dir;
  const std::wstring name = wide(dir.path()) + L"/blfx_é中\U0001F600.blf";
  BLHANDLE w = BLCreateFileW(name.c_str(), write_mode);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLSetApplication(w, 3, 2, 1, 0), 1);
  ASSERT_EQ(BLCloseHandle(w), 1);

  std::vector<std::filesystem::path> names;
  for (const auto& e : std::filesystem::directory_iterator(dir.path())) {
    names.push_back(e.path().filename());
  }
  ASSERT_EQ(names.size(), 1u);
#if defined(_WIN32)
  const std::wstring expected = {L'b', L'l', L'f', L'x', L'_', wchar_t(0x00E9), wchar_t(0x4E2D),
                                 wchar_t(0xD83D), wchar_t(0xDE00), L'.', L'b', L'l', L'f'};
  EXPECT_EQ(names[0].wstring(), expected);
#else
  EXPECT_EQ(names[0].string(), "blfx_\xC3\xA9\xE4\xB8\xAD\xF0\x9F\x98\x80.blf");
#endif

  // The same name opens it for reading, through both wide functions.
  BLHANDLE r = BLCreateFileW(name.c_str(), read_mode);
  ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLCloseHandle(r), 1);
  r = BLCreateFileExW(name.c_str(), read_mode, nullptr, nullptr);
  ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
  VBLFileStatistics s{};
  s.mStatisticsSize = 32;
  EXPECT_EQ(BLGetFileStatistics(r, &s), 1);
  EXPECT_EQ(s.mApplicationID, 3);
  EXPECT_EQ(BLCloseHandle(r), 1);
}

// Invalid wide text in a name is refused, not replaced: an unpaired
// surrogate (on both platforms), a value above 0x10FFFF (where wchar_t has
// 4 bytes). Nothing is created.
TEST(CabiFile, WideNameInvalidRefused) {
  scratch_dir dir;
  const std::wstring base = wide(dir.path()) + L"/blfx_";
  std::vector<std::wstring> bad;
  bad.push_back(base + static_cast<wchar_t>(0xD800) + L"a.blf");  // high surrogate, then a letter
  bad.push_back(base + static_cast<wchar_t>(0xDC00) + L".blf");   // low surrogate alone
  bad.push_back(base + static_cast<wchar_t>(0xD83D));             // high surrogate at the end
  bad.push_back(base + static_cast<wchar_t>(0xDBFF) + static_cast<wchar_t>(0xDBFF) + L".blf");
#if !defined(_WIN32)
  bad.push_back(base + static_cast<wchar_t>(0x110000) + L".blf");
  bad.push_back(base + static_cast<wchar_t>(-1) + L".blf");
#endif
  for (const auto& n : bad) {
    EXPECT_EQ(BLCreateFileW(n.c_str(), write_mode), BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLCreateFileExW(n.c_str(), write_mode, L"", nullptr), BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLCreateFileW(n.c_str(), read_mode), BLINVALID_HANDLE_VALUE);
  }
  EXPECT_EQ(dir.entries(), 0u);
}

#if defined(_WIN32)
// The C runtime locale and the file functions' code page are process-wide;
// a test that changes them puts them back however it ends.
class locale_and_file_apis_restorer {
public:
  locale_and_file_apis_restorer() : ansi_(AreFileApisANSI() != FALSE) {
    const char* const current = std::setlocale(LC_ALL, nullptr);
    locale_ = current != nullptr ? current : "C";
  }
  locale_and_file_apis_restorer(const locale_and_file_apis_restorer&) = delete;
  locale_and_file_apis_restorer& operator=(const locale_and_file_apis_restorer&) = delete;
  ~locale_and_file_apis_restorer() {
    std::setlocale(LC_ALL, locale_.c_str());
    if (ansi_) {
      SetFileApisToANSI();
    } else {
      SetFileApisToOEM();
    }
  }

private:
  std::string locale_;
  bool ansi_;
};

// The names in `dir` that start with `prefix`, as UTF-16 units, the prefix
// removed.
std::vector<std::wstring> names_after(const std::filesystem::path& dir, const std::wstring& prefix) {
  std::vector<std::wstring> out;
  WIN32_FIND_DATAW fd;
  const std::wstring pattern = dir.wstring() + L"\\" + prefix + L"*";
  HANDLE f = FindFirstFileW(pattern.c_str(), &fd);
  if (f == INVALID_HANDLE_VALUE) {
    return out;
  }
  do {
    out.push_back(std::wstring(fd.cFileName).substr(prefix.size()));
  } while (FindNextFileW(f, &fd) != FALSE);
  FindClose(f);
  return out;
}

// A narrow name names the file CreateFileA names for the same bytes: the
// file functions' code page (the ANSI code page, or the OEM one after
// SetFileApisToOEM), whatever the C runtime locale says. The bytes C3 A9
// are one character in UTF-8 and two in the single-byte code pages, so a
// C locale switched to UTF-8 must not change the name.
TEST(CabiFile, NarrowNameFollowsTheFileFunctionsCodePage) {
  if (GetACP() == CP_UTF8) {
    GTEST_SKIP() << "the ANSI code page is UTF-8 here, so a UTF-8 C locale cannot disagree with it";
  }
  const locale_and_file_apis_restorer restore;
  if (std::setlocale(LC_ALL, ".UTF8") == nullptr) {
    GTEST_SKIP() << "this C runtime has no UTF-8 locale";
  }
  for (const bool ansi : {true, false}) {
    SCOPED_TRACE(ansi ? "ANSI file functions" : "OEM file functions");
    if (ansi) {
      SetFileApisToANSI();
    } else {
      SetFileApisToOEM();
    }
    scratch_dir dir;
    const std::string base = narrow(dir.path());
    const std::string a = base + "\\a_\xC3\xA9.blf";
    HANDLE f = CreateFileA(a.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    ASSERT_NE(f, INVALID_HANDLE_VALUE);
    CloseHandle(f);
    const std::string b = base + "\\b_\xC3\xA9.blf";
    BLHANDLE w = BLCreateFile(b.c_str(), write_mode);
    ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
    ASSERT_EQ(BLCloseHandle(w), 1);
    BLHANDLE r = BLCreateFile(b.c_str(), read_mode);
    ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
    ASSERT_EQ(BLCloseHandle(r), 1);

    const std::vector<std::wstring> by_windows = names_after(dir.path(), L"a_");
    const std::vector<std::wstring> by_blfx = names_after(dir.path(), L"b_");
    ASSERT_EQ(by_windows.size(), 1u);
    ASSERT_EQ(by_blfx.size(), 1u);
    EXPECT_EQ(by_blfx[0], by_windows[0]);
    EXPECT_NE(by_windows[0], (std::wstring{wchar_t(0x00E9), L'.', L'b', L'l', L'f'}));  // not read as UTF-8
  }
}
#endif

// blfx has no external logging providers: a non-empty provider string fails
// the call before any file is touched; an empty or null one is ignored, as
// is the host string.
TEST(CabiFile, ExWithProviderFails) {
  scratch_dir dir;
  blfx::test::write_empty_blf(dir / "e.blf");
  const auto existing = narrow(dir / "e.blf");
  const auto fresh = narrow(dir / "fresh.blf");
  const std::wstring existing_w = wide(dir / "e.blf");
  const std::wstring fresh_w = wide(dir / "fresh.blf");
  const auto before = file_bytes(dir / "e.blf");

  EXPECT_EQ(BLCreateFileEx(existing.c_str(), read_mode, "x", nullptr), BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLCreateFileEx(existing.c_str(), write_mode, "provider", "host"), BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLCreateFileEx(fresh.c_str(), write_mode, " ", ""), BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLCreateFileExW(existing_w.c_str(), read_mode, L"x", nullptr), BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLCreateFileExW(existing_w.c_str(), write_mode, L"provider", L"host"), BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLCreateFileExW(fresh_w.c_str(), write_mode, L" ", L""), BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(file_bytes(dir / "e.blf"), before);
  EXPECT_FALSE(std::filesystem::exists(dir / "fresh.blf"));

  for (BLHANDLE h : {BLCreateFileEx(existing.c_str(), read_mode, nullptr, nullptr),
                     BLCreateFileEx(existing.c_str(), read_mode, "", "some host"),
                     BLCreateFileExW(existing_w.c_str(), read_mode, nullptr, nullptr),
                     BLCreateFileExW(existing_w.c_str(), read_mode, L"", L"some host")}) {
    ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLCloseHandle(h), 1);
  }
  BLHANDLE w = BLCreateFileEx(fresh.c_str(), write_mode, "", "some host");
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLCloseHandle(w), 1);
  EXPECT_TRUE(std::filesystem::exists(dir / "fresh.blf"));
}

namespace {

// The seven create functions behind one signature: the narrow ones take
// `name`, the wide ones `wide_name`; `provider` names an external provider
// (a non-empty string) or none (null); hosts, callbacks and provider
// information are null.
struct create_function {
  const char* label;
  bool wide;
  bool takes_provider;
  BLHANDLE (*call)(const char* name, const wchar_t* wide_name, uint32_t access, bool provider);
};

const create_function creates[] = {
    {"BLCreateFile", false, false, [](const char* n, const wchar_t*, uint32_t a, bool) { return BLCreateFile(n, a); }},
    {"BLCreateFileW", true, false,
     [](const char*, const wchar_t* n, uint32_t a, bool) { return BLCreateFileW(n, a); }},
    {"BLCreateFileEx", false, true,
     [](const char* n, const wchar_t*, uint32_t a, bool p) {
       return BLCreateFileEx(n, a, p ? "provider" : nullptr, nullptr);
     }},
    {"BLCreateFileExW", true, true,
     [](const char*, const wchar_t* n, uint32_t a, bool p) {
       return BLCreateFileExW(n, a, p ? L"provider" : nullptr, nullptr);
     }},
    {"BLCreateFileEx2", false, true,
     [](const char* n, const wchar_t*, uint32_t a, bool p) {
       return BLCreateFileEx2(n, a, p ? "provider" : nullptr, nullptr, nullptr);
     }},
    {"BLCreateFileEx2W", true, true,
     [](const char*, const wchar_t* n, uint32_t a, bool p) {
       return BLCreateFileEx2W(n, a, p ? L"provider" : nullptr, nullptr, nullptr);
     }},
    {"BLCreateFileEx3W", true, true,
     [](const char*, const wchar_t* n, uint32_t a, bool p) {
       return BLCreateFileEx3W(n, a, p ? L"provider" : nullptr, nullptr, nullptr, nullptr);
     }},
};

}  // namespace

// Every create function refuses, before any file is touched
// (docs/format-notes.md §18, §19): every access mode other than the three
// that open a file, on an existing file (its bytes unchanged) and on a
// missing one (not made); a null name in each of the three modes; a
// non-empty provider string, where the function takes one; and, for the
// wide functions, a name holding a low surrogate alone. Afterwards the
// directory holds the existing file alone.
TEST(CabiFile, EveryCreateRefusesBeforeTouchingAFile) {
  scratch_dir dir;
  blfx::test::write_empty_blf(dir / "e.blf");
  const auto before = file_bytes(dir / "e.blf");
  const std::string existing = narrow(dir / "e.blf");
  const std::wstring existing_w = wide(dir / "e.blf");
  const std::string missing = narrow(dir / "missing.blf");
  const std::wstring missing_w = wide(dir / "missing.blf");
  const uint32_t refused[] = {0u,          0x20000000u, 0x10000000u, 0x80000001u, 0x40000001u, 0xC0000001u,
                              0xE0000000u, 0x60000000u, 0xA0000000u, 0x50000000u, 0xFFFFFFFFu, 1u};
  const std::wstring invalid_w = wide(dir.path()) + L"/blfx_" + static_cast<wchar_t>(0xDC00) + L".blf";
  for (const create_function& f : creates) {
    SCOPED_TRACE(f.label);
    for (const uint32_t mode : refused) {
      EXPECT_EQ(f.call(existing.c_str(), existing_w.c_str(), mode, false), BLINVALID_HANDLE_VALUE) << std::hex << mode;
      EXPECT_EQ(f.call(missing.c_str(), missing_w.c_str(), mode, false), BLINVALID_HANDLE_VALUE) << std::hex << mode;
    }
    for (const uint32_t mode : {read_mode, write_mode, read_mode | write_mode}) {
      EXPECT_EQ(f.call(nullptr, nullptr, mode, false), BLINVALID_HANDLE_VALUE) << std::hex << mode;
    }
    if (f.takes_provider) {
      EXPECT_EQ(f.call(existing.c_str(), existing_w.c_str(), read_mode, true), BLINVALID_HANDLE_VALUE);
      EXPECT_EQ(f.call(existing.c_str(), existing_w.c_str(), write_mode, true), BLINVALID_HANDLE_VALUE);
      EXPECT_EQ(f.call(missing.c_str(), missing_w.c_str(), write_mode, true), BLINVALID_HANDLE_VALUE);
    }
    if (f.wide) {
      EXPECT_EQ(f.call(nullptr, invalid_w.c_str(), write_mode, false), BLINVALID_HANDLE_VALUE);
    }
    EXPECT_EQ(file_bytes(dir / "e.blf"), before);
    EXPECT_EQ(dir.entries(), 1u);
  }
}

// The writer's setters and the flush fail on a read handle and change
// nothing in the file.
TEST(CabiFile, SettersOnReadHandleFail) {
  scratch_dir dir;
  blfx::test::write_empty_blf(dir / "e.blf");
  const auto before = file_bytes(dir / "e.blf");
  BLHANDLE r = BLCreateFile(narrow(dir / "e.blf").c_str(), read_mode);
  ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
  SYSTEMTIME t{2021, 3, 2, 9, 13, 14, 15, 678};
  EXPECT_EQ(BLSetApplication(r, 5, 1, 2, 3), 0);
  EXPECT_EQ(BLSetWriteOptions(r, 0, 0), 0);
  EXPECT_EQ(BLSetWriteOptions(r, 9, 1), 0);
  EXPECT_EQ(BLSetMeasurementStartTime(r, &t), 0);
  EXPECT_EQ(BLSetMeasurementStartTime2(r, &t, 123456789, 1, 120, 1), 0);
  for (const uint32_t flags : {0u, 1u, 2u, 3u, 0xFFFFFFFFu}) {
    EXPECT_EQ(BLFlushFileBuffers(r, flags), 0);
  }
  EXPECT_EQ(BLCloseHandle(r), 1);
  EXPECT_EQ(file_bytes(dir / "e.blf"), before);
}

// On a write handle the setters' values reach the header at close: the
// application id at 0x0C, major 0x0E, minor 0x0F, build 0x24, the level at
// 0x0D and the start time at 0x28 (docs/format-notes.md §2). The write
// options' flags are ignored.
TEST(CabiFile, SettersOnWriteHandle) {
  scratch_dir dir;
  BLHANDLE w = BLCreateFile(narrow(dir / "w.blf").c_str(), write_mode);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  SYSTEMTIME t{2021, 3, 2, 9, 13, 14, 15, 678};
  EXPECT_EQ(BLSetApplication(w, 5, 1, 2, 3), 1);
  EXPECT_EQ(BLSetWriteOptions(w, 0, 0xFFFFFFFFu), 1);
  EXPECT_EQ(BLSetWriteOptions(w, 4, 1), 1);
  EXPECT_EQ(BLSetMeasurementStartTime(w, &t), 1);
  EXPECT_EQ(BLSetMeasurementStartTime(w, nullptr), 0);
  EXPECT_EQ(BLCloseHandle(w), 1);
  const auto f = file_bytes(dir / "w.blf");
  ASSERT_GE(f.size(), 144u);
  EXPECT_EQ(le(f, 0x0C, 1), 5u);
  EXPECT_EQ(le(f, 0x0D, 1), 4u);
  EXPECT_EQ(le(f, 0x0E, 1), 1u);
  EXPECT_EQ(le(f, 0x0F, 1), 2u);
  EXPECT_EQ(le(f, 0x24, 1), 3u);
  const uint64_t time[8] = {2021, 3, 2, 9, 13, 14, 15, 678};
  for (std::size_t i = 0; i < 8; ++i) {
    EXPECT_EQ(le(f, 0x28 + 2 * i, 2), time[i]) << "start time field " << i;
  }
}

// A level above 9 acts as 9 (docs/format-notes.md §4), all the way to the
// largest 32-bit value; the last level set is the header's.
TEST(CabiFile, WriteOptionsLevelAbove9) {
  const std::pair<uint32_t, uint64_t> cases[] = {
      {0u, 0u}, {1u, 1u}, {9u, 9u}, {10u, 9u}, {255u, 9u}, {0x7FFFFFFFu, 9u}, {0x80000000u, 9u}, {0xFFFFFFFFu, 9u}};
  for (const auto& [level, header] : cases) {
    scratch_dir dir;
    BLHANDLE w = BLCreateFile(narrow(dir / "w.blf").c_str(), write_mode);
    ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
    EXPECT_EQ(BLSetWriteOptions(w, level, 0), 1) << level;
    EXPECT_EQ(BLCloseHandle(w), 1);
    EXPECT_EQ(le(file_bytes(dir / "w.blf"), 0x0D, 1), header) << level;
  }
}

// Comment attributes set through a write handle are written at close
// (docs/format-notes.md §15, §18), at level 0 here: "name" = "value" and the empty name with
// the empty value, a null name or value refused (0). The final container
// holds the two objects in name order: the empty name first (text 4 bytes,
// osz 52), then "name" (text 22 bytes, osz 70, 2 pad bytes): 124 payload
// bytes. A set on a read handle returns 1 and leaves the file as it was.
TEST(CabiFile, CommentAttributeSet) {
  scratch_dir dir;
  BLHANDLE w = BLCreateFile(narrow(dir / "w.blf").c_str(), write_mode);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  ASSERT_EQ(BLSetWriteOptions(w, 0, 0), 1);  // stored containers
  EXPECT_EQ(BLSetCommentAttributeString(w, L"name", L"value"), 1);
  EXPECT_EQ(BLSetCommentAttributeString(w, L"", L""), 1);
  EXPECT_EQ(BLSetCommentAttributeString(w, nullptr, L"value"), 0);
  EXPECT_EQ(BLSetCommentAttributeString(w, L"name", nullptr), 0);
  EXPECT_EQ(BLCloseHandle(w), 1);
  const auto f = file_bytes(dir / "w.blf");
  const std::uint64_t tail = le(f, 0x48, 8);
  ASSERT_NE(tail, 0u);
  const std::uint64_t final_at = tail + le(f, 0x50, 4);
  ASSERT_LE(final_at + 32, f.size());
  EXPECT_EQ(final_at + le(f, 0x54, 4), f.size());
  const auto payload_at = static_cast<std::size_t>(final_at) + 32;
  EXPECT_EQ(le(f, static_cast<std::size_t>(final_at) + 24, 4), 124u);  // the final container's payload length
  EXPECT_EQ(le(f, payload_at + 8, 4), 52u);
  EXPECT_EQ(le(f, payload_at + 52 + 8, 4), 70u);

  BLHANDLE r = BLCreateFile(narrow(dir / "w.blf").c_str(), read_mode);
  ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLSetCommentAttributeString(r, L"other", L"value"), 1);
  EXPECT_EQ(BLCloseHandle(r), 1);
  EXPECT_EQ(file_bytes(dir / "w.blf"), f);
}

// The attributes' bound through a write handle (docs/format-notes.md §15,
// §18): a set is refused (0, nothing stored) when the final region's copies
// would pass the payload cap of blfx's default reader, 16 MiB. The name "a"
// and a value of n units at width 2 cost 316 + 4n (the object, 128 + 128
// for its copies, its text), 16777216 at n = 4194225: that set is kept, and
// any further set, an empty one included, is refused; a value of one unit
// more is refused, and a small set after it is kept. Each file then lists
// exactly the sets kept.
TEST(CabiFile, CommentAttributeSetBound) {
  constexpr std::size_t at_bound = 4194225;
  scratch_dir dir;
  {
    BLHANDLE w = BLCreateFile(narrow(dir / "at.blf").c_str(), write_mode);
    ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
    ASSERT_EQ(BLSetWriteOptions(w, 0, 0), 1);
    EXPECT_EQ(BLSetCommentAttributeString(w, L"a", std::wstring(at_bound, L'x').c_str()), 1);
    EXPECT_EQ(BLSetCommentAttributeString(w, L"b", L""), 0);
    EXPECT_EQ(BLCloseHandle(w), 1);
    BLHANDLE r = BLCreateFile(narrow(dir / "at.blf").c_str(), read_mode);
    ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
    uint32_t count = 0;
    EXPECT_EQ(BLGetNumCommentAttributes(r, &count), 1);
    EXPECT_EQ(count, 1u);
    uint32_t size = 0;
    EXPECT_EQ(BLGetCommentAttributeString(r, L"a", nullptr, &size), 0);
    EXPECT_EQ(size, (at_bound + 1) * sizeof(wchar_t));
    EXPECT_EQ(BLCloseHandle(r), 1);
  }
  {
    BLHANDLE w = BLCreateFile(narrow(dir / "past.blf").c_str(), write_mode);
    ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
    ASSERT_EQ(BLSetWriteOptions(w, 0, 0), 1);
    EXPECT_EQ(BLSetCommentAttributeString(w, L"a", std::wstring(at_bound + 1, L'x').c_str()), 0);
    EXPECT_EQ(BLSetCommentAttributeString(w, L"b", L""), 1);
    EXPECT_EQ(BLCloseHandle(w), 1);
    BLHANDLE r = BLCreateFile(narrow(dir / "past.blf").c_str(), read_mode);
    ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
    uint32_t count = 0;
    EXPECT_EQ(BLGetNumCommentAttributes(r, &count), 1);
    EXPECT_EQ(count, 1u);
    wchar_t name[4] = {};
    uint32_t size = sizeof name;
    EXPECT_EQ(BLGetCommentAttributeName(r, 0, name, &size), 1);
    EXPECT_EQ(std::wstring(name), L"b");
    EXPECT_EQ(BLCloseHandle(r), 1);
  }
}

// The attribute count is the file's real count: the hand-assembled file
// holds two attributes in its final container (docs/format-notes.md §15).
TEST(CabiFile, NumCommentAttributesRealCount) {
  scratch_dir dir;
  const blfx::test::tail_file tf;
  blfx::test::write_file(dir / "t.blf", tf.bytes());
  BLHANDLE r = BLCreateFile(narrow(dir / "t.blf").c_str(), read_mode);
  ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
  uint32_t count = 0;
  EXPECT_EQ(BLGetNumCommentAttributes(r, &count), 1);
  EXPECT_EQ(count, 2u);
  EXPECT_EQ(BLGetNumCommentAttributes(r, nullptr), 0);
  EXPECT_EQ(BLCloseHandle(r), 1);

  // The same file without its final container: none.
  blfx::test::tail_file_options o;
  o.with_final = false;
  const blfx::test::tail_file bare(o);
  blfx::test::write_file(dir / "b.blf", bare.bytes());
  r = BLCreateFile(narrow(dir / "b.blf").c_str(), read_mode);
  ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
  count = 9;
  EXPECT_EQ(BLGetNumCommentAttributes(r, &count), 1);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(BLCloseHandle(r), 1);
}

// The read without a buffer size fails on every handle and writes nothing.
TEST(CabiFile, ReadObjectReturns0) {
  scratch_dir dir;
  const blfx::test::tail_file tf;
  blfx::test::write_file(dir / "t.blf", tf.bytes());
  BLHANDLE r = BLCreateFile(narrow(dir / "t.blf").c_str(), read_mode);
  ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
  VBLObjectHeaderBase base;
  std::memset(&base, 0xCC, sizeof base);
  EXPECT_EQ(BLReadObject(r, &base), 0);
  EXPECT_EQ(BLReadObject(r, nullptr), 0);
  const unsigned char* b = reinterpret_cast<const unsigned char*>(&base);
  for (std::size_t i = 0; i < sizeof base; ++i) {
    EXPECT_EQ(b[i], 0xCC);
  }
  EXPECT_EQ(BLCloseHandle(r), 1);
}

// The flush flags: bit 0 closes the container, bit 1 flushes the file,
// other bits are ignored; each returns 1 on a write handle (the container
// effect is checked through a C handle's writer in
// handles_internal_test.cpp).
TEST(CabiFile, FlushFlags) {
  scratch_dir dir;
  BLHANDLE w = BLCreateFile(narrow(dir / "w.blf").c_str(), write_mode);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  for (const uint32_t flags : {0u, 1u, 2u, 3u, 4u, 0x100u, 0x80000003u, 0xFFFFFFFFu}) {
    EXPECT_EQ(BLFlushFileBuffers(w, flags), 1) << std::hex << flags;
  }
  EXPECT_EQ(BLCloseHandle(w), 1);
  EXPECT_EQ(BLFlushFileBuffers(w, 1), 0);  // closed
}

}  // namespace
