// Internal access to blfx::writer (internal): for blfx's own tests, a writer
// over a closing sink, made exactly as writer::create(path) makes one over
// the file it opens, and a way to count more objects than a test can write;
// for the C interface, a write of an object's bytes without a view.
#ifndef BLFX_SRC_API_WRITER_ACCESS_HPP
#define BLFX_SRC_API_WRITER_ACCESS_HPP

#include "../io/closing_sink.hpp"

#include <blfx/error.hpp>
#include <blfx/options.hpp>
#include <blfx/writer.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace blfx::detail {

struct writer_access {
  // A writer that treats `sink` as a file it opened: close() closes it and
  // then destroys it.
  static result<writer> create_closing(std::unique_ptr<closing_sink> sink, const writer_options& options);
  // Writes `object` as write(object_view) does, every check included,
  // without building a view of it first.
  static result<void> write_bytes(writer& w, std::span<const std::byte> object);
  // Counts `n` more objects as written whole (see
  // object_writer::count_more_for_testing); nothing on a moved-from writer.
  static void count_more_objects(writer& w, std::uint64_t n) noexcept;
};

}  // namespace blfx::detail

#endif
