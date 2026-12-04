// blfx::reader (blfx/reader.hpp): the file header, the closing tail's
// checks, then the object stream.
#include <blfx/config.hpp>
#include <blfx/reader.hpp>
#include <blfx/wide_text.hpp>

#include "../format/container_reader.hpp"
#include "../format/file_header.hpp"
#include "../format/object_stream.hpp"
#include "../format/tail.hpp"
#include "../result_util.hpp"
#include "../types/type_table.hpp"
#include "view_access.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace blfx {

struct reader::impl {
  impl(std::unique_ptr<byte_source> src, const reader_options& opts, const file_info& fi, std::uint64_t end,
       detail::container_reader containers) noexcept
      : source(std::move(src)), options(opts), info(fi), data_end(end), stream(std::move(containers), opts) {}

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
  std::uint64_t data_end;  // where next() stops: the file's end, or a valid tail's start
  detail::object_stream stream;
  tail_info tail;          // filled by open(); only marked dropped after it, never freed
  // open() found the tail valid (or valid without its final container), and
  // no read has refuted the claim since (docs/format-notes.md §15).
  bool claim_held = false;
  detail::claimed_tail claim;  // what open() found at and after 0x48, for each stream
  // return_tail_objects: the final container's objects (the tail
  // container's are tail's), and how many of the two lists next() and
  // skip() have passed since the data region's read ended.
  std::vector<object> final_objects;
  std::size_t served = 0;
  // The views' debug stamp. It lives here, on the heap, so that a move keeps
  // its address and a destruction frees it.
  std::uint64_t generation = 0;
  // BLFX_DEBUG_VIEWS: the object last handed out, in its own allocation.
  std::unique_ptr<std::byte[]> handed;
  // A skip() has started and not returned: set before its first step, so a
  // throw anywhere in it (framing included) leaves it to be finished.
  bool skip_pending = false;

  // Hands the tail claim to a new stream, which stops at 0x48 and may read
  // on to the file's end when the claim falls (object_stream).
  void arm() noexcept {
    if (claim_held) {
      stream.allow_extension(claim);
    }
  }

  // With return_tail_objects, once the data region's read has ended (the
  // stream's frame() gave its end) and while the claim stands: the next of
  // the tail container's objects, then of the final container's, in file
  // order, from the copies open() made; none when all were passed.
  [[nodiscard]] const object* to_serve() const noexcept {
    if (!options.return_tail_objects || !claim_held) {
      return nullptr;
    }
    const std::span<const object> tail_objects = tail.objects();
    if (served < tail_objects.size()) {
      return &tail_objects[served];
    }
    const std::size_t i = served - tail_objects.size();
    return i < final_objects.size() ? &final_objects[i] : nullptr;
  }

  // After every stream call, an error included: a refuted claim reports
  // not_a_boundary at 0x48 from now on, the data region is the whole file
  // (for rewind() too), and tail() reports nothing (its storage kept, so
  // nothing a caller took from it before is freed).
  void sync() noexcept {
    if (claim_held && stream.claim_refuted()) {
      claim_held = false;
      data_end = info.actual_file_size;
      info.tail = tail_status::not_a_boundary;
      info.tail_check_offset = info.tail_offset;
      detail::tail_access::drop(tail);
    }
  }

