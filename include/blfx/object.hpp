/// @file
/// Objects read from a BLF file: a non-owning view and an owning copy.
///
/// An object_view from blfx::reader::next() points into the reader's own
/// buffers. It, and every span taken from it, is valid only until the next
/// call of next(), skip(), peek(), seek_time() or rewind() on that reader,
/// or the reader's move or destruction: any of these may reuse or free the
/// bytes it points at. To keep an object longer, copy it: blfx::object owned{view}.
///
/// Builds configured with BLFX_DEBUG_VIEWS (blfx/config.hpp; on by default
/// with sanitizers) check every accessor of a view from a reader against the
/// reader's generation and abort with "blfx: stale object_view" on a view
/// used after it was invalidated; they also give every object handed out its
/// own allocation, freed at the next invalidating call, so that a stale span
/// is a use after free a sanitizer reports. The view's layout is the same in
/// every build.
///
/// object_view::from_bytes() makes a view of an object a caller built, to
/// write it (blfx/writer.hpp).
#ifndef BLFX_OBJECT_HPP
#define BLFX_OBJECT_HPP

#include <blfx/error.hpp>
#include <blfx/export.hpp>
#include <blfx/object_header.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#ifdef _MSC_VER
// Exported classes have standard-library members (C4251); see error.hpp.
#pragma warning(push)
#pragma warning(disable : 4251 4275)
#endif

namespace blfx {

/// What blfx noticed about an object: the reader while framing it (an
/// object_view's anomalies()), or a typed decode (a typed struct's
/// anomalies). Each enumerator is added by the part of blfx that first
/// raises it.
enum class object_flags : std::uint32_t {
  none = 0,  ///< nothing noticed
  /// The object's header version field differs from the one its type's
  /// objects carry (docs/format-notes.md §9, §10). Set on an object_view by
  /// the reader and by from_bytes() for every type with a known header, and
  /// in a typed struct's anomalies, whose decode used its type's header. A
  /// typed decode also sets it when the version-2 header's reserved byte
  /// (+21) is not zero, a byte a typed encode writes as zero.
  header_mismatch = 1u << 0,
  /// The bytes after the object did not match the inner padding its type
  /// number calls for, and the next object was found by the padding tolerance
  /// (docs/format-notes.md §7).
  padding_anomaly = 1u << 1,
  /// The object is shorter than its type's header, so it has no typed form:
  /// blfx::visit() passes it on as an opaque object_view carrying this flag
  /// (docs/format-notes.md §11).
  typed_unavailable = 1u << 2,
  /// A typed decode of an object shorter than its type's fixed part. For a
  /// variable-length type its variable parts are absent and no length member
  /// was used; for a fixed-size type (shorter than its structure) the encoder
  /// keeps the decoded extent instead of widening the object to the whole
  /// structure (docs/format-notes.md §11). Set in a typed struct's anomalies.
  fixed_part_short = 1u << 3,
  /// A CAN FD 64 object (types 101, 104) whose valid data bytes run past the
  /// object's end: its data is the bytes the object holds
  /// (docs/format-notes.md §13). Set in a typed struct's anomalies.
  data_truncated = 1u << 4,
  /// A CAN FD 64 object whose extension block, located by its offset member
  /// inside the object, starts inside the fixed part or the data; it is read
  /// there all the same (docs/format-notes.md §13). Set in a typed struct's
  /// anomalies.
  ext_overlaps = 1u << 5,
  /// A typed decode found a length above the maximum the document states for
  /// it (a WLAN frame above 2342 bytes, an AFDX payload above 1582, an
  /// Ethernet frame (type 71) payload above 1582, an Ethernet frame or error
  /// of types 120 to 123 above 1612 frame bytes, a CAN message (types 1, 86)
  /// DLC above 8, CAN FD 64 valid data bytes above 64, a FlexRay data count
  /// (types 50, 66) above 254, a FlexRay V6 message (type 41) length above
  /// 64, a FlexRay NM size (type 49) above 12, a LIN frame length above 8
  /// beside an 8-byte data array (types 11, 12, and the message descriptor's
  /// in types 57, 60, 61), a LIN response byte count (types 88, 105) above
  /// 9, a MOST register data length (type 35) above 16, a MOST packet or
  /// message above its stated length: 1014 bytes for types 33 and 85, 1524
  /// for 77 and the first data of 79 to 81, 1506 for 78, 51 for 76 and 17
  /// for 84, CAN XL data (types 139, 140) above 2048 bytes, a CAN XL frame's
  /// (type 139) DLC above 2047 for a CAN XL frame or above 15 for a CAN, CAN
  /// FD or remote frame). The object is decoded as it is (CAN FD 64: with its first 64
  /// data bytes; CAN message, FlexRay, LIN and MOST: the array or part whole,
  /// the count as found), and such a struct is still written, except a CAN
  /// FD 64 one holding more than 64 data bytes (docs/format-notes.md §12.1,
  /// §12.2, §12.3, §12.4, §12.5, §13). Set in a typed struct's anomalies.
  exceeds_documented_max = 1u << 6,
  /// A typed decode found a part whose length does not fit its declared
  /// form (a system variable's data that is not a whole number of its
  /// elements, a MOST50/150 allocation table (type 83) that is not a whole
  /// number of 4-byte records); the raw bytes are still delivered
  /// (docs/format-notes.md §12.1, §12.5). Set in a typed struct's anomalies,
  /// and in a metadata document's when its chunks disagree (blfx/metadata.hpp).
  malformed = 1u << 7,
  /// The object starts in a stored container whose declared length differs
  /// from its stored byte count (docs/format-notes.md §4).
  container_length_mismatch = 1u << 8,
  /// A typed decode of the object failed (an object shorter than its type's
  /// header, or variable parts whose lengths run past the object):
  /// blfx::visit() passes it on as an opaque object_view carrying this flag,
  /// and decode<T>() returns the error (docs/format-notes.md §11).
  typed_decode_failed = 1u << 9,
  /// A CAN FD 64 object (types 101, 104) holding non-zero bytes between its
  /// data's end and an extension block that starts after it, where no form
  /// writes them back: the full form keeps that gap only when the block sits
  /// at the end of the 64-byte data array (fixed part + 64). The gap is still
  /// decoded (the struct's data_gap); encoding writes zeros there or drops it
  /// (docs/format-notes.md §13). Set in a typed struct's anomalies.
  data_gap_dropped = 1u << 10,
  /// A CAN XL channel frame (type 139) whose data length does not match its
  /// DLC and frame kind (CAN_and_General §3.39; docs/format-notes.md §12.1).
  /// The kind is read from its flags: a remote frame (bit 4) when that bit
  /// is set, whatever the others, else a CAN XL frame (bit 22), else a CAN
  /// FD frame (bit 12), else a CAN frame. Flagged: a remote frame whose
  /// data length is not 0, or that also has the CAN FD or CAN XL bit set; a
  /// CAN XL frame whose data length is not DLC + 1 (computed without
  /// wrapping: DLC 0xFFFF asks for 65536); a CAN or CAN FD frame with a DLC
  /// of at most 15 whose data length is not the one the DLC table of §3.39
  /// gives in its column (a DLC above 15 has no table length and is flagged
  /// exceeds_documented_max only). Checked only when the flags, the DLC and
  /// the data length are all present. The object is decoded as it is. Set in
  /// a typed struct's anomalies.
  frame_inconsistent = 1u << 11
};

/// The flags set in either `a` or `b`.
constexpr object_flags operator|(object_flags a, object_flags b) noexcept {
  return static_cast<object_flags>(static_cast<std::uint32_t>(a) | static_cast<std::uint32_t>(b));
}
/// The flags set in both `a` and `b`.
constexpr object_flags operator&(object_flags a, object_flags b) noexcept {
  return static_cast<object_flags>(static_cast<std::uint32_t>(a) & static_cast<std::uint32_t>(b));
}
/// True when every bit of `flag` is set in `set` (false for flag none).
constexpr bool has(object_flags set, object_flags flag) noexcept {
  return flag != object_flags::none && (set & flag) == flag;
}

class object;
namespace detail {
struct view_access;
}

/// A non-owning view of one object (see blfx/object.hpp for how long
/// it is valid).
class BLFX_API object_view {
public:
  /// The decoded header: the base header, and from 32 bytes on the common
  /// header of header versions 1 and 3 (32 bytes) or 2 (40 bytes; its
  /// original timestamp only when the object holds all 40)
  /// (docs/format-notes.md §6, §9). Every view a reader, a tail or
  /// from_bytes() hands out has it decoded (the library's C interface reads
  /// some objects' bytes alone internally; such views are never handed out
  /// here).
  const object_header& header() const noexcept;
  /// The whole object, osz bytes; its padding is not included.
  std::span<const std::byte> bytes() const noexcept;
  /// The bytes after the whole decoded header: from +32 (versions 1 and 3) or
  /// +40 (version 2), else from +16 (another version, an object shorter than
  /// 32 bytes, or a version-2 object of 32 to 39 bytes).
  std::span<const std::byte> body() const noexcept;
  /// The object type number (+12).
  std::uint32_t type() const noexcept;
  /// What blfx noticed about the object (object_flags): the reader while framing it,
  /// from_bytes(), or visit() when it passes the object on as an opaque one.
  object_flags anomalies() const noexcept;

