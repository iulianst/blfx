// How the reader makes object views (internal): object_view's constructor
// is private, so that only blfx hands out views.
#ifndef BLFX_SRC_API_VIEW_ACCESS_HPP
#define BLFX_SRC_API_VIEW_ACCESS_HPP

#include <blfx/error.hpp>
#include <blfx/object.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace blfx::detail {

struct view_access {
  static object_view make(const object_header& header, std::span<const std::byte> bytes, std::size_t body_offset,
                          object_flags anomalies, const std::uint64_t* generation, std::uint64_t stamp) noexcept {
    return object_view(header, bytes, body_offset, anomalies, generation, stamp);
  }
  // The result the reader's next() returns for an object of `bytes` (osz of
  // them): a view whose header is decoded from its own bytes
  // (decode_common_header with osz `object_size`) straight into the view
  // the result holds, so it is written once, where the caller receives it;
  // the body offset that decode gives; and the anomalies `stream_flags`
  // plus its header version's for type `type` (framed_anomalies,
  // docs/format-notes.md §9). Defined inline beside its one caller,
  // the reader's next() (src/api/reader.cpp), and used nowhere else.
  static inline result<std::optional<object_view>> make_decoded(std::span<const std::byte> bytes,
                                                                std::uint32_t object_size, std::uint32_t type,
                                                                object_flags stream_flags,
                                                                const std::uint64_t* generation, std::uint64_t stamp);
  // A copy of `view` (its stamp included) with these anomalies.
  static object_view with_anomalies(const object_view& view, object_flags anomalies) noexcept {
    object_view copy = view;
    copy.anomalies_ = anomalies;
    return copy;
  }

private:
  // Half of make_decoded(): a view of `bytes` with no header, body offset 0
  // and no anomalies. It is never handed out as it is: make_decoded()
  // decodes into it at once (decode_header).
  static object_view make_undecoded(std::span<const std::byte> bytes, const std::uint64_t* generation,
                                    std::uint64_t stamp) noexcept {
    return object_view(object_header{}, bytes, 0, object_flags::none, generation, stamp);
  }
  static inline void decode_header(object_view& view, std::uint32_t object_size, std::uint32_t type,
                                   object_flags stream_flags) noexcept;
};

}  // namespace blfx::detail

#endif
