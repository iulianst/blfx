// blfx::reader (blfx/reader.hpp): the file header, the closing tail's
// checks, then the object stream.
#include <blfx/config.hpp>
#include <blfx/reader.hpp>
#include <blfx/wide_text.hpp>

#include "../format/container_reader.hpp"
#include "../format/file_header.hpp"
#include "../format/metadata_scan.hpp"
#include "../format/object_stream.hpp"
#include "../format/recording_source.hpp"
#include "../format/seek_index.hpp"
#include "../format/tail.hpp"
#include "../result_util.hpp"
#include "../types/seek_key.hpp"
#include "../types/type_table.hpp"
#include "reader_access.hpp"
#include "reader_impl.hpp"
#include "view_access.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <utility>

namespace blfx {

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
  fi.measurement_start_ns = h.measurement_start_ns;
  fi.last_object_time_ns = h.last_object_time_ns;
  fi.time_zone_flags = h.time_zone_flags;
  fi.utc_offset_minutes = h.utc_offset_minutes;
  fi.time_zone = detail::time_zone_of(h);
  return fi;
}

#if BLFX_DEBUG_VIEWS
// Before a reader's state is moved, replaced or destroyed (call_owner.hpp):
// a call on it running on another thread stops the program; so does one
// running on this thread, whose source callback is moving from, assigning to
// or destroying the reader: the call would go on through a reader that is
// gone (the writer aborts the same way, from its sink's callbacks).
void check_no_call(const detail::call_owner* calls) noexcept {
  if (calls != nullptr && calls->held_by_this_thread("reader")) {
    std::fputs("blfx: a reader was destroyed, assigned to or moved from during one of its own calls (from a byte "
               "source callback)\n",
               stderr);
    std::fflush(stderr);
    std::abort();
  }
}
#endif

}  // namespace

reader::reader(std::unique_ptr<impl> state) noexcept : impl_(std::move(state)) {}

reader::reader(reader&& other) noexcept {
#if BLFX_DEBUG_VIEWS
  check_no_call(other.impl_ ? &other.impl_->calls : nullptr);
#endif
  impl_ = std::move(other.impl_);
  if (impl_) {
    ++impl_->generation;  // views taken before the move fail the debug check
  }
}

reader& reader::operator=(reader&& other) noexcept {
  if (this != &other) {
#if BLFX_DEBUG_VIEWS
    check_no_call(impl_ ? &impl_->calls : nullptr);
    check_no_call(other.impl_ ? &other.impl_->calls : nullptr);
#endif
    impl_ = std::move(other.impl_);
    if (impl_) {
      ++impl_->generation;
    }
  }
  return *this;
}

reader::~reader() {
#if BLFX_DEBUG_VIEWS
  check_no_call(impl_ ? &impl_->calls : nullptr);
#endif
}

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
  // where the data region ends (docs/format-notes.md §15); only whether
  // 0x48 is a container boundary is left open when all else holds, since the
  // walk that tells reads every container's header. A valid tail is
  // read, the objects after 0x48 kept for tail() (return_tail_objects
  // serves them from next() too once the data region's read has ended);
  // any other outcome reads the whole file.
  detail::region_stats ignored;
  auto checked = detail::check_tail_with_stats(*source, header.value(), size, options, ignored,
                                               detail::tail_walk::when_needed);
  if (!checked) {
    return detail::fail(std::move(checked).error());
  }
  detail::tail_check& tc = checked.value();
  const std::uint64_t data_end = tc.walk_pending ? size : tc.data_end;
  auto containers = detail::container_reader::open(*source, header.value().header_length, data_end, options);
  if (!containers) {
    return detail::fail(std::move(containers).error());
  }
  file_info fi = info_from(header.value(), size);
  fi.tail = tc.status;
  fi.tail_check_offset = tc.check_offset;
  auto state = std::make_unique<impl>(std::move(source), options, fi, data_end, std::move(containers).value());
  detail::tail_access::fill(state->tail, std::move(tc.objects), std::move(tc.attributes));
  const bool claim = tc.status == tail_status::valid || tc.status == tail_status::final_container_missing;
  state->claim_pending = claim && tc.walk_pending;
  state->claim_held = claim && !tc.walk_pending;
  state->claim = detail::claimed_tail{tc.data_end, size, tc.after_size, tc.after_head, tc.after_head_size};
  state->final_objects = std::move(tc.final_objects);
  if (claim) {
    // The index points into the tail's copies, which stay where they are
    // for the reader's life.
    state->index.decode(state->tail.objects());
    detail::tail_access::set_index_decoded(state->tail, state->index.decoded());
    detail::tail_access::set_metadata_index_decoded(state->tail,
                                                    detail::metadata_list_has_entry(state->tail.objects()));
  }
  state->arm(state->stream);
  state->sync();  // a data region with no container: 0x48 is the header's end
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
  BLFX_CALL_SCOPE(impl_->calls, "reader");
  impl_->invalidate();
  if (detail::whole_object o; impl_->whole_ahead(o)) {
    return std::optional<object_header>{
        detail::decode_common_header(o.bytes, static_cast<std::uint32_t>(o.bytes.size())).header};
  }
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
    return detail::fail(impl_->ended_with(std::move(framed).error()));
  }
  if (auto settled = impl_->settle(); !settled) {
    return detail::fail(std::move(settled).error());
  }
  if (!framed.value()) {
    if (auto ended = impl_->at_end(); !ended) {
      return detail::fail(std::move(ended).error());
    }
    if (const object* o = impl_->to_serve()) {
      return std::optional<object_header>{o->view().header()};
    }
    return std::optional<object_header>{};
  }
  auto first = s.header_bytes();
  if (!first) {
    return detail::fail(impl_->ended_with(std::move(first).error()));
  }
  if (auto settled = impl_->settle(); !settled) {
    return detail::fail(std::move(settled).error());
  }
  return std::optional<object_header>{detail::decode_common_header(first.value(), s.framed().object_size).header};
}

