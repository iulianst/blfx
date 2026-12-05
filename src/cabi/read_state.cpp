// The C interface's read calls on a read handle (docs/format-notes.md §16,
// §18).
#include "read_state.hpp"

#include "../types/seek_key.hpp"
#include "memory_form.hpp"

#include <algorithm>
#include <cstring>
#include <span>

namespace blfx::detail::cabi {

namespace {

// The base header (CAN_and_General §3.1.3): signature +0, header size +4,
// header version +6, object size +8, object type +12.
constexpr std::size_t signature_at = 0;
constexpr std::size_t header_size_at = 4;
constexpr std::size_t header_version_at = 6;
constexpr std::size_t object_size_at = 8;
constexpr std::size_t type_at = 12;

// Whether the caller's base header names the announced object: its
// signature and type number, the fields a peek wrote (docs/format-notes.md
// §18). Reads bytes 0..3 and 12..15 only; the caller's buffer holds 16.
bool names(const object_header& pending, const unsigned char* base) noexcept {
  std::uint32_t signature = 0;
  std::uint32_t type = 0;
  std::memcpy(&signature, base + signature_at, sizeof signature);
  std::memcpy(&type, base + type_at, sizeof type);
  return signature == pending.signature && type == pending.object_type_raw;
}

// The types read as stored, verbatim: everything but the pointer types.
bool read_as_stored(reader& r, read_state& s, unsigned char* object, std::size_t size) {
  auto next = r.next();
  if (!next || !next.value()) {
    // The object announced could not be read (its bytes run into a damaged
    // container or past the end): the reader is at its end, so nothing is
    // announced any more. Nothing was written.
    s.pending.reset();
    return false;
  }
  const std::span<const std::byte> bytes = next.value()->bytes();
  const std::size_t copied = std::min(size, bytes.size());
  std::memcpy(object, bytes.data(), copied);
  std::memset(object + copied, 0, size - copied);  // copied <= size
  s.pending.reset();
  return true;
}

// The pointer types: the object check and the in-memory form are not part
// of this version, so such an object is refused, nothing written and the
// object still announced (it can be skipped).
bool read_pointer_type(reader& r, read_state& s, unsigned char* object, std::size_t size) noexcept {
  (void)r;
  (void)s;
  (void)object;
  (void)size;
  return false;
}

}  // namespace

bool is_pointer_type(std::uint32_t type) noexcept { return find_memory_layout(type) != nullptr; }

bool peek_object(reader& r, read_state& s, unsigned char* base) {
  if (s.pending) {
    return false;  // an object is announced already: a second peek fails
  }
  auto peeked = r.peek();
  if (!peeked || !peeked.value()) {
    return false;
  }
  const object_header& h = *peeked.value();
  std::memcpy(base + signature_at, &h.signature, sizeof h.signature);
  std::memcpy(base + header_size_at, &h.header_size, sizeof h.header_size);
  std::memcpy(base + header_version_at, &h.header_version, sizeof h.header_version);
  std::memcpy(base + object_size_at, &h.object_size, sizeof h.object_size);
  std::memcpy(base + type_at, &h.object_type_raw, sizeof h.object_type_raw);
  s.pending = h;
  return true;
}

std::optional<std::uint64_t> peek_timestamp(const read_state& s) noexcept {
  if (!s.pending) {
    return std::nullopt;
  }
  const object_header& h = *s.pending;
  // In this order (docs/format-notes.md §16): a header version other than
  // 1, 2 or 3 fails; an object shorter than 32 bytes holds no flags and
  // timestamp pair and fails (nothing past its size is read, and no value
  // is carried over from another object); otherwise the seek's key, the
  // product wrapping modulo 2^64.
  if (h.header_version < 1 || h.header_version > 3) {
    return std::nullopt;
  }
  if (h.object_size < seek_key_min_size) {
    return std::nullopt;
  }
  // The peek decoded the flags (+16) and the timestamp (+24) for these
  // header versions from the object's first 32 bytes.
  return seek_key(h.flags, h.timestamp);
}

bool skip_object(reader& r, read_state& s, const unsigned char* base) {
  if (s.pending && !names(*s.pending, base)) {
    return false;  // the object stays announced and the stream usable
  }
  // Consumed before the reader moves: a skip the reader could not finish
  // (an allocation failure part-way) is finished by its next call, so the
  // object must not stay announced.
  s.pending.reset();
  auto skipped = r.skip();
  return skipped && skipped.value();
}

bool read_object_secure(reader& r, read_state& s, unsigned char* object, std::size_t size) {
  // 1. The size, before any byte of the caller's buffer is read: a buffer
  //    declared smaller than a base header is never read past its size.
  if (size < base_header_size) {
    return false;
  }
  // 2. An announced object, named by the caller's header.
  if (!s.pending || !names(*s.pending, object)) {
    return false;
  }
  // 3. The pointer types.
  if (is_pointer_type(s.pending->object_type_raw)) {
    return read_pointer_type(r, s, object, size);
  }
  return read_as_stored(r, s, object, size);
}

}  // namespace blfx::detail::cabi
