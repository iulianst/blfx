// object_view's accessors and the owning object (blfx/object.hpp). The
// accessors are compiled into the library so that the debug check follows
// the library's configuration, never the consumer's macros.
#include <blfx/config.hpp>
#include <blfx/object.hpp>

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace blfx {

namespace {

#if BLFX_DEBUG_VIEWS
[[noreturn]] void view_check_failed() noexcept {
  std::fputs("blfx: stale object_view\n", stderr);
  std::fflush(stderr);
  std::abort();
}
#endif

// The debug check: a view from a reader carries the reader's generation
// counter and its value when the view was made; any later invalidating call
// changes the counter. It does not use assert(): it holds whatever NDEBUG
// says.
inline void check_stamp([[maybe_unused]] const std::uint64_t* generation, [[maybe_unused]] std::uint64_t stamp) noexcept {
#if BLFX_DEBUG_VIEWS
  if (generation != nullptr && *generation != stamp) {
    view_check_failed();
  }
#endif
}

}  // namespace

object_view::object_view(const object_header& header, std::span<const std::byte> bytes, std::size_t body_offset,
                         object_flags anomalies, const std::uint64_t* generation, std::uint64_t stamp) noexcept
    : header_(header),
      bytes_(bytes),
      body_offset_(body_offset <= bytes.size() ? body_offset : bytes.size()),
      anomalies_(anomalies),
      generation_(generation),
      stamp_(stamp) {}

const object_header& object_view::header() const noexcept {
  check_stamp(generation_, stamp_);
  return header_;
}

std::span<const std::byte> object_view::bytes() const noexcept {
  check_stamp(generation_, stamp_);
  return bytes_;
}

std::span<const std::byte> object_view::body() const noexcept {
  check_stamp(generation_, stamp_);
  return bytes_.subspan(body_offset_);
}

std::uint32_t object_view::type() const noexcept {
  check_stamp(generation_, stamp_);
  return header_.object_type_raw;
}

object_flags object_view::anomalies() const noexcept {
  check_stamp(generation_, stamp_);
  return anomalies_;
}

object::object(object_view view) : header_(view.header()), body_offset_(0), anomalies_(view.anomalies()) {
  const std::span<const std::byte> all = view.bytes();
  bytes_.assign(all.begin(), all.end());
  body_offset_ = all.size() - view.body().size();  // body() is a suffix of bytes()
}

object_view object::view() const noexcept {
  return object_view(header_, std::span<const std::byte>{bytes_.data(), bytes_.size()}, body_offset_, anomalies_,
                     nullptr, 0);
}

}  // namespace blfx
