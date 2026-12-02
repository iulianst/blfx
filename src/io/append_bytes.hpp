// Appending bytes to a byte vector (internal): the memory sink's write.
#ifndef BLFX_SRC_IO_APPEND_BYTES_HPP
#define BLFX_SRC_IO_APPEND_BYTES_HPP

#include <cstddef>
#include <cstring>
#include <functional>
#include <span>
#include <vector>

namespace blfx::detail {

// Appends `data` to `bytes`. Returns false, changing nothing, when the
// result would exceed bytes.max_size() (std::vector would throw
// std::length_error there; reachable on a 32-bit target only). `data` may
// point into `bytes` itself: it is copied out before the vector can grow,
// because growing frees the storage it points into. Allocation failure
// propagates as std::bad_alloc.
template <class Vector>
bool append_bytes(Vector& bytes, std::span<const std::byte> data) {
  if (data.size() > bytes.max_size() - bytes.size()) {  // size() <= max_size() always
    return false;
  }
  if (data.empty()) {
    return true;
  }
  // std::less gives a total order even for pointers into different objects.
  const std::byte* const first = bytes.data();
  const std::byte* const last = first + bytes.size();
  const bool aliases = !std::less<const std::byte*>{}(data.data(), first) &&
                       std::less<const std::byte*>{}(data.data(), last);
  // Grows with resize, then copies with memcpy: insert() on a range of the
  // vector's own elements is undefined behaviour, and memcpy reading storage
  // the resize freed is a use-after-free a sanitizer reports, so the alias
  // copy below is the one thing keeping this sound.
  std::vector<std::byte> copy;
  if (aliases) {
    copy.assign(data.begin(), data.end());
    data = copy;
  }
  const std::size_t old_size = bytes.size();
  bytes.resize(old_size + data.size());  // fits: checked against max_size() above
  std::memcpy(bytes.data() + old_size, data.data(), data.size());
  return true;
}

}  // namespace blfx::detail

#endif
