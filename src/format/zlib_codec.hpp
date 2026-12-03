// zlib decompression of one container payload (internal).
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

}  // namespace blfx::detail

#endif
