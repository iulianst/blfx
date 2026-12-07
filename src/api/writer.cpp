// blfx::writer (blfx/writer.hpp): the provisional header, the object stream
// in containers, failure handling and the header rewrite at close
// (docs/format-notes.md §8).
#include <blfx/reader.hpp>
#include <blfx/writer.hpp>

#include "../format/file_header.hpp"
#include "../format/last_object_time.hpp"
#include "../format/object_writer.hpp"
#include "../io/closing_sink.hpp"
#include "../result_util.hpp"
#include "writer_access.hpp"

#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace blfx {

namespace {

constexpr int max_level = 9;  // a higher level acts as 9 (format-notes §4)

error invalid_state(const char* what) { return error{errc::invalid_state, 0, 0, 0, false, what}; }

constexpr const char* moved_from = "the writer was moved from";
constexpr const char* already_closed = "the writer is closed";
constexpr const char* closing = "the writer is closing; call close() again";

std::uint8_t header_level(int level) noexcept {
  return static_cast<std::uint8_t>(std::clamp(level, 0, max_level));
}

// Adds a failed step of close() to its error: the first error becomes it,
// a later one is named in its message (strong guarantee: on a throw,
// `outcome` is unchanged).
void note_step(std::optional<error>& outcome, error e, const char* what) {
  if (!outcome) {
    outcome = std::move(e);
    return;
  }
  outcome->message += std::string("; ") + what + " failed: " + e.message;
}

// The options create() refuses, checked before anything is opened.
result<void> check_options(const writer_options& options) {
  if (options.compression_level < 0) {
    return detail::fail(errc::invalid_argument,
                        "compression level " + std::to_string(options.compression_level) + " is negative");
  }
  if (options.wide_char_width != 2 && options.wide_char_width != 4) {
    return detail::fail(errc::invalid_argument,
                        "wide character width " + std::to_string(options.wide_char_width) + " is not 2 or 4");
  }
  return {};
}

}  // namespace

struct writer::impl {
  impl(std::unique_ptr<byte_sink> s, const writer_options& o, detail::closing_sink* f, detail::object_writer w) noexcept
      : sink(std::move(s)), options(o), file(f), level(o.compression_level), objects(std::move(w)) {}

  std::unique_ptr<byte_sink> sink;  // null after close() for a file the writer opened
  writer_options options;           // application values and start follow the setters
  detail::closing_sink* file;       // the sink, when it is a file the writer opened; else null
  int level;                        // the last level set (containers take it as they start)
  detail::object_writer objects;

  // The first I/O error, or an exception that interrupted a call (whose
  // error is made when it is reported: recording it allocates nothing).
  bool failed = false;
  bool failed_by_exception = false;
  std::optional<error> first_error;
  // Whether the sink was cut back to the last whole container since the
  // failure, and the truncate's own error when it was not.
  bool truncated = false;
  std::optional<error> truncate_error;
  // The failure was the sink's flush, which tears nothing: the sink holds
  // every container written whole and the current container is still held
  // whole, so close() writes it (format-notes §8). Cleared once close() has
  // tried that write.
  bool held_kept = false;

  // close() has written the header and flushed: the sink is not written
  // again, and only the closing of the writer's own file and close()'s
  // result are left (a throw during them leaves this set). Until close()
  // returns, write(), flush() and the setters refuse (`closing`), so that
  // nothing is accepted that the header already written would not hold.
  bool finished = false;
  std::optional<error> outcome;  // close()'s error, once finished
  // The writer's own file: its close was called (never called twice), and
  // whether its result has been added to `outcome` yet. When an exception
  // comes between the two (the sink's error text, or adding it), the next
  // close() names the close as interrupted instead.
  bool file_close_called = false;
  bool file_close_noted = false;

  bool closed = false;
  std::optional<error> close_error;  // what close() returned, kept for a second call
  file_info final_info{};