  /// A view of the object in `bytes`, which must hold exactly one object: at
  /// least 16 bytes, the signature "LOBJ", and a size field (+8) of at least
  /// 16 that equals bytes.size(); else errc::invalid_object. The header is
  /// decoded as for any object read (by its header version), and the view
  /// flagged header_mismatch as the reader flags it. Type 10 is not
  /// refused here (writer::write() decides). The view points into `bytes` and
  /// is valid exactly as long as that memory is; it carries no reader stamp.
  static result<object_view> from_bytes(std::span<const std::byte> bytes);

private:
  friend class object;
  friend struct detail::view_access;

  object_view(const object_header& header, std::span<const std::byte> bytes, std::size_t body_offset,
              object_flags anomalies, const std::uint64_t* generation, std::uint64_t stamp) noexcept;

  object_header header_;
  std::span<const std::byte> bytes_;
  std::size_t body_offset_;
  object_flags anomalies_;
  // The debug check's stamp: the reader's generation counter and its value
  // when the view was made. Null and zero when there is no check (an owned
  // object's view, or a build without BLFX_DEBUG_VIEWS).
  const std::uint64_t* generation_;
  std::uint64_t stamp_;
};

/// An owning copy of an object. Its view() is valid while the object lives
/// and is not assigned to.
class BLFX_API object {
public:
  explicit object(object_view view);  ///< copies the view's bytes

  /// A view of the copy, valid while the object lives and is not assigned to.
  object_view view() const noexcept;

private:
  std::vector<std::byte> bytes_;
  object_header header_;
  std::size_t body_offset_;
  object_flags anomalies_;
};

}  // namespace blfx

#ifdef _MSC_VER
#pragma warning(pop)
#endif

#endif
