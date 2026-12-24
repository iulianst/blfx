#include "reader.hpp"

#include "objects.hpp"

#include <algorithm>
#include <bitset>
#include <filesystem>
#include <limits>
#include <list>
#include <memory>
#include <optional>
#include <vector>

namespace blfx_py {
namespace {

// Which objects iteration returns. Empty lists: all of them.
struct selection {
  bool every_type = true;
  std::bitset<type_numbers> known_types;
  std::vector<std::uint32_t> other_types;  // sorted
  std::vector<std::uint32_t> channels;     // sorted

  bool has_type(std::uint32_t type) const noexcept {
    return every_type || (type < type_numbers ? known_types[type]
                                              : std::binary_search(other_types.begin(), other_types.end(), type));
  }
  // Only what blfx knows to be on no selected channel is left out.
  bool has_channel(const blfx::object_view& view) const {
    if (channels.empty()) {
      return true;
    }
    const channel_answer answer = channel_of_view(view);
    return answer.kind == channel_match::unknown ||
           (answer.kind == channel_match::yes &&
            std::binary_search(channels.begin(), channels.end(), answer.channel));
  }
};

// What an open Reader holds; close() drops it. A call that runs Python code
// while it uses the C++ reader's memory holds a share of its own, since a
// finaliser may call close() then.
struct session {
  explicit session(blfx::reader opened) : log(std::move(opened)) {}

