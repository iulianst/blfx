// Writing objects into the container stream, and counting them (internal).
//
// Each object is placed in the stream as its own bytes followed by the inner
// pad of its type (docs/format-notes.md §7). The object count (0x20) and the
// last-object time (0x38) of the file header are kept twice: over every
// object placed, and over the objects whose last byte lies in a container
// already written whole, which is what a file cut back to its last whole
// container holds (format-notes §8).
//
// Beside the count, it keeps the seek index the closing tail holds
// (seek_index_writer.hpp): every object counted is counted there too, and
// a due object's place is sampled before any of its bytes is placed, so
// that an object crossing a container's end gets the container of its
// first byte. It also keeps a full-ended mark: set when an object or its
// pad fills a container exactly, which is then written at once, with that
// container's offset; cleared by the next object and by a container ended
// for a flush. While it is set, the next object's first byte follows a
// full container, and its place is (that container, 131072), as the
// reference library writes it (format-notes §15).
//
// It also keeps the metadata document list the closing tail holds: the
// place of each document's first chunk, in the order written. A chunk is
// counted and is a last object like any object, but is not counted in the
// seek index's ordinal (seek_index_writer.hpp).
#ifndef BLFX_SRC_FORMAT_OBJECT_WRITER_HPP
#define BLFX_SRC_FORMAT_OBJECT_WRITER_HPP

#include "container_writer.hpp"
#include "inner_padding.hpp"
#include "last_object_time.hpp"
#include "seek_index_writer.hpp"
#include "../internal_error.hpp"

#include <blfx/endian.hpp>
#include <blfx/error.hpp>
#include <blfx/io.hpp>
#include <blfx/options.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace blfx::detail {

// Objects counted for the header: how many, and the last one's 0x38 input.
struct object_tally {
  std::uint64_t count = 0;
  last_object_input last;
};

// The object count as the header's 32-bit field holds it: saturated at
// 2^32 - 1, never wrapped.
[[nodiscard]] std::uint32_t header_object_count(std::uint64_t count) noexcept;

// The largest object blfx writes: the reader's default object cap, so that
// blfx's own reader, with its default options, reads every file blfx
// writes (format-notes §8).
inline constexpr std::size_t max_written_object = reader_options{}.max_object_size;

// Whether blfx writes an object, the first rule it breaks, in this order:
// larger than max_written_object (errc::invalid_argument); shorter than 16
// bytes; a signature other than "LOBJ"; a size field below 16; a size field
// other than the bytes given; type 10 (a log container) while container
// objects are not allowed; an object of 32 bytes or more whose time offset
// reaches 2^63 ns (each errc::invalid_object). Every other object is written
// as it is, header size and version included (format-notes §8).
//
// The time offset is the one the header's last-object time takes (format-
// notes §3 step 2; the unit bits of CAN_and_General §3.1.4): with bit 0 of
// the flags set, the raw timestamp x 10000 ns, judged exactly (a product
// that would wrap modulo 2^64 is still refused); else with bit 1 set, the
// raw value in ns; with neither bit there is no offset and nothing is
// refused. An object shorter than 32 bytes carries no timestamp and is not
// looked at. The header version is not looked at.
// As wide as the size field beside it in object_verdict, so that copying a
// verdict copies no padding (MSVC does that in pieces that stall).
enum class object_class : std::uint32_t {
  ok,
  too_large,
  too_small,
  no_lobj,
  size_below_16,
  size_mismatch,
  container,
  time_offset
};

// An object's class and the size field it was classified with (0 when the
// object is too large or too small to be read).
struct object_verdict {
  object_class kind;
  std::uint32_t size_field;
};

// Inlined into every write that checks or places an object (the compilers
// otherwise keep these out of line there, a call each on every write).
#if defined(__GNUC__) || defined(__clang__)
#define BLFX_OBJECT_WRITE_INLINE [[gnu::always_inline]] inline
#elif defined(_MSC_VER)
#define BLFX_OBJECT_WRITE_INLINE __forceinline
#else
#define BLFX_OBJECT_WRITE_INLINE inline
#endif