  // The typed write's encode buffer: it grows to the largest object a typed
  // write has encoded and is reused after that.
  std::vector<std::byte> typed_buffer;

  // The error a failed writer reports.
  error failure() const {
    error e = failed_by_exception || !first_error
                  ? error{errc::io_error, objects.good_end(), 0, 0, false,
                          "a write was interrupted by an exception"}
                  : *first_error;
    if (truncate_error) {
      e.message += "; truncating the sink to the last whole container (" + std::to_string(objects.good_end()) +
                   " bytes) failed: " + truncate_error->message;
    }
    return e;
  }

  void try_truncate() {
    auto r = sink->truncate(objects.good_end());
    truncated = r.has_value();
    if (truncated) {
      truncate_error.reset();
    } else {
      truncate_error = std::move(r).error();
    }
  }

  // An I/O error: the writer is failed, and the sink is cut back to the end
  // of the last container written whole, now, before the error returns.
  error on_io_error(error e) {
    if (!failed) {
      failed = true;
      first_error = std::move(e);
    }
    try_truncate();
    return failure();
  }

  // A failed sink flush: the writer is failed, but nothing was torn, so
  // nothing is cut and the held container is kept for close().
  error on_flush_error(error e) {
    if (!failed) {
      failed = true;
      first_error = std::move(e);
      truncated = true;  // nothing to cut: the sink ends at the last whole container
      held_kept = true;
    }
    return failure();
  }

  // An exception leaving a call that had begun to write: as an I/O error.
  // The truncate is tried here and, if it throws too, again by close().
  // Nothing once close() has finished with the sink.
  void on_exception() noexcept {
    if (closed || finished || !sink) {
      return;
    }
    if (!failed) {
      failed = true;
      failed_by_exception = true;
    }
    held_kept = false;  // the current container is dropped with the cut
    try {
      try_truncate();
    } catch (...) {
      truncated = false;
    }
  }

  // Runs `step`, turning an exception that leaves it into a failure.
  template <class F>
  auto guarded(F&& step) {
    try {
      return step();
    } catch (...) {
      on_exception();
      throw;
    }
  }

  // The objects the header counts: all of them, or after a failure those
  // whose last byte lies in a container written whole.
  // A writer whose failure kept the held container counts it too: close()
  // writes it.
  detail::object_tally tally() const noexcept {
    return failed && !held_kept ? objects.committed() : objects.placed();
  }

  // The header as close() writes it now (with_held: the current container's
  // payload counted in 0x18, as statistics() reports it).
  detail::raw_header header(bool with_held) const noexcept {
    detail::raw_header h;
    h.version_field = options.version_field;
    h.application_id = options.application_id;
    h.application_major = options.application_major;
    h.application_minor = options.application_minor;
    h.application_build = options.application_build;
    h.compression_level = header_level(level);
    h.file_length = objects.good_end();
    // 144 plus 32 plus the uncompressed payload of each container; the pads
    // are not counted (format-notes §2). Neither sum can reach 2^64.
    // These sums wrap only in the case container_writer describes (more
    // than about 4 PiB of containers written).
    h.uncompressed_size = detail::file_header_size + objects.containers_size();
    if (with_held && (!failed || held_kept) && objects.held() != 0) {
      h.uncompressed_size += detail::container_header_size + objects.held();
    }
    const detail::object_tally t = tally();
    h.object_count = detail::header_object_count(t.count);
    h.measurement_start = options.measurement_start.value_or(system_time{});
    h.last_object_time = detail::last_object_time(options.measurement_start, t.last);
    return h;  // tail fields zero: no tail is written (format-notes §8)
  }
};

namespace {

file_info info_from(const detail::raw_header& h, std::uint64_t sink_size, bool closed) noexcept {
  file_info fi{};
  fi.header_length = detail::file_header_size;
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
  fi.actual_file_size = sink_size;
  fi.closed = closed;
  return fi;
}

}  // namespace

