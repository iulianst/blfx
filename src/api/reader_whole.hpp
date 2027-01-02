// The C interface's peek, read and skip of an object that lies whole in the
// current payload with the next one after it (object_stream::whole_ahead()),
// nearly every object of a file of small messages (internal;
// docs/format-notes.md §18). They do what peek_for_read(), next_for_read()
// and skip_for_read() (reader_peek.cpp) do for such an object, in the same
// order, without a result to make and take apart, and hand out no view:
// each copies what its caller needs and is done. For any other object, and
// for a reader that was moved from, they return false having changed
// nothing, and the caller goes on with those three functions.
#ifndef BLFX_SRC_API_READER_WHOLE_HPP
#define BLFX_SRC_API_READER_WHOLE_HPP

#include "reader_access.hpp"
#include "reader_impl.hpp"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <span>

namespace blfx::detail {

// Copies the first min(`size`, its size) bytes of the next object to `out`
// and its size to `object_size`; the object stays the next one.
inline bool reader_access::peek_whole(reader& r, std::byte* out, std::size_t size, std::uint32_t& object_size) {
  if (!r.impl_) {
    return false;
  }
  BLFX_CALL_SCOPE(r.impl_->calls, "reader");
  whole_object o;
  if (!r.impl_->whole_ahead(o)) {
    return false;
  }
  r.impl_->invalidate();
  std::memcpy(out, o.bytes.data(), std::min(size, o.bytes.size()));
  object_size = static_cast<std::uint32_t>(o.bytes.size());  // read from a 32-bit field
  return true;
}

// Copies the next object to `out`, which has `size` bytes: as much of it as
// fits, then zeros to the end. The reader is past the object then.
inline bool reader_access::read_whole(reader& r, unsigned char* out, std::size_t size) {
  if (!r.impl_) {
    return false;
  }
  BLFX_CALL_SCOPE(r.impl_->calls, "reader");
  whole_object o;
  if (!r.impl_->whole_ahead(o)) {
    return false;
  }
  r.impl_->invalidate();
  const std::size_t copied = std::min(size, o.bytes.size());
  std::memcpy(out, o.bytes.data(), copied);
  if (copied < size) {
    std::memset(out + copied, 0, size - copied);
  }
  r.impl_->pass_whole(o);
  return true;
}

// Passes over the next object.
inline bool reader_access::skip_whole(reader& r) {
  if (!r.impl_) {
    return false;
  }
  BLFX_CALL_SCOPE(r.impl_->calls, "reader");
  whole_object o;
  if (!r.impl_->whole_ahead(o)) {
    return false;
  }
  r.impl_->invalidate();
  r.impl_->pass_whole(o);
  return true;
}

template <class F>
inline bool reader_access::use_whole(reader& r, F&& use) {
  if (!r.impl_) {
    return false;
  }
  BLFX_CALL_SCOPE(r.impl_->calls, "reader");
  whole_object o;
  if (!r.impl_->whole_ahead(o)) {
    return false;
  }
  r.impl_->invalidate();
  if (!use(std::span<const std::byte>(o.bytes))) {
    return false;
  }
  r.impl_->pass_whole(o);
  return true;
}

}  // namespace blfx::detail

#endif
