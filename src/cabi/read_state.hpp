// The C interface's read calls on a read handle (internal;
// docs/format-notes.md §16, §18): the object a peek announced, and the
// checks the peek, timestamp peek, skip and sized read make before they
// touch the caller's memory or the stream.
//
// A peek frames the next object and announces it: its header is kept
// (`pending`) until a read or a skip consumes it. A read of a type whose
// structure holds pointers takes the object's bytes from the reader before
// it checks them (`taken`); when the check refuses it, or an allocation
// fails after it, the object stays announced with its bytes held, and a
// repeated read or a skip uses those bytes without calling the reader.
// Every call that takes the caller's header compares only what a peek wrote there (the signature and
// the type number), and only after it knows the caller's buffer holds the
// 16 bytes of a base header. A call that fails one of its checks writes
// nothing and leaves the announced object as it was; it allocates nothing,
// except the sized read's read record (below), which every sized read
// makes before its checks, whatever the type and the size. A
// read or a skip that passed its checks and then fails inside the reader
// clears the announced object, except a read whose allocation failed
// (std::bad_alloc), which keeps it so that the read can be retried.
#ifndef BLFX_SRC_CABI_READ_STATE_HPP
#define BLFX_SRC_CABI_READ_STATE_HPP

#include <blfx/object_header.hpp>
#include <blfx/reader.hpp>

#include <blfx/object.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <unordered_map>

namespace blfx::detail::cabi {

// The announced object, as its first 32 bytes say: what the calls after the
// peek need of it.
struct announced_object {
  std::uint32_t signature = 0;       // +0
  std::uint16_t header_size = 0;     // +4
  std::uint16_t header_version = 0;  // +6
  std::uint32_t object_size = 0;     // +8
  std::uint32_t object_type_raw = 0;  // +12
  // +16 and +24, the same place in header versions 1, 2 and 3; 0 when the
  // object is shorter than 32 bytes. Used for those versions only
  // (peek_timestamp()).
  std::uint32_t flags = 0;
  std::uint64_t timestamp = 0;
};

// A read handle's state between calls. No timestamp is kept: a timestamp
// peek answers from the announced object's own header only.
struct read_state {
  // The object the last successful peek announced and no
  // read or skip has consumed yet; empty when none is announced.
  std::optional<announced_object> pending;
  // The announced object's bytes once a read of a pointer type has taken it
  // from the reader (the reader is then past it and its padding) and did not
  // finish: its object check refused it, or an allocation failed after the
  // reader gave it. Set only while `pending` is. Its bytes only are used, not
  // its header (reader_access::next_for_read gives an object of the stream
  // with no header decoded; the object's header is `pending`). The view is
  // valid until the reader's next read, skip or peek (its own next(), skip()
  // and peek(), or the C interface's reader_access::peek_for_read(),
  // next_for_read() and skip_for_read(), and the short ways before them,
  // peek_whole(), read_whole() and skip_whole()), seek_time() or rewind(), and until
  // the reader is destroyed: every call that calls one of those clears it
  // first (forget()), nothing calls the reader while it is set, and the close
  // clears it before it destroys the reader.
  std::optional<object_view> taken;
  // The blocks the reads handed out, keyed by their address (each block
  // holds the parts of one read); freed by a free whose structure names the
  // block's address in a slot it may read (free_object), or by the close
  // (before the reader goes).
  using block_map = std::unordered_map<std::uintptr_t, std::unique_ptr<std::byte[]>>;
  block_map blocks;
  // The entry of `blocks` the latest free took out, its block already freed
  // (it holds none: nothing a caller freed is ever handed out again); the
  // next read of a pointer type puts its own block in it and inserts it,
  // instead of allocating an entry. Empty when none is kept. Dropped by the
  // close with the blocks.
  block_map::node_type spare_block;
  // The read records: for each buffer address a sized read was given (of
  // any type and any size), the buffer size of the latest such read,
  // whether it succeeded, was refused or failed. A free of that address
  // keeps it (so a second free is limited by the same size); only a later
  // sized read into the same address replaces it, and the close drops it.
  // One record per distinct buffer address. A buffer only a peek wrote (no
  // sized read) has none: a free of it reads the type's full structure,
  // the caller's.
  //
  // Kept in two places, used only through record(), record_of() and
  // record_count(): the latest sized read's record (`recent_*`), and every
  // other address's (`other_records`). The latest one shadows any older
  // record of its address in the map, and moves into the map only when a
  // sized read into another address replaces it, so a loop that reads into
  // one buffer never hashes, neither in the read nor in the free.
  //
  // A read that found no memory for a record fails, and its own record is
  // kept apart (`unplaced_*`) until a sized read into its address makes it
  // anew. There is room for one: when a second address needs it, the first
  // one's size is not known any more, and from then on an address without a
  // record counts as one recorded with size 0, so that a free of it reads
  // nothing (`record_lost`, until the close).
  std::unordered_map<std::uintptr_t, std::size_t> other_records;
  std::uintptr_t recent_key = 0;
  std::size_t recent_size = 0;
  bool has_recent = false;
  // Never the latest record's address, nor one in the map.
  std::uintptr_t unplaced_key = 0;
  std::size_t unplaced_size = 0;
  bool has_unplaced = false;
  bool record_lost = false;

