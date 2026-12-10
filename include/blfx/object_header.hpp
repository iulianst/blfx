/// @file
/// The header every object in a BLF file starts with.
///
/// The 16-byte base header (signature "LOBJ", header size, header version,
/// object size, object type) is followed, for header versions 1 and 3, by a
/// 16-byte block (flags, client index or static size, object version,
/// timestamp) and, for version 2, by a 24-byte block (flags, timestamp status,
/// object version, timestamp, original timestamp) (CAN_and_General §3.1.3 to
/// §3.1.6; the timestamps are 64 bits wide on disk, docs/format-notes.md §6).
/// Fields an object does not hold (another header version, or an object
/// shorter than 32 bytes) are zero. A version-2 object of 32 to 39 bytes has
/// every field up to its timestamp; original_timestamp is empty unless the
/// object holds the whole 40-byte header.
///
/// timestamp_ns() is the timestamp in nanoseconds by the reference library's
/// rule (docs/format-notes.md §9): with bit 0 of the flags set the timestamp
/// counts 10-microsecond units and is multiplied by 10000; with any other
/// flags value it is taken as nanoseconds already. It is empty when that
/// product does not fit 64 bits (it never wraps), when the object is shorter
/// than 32 bytes (it holds no timestamp), and when the header version is not
/// 1, 2 or 3.
#ifndef BLFX_OBJECT_HEADER_HPP
#define BLFX_OBJECT_HEADER_HPP

#include <blfx/export.hpp>

#include <cstdint>
#include <optional>

namespace blfx {

/// An object's decoded header (see blfx/object_header.hpp).
struct object_header {
  std::uint32_t signature = 0;            ///< +0, "LOBJ" read little-endian: 0x4A424F4C
  std::uint16_t header_size = 0;          ///< +4, as the file holds it (not used for framing)
  std::uint16_t header_version = 0;       ///< +6, as the file holds it
  std::uint32_t object_size = 0;          ///< +8, osz: the object's bytes, padding excluded
  std::uint32_t object_type_raw = 0;      ///< +12
  std::uint32_t flags = 0;                ///< +16 (versions 1, 2, 3)
  std::uint16_t client_index_or_static_size = 0;  ///< +20 (versions 1 and 3)
  std::uint8_t timestamp_status = 0;      ///< +20 (version 2)
  std::uint16_t object_version = 0;       ///< +22 (versions 1, 2, 3)
  std::uint64_t timestamp = 0;            ///< +24 (versions 1, 2, 3)
  std::optional<std::uint64_t> original_timestamp;  ///< +32 (version 2)

  /// The timestamp in nanoseconds, or empty (see blfx/object_header.hpp for the
  /// rule and when it is empty).
  BLFX_API std::optional<std::uint64_t> timestamp_ns() const noexcept;
};

}  // namespace blfx

#endif
