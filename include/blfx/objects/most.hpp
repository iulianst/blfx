/// @file
/// Typed structs for the objects of the MOST document (docs/format-notes.md
/// §12.5). The fixed-size objects come first: types 22 to 25 (MOST §3.2 to
/// §3.5), with the 32-byte version-1 header, and 34 to 39, 67, 68, 70, 82
/// and 95 (§3.8 to §3.15, §3.17, §3.24, §3.28), with the 40-byte version-2
/// header (MOST §3.1.3; format-notes §6, §9). The variable-length objects
/// follow: types 33, 69, 76 to 81 and 83 to 85 (MOST §3.7, §3.16, §3.18 to
/// §3.23, §3.25 to §3.27), all with the version-2 header. Type 32 (MOST §3.6,
/// which the document says was never used and is not to be used) has no
/// typed struct: it is read and
/// written as an opaque object, its bytes only, followed by the inner pad of
/// its type number (format-notes §7, §12.5).
///
/// The fixed-size objects follow the rules of the fixed-size CAN objects
/// (blfx/objects/can.hpp): the object's header and its members in the
/// measured order and width, named after the document's members; a member
/// present only when the object holds all its bytes; fixed_part_short on an
/// object shorter than its structure; `trailing` from the end of the last
/// present member to the object's end; and on encode the type's header, the
/// present members, then `trailing`, widened with zeros to the whole
/// structure only when every member is present and the struct is not
/// fixed_part_short. None of these structures has an alignment gap, so a
/// decode then encode gives the input back byte for byte, except the header
/// fields a typed encode always writes as its type's (format-notes §11): the
/// header size and version, and the version-2 header's reserved byte (+21),
/// which a typed decode flags header_mismatch when it is not zero.
///
/// Members the document does not list are real members of the measured
/// structures (format-notes §12.5); each is a `reserved_<offset>` member, read
/// as found and written back. Some of them move documented members away from
/// a natural reading of the document: the acknowledge code of types 22 and 23
/// is at +67, type 34's HW mode and type 39's mode at +44, and type 82's
/// identifier is 2 bytes wide.
///
/// Enumerated and bit-field members (direction, MOST §3.1.4; states, modes,
/// sub types, register IDs, MOST §3.1.5 to §3.1.11) are held raw. Type 35's
/// register data array is held whole: its length is reported as found, never
/// cuts it, and above 16 flags the struct exceeds_documented_max (the 16-byte
/// array, MOST §3.9); such a struct is still written.
///
/// The variable-length objects follow the rules of the other variable-length
/// structs (blfx/objects/general.hpp, @ref objects_variable; format-notes
/// §11): a fixed part (the
/// 32-bit structure, its pointer slot zero and its tail padding included),
/// then one part, whose length member is decoded as found and written from
/// the part's size. Gap, pointer-slot and fixed-part tail-padding bytes are
/// written as zero; the members the document does not list are
/// `reserved_<offset>` members, read as found and written back (they put the
/// acknowledge code of types 79 and 81 at +43 and the priority of types 84
/// and 85 at +62). A part above
/// the length the document states for it (1014 bytes for types 33 and 85,
/// 1524 for 77 and the first data of 79 to 81, 1506 for 78, a message above
/// 51 bytes for 76 and above 17 for 84) flags the struct
/// exceeds_documented_max, and such a struct is still written. Type 83's
/// table data that is not a whole number of 4-byte records flags it
/// malformed. The MAC addresses of types 78 and 81 are held as the raw u64
/// members the structures have.
///
/// `trailing` and the variable parts point into the bytes the struct was
/// decoded from and are valid exactly as long as those are (blfx/object.hpp).
/// Every other member is a copy held by the struct.
///
/// encode_with(options, output) encodes in one call: it computes the encoded
/// size (and what encode_to() would write) once, refusing what
/// encoded_size() refuses without a request, then calls output.request(size)
/// exactly once, writing nothing before that (blfx/options.hpp,
/// output_provider). An error from request() is returned
/// unchanged. The span it returns must hold exactly `size` bytes: any other
/// size, an empty span included, or a span without data, is
/// errc::invalid_argument and nothing is written. On success every one of the
/// `size` bytes is written, with the bytes encoded_size() and encode_to()
/// give. writer::write() uses it.
#ifndef BLFX_OBJECTS_MOST_HPP
#define BLFX_OBJECTS_MOST_HPP