// Whether a time offset reaches 2^63 ns in either unit, with no product past
// 64 bits: raw x 10000 reaches 2^63 exactly when raw > (2^63 - 1) / 10000 =
// 922337203685477.
[[nodiscard]] BLFX_OBJECT_WRITE_INLINE bool time_offset_refused(std::uint32_t flags, std::uint64_t raw) noexcept {
  constexpr std::uint64_t two_63 = std::uint64_t{1} << 63;
  constexpr std::uint64_t most_ten_us = (two_63 - 1) / 10000;
  return (flags & 1u) != 0 ? raw > most_ten_us : ((flags & 2u) != 0 && raw >= two_63);
}

// The object's rules for bytes of any size: each header field it needs is read
// once, so the error built from the verdict (object_error) describes the
// bytes that were classified, never a second read of them. Inline, so a
// write that succeeds makes no result for the check.
[[nodiscard]] BLFX_OBJECT_WRITE_INLINE object_verdict classify_object(std::span<const std::byte> object,
                                                                      bool allow_container_objects) noexcept {
  if (object.size() > max_written_object) {
    return {object_class::too_large, 0};
  }
  if (object.size() < 16) {
    return {object_class::too_small, 0};
  }
  // Every offset read lies inside the 16 bytes (32 for the last two reads)
  // the object is known to hold by then.
  const auto le32 = [&](std::size_t at) { return load_le<std::uint32_t>(object, at).value_or(0); };
  const std::uint32_t signature = le32(0);
  const std::uint32_t size = le32(8);
  const std::uint32_t type = le32(12);
  if (signature != 0x4A424F4Cu) {  // "LOBJ" read little-endian
    return {object_class::no_lobj, size};
  }
  if (size < 16) {
    return {object_class::size_below_16, size};
  }
  if (std::uint64_t{size} != std::uint64_t{object.size()}) {
    return {object_class::size_mismatch, size};
  }
  if (type == 10 && !allow_container_objects) {
    return {object_class::container, size};
  }
  if (size >= 32) {  // the flags at +16, the timestamp at +24 (CAN_and_General §3.1.4)
    const std::uint32_t flags = le32(16);
    const std::uint64_t raw = load_le<std::uint64_t>(object, 24).value_or(0);
    if (time_offset_refused(flags, raw)) {
      return {object_class::time_offset, size};
    }
  }
  return {object_class::ok, size};
}

// Every header field a write uses of an object of 32 bytes or more, read in
// one go, so that the rules, the inner pad and the last-object record of a
// write all see the same values.
struct object_head {
  std::uint32_t signature;
  std::uint32_t size;
  std::uint32_t type;
  std::uint32_t flags;
  std::uint64_t timestamp;
};

// Reads the 32 bytes at `at`, which the caller has checked are there.
[[nodiscard]] BLFX_OBJECT_WRITE_INLINE object_head read_object_head(const std::byte* at) noexcept {
  // A span of constant size: no load can fail, and each one's check is
  // decided at compile time.
  const std::span<const std::byte> head{at, static_cast<std::size_t>(timed_object_min_size)};
  return object_head{load_le<std::uint32_t>(head, 0).value_or(0), load_le<std::uint32_t>(head, 8).value_or(0),
                     load_le<std::uint32_t>(head, 12).value_or(0), load_le<std::uint32_t>(head, 16).value_or(0),
                     load_le<std::uint64_t>(head, 24).value_or(0)};
}

// classify_object()'s answer object_class::ok, from the head of an object
// of `object_size` bytes, 32 to max_written_object of them: a size field
// equal to those is at least 16 too.
[[nodiscard]] BLFX_OBJECT_WRITE_INLINE bool head_is_writable(const object_head& head, std::uint32_t object_size,
                                                             bool allow_container_objects) noexcept {
  return head.signature == 0x4A424F4Cu && head.size == object_size && (head.type != 10 || allow_container_objects) &&
         !time_offset_refused(head.flags, head.timestamp);
}

// The result for a verdict on an object of `object_size` bytes: success for
// object_class::ok, else the rule's error.
[[nodiscard]] result<void> object_error(std::size_t object_size, object_verdict verdict);

// classify_object(), then object_error().
[[nodiscard]] result<void> check_object(std::span<const std::byte> object, bool allow_container_objects);

class object_writer {
public:
  // See container_writer::make.
  static result<object_writer> make(std::uint64_t first_offset);