result<std::optional<object_view>> reader::next() {
  if (!impl_) {
    return detail::fail(invalid_state());
  }
  BLFX_CALL_SCOPE(impl_->calls, "reader");
  impl_->invalidate();
  if (detail::whole_object o; impl_->whole_ahead(o)) {
    return impl_->hand_out_whole(o);
  }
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
    return detail::fail(impl_->ended_with(std::move(framed).error()));
  }
  if (auto settled = impl_->settle(); !settled) {
    return detail::fail(std::move(settled).error());
  }
  if (!framed.value()) {
    if (auto ended = impl_->at_end(); !ended) {
      return detail::fail(std::move(ended).error());
    }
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
    return detail::fail(impl_->ended_with(std::move(taken).error()));
  }
  if (auto settled = impl_->settle(); !settled) {
    return detail::fail(std::move(settled).error());
  }
  return impl_->hand_out(taken.value());
}

result<bool> reader::skip() {
  if (!impl_) {
    return detail::fail(invalid_state());
  }
  BLFX_CALL_SCOPE(impl_->calls, "reader");
  impl_->invalidate();
  if (detail::whole_object o; impl_->whole_ahead(o)) {
    impl_->pass_whole(o);
    return true;
  }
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
  BLFX_CALL_SCOPE(impl_->calls, "reader");
  impl_->invalidate();
  return impl_->restart();
}

result<bool> reader::seek_time(std::uint64_t ns, seek_options options) {
  if (!impl_) {
    return detail::fail(invalid_state());
  }
  BLFX_CALL_SCOPE(impl_->calls, "reader");
  impl_->invalidate();
  const impl::claim_sync sync{*impl_};
  return impl_->seek(ns, options);
}

result<detail::hooked_seek> detail::reader_access::seek_time(reader& r, std::uint64_t ns, const seek_hook& hook) {
  if (!r.impl_) {
    return detail::fail(invalid_state());
  }
  BLFX_CALL_SCOPE(r.impl_->calls, "reader");
  r.impl_->invalidate();
  const reader::impl::claim_sync sync{*r.impl_};
  bool cancelled = false;
  auto sought = r.impl_->seek(ns, seek_options{}, &hook, &cancelled);
  if (!sought) {
    return detail::fail(std::move(sought).error());
  }
  if (cancelled) {
    return hooked_seek::cancelled;
  }
  return sought.value() ? hooked_seek::found : hooked_seek::none;
}

result<void> detail::reader_access::for_each_metadata(reader& r, void* context, metadata_visit_fn visit,
                                                     metadata_scan_probe* probe) {
  if (!r.impl_) {
    return detail::fail(invalid_state());
  }
  BLFX_CALL_SCOPE(r.impl_->calls, "reader");
  if (auto proven = r.impl_->prove(); !proven) {
    return detail::fail(std::move(proven).error());
  }
  // Only the reader's source and what open() kept are used: no stream, view
  // or peek of the reader is touched.
  detail::metadata_region region;
  region.source = r.impl_->source.get();
  region.header_length = r.impl_->info.header_length;
  region.end = r.impl_->data_end;  // 0x48 while the claim stands, else the file's size
  if (r.impl_->claim_held) {
    region.tail_objects = r.impl_->tail.objects();
  }
  return detail::scan_metadata(region, r.impl_->options, context, visit, probe);
}

result<void> reader::check_tail() {
  if (!impl_) {
    return detail::fail(invalid_state());
  }
  BLFX_CALL_SCOPE(impl_->calls, "reader");
  return impl_->prove();
}

const tail_info& reader::tail() {
  // Only what open() stored, once the claim is decided: no view invalidated.
  static const tail_info empty{};
  if (!impl_) {
    return empty;
  }
  BLFX_CALL_SCOPE(impl_->calls, "reader");
  if (!impl_->prove()) {
    return empty;  // the source's error: check_tail() returns it
  }
  return impl_->tail;
}

std::span<const object> tail_info::objects() const noexcept {
  return dropped_ ? std::span<const object>{} : std::span<const object>{objects_};
}

bool tail_info::index_decoded() const noexcept { return !dropped_ && index_decoded_; }

bool tail_info::metadata_index_decoded() const noexcept { return !dropped_ && metadata_index_decoded_; }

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