  // Applies a refuted claim when the call that holds it returns, an error
  // or a throw included.
  struct claim_sync {
    impl& state;
    explicit claim_sync(impl& s) noexcept : state(s) {}
    claim_sync(const claim_sync&) = delete;
    claim_sync& operator=(const claim_sync&) = delete;
    ~claim_sync() { state.sync(); }
  };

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
      sync();
      if (to_serve() != nullptr) {
        ++served;  // a tail object: not counted in objects_read
        return true;
      }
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
  // The tail claim is checked before the first object, since it decides
  // where the data region ends (docs/format-notes.md §15). A valid tail is
  // read, the objects after 0x48 kept for tail() (return_tail_objects
  // serves them from next() too once the data region's read has ended);
  // any other outcome reads the whole file.
  auto checked = detail::check_tail(*source, header.value(), size, options);
  if (!checked) {
    return detail::fail(std::move(checked).error());
  }
  detail::tail_check& tc = checked.value();
  const std::uint64_t data_end = tc.data_end;
  auto containers = detail::container_reader::open(*source, header.value().header_length, data_end, options);
  if (!containers) {
    return detail::fail(std::move(containers).error());
  }
  file_info fi = info_from(header.value(), size);
  fi.tail = tc.status;
  fi.tail_check_offset = tc.check_offset;
  auto state = std::make_unique<impl>(std::move(source), options, fi, data_end, std::move(containers).value());
  detail::tail_access::fill(state->tail, std::move(tc.objects), std::move(tc.attributes));
  state->claim_held = tc.status == tail_status::valid || tc.status == tail_status::final_container_missing;
  state->claim = detail::claimed_tail{tc.data_end, size, tc.after_size, tc.after_head, tc.after_head_size};
  state->final_objects = std::move(tc.final_objects);
  state->arm();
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
  const impl::claim_sync sync{*impl_};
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
    impl_->sync();
    if (const object* o = impl_->to_serve()) {
      return std::optional<object_header>{o->view().header()};
    }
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
  const impl::claim_sync sync{*impl_};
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
    impl_->sync();
    const object* o = impl_->to_serve();
    if (o == nullptr) {
      return std::optional<object_view>{};
    }
    // A tail object, as tail() holds it; not counted in objects_read.
    object_view served = o->view();
#if BLFX_DEBUG_VIEWS
    // Its own allocation, freed at the next invalidating call, as for any
    // object handed out (made before the count moves on).
    const std::span<const std::byte> held = served.bytes();
    auto copy = std::make_unique_for_overwrite<std::byte[]>(held.size());
    std::copy(held.begin(), held.end(), copy.get());
    impl_->handed = std::move(copy);
    served = detail::view_access::make(
        served.header(), std::span<const std::byte>{impl_->handed.get(), held.size()},
        static_cast<std::size_t>(served.body().data() - held.data()), served.anomalies(), &impl_->generation,
        impl_->generation);
#endif
    ++impl_->served;
    return std::optional<object_view>{served};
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
  impl_->sync();
  s.release();
  ++impl_->info.objects_read;
  return std::optional<object_view>{view};
}

result<bool> reader::skip() {
  if (!impl_) {
    return detail::fail(invalid_state());
  }
  impl_->invalidate();
  const impl::claim_sync sync{*impl_};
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
  auto containers = detail::container_reader::open(*impl_->source, impl_->info.header_length, impl_->data_end,
                                                   impl_->options);
  if (!containers) {
    return detail::fail(std::move(containers).error());
  }
  impl_->stream = detail::object_stream(std::move(containers).value(), impl_->options);
  impl_->arm();  // a claim still held; after a refuted one data_end is the file's end
  impl_->served = 0;
  impl_->skip_pending = false;  // the skip's object is no longer ahead
  return {};
}

const tail_info& reader::tail() {
  // Only what open() stored: no file byte is read and no view invalidated.
  static const tail_info empty{};
  return impl_ ? impl_->tail : empty;
}

std::span<const object> tail_info::objects() const noexcept {
  return dropped_ ? std::span<const object>{} : std::span<const object>{objects_};
}

bool tail_info::index_decoded() const noexcept { return index_decoded_; }

std::span<const comment_attribute> tail_info::comment_attributes() const noexcept {
  return dropped_ ? std::span<const comment_attribute>{} : std::span<const comment_attribute>{attributes_};
}

namespace {

// The units of one part of a well-formed attribute; none for a malformed
// one, whose width is unknown.
std::optional<wide_text> units_of(const comment_attribute& a, const std::vector<std::byte>& part) {
  if (a.malformed || (a.width != 2 && a.width != 4)) {
    return std::nullopt;
  }
  auto t = wide_text::from_bytes(part, a.width);
  if (!t) {
    return std::nullopt;
  }
  return t.value();
}

}  // namespace

std::string comment_attribute::name_utf8() const {
  const auto t = units_of(*this, name);
  return t ? t->to_utf8() : std::string{};
}

std::string comment_attribute::value_utf8() const {
  const auto t = units_of(*this, value);
  return t ? t->to_utf8() : std::string{};
}

std::u16string comment_attribute::name_utf16() const {
  const auto t = units_of(*this, name);
  return t ? t->to_utf16() : std::u16string{};
}

std::u16string comment_attribute::value_utf16() const {
  const auto t = units_of(*this, value);
  return t ? t->to_utf16() : std::u16string{};
}

std::u32string comment_attribute::name_utf32() const {
  const auto t = units_of(*this, name);
  return t ? t->to_utf32() : std::u32string{};
}

std::u32string comment_attribute::value_utf32() const {
  const auto t = units_of(*this, value);
  return t ? t->to_utf32() : std::u32string{};
}

}  // namespace blfx
