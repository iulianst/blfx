// zlib decompression of one container payload (docs/format-notes.md §4).
// zlib or zlib-ng, through the names of zlib_api.hpp (which also holds the
// version floors).
#include "zlib_codec.hpp"

#include "zlib_api.hpp"

#include <atomic>
#include <cstring>
#include <limits>
#include <new>
#include <type_traits>

namespace blfx::detail {

namespace {

std::atomic<std::uint64_t> inflate_calls{0};

// Ends the zlib stream on every return path.
class stream_guard {
public:
  explicit stream_guard(zapi::stream& s) noexcept : s_(s) {}
  stream_guard(const stream_guard&) = delete;
  stream_guard& operator=(const stream_guard&) = delete;
  ~stream_guard() { zapi::inflate_end(&s_); }

private:
  zapi::stream& s_;
};

}  // namespace

// zlib's allocator: blfx's operator new rather than zlib's default (malloc),
// so zlib's own allocations are made the way every other blfx allocation is
// (and a replaced global operator new sees them). The nothrow form returns
// Z_NULL on failure, which zlib turns into Z_MEM_ERROR; nothing throws
// through zlib's C frames. C linkage, as zlib calls them through its C
// function-pointer types. Both libraries' allocator types are
// void* (void*, unsigned, unsigned) (checked in zlib_api.hpp).
extern "C" {

static void* blfx_zlib_alloc(void*, unsigned items, unsigned size) noexcept {
  // Both factors are below 2^32, so the product fits in 64 bits; it must
  // also fit in size_t (a 32-bit build).
  const std::uint64_t n = std::uint64_t{items} * std::uint64_t{size};
  if constexpr (sizeof(std::size_t) < sizeof(std::uint64_t)) {
    if (n > std::uint64_t{std::numeric_limits<std::size_t>::max()}) {
      return Z_NULL;
    }
  }
  return ::operator new(static_cast<std::size_t>(n), std::nothrow);
}

static void blfx_zlib_free(void*, void* p) noexcept { ::operator delete(p); }

}  // extern "C"

static_assert(std::is_convertible_v<decltype(&blfx_zlib_alloc), zapi::alloc_fn>);
static_assert(std::is_convertible_v<decltype(&blfx_zlib_free), zapi::free_fn>);

namespace {

bool all_zero(const zapi::byte* p, zapi::length_type n) noexcept {
  for (zapi::length_type i = 0; i < n; ++i) {
    if (p[i] != 0) {
      return false;
    }
  }
  return true;
}

}  // namespace

inflate_result inflate_exact(std::span<const std::byte> in, std::span<std::byte> out) {
  inflate_calls.fetch_add(1, std::memory_order_relaxed);
  constexpr std::uint64_t uint_limit = std::numeric_limits<zapi::length_type>::max();
  if (std::uint64_t{in.size()} > uint_limit || std::uint64_t{out.size()} > uint_limit) {
    return inflate_result::input_too_long;
  }

  // zlib refuses a null output pointer even with no room; an empty output
  // points at a byte it is never given room to write.
  zapi::byte empty_out = 0;
  zapi::stream s{};
  s.zalloc = blfx_zlib_alloc;
  s.zfree = blfx_zlib_free;
  s.opaque = Z_NULL;
  // zlib does not write through next_in; the cast only drops the const its
  // non-const declaration lacks (zlib-ng's is const already).
  s.next_in = const_cast<zapi::byte*>(reinterpret_cast<const zapi::byte*>(in.data()));
  s.avail_in = static_cast<zapi::length_type>(in.size());
  s.next_out = out.empty() ? &empty_out : reinterpret_cast<zapi::byte*>(out.data());
  s.avail_out = static_cast<zapi::length_type>(out.size());

  // Default window bits: a zlib (RFC 1950) stream.
  const int init = zapi::inflate_init(&s);
  if (init == Z_MEM_ERROR) {
    throw std::bad_alloc();
  }
  if (init != Z_OK) {
    return inflate_result::bad_stream;
  }
  const stream_guard guard(s);

  // Once `out` is full, one more byte of room tells whether the stream holds
  // more output (an overflow) or only what follows its data (the end-of-block
  // code and the checksum, which inflate reads without needing room).
  zapi::byte probe = 0;
  bool probing = false;
  for (;;) {
    const zapi::length_type in_before = s.avail_in;
    const zapi::length_type out_before = s.avail_out;
    const int rc = zapi::inflate_step(&s, Z_NO_FLUSH);
    if (rc == Z_STREAM_END) {
      break;
    }
    if (rc == Z_MEM_ERROR) {
      throw std::bad_alloc();
    }
    if (rc != Z_OK && rc != Z_BUF_ERROR) {
      return inflate_result::bad_stream;  // Z_DATA_ERROR, Z_NEED_DICT, Z_STREAM_ERROR
    }
    if (probing && s.avail_out == 0) {
      return inflate_result::output_overflow;
    }
    if (!probing && s.avail_out == 0) {
      probing = true;
      s.next_out = &probe;
      s.avail_out = 1;
      continue;
    }
    // Room is left, so inflate stopped for want of input: the stream is cut,
    // before `out` was full, or (probe byte untouched) after it, inside the
    // stream's end. An empty `out` is full from the start, so a stream cut
    // anywhere reads as end_cut there (the caller words it for length 0).
    if (s.avail_in == 0) {
      return probing ? inflate_result::end_cut : inflate_result::output_short;
    }
    if (s.avail_in == in_before && s.avail_out == out_before) {
      return inflate_result::bad_stream;  // no progress with input and room left
    }
  }
  if (probing && s.avail_out == 0) {
    return inflate_result::output_overflow;  // the stream ended after the probe byte
  }
  if (!probing && s.avail_out != 0) {
    return inflate_result::output_short;
  }
  if (!all_zero(s.next_in, s.avail_in)) {
    return inflate_result::nonzero_after_end;
  }
  return inflate_result::ok;
}

std::uint64_t inflate_call_count() noexcept { return inflate_calls.load(std::memory_order_relaxed); }

zlib_traits_t zlib_traits() noexcept {
  const char* const version = zapi::library_version();
  zlib_traits_t t;
  t.is_zlib_ng = zapi::is_zlib_ng;
  t.allocations_at_init = zapi::allocations_at_init;
  t.window_in_inflate = zapi::window_in_inflate;
  t.library_version = version;
  t.library_matches_header = version != nullptr && std::strcmp(version, zapi::header_version) == 0;
  return t;
}

// The stream lives on the heap: zlib's state points back at its z_stream
// (deflate checks that), so the z_stream must never move.
struct deflater::impl {
  zapi::stream s{};
  bool ready = false;

