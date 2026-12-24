#include "writer.hpp"

#include "arguments.hpp"
#include "objects.hpp"

#include <datetime.h>

#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace blfx_py {
namespace {

// ---------------------------------------------------------------------------
// The file
// ---------------------------------------------------------------------------
// The file under the C++ writer. That writer calls every file it lets go of
// closed, also after an error and when it is destroyed. Here only a Writer
// closed without an error gives a closed file: for any other the header is
// written without the file's length, which is how the format says so, and
// the closing tail, which only a closed file has, is cut off.
class log_file final : public blfx::byte_sink {
public:
  explicit log_file(std::unique_ptr<blfx::byte_sink> file) noexcept : file_(std::move(file)) {}

  blfx::result<void> write(std::span<const std::byte> bytes) override {
    return noted([&] { return file_->write(bytes); });
  }
  blfx::result<void> write_at(std::uint64_t offset, std::span<const std::byte> bytes) override {
    if (offset != 0 || bytes.size() != header_.size()) {
      return noted([&] { return file_->write_at(offset, bytes); });
    }
    std::copy(bytes.begin(), bytes.end(), header_.begin());
    has_header_ = true;
    return noted([&] { return put_header(); });
  }
  blfx::result<void> flush() override {
    return noted([&] { return file_->flush(); });
  }
  blfx::result<void> truncate(std::uint64_t size) override {
    return noted([&] { return file_->truncate(size); });
  }
  std::uint64_t size() const noexcept override { return file_->size(); }

  // The next header may say that the file is closed. Until this is called none
  // does, whatever destroys the writer.
  void may_be_closed() noexcept { unclosed_ = false; }
  // The file is not closed after all, also when its last header is written.
  void leave_unclosed() {
    unclosed_ = true;
    if (has_header_ && !muted_ && put_header()) {
      (void)file_->flush();
    }
  }
  bool is_unclosed() const noexcept { return unclosed_; }
  // Nothing reaches the file any more.
  void mute() noexcept { muted_ = true; }

private:
  // Nothing after a call that failed may say that the file is closed.
  template <class F>
  blfx::result<void> noted(F&& f) {
    if (muted_) {
      return {};
    }
    try {
      blfx::result<void> done = f();
      unclosed_ = unclosed_ || !done;
      return done;
    } catch (...) {
      unclosed_ = true;
      throw;
    }
  }
  blfx::result<void> put_header() {
    if (!unclosed_) {
      return file_->write_at(0, header_);
    }
    const std::span<std::byte> header(header_);
    const std::uint64_t tail = blfx::load_le<std::uint64_t>(header, 0x48).value_or(0);
    (void)blfx::store_le<std::uint64_t>(header, 0x10, 0);  // the file's length
    (void)blfx::store_le<std::uint64_t>(header, 0x18, 0);  // and uncompressed, which counts the tail
    (void)blfx::store_le<std::uint64_t>(header, 0x48, 0);  // the tail's place and sizes
    (void)blfx::store_le<std::uint64_t>(header, 0x50, 0);
    // The header first: with a tail cut off it must not say closed.
    blfx::result<void> done = file_->write_at(0, header_);
    if (done && tail >= header_.size() && tail < file_->size()) {
      (void)file_->truncate(tail);
    }
    return done;
  }

  std::unique_ptr<blfx::byte_sink> file_;
  std::array<std::byte, 144> header_{};
  bool has_header_ = false;
  bool unclosed_ = true;
  bool muted_ = false;
};

// Makes an empty file where there is none. 0: made; else the system's error.
int create_new(const std::filesystem::path& path) noexcept {
#ifdef _WIN32
  const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return static_cast<int>(GetLastError());
  }
  CloseHandle(file);
#else
  int file = -1;
  do {
    file = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
  } while (file < 0 && errno == EINTR);
  if (file < 0) {
    return errno;
  }
  close(file);
#endif
  return 0;
}
#ifdef _WIN32
constexpr int already_exists = ERROR_FILE_EXISTS;
#else
constexpr int already_exists = EEXIST;
#endif

long process_id() noexcept {
#ifdef _WIN32
  return 0;  // no fork
#else
  return static_cast<long>(getpid());
#endif
}

// Removes the file again unless keep() was called.
class new_file {
public:
  explicit new_file(const std::filesystem::path& path) noexcept : path_(path) {}
  new_file(const new_file&) = delete;
  new_file& operator=(const new_file&) = delete;
  ~new_file() {
    if (made_) {
      std::error_code ignored;
      std::filesystem::remove(path_, ignored);
    }
  }
  void made() noexcept { made_ = true; }
  void keep() noexcept { made_ = false; }

private:
  const std::filesystem::path& path_;
  bool made_ = false;
};

