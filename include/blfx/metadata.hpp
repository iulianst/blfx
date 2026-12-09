// Metadata documents: XML or other text a measurement stores beside its
// objects (BINLOG manual §2.29, §2.30, §4.2). A document is written as one
// or more type-65 objects of source 2 (CAN_and_General §3.21), each holding
// at most 2048 of its bytes, its type in the top byte of +36, and the
// closing tail lists the place of each document's first byte
// (docs/format-notes.md §12.1, §15). writer::write_metadata writes one.
#ifndef BLFX_METADATA_HPP
#define BLFX_METADATA_HPP

#include <cstdint>

namespace blfx {

// The manual's predefined document types. Any other byte is accepted too:
// 0x81 to 0xFF are further user-defined types.
namespace metadata_type {
inline constexpr std::uint8_t general = 0x01;
inline constexpr std::uint8_t channel = 0x02;
inline constexpr std::uint8_t identity = 0x03;
inline constexpr std::uint8_t user_defined = 0x80;
}  // namespace metadata_type

}  // namespace blfx

#endif
