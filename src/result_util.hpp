// How blfx's own code returns an error from a function returning result<T>
// (internal). result is either blfx's own type, made from a blfx::error, or
// std::expected, made from std::unexpected<blfx::error>; every error return
// goes through fail() so the code reads the same in both builds.
#ifndef BLFX_SRC_RESULT_UTIL_HPP
#define BLFX_SRC_RESULT_UTIL_HPP

#include <blfx/error.hpp>

#include <cstdint>
#include <string>
#include <utility>

namespace blfx::detail {

#if BLFX_RESULT_IS_STD_EXPECTED
inline std::unexpected<error> fail(error e) { return std::unexpected<error>(std::move(e)); }
#else
inline error fail(error e) { return e; }
#endif

// An error with a code, a message and the file offset it concerns.
inline auto fail(errc code, std::string message, std::uint64_t file_offset = 0) {
  return fail(error{code, file_offset, 0, 0, false, std::move(message)});
}

}  // namespace blfx::detail

#endif
