// blfx::reader (blfx/reader.hpp): the file header, then the object stream.
#include <blfx/config.hpp>
#include <blfx/reader.hpp>

#include "../format/container_reader.hpp"
#include "../format/file_header.hpp"
#include "../format/object_stream.hpp"
#include "../result_util.hpp"
#include "../types/type_table.hpp"
#include "view_access.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace blfx {

struct reader::impl {
  impl(std::unique_ptr<byte_source> src, const reader_options& opts, const file_info& fi,
       detail::container_reader containers) noexcept
      : source(std::move(src)), options(opts), info(fi), stream(std::move(containers), opts) {}

  // Every call that may reuse or free the bytes a view points at starts
  // here: the views handed out so far fail the debug check from now on, and
  // the debug build's copy of the last object is freed.
  void invalidate() noexcept {
    ++generation;
    handed.reset();
  }

  std::unique_ptr<byte_source> source;  // the container reader points at it
  reader_options options;
  file_info info;
  detail::object_stream stream;
  // The views' debug stamp. It lives here, on the heap, so that a move keeps
  // its address and a destruction frees it.
  std::uint64_t generation = 0;
  // BLFX_DEBUG_VIEWS: the object last handed out, in its own allocation.
  std::unique_ptr<std::byte[]> handed;
  // A skip() has started and not returned: set before its first step, so a
  // throw anywhere in it (framing included) leaves it to be finished.
  bool skip_pending = false;

  // Passes over the next object for the pending skip. Every return, an
  // error included, ends the skip; only a throw leaves it pending.
  result<bool> finish_skip() {
    auto framed = stream.frame();  // a skip that threw part-way is still framed
    if (!framed) {
      skip_pending = false;
      return detail::fail(std::move(framed).error());
    }
    if (!framed.value()) {
      skip_pending = false;
      return false;
    }
    auto d = stream.discard();
    if (!d) {
      skip_pending = false;
      return detail::fail(std::move(d).error());
    }
    stream.release();
    ++info.objects_read;
    skip_pending = false;
    return true;
  }
};

namespace {

error invalid_state() { return error{errc::invalid_state, 0, 0, 0, false, "the reader was moved from"}; }

file_info info_from(const detail::raw_header& h, std::uint64_t actual_size) noexcept {
  file_info fi{};
  fi.header_length = h.header_length;
  fi.version_field = h.version_field;
  fi.application_id = h.application_id;
  fi.compression_level = h.compression_level;
  fi.application_major = h.application_major;
  fi.application_minor = h.application_minor;
  fi.application_build = h.application_build;
  fi.file_length = h.file_length;
  fi.uncompressed_size = h.uncompressed_size;
  fi.object_count = h.object_count;
  fi.measurement_start = h.measurement_start;
  fi.last_object_time = h.last_object_time;
  fi.tail_offset = h.tail_offset;
  fi.tail_length = h.tail_length;
  fi.final_length = h.final_length;
  fi.actual_file_size = actual_size;
  fi.closed = h.file_length != 0;  // a writer that never closed the file left 0x10 zero
  fi.objects_read = 0;
  return fi;
}

}  // namespace

reader::reader(std::unique_ptr<impl> state) noexcept : impl_(std::move(state)) {}

reader::reader(reader&& other) noexcept : impl_(std::move(other.impl_)) {
  if (impl_) {
    ++impl_->generation;  // views taken before the move fail the debug check
  }
}

reader& reader::operator=(reader&& other) noexcept {
  if (this != &other) {
    impl_ = std::move(other.impl_);
    if (impl_) {
      ++impl_->generation;
    }
  }
  return *this;
}

reader::~reader() = default;

result<reader> reader::open(const std::filesystem::path& path, reader_options options) {
  auto source = open_file_source(path);
  if (!source) {
    return detail::fail(std::move(source).error());
  }
  return open(std::move(source).value(), options);
}

