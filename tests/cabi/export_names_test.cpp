// The names a shared blfx exports its C functions under. On Windows
// (docs/format-notes.md section 20) a program that finds the reference
// library's functions at run time with GetProcAddress("Name") must find
// blfx's the same way, on 32-bit Windows too, where MSVC would export a
// dllexport __stdcall function as _Name@N: each function must resolve by its
// plain name and by none of _Name, _Name@N and Name@N, N being its
// arguments' bytes on 32-bit Windows. blfx's own C functions
// (blfx/blfx_ext.h) are exported the same way. On Linux each must resolve by
// its plain name, and the library must export no other C name. The names and
// byte counts are written here by hand, independently of the lists the build
// exports them from.
#include <gtest/gtest.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>

#include <cstdio>
#include <stdexcept>
#endif

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <set>
#include <string>
#include <vector>

namespace {

struct exported_function {
  const char* name;
  int argument_bytes;  // on 32-bit Windows: 4 per parameter, 8 for a uint64_t
};

constexpr exported_function functions[] = {
    {"BLCreateFile", 8},
    {"BLCreateFileW", 8},
    {"BLCreateFileEx", 16},
    {"BLCreateFileExW", 16},
    {"BLCreateFileEx2", 20},
    {"BLCreateFileEx2W", 20},
    {"BLCreateFileEx3W", 24},
    {"BLCloseHandle", 4},
    {"BLSetApplication", 20},
    {"BLSetWriteOptions", 12},
    {"BLSetMeasurementStartTime", 8},
    {"BLSetMeasurementStartTime2", 24},
    {"BLWriteObject", 8},
    {"BLFlushFileBuffers", 8},
    {"BLSetCommentAttributeString", 12},
    {"BLWriteMetadata", 16},
    {"BLPeekObject", 8},
    {"BLPeekTimestamp", 12},
    {"BLSkipObject", 8},
    {"BLReadObjectSecure", 12},
    {"BLReadObject", 8},
    {"BLFreeObject", 8},
    {"BLSeekTime", 24},
    {"BLEnumMetadata", 12},
    {"BLGetFileStatistics", 8},
    {"BLGetFileStatisticsEx", 8},
    {"BLGetNumCommentAttributes", 8},
    {"BLGetCommentAttributeName", 16},
    {"BLGetCommentAttributeString", 16},
};
static_assert(sizeof(functions) / sizeof(functions[0]) == 29, "the 29 functions");

// blfx's own C functions (blfx/blfx_ext.h).
constexpr exported_function ext_functions[] = {
    {"blfx_set_sync_on_close", 8},
};

// The shared blfx this build made, loaded once by its path.
#if defined(_WIN32)
HMODULE blfx_module() {
  static const HMODULE module = LoadLibraryA(BLFX_TEST_LIBRARY_PATH);
  return module;
}

bool resolves(const std::string& name) { return GetProcAddress(blfx_module(), name.c_str()) != nullptr; }
#else
void* blfx_module() {
  static void* const module = dlopen(BLFX_TEST_LIBRARY_PATH, RTLD_NOW | RTLD_LOCAL);
  return module;
}

bool resolves(const std::string& name) { return dlsym(blfx_module(), name.c_str()) != nullptr; }
#endif

TEST(CabiExportNames, LibraryLoads) { ASSERT_NE(blfx_module(), nullptr) << BLFX_TEST_LIBRARY_PATH; }

// The list the build exports the functions from (cmake/cabi_exports.cmake)
// holds the same names as the one written here, each once.
TEST(CabiExportNames, HandListIsTheExportList) {
  const std::vector<std::string> exported = {
#define BLFX_CABI_FUNCTION(name) #name,
#include "blfx_cabi_functions.inc"
#undef BLFX_CABI_FUNCTION
  };
  std::set<std::string> hand;
  for (const exported_function& f : functions) {
    hand.insert(f.name);
  }
  const std::set<std::string> listed(exported.begin(), exported.end());
  EXPECT_EQ(listed.size(), exported.size()) << "a name listed twice";
  EXPECT_EQ(listed, hand);
}

// The same for blfx's own functions (cmake/cabi_exports.cmake,
// BLFX_EXT_FUNCTIONS).
TEST(CabiExportNames, HandListIsTheExtExportList) {
  const std::vector<std::string> exported = {
#define BLFX_EXT_FUNCTION(name) #name,
#include "blfx_ext_functions.inc"
#undef BLFX_EXT_FUNCTION
  };
  std::set<std::string> hand;
  for (const exported_function& f : ext_functions) {
    hand.insert(f.name);
  }
  const std::set<std::string> listed(exported.begin(), exported.end());
  EXPECT_EQ(listed.size(), exported.size()) << "a name listed twice";
  EXPECT_EQ(listed, hand);
}

// Every function of both lists.
std::vector<exported_function> all_functions() {
  std::vector<exported_function> all(std::begin(functions), std::end(functions));
  all.insert(all.end(), std::begin(ext_functions), std::end(ext_functions));
  return all;
}

TEST(CabiExportNames, PlainNameResolves) {
  ASSERT_NE(blfx_module(), nullptr);
  for (const exported_function& f : all_functions()) {
    EXPECT_TRUE(resolves(f.name)) << f.name;
  }
}

TEST(CabiExportNames, DecoratedNamesDoNotResolve) {
  ASSERT_NE(blfx_module(), nullptr);
  for (const exported_function& f : all_functions()) {
    const std::string name = f.name;
    const std::string bytes = std::to_string(f.argument_bytes);
    EXPECT_FALSE(resolves("_" + name)) << "_" << name;
    EXPECT_FALSE(resolves("_" + name + "@" + bytes)) << "_" << name << "@" << bytes;
    EXPECT_FALSE(resolves(name + "@" + bytes)) << name << "@" << bytes;
  }
}

#if !defined(_WIN32)
// The C names the library exports: those nm lists as defined in its dynamic
// symbol table, without the ones starting with an underscore (C++ names and
// those of the compiler, the linker and the sanitizers).
std::set<std::string> exported_c_names() {
  std::FILE* const nm = popen("'" BLFX_TEST_NM "' -D -P --defined-only '" BLFX_TEST_LIBRARY_PATH "'", "r");
  if (nm == nullptr) {
    throw std::runtime_error("nm did not start");
  }
  std::string text;
  char part[4096];
  for (std::size_t n = 0; (n = std::fread(part, 1, sizeof(part), nm)) != 0;) {
    text.append(part, n);
  }
  if (pclose(nm) != 0) {
    throw std::runtime_error("nm failed");
  }
  std::set<std::string> names;
  for (std::size_t at = 0; at < text.size();) {
    const std::size_t end = std::min(text.find('\n', at), text.size());
    const std::string line = text.substr(at, end - at);
    if (!line.empty() && line.front() != '_') {
      names.insert(line.substr(0, line.find(' ')));  // "name type value size"
    }
    at = end + 1;
  }
  return names;
}

// Neither a function missing nor an internal or zlib name exported.
TEST(CabiExportNames, NoOtherCNameIsExported) {
  std::set<std::string> expected;
  for (const exported_function& f : all_functions()) {
    expected.insert(f.name);
  }
  EXPECT_EQ(exported_c_names(), expected);
}
#endif

}  // namespace