// ---------------------------------------------------------------------------
// The object
// ---------------------------------------------------------------------------
struct session {
  session(blfx::writer writer, log_file* sink) noexcept : log(std::move(writer)), file(sink), owner(process_id()) {}

  blfx::writer log;  // owns `file`
  log_file* file;
  long owner;  // a child made by fork() shares the file and must not touch it
  bool is_ours() const noexcept { return owner == process_id(); }
  // Set by the first call that failed, and then the answer to every other.
  bool failed = false;
  std::optional<blfx::error> failure;  // absent: an exception (no memory)
};

struct writer_object {
  PyObject_HEAD
  std::unique_ptr<session> open;
  ref label;                 // repr() of the path, an exact str
  blfx::file_info last;      // once closed
};

writer_object* as_writer(PyObject* self) noexcept { return reinterpret_cast<writer_object*>(self); }

// What refuses an object or an argument, and leaves the writer as it was.
bool is_refusal(const blfx::error& e) noexcept {
  return e.code == blfx::errc::invalid_object || e.code == blfx::errc::invalid_argument;
}

PyObject* raise_failure(const module_state& state, const session& s, PyObject* label) {
  return raise_error(state,
                     s.failure ? *s.failure
                               : blfx::error{blfx::errc::invalid_state, 0, 0, 0, false,
                                             "an earlier call was interrupted (out of memory)"},
                     false, label);
}

PyObject* raise_foreign() noexcept {
  PyErr_SetString(PyExc_RuntimeError, "the Writer belongs to the process that made it");
  return nullptr;
}

void fail(session& s, std::optional<blfx::error> error) noexcept {
  s.failed = true;
  s.failure = std::move(error);
  try {
    s.file->leave_unclosed();
  } catch (...) {  // no memory for the text of an error
  }
}

// Runs a call of the C++ writer. No Python code runs in it, so nothing can
// use or close the Writer meanwhile: the GIL is held, and the file is a
// log_file. All arguments are converted before, as that may run Python code.
template <class F>
PyObject* call(PyObject* self, F&& f) {
  const module_state* state = state_of(self);
  if (state == nullptr) {
    return nullptr;
  }
  session* s = as_writer(self)->open.get();
  if (s == nullptr) {
    PyErr_SetString(PyExc_ValueError, "the Writer is closed");
    return nullptr;
  }
  if (!s->is_ours()) {
    return raise_foreign();
  }
  if (!s->failed) {
    std::optional<blfx::error> refused;
    try {
      blfx::result<void> done = f(s->log);
      if (done) {
        Py_RETURN_NONE;
      }
      if (is_refusal(done.error())) {
        refused = std::move(done).error();
      } else {
        fail(*s, std::move(done).error());
      }
    } catch (...) {
      fail(*s, std::nullopt);
      throw;
    }
    if (refused) {
      PyErr_SetString(PyExc_ValueError, refused->message.c_str());
      return nullptr;
    }
  }
  return raise_failure(*state, *s, as_writer(self)->label.get());
}

// Closes the file: as a whole one unless a call failed or `abandon` says so.
// The Writer is closed whatever happens. No Python code runs.
std::unique_ptr<session> end(PyObject* self, bool abandon) noexcept {
  std::unique_ptr<session> s = std::move(as_writer(self)->open);
  if (!s) {
    return s;
  }
  if (!s->is_ours()) {
    s->file->mute();
  } else if (!abandon && !s->failed) {
    s->file->may_be_closed();
  }
  for (int tries = 0; tries < 2; ++tries) {
    try {
      blfx::result<void> done = s->log.close();
      if (!done && !s->failed) {
        fail(*s, std::move(done).error());
      }
      break;
    } catch (...) {
      if (!s->failed) {
        fail(*s, std::nullopt);
      }
    }
  }
  blfx::file_info& info = as_writer(self)->last;
  info = s->log.statistics();
  if (s->file->is_unclosed()) {
    info.closed = false;
    info.file_length = 0;
    info.uncompressed_size = 0;
    info.tail_offset = 0;
    info.tail_length = 0;
    info.final_length = 0;
    info.actual_file_size = s->file->size();
  }
  return s;
}

