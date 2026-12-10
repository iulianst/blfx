/** @file
 * A documented header for the documentation build's tests: every comment
 * character the render check counts survives doxygen.
 */
#ifndef BLFX_PROBE_HPP
#define BLFX_PROBE_HPP

#include <cstdint>

namespace blfx {

/** Probe values. A pointer is written `T*`, a name `snake_case_name`, a
 * path `dir\sub`, a mail `a@b`, a template `vector<int>`, a count `#items`,
 * a ratio `50%` and a flag pair `a & b`. */
enum class probe_kind : std::uint8_t {
    first = 1,   ///< The first kind, `1 < 2`.
    second = 2,  ///< The second kind, `2 > 1`.
};

/** Returns the number of @p kind values (two).
 *
 * @param kind any kind
 * @return 2, whatever `kind` is
 */
int probe_count(probe_kind kind) noexcept;

namespace detail {
/* Not documented: namespace detail is left out of the reference. */
inline int hidden() { return 0; }
}  // namespace detail

}  // namespace blfx

#endif
