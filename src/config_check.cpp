// Build-time checks of the assumptions blfx makes about the host.
#include <blfx/blfx.hpp>

#include <zlib.h>

#include <climits>
#include <cstdint>
#include <cstring>

static_assert(CHAR_BIT == 8, "blfx needs 8-bit bytes");
static_assert(sizeof(std::uint64_t) == 8, "blfx needs a 64-bit integer type");

// Skeleton-only, not declared in any public header; the package test uses
// them to tell which zlib blfx calls.
// 0 when the zlib blfx is bound to is the one whose header blfx compiled
// against (their version strings agree), else 1.
int blfx_detail_zlib_matches_header() noexcept {
  return std::strcmp(zlibVersion(), ZLIB_VERSION) == 0 ? 0 : 1;
}
// The version string of the zlib blfx is bound to. It lives in that zlib's
// module (DLL, shared object or executable), but it is no identity: a linker
// may merge equal string literals of two zlib copies into one.
const char* blfx_detail_zlib_version_string() noexcept { return zlibVersion(); }
// The CRC table of the zlib blfx is bound to. Each zlib copy has its own
// table (a non-literal array, which linkers keep apart, unlike equal string
// literals or identical function bodies such as zlibVersion's).
const void* blfx_detail_zlib_crc_table() noexcept { return get_crc_table(); }