PyObject* close_file(PyObject* self) {
  const module_state* state = state_of(self);
  if (state == nullptr) {
    return nullptr;
  }
  const std::unique_ptr<session> s = end(self, false);
  if (s && !s->is_ours()) {
    return raise_foreign();
  }
  if (s && s->failed) {
    return raise_failure(*state, *s, as_writer(self)->label.get());
  }
  Py_RETURN_NONE;
}

// ---------------------------------------------------------------------------
// Making one
// ---------------------------------------------------------------------------
// The start of a datetime, as its clock shows it, and its time zone if it has
// one.
bool from_datetime(PyObject* value, blfx::writer_options& out) {
  const ref weekday(PyObject_CallMethod(value, "isoweekday", nullptr));
  long long day = 0;
  if (!weekday || !to_signed(weekday.get(), place{"isoweekday()"}, 1, 7, day)) {
    return false;
  }
  const int us = PyDateTime_DATE_GET_MICROSECOND(value);
  const auto u16 = [](int n) { return static_cast<std::uint16_t>(n); };
  out.measurement_start = blfx::system_time{
      u16(PyDateTime_GET_YEAR(value)),      u16(PyDateTime_GET_MONTH(value)),
      static_cast<std::uint16_t>(day % 7),  u16(PyDateTime_GET_DAY(value)),
      u16(PyDateTime_DATE_GET_HOUR(value)), u16(PyDateTime_DATE_GET_MINUTE(value)),
      u16(PyDateTime_DATE_GET_SECOND(value)), u16(us / 1000)};
  out.measurement_start_ns = static_cast<std::uint32_t>(us % 1000) * 1000;
  const ref offset(PyObject_CallMethod(value, "utcoffset", nullptr));
  if (!offset) {
    return false;
  }
  if (offset.get() == Py_None) {
    return true;
  }
  const ref dst(PyObject_CallMethod(value, "dst", nullptr));
  if (!dst) {
    return false;
  }
  if (!PyDelta_Check(offset.get()) || (dst.get() != Py_None && !PyDelta_Check(dst.get()))) {
    PyErr_SetString(PyExc_TypeError, "measurement_start: utcoffset() and dst() must give a timedelta");
    return false;
  }
  // As datetime has it: less than a day. A subclass's utcoffset() may say more.
  if (PyDateTime_DELTA_GET_DAYS(offset.get()) < -1 || PyDateTime_DELTA_GET_DAYS(offset.get()) > 0) {
    PyErr_Format(PyExc_ValueError, "measurement_start: a UTC offset is less than a day, not %S", offset.get());
    return false;
  }
  const int seconds = PyDateTime_DELTA_GET_DAYS(offset.get()) * 86400 + PyDateTime_DELTA_GET_SECONDS(offset.get());
  if (seconds % 60 != 0 || PyDateTime_DELTA_GET_MICROSECONDS(offset.get()) != 0) {
    PyErr_Format(PyExc_ValueError, "measurement_start: the format holds a UTC offset in whole minutes, not %S",
                 offset.get());
    return false;
  }
  const bool summer = dst.get() != Py_None &&
                      (PyDateTime_DELTA_GET_DAYS(dst.get()) != 0 || PyDateTime_DELTA_GET_SECONDS(dst.get()) != 0 ||
                       PyDateTime_DELTA_GET_MICROSECONDS(dst.get()) != 0);
  out.time_zone = blfx::time_zone_info{static_cast<std::int16_t>(seconds / 60), summer};
  return true;
}

// The options FileInfo `info` was read with.
bool from_info(const module_state& state, PyObject* info, conversions& made, blfx::writer_options& out) {
  constexpr std::size_t kind = index_of<blfx::file_info, records>::value;
  if (PyObject_TypeCheck(info, reinterpret_cast<PyTypeObject*>(state[s_records + kind])) == 0) {
    PyErr_Format(PyExc_TypeError, "like must be a FileInfo, as Reader.info is, not %.100s", Py_TYPE(info)->tp_name);
    return false;
  }
  blfx::system_time start{};
  const bool ok = std::apply(
      [&](const auto&... m) {
        Py_ssize_t i = 0;
        const auto take = [&](const char* name, PyObject* value) {
          const std::string_view n = name;
          const place up{"like"};
          const place at{name, &up};
          return n == "application_id"         ? from_python(state, value, at, made, out.application_id)
                 : n == "application_major"    ? from_python(state, value, at, made, out.application_major)
                 : n == "application_minor"    ? from_python(state, value, at, made, out.application_minor)
                 : n == "application_build"    ? from_python(state, value, at, made, out.application_build)
                 : n == "measurement_start"    ? from_python(state, value, at, made, start)
                 : n == "measurement_start_ns" ? from_python(state, value, at, made, out.measurement_start_ns)
                 : n == "time_zone"            ? from_python(state, value, at, made, out.time_zone)
                                               : true;
        };
        return (take(m.name, PyTuple_GET_ITEM(info, i++)) && ...);
      },
      record<blfx::file_info>::members);
  if (!ok) {
    return false;
  }
  if (same(start, blfx::system_time{})) {  // the file has none
    out.measurement_start_ns = 0;
    out.time_zone.reset();
  } else {
    out.measurement_start = start;
  }
  return true;
}

