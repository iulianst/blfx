// Internal access to blfx::writer (internal): for blfx's own tests, a writer
// over a closing sink, made exactly as writer::create(path) makes one over
// the file it opens, a way to count more objects than a test can write, and
// the writer's private steps; for the C interface, a write of an object's
// bytes without a view, a write of an object it builds in place, and the
// comment attributes set so far.
#ifndef BLFX_SRC_API_WRITER_ACCESS_HPP
#define BLFX_SRC_API_WRITER_ACCESS_HPP

#include "../io/closing_sink.hpp"
#include "attribute_store.hpp"

#include <blfx/error.hpp>
#include <blfx/options.hpp>
#include <blfx/writer.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>

namespace blfx::detail {

// Whether `bytes` lie wholly inside `buffer` (std::less: a total order even
// over pointers into different objects). The writer's test for an object
// that lies in its fallback buffer; here so that the tests can check its
// bounds on spans of their own.
[[nodiscard]] inline bool lies_within(std::span<const std::byte> bytes, std::span<const std::byte> buffer) noexcept {
  const std::less<const std::byte*> before;
  return !before(bytes.data(), buffer.data()) &&
         !before(buffer.data() + buffer.size(), bytes.data() + bytes.size());
}

struct writer_access {
  // A writer that treats `sink` as a file it opened: close() closes it and
  // then destroys it.
  static result<writer> create_closing(std::unique_ptr<closing_sink> sink, const writer_options& options);
  // Writes `object` as write(object_view) does, every check included,
  // without building a view of it first.
  static result<void> write_bytes(writer& w, std::span<const std::byte> object);

  // Builds an object into the writer's span of exactly `size` bytes:
  // `fill(context, out)` writes every byte of `out` and returns true, or
  // returns false to refuse the object. It must not throw or call the writer.
  struct fill_ref {
    const void* context;
    bool (*fill)(const void* context, std::span<std::byte> out) noexcept;
  };
  // Writes an object of `size` bytes that `fill` builds, as a typed write
  // writes one: the state checks (a call while the writer is busy writing
  // an object included), the 64 MiB cap (errc::invalid_argument) and
  // `size` < 16 (errc::invalid_object) first, without calling `fill`; then
  // the build, straight into the current container when it fits there, else
  // into the writer's fallback buffer (grown here, the only allocation: a
  // std::bad_alloc leaves the writer as it was); a refused fill is
  // errc::invalid_object and writes nothing; then write(object_view)'s
  // object checks on the bytes built, and the write.
  static result<void> write_disk_form(writer& w, std::uint64_t size, fill_ref fill);
  // Copies `n` bytes, never throwing (std::memcpy's arguments).
  using copy_fn = void (*)(void* out, const void* in, std::size_t n) noexcept;
  // Writes the object that is one copy of the `size` bytes at `object`, whose
  // type was read before and found to be `type`: what write_disk_form() does
  // with a fill that copies them and refuses a copy of another type. Every
  // other check is made on the copy alone, so what the caller's memory becomes
  // meanwhile reaches nothing. True when it was written; false for any
  // refused or failed write (no error is made to say which). `copy`
  // replaces std::memcpy when it is not null. std::bad_alloc propagates as
  // from write_disk_form().
  static bool write_copy(writer& w, const void* object, std::uint32_t size, std::uint32_t type, copy_fn copy);
  // The capacity of the writer's fallback buffer; 0 on a moved-from writer.
  static std::size_t fallback_capacity(const writer& w) noexcept;
  // The writer's steps of a typed write in blfx 0.1 (writer.hpp), for tests.
  static result<encode_options> typed_write_options(const writer& w);
  static result<std::span<std::byte>> typed_write_buffer(writer& w, std::uint64_t size);
  // The call write(const T&) makes when compiled against blfx 0.3's headers,
  // after typed_write_options(), for tests.
  template <class T>
  static result<void> write_typed_with(writer& w, const encode_options& options, const T& typed) {
    return w.write_typed_with(options,
                              writer::encoder_with_ref{std::addressof(typed), &writer::encode_with_thunk<T>});
  }
  // For a test's own type, inside its encode_with(): the size of the object
  // a blfx struct built straight into the writer's container through
  // `output` (writer_output.hpp). 0 when none did, or when `output` is not
  // the writer's.
  static std::size_t built_in_container(const output_provider& output) noexcept;
  // Counts `n` more objects as written whole (see
  // object_writer::count_more_for_testing); nothing on a moved-from writer.
  static void count_more_objects(writer& w, std::uint64_t n) noexcept;
  // Lists `n` more copies of the last metadata document written (nothing
  // without one, or on a moved-from writer), as if that many more had been
  // written, without writing their bytes: the closing tail's cap is
  // reached with it without writing that many documents. std::bad_alloc
  // propagates.
  static void append_metadata_entries_for_testing(writer& w, std::size_t n);
  // The comment attributes set on `w` so far (set_comment_attribute), in
  // the order close() writes them, for the C getters on a write handle;
  // null on a moved-from writer. Valid until the next call that changes
  // the writer.
  static const attribute_store* pending_attributes(const writer& w) noexcept;
};

}  // namespace blfx::detail

#endif