  // Records `size` for the buffer at `key` (a sized read), replacing any
  // record of that address. Moving the latest record of another address into
  // the map may throw std::bad_alloc; no free reads past `size` then either:
  // an older record of `key` holds `size` by then, and without one it is kept
  // apart. Every other record stays as it was, except one already kept apart.
  void record(std::uintptr_t key, std::size_t size) {
    if (has_recent && recent_key != key) {
      const auto older = other_records.find(key);
      const bool replaced = older != other_records.end();
      if (replaced) {
        older->second = size;
      }
      try {
        other_records.insert_or_assign(recent_key, recent_size);
      } catch (...) {
        if (!replaced) {
          record_lost = record_lost || (has_unplaced && unplaced_key != key);
          unplaced_key = key;
          unplaced_size = size;
          has_unplaced = true;
        }
        throw;
      }
      if (has_unplaced && unplaced_key == key) {
        has_unplaced = false;
      }
    }
    recent_key = key;
    recent_size = size;
    has_recent = true;
  }
  // The size the latest sized read into `key` was given; empty when none
  // was made. 0 when one may have been made whose record was lost.
  [[nodiscard]] std::optional<std::size_t> record_of(std::uintptr_t key) const noexcept {
    if (has_recent && recent_key == key) {
      return recent_size;
    }
    if (const auto found = other_records.find(key); found != other_records.end()) {
      return found->second;
    }
    if (has_unplaced && unplaced_key == key) {
      return unplaced_size;
    }
    return record_lost ? std::optional<std::size_t>{0} : std::nullopt;
  }
  // How many distinct addresses hold a record.
  [[nodiscard]] std::size_t record_count() const noexcept {
    const bool shadowed = has_recent && other_records.find(recent_key) != other_records.end();
    return other_records.size() + (has_recent && !shadowed ? 1 : 0) + (has_unplaced ? 1 : 0);
  }

  // Nothing announced any more.
  void forget() noexcept {
    pending.reset();
    taken.reset();
  }
};

// The base header's size: the bytes a peek writes and the smallest buffer a
// sized read takes.
inline constexpr std::size_t base_header_size = 16;

// True for a type whose C structure holds at least one pointer member (its
// variable parts): the types the conversions rebuild (memory_form.hpp), 6
// to 9, 32, 33, 65, 69, 71, 72, 76 to 81, 83 to 85, 92, 93, 96, 97, 102 and
// 118 to 123 and 128 (docs/format-notes.md §11, §18).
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
// so a skip that then fails in the reader leaves nothing announced. An
// announced object whose bytes a read has taken (read_state::taken) is
// passed over without calling the reader, which is past it already. After
// an error the strict reader is at its end and the next peek fails; after
// an allocation failure (std::bad_alloc, thrown to the caller) the reader's
// next call finishes the interrupted skip, and the next peek names the
// object after the one skipped.
bool skip_object(reader& r, read_state& s, const unsigned char* base);

// BLReadObjectSecure. First the read record: whatever the type and the
// size, `object`'s address is recorded with `size`
// (read_state::record()), replacing any earlier record there, whatever
// the call's outcome; a std::bad_alloc while recording is thrown
// to the caller (the call fails). Then its checks in this order, each
// failure writing no byte of `object`, allocating nothing more and leaving
// the announced object as it was: `size` at least 16 (before `object` is
// read at all); an announced
// object that `object`'s header names; then, for a type whose structure
// holds pointers, the object check (memory_form.hpp), whose first
// comparison (the fixed part) is made from the header before the reader is
// called. A pointer type is written in its in-memory form, its non-empty
// parts whose pointer slots lie within `size` copied into one block the
// handle registers (read_state::blocks). Every other type is copied as
// stored: min(size, its size) bytes, then zeros up to `size`. Nothing at or
// past `size` is written. True when the object was read (it is then
// consumed and the stream moves past it and its padding). When the checks
// passed but the reader cannot give the object's bytes (an error; the
// strict reader is then at its end), nothing is written and nothing stays
// announced; when an allocation fails (std::bad_alloc, thrown to the
// caller), nothing is written, nothing allocated stays but the read
// record, and the object stays announced, so that a retry reads it.
bool read_object_secure(reader& r, read_state& s, unsigned char* object, std::size_t size);

// BLFreeObject (docs/format-notes.md §18). When a read recorded at
// `object`'s address was given fewer than 16 bytes, reads nothing and
// returns false. Otherwise reads the type number at +12 of `object` (whose
// 16 header bytes the caller owns: a recorded read was given at least 16)
// and, for a type whose structure holds pointers, the pointer slots of that
// type at the target's offsets: when a read was recorded at `object`'s
// address, only the slots that lay wholly within that read's size; otherwise
// (a buffer only a peek wrote, or the caller's own) every slot (the caller's
// structure is the type's). Each slot value is only looked up, never
// dereferenced: a registered block is freed and unregistered (its entry,
// emptied, kept as read_state::spare_block, replacing any kept before), the
// empty-part sentinel counts as released, any other value is ignored. The
// read record of `object`'s address is kept, so a repeated free reads within
// the same size (a later read into that address replaces it; the close drops
// it). True for a type without pointers, or when at least one slot named a
// registered block or the sentinel, or was a null empty part of a type with
// empty_part_null (139, 140) in a buffer recorded as read here: true means
// nothing is outstanding for this buffer. Never writes `object`, never calls
// the reader, allocates nothing.
bool free_object(read_state& s, const unsigned char* object) noexcept;

}  // namespace blfx::detail::cabi

#endif
