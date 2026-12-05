// blfx's one stop for a broken internal invariant (internal): a bug in
// blfx's own code, never a property of a file, so it is not reported as an
// error but stops the process. Defined in types/codec_common.cpp.
#ifndef BLFX_SRC_INTERNAL_ERROR_HPP
#define BLFX_SRC_INTERNAL_ERROR_HPP

namespace blfx::detail {

// Writes "blfx: internal error: <what>" to stderr and aborts.
[[noreturn]] void internal_error(const char* what) noexcept;

}  // namespace blfx::detail

#endif
