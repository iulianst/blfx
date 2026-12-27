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
  // docs/format-notes.md §9). Defined inline with reader::impl, whose
  // hand_out() is its one caller (src/api/reader_impl.hpp).
  static inline result<std::optional<object_view>> make_decoded(std::span<const std::byte> bytes,
                                                                std::uint32_t object_size, std::uint32_t type,
                                                                object_flags stream_flags,
                                                                const std::uint64_t* generation, std::uint64_t stamp);
  // A view of `bytes` with no header, body offset 0 and no anomalies, for
  // the C interface's read (reader_access::next_for_read), which uses only
  // the bytes: the C interface reports the header its peek decoded.
  // Internal: never handed to a C++ caller.
  static object_view make_bytes_only(std::span<const std::byte> bytes, const std::uint64_t* generation,
                                     std::uint64_t stamp) noexcept {
    return make_undecoded(bytes, generation, stamp);
  }
  // A copy of `view` (its stamp included) with these anomalies.
  static object_view with_anomalies(const object_view& view, object_flags anomalies) noexcept {
    object_view copy = view;
    copy.anomalies_ = anomalies;
    return copy;
  }

private:
  // Half of make_decoded(): a view of `bytes` with no header, body offset 0
  // and no anomalies. It never reaches a C++ caller as it is: make_decoded()
  // decodes into it at once (decode_header), and make_bytes_only() gives it
  // only to the C interface's read.
  static object_view make_undecoded(std::span<const std::byte> bytes, const std::uint64_t* generation,
                                    std::uint64_t stamp) noexcept {
#if defined(_MSC_VER) && !defined(__clang__)
    // MSVC builds a temporary object_header{} with one store per field and
    // the view's constructor then copies it in 16-byte blocks, a load that
    // stalls on store forwarding for every object read. A constant empty
    // header, never just stored, is copied without it. GCC and Clang keep
    // the temporary.
    static constexpr object_header empty_header{};
    return object_view(empty_header, bytes, 0, object_flags::none, generation, stamp);
#else
    return object_view(object_header{}, bytes, 0, object_flags::none, generation, stamp);
#endif
  }
  static inline void decode_header(object_view& view, std::uint32_t object_size, std::uint32_t type,
                                   object_flags stream_flags) noexcept;
};

}  // namespace blfx::detail

#endif
