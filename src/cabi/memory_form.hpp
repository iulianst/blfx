// The C interface's write conversion (internal; docs/format-notes.md §11,
// §18): from the in-memory form of a variable-length object, the C
// structure a caller of BLWriteObject passes, to its disk form.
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
// What is read of the caller's memory: each part's length member, first;
// then each part's pointer slot, only for a part whose length is not 0;
// the members that are not pointers or lengths (the header included); and
// each part, for its length, only after the checks below (wide text that
// is converted is read twice: counted and checked, then converted).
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
#ifndef BLFX_SRC_CABI_MEMORY_FORM_HPP
#define BLFX_SRC_CABI_MEMORY_FORM_HPP

#include "../types/layout.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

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
  bool static_size_12 = false;    // type 128: the header's +20 is written as 12 (format-notes §12.1)
};

// The layout of variable-length type `number`; null for every other type
// (fixed-size, opaque and CAN FD 64 types are written as the caller's bytes).
[[nodiscard]] const memory_layout* find_memory_layout(std::uint32_t number) noexcept;

// Writes into `out` the disk form of the structure at `object`, whose base
// header the caller has already checked (signature "LOBJ", type `layout`'s
// number; both written from those values, not from `object`), with wide
// text in `disk_width`-byte
// units (2 or 4). False, `out` unspecified, when the object is refused: a
// null pointer with a non-zero length; a size above 2^32 - 1 or above
// `max_object_size`; wide text holding a unit that cannot be converted to
// `disk_width` (an unpaired surrogate, a surrogate value, a value above
// 0x10FFFF), when its width differs from wchar_t's (equal widths copy the
// units as they are). std::bad_alloc propagates.
bool build_disk_form(const memory_layout& layout, const unsigned char* object, int disk_width,
                     std::uint64_t max_object_size, std::vector<std::byte>& out);

}  // namespace blfx::detail::cabi

#endif