#include <blfx/error.hpp>
#include <blfx/export.hpp>
#include <blfx/object.hpp>
#include <blfx/object_header.hpp>
#include <blfx/object_type.hpp>
#include <blfx/options.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace blfx {

/// Type 22 (MOST §3.2); layout: format-notes §12.5. Version-1 header; no gap.
struct most_spy {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most_spy;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 72;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;           ///< +32
  std::optional<std::uint8_t> dir;                ///< +34 (MOST §3.1.4)
  std::optional<std::uint8_t> reserved_35;        ///< +35, not in the document
  std::optional<std::uint32_t> source_adr;        ///< +36
  std::optional<std::uint32_t> dest_adr;          ///< +40
  std::optional<std::array<std::byte, 17>> msg;   ///< +44, all 17 bytes
  std::optional<std::uint8_t> reserved_61;        ///< +61, not in the document
  std::optional<std::uint16_t> r_typ;             ///< +62 (MOST §3.1.5)
  std::optional<std::uint8_t> r_typ_adr;          ///< +64 (MOST §3.1.6)
  std::optional<std::uint8_t> state;              ///< +65, raw (MOST §3.1.7)
  std::optional<std::uint8_t> reserved_66;        ///< +66, not in the document
  std::optional<std::uint8_t> ack_nack;           ///< +67, raw (MOST §3.1.9)
  std::optional<std::uint32_t> crc;               ///< +68
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most_spy> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 23 (MOST §3.3); layout: format-notes §12.5. Version-1 header; as
/// type 22 without the CRC; 68..71 tail padding.
struct most_ctrl {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most_ctrl;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 72;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;           ///< +32
  std::optional<std::uint8_t> dir;                ///< +34 (MOST §3.1.4)
  std::optional<std::uint8_t> reserved_35;        ///< +35, not in the document
  std::optional<std::uint32_t> source_adr;        ///< +36
  std::optional<std::uint32_t> dest_adr;          ///< +40
  std::optional<std::array<std::byte, 17>> msg;   ///< +44, all 17 bytes
  std::optional<std::uint8_t> reserved_61;        ///< +61, not in the document
  std::optional<std::uint16_t> r_typ;             ///< +62 (MOST §3.1.5)
  std::optional<std::uint8_t> r_typ_adr;          ///< +64 (MOST §3.1.6)
  std::optional<std::uint8_t> state;              ///< +65, raw (MOST §3.1.7)
  std::optional<std::uint8_t> reserved_66;        ///< +66, not in the document
  std::optional<std::uint8_t> ack_nack;           ///< +67, raw (MOST §3.1.9)
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most_ctrl> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 24 (MOST §3.4); layout: format-notes §12.5. Version-1 header; 36..39
/// tail padding.
struct most_light_lock {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most_light_lock;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 40;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;  ///< +32
  std::optional<std::int16_t> state;     ///< +34, signal state, raw
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most_light_lock> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 25 (MOST §3.5); layout: format-notes §12.5. Version-1 header; no gap.
struct most_statistic {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most_statistic;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 48;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;      ///< +32
  std::optional<std::uint16_t> pkt_cnt;      ///< +34
  std::optional<std::int32_t> frm_cnt;       ///< +36
  std::optional<std::int32_t> light_cnt;     ///< +40
  std::optional<std::int32_t> buffer_level;  ///< +44
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most_statistic> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 34 (MOST §3.8); layout: format-notes §12.5. Version-2 header; no
/// gap; the mode and its mask follow an unlisted member at +42.
struct most_hw_mode {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most_hw_mode;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 48;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;       ///< +40
  std::optional<std::uint16_t> reserved_42;   ///< +42, not in the document
  std::optional<std::uint16_t> hw_mode;       ///< +44, raw bits
  std::optional<std::uint16_t> hw_mode_mask;  ///< +46
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most_hw_mode> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 35 (MOST §3.9); layout: format-notes §12.5. Version-2 header; no gap.
struct most_reg {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most_reg;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 72;
  /// A register data length above this flags exceeds_documented_max: the
  /// 16-byte register data array (MOST §3.9).
  static constexpr std::uint32_t documented_max_reg_data_len = 16;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;               ///< +40
  std::optional<std::uint8_t> sub_type;               ///< +42 (MOST §3.1.10)
  std::optional<std::uint8_t> reserved_43;            ///< +43, not in the document
  std::optional<std::uint32_t> handle;                ///< +44
  std::optional<std::uint32_t> offset;                ///< +48
  std::optional<std::uint16_t> chip;                  ///< +52
  std::optional<std::uint16_t> reg_data_len;          ///< +54, as found; above 16 flagged
  std::optional<std::array<std::byte, 16>> reg_data;  ///< +56, all 16 bytes
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most_reg> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 36 (MOST §3.10); layout: format-notes §12.5. Version-2 header; no
/// gap; three unlisted members, at +43, +50 and +52.
struct most_gen_reg {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most_gen_reg;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 64;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;      ///< +40
  std::optional<std::uint8_t> sub_type;      ///< +42 (MOST §3.1.10)
  std::optional<std::uint8_t> reserved_43;   ///< +43, not in the document
  std::optional<std::uint32_t> handle;       ///< +44
  std::optional<std::uint16_t> reg_id;       ///< +48 (MOST §3.1.11)
  std::optional<std::uint16_t> reserved_50;  ///< +50, not in the document
  std::optional<std::uint32_t> reserved_52;  ///< +52, not in the document
  std::optional<std::uint64_t> reg_value;    ///< +56
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most_gen_reg> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 37 (MOST §3.11); layout: format-notes §12.5. Version-2 header; no
/// gap; an unlisted member at +46.
struct most_net_state {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most_net_state;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 48;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;      ///< +40
  std::optional<std::uint16_t> state_new;    ///< +42, raw
  std::optional<std::uint16_t> state_old;    ///< +44, raw
  std::optional<std::uint16_t> reserved_46;  ///< +46, not in the document
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most_net_state> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 38 (MOST §3.12); layout: format-notes §12.5. Version-2 header; no
/// gap; an unlisted member at +42.
struct most_data_lost {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most_data_lost;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 72;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;                  ///< +40
  std::optional<std::uint16_t> reserved_42;              ///< +42, not in the document
  std::optional<std::uint32_t> info;                     ///< +44, raw bits
  std::optional<std::uint32_t> lost_msgs_ctrl;           ///< +48
  std::optional<std::uint32_t> lost_msgs_async;          ///< +52
  std::optional<std::uint64_t> last_good_time_stamp_ns;  ///< +56
  std::optional<std::uint64_t> next_good_time_stamp_ns;  ///< +64
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most_data_lost> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 39 (MOST §3.13); layout: format-notes §12.5. Version-2 header; no
/// gap; the mode and the hardware follow an unlisted member at +42.
struct most_trigger {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most_trigger;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 56;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;                 ///< +40
  std::optional<std::uint16_t> reserved_42;             ///< +42, not in the document
  std::optional<std::uint16_t> mode;                    ///< +44, raw
  std::optional<std::uint16_t> hw;                      ///< +46, raw
  std::optional<std::uint32_t> previous_trigger_value;  ///< +48
  std::optional<std::uint32_t> current_trigger_value;   ///< +52
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most_trigger> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 67 (MOST §3.14); layout: format-notes §12.5. Version-2 header; an
/// unlisted member at +42; 52..55 tail padding.
struct most_statistic_ex {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most_statistic_ex;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 56;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;        ///< +40
  std::optional<std::uint16_t> reserved_42;    ///< +42, not in the document
  std::optional<std::uint32_t> coding_errors;  ///< +44
  std::optional<std::uint32_t> frame_counter;  ///< +48
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most_statistic_ex> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 68 (MOST §3.15); layout: format-notes §12.5. Version-2 header; 44..47
/// tail padding.
struct most_tx_light {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most_tx_light;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 48;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;  ///< +40
  std::optional<std::uint16_t> state;    ///< +42, raw
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most_tx_light> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 70 (MOST §3.17); layout: format-notes §12.5. Version-2 header; no
/// gap; an unlisted member at +46.
struct most_stress {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most_stress;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 48;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;      ///< +40
  std::optional<std::uint16_t> state;        ///< +42, raw
  std::optional<std::uint16_t> mode;         ///< +44, raw
  std::optional<std::uint16_t> reserved_46;  ///< +46, not in the document
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most_stress> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 82 (MOST §3.24); layout: format-notes §12.5. Version-2 header; the
/// identifier is 2 bytes wide (the document prints 1); 52..55 tail padding.
struct most_system_event {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most_system_event;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 56;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;    ///< +40
  std::optional<std::uint16_t> id;         ///< +42, raw
  std::optional<std::uint32_t> value;      ///< +44
  std::optional<std::uint32_t> value_old;  ///< +48
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most_system_event> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 95 (MOST §3.28); layout: format-notes §12.5. Version-2 header; no
/// gap; an unlisted member at +46.
struct most_ecl {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most_ecl;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 48;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;      ///< +40
  std::optional<std::uint16_t> mode;         ///< +42, raw
  std::optional<std::uint16_t> ecl_state;    ///< +44, raw
  std::optional<std::uint16_t> reserved_46;  ///< +46, not in the document
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most_ecl> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 33 (MOST §3.7); layout: format-notes §12.5. Version-2 header; an
/// unlisted member at +43; 55 and 61..63 alignment gaps, 68..71 the pointer
/// slot. The document states at most 1014 packet data bytes.
struct most_pkt2 {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most_pkt2;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 72;
  /// The most bytes the document states for the part: a decode of a longer
  /// part flags exceeds_documented_max; such a struct is still written.
  static constexpr std::uint32_t documented_max_pkt_data = 1014;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;          ///< +40
  std::optional<std::uint8_t> dir;               ///< +42 (MOST §3.1.4)
  std::optional<std::uint8_t> reserved_43;       ///< +43, not in the document
  std::optional<std::uint32_t> source_adr;       ///< +44
  std::optional<std::uint32_t> dest_adr;         ///< +48
  std::optional<std::uint8_t> arbitration;       ///< +52
  std::optional<std::uint8_t> time_res;          ///< +53, obsolete
  std::optional<std::uint8_t> quads_to_follow;   ///< +54
  std::optional<std::uint16_t> crc;              ///< +56
  std::optional<std::uint8_t> priority;          ///< +58
  std::optional<std::uint8_t> transfer_type;     ///< +59, raw (MOST §3.1.13)
  std::optional<std::uint8_t> state;             ///< +60, raw
  std::optional<std::uint32_t> pkt_data_length;  ///< +64; decoded as found, written from `pkt_data`
  /// The packet's data bytes, the only part after the fixed part; absent when the
  /// object is fixed_part_short, and written as empty when absent.
  std::optional<std::span<const std::byte>> pkt_data;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most_pkt2> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 69 (MOST §3.16); layout: format-notes §12.5. Version-2 header;
/// 44..47 the pointer slot; the length is 2 bytes wide.
struct most_alloc_tab {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most_alloc_tab;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 48;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;  ///< +40
  std::optional<std::uint16_t> length;   ///< +42; decoded as found, written from `table_data`
  /// The allocation table's bytes, the only part after the fixed part; absent
  /// when the object is fixed_part_short, and written as empty when absent.
  std::optional<std::span<const std::byte>> table_data;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most_alloc_tab> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 76 (MOST §3.18); layout: format-notes §12.5. Version-2 header;
/// unlisted members at +43 and +55; 68..71 the pointer slot. The document
/// states 6 to 51 message bytes; only the maximum is flagged.
struct most150_message {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most150_message;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 72;
  /// The most bytes the document states for the part: a decode of a longer
  /// part flags exceeds_documented_max; such a struct is still written.
  static constexpr std::uint32_t documented_max_msg = 51;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;       ///< +40
  std::optional<std::uint8_t> dir;            ///< +42 (MOST §3.1.4)
  std::optional<std::uint8_t> reserved_43;    ///< +43, not in the document
  std::optional<std::uint32_t> source_adr;    ///< +44
  std::optional<std::uint32_t> dest_adr;      ///< +48
  std::optional<std::uint8_t> transfer_type;  ///< +52, raw (MOST §3.1.13)
  std::optional<std::uint8_t> state;          ///< +53, raw (MOST §3.1.8)
  std::optional<std::uint8_t> ack_nack;       ///< +54, raw (MOST §3.1.9)
  std::optional<std::uint8_t> reserved_55;    ///< +55, not in the document
  std::optional<std::uint32_t> crc;           ///< +56
  std::optional<std::uint8_t> p_ack;          ///< +60
  std::optional<std::uint8_t> c_ack;          ///< +61
  std::optional<std::uint8_t> priority;       ///< +62
  std::optional<std::uint8_t> p_index;        ///< +63
  std::optional<std::uint32_t> msg_len;       ///< +64; decoded as found, written from `msg`
  /// The message bytes, the only part after the fixed part; absent when the
  /// object is fixed_part_short, and written as empty when absent.
  std::optional<std::span<const std::byte>> msg;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most150_message> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 77 (MOST §3.19); layout: format-notes §12.5. Version-2 header; the
/// layout of type 76. The document states at most 1524 packet data bytes.
struct most150_pkt {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most150_pkt;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 72;
  /// The most bytes the document states for the part: a decode of a longer
  /// part flags exceeds_documented_max; such a struct is still written.
  static constexpr std::uint32_t documented_max_pkt_data = 1524;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;          ///< +40
  std::optional<std::uint8_t> dir;               ///< +42 (MOST §3.1.4)
  std::optional<std::uint8_t> reserved_43;       ///< +43, not in the document
  std::optional<std::uint32_t> source_adr;       ///< +44
  std::optional<std::uint32_t> dest_adr;         ///< +48
  std::optional<std::uint8_t> transfer_type;     ///< +52, raw (MOST §3.1.13)
  std::optional<std::uint8_t> state;             ///< +53, raw (MOST §3.1.8)
  std::optional<std::uint8_t> ack_nack;          ///< +54, raw (MOST §3.1.9)
  std::optional<std::uint8_t> reserved_55;       ///< +55, not in the document
  std::optional<std::uint32_t> crc;              ///< +56
  std::optional<std::uint8_t> p_ack;             ///< +60
  std::optional<std::uint8_t> c_ack;             ///< +61
  std::optional<std::uint8_t> priority;          ///< +62
  std::optional<std::uint8_t> p_index;           ///< +63
  std::optional<std::uint32_t> pkt_data_length;  ///< +64; decoded as found, written from `pkt_data`
  /// The packet's data bytes, the only part after the fixed part; absent when the
  /// object is fixed_part_short, and written as empty when absent.
  std::optional<std::span<const std::byte>> pkt_data;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most150_pkt> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 78 (MOST §3.20); layout: format-notes §12.5. Version-2 header;
/// unlisted members at +43, +67 and +74; 44..47 an alignment gap, 80..83 the
/// pointer slot, 84..87 tail padding. The 48-bit MAC addresses are held as
/// the raw u64 members. The document states at most 1506 packet data bytes.
struct most_ethernet_pkt {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most_ethernet_pkt;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 88;
  /// The most bytes the document states for the part: a decode of a longer
  /// part flags exceeds_documented_max; such a struct is still written.
  static constexpr std::uint32_t documented_max_pkt_data = 1506;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;          ///< +40
  std::optional<std::uint8_t> dir;               ///< +42 (MOST §3.1.4)
  std::optional<std::uint8_t> reserved_43;       ///< +43, not in the document
  std::optional<std::uint64_t> source_mac_adr;   ///< +48, raw
  std::optional<std::uint64_t> dest_mac_adr;     ///< +56, raw
  std::optional<std::uint8_t> transfer_type;     ///< +64, raw (MOST §3.1.13)
  std::optional<std::uint8_t> state;             ///< +65, raw (MOST §3.1.8)
  std::optional<std::uint8_t> ack_nack;          ///< +66, raw (MOST §3.1.9)
  std::optional<std::uint8_t> reserved_67;       ///< +67, not in the document
  std::optional<std::uint32_t> crc;              ///< +68
  std::optional<std::uint8_t> p_ack;             ///< +72
  std::optional<std::uint8_t> c_ack;             ///< +73
  std::optional<std::uint16_t> reserved_74;      ///< +74, not in the document
  std::optional<std::uint32_t> pkt_data_length;  ///< +76; decoded as found, written from `pkt_data`
  /// The packet's data bytes, the only part after the fixed part; absent when the
  /// object is fixed_part_short, and written as empty when absent.
  std::optional<std::span<const std::byte>> pkt_data;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most_ethernet_pkt> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 79 (MOST §3.21); layout: format-notes §12.5. Version-2 header; an
/// unlisted member at +42, so the acknowledge code is at +43; 76..79 the
/// pointer slot. The document states at most 1524 first data bytes.
struct most150_message_fragment {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most150_message_fragment;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 80;
  /// The most bytes the document states for the part: a decode of a longer
  /// part flags exceeds_documented_max; such a struct is still written.
  static constexpr std::uint32_t documented_max_first_data = 1524;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;             ///< +40
  std::optional<std::uint8_t> reserved_42;          ///< +42, not in the document
  std::optional<std::uint8_t> ack_nack;             ///< +43, raw (MOST §3.1.9)
  std::optional<std::uint32_t> valid_mask;          ///< +44, raw (MOST §3.1.12)
  std::optional<std::uint32_t> source_adr;          ///< +48
  std::optional<std::uint32_t> dest_adr;            ///< +52
  std::optional<std::uint8_t> p_ack;                ///< +56
  std::optional<std::uint8_t> c_ack;                ///< +57
  std::optional<std::uint8_t> priority;             ///< +58
  std::optional<std::uint8_t> p_index;              ///< +59
  std::optional<std::uint32_t> crc;                 ///< +60
  std::optional<std::uint32_t> data_len;            ///< +64
  std::optional<std::uint32_t> data_len_announced;  ///< +68
  std::optional<std::uint32_t> first_data_len;      ///< +72; decoded as found, written from `first_data`
  /// The first data bytes, the only part after the fixed part; absent when the
  /// object is fixed_part_short, and written as empty when absent.
  std::optional<std::span<const std::byte>> first_data;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most150_message_fragment> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 80 (MOST §3.22); layout: format-notes §12.5. Version-2 header; the
/// layout of type 79. The document states at most 1524 first data bytes.
struct most150_pkt_fragment {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most150_pkt_fragment;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 80;
  /// The most bytes the document states for the part: a decode of a longer
  /// part flags exceeds_documented_max; such a struct is still written.
  static constexpr std::uint32_t documented_max_first_data = 1524;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;             ///< +40
  std::optional<std::uint8_t> reserved_42;          ///< +42, not in the document
  std::optional<std::uint8_t> ack_nack;             ///< +43, raw (MOST §3.1.9)
  std::optional<std::uint32_t> valid_mask;          ///< +44, raw (MOST §3.1.12)
  std::optional<std::uint32_t> source_adr;          ///< +48
  std::optional<std::uint32_t> dest_adr;            ///< +52
  std::optional<std::uint8_t> p_ack;                ///< +56
  std::optional<std::uint8_t> c_ack;                ///< +57
  std::optional<std::uint8_t> priority;             ///< +58
  std::optional<std::uint8_t> p_index;              ///< +59
  std::optional<std::uint32_t> crc;                 ///< +60
  std::optional<std::uint32_t> data_len;            ///< +64
  std::optional<std::uint32_t> data_len_announced;  ///< +68
  std::optional<std::uint32_t> first_data_len;      ///< +72; decoded as found, written from `first_data`
  /// The first data bytes, the only part after the fixed part; absent when the
  /// object is fixed_part_short, and written as empty when absent.
  std::optional<std::span<const std::byte>> first_data;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most150_pkt_fragment> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 81 (MOST §3.23); layout: format-notes §12.5. Version-2 header;
/// unlisted members at +42 and +66, so the acknowledge code is at +43; 84..87
/// the pointer slot. The 48-bit MAC addresses are held as the raw u64
/// members. The document states at most 1524 first data bytes.
struct most_ethernet_pkt_fragment {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most_ethernet_pkt_fragment;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 88;
  /// The most bytes the document states for the part: a decode of a longer
  /// part flags exceeds_documented_max; such a struct is still written.
  static constexpr std::uint32_t documented_max_first_data = 1524;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;             ///< +40
  std::optional<std::uint8_t> reserved_42;          ///< +42, not in the document
  std::optional<std::uint8_t> ack_nack;             ///< +43, raw (MOST §3.1.9)
  std::optional<std::uint32_t> valid_mask;          ///< +44, raw (MOST §3.1.12)
  std::optional<std::uint64_t> source_mac_adr;      ///< +48, raw
  std::optional<std::uint64_t> dest_mac_adr;        ///< +56, raw
  std::optional<std::uint8_t> p_ack;                ///< +64
  std::optional<std::uint8_t> c_ack;                ///< +65
  std::optional<std::uint16_t> reserved_66;         ///< +66, not in the document
  std::optional<std::uint32_t> crc;                 ///< +68
  std::optional<std::uint32_t> data_len;            ///< +72
  std::optional<std::uint32_t> data_len_announced;  ///< +76
  std::optional<std::uint32_t> first_data_len;      ///< +80; decoded as found, written from `first_data`
  /// The first data bytes, the only part after the fixed part; absent when the
  /// object is fixed_part_short, and written as empty when absent.
  std::optional<std::span<const std::byte>> first_data;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most_ethernet_pkt_fragment> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 83 (MOST §3.25); layout: format-notes §12.5. Version-2 header;
/// 48..51 the pointer slot, 52..55 tail padding; the length is 2 bytes wide.
/// The document requires the length to be a multiple of 4: table data that
/// is not flags the struct malformed, and such a struct is still written.
struct most150_alloc_tab {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most150_alloc_tab;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 56;
  /// The size in bytes of one allocation table record.
  static constexpr std::uint32_t table_record_size = 4;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;           ///< +40
  std::optional<std::uint16_t> event_mode_flags;  ///< +42, raw
  std::optional<std::uint16_t> free_bytes;        ///< +44
  std::optional<std::uint16_t> length;            ///< +46; decoded as found, written from `table_data`
  /// The allocation table's bytes, the only part after the fixed part; absent
  /// when the object is fixed_part_short, and written as empty when absent. Data
  /// that is not a whole number of table_record_size records flags the struct
  /// malformed.
  std::optional<std::span<const std::byte>> table_data;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most150_alloc_tab> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 84 (MOST §3.26); layout: format-notes §12.5. Version-2 header;
/// unlisted members at +43, +55, +60, +61 and +63, so the priority is at
/// +62; 68..71 the pointer slot.
/// The document states 5 to 17 message bytes; only the maximum is flagged.
struct most50_message {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most50_message;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 72;
  /// The most bytes the document states for the part: a decode of a longer
  /// part flags exceeds_documented_max; such a struct is still written.
  static constexpr std::uint32_t documented_max_msg = 17;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;       ///< +40
  std::optional<std::uint8_t> dir;            ///< +42 (MOST §3.1.4)
  std::optional<std::uint8_t> reserved_43;    ///< +43, not in the document
  std::optional<std::uint32_t> source_adr;    ///< +44
  std::optional<std::uint32_t> dest_adr;      ///< +48
  std::optional<std::uint8_t> transfer_type;  ///< +52, raw (MOST §3.1.13)
  std::optional<std::uint8_t> state;          ///< +53, raw (MOST §3.1.8)
  std::optional<std::uint8_t> ack_nack;       ///< +54, raw (MOST §3.1.9)
  std::optional<std::uint8_t> reserved_55;    ///< +55, not in the document
  std::optional<std::uint32_t> crc;           ///< +56
  std::optional<std::uint8_t> reserved_60;    ///< +60, not in the document
  std::optional<std::uint8_t> reserved_61;    ///< +61, not in the document
  std::optional<std::uint8_t> priority;       ///< +62
  std::optional<std::uint8_t> reserved_63;    ///< +63, not in the document
  std::optional<std::uint32_t> msg_len;       ///< +64; decoded as found, written from `msg`
  /// The message bytes, the only part after the fixed part; absent when the
  /// object is fixed_part_short, and written as empty when absent.
  std::optional<std::span<const std::byte>> msg;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most50_message> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

/// Type 85 (MOST §3.27); layout: format-notes §12.5. Version-2 header; the
/// layout of type 84. The document states at most 1014 packet data bytes.
struct most50_pkt {
  /// The struct's object type number; for a struct with accepts_type(), its `kind` is the number decoded and written (see @ref objects_codec).
  static constexpr object_type type = object_type::most50_pkt;
  /// The size in bytes of the object's fixed part on disk (docs/format-notes.md §11).
  static constexpr std::uint32_t disk_fixed_size = 72;
  /// The most bytes the document states for the part: a decode of a longer
  /// part flags exceeds_documented_max; such a struct is still written.
  static constexpr std::uint32_t documented_max_pkt_data = 1014;

