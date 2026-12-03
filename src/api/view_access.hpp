// How the reader makes object views (internal): object_view's constructor
// is private, so that only blfx hands out views.
#ifndef BLFX_SRC_API_VIEW_ACCESS_HPP
#define BLFX_SRC_API_VIEW_ACCESS_HPP

#include <blfx/object.hpp>

#include <cstddef>
#include <cstdint>
#include <span>

namespace blfx::detail {

struct view_access {
  static object_view make(const object_header& header, std::span<const std::byte> bytes, std::size_t body_offset,
                          object_flags anomalies, const std::uint64_t* generation, std::uint64_t stamp) noexcept {
    return object_view(header, bytes, body_offset, anomalies, generation, stamp);
  }
  // A copy of `view` (its stamp included) with these anomalies.
  static object_view with_anomalies(const object_view& view, object_flags anomalies) noexcept {
    object_view copy = view;
    copy.anomalies_ = anomalies;
    return copy;
  }
};

}  // namespace blfx::detail

#endif