  // Places a checked object and its inner pad. Full containers are written
  // on the way, and a container the object (or its pad) fills is written
  // before the call returns, each at `level`, the level in force now
  // (container_writer::put). On an error, or a throw from the sink, the
  // containers written before it stay written and the objects that end in
  // them counted; nothing after good_end() counts.
  //
  // The object's bytes are read during the put and its header right after
  // it, before the pad's put, so they must stay as they are across every
  // sink call the put makes. That holds for bytes this writer's owner keeps
  // out of any sink's reach (the container's payload, a buffer it built the
  // object in) and for an object that fits room(), whose put calls no sink.
  result<void> write_owned(byte_sink& sink, std::span<const std::byte> object, int level);
  // write_owned() for an object larger than room() whose bytes may lie
  // anywhere, even in memory the sink changes or frees when it is written
  // to (a memory_sink's own bytes): every byte and header field of the
  // object is read before the sink is first called. The part past room() is
  // copied first into the buffer reserve_copy() has grown (a blfx bug
  // otherwise: the process aborts), and placed from there.
  result<void> write_copied(byte_sink& sink, std::span<const std::byte> object, int level);
  // Before write_copied() of an object of `n` bytes: grows the buffer it
  // copies into to `n` bytes when it is smaller, so that write_copied()
  // allocates nothing. The buffer is kept, so this allocates only for an
  // object larger than every one copied before it. std::bad_alloc
  // propagates, changing nothing.
  void reserve_copy(std::size_t n) {
    if (tail_.size() < n) {
      grow_tail(n);
    }
  }
  // Copies `bytes` into the buffer reserve_copy() has grown (at least
  // bytes.size(): a blfx bug otherwise, the process aborts) and returns the
  // copy, valid until the next write_copied(), keep_copy() or a
  // reserve_copy() that grows the buffer (grow_tail()). A metadata
  // document is read from there when it does not fit the room left, so that
  // no byte of it is read after the sink was first called.
  [[nodiscard]] std::span<const std::byte> keep_copy(std::span<const std::byte> bytes);

  // A metadata document's chunk (a checked type-65 object of 32 bytes or
  // more, in memory this writer's owner keeps out of any sink's reach),
  // placed as write_owned() places an object, counted in the header's
  // object count and as its last object, its flags and timestamp the tail
  // objects' headers' (seek_index_writer.hpp), but not counted in the seek
  // index. `place` gets the place of its first byte, sampled before it is
  // placed: after a container filled exactly (the full-ended mark), that
  // container's offset and 131072. Errors and throws as for write_owned().
  result<void> write_metadata_chunk(byte_sink& sink, std::span<const std::byte> chunk, int level,
                                    object_place& place);
  // Whether one more metadata document keeps the closing tail within what
  // blfx's reader accepts with its default options (tail_cost()).
  [[nodiscard]] bool document_fits_tail() const noexcept {
    return tail_cost(static_cast<std::uint64_t>(documents_.size()) + 1) <= max_tail_cost;
  }
  // Makes room in the document list for one more entry, so that
  // add_document() allocates nothing: when it is full, its capacity
  // doubles (16 at first). std::bad_alloc propagates, changing nothing.
  void reserve_document();
  // Appends a document's place to the list. Its room must have been made
  // by reserve_document() (a blfx bug otherwise: the process aborts).
  void add_document(const object_place& place) noexcept;
  [[nodiscard]] std::span<const object_place> documents() const noexcept { return documents_; }
  // Test hook: appends `n` copies of the last document's entry (nothing
  // with no document), so that the tail cap can be reached without writing
  // that many documents. std::bad_alloc propagates.
  void append_documents_for_testing(std::size_t n);

  // The payload bytes the current container can still take.
  [[nodiscard]] std::size_t room() const noexcept { return containers_.room(); }
  // Where those bytes start: the next object's first byte goes there.
  [[nodiscard]] std::byte* room_at() const noexcept { return containers_.room_at(); }
  // Writes the current container at `level` when it holds any byte.
  // When it holds none: nothing without `even_if_empty`; with it, an empty
  // container at `level` (container_writer::end_container), except right
  // after an object or pad filled a container exactly (the full-ended
  // mark): that full container, already written, stands for it, so nothing
  // is written (format-notes §8). Every call with `even_if_empty` clears
  // the mark.
  result<void> end_container(byte_sink& sink, int level, bool even_if_empty);