  /// The object's header. Decoding fills it; encoding takes its flags, client index or timestamp status, object version and timestamps, and writes the signature, sizes, header version and type itself (see @ref objects_codec).
  object_header header;
  std::optional<std::uint16_t> channel;          ///< +40
  std::optional<std::uint8_t> dir;               ///< +42 (MOST §3.1.4)
  std::optional<std::uint8_t> reserved_43;       ///< +43, not in the document
  std::optional<std::uint32_t> source_adr;       ///< +44
  std::optional<std::uint32_t> dest_adr;         ///< +48
  std::optional<std::uint8_t> transfer_type;     ///< +52, raw (MOST §3.1.13)
  std::optional<std::uint8_t> state;             ///< +53, raw (MOST §3.1.8)
  std::optional<std::uint8_t> ack_nack;          ///< +54, raw (MOST §3.1.9)
  std::optional<std::uint8_t> reserved_55;       ///< +55, not in the document
  std::optional<std::uint32_t> crc;              ///< +56
  std::optional<std::uint8_t> reserved_60;       ///< +60, not in the document
  std::optional<std::uint8_t> reserved_61;       ///< +61, not in the document
  std::optional<std::uint8_t> priority;          ///< +62
  std::optional<std::uint8_t> reserved_63;       ///< +63, not in the document
  std::optional<std::uint32_t> pkt_data_length;  ///< +64; decoded as found, written from `pkt_data`
  /// The packet's data bytes, the only part after the fixed part; absent when the
  /// object is fixed_part_short, and written as empty when absent.
  std::optional<std::span<const std::byte>> pkt_data;
  /// The object's bytes after the last present member or part, viewed in place (see @ref objects_codec).
  std::span<const std::byte> trailing;
  /// What the typed decode noticed; fixed_part_short among them also steers encoding (see @ref objects_codec).
  object_flags anomalies = object_flags::none;

  /// Decodes an object of a type it accepts into the struct (see @ref objects_codec).
  BLFX_API static result<most50_pkt> decode(object_view view);
  /// The object's size in bytes as encode_to() writes it, or why it cannot be written (see @ref objects_codec).
  BLFX_API result<std::uint64_t> encoded_size(const encode_options& options) const;
  /// Encodes the struct into `out`, which must hold at least encoded_size() bytes (see @ref objects_codec).
  BLFX_API result<void> encode_to(std::span<std::byte> out, const encode_options& options) const;
  /// Encodes the struct in one call, through one request to `output` (see @ref objects_codec).
  BLFX_API result<void> encode_with(const encode_options& options, const output_provider& output) const;
};

}  // namespace blfx

#endif