result<reader> reader::open(std::unique_ptr<byte_source> source, reader_options options) {
  if (!source) {
    return detail::fail(errc::invalid_argument, "no byte source");
  }
  const std::uint64_t size = source->size();
  std::array<std::byte, detail::file_header_size> head{};
  const std::size_t n = size < head.size() ? static_cast<std::size_t>(size) : head.size();
  auto read = source->read_at(0, std::span<std::byte>{head.data(), n});
  if (!read) {
    return detail::fail(std::move(read).error());
  }
  auto header = detail::parse_file_header(std::span<const std::byte>{head.data(), n}, size);
  if (!header) {
    return detail::fail(std::move(header).error());
  }
  // The data region is the whole file (tail handling comes with the tail).
  auto containers = detail::container_reader::open(*source, header.value().header_length, size, options);
  if (!containers) {
    return detail::fail(std::move(containers).error());
  }
  const file_info fi = info_from(header.value(), size);
  auto state = std::make_unique<impl>(std::move(source), options, fi, std::move(containers).value());
  return reader(std::move(state));
}

const file_info& reader::info() const noexcept {
  static const file_info empty{};
  return impl_ ? impl_->info : empty;
}

result<std::optional<object_header>> reader::peek() {
  if (!impl_) {
    return detail::fail(invalid_state());
  }
  impl_->invalidate();
  detail::object_stream& s = impl_->stream;
  if (impl_->skip_pending) {
    // A skip() that threw part-way: its object is passed over first.
    auto skipped = impl_->finish_skip();
    if (!skipped) {
      return detail::fail(std::move(skipped).error());
    }
  }
  auto framed = s.frame();
  if (!framed) {
    return detail::fail(std::move(framed).error());
  }
  if (!framed.value()) {
    return std::optional<object_header>{};
  }
  auto first = s.header_bytes();
  if (!first) {
    return detail::fail(std::move(first).error());
  }
  return std::optional<object_header>{detail::decode_common_header(first.value(), s.framed().object_size).header};
}

result<std::optional<object_view>> reader::next() {
  if (!impl_) {
    return detail::fail(invalid_state());
  }
  impl_->invalidate();
  detail::object_stream& s = impl_->stream;
  if (impl_->skip_pending) {
    auto skipped = impl_->finish_skip();
    if (!skipped) {
      return detail::fail(std::move(skipped).error());
    }
  }
  auto framed = s.frame();
  if (!framed) {
    return detail::fail(std::move(framed).error());
  }
  if (!framed.value()) {
    return std::optional<object_view>{};
  }
  auto taken = s.take();
  if (!taken) {
    return detail::fail(std::move(taken).error());
  }
  std::span<const std::byte> bytes = taken.value();
  const std::uint64_t* stamp_of = nullptr;
#if BLFX_DEBUG_VIEWS
  // Every object handed out gets its own allocation, freed at the next
  // invalidating call: a span read after that is a use after free.
  auto copy = std::make_unique_for_overwrite<std::byte[]>(bytes.size());
  std::copy(bytes.begin(), bytes.end(), copy.get());
  impl_->handed = std::move(copy);
  bytes = std::span<const std::byte>{impl_->handed.get(), bytes.size()};
  stamp_of = &impl_->generation;
#endif
  const detail::decoded_header d = detail::decode_common_header(bytes, s.framed().object_size);
  // header_mismatch is known once the object is framed: its type number
  // names the header its objects carry (format-notes §9).
  const object_flags flags =
      s.framed().flags | detail::header_version_flags(s.framed().type, d.header.header_version);
  const object_view view = detail::view_access::make(d.header, bytes, d.body_offset, flags, stamp_of,
                                                     stamp_of != nullptr ? impl_->generation : 0);
  s.release();
  ++impl_->info.objects_read;
  return std::optional<object_view>{view};
}

result<bool> reader::skip() {
  if (!impl_) {
    return detail::fail(invalid_state());
  }
  impl_->invalidate();
  // Recorded before anything can throw; a skip() that threw part-way is
  // finished here (one object, not two), or by the next next() or peek().
  impl_->skip_pending = true;
  return impl_->finish_skip();
}

result<void> reader::rewind() {
  if (!impl_) {
    return detail::fail(invalid_state());
  }
  impl_->invalidate();
  auto containers = detail::container_reader::open(*impl_->source, impl_->info.header_length,
                                                   impl_->info.actual_file_size, impl_->options);
  if (!containers) {
    return detail::fail(std::move(containers).error());
  }
  impl_->stream = detail::object_stream(std::move(containers).value(), impl_->options);
  impl_->skip_pending = false;  // the skip's object is no longer ahead
  return {};
}

}  // namespace blfx