PyObject* writer_new(PyTypeObject* type, PyObject* args, PyObject* kwargs) noexcept {
  return guarded([&]() -> PyObject* {
    static const char* const names[] = {"path",           "overwrite",         "like",
                                        "compression_level", "measurement_start", "measurement_start_ns",
                                        "time_zone",      "application_id",    "application_major",
                                        "application_minor", "application_build", nullptr};
    PyObject* path_arg = nullptr;
    int overwrite = 0;
    PyObject* like = Py_None;
    PyObject* level = nullptr;
    PyObject* start = nullptr;
    PyObject* start_ns = nullptr;
    PyObject* zone = nullptr;
    PyObject* application[4] = {};
    if (PyArg_ParseTupleAndKeywords(args, kwargs, "O|$pOOOOOOOOO:Writer", const_cast<char**>(names), &path_arg,
                                    &overwrite, &like, &level, &start, &start_ns, &zone, &application[0],
                                    &application[1], &application[2], &application[3]) == 0) {
      return nullptr;
    }
    const auto* state = static_cast<const module_state*>(PyType_GetModuleState(type));
    PyDateTime_IMPORT;
    if (state == nullptr || PyDateTimeAPI == nullptr) {
      return nullptr;
    }
    blfx::writer_options options;
    conversions made;
    if (like != Py_None && !from_info(*state, like, made, options)) {
      return nullptr;
    }
    long long level_number = options.compression_level;
    if (level != nullptr && !to_signed(level, place{names[3]}, 0, 9, level_number)) {
      return nullptr;
    }
    options.compression_level = static_cast<int>(level_number);
    if (start != nullptr) {
      options.measurement_start.reset();
      options.measurement_start_ns = 0;
      options.time_zone.reset();
      if (PyDateTime_Check(start) ? !from_datetime(start, options)
                                  : !from_python(*state, start, place{names[4]}, made, options.measurement_start)) {
        return nullptr;
      }
    }
    std::uint8_t* const parts[] = {&options.application_id, &options.application_major, &options.application_minor,
                                   &options.application_build};
    for (std::size_t i = 0; i < 4; ++i) {
      if (application[i] != nullptr && !from_python(*state, application[i], place{names[7 + i]}, made, *parts[i])) {
        return nullptr;
      }
    }
    if ((start_ns != nullptr &&
         !from_python(*state, start_ns, place{names[5]}, made, options.measurement_start_ns)) ||
        (zone != nullptr && !from_python(*state, zone, place{names[6]}, made, options.time_zone))) {
      return nullptr;
    }
    if (!options.measurement_start && (options.measurement_start_ns != 0 || options.time_zone)) {
      PyErr_SetString(PyExc_ValueError, "measurement_start_ns and time_zone need a measurement_start");
      return nullptr;
    }
    std::filesystem::path path;
    const ref fs_path(PyOS_FSPath(path_arg));
    if (!fs_path || !to_path(fs_path.get(), path)) {
      return nullptr;
    }
    ref label(PyUnicode_FromFormat("%R", fs_path.get()));
    if (!label) {
      return nullptr;
    }

    new_file created(path);  // outlives what has the file open
    const int code = create_new(path);
    if (code == 0) {
      created.made();
    } else if (overwrite == 0) {  // create_file_sink() below would empty a file that is there
      if (code == already_exists) {
        const ref error(PyObject_CallFunction(PyExc_FileExistsError, "isO", EEXIST,
                                              "The file exists, and overwrite is not True", fs_path.get()));
        if (error) {
          PyErr_SetObject(PyExc_FileExistsError, error.get());
        }
        return nullptr;
      }
      return raise_error(*state,
                         blfx::error{blfx::errc::io_error, 0, 0, 0, false,
                                     "cannot create the file: " + std::system_category().message(code)},
                         false, label.get());
    }
    auto file = blfx::create_file_sink(path);
    if (!file) {
      return raise_error(*state, file.error(), false, label.get());
    }
    auto sink = std::make_unique<log_file>(std::move(file).value());
    log_file* const under = sink.get();
    auto opened = blfx::writer::create(std::move(sink), options);
    if (!opened) {
      return raise_error(*state, opened.error(), false, label.get());
    }
    auto open = std::make_unique<session>(std::move(opened).value(), under);
    PyObject* self = type->tp_alloc(type, 0);
    if (self != nullptr) {
      ::new (static_cast<void*>(&as_writer(self)->open)) std::unique_ptr<session>(std::move(open));
      ::new (static_cast<void*>(&as_writer(self)->label)) ref(std::move(label));
      ::new (static_cast<void*>(&as_writer(self)->last)) blfx::file_info{};
      created.keep();
    }
    return self;
  });
}

