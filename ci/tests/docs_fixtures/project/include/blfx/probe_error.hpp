/** @file
 * An error enum registered with std::error_code, and an internal macro.
 */
#ifndef BLFX_PROBE_ERROR_HPP
#define BLFX_PROBE_ERROR_HPP

#include <cstdint>
#include <system_error>

/** @cond BLFX_INTERNAL */
#define BLFX_U8_(value) (static_cast<std::uint8_t>(value))
/** @endcond */

namespace blfx {

/** Probe error codes. */
enum class probe_errc {
    failed = 1,  ///< The probe failed.
};

}  // namespace blfx

/** @cond BLFX_INTERNAL */
template <>
struct std::is_error_code_enum<blfx::probe_errc> : std::true_type {};
/** @endcond */

#endif