writer::writer(std::unique_ptr<impl> state) noexcept : impl_(std::move(state)) {}

writer::writer(writer&& other) noexcept = default;

writer& writer::operator=(writer&& other) noexcept {
  if (this != &other) {
    if (impl_ && !impl_->closed) {
      try {
        (void)close();
      } catch (...) {
      }
    }
    impl_ = std::move(other.impl_);
  }
  return *this;
}

writer::~writer() {
  if (impl_ && !impl_->closed) {
    try {
      (void)close();
    } catch (...) {
    }
  }
}

result<writer> writer::create(const std::filesystem::path& path, writer_options options) {
  // Checked before the file is opened: opening empties an existing file.
  auto checked = check_options(options);
  if (!checked) {
    return detail::fail(std::move(checked).error());
  }
  auto sink = detail::create_closing_file_sink(path);
  if (!sink) {
    return detail::fail(std::move(sink).error());
  }
  detail::closing_sink* const file = sink.value().get();
  return make(std::unique_ptr<byte_sink>(std::move(sink).value()), options, file);
}

result<writer> writer::create(std::unique_ptr<byte_sink> sink, writer_options options) {
  return make(std::move(sink), options, nullptr);
}

// Checks the arguments, allocates everything the writer needs, then writes
// the provisional header.
result<writer> writer::make(std::unique_ptr<byte_sink> sink, const writer_options& options,
                            detail::closing_sink* file) {
  if (!sink) {
    return detail::fail(errc::invalid_argument, "no byte sink");
  }
  auto checked = check_options(options);
  if (!checked) {
    return detail::fail(std::move(checked).error());
  }
  if (sink->size() != 0) {
    return detail::fail(errc::invalid_argument, "the sink is not empty");
  }
  auto objects = detail::object_writer::make(detail::file_header_size);
  if (!objects) {
    return detail::fail(std::move(objects).error());
  }
  auto state = std::make_unique<impl>(std::move(sink), options, file, std::move(objects).value());
  // The provisional header (format-notes §2, §8): what is known now, every
  // statistic zero, so that the file reads as not closed until close().
  const auto head = detail::provisional_header(state->header(false));
  auto w = state->sink->write(head);
  if (!w) {
    return detail::fail(std::move(w).error());
  }
  return writer(std::move(state));
}

result<void> writer::write(object_view object) { return write_encoded(object.bytes()); }

result<encode_options> writer::typed_write_options() const {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  const impl& s = *impl_;
  if (s.closed) {
    return detail::fail(invalid_state(already_closed));
  }
  if (s.finished) {
    return detail::fail(invalid_state(closing));
  }
  if (s.failed) {
    return detail::fail(s.failure());
  }
  encode_options o;
  o.wide_char_width = s.options.wide_char_width;
  o.can_fd_form = s.options.can_fd_form;
  return o;
}

result<std::span<std::byte>> writer::typed_write_buffer(std::uint64_t size) {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  // The same cap write() applies to every object, checked before the
  // buffer grows, so a struct never makes the writer allocate more.
  if (size > detail::max_written_object) {
    return detail::fail(errc::invalid_argument, "an object of " + std::to_string(size) +
                                                    " bytes is larger than the reader's default object cap of " +
                                                    std::to_string(detail::max_written_object) + " bytes");
  }
  const auto n = static_cast<std::size_t>(size);  // at most 64 MiB here
  std::vector<std::byte>& b = impl_->typed_buffer;
  if (b.size() < n) {
    b.resize(n);
  }
  return std::span<std::byte>{b.data(), n};
}

