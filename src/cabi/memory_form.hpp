// The C interface's conversions between a variable-length object's disk
// form and its in-memory form, the C structure (internal;
// docs/format-notes.md §11, §18): to the disk form for BLWriteObject, and
// from it for BLReadObjectSecure.
//
// The structure holds pointers to its variable parts; a file holds none.
// In every converted type the members that are not pointers come first, at
// the same offsets in the 64-bit structure, the 32-bit one and the disk
// form (checked at compile time), so the disk form is that fixed prefix of
// the structure, the pointer slots, alignment gaps and tail padding of the
// 32-bit structure zero, then the parts back to back, each read from its
// pointer for its length member (format-notes §11). The object size is
// computed here; the structure's own size field is not used.
//
// Writing. What is read of the caller's memory: each part's length member,
// first; then each part's pointer slot, only for a part whose length is not
// 0; the members that are not pointers or lengths (the header included);
// and each part, for its length, only after the checks below (wide text
// that is converted is read twice: counted and checked, then converted).
// Nothing else: no pointer slot of an empty part, no alignment gap after
// the last such member, no tail padding. So the caller must own the
// structure up to its last member that is not a pointer, and up to the end
// of each pointer slot of a non-empty part (a structure variable does; so
// does a buffer of the object's disk size when every part is empty).
//
// The caller's memory is untrusted only as far as the interface allows: its
// pointers cannot be checked, so a length larger than the memory behind its
// pointer, or a structure shorter than the members above, is the caller's
// bug (as with the reference library). Everything that can be checked is
// checked before anything is allocated, and before any part byte is read: a
// null pointer with a non-zero length, and an object whose size, summed in
// 64 bits, would pass 2^32 - 1 bytes or the largest object blfx's reader
// takes. Converted wide text is the one part read before the size check
// ends: its lower bound (2 bytes a unit) is checked before it is read, its
// exact converted size after it is counted, a count that reads each part
// only within its length member.
//
// The signature and the type number are written as the caller checked
// them ("LOBJ", the layout's number), not read from the structure again.
//
// The disk form is planned first (every length and pointer read once, the
// size computed), then built in a span of exactly its size that the writer
// gives: the current container's payload, or the writer's fallback buffer,
// either of which may hold bytes of an earlier object or container. None of
// them reaches the file: the fixed part is zeroed, then its members written;
// the parts are written back to back over the rest of the object, every
// byte of it, and a conversion of wide text that writes fewer units than
// were counted (the caller changed the text between the two reads) refuses
// the object. A text changed in
// between is otherwise written as the conversion finds it, cut to the
// counted units: one made longer loses what passes them, and a unit made
// invalid is written as U+FFFD (the check for invalid units ran on the first
// read).
//
// Reading. The object's bytes come from a file and are untrusted. The
// object check (check_object) bounds every part by the object's size before
// anything is written or allocated, and returns the extents it validated;
// everything after it copies exactly those extents and treats any other
// bound as an internal invariant (a breach aborts the process: it is a bug
// in blfx, never a property of the file). The in-memory form is then laid
// out for the caller's buffer size (plan_memory_form): the parts whose
// pointer slot lies wholly within that size, and that are not empty, are
// copies in one block blfx allocates (fill_block); an empty part's slot
// names the shared empty-part sentinel; a slot the size cuts holds zeros.
// write_memory_form writes exactly that many bytes.
#ifndef BLFX_SRC_CABI_MEMORY_FORM_HPP
#define BLFX_SRC_CABI_MEMORY_FORM_HPP

#include "../types/layout.hpp"
#include "../types/wide.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace blfx {
class writer;
}  // namespace blfx

