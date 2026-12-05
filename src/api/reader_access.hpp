// Internal access to blfx::reader (internal; for the C interface's seek,
// docs/format-notes.md §16): reader::seek_time() with a progress hook that
// can cancel the seek.
#ifndef BLFX_SRC_API_READER_ACCESS_HPP
#define BLFX_SRC_API_READER_ACCESS_HPP

#include <blfx/error.hpp>
#include <blfx/reader.hpp>

#include <cstdint>

namespace blfx::detail {

// What a seek's scan reports while it runs. `call(context, progress)` is
// called once before the scan frames its first object, and once for each
// object it frames after that, before the object is compared; `progress`
// is how far into the data region the scan has come, the start of the
// container the object starts in, as a share of the region: from 0 to 1,
// never less than the value of the call before. A true return cancels the
// seek. A null `call` is never called. Nothing in the reader allocates for
// the hook; an exception `call` throws leaves the reader as a seek that
// throws does (blfx/reader.hpp).
struct seek_hook {
  bool (*call)(void* context, double progress) = nullptr;
  void* context = nullptr;
};

// How a hooked seek ended (an error is returned as such).
enum class hooked_seek {
  found,      // positioned before the object found, as seek_time() true
  none,       // no object at or after the target, as seek_time() false
  cancelled,  // the hook cancelled the seek: positioned where the scan
              // started, a verified index entry's object or the first one
};

struct reader_access {
  // seek_time(ns) with `hook` called as described above, the default seek
  // options. On a cancel the reader is positioned where the scan started:
  // at the verified seek index entry it started from, or at the first
  // object when it started there (or went back there because the index
  // was not used again); a pending peek is dropped, as by every seek.
  static result<hooked_seek> seek_time(reader& r, std::uint64_t ns, const seek_hook& hook);
};

}  // namespace blfx::detail

#endif