// ---------------------------------------------------------------------------
// Its methods
// ---------------------------------------------------------------------------
// A Writer that is not closed when it goes away leaves an unclosed file, and
// a warning as an open file does.
void writer_finalize(PyObject* self) noexcept {
  if (!as_writer(self)->open) {
    return;
  }
  PyObject* type = nullptr;
  PyObject* value = nullptr;
  PyObject* traceback = nullptr;
  PyErr_Fetch(&type, &value, &traceback);
  if (as_writer(self)->open->is_ours() &&
      PyErr_ResourceWarning(self, 1, "unclosed %R; its file is not marked as closed", self) != 0) {
    PyErr_WriteUnraisable(self);
  }
  (void)end(self, true);
  PyErr_Restore(type, value, traceback);
}

void writer_dealloc(PyObject* self) noexcept {
  if (PyObject_CallFinalizerFromDealloc(self) < 0) {
    return;  // the warning's receiver kept it
  }
  PyTypeObject* type = Py_TYPE(self);
  std::destroy_at(&as_writer(self)->open);
  std::destroy_at(&as_writer(self)->label);
  type->tp_free(self);
  Py_DECREF(type);
}

PyObject* writer_write(PyObject* self, PyObject* object) noexcept {
  return guarded([&]() -> PyObject* {
    const module_state* state = state_of(self);
    if (state == nullptr) {
      return nullptr;
    }
    if (PyObject_TypeCheck(object, reinterpret_cast<PyTypeObject*>((*state)[s_object])) == 0) {
      PyErr_Format(PyExc_TypeError, "write() takes a blfx.Object, not %.100s%s", Py_TYPE(object)->tp_name,
                   PyObject_CheckBuffer(object) ? " (blfx.Object.from_bytes() makes one from bytes)" : "");
      return nullptr;
    }
    return call(self, [&](blfx::writer& log) -> blfx::result<void> {
      const auto view = blfx::object_view::from_bytes(held_by(object).bytes);
      if (!view) {
        return blfx::detail::error_result<void>(view.error());
      }
      return log.write(view.value());
    });
  });
}

PyObject* writer_flush(PyObject* self, PyObject*) noexcept {
  return guarded([&] { return call(self, [](blfx::writer& log) { return log.flush(blfx::flush_mode::both); }); });
}

PyObject* writer_set_comment_attribute(PyObject* self, PyObject* args) noexcept {
  return guarded([&]() -> PyObject* {
    PyObject* name = nullptr;
    PyObject* value = nullptr;
    conversions made;
    blfx::wide_text name_text;
    blfx::wide_text value_text;
    if (PyArg_ParseTuple(args, "OO:set_comment_attribute", &name, &value) == 0 ||
        !to_wide_text(name, place{"name"}, made, name_text) || !to_wide_text(value, place{"value"}, made, value_text)) {
      return nullptr;
    }
    const std::u16string name_units = name_text.to_utf16();
    const std::u16string value_units = value_text.to_utf16();
    return call(self, [&](blfx::writer& log) { return log.set_comment_attribute(name_units, value_units); });
  });
}

PyObject* writer_close(PyObject* self, PyObject*) noexcept {
  return guarded([&] { return close_file(self); });
}

PyObject* writer_enter(PyObject* self, PyObject*) noexcept {
  if (!as_writer(self)->open) {
    PyErr_SetString(PyExc_ValueError, "the Writer is closed");
    return nullptr;
  }
  return new_ref(self);
}

