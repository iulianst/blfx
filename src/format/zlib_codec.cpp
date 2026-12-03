// zlib decompression of one container payload (docs/format-notes.md §4).
#include "zlib_codec.hpp"

#include <zlib.h>

#include <atomic>
#include <limits>
#include <new>

namespace blfx::detail {

namespace {

std::atomic<std::uint64_t> inflate_calls{0};

// Ends the zlib stream on every return path.
class stream_guard {
public:
  explicit stream_guard(z_stream& s) noexcept : s_(s) {}
  stream_guard(const stream_guard&) = delete;
  stream_guard& operator=(const stream_guard&) = delete;
  ~stream_guard() { inflateEnd(&s_); }

private:
  z_stream& s_;
};

}  // namespace

// zlib's allocator: blfx's operator new rather than zlib's default (malloc),
// so zlib's own allocations are made the way every other blfx allocation is
// (and a replaced global operator new sees them). The nothrow form returns
// Z_NULL on failure, which zlib turns into Z_MEM_ERROR; nothing throws
// through zlib's C frames. C linkage, as zlib calls them through its C
// function-pointer types.
extern "C" {

static voidpf blfx_zlib_alloc(voidpf, uInt items, uInt size) noexcept {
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

static void blfx_zlib_free(voidpf, voidpf p) noexcept { ::operator delete(p); }

}  // extern "C"

namespace {

bool all_zero(const Bytef* p, uInt n) noexcept {
  for (uInt i = 0; i < n; ++i) {
    if (p[i] != 0) {
      return false;
    }
  }
  return true;
}

}  // namespace

inflate_result inflate_exact(std::span<const std::byte> in, std::span<std::byte> out) {
  inflate_calls.fetch_add(1, std::memory_order_relaxed);
  constexpr std::uint64_t uint_limit = std::numeric_limits<uInt>::max();
  if (std::uint64_t{in.size()} > uint_limit || std::uint64_t{out.size()} > uint_limit) {
    return inflate_result::input_too_long;
  }

  // zlib refuses a null output pointer even with no room; an empty output
  // points at a byte it is never given room to write.
  Bytef empty_out = 0;
  z_stream s{};
  s.zalloc = blfx_zlib_alloc;
  s.zfree = blfx_zlib_free;
  s.opaque = Z_NULL;
  // zlib does not write through next_in; the cast only drops the const its
  // non-const declaration lacks.
  s.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(in.data()));
  s.avail_in = static_cast<uInt>(in.size());
  s.next_out = out.empty() ? &empty_out : reinterpret_cast<Bytef*>(out.data());
  s.avail_out = static_cast<uInt>(out.size());

  // inflateInit_ rather than the inflateInit macro, whose C-style cast the
  // project's warnings refuse. Default window bits: a zlib (RFC 1950) stream.
  const int init = inflateInit_(&s, ZLIB_VERSION, static_cast<int>(sizeof(z_stream)));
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
  Bytef probe = 0;
  bool probing = false;
  for (;;) {
    const uInt in_before = s.avail_in;
    const uInt out_before = s.avail_out;
    const int rc = inflate(&s, Z_NO_FLUSH);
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

}  // namespace blfx::detail
