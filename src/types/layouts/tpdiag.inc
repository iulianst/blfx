// Layout rows of the TPDiag document's objects (internal; included by the
// codecs only): one row per member of the measured C structure, in
// declaration order, named as the document names it: disk offset, size,
// kind, 64-bit offset, 32-bit Windows offset (docs/format-notes.md §11,
// §12.6).
//
// Type 119's fixed part on disk is its 32-bit structure up to its first
// pointer member, so the three pointer rows (kind pointer, the 32-bit 4-byte
// slots, with the 64-bit pointers' offsets) lie past the fixed part and are
// never written; each part row pairs a pointer with its length member.
//
// Each table is written from the measured layouts. The shared codec
// (codec_fixed.hpp) checks the rows against the struct's members at compile
// time; the tests check the codec against byte images written by hand, and
// the rows' names and offsets against a hand table, independently of these
// rows.
#ifndef BLFX_SRC_TYPES_LAYOUTS_TPDIAG_INC
#define BLFX_SRC_TYPES_LAYOUTS_TPDIAG_INC

#include "../layout.hpp"

namespace blfx::detail::layouts {

using mk = member_kind;

// Type 119, VBLDiagRequestInterpretation (TPDiag §3.1): fixed part 56 bytes,
// no gap; the three qualifiers follow in the document's order.
inline constexpr member_row diag_request_interpretation[] = {
    {"mHeader", 0, 32, mk::bytes, 0, 0},
    {"mDiagDescriptionHandle", 32, 4, mk::u32, 32, 32},
    {"mDiagVariantHandle", 36, 4, mk::u32, 36, 36},
    {"mDiagServiceHandle", 40, 4, mk::u32, 40, 40},
    {"mEcuQualifierLength", 44, 4, mk::u32, 44, 44},
    {"mVariantQualifierLength", 48, 4, mk::u32, 48, 48},
    {"mServiceQualifierLength", 52, 4, mk::u32, 52, 52},
    {"mEcuQualifier", 56, 4, mk::pointer, 56, 56},
    {"mVariantQualifier", 60, 4, mk::pointer, 64, 60},
    {"mServiceQualifier", 64, 4, mk::pointer, 72, 64},
};
inline constexpr variable_part_row diag_request_interpretation_parts[] = {
    {"mEcuQualifier", 44, 4, 1, 56, 56},
    {"mVariantQualifier", 48, 4, 1, 64, 60},
    {"mServiceQualifier", 52, 4, 1, 72, 64},
};

}  // namespace blfx::detail::layouts

#endif
