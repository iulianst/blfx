/// @file
/// A header whose file documentation holds a labelled section.
///
/// @section probe_codec The probe codec
/// Encoding writes `a & b` and reads it back.

#ifndef BLFX_PROBE_SECTION_HPP
#define BLFX_PROBE_SECTION_HPP

namespace blfx {

/// Returns 1 (see @ref probe_codec).
int probe_section() noexcept;

}  // namespace blfx

#endif
