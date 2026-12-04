// The object of the TPDiag document (type 119; TPDiag §3.1): decode and
// encode by the layout rows of layouts/tpdiag.inc through the shared codec
// (codec_fixed.hpp; docs/format-notes.md §11, §12.6).
#include "codec_fixed.hpp"
#include "layouts/tpdiag.inc"

#include <blfx/objects/tpdiag.hpp>

#include <tuple>

namespace blfx {

namespace detail {

BLFX_VARIABLE_BINDING(diag_request_interpretation, diag_request_interpretation, diag_request_interpretation_parts,
                      (s.diag_description_handle, s.diag_variant_handle, s.diag_service_handle,
                       s.ecu_qualifier_length, s.variant_qualifier_length, s.service_qualifier_length),
                      (s.ecu_qualifier, s.variant_qualifier, s.service_qualifier));

// Checked here by name, and again inside decode_variable, variable_size and
// encode_variable.
static_assert(variable_rows_ok<diag_request_interpretation>,
              "the layout rows of diag_request_interpretation do not match its members");

}  // namespace detail

BLFX_VARIABLE_CODEC(diag_request_interpretation)  // type 119 (TPDiag §3.1)

}  // namespace blfx