  // The closing tail region (seek_index_writer.hpp): its objects placed
  // from the current container's start (nothing may be held: a blfx bug
  // otherwise, the process aborts), cut into containers of 131072 payload
  // bytes as the data is (many documents make it several), then the
  // region's last container written, each container at `level`. Nothing is counted, indexed or
  // settled, and nothing is allocated. Errors and throws as for
  // end_container (the containers written before stay written).
  result<void> write_tail_region(byte_sink& sink, int level);
  // The final region (format-notes §15): the bytes `fill(put)` gives
  // `put(std::span<const std::byte>)`, in order, placed from the current
  // container's start (nothing may be held: a blfx bug otherwise, the
  // process aborts), cut into containers of 131072 payload bytes as the
  // data is, then the region's last container written, each at `level`.
  // With no byte placed that is one empty container; bytes filling k
  // containers exactly make k containers and no empty one after them.
  // `fill` returns the first error `put` returns (or its own); a throw
  // propagates. Nothing is counted, indexed or settled, and nothing is
  // allocated here. Errors and throws as for end_container (the containers
  // written before stay written).
  template <class Fill>
  result<void> write_final_region(byte_sink& sink, int level, Fill&& fill) {
    if (containers_.held() != 0) {
      internal_error("the final region was started with bytes held");
    }
    full_ended_ = false;
    auto r = fill([this, &sink, level](std::span<const std::byte> piece) -> result<void> {
      return containers_.put(sink, piece, level);
    });
    if (!r) {
      return r;
    }
    return containers_.end_container(sink, level, true);
  }

  // The seek index kept so far.
  [[nodiscard]] const index_builder& index() const noexcept { return index_; }

  // Room for an object of `n` bytes built in place in the current container
  // (container_writer::slot): empty when it does not fit there.
  [[nodiscard]] payload_slot slot(std::size_t n) const noexcept { return containers_.slot(n); }
  // Places the checked object built in `slot` (nothing placed since it was
  // taken; container_writer::commit aborts otherwise), then does what
  // write_owned() does after copying an object: counts it, places its inner pad
  // (written as zeros, never assumed zero: the payload past the object may
  // hold an earlier container's or a refused build's bytes) and writes a
  // container the object or
  // its pad fills. Errors and throws as for write_owned().
  result<void> commit_slot(byte_sink& sink, const payload_slot& slot, int level);

  // The check and commit_slot() for the object nearly every write places:
  // built in `slot`, 32 bytes or more, writable (classify_object()), and
  // leaving the container room for at least one more byte after it and its
  // pad. Placing it calls no sink and cannot fail or throw, so the caller
  // needs neither a result nor a guard for it. The header is read once, and
  // every decision is made from that one reading. Returns false, changing
  // nothing, for any other object (classify_object() and commit_slot() then
  // refuse or place it).
  [[nodiscard]] BLFX_OBJECT_WRITE_INLINE bool commit_in_room(const payload_slot& slot,
                                                             bool allow_container_objects) noexcept {
    static_assert(container_payload_size <= max_written_object, "an object in a container is never above the cap");
    if (slot.size < timed_object_min_size) {
      return false;
    }
    const object_head head = read_object_head(slot.data);
    if (!head_is_writable(head, slot.size, allow_container_objects)) {
      return false;
    }
    const std::uint32_t pad = inner_pad(head.type, slot.size);  // 0 to 3
    if (std::size_t{slot.size} + pad >= containers_.room()) {
      return false;
    }
    // Recorded before it is placed: a due object's place is sampled there.
    index_.record_timed(head.flags, head.timestamp, [this]() noexcept { return next_place(); });
    full_ended_ = false;
    containers_.commit(slot);
    pending_.count += 1;
    pending_.last = last_object{slot.size, head.flags, head.timestamp};
    pending_end_ = containers_.stream_placed();
    if (pad != 0) {
      containers_.put_zeros(pad);
    }
    return true;
  }
  // The same for an object that lies elsewhere, not checked yet: copied into
  // the container first, and the copy checked. Its bytes may lie anywhere: no
  // sink is called. False, with nothing placed, leaves what was copied past
  // held(), where the next object is built over it.
  [[nodiscard]] BLFX_OBJECT_WRITE_INLINE bool write_in_room(std::span<const std::byte> object,
                                                            bool allow_container_objects) noexcept {
    const payload_slot place = containers_.slot(object.size());
    if (place.size < timed_object_min_size) {  // 0 when it does not fit
      return false;
    }
    std::memcpy(place.data, object.data(), object.size());  // the slot is object.size() bytes
    return commit_in_room(place, allow_container_objects);
  }

