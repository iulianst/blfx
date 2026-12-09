// The names a shared blfx exports its C functions under on Windows
// (docs/format-notes.md section 20). A program that finds the reference
// library's functions at run time with GetProcAddress("Name") must find
// blfx's the same way, on 32-bit Windows too, where MSVC would export a
// dllexport __stdcall function as _Name@N: each function must resolve by its
// plain name and by none of _Name, _Name@N and Name@N, N being its
// arguments' bytes on 32-bit Windows. blfx's own C functions
// (blfx/blfx_ext.h) are exported the same way. The names and byte counts are
// written here by hand, independently of the lists the build exports them
// from.
#include <gtest/gtest.h>

#include <windows.h>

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

// The blfx DLL this build made, loaded once by its path.
HMODULE blfx_module() {
  static const HMODULE module = LoadLibraryA(BLFX_TEST_DLL_PATH);
  return module;
}

bool resolves(const std::string& name) { return GetProcAddress(blfx_module(), name.c_str()) != nullptr; }

TEST(CabiExportNames, DllLoads) { ASSERT_NE(blfx_module(), nullptr) << BLFX_TEST_DLL_PATH; }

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

}  // namespace
