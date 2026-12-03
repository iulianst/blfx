// The test structure of the CAN_and_General document (§3.34, type 118):
// decode and encode by the layout rows of layouts/can_general.inc through
// the shared codec (codec_fixed.hpp), whose wide-text parts take their
// width from the object's size (docs/format-notes.md §11, §12.1, §14).
#include "codec_fixed.hpp"
#include "layouts/can_general.inc"

#include <blfx/objects/general.hpp>

#include <tuple>

namespace blfx {

namespace detail {

BLFX_VARIABLE_BINDING(test_structure, test_structure, test_structure_parts,
                      (s.executing_object_identity, s.element_type, s.unique_no, s.action, s.verdict,
                       s.executing_object_name_length, s.name_length, s.text_length),
                      (s.executing_object_name, s.name, s.text));

static_assert(variable_rows_ok<test_structure>, "the layout rows of test_structure do not match its members");
static_assert(wide_parts<test_structure>, "the test structure's parts are wide texts");

}  // namespace detail

BLFX_VARIABLE_CODEC(test_structure)  // type 118 (CAN_and_General §3.34)

}  // namespace blfx
