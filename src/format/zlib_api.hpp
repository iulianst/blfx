// The one place that names blfx's compression library (internal; included
// by zlib_codec.cpp and config_check.cpp only).
//
// blfx is built against zlib (found or vendored) or, with
// BLFX_USE_VENDORED_ZLIB_NG=ON, against the vendored zlib-ng through its
// native API (zng_* names; the build defines BLFX_ZLIB_NG=1 for blfx's own
// sources only). Both make and read the same zlib streams (RFC 1950); this
// header gives blfx's code one set of names for either library, so the
// codec's logic is written once. Facts that differ between the two
// libraries and that tests depend on are stated here too.
#ifndef BLFX_SRC_FORMAT_ZLIB_API_HPP
#define BLFX_SRC_FORMAT_ZLIB_API_HPP

#if defined(BLFX_ZLIB_NG) && BLFX_ZLIB_NG

#include <zlib-ng.h>

// zlib-ng 2.3.3 is the release blfx is built and tested with (vendors/zlib-ng
// is pinned there); an older zlib-ng.h is refused. zlib's 1.2.12 floor (below)
// does not carry over: zlib-ng's deflate flushes on a level change only after
// data has been compressed, never right after a reset (deflate.c,
// zng_deflateReset and zng_deflateParams), and the level-sequence test that
// stands behind the zlib floor runs against zlib-ng too.
#if !defined(ZLIBNG_VERNUM) || ZLIBNG_VERNUM < 0x020303F0L
#error "blfx needs zlib-ng 2.3.3 or later (ZLIBNG_VERNUM 0x020303F0)"
#endif

#else

#include <zlib.h>

// compress_into() resets the one stream and sets the next container's level
// with deflateParams. zlib before 1.2.12 flushes on such a level change
// right after a reset (between its fast levels 1 to 3 and its slower ones)
// into the output pointer of the previous container, so the streams it then
// makes do not inflate (seen with 1.2.11 on levels 6, 1, 6, 9, 2: the
// second, third and fifth stream were refused). blfx therefore needs 1.2.12
// or later; the build refuses an older zlib.h, and CMake asks for 1.2.12.
#if !defined(ZLIB_VERNUM) || ZLIB_VERNUM < 0x12c0
#error "blfx needs zlib 1.2.12 or later (ZLIB_VERNUM 0x12c0)"
#endif

#endif

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace blfx::detail::zapi {

#if defined(BLFX_ZLIB_NG) && BLFX_ZLIB_NG

inline constexpr bool is_zlib_ng = true;
using stream = zng_stream;
using byte = std::uint8_t;
// The library's allocator function type: void* (void*, unsigned, unsigned).
using alloc_fn = alloc_func;
using free_fn = free_func;
// The version string of the header blfx was compiled against.
inline constexpr const char* header_version = ZLIBNG_VERSION;
// zlib-ng allocates its inflate state and its window together, in one
// allocation at init (inflate.c, alloc_inflate), so inflate itself never
// allocates.
inline constexpr int allocations_at_init = 1;
inline constexpr bool window_in_inflate = false;

// zlib-ng picks its functions for this processor at the first use in the
// process: it stores them atomically in a global table, but every call reads
// that table with a plain load, so a first use on two threads at once is a
// data race. Every stream starts with one of the two init functions below:
// the first of them fills the table, once, before any stream reads it (a
// null stream is refused right after that, with nothing allocated).
// The three functions have internal linkage: the table is one per module, and
// the guard of an external inline function can be one per process (two shared
// objects that each hold a static blfx), which would leave one table unfilled.
static inline void pick_functions_once() noexcept {
  [[maybe_unused]] static const int picked = zng_deflateInit(nullptr, 1);
}

static inline int inflate_init(stream* s) noexcept {
  pick_functions_once();
  return zng_inflateInit(s);
}
inline int inflate_step(stream* s, int flush) noexcept { return zng_inflate(s, flush); }
inline int inflate_end(stream* s) noexcept { return zng_inflateEnd(s); }
static inline int deflate_init(stream* s, int level) noexcept {
  pick_functions_once();
  return zng_deflateInit(s, level);
}
inline int deflate_reset(stream* s) noexcept { return zng_deflateReset(s); }
inline int deflate_params(stream* s, int level, int strategy) noexcept {
  return zng_deflateParams(s, level, strategy);
}
inline int deflate_finish(stream* s) noexcept { return zng_deflate(s, Z_FINISH); }
inline int deflate_end(stream* s) noexcept { return zng_deflateEnd(s); }
// The largest stream compressing n bytes can make (n below 2^32).
inline std::uint64_t compress_bound(std::uint32_t n) noexcept {
  return std::uint64_t{zng_compressBound(std::size_t{n})};
}
// The version string of the library blfx is bound to at run time.
inline const char* library_version() noexcept { return zlibng_version(); }
// The CRC table of the library blfx is bound to (each copy has its own).
inline const void* crc_table() noexcept { return zng_get_crc_table(); }

#else

inline constexpr bool is_zlib_ng = false;
using stream = z_stream;
using byte = Bytef;
using alloc_fn = alloc_func;
using free_fn = free_func;
inline constexpr const char* header_version = ZLIB_VERSION;
// zlib allocates its inflate state at init and its window inside inflate,
// the first time output must be kept for later back-references (inflate.c,
// inflateResetKeep and updatewindow).
inline constexpr int allocations_at_init = 1;
inline constexpr bool window_in_inflate = true;

// inflateInit_ and deflateInit_ rather than the inflateInit and deflateInit
// macros, whose C-style casts the project's warnings refuse.
inline int inflate_init(stream* s) noexcept {
  return inflateInit_(s, ZLIB_VERSION, static_cast<int>(sizeof(stream)));
}
inline int inflate_step(stream* s, int flush) noexcept { return inflate(s, flush); }
inline int inflate_end(stream* s) noexcept { return inflateEnd(s); }
inline int deflate_init(stream* s, int level) noexcept {
  return deflateInit_(s, level, ZLIB_VERSION, static_cast<int>(sizeof(stream)));
}
inline int deflate_reset(stream* s) noexcept { return deflateReset(s); }
inline int deflate_params(stream* s, int level, int strategy) noexcept {
  return deflateParams(s, level, strategy);
}
inline int deflate_finish(stream* s) noexcept { return deflate(s, Z_FINISH); }
inline int deflate_end(stream* s) noexcept { return deflateEnd(s); }
inline std::uint64_t compress_bound(std::uint32_t n) noexcept {
  return std::uint64_t{compressBound(uLong{n})};
}
inline const char* library_version() noexcept { return zlibVersion(); }
inline const void* crc_table() noexcept { return get_crc_table(); }

#endif

// The stream's byte counts: 32 bits in both libraries (zlib's uInt,
// zlib-ng's uint32_t), which the codec's length checks rely on.
using length_type = decltype(stream::avail_in);
static_assert(std::is_same_v<length_type, decltype(stream::avail_out)>);
static_assert(std::is_unsigned_v<length_type> && sizeof(length_type) == 4,
              "the stream's byte counts must be 32-bit unsigned");
// blfx's allocator is void* (void*, unsigned, unsigned) for both libraries.
static_assert(std::is_same_v<alloc_fn, void* (*)(void*, unsigned, unsigned)>);
static_assert(std::is_same_v<free_fn, void (*)(void*, void*)>);

}  // namespace blfx::detail::zapi

#endif