  impl() {
    s.zalloc = blfx_zlib_alloc;
    s.zfree = blfx_zlib_free;
    s.opaque = Z_NULL;
    // zlib's default window and memory level, so that the stream header
    // follows the level alone; the level is set again for every stream.
    const int init = zapi::deflate_init(&s, Z_DEFAULT_COMPRESSION);
    if (init == Z_MEM_ERROR) {
      throw std::bad_alloc();
    }
    // Anything else but Z_OK (a zlib library that does not match its
    // header) leaves the stream unusable: compress_into() then refuses.
    ready = init == Z_OK;
  }
  impl(const impl&) = delete;
  impl& operator=(const impl&) = delete;
  ~impl() {
    if (ready) {
      zapi::deflate_end(&s);
    }
  }
};

deflater::deflater() : impl_(std::make_unique<impl>()) {}
deflater::~deflater() = default;
deflater::deflater(deflater&&) noexcept = default;
deflater& deflater::operator=(deflater&&) noexcept = default;

bool deflater::ready() const noexcept { return impl_ && impl_->ready; }

std::optional<std::uint64_t> deflater::bound(std::uint64_t n) noexcept {
  constexpr std::uint64_t uint_limit = std::numeric_limits<zapi::length_type>::max();
  if (n > uint_limit) {
    return std::nullopt;
  }
  // The library's documented bound (compressBound, zng_compressBound): n
  // plus a few bytes per block plus a constant, far below 2^64 for n below
  // 2^32 (and below 2^32 for every n a writer uses).
  return zapi::compress_bound(static_cast<std::uint32_t>(n));
}

std::optional<std::size_t> deflater::compress_into(std::span<const std::byte> in, int level,
                                                   std::span<std::byte> out) noexcept {
  constexpr std::uint64_t uint_limit = std::numeric_limits<zapi::length_type>::max();
  if (!ready() || level < 1 || level > 9 || out.empty() || std::uint64_t{in.size()} > uint_limit ||
      std::uint64_t{out.size()} > uint_limit) {
    return std::nullopt;
  }
  zapi::stream& s = impl_->s;
  // A reset keeps the allocated state; setting the level right after a reset
  // has nothing to flush (zlib 1.2.12 or later, or zlib-ng: see the floors in
  // zlib_api.hpp), so it only sets the level and allocates nothing.
  if (zapi::deflate_reset(&s) != Z_OK || zapi::deflate_params(&s, level, Z_DEFAULT_STRATEGY) != Z_OK) {
    return std::nullopt;
  }
  zapi::byte empty_in = 0;
  // zlib does not write through next_in (see inflate_exact).
  s.next_in = in.empty() ? &empty_in : const_cast<zapi::byte*>(reinterpret_cast<const zapi::byte*>(in.data()));
  s.avail_in = static_cast<zapi::length_type>(in.size());
  s.next_out = reinterpret_cast<zapi::byte*>(out.data());
  s.avail_out = static_cast<zapi::length_type>(out.size());
  const int rc = zapi::deflate_finish(&s);
  if (rc != Z_STREAM_END || s.avail_in != 0) {
    return std::nullopt;  // the stream did not fit in `out`
  }
  return out.size() - static_cast<std::size_t>(s.avail_out);
}

}  // namespace blfx::detail