namespace blfx::detail::cabi {

// The most variable parts a converted type has.
inline constexpr std::size_t max_parts = 3;

// A variable-length type's structure as the conversion needs it.
struct memory_layout {
  std::uint32_t number = 0;
  std::span<const member_row> members;
  std::span<const variable_part_row> parts;          // in disk order
  std::uint32_t start = 0;                           // where the parts start on disk (the type row's fixed size)
  std::array<std::size_t, max_parts> length_rows{};  // per part, the index in `members` of its length member
  bool wide_text = false;         // type 118: parts are wchar_t text, lengths count units
  bool struct_length_30 = false;  // types 120 to 123: +32 is written as 30 (format-notes §12.2)
  // A version-3 type (128, 139, 140): the header's +20 is written as the
  // static part's size, the type row's fixed part less the 32-byte header
  // (12, 104, 112; format-notes §9, §12.1); 0 for every other type.
  std::uint16_t static_size = 0;
  std::uint32_t mem64_size = 0;   // the structure's size on 64-bit targets (the type row's)
  std::uint32_t mem32_size = 0;   // and on 32-bit Windows
  // The size field a read returns: the object's size on disk (types 71, 78,
  // 83, 92, 102, 120 to 123, 128, 139 and 140), else the structure's size plus the
  // parts' bytes in memory (format-notes §18).
  bool size_field_is_disk_size = false;
  // An empty part's pointer slot on a read: null (types 139 and 140, as the
  // 2026 reference library reads them), else the empty-part address
  // (format-notes §18).
  bool empty_part_null = false;
};

// The largest structure of a converted type, in bytes (checked at compile
// time against every entry).
inline constexpr std::size_t max_memory_size = 152;

// The layout of variable-length type `number`; null for every other type
// (fixed-size, opaque and CAN FD 64 types are written as the caller's bytes).
[[nodiscard]] const memory_layout* find_memory_layout(std::uint32_t number) noexcept;

// The conversion of wide text to its disk units: convert_into, or a
// stand-in a test passes. Like convert_into it writes only inside `out` and
// returns the units it wrote.
using convert_fn = std::uint64_t (*)(wide_units in, int to_width, std::span<std::byte> out) noexcept;

// Converts `units` into `dest`, which holds exactly the units planned for
// them, `disk_width` (2 or 4) bytes each. True when the conversion wrote
// that many units, so every byte of `dest`; false when it wrote another
// number (the text changed since it was counted), the bytes of `dest` past
// what it wrote then left as they were.
[[nodiscard]] bool place_converted(std::span<std::byte> dest, wide_units units, int disk_width,
                                   convert_fn convert = &convert_into) noexcept;

// One part of a disk form as planned from the caller's structure.
struct disk_part {
  const unsigned char* data = nullptr;  // read only for a length that is not 0
  std::uint32_t length = 0;             // the caller's length member (bytes, or wchar_t units)
  std::uint64_t disk_bytes = 0;         // the bytes it takes on disk
  std::uint64_t disk_length = 0;        // the length member written (bytes, or disk units)
};

// Writes `parts` back to back into `out` from offset `start`, each its
// disk_bytes: copied as they are, or (when `converting`) wchar_t text
// converted to `disk_width`-byte units through place_converted. Returns the
// offset past the last part, or empty when a conversion wrote another
// number of units than planned. A part that would end past `out` is an
// internal error (the caller sizes `out` from the same parts).
[[nodiscard]] std::optional<std::uint64_t> place_parts(std::span<const disk_part> parts, std::uint64_t start,
                                                       bool converting, int disk_width, std::span<std::byte> out,
                                                       convert_fn convert = &convert_into) noexcept;

// A disk form as planned from the caller's structure: its size, where its
// parts start, and each part's source and lengths, read once.
struct disk_plan {
  std::uint64_t size = 0;   // the object's size (its size field)
  std::uint64_t start = 0;  // the layout's start: where the parts start
  int disk_width = 2;       // wide text's bytes a unit on disk (2 or 4)
  bool converting = false;  // wide text converted from wchar_t's width
  std::array<disk_part, max_parts> parts{};
};

// Plans the disk form of the structure at `object`, whose base header the
// caller has already checked (signature "LOBJ", type `layout`'s number),
// with wide text in `disk_width`-byte units (2 or 4): reads each part's
// length member and the pointer slot of each part that is not empty, counts
// converted wide text, and computes the size. Empty when the object is
// refused: a null pointer with a non-zero length; a size above 2^32 - 1 or
// above `max_object_size`; a converted length too wide for its member; wide
// text holding a unit that cannot be converted to `disk_width` (an unpaired
// surrogate, a surrogate value, a value above 0x10FFFF), when its width
// differs from wchar_t's (equal widths copy the units as they are).
// Allocates nothing.
[[nodiscard]] std::optional<disk_plan> plan_disk_form(const memory_layout& layout, const unsigned char* object,
                                                      int disk_width, std::uint64_t max_object_size) noexcept;

// Writes the disk form `plan` describes into `out`, which must be exactly
// plan.size bytes (false otherwise, nothing written) and may hold any
// bytes: the fixed part zeroed, then its members that are not pointers or
// lengths read from `object`; "LOBJ", the layout's type number and the
// planned size, lengths and parts from the plan, never read again from
// `object`; the parts converted through `convert`. Every byte of `out` is
// written (checked: an internal error otherwise). False, `out` then not to
// be written, when a conversion writes another number of units than were
// counted (the caller changed the text in between; convert_into never
// writes more: a longer text is cut to them). Allocates nothing.
[[nodiscard]] bool fill_disk_form(const disk_plan& plan, const memory_layout& layout, const unsigned char* object,
                                  std::span<std::byte> out, convert_fn convert = &convert_into) noexcept;

// BLWriteObject for every type that is not converted (fixed-size, without a
// documented layout, unknown): `size` and `type` are the size field and the
// type as the caller's header was first read (checked: "LOBJ", a size of at
// least 16, not a log container). The writer copies exactly `size` bytes of
// `object`, once, into the span it builds the object in (the current
// container when it fits, else its fallback buffer); the writer's checks,
// the inner pad and the last object time then read only that copy, never the
// caller's memory again. A copy whose signature, size field or type differs
// from the first read's (the caller changed them in between) is refused
// (false, nothing written): a type changed to a converted one would put the
// caller's pointer values on disk. A change after the copy reaches nothing.
// `copy` is the test seam for that window (null: std::memcpy). False on any
// refused or failed write; std::bad_alloc from the fallback buffer's growth
// propagates (the writer is left as it was).
using copy_fn = void (*)(void* out, const void* in, std::size_t n) noexcept;
[[nodiscard]] bool write_given(blfx::writer& w, const unsigned char* object, std::uint32_t size,
                               std::uint32_t type, copy_fn copy = nullptr);

// ---------------------------------------------------------------------------
// Reading

// One variable part as the object check validated it.
struct part_extent {
  std::uint64_t offset = 0;  // where it starts, from the object's start
  std::uint64_t bytes = 0;   // its bytes on disk
  std::uint64_t units = 0;   // its length member: bytes, or (type 118) disk code units
};

// What the object check validated: each part's extent inside the object,
// and the wide text's disk width (type 118: 2 or 4; 1 otherwise).
struct checked_object {
  std::uint64_t object_size = 0;
  std::array<part_extent, max_parts> parts{};
  int width = 1;
};

// The first comparison of the object check, from the object's size alone:
// whether it holds its type's whole fixed part (the variable parts' start).
[[nodiscard]] bool holds_fixed_part(const memory_layout& layout, std::uint64_t object_size) noexcept;

// The object check of `object`, an object of `layout`'s type whose bytes
// (exactly its size) are given: empty when it holds less than its fixed
// part; when the start plus the sum of its length members, in 64 bits, is
// past its size; and for wide text when the bytes after the fixed part are
// not exactly 2 or 4 times the sum of its lengths (format-notes §14, §18).
// Length members are read inside the fixed part only. Reads nothing past
// the object; allocates nothing.
[[nodiscard]] std::optional<checked_object> check_object(const memory_layout& layout,
                                                         std::span<const std::byte> object) noexcept;

// The in-memory form of a checked object for a caller's buffer of `size`
// bytes.
struct memory_plan {
  std::array<std::uint64_t, max_parts> units{};      // each length member returned (converted units for wide text)
  std::array<std::uint64_t, max_parts> mem_bytes{};  // each part's bytes in memory
  std::array<bool, max_parts> slot_fits{};           // its pointer slot lies wholly within `size`
  std::array<bool, max_parts> in_block{};            // it is copied into the block
  std::array<std::uint64_t, max_parts> block_offset{};
  std::uint64_t block_size = 0;  // 0: no block
  std::uint32_t size_field = 0;  // the object-size field returned
};

// Lays out the in-memory form of the checked object `object` for a buffer
// of `size` bytes: every part counted (wide text converted to wchar_t,
// counted over every part, whether its slot fits or not); the parts that
// are not empty and whose slot fits placed in one block, the first at its
// start and each at the next multiple of 8 after the previous one; the
// size field computed in 64 bits. Allocates nothing.
[[nodiscard]] memory_plan plan_memory_form(const memory_layout& layout, const checked_object& checked,
                                           std::span<const std::byte> object, std::size_t size) noexcept;

// Copies (converting wide text) each part the plan puts in the block into
// `block`, which holds plan.block_size bytes and may come uninitialised:
// the alignment gap before each part is zeroed, so every byte of `block`
// is written. A part that starts before the previous one's end or ends
// past the block, or a last part that does not end the block, is an
// internal error.
void fill_block(const memory_layout& layout, const checked_object& checked, const memory_plan& plan,
                std::span<const std::byte> object, std::span<std::byte> block) noexcept;

// Writes exactly `size` bytes to `out`: the structure, truncated to `size`
// or followed by zeros up to it. The members that are not pointers at their
// memory offsets (the length members as the plan counted them, the size
// field the plan's), every gap zero; each pointer slot that lies wholly
// within `size` naming its part in `block`, or the empty-part sentinel for
// an empty part (null for a layout with empty_part_null); the bytes of a
// slot that `size` cuts zero.
void write_memory_form(const memory_layout& layout, const memory_plan& plan, std::span<const std::byte> object,
                       const std::byte* block, unsigned char* out, std::size_t size) noexcept;

// The address every empty part's pointer slot names: one static object,
// aligned to 8 bytes, so that it is a valid char*, uint8_t* and wchar_t*.
[[nodiscard]] const void* empty_part_sentinel() noexcept;

// Where part `part`'s pointer slot lies in the target's structure.
[[nodiscard]] std::uint32_t slot_offset(const memory_layout& layout, std::size_t part) noexcept;

// Whether part `part`'s pointer slot lies wholly within the first `size`
// bytes of the structure: the slots a read with that buffer size fills,
// and the only ones the free of that read looks at (format-notes §18).
[[nodiscard]] bool slot_within(const memory_layout& layout, std::size_t part, std::uint64_t size) noexcept;

}  // namespace blfx::detail::cabi

#endif
