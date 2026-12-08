#include <blfx/blfx.hpp>

#include <array>
#include <cstddef>
#include <cstdio>
#include <string_view>
#include <system_error>
#include <vector>

#if BLFX_CONSUMER_SYSTEM_ZLIB
// This program links blfx (with its vendored zlib or zlib-ng inside) and the
// system zlib side by side, as a real application may. Each must keep its own
// library.
#include <zlib.h>

#include <cstring>
#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

// Defined in blfx (skeleton only): the version string and the CRC table of
// the library blfx calls (zlibVersion() and get_crc_table(), or zlib-ng's
// zlibng_version() and zng_get_crc_table()).
const char* blfx_detail_zlib_version_string() noexcept;
const void* blfx_detail_zlib_crc_table() noexcept;

namespace {
// True when the address lies in this executable rather than in a shared
// library (a shared system zlib is a DLL on Windows and libz.so on Linux).
bool in_executable(const void* address) {
#if defined(_WIN32)
  HMODULE module = nullptr;
  if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                             GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         static_cast<LPCWSTR>(address), &module) == 0) {
    return false;
  }
  return module == GetModuleHandleW(nullptr);
#else
  Dl_info info{};
  Dl_info self{};
  if (dladdr(address, &info) == 0 || info.dli_fname == nullptr ||
      dladdr(reinterpret_cast<const void*>(&in_executable), &self) == 0 || self.dli_fname == nullptr) {
    return false;
  }
  return std::strcmp(info.dli_fname, self.dli_fname) == 0;
#endif
}

int check_zlib_binding() {
  if (crc32(0L, nullptr, 0) != 0) {
    std::puts("crc32 of nothing is not 0");
    return 10;
  }
  const char* const mine = zlibVersion();
  const char* const blfx_own = blfx_detail_zlib_version_string();
  // Two distinct copies: if one symbol name were shared, both sides would be
  // bound to the same zlib and get the same CRC table. The version strings
  // cannot tell: with optimisation, GCC/ld and MSVC (/GF, COMDAT literals)
  // merge equal string literals of two static zlib copies into one, and
  // MSVC's /OPT:ICF folds identical function bodies such as zlibVersion's.
  // A non-literal const array is kept per copy (checked with MSVC /O2 /Gw
  // and /OPT:ICF; GNU ld merges only SHF_MERGE sections).
  if (static_cast<const void*>(get_crc_table()) == blfx_detail_zlib_crc_table()) {
    std::puts("blfx and the program call the same zlib");
    return 13;
  }
  // The program's zlib is the one its header describes. blfx's own copy was
  // checked the same way in main (16), so where the two versions differ their
  // strings differ too.
  if (std::strcmp(mine, ZLIB_VERSION) != 0) {
    std::puts("the program's zlib is not the one its zlib.h describes");
    return 14;
  }
#if BLFX_CONSUMER_SYSTEM_ZLIB_SHARED
  if (in_executable(mine)) {
    std::puts("the program's zlib calls do not reach the shared system zlib");
    return 11;
  }
  if (!in_executable(blfx_own)) {
    std::puts("blfx calls the shared system zlib instead of its own");
    return 12;
  }
#else
  // The build classed the system zlib as static: then it must be in this
  // executable, so a misclassified shared zlib cannot skip checks 11 and 12.
  if (!in_executable(mine)) {
    std::puts("the system zlib was classed as static but lives in a shared library");
    return 15;
  }
#endif
  return 0;
}
}  // namespace
#endif

#if BLFX_CONSUMER_C_ABI
// c_abi.c and c_abi.cpp: 0 when the installed blfx/binlog_compat.h (and
// blfx/blfx_ext.h's function, refusing a null handle) gives the
// expected constants, macro results and sizes in C and in C++, and (from C)
// a call into the C interface behaves.
extern "C" int blfx_consumer_c_abi_c(void);
int blfx_consumer_c_abi_cpp();
#endif

#if defined(BLFX_STATIC_DEFINE)
// Defined in blfx (skeleton only, not exported from a shared blfx): 0 when
// the zlib blfx calls is the one whose zlib.h blfx was compiled against.
int blfx_detail_zlib_matches_header() noexcept;
#endif

int main() {
  if (std::string_view{BLFX_VERSION_STRING}.empty()) {
    return 1;
  }
#if defined(BLFX_CONSUMER_EXPECTED_VERSION)
  // The package's version header must name the version it was built and
  // released as (the project version, or the release archive's version).
  if (std::string_view{BLFX_VERSION_STRING} != std::string_view{BLFX_CONSUMER_EXPECTED_VERSION}) {
    std::printf("blfx reports version %s, %s was expected\n", BLFX_VERSION_STRING,
                BLFX_CONSUMER_EXPECTED_VERSION);
    return 18;
  }
#endif
  // Calls functions blfx exports, so a shared blfx proves its exports and a
  // static one proves BLFX_API expands to nothing.
  const std::error_code code = blfx::make_error_code(blfx::errc::truncated);
  auto source = blfx::make_memory_source(std::vector<std::byte>{std::byte{0x2A}});
  std::array<std::byte, 1> got{};
  if (code.category() != blfx::error_category() || std::string_view{code.category().name()} != "blfx" ||
      !source->read_at(0, got).has_value() || got[0] != std::byte{0x2A}) {
    std::puts("blfx's exported functions misbehave");
    return 2;
  }
#if defined(BLFX_STATIC_DEFINE)
  // Every static package build: blfx runs the zlib (system, vcpkg or
  // vendored) whose header it was compiled against.
  if (blfx_detail_zlib_matches_header() != 0) {
    std::puts("blfx's zlib is not the one its zlib.h describes");
    return 16;
  }
#endif
#if BLFX_CONSUMER_C_ABI
  if (blfx_consumer_c_abi_c() != 0 || blfx_consumer_c_abi_cpp() != 0) {
    std::puts("the installed binlog_compat.h or the C interface gives wrong results");
    return 17;
  }
#endif
#if BLFX_CONSUMER_SYSTEM_ZLIB
  return check_zlib_binding();
#else
  return 0;
#endif
}