// The body of every write: write(object_view), the typed write and the C
// interface's BLWriteObject. check_object() makes every check
// object_view::from_bytes() makes (at least 16 bytes, "LOBJ", a size field
// of at least 16 equal to the span's size) and adds the object cap and the
// type-10 rule, so the bytes are checked here without building a view.
result<void> writer::write_encoded(std::span<const std::byte> bytes) {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  impl& s = *impl_;
  if (s.closed) {
    return detail::fail(invalid_state(already_closed));
  }
  if (s.finished) {
    return detail::fail(invalid_state(closing));
  }
  if (s.failed) {
    return detail::fail(s.failure());
  }
  auto checked = detail::check_object(bytes, s.options.allow_container_objects);
  if (!checked) {
    return checked;
  }
  return s.guarded([&]() -> result<void> {
    auto r = s.objects.write(*s.sink, bytes, s.level);
    if (!r) {
      return detail::fail(s.on_io_error(std::move(r).error()));
    }
    return {};
  });
}

result<void> writer::set_application(std::uint8_t id, std::uint8_t major, std::uint8_t minor, std::uint8_t build) {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  if (impl_->closed) {
    return detail::fail(invalid_state(already_closed));
  }
  if (impl_->finished) {
    return detail::fail(invalid_state(closing));
  }
  impl_->options.application_id = id;
  impl_->options.application_major = major;
  impl_->options.application_minor = minor;
  impl_->options.application_build = build;
  return {};
}

result<void> writer::set_compression_level(int level) {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  if (impl_->closed) {
    return detail::fail(invalid_state(already_closed));
  }
  if (impl_->finished) {
    return detail::fail(invalid_state(closing));
  }
  if (level < 0) {
    return detail::fail(errc::invalid_argument, "compression level " + std::to_string(level) + " is negative");
  }
  impl_->level = level;
  return {};
}

result<void> writer::set_measurement_start(const system_time& start) {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  if (impl_->closed) {
    return detail::fail(invalid_state(already_closed));
  }
  if (impl_->finished) {
    return detail::fail(invalid_state(closing));
  }
  impl_->options.measurement_start = start;
  return {};
}

result<void> writer::set_comment_attribute(std::u16string_view, std::u16string_view) {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  if (impl_->closed) {
    return detail::fail(invalid_state(already_closed));
  }
  if (impl_->finished) {
    return detail::fail(invalid_state(closing));
  }
  return detail::fail(errc::not_supported, "comment attributes are not written in this release");
}

result<void> writer::flush(flush_mode mode) {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  impl& s = *impl_;
  if (s.closed) {
    return detail::fail(invalid_state(already_closed));
  }
  if (s.finished) {
    return detail::fail(invalid_state(closing));
  }
  if (s.failed) {
    return detail::fail(s.failure());
  }
  const auto bits = static_cast<unsigned>(mode);
  return s.guarded([&]() -> result<void> {
    if ((bits & static_cast<unsigned>(flush_mode::container)) != 0) {
      auto r = s.objects.end_container(*s.sink);
      if (!r) {
        return detail::fail(s.on_io_error(std::move(r).error()));
      }
    }
    if ((bits & static_cast<unsigned>(flush_mode::file)) != 0) {
      auto r = s.sink->flush();
      if (!r) {
        return detail::fail(s.on_flush_error(std::move(r).error()));
      }
    }
    return {};
  });
}

file_info writer::statistics() const {
  if (!impl_) {
    return file_info{};
  }
  const impl& s = *impl_;
  if (s.closed) {
    return s.final_info;
  }
  if (s.finished) {
    // The header close() wrote; the writer is not closed until close()
    // returns. The sink is not asked: a file the writer opened may be
    // released already.
    file_info fi = s.final_info;
    fi.closed = false;
    return fi;
  }
  return info_from(s.header(true), s.sink->size(), false);
}

