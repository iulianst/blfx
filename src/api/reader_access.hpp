// Internal access to blfx::reader (internal; for the C interface,
// docs/format-notes.md §16, §18): reader::seek_time() with a progress hook
// that can cancel the seek, and the C interface's own peek and read
// (src/api/reader_peek.cpp).
#ifndef BLFX_SRC_API_READER_ACCESS_HPP
#define BLFX_SRC_API_READER_ACCESS_HPP

#include <blfx/error.hpp>
#include <blfx/metadata.hpp>
#include <blfx/reader.hpp>

#include <blfx/object.hpp>
#include <blfx/object_header.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>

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

struct metadata_scan_probe;

struct reader_access {
  // seek_time(ns) with `hook` called as described above, the default seek
  // options. On a cancel the reader is positioned where the scan started:
  // at the verified seek index entry it started from, or at the first
  // object when it started there (or went back there because the index
  // was not used again); a pending peek is dropped, as by every seek.
  static result<hooked_seek> seek_time(reader& r, std::uint64_t ns, const seek_hook& hook);

  // The C interface's peek (docs/format-notes.md §18): peek(), with the
  // header decoded straight into `header`, only when an object was found
  // (true). An error or the end (false) leaves it as it was.
  static result<bool> peek_for_read(reader& r, std::optional<object_header>& header);
  // The C interface's read after that peek: next(), but the view of the
  // object taken holds its bytes only, its header not decoded (no header,
  // body offset 0, no anomalies; view_access::make_bytes_only), since the
  // C interface uses only the bytes and reports the header its peek
  // decoded. A tail object's view is the one next() gives. Never handed to
  // a C++ caller. An object the peek framed is taken without framing it
  // again (a peek that found the object whole in the payload framed
  // nothing, and this read finds it there again).
  static result<std::optional<object_view>> next_for_read(reader& r);
  // The C interface's skip: skip(), giving the same results, the same
  // errors and the same state after a throw (the skip left pending,
  // finished by the reader's next call), except that an object the peek
  // framed is passed over without framing it again.
  static result<bool> skip_for_read(reader& r);

  // The same three for an object that lies whole in the payload, nearly
  // every one; false, nothing changed, for any other. Defined in
  // reader_whole.hpp.
  static inline bool peek_whole(reader& r, std::byte* out, std::size_t size, std::uint32_t& object_size);
  static inline bool read_whole(reader& r, unsigned char* out, std::size_t size);
  static inline bool skip_whole(reader& r);
  // Gives the object's bytes to `use` and passes over it when that returns
  // true; the object stays the next one when it returns false or throws.
  // The bytes are valid during that call only, which must not call the
  // reader. False when nothing was passed over.
  template <class F>
  static inline bool use_whole(reader& r, F&& use);

  // The C interface's BLEnumMetadata (docs/format-notes.md §15, §18): the
  // metadata enumeration over the reader's own source, from the tail copies
  // open() kept while the claim stands now (entry mode), else the leading
  // run of the data region (the whole file once the claim has fallen). The
  // reader's read state, its pending peek and the views it handed out are
  // untouched. `probe` (tests) may be null.
  static result<void> for_each_metadata(reader& r, void* context, metadata_visit_fn visit,
                                        metadata_scan_probe* probe = nullptr);

private:
  static inline result<std::optional<object_view>> bytes_only(reader::impl& state, std::span<const std::byte> bytes);
};

}  // namespace blfx::detail

#endif
