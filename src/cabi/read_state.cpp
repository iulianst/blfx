// The C interface's read calls on a read handle (docs/format-notes.md §16,
// §18).
#include "read_state.hpp"

#include "../api/reader_access.hpp"
#include "../api/reader_whole.hpp"
#include "../internal_error.hpp"
#include "../types/seek_key.hpp"
#include "memory_form.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <utility>

namespace blfx::detail::cabi {

namespace {

// The base header (CAN_and_General §3.1.3): signature +0, header size +4,
// header version +6, object size +8, object type +12.
constexpr std::size_t signature_at = 0;
constexpr std::size_t type_at = 12;
// Flags and timestamp, in every header version that holds them (§3.1.4 to
// §3.1.6).
constexpr std::size_t flags_at = 16;
constexpr std::size_t timestamp_at = 24;
// announced_object begins as a base header is stored.
static_assert(offsetof(announced_object, signature) == signature_at &&
              offsetof(announced_object, header_size) == 4 && offsetof(announced_object, header_version) == 6 &&
              offsetof(announced_object, object_size) == 8 && offsetof(announced_object, object_type_raw) == type_at);

// Whether the caller's base header names the announced object: its
// signature and type number, the fields a peek wrote (docs/format-notes.md
// §18). Reads bytes 0..3 and 12..15 only; the caller's buffer holds 16.
bool names(const announced_object& pending, const unsigned char* base) noexcept {
  std::uint32_t signature = 0;
  std::uint32_t type = 0;
  std::memcpy(&signature, base + signature_at, sizeof signature);
  std::memcpy(&type, base + type_at, sizeof type);
  return signature == pending.signature && type == pending.object_type_raw;
}

// The types read as stored, verbatim: everything but the pointer types.
bool read_as_stored(reader& r, read_state& s, unsigned char* object, std::size_t size) {
  if (reader_access::read_whole(r, object, size)) {
    s.forget();
    return true;
  }
  auto next = reader_access::next_for_read(r);
  if (!next || !next.value()) {
    // The object announced could not be read (its bytes run into a damaged
    // container or past the end): the reader is at its end, so nothing is
    // announced any more. Nothing was written.
    s.forget();
    return false;
  }
  const std::span<const std::byte> bytes = next.value()->bytes();
  const std::size_t copied = std::min(size, bytes.size());
  std::memcpy(object, bytes.data(), copied);
  std::memset(object + copied, 0, size - copied);  // copied <= size
  s.forget();
  return true;
}

// Writes `bytes`, the announced object, to the caller's buffer in its
// in-memory form (docs/format-notes.md §18): the object check, then the form
// with its parts copied into a block the handle owns. False, nothing written
// and no block registered, when the check refuses it. The read record of
// `object` is made by the caller before this runs.
bool deliver(read_state& s, const memory_layout& layout, std::span<const std::byte> bytes, unsigned char* object,
             std::size_t size) {
  if (bytes.size() != s.pending->object_size) {
    internal_error("the reader gave another object than it announced");
  }
  const std::optional<checked_object> checked = check_object(layout, bytes);
  if (!checked) {
    return false;
  }
  const memory_plan plan = plan_memory_form(layout, *checked, bytes, size);

  // Everything that allocates, before the caller's buffer is touched: a
  // throw (std::bad_alloc) leaves this read without a block, every earlier
  // read's block held, and the object announced. The block's bytes are not
  // initialised: fill_block writes every one this read uses (checked there).
  std::byte* block_address = nullptr;
  if (plan.block_size != 0) {
    const auto block_size = static_cast<std::size_t>(plan.block_size);
    read_block block = s.blocks.take(block_size);
    block_address = block.bytes.get();
    fill_block(layout, *checked, plan, bytes, std::span<std::byte>(block_address, block_size));
    s.blocks.hold(block);
  }

  write_memory_form(layout, plan, bytes, block_address, object, size);
  return true;
}

// The pointer types.
bool read_pointer_type(reader& r, read_state& s, const memory_layout& layout, unsigned char* object,
                       std::size_t size) {
  if (!s.taken) {
    // The object check's first comparison needs only the header: an object
    // that does not hold its fixed part is refused before the reader moves.
    if (!holds_fixed_part(layout, s.pending->object_size)) {
      return false;
    }
    // An object whole in the payload is read where it lies, and passed over
    // once it is read: a throw leaves it the next one, still announced. One
    // the check refuses goes on below, which holds it.
    if (reader_access::use_whole(
            r, [&](std::span<const std::byte> bytes) { return deliver(s, layout, bytes, object, size); })) {
      s.forget();
      return true;
    }
    auto next = reader_access::next_for_read(r);
    if (!next || !next.value()) {
      s.forget();  // as for the types read as stored
      return false;
    }
    // Held until the object is read or skipped: a refusal below, or an
    // allocation failure, leaves it announced with these bytes.
    s.taken = *next.value();
  }
  if (!deliver(s, layout, s.taken->bytes(), object, size)) {
    return false;  // refused; the object stays announced, its bytes held
  }
  s.forget();
  return true;
}

}  // namespace

bool is_pointer_type(std::uint32_t type) noexcept { return find_memory_layout(type) != nullptr; }

bool peek_object(reader& r, read_state& s, unsigned char* base) {
  if (s.pending) {
    return false;  // an object is announced already: a second peek fails
  }
  std::array<std::byte, seek_key_min_size> first;
  std::uint32_t object_size = 0;
  if (reader_access::peek_whole(r, first.data(), first.size(), object_size)) {
    announced_object& a = s.pending.emplace();
    std::memcpy(static_cast<void*>(&a), first.data(), base_header_size);  // the base header's layout (asserted above)
    if (object_size >= seek_key_min_size) {
      std::memcpy(&a.flags, first.data() + flags_at, sizeof a.flags);
      std::memcpy(&a.timestamp, first.data() + timestamp_at, sizeof a.timestamp);
    }
    std::memcpy(base, first.data(), base_header_size);
    return true;
  }
  // Announced only when an object is found (the call fails otherwise).
  std::optional<object_header> header;
  auto peeked = reader_access::peek_for_read(r, header);
  if (!peeked || !peeked.value()) {
    return false;
  }
  const object_header& h = *header;
  const announced_object& a = s.pending.emplace(announced_object{
      h.signature, h.header_size, h.header_version, h.object_size, h.object_type_raw, h.flags, h.timestamp});
  std::memcpy(base, &a, base_header_size);
  return true;
}

std::optional<std::uint64_t> peek_timestamp(const read_state& s) noexcept {
  if (!s.pending) {
    return std::nullopt;
  }
  const announced_object& h = *s.pending;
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
  if (s.taken) {
    // A read took the object from the reader and did not finish: the
    // reader is past it and its padding already.
    s.forget();
    return true;
  }
  // Consumed before the reader moves: a skip the reader could not finish
  // (an allocation failure part-way) is finished by its next call, so the
  // object must not stay announced.
  s.forget();
  if (reader_access::skip_whole(r)) {
    return true;
  }
  auto skipped = reader_access::skip_for_read(r);
  return skipped && skipped.value();
}

bool read_object_secure(reader& r, read_state& s, unsigned char* object, std::size_t size) {
  // 0. The read record (docs/format-notes.md §18): every sized read, of
  //    any type and any size, records the buffer's address with `size`
  //    first, before any byte of the buffer is read, replacing any earlier
  //    record there, so that every way out of this call (a refused check,
  //    a reader error, an allocation failure, a success) leaves a later
  //    free reading only within `size`, and nothing at all below 16 bytes.
  //    A std::bad_alloc while recording fails the call.
  s.record(reinterpret_cast<std::uintptr_t>(object), size);
  const memory_layout* const layout = s.pending ? find_memory_layout(s.pending->object_type_raw) : nullptr;
  // 1. The size, before any byte of the caller's buffer is read: a buffer
  //    declared smaller than a base header is never read past its size.
  if (size < base_header_size) {
    return false;
  }
  // 2. An announced object, named by the caller's header.
  if (!s.pending || !names(*s.pending, object)) {
    return false;
  }
  // 3. The pointer types: the object check and the in-memory form.
  if (layout != nullptr) {
    return read_pointer_type(r, s, *layout, object, size);
  }
  return read_as_stored(r, s, object, size);
}

bool free_object(read_state& s, const unsigned char* object) noexcept {
  // The read record limits which slots may be read: a read with a small
  // buffer never leads the free past that buffer's size. The free keeps it,
  // so a second free of the same buffer is limited the same way (dropping
  // it would let that free read every slot, past a small buffer's end); a
  // later read into this address replaces it, the close drops it.
  const std::optional<std::size_t> limit = s.record_of(reinterpret_cast<std::uintptr_t>(object));
  const bool read_here = limit.has_value();
  if (limit && *limit < base_header_size) {
    // A refused read recorded a buffer smaller than a base header: not even
    // its type number lies within it, so nothing is read and nothing freed.
    return false;
  }
  std::uint32_t type = 0;
  std::memcpy(&type, object + type_at, sizeof type);
  const memory_layout* layout = find_memory_layout(type);
  if (layout == nullptr) {
    return true;  // nothing to release
  }
  bool released = false;
  for (std::size_t j = 0; j < layout->parts.size(); ++j) {
    if (limit && !slot_within(*layout, j, *limit)) {
      continue;
    }
    const void* part = nullptr;
    std::memcpy(&part, object + slot_offset(*layout, j), sizeof part);
    // Looked up, never dereferenced: a value blfx did not hand out (or no
    // longer holds) is ignored.
    if (part == empty_part_sentinel()) {
      released = true;
      continue;
    }
    // An empty part of a type whose read leaves it null (139, 140) counts as
    // the empty-part address does, for a buffer this handle read into.
    if (part == nullptr && layout->empty_part_null && read_here) {
      released = true;
      continue;
    }
    if (s.blocks.release(part)) {
      released = true;
    }
  }
  return released;
}

}  // namespace blfx::detail::cabi