  // The objects whose last byte lies before good_end().
  [[nodiscard]] const object_tally& committed() const noexcept { return committed_; }
  // Every object placed.
  [[nodiscard]] object_tally placed() const noexcept;

  [[nodiscard]] std::uint64_t good_end() const noexcept { return containers_.good_end(); }
  // container_writer::attempted_end().
  [[nodiscard]] std::uint64_t attempted_end() const noexcept { return containers_.attempted_end(); }
  [[nodiscard]] std::size_t held() const noexcept { return containers_.held(); }
  // 32 plus the uncompressed payload length, summed over the containers
  // written whole (format-notes §2).
  [[nodiscard]] std::uint64_t containers_size() const noexcept { return containers_.containers_size(); }

  // Test hook: counts `n` more objects as written whole (committed), as if
  // they lay before good_end(); the header's object count is checked with it
  // past 2^32 without writing that many objects.
  void count_more_for_testing(std::uint64_t n) noexcept { committed_.count += n; }

private:
  // Not noexcept: tail_ is made here, and a debug standard library (MSVC's)
  // allocates for an empty vector.
  object_writer(container_writer containers, index_builder index);
  // container_writer::put or end_container, settling on every way out: a
  // container written before a later one in the same call failed or threw
  // commits the objects that end in it.
  result<void> put_settled(byte_sink& sink, std::span<const std::byte> bytes, int level);
  // Moves the pending objects to the committed ones once a container
  // holding the last byte of the last of them has been written.
  void settle() noexcept;
  // The rest of a write once the object's bytes are placed: counts the
  // object (its size, type and 0x38 input read before), places its pad and
  // writes a container the object or its pad fills. Defined (forced
  // inline) in object_writer.cpp, the only file that calls it.
  inline result<void> place_rest(byte_sink& sink, std::uint32_t size, std::uint32_t type, const last_object& last,
                          int level, const object_place& place);
  // Writes the current container at `level` when it holds any byte,
  // settling on every way out as put_settled() does.
  result<void> end_settled(byte_sink& sink, int level);
  // A container the object or its pad filled exactly: written now, at
  // `level`, and the full-ended mark set with its offset when the write
  // succeeds.
  result<void> end_full(byte_sink& sink, int level);
  // The place of the next object's first byte.
  [[nodiscard]] object_place next_place() const noexcept {
    return full_ended_ ? object_place{full_ended_at_, static_cast<std::uint32_t>(container_payload_size)}
                       : object_place{containers_.good_end(), static_cast<std::uint32_t>(containers_.held())};
  }
  // Before an object is placed: its place when it is due (else a place
  // never read), and the full-ended mark cleared.
  [[nodiscard]] object_place take_place() noexcept {
    const object_place place = index_.due() ? next_place() : object_place{};
    full_ended_ = false;
    return place;
  }
  void grow_tail(std::size_t n);

  container_writer containers_;
  object_tally committed_;
  object_tally pending_;  // placed, last byte not yet in a container written whole
  std::uint64_t pending_end_ = 0;  // stream offset just past the last pending object's last byte
  index_builder index_;
  bool full_ended_ = false;          // the full-ended mark (see the class comment)
  std::uint64_t full_ended_at_ = 0;  // the full container's file offset while it is set
  // write_copied()'s copy of the part of an object past room(), and
  // keep_copy()'s copy of a metadata document.
  std::vector<std::byte> tail_;
  // The metadata documents' places, in the order written.
  std::vector<object_place> documents_;
};

#undef BLFX_OBJECT_WRITE_INLINE

}  // namespace blfx::detail

#endif
