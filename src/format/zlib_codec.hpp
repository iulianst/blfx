// zlib decompression and compression of container payloads (internal).
//
// A compressed container holds one zlib stream (RFC 1950) that decompresses
// to exactly the length its header declares (docs/format-notes.md §4). The
// output buffer is the caller's, sized at that declared length before
// anything is inflated, so no input can make blfx allocate more than the
// caller's cap: a stream that would produce more is refused, not followed.
#ifndef BLFX_SRC_FORMAT_ZLIB_CODEC_HPP
#define BLFX_SRC_FORMAT_ZLIB_CODEC_HPP

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace blfx::detail {

enum class inflate_result {
  ok,                // the stream filled `out` exactly and ended; any bytes after it are zero
  bad_stream,        // zlib reported an error (bad header, bad data, bad checksum)
  output_overflow,   // the stream holds more output than `out` can take
  output_short,      // the stream ended, or its input ran out, before `out` was full
  end_cut,           // `out` is full, but the input ran out before the stream's end (its
                     // end-of-block code or checksum is cut off; with an empty `out`,
                     // which is full from the start, a cut anywhere)
  nonzero_after_end, // the stream ended, but a byte after its end is not zero
  input_too_long,    // `in` or `out` is longer than zlib can address in one call (2^32 - 1);
                     // kept for callers with longer buffers, the container reader's are 32-bit sized
};

// Inflates `in`, one zlib stream, into `out`, which it must fill exactly.
// On any result but ok the contents of `out` are unspecified. zlib's own
// state and window are allocated through the global operator new (nothrow
// form) instead of zlib's default malloc; when one fails, std::bad_alloc is
// thrown.
[[nodiscard]] inflate_result inflate_exact(std::span<const std::byte> in, std::span<std::byte> out);

// The number of inflate_exact calls this process has made (a test hook: it
// lets a test see how often a container was decompressed).
[[nodiscard]] std::uint64_t inflate_call_count() noexcept;

// What blfx was compiled and linked against: zlib, or zlib-ng (a build with
// BLFX_USE_VENDORED_ZLIB_NG=ON), and the facts about it that tests depend on
// (a test hook, as inflate_call_count; the library's header stays private to
// the codec).
struct zlib_traits_t {
  bool is_zlib_ng = false;         // zlib-ng's native API, else zlib
  int allocations_at_init = 0;     // allocations inflate's init makes through blfx's allocator
  bool window_in_inflate = false;  // inflate allocates its window itself (once it must keep output)
  const char* library_version = nullptr;  // the version string of the library linked
  bool library_matches_header = false;    // that string equals the compiled header's version
};
[[nodiscard]] zlib_traits_t zlib_traits() noexcept;

// One zlib compression stream, reused for every container a writer
// compresses. Its state is allocated once, when it is made (through the
// global operator new, as inflate_exact's), so compressing allocates
// nothing. Each compress_into() call makes one complete zlib stream (RFC 1950,
// zlib's default window and memory level), whose two header bytes follow
// the level: 78 01 at level 1, 78 5E at 2 to 5, 78 9C at 6, 78 DA at 7 to 9
// (docs/format-notes.md §4).
class deflater {
public:
  // std::bad_alloc when zlib's state cannot be allocated.
  deflater();
  // False when zlib refused to make the stream for another reason (a zlib
  // library that does not match its header); compress_into() then refuses.
  [[nodiscard]] bool ready() const noexcept;
  ~deflater();
  deflater(deflater&&) noexcept;
  deflater& operator=(deflater&&) noexcept;
  deflater(const deflater&) = delete;
  deflater& operator=(const deflater&) = delete;

  // The largest stream compress_into() can make from `n` bytes (zlib's
  // compressBound), for n below 2^32; empty for a larger n.
  [[nodiscard]] static std::optional<std::uint64_t> bound(std::uint64_t n) noexcept;

  // Compresses all of `in` at `level` (1 to 9) into one stream at the start
  // of `out` and returns the stream's size. Empty, with `out` unspecified,
  // when the level is outside 1 to 9, `in` or `out` is longer than zlib can
  // take in one call (2^32 - 1), or the stream does not fit in `out` (it
  // always fits in bound(in.size()) bytes).
  [[nodiscard]] std::optional<std::size_t> compress_into(std::span<const std::byte> in, int level,
                                                         std::span<std::byte> out) noexcept;

private:
  struct impl;
  std::unique_ptr<impl> impl_;
};

}  // namespace blfx::detail

#endif