  blfx::reader log;
  // The object next() returned when no memory was left for its Python
  // object: the next call tries again, so it is not lost.
  std::optional<blfx::object_view> kept;
  bool kept_is_selected = false;  // `kept` passed the channel selection
  // The same object once seek_time() or rewind() had to give up its view.
  ref kept_object;
  // Errors the reader returned and no exception has reported yet.
  std::list<blfx::error> owed;
  std::list<blfx::error> spare;  // a place for the next one (reserve_error)
};

struct reader_object {
  PyObject_HEAD
  std::shared_ptr<session> open;
  selection selected;
  ref label;  // repr() of the path, an exact str
};

reader_object* as_reader(PyObject* self) noexcept { return reinterpret_cast<reader_object*>(self); }

// The open session, or null with ValueError set.
std::shared_ptr<session> open_session(PyObject* self) {
  auto open = as_reader(self)->open;
  if (!open) {
    PyErr_SetString(PyExc_ValueError, "the Reader is closed");
  }
  return open;
}

// Before a call of the reader: makes room for the error it may return.
void reserve_error(session& open) {
  if (open.spare.empty()) {
    open.spare.emplace_back();
  }
}

// Notes an error the reader returned, to be raised by raise_owed().
void owe(session& open, blfx::error&& error) noexcept {
  open.spare.front() = std::move(error);
  open.owed.splice(open.owed.end(), open.spare, open.spare.begin());
}

// Raises the first owed error. It leaves the list first, so a finaliser that
// calls the reader meanwhile does not raise it too; when no exception can be
// made for it (MemoryError), it is owed again.
PyObject* raise_owed(const module_state& state, const std::shared_ptr<session>& open) {
  std::list<blfx::error> now;
  now.splice(now.begin(), open->owed, open->owed.begin());
  if (const ref exception = make_error(state, now.front(), true)) {
    PyErr_SetObject(state[s_blf_error], exception.get());
  } else {
    open->owed.splice(open->owed.begin(), now);
  }
  return nullptr;
}

// ---------------------------------------------------------------------------
// Arguments
// ---------------------------------------------------------------------------
// An index as a 32-bit number. `what` names it in the errors.
bool to_number(PyObject* value, const char* what, std::uint32_t& out) {
  if (PyBool_Check(value) || !PyIndex_Check(value)) {
    PyErr_Format(PyExc_TypeError, "%s, not %.100s", what, Py_TYPE(value)->tp_name);
    return false;
  }
  const ref index(PyNumber_Index(value));
  if (!index) {
    return false;
  }
  const unsigned long long number = PyLong_AsUnsignedLongLong(index.get());
  if (number == std::numeric_limits<unsigned long long>::max() && PyErr_Occurred() != nullptr) {
    if (PyErr_ExceptionMatches(PyExc_OverflowError)) {
      PyErr_Format(PyExc_OverflowError, "%s, and it must fit 32 bits: %R", what, index.get());
    }
    return false;
  }
  if (number > std::numeric_limits<std::uint32_t>::max()) {
    PyErr_Format(PyExc_OverflowError, "%s, and it must fit 32 bits: %R", what, index.get());
    return false;
  }
  out = static_cast<std::uint32_t>(number);
  return true;
}

// Calls `one` for a single value or for each of an iterable. An empty
// iterable is an error: it would select nothing, which nobody asks for.
template <class F>
bool for_each_value(PyObject* values, const char* argument, F&& one) {
  // An array may be an index too.
  if (PyType_Check(values) || (PyIndex_Check(values) && Py_TYPE(values)->tp_iter == nullptr)) {
    return one(values);
  }
  const ref items(PySequence_Tuple(values));
  if (!items) {
    return false;
  }
  if (PyTuple_GET_SIZE(items.get()) == 0) {
    PyErr_Format(PyExc_ValueError, "%s is empty and would select nothing; None selects everything", argument);
    return false;
  }
  for (Py_ssize_t i = 0; i < PyTuple_GET_SIZE(items.get()); ++i) {
    if (!one(PyTuple_GET_ITEM(items.get(), i))) {
      return false;
    }
  }
  return true;
}

bool parse_types(const module_state& state, PyObject* types, selection& out) {
  if (types == Py_None) {
    return true;
  }
  out.every_type = false;
  const bool ok = for_each_value(types, "types", [&](PyObject* value) {
    if (PyType_Check(value)) {
      for (std::size_t kind = 0; kind < typed_count; ++kind) {
        if (state[s_typed + kind] == value) {
          for (std::uint32_t type = 0; type < type_numbers; ++type) {
            if (typed_index(type) == static_cast<int>(kind)) {
              out.known_types.set(type);
            }
          }
          return true;
        }
      }
      PyErr_Format(PyExc_TypeError, "types holds a class that is not one of blfx's object types: %R", value);
      return false;
    }
    std::uint32_t type = 0;
    if (!to_number(value, "types takes object classes, ObjectType members and ints", type)) {
      return false;
    }
    if (type < type_numbers) {
      out.known_types.set(type);
    } else {
      out.other_types.push_back(type);
    }
    return true;
  });
  std::sort(out.other_types.begin(), out.other_types.end());
  return ok;
}

bool parse_channels(PyObject* channels, selection& out) {
  if (channels == Py_None) {
    return true;
  }
  const bool ok = for_each_value(channels, "channels", [&](PyObject* value) {
    std::uint32_t channel = 0;
    if (!to_number(value, "channels takes ints", channel)) {
      return false;
    }
    out.channels.push_back(channel);
    return true;
  });
  std::sort(out.channels.begin(), out.channels.end());
  return ok;
}

bool to_size(PyObject* value, std::size_t& out) {
  if (value == nullptr) {
    return true;
  }
  const ref index(PyNumber_Index(value));
  if (!index) {
    return false;
  }
  out = PyLong_AsSize_t(index.get());
  return out != static_cast<std::size_t>(-1) || PyErr_Occurred() == nullptr;
}

// The path as the operating system takes it; false with an exception set
// (ValueError for an embedded null).
bool to_path(PyObject* value, std::filesystem::path& out) {
#ifdef _WIN32
  PyObject* decoded = nullptr;
  if (PyUnicode_FSDecoder(value, &decoded) == 0) {
    return false;
  }
  const ref text(decoded);
  struct free_wide {
    void operator()(wchar_t* p) const noexcept { PyMem_Free(p); }
  };
  const std::unique_ptr<wchar_t, free_wide> wide(PyUnicode_AsWideCharString(text.get(), nullptr));
  if (!wide) {
    return false;
  }
  out = wide.get();
#else
  PyObject* encoded = nullptr;
  if (PyUnicode_FSConverter(value, &encoded) == 0) {
    return false;
  }
  const ref text(encoded);
  out = PyBytes_AS_STRING(text.get());
#endif
  return true;
}

// ---------------------------------------------------------------------------
// Reader
// ---------------------------------------------------------------------------
PyObject* reader_new(PyTypeObject* type, PyObject* args, PyObject* kwargs) noexcept {
  return guarded([&]() -> PyObject* {
    static const char* const names[] = {
        "path", "types", "channels", "recover", "return_tail_objects", "max_object_size", "max_container_payload", nullptr};
    PyObject* path_arg = nullptr;
    PyObject* types = Py_None;
    PyObject* channels = Py_None;
    int recover = 0;
    int return_tail_objects = 0;
    PyObject* max_object_size = nullptr;
    PyObject* max_container_payload = nullptr;
    if (PyArg_ParseTupleAndKeywords(args, kwargs, "O|$OOppOO:Reader", const_cast<char**>(names), &path_arg, &types,
                                    &channels, &recover, &return_tail_objects, &max_object_size,
                                    &max_container_payload) == 0) {
      return nullptr;
    }
    const auto* state = static_cast<const module_state*>(PyType_GetModuleState(type));
    selection selected;
    blfx::reader_options options;
    options.recovery = recover != 0 ? blfx::recovery_mode::recover : blfx::recovery_mode::strict;
    options.return_tail_objects = return_tail_objects != 0;
    std::filesystem::path path;
    if (state == nullptr || !parse_types(*state, types, selected) || !parse_channels(channels, selected) ||
        !to_size(max_object_size, options.max_object_size) ||
        !to_size(max_container_payload, options.max_container_payload)) {
      return nullptr;
    }
    const ref fs_path(PyOS_FSPath(path_arg));
    if (!fs_path || !to_path(fs_path.get(), path)) {
      return nullptr;
    }
    ref label(PyUnicode_FromFormat("%R", fs_path.get()));
    if (!label) {
      return nullptr;
    }
    auto opened = blfx::reader::open(path, options);
    if (!opened) {
      // A file that cannot be opened or read has no place in it to name.
      return raise_error(*state, opened.error(), opened.error().code != blfx::errc::io_error, label.get());
    }
    auto open = std::make_shared<session>(std::move(opened).value());
    PyObject* self = type->tp_alloc(type, 0);
    if (self != nullptr) {
      // None of these moves throws, so the object is whole or not made.
      ::new (static_cast<void*>(&as_reader(self)->open)) std::shared_ptr<session>(std::move(open));
      ::new (static_cast<void*>(&as_reader(self)->selected)) selection(std::move(selected));
      ::new (static_cast<void*>(&as_reader(self)->label)) ref(std::move(label));
    }
    return self;
  });
}

void reader_dealloc(PyObject* self) noexcept {
  PyTypeObject* type = Py_TYPE(self);
  std::destroy_at(&as_reader(self)->open);
  std::destroy_at(&as_reader(self)->selected);
  std::destroy_at(&as_reader(self)->label);
  type->tp_free(self);
  Py_DECREF(type);
}

// Whether the kept object is on a selected channel; when not, it is dropped.
// The decode this takes may throw std::bad_alloc: the object then stays kept,
// to be looked at again.
bool keeps_selected(const selection& selected, session& open) {
  if (!open.kept_is_selected) {
    if (!selected.has_channel(*open.kept)) {
      open.kept.reset();
      return false;
    }
    open.kept_is_selected = true;
  }
  return true;
}

// How many passed-over objects lie between two looks at pending signals.
constexpr unsigned signal_interval = 4096;

PyObject* reader_next(PyObject* self) noexcept {
  return guarded([&]() -> PyObject* {
    const module_state* state = state_of(self);
    if (state == nullptr) {
      return nullptr;
    }
    const selection& selected = as_reader(self)->selected;
    for (;;) {
      // Looked up again after every look at the signals: a handler may have
      // closed the Reader. No other call below runs Python code while a view
      // is in use.
      session* open = as_reader(self)->open.get();
      if (open == nullptr) {
        PyErr_SetString(PyExc_ValueError, "the Reader is closed");
        return nullptr;
      }
      if (open->kept_object) {
        return open->kept_object.release();
      }
      if (!open->owed.empty()) {
        return raise_owed(*state, std::shared_ptr<session>(as_reader(self)->open));
      }
      for (unsigned passed = 0; passed < signal_interval; ++passed) {
        if (!open->kept) {
          reserve_error(*open);
          auto next = open->log.next();
          if (!next) {
            owe(*open, std::move(next).error());
            return raise_owed(*state, std::shared_ptr<session>(as_reader(self)->open));
          }
          const std::optional<blfx::object_view>& view = next.value();
          if (!view) {
            return nullptr;  // the end: StopIteration
          }
          if (!selected.has_type(view->type())) {
            continue;
          }
          open->kept = view;
          open->kept_is_selected = false;
        }
        if (!keeps_selected(selected, *open)) {
          continue;
        }
        PyObject* object = make_object(*state, *open->kept);
        if (object != nullptr) {
          open->kept.reset();
        }
        return object;
      }
      if (PyErr_CheckSignals() != 0) {
        return nullptr;
      }
    }
  });
}

// Before a call that moves the reader and so invalidates views: the object
// still to be returned gets storage of its own, and an owed error is raised.
// False with an exception set, the reader not moved.
bool ready_to_move(const module_state& state, const selection& selected, const std::shared_ptr<session>& shared) {
  session& open = *shared;
  if (open.kept && keeps_selected(selected, open)) {
    ref object(make_object(state, *open.kept));
    if (!object) {
      return false;
    }
    open.kept.reset();
    open.kept_object = std::move(object);
  }
  if (!open.owed.empty()) {
    raise_owed(state, shared);
    return false;
  }
  return true;
}

PyObject* reader_seek_time(PyObject* self, PyObject* args, PyObject* kwargs) noexcept {
  return guarded([&]() -> PyObject* {
    static const char* const names[] = {"ns", "exact", nullptr};
    PyObject* time = nullptr;
    int exact = 0;
    if (PyArg_ParseTupleAndKeywords(args, kwargs, "O|$p:seek_time", const_cast<char**>(names), &time, &exact) == 0) {
      return nullptr;
    }
    const ref index(PyNumber_Index(time));
    if (!index) {
      return nullptr;
    }
    const unsigned long long ns = PyLong_AsUnsignedLongLong(index.get());
    if (ns == std::numeric_limits<unsigned long long>::max() && PyErr_Occurred() != nullptr) {
      return nullptr;
    }
    const module_state* state = state_of(self);
    const auto open = state != nullptr ? open_session(self) : nullptr;
    if (!open || !ready_to_move(*state, as_reader(self)->selected, open)) {
      return nullptr;
    }
    reserve_error(*open);
    auto found = open->log.seek_time(ns, blfx::seek_options{exact != 0});
    if (!found) {
      // The object next() still owes stays kept: the caller never saw it.
      owe(*open, std::move(found).error());
      return raise_owed(*state, open);
    }
    open->kept_object = ref();
    return PyBool_FromLong(found.value() ? 1 : 0);
  });
}

PyObject* reader_rewind(PyObject* self, PyObject*) noexcept {
  return guarded([&]() -> PyObject* {
    const module_state* state = state_of(self);
    const auto open = state != nullptr ? open_session(self) : nullptr;
    if (!open || !ready_to_move(*state, as_reader(self)->selected, open)) {
      return nullptr;
    }
    reserve_error(*open);
    auto done = open->log.rewind();
    if (!done) {
      owe(*open, std::move(done).error());
      return raise_owed(*state, open);
    }
    open->kept_object = ref();
    Py_RETURN_NONE;
  });
}

PyObject* reader_close(PyObject* self, PyObject*) noexcept {
  as_reader(self)->open.reset();
  Py_RETURN_NONE;
}

PyObject* reader_enter(PyObject* self, PyObject*) noexcept {
  return guarded([&]() -> PyObject* { return open_session(self) ? new_ref(self) : nullptr; });
}

PyObject* reader_exit(PyObject* self, PyObject*) noexcept { return reader_close(self, nullptr); }

PyObject* reader_closed(PyObject* self, void*) noexcept { return PyBool_FromLong(as_reader(self)->open ? 0 : 1); }

PyObject* reader_info(PyObject* self, void*) noexcept {
  return guarded([&]() -> PyObject* {
    const module_state* state = state_of(self);
    const auto open = state != nullptr ? open_session(self) : nullptr;
    return open ? info_to_python(*state, open->log.info()) : nullptr;
  });
}

PyObject* text_of(const std::string& utf8) {
  return PyUnicode_DecodeUTF8(utf8.data(), static_cast<Py_ssize_t>(utf8.size()), nullptr);
}
PyObject* bytes_of(const std::vector<std::byte>& bytes) {
  return PyBytes_FromStringAndSize(reinterpret_cast<const char*>(bytes.data()),
                                   static_cast<Py_ssize_t>(bytes.size()));
}

// A tuple of `count` values; null when one failed.
template <class F>
ref make_tuple(std::size_t count, F&& make) {
  ref out(PyTuple_New(static_cast<Py_ssize_t>(count)));
  for (std::size_t i = 0; out && i < count; ++i) {
    PyObject* item = make(i);
    if (item == nullptr) {
      return ref();
    }
    PyTuple_SET_ITEM(out.get(), static_cast<Py_ssize_t>(i), item);
  }
  return out;
}

// A named tuple of the values given, whose references it takes; null when
// one is null.
template <class... Refs>
PyObject* named_tuple(PyObject* type, Refs... values) {
  ref out((static_cast<bool>(values) && ...) ? PyStructSequence_New(reinterpret_cast<PyTypeObject*>(type)) : nullptr);
  if (out) {
    Py_ssize_t i = 0;
    (PyStructSequence_SetItem(out.get(), i++, values.release()), ...);
  }
  return out.release();
}

PyObject* reader_tail(PyObject* self, void*) noexcept {
  return guarded([&]() -> PyObject* {
    const module_state* state = state_of(self);
    const auto open = state != nullptr ? open_session(self) : nullptr;
    if (!open) {
      return nullptr;
    }
    // Its spans stay valid until the reader is destroyed; `open` keeps it.
    const blfx::tail_info& tail = open->log.tail();
    const auto objects = tail.objects();
    const auto attributes = tail.comment_attributes();
    ref object_tuple = make_tuple(objects.size(), [&](std::size_t i) { return make_object(*state, objects[i].view()); });
    if (!object_tuple) {
      return nullptr;
    }
    ref attribute_tuple = make_tuple(attributes.size(), [&](std::size_t i) {
      const blfx::comment_attribute& a = attributes[i];
      ref name(text_of(a.name_utf8()));
      ref value(name ? text_of(a.value_utf8()) : nullptr);
      ref width(value ? PyLong_FromLong(a.width) : nullptr);
      ref name_bytes(width ? bytes_of(a.name) : nullptr);
      ref value_bytes(name_bytes ? bytes_of(a.value) : nullptr);
      return named_tuple((*state)[s_comment_attribute], std::move(name), std::move(value), std::move(width),
                         ref(PyBool_FromLong(a.malformed ? 1 : 0)), std::move(name_bytes), std::move(value_bytes));
    });
    if (!attribute_tuple) {
      return nullptr;
    }
    return named_tuple((*state)[s_tail_info], std::move(object_tuple), std::move(attribute_tuple),
                       ref(PyBool_FromLong(tail.index_decoded() ? 1 : 0)),
                       ref(PyBool_FromLong(tail.metadata_index_decoded() ? 1 : 0)));
  });
}

PyObject* reader_repr(PyObject* self) noexcept {
  return PyUnicode_FromFormat("<blfx.Reader %U%s>", as_reader(self)->label.get(),
                              as_reader(self)->open ? "" : " closed");
}

PyMethodDef reader_methods[] = {
    {"seek_time", reinterpret_cast<PyCFunction>(reinterpret_cast<void (*)()>(reader_seek_time)),
     METH_VARARGS | METH_KEYWORDS,
     "seek_time($self, ns, *, exact=False)\n--\n\n"
     "Moves to the first object, in file order, at or after ns nanoseconds; False when there is none.\n\n"
     "types and channels play no part: iteration then returns the next selected object from there.\n"
     "A seek index in the file is used when it has one; exact=True scans the objects instead.\n"
     "With recover=True, damage the seek passes over is not reported."},
    {"rewind", reader_rewind, METH_NOARGS, "rewind($self, /)\n--\n\nMoves back to the first object."},
    {"close", reader_close, METH_NOARGS,
     "close($self, /)\n--\n\nCloses the file. Objects already read stay valid; other calls raise ValueError."},
    {"__enter__", reader_enter, METH_NOARGS, nullptr},
    {"__exit__", reader_exit, METH_VARARGS, nullptr},
    {nullptr, nullptr, 0, nullptr}};
PyGetSetDef reader_getset[] = {
    {"closed", reader_closed, nullptr, "Whether close() was called.", nullptr},
    {"info", reader_info, nullptr, "The file's statistics header and what was read so far (a new FileInfo).", nullptr},
    {"tail", reader_tail, nullptr, "The closing tail: its objects and the file's comment attributes (TailInfo).",
     nullptr},
    {nullptr, nullptr, nullptr, nullptr, nullptr}};

const char reader_doc[] =
    "Reader(path, *, types=None, channels=None, recover=False, return_tail_objects=False,\n"
    "       max_object_size=67108864, max_container_payload=16777216)\n--\n\n"
    "Opens a BLF file; iterating returns its objects in file order.\n\n"
    "types: the object classes, ObjectType members or type numbers to return (one or several).\n"
    "channels: the channels to return (one or several). Objects of types without a channel are left\n"
    "out; objects whose channel blfx cannot tell are returned.\n"
    "recover: after a BlfError, next() goes on behind the damage instead of ending.\n"
    "return_tail_objects: also return the objects of the file's closing tail, after the others.\n"
    "max_object_size, max_container_payload: the largest object and container read, in bytes.";

}  // namespace

int add_reader_type(PyObject* module, module_state& state) {
  PyType_Slot slots[] = {{Py_tp_doc, const_cast<char*>(reader_doc)},
                         {Py_tp_new, reinterpret_cast<void*>(reader_new)},
                         {Py_tp_dealloc, reinterpret_cast<void*>(reader_dealloc)},
                         {Py_tp_repr, reinterpret_cast<void*>(reader_repr)},
                         {Py_tp_iter, reinterpret_cast<void*>(PyObject_SelfIter)},
                         {Py_tp_iternext, reinterpret_cast<void*>(reader_next)},
                         {Py_tp_methods, reader_methods},
                         {Py_tp_getset, reader_getset},
                         {0, nullptr}};
#ifdef Py_TPFLAGS_IMMUTABLETYPE
  constexpr unsigned long flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_IMMUTABLETYPE;
#else
  constexpr unsigned long flags = Py_TPFLAGS_DEFAULT;  // Python 3.9
#endif
  PyType_Spec spec{"blfx.Reader", static_cast<int>(sizeof(reader_object)), 0, static_cast<unsigned int>(flags), slots};
  state.refs[s_reader] = PyType_FromModuleAndSpec(module, &spec, nullptr);
  return state[s_reader] != nullptr ? PyObject_SetAttrString(module, "Reader", state[s_reader]) : -1;
}

}  // namespace blfx_py