PyObject* writer_exit(PyObject* self, PyObject* args) noexcept {
  return guarded([&]() -> PyObject* {
    if (PyTuple_GET_SIZE(args) == 0 || PyTuple_GET_ITEM(args, 0) == Py_None) {
      return close_file(self);
    }
    (void)end(self, true);
    Py_RETURN_NONE;
  });
}

PyObject* writer_closed(PyObject* self, void*) noexcept { return PyBool_FromLong(as_writer(self)->open ? 0 : 1); }

PyObject* writer_info(PyObject* self, void*) noexcept {
  return guarded([&]() -> PyObject* {
    const module_state* state = state_of(self);
    if (state == nullptr) {
      return nullptr;
    }
    const session* s = as_writer(self)->open.get();
    return info_to_python(*state, s != nullptr ? s->log.statistics() : as_writer(self)->last);
  });
}

PyObject* writer_repr(PyObject* self) noexcept {
  return PyUnicode_FromFormat("<blfx.Writer %U%s>", as_writer(self)->label.get(),
                              as_writer(self)->open ? "" : " closed");
}

PyMethodDef writer_methods[] = {
    {"write", writer_write, METH_O,
     "write($self, object, /)\n--\n\n"
     "Writes an object, new or read from a file, byte for byte. The order of the timestamps is the caller's.\n"
     "A ValueError refuses the object and the Writer goes on: a log container (type 10), an object above\n"
     "64 MiB, a timestamp of 2**63 ns or more."},
    {"set_comment_attribute", writer_set_comment_attribute, METH_VARARGS,
     "set_comment_attribute($self, name, value, /)\n--\n\n"
     "Sets a text of the file, which Reader.tail shows. It is written by close()."},
    {"flush", writer_flush, METH_NOARGS,
     "flush($self, /)\n--\n\n"
     "Puts everything written so far on the disk, where it survives a crash. It ends a container, so many\n"
     "calls make a larger file."},
    {"close", writer_close, METH_NOARGS,
     "close($self, /)\n--\n\n"
     "Writes what is left and marks the file as closed. After an error, of this or an earlier call, the file\n"
     "stays unclosed and the error is raised. The Writer is closed either way."},
    {"__enter__", writer_enter, METH_NOARGS, nullptr},
    {"__exit__", writer_exit, METH_VARARGS, nullptr},
    {nullptr, nullptr, 0, nullptr}};
PyGetSetDef writer_getset[] = {
    {"closed", writer_closed, nullptr,
     "Whether the Writer is closed; info.closed says whether its file is a whole one.", nullptr},
    {"info", writer_info, nullptr, "The file's statistics header so far, or as it was left (a new FileInfo).", nullptr},
    {nullptr, nullptr, nullptr, nullptr, nullptr}};

const char writer_doc[] =
    "Writer(path, *, overwrite=False, like=None, compression_level=6, measurement_start=None,\n"
    "       measurement_start_ns=0, time_zone=None, application_id=0, application_major=0,\n"
    "       application_minor=0, application_build=0)\n--\n\n"
    "Writes a BLF file. Use it in a with statement: a file whose with block ends in an exception, or whose\n"
    "Writer is never closed, keeps the objects written and is not marked as closed (FileInfo.closed).\n\n"
    "overwrite: replace an existing file, which is a FileExistsError otherwise.\n"
    "like: a FileInfo (Reader.info) that gives the start time and application values not given here.\n"
    "compression_level: 0 (none) to 9.\n"
    "measurement_start: the time that timestamp 0 stands for: a datetime, whose time zone is kept too, or\n"
    "a SystemTime with measurement_start_ns (nanoseconds below its millisecond) and time_zone (TimeZoneInfo).\n"
    "application_id, ...: the numbers of the program that writes the file.";

}  // namespace

int add_writer_type(PyObject* module, module_state& state) {
  PyType_Slot slots[] = {{Py_tp_doc, const_cast<char*>(writer_doc)},
                         {Py_tp_new, reinterpret_cast<void*>(writer_new)},
                         {Py_tp_dealloc, reinterpret_cast<void*>(writer_dealloc)},
                         {Py_tp_finalize, reinterpret_cast<void*>(writer_finalize)},
                         {Py_tp_repr, reinterpret_cast<void*>(writer_repr)},
                         {Py_tp_methods, writer_methods},
                         {Py_tp_getset, writer_getset},
                         {0, nullptr}};
  return add_final_type(module, state, s_writer, "blfx.Writer", sizeof(writer_object), slots);
}

}  // namespace blfx_py
