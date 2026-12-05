// The C interface's read calls on a read handle (internal;
// docs/format-notes.md §16, §18): the object a peek announced, and the
// checks the peek, timestamp peek, skip and sized read make before they
// touch the caller's memory or the stream.
//
// A peek frames the next object and announces it: its header is kept
// (`pending`) until a read or a skip consumes it. Every call that takes the
// caller's header compares only what a peek wrote there (the signature and
// the type number), and only after it knows the caller's buffer holds the
// 16 bytes of a base header. A call that fails one of its checks writes
// nothing, allocates nothing and leaves the announced object as it was. A
// read or a skip that passed its checks and then fails inside the reader
// clears the announced object, except a read whose allocation failed
// (std::bad_alloc), which keeps it so that the read can be retried.
#ifndef BLFX_SRC_CABI_READ_STATE_HPP
#define BLFX_SRC_CABI_READ_STATE_HPP

#include <blfx/object_header.hpp>
#include <blfx/reader.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>

namespace blfx::detail::cabi {

// A read handle's state between calls. No timestamp is kept: a timestamp
// peek answers from the announced object's own header only.
struct read_state {
  // The header of the object the last successful peek announced and no
  // read or skip has consumed yet; empty when none is announced.
  std::optional<object_header> pending;
};

// The base header's size: the bytes a peek writes and the smallest buffer a
// sized read takes.
inline constexpr std::size_t base_header_size = 16;

// True for a type whose C structure holds at least one pointer member (its
// variable parts): the types the write conversion rebuilds
// (memory_form.hpp), 6 to 9, 32, 33, 65, 69, 71, 72, 76 to 81, 83 to 85, 92,
// 93, 96, 97, 102 and 118 to 123 and 128 (docs/format-notes.md §11, §18).
[[nodiscard]] bool is_pointer_type(std::uint32_t type) noexcept;

// BLPeekObject: fails when an object is announced already, at the end and
// on a reader error; otherwise frames the next object (never a tail object
// of a closed file), writes its 16-byte base header to `base` (and nothing
// else there) and announces it.
bool peek_object(reader& r, read_state& s, unsigned char* base);

// BLPeekTimestamp: the announced object's seek key (types/seek_key.hpp),
// the value the seek compares it by. Empty when nothing is announced, when
// its header version is not 1, 2 or 3, and when it is shorter than 32
// bytes (it holds no timestamp). Changes nothing; reads only the announced
// header.
[[nodiscard]] std::optional<std::uint64_t> peek_timestamp(const read_state& s) noexcept;

// BLSkipObject. With an object announced, `base` must name it (signature
// and type number) or the call fails and the object stays announced.
// Without one, the next object is framed and skipped, and `base` is
// neither read nor written. True when an object was passed over. Once the
// check passed, the announced object is cleared before the reader moves,
// so a skip that then fails in the reader leaves nothing announced. After
// an error the strict reader is at its end and the next peek fails; after
// an allocation failure (std::bad_alloc, thrown to the caller) the reader's
// next call finishes the interrupted skip, and the next peek names the
// object after the one skipped.
bool skip_object(reader& r, read_state& s, const unsigned char* base);

// BLReadObjectSecure, its checks in this order, each failure writing no
// byte of `object` and leaving the announced object as it was: `size` at
// least 16 (before `object` is read at all); an announced object that
// `object`'s header names; then, for a type whose structure holds
// pointers, the object check and the in-memory form, which this version
// does not have yet: such an object is refused. Every other type is copied
// as stored: min(size, its size) bytes, then zeros up to `size`; nothing
// at or past `size` is written. True when the object was read (it is then
// consumed and the stream moves past it and its padding). When the checks
// passed but the reader cannot give the object's bytes (an error; the
// strict reader is then at its end), nothing is written and nothing stays
// announced; when an allocation fails inside the reader (std::bad_alloc,
// thrown to the caller), nothing is written and the object stays
// announced, so that a retry reads it.
bool read_object_secure(reader& r, read_state& s, unsigned char* object, std::size_t size);

}  // namespace blfx::detail::cabi

#endif