result<void> writer::close() {
  if (!impl_) {
    return detail::fail(invalid_state(moved_from));
  }
  impl& s = *impl_;
  if (s.closed) {
    if (s.close_error) {
      return detail::fail(*s.close_error);
    }
    return {};
  }
  return s.guarded([&]() -> result<void> {
    if (!s.finished) {
      // 1. The last container, with its pad (format-notes §8); also after a
      // failed flush, which tore nothing and kept it (its write error, if
      // any, is named in the message).
      std::optional<error> held_error;
      if (!s.failed) {
        auto r = s.objects.end_container(*s.sink);
        if (!r) {
          (void)s.on_io_error(std::move(r).error());
        }
      } else if (s.held_kept) {
        s.held_kept = false;  // tried once: a throw below drops it with the cut
        auto r = s.objects.end_container(*s.sink);
        if (!r) {
          held_error = std::move(r).error();
          s.try_truncate();
        }
      } else if (!s.truncated) {
        // 2. A failed writer whose truncate failed, or was interrupted: once
        // more, so that the header below describes the file.
        s.try_truncate();
      }
      // 3. The header, rewritten in place: after a failure it describes the
      // containers before the failure and the objects they hold whole.
      const detail::raw_header h = s.header(false);
      auto rewritten = s.sink->write_at(0, detail::serialise_file_header(h));
      // 4. Flush.
      auto flushed = s.sink->flush();
      // The error returned: the writer's own failure, else the first failed
      // step; every later failed step is named in its message. Made while
      // the writer's own file is still open: a throw up to here leaves it
      // open, and the next close() redoes these steps on it.
      std::optional<error> outcome;
      if (s.failed) {
        outcome = s.failure();
      }
      if (held_error) {
        note_step(outcome, std::move(*held_error), "writing the container a failed flush kept");
      }
      if (!rewritten) {
        note_step(outcome, std::move(rewritten).error(), "rewriting the file header");
      }
      if (!flushed) {
        note_step(outcome, std::move(flushed).error(), "flushing the sink");
      }
      s.final_info = info_from(h, s.sink->size(), true);
      s.outcome = std::move(outcome);
      s.finished = true;
    }
    // 5. Close a file the writer opened: called once, and the sink is never
    // used again (on_exception does nothing once finished).
    if (s.file != nullptr && !s.file_close_noted) {
      if (!s.file_close_called) {
        s.file_close_called = true;
        auto released = s.file->close();
        if (!released) {
          note_step(s.outcome, std::move(released).error(), "closing the file");
        }
      } else {
        // An exception came after the close was called and before its
        // result was added: its own error is lost; the interruption is named.
        constexpr const char* text = "closing the file was interrupted by an exception";
        if (!s.outcome) {
          s.outcome = error{errc::io_error, 0, 0, 0, false, text};
        } else {
          s.outcome->message += std::string("; ") + text;
        }
      }
      s.file_close_noted = true;
    }
    // The result is made before the writer is marked closed and its own
    // file's sink destroyed: a throw here leaves close() to be called again.
    result<void> done{};
    if (s.outcome) {
      done = detail::fail(*s.outcome);
    }
    s.close_error = std::move(s.outcome);
    s.closed = true;
    if (s.file != nullptr) {
      s.file = nullptr;
      s.sink.reset();
    }
    return done;
  });
}

result<void> copy(reader& from, writer& to) {
  for (;;) {
    auto next = from.next();
    if (!next) {
      return detail::fail(std::move(next).error());
    }
    if (!next.value()) {
      return {};
    }
    auto w = to.write(*next.value());
    if (!w) {
      return w;
    }
  }
}

namespace detail {

result<writer> writer_access::create_closing(std::unique_ptr<closing_sink> sink, const writer_options& options) {
  closing_sink* const file = sink.get();
  return writer::make(std::unique_ptr<byte_sink>(std::move(sink)), options, file);
}

result<void> writer_access::write_bytes(writer& w, std::span<const std::byte> object) {
  return w.write_encoded(object);
}

void writer_access::count_more_objects(writer& w, std::uint64_t n) noexcept {
  if (w.impl_) {
    w.impl_->objects.count_more_for_testing(n);
  }
}

}  // namespace detail

}  // namespace blfx
