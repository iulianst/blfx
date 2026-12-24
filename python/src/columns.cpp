#include "columns.hpp"

namespace blfx_py {
namespace {

struct column_object {
  PyObject_HEAD
  column_data content;
  // The buffer's, which point here while it is exported.
  char format[2];
  Py_ssize_t shape[2];
  Py_ssize_t strides[2];
};
struct blob_object {
  PyObject_HEAD
  ref blob;     // Column
  ref offsets;  // Column of form offsets: its `valid` is the rows'
  const char* name;
  bool is_text;
};

column_object* as_column(PyObject* self) noexcept { return reinterpret_cast<column_object*>(self); }
blob_object* as_blob(PyObject* self) noexcept { return reinterpret_cast<blob_object*>(self); }

bool has_value(const column_data& c, std::size_t row) noexcept {
  return !c.valid || c.valid.get()[row] != std::byte{0};
}

int dimensions(const column_data& c) noexcept {
  return c.form == row_form::tuple || c.form == row_form::bytes ? 2 : 1;
}

// ---------------------------------------------------------------------------
// Column
// ---------------------------------------------------------------------------
void column_dealloc(PyObject* self) noexcept {
  PyTypeObject* type = Py_TYPE(self);
  std::destroy_at(&as_column(self)->content);
  type->tp_free(self);
  Py_DECREF(type);
}

// Sets the BufferError of a column with rows that have no value.
void refuse_absent(const column_data& c) {
  if (c.form == row_form::offsets) {
    PyErr_Format(PyExc_BufferError,
                 "%zu of the %zu rows of '%s' have no value: filled() gives the offsets all the same (such a row "
                 "holds no bytes), and valid tells which rows have one",
                 c.absent, c.rows, c.name);
  } else {
    PyErr_Format(PyExc_BufferError,
                 "%zu of the %zu rows of '%s' have no value: filled(value) gives the column with a value of yours "
                 "there, and valid tells which rows have one",
                 c.absent, c.rows, c.name);
  }
}

int column_getbuffer(PyObject* self, Py_buffer* view, int flags) noexcept {
  column_object* o = as_column(self);
  const column_data& c = o->content;
  view->obj = nullptr;
  if (c.absent != 0) {
    refuse_absent(c);
    return -1;
  }
  if ((flags & PyBUF_WRITABLE) == PyBUF_WRITABLE) {
    PyErr_SetString(PyExc_BufferError, "a Column is read-only");
    return -1;
  }
  const int ndim = dimensions(c);
  if ((flags & PyBUF_F_CONTIGUOUS) == PyBUF_F_CONTIGUOUS && ndim == 2 && o->shape[0] > 1 && o->shape[1] > 1) {
    PyErr_SetString(PyExc_BufferError, "a Column holds its rows one after the other (C order)");
    return -1;
  }
  const bool shaped = (flags & PyBUF_ND) == PyBUF_ND;
  view->buf = c.data.get();
  view->len = static_cast<Py_ssize_t>(c.length() * c.width * c.item_size);
  view->itemsize = static_cast<Py_ssize_t>(c.item_size);
  view->readonly = 1;
  view->ndim = shaped ? ndim : 1;
  view->format = (flags & PyBUF_FORMAT) == PyBUF_FORMAT ? o->format : nullptr;
  view->shape = shaped ? o->shape : nullptr;
  view->strides = (flags & PyBUF_STRIDES) == PyBUF_STRIDES ? o->strides : nullptr;
  view->suboffsets = nullptr;
  view->internal = nullptr;
  view->obj = new_ref(self);
  return 0;
}

Py_ssize_t column_length(PyObject* self) noexcept {
  return static_cast<Py_ssize_t>(as_column(self)->content.length());
}

template <class E>
E load(const std::byte* p) noexcept {
  E value;
  std::memcpy(&value, p, sizeof value);
  return value;
}

// The number of the format at p.
PyObject* number_at(char format, const std::byte* p) {
  switch (format) {
    case '?': return PyBool_FromLong(*p != std::byte{0});
    case 'B': return PyLong_FromLong(load<std::uint8_t>(p));
    case 'H': return PyLong_FromLong(load<std::uint16_t>(p));
    case 'I': return PyLong_FromUnsignedLong(load<std::uint32_t>(p));
    case 'Q': return PyLong_FromUnsignedLongLong(load<std::uint64_t>(p));
    case 'b': return PyLong_FromLong(load<std::int8_t>(p));
    case 'h': return PyLong_FromLong(load<std::int16_t>(p));
    case 'i': return PyLong_FromLong(load<std::int32_t>(p));
    case 'q': return PyLong_FromLongLong(load<std::int64_t>(p));
    default: return PyFloat_FromDouble(load<double>(p));
  }
}

PyObject* row_at(const column_data& c, std::size_t row) {
  const std::byte* p = c.data.get() + row * c.width * c.item_size;
  if (c.form == row_form::bytes) {
    return PyBytes_FromStringAndSize(reinterpret_cast<const char*>(p), static_cast<Py_ssize_t>(c.width));
  }
  if (c.form != row_form::tuple) {
    return number_at(c.format, p);
  }
  ref out(PyTuple_New(static_cast<Py_ssize_t>(c.width)));
  for (std::size_t i = 0; out && i < c.width; ++i) {
    PyObject* item = number_at(c.format, p + i * c.item_size);
    if (item == nullptr) {
      return nullptr;
    }
    PyTuple_SET_ITEM(out.get(), static_cast<Py_ssize_t>(i), item);
  }
  return out.release();
}

// A list of `count` items, null when one failed.
template <class F>
PyObject* make_list(std::size_t count, F&& make) {
  ref out(PyList_New(static_cast<Py_ssize_t>(count)));
  for (std::size_t i = 0; out && i < count; ++i) {
    PyObject* item = make(i);
    if (item == nullptr) {
      return nullptr;
    }
    PyList_SET_ITEM(out.get(), static_cast<Py_ssize_t>(i), item);
  }
  return out.release();
}

PyObject* column_to_list(PyObject* self, PyObject*) noexcept {
  return guarded([&]() -> PyObject* {
    const column_data& c = as_column(self)->content;
    return make_list(c.length(), [&](std::size_t row) {
      return c.form == row_form::offsets || has_value(c, row) ? row_at(c, row) : new_ref(Py_None);
    });
  });
}

ref valid_of(const module_state& state, const column_data& c) {
  column_data out{"valid", '?', row_form::number, 1, 1, c.rows};
  out.data = memory(c.rows, 1);
  if (c.valid) {
    std::memcpy(out.data.get(), c.valid.get(), c.rows);
  } else {
    std::memset(out.data.get(), 1, c.rows);
  }
  return make_column(state, std::move(out));
}

PyObject* column_valid(PyObject* self, void*) noexcept {
  return guarded([&]() -> PyObject* {
    const module_state* state = state_of(self);
    return state != nullptr ? valid_of(*state, as_column(self)->content).release() : nullptr;
  });
}

PyObject* column_format(PyObject* self, void*) noexcept { return PyUnicode_FromString(as_column(self)->format); }

template <class E>
bool store_integer(PyObject* index, std::byte* out) {
  using limits = std::numeric_limits<E>;
  bool fits = false;
  E number = 0;
  if constexpr (std::is_signed_v<E>) {
    const long long value = PyLong_AsLongLong(index);
    fits = value >= limits::min() && value <= limits::max();
    number = static_cast<E>(value);
  } else {
    const unsigned long long value = PyLong_AsUnsignedLongLong(index);
    fits = value <= limits::max();
    number = static_cast<E>(value);
  }
  if (PyErr_Occurred() != nullptr) {
    if (!PyErr_ExceptionMatches(PyExc_OverflowError)) {
      return false;
    }
    PyErr_Clear();
    fits = false;
  }
  if (!fits) {
    PyErr_Format(PyExc_OverflowError, "the column's numbers have %zu bits%s: %R", sizeof(E) * 8,
                 std::is_signed_v<E> ? " and a sign" : " and no sign", index);
    return false;
  }
  std::memcpy(out, &number, sizeof number);
  return true;
}

// Writes `value` as a number of the format to out; false with an exception set.
bool store_number(char format, PyObject* value, std::byte* out) {
  if (format == 'd') {
    const double number = PyFloat_AsDouble(value);
    if (number == -1.0 && PyErr_Occurred() != nullptr) {
      return false;
    }
    std::memcpy(out, &number, sizeof number);
    return true;
  }
  const ref index(PyNumber_Index(value));
  if (!index) {
    return false;
  }
  switch (format) {
    case 'B': return store_integer<std::uint8_t>(index.get(), out);
    case 'H': return store_integer<std::uint16_t>(index.get(), out);
    case 'I': return store_integer<std::uint32_t>(index.get(), out);
    case 'Q': return store_integer<std::uint64_t>(index.get(), out);
    case 'b': return store_integer<std::int8_t>(index.get(), out);
    case 'h': return store_integer<std::int16_t>(index.get(), out);
    case 'i': return store_integer<std::int32_t>(index.get(), out);
    case 'q': return store_integer<std::int64_t>(index.get(), out);
    default: {  // '?'
      const int truth = PyObject_IsTrue(index.get());
      *out = static_cast<std::byte>(truth == 1);
      return truth >= 0;
    }
  }
}

PyObject* column_filled(PyObject* self, PyObject* args, PyObject* kwargs) noexcept {
  return guarded([&]() -> PyObject* {
    static const char* const names[] = {"value", nullptr};
    PyObject* value = nullptr;
    if (PyArg_ParseTupleAndKeywords(args, kwargs, "|O:filled", const_cast<char**>(names), &value) == 0) {
      return nullptr;
    }
    const column_data& c = as_column(self)->content;
    const bool is_offsets = c.form == row_form::offsets;
    std::byte number[8];
    if (is_offsets != (value == nullptr)) {
      PyErr_SetString(PyExc_TypeError, is_offsets ? "filled() takes no value for offsets: a row without a value "
                                                    "holds no bytes, so its two offsets are equal"
                                                  : "filled() needs the value for the rows that have none");
      return nullptr;
    }
    if (!is_offsets && !store_number(c.format, value, number)) {
      return nullptr;
    }
    if (c.absent == 0) {
      return new_ref(self);
    }
    const module_state* state = state_of(self);
    if (state == nullptr) {
      return nullptr;
    }
    column_data out{c.name, c.format, c.form, c.item_size, c.width, c.rows};
    const std::size_t row_size = c.width * c.item_size;
    out.data = memory(c.length(), row_size);
    std::memcpy(out.data.get(), c.data.get(), c.length() * row_size);
    for (std::size_t row = 0; !is_offsets && row < c.rows; ++row) {
      if (!has_value(c, row)) {
        for (std::size_t i = 0; i < c.width; ++i) {
          std::memcpy(out.data.get() + row * row_size + i * c.item_size, number, c.item_size);
        }
      }
    }
    return make_column(*state, std::move(out)).release();
  });
}

// NumPy takes a refused buffer for "not an array" and would wrap the Column
// in one of its own; it asks for this method before it does.
PyObject* column_array(PyObject* self, PyObject* args, PyObject* kwargs) noexcept {
  return guarded([&]() -> PyObject* {
    static const char* const names[] = {"dtype", "copy", nullptr};
    PyObject* dtype = Py_None;
    PyObject* copy = Py_None;
    if (PyArg_ParseTupleAndKeywords(args, kwargs, "|OO:__array__", const_cast<char**>(names), &dtype, &copy) == 0) {
      return nullptr;
    }
    const ref view(PyMemoryView_FromObject(self));
    const ref numpy(view ? PyImport_ImportModule("numpy") : nullptr);
    if (!numpy) {
      return nullptr;
    }
    const ref make(PyObject_GetAttrString(numpy.get(), copy == Py_None ? "asarray" : "array"));
    const ref positional(PyTuple_Pack(1, view.get()));
    const ref named(copy == Py_None ? Py_BuildValue("{s:O}", "dtype", dtype)
                                    : Py_BuildValue("{s:O,s:O}", "dtype", dtype, "copy", copy));
    return make && positional && named ? PyObject_Call(make.get(), positional.get(), named.get()) : nullptr;
  });
}

PyObject* column_repr(PyObject* self) noexcept {
  const column_data& c = as_column(self)->content;
  if (c.absent == 0) {
    return PyUnicode_FromFormat("<blfx.Column '%s' format '%s' len %zu>", c.name, as_column(self)->format, c.length());
  }
  return PyUnicode_FromFormat("<blfx.Column '%s' format '%s' len %zu, %zu rows without a value>", c.name,
                              as_column(self)->format, c.length(), c.absent);
}

// ---------------------------------------------------------------------------
// BlobColumn
// ---------------------------------------------------------------------------
void blob_dealloc(PyObject* self) noexcept {
  PyTypeObject* type = Py_TYPE(self);
  std::destroy_at(&as_blob(self)->blob);
  std::destroy_at(&as_blob(self)->offsets);
  type->tp_free(self);
  Py_DECREF(type);
}

const column_data& offsets_of(PyObject* self) noexcept { return as_column(as_blob(self)->offsets.get())->content; }

Py_ssize_t blob_length(PyObject* self) noexcept { return static_cast<Py_ssize_t>(offsets_of(self).rows); }

PyObject* blob_blob(PyObject* self, void*) noexcept { return new_ref(as_blob(self)->blob.get()); }
PyObject* blob_offsets(PyObject* self, void*) noexcept { return new_ref(as_blob(self)->offsets.get()); }

PyObject* blob_valid(PyObject* self, void*) noexcept {
  return guarded([&]() -> PyObject* {
    const module_state* state = state_of(self);
    return state != nullptr ? valid_of(*state, offsets_of(self)).release() : nullptr;
  });
}

PyObject* blob_to_list(PyObject* self, PyObject*) noexcept {
  return guarded([&]() -> PyObject* {
    const column_data& offsets = offsets_of(self);
    const char* bytes = reinterpret_cast<const char*>(as_column(as_blob(self)->blob.get())->content.data.get());
    return make_list(offsets.rows, [&](std::size_t row) {
      if (!has_value(offsets, row)) {
        return new_ref(Py_None);
      }
      const auto begin = load<std::uint64_t>(offsets.data.get() + row * 8);
      const auto size = static_cast<Py_ssize_t>(load<std::uint64_t>(offsets.data.get() + (row + 1) * 8) - begin);
      return as_blob(self)->is_text ? PyUnicode_DecodeUTF8(bytes + begin, size, nullptr)
                                    : PyBytes_FromStringAndSize(bytes + begin, size);
    });
  });
}

PyObject* blob_array(PyObject* self, PyObject*, PyObject*) noexcept {
  return PyErr_Format(PyExc_BufferError,
                      "the rows of '%s' differ in length: take its blob and offsets (row i is "
                      "blob[offsets[i]:offsets[i + 1]]), or to_list()",
                      as_blob(self)->name);
}

PyObject* blob_repr(PyObject* self) noexcept {
  return PyUnicode_FromFormat("<blfx.BlobColumn '%s' len %zu, %zu bytes, %zu rows without a value>",
                              as_blob(self)->name, offsets_of(self).rows,
                              as_column(as_blob(self)->blob.get())->content.rows, offsets_of(self).absent);
}

const char valid_doc[] = "A Column of bool: which rows have a value.";
PyGetSetDef column_getset[] = {
    {"format", column_format, nullptr, "The struct module's code of the numbers, native size and order.", nullptr},
    {"valid", column_valid, nullptr, valid_doc, nullptr},
    {nullptr, nullptr, nullptr, nullptr, nullptr}};
PyMethodDef column_methods[] = {
    {"filled", reinterpret_cast<PyCFunction>(reinterpret_cast<void (*)()>(column_filled)),
     METH_VARARGS | METH_KEYWORDS,
     "filled($self, value)\n--\n\n"
     "The column with value in the rows that have none; itself when every row has one.\n\n"
     "For the offsets of a BlobColumn it takes no value and gives the plain offsets."},
    {"to_list", column_to_list, METH_NOARGS,
     "to_list($self, /)\n--\n\nThe rows as a list: numbers, tuples of numbers or bytes; None for a row without a "
     "value."},
    {"__array__", reinterpret_cast<PyCFunction>(reinterpret_cast<void (*)()>(column_array)),
     METH_VARARGS | METH_KEYWORDS, nullptr},
    {nullptr, nullptr, 0, nullptr}};
const char column_doc[] =
    "One value per row, in one read-only block of memory: memoryview(column) and numpy.asarray(column)\n"
    "copy nothing. While a row has no value, both raise BufferError; see valid and filled().\n"
    "A Column holds its own memory and nothing else.";

PyGetSetDef blob_getset[] = {
    {"blob", blob_blob, nullptr, "A Column of the bytes of every row, end to end.", nullptr},
    {"offsets", blob_offsets, nullptr,
     "A Column of len + 1 offsets: row i is blob[offsets[i]:offsets[i + 1]]. It counts as having no value where the "
     "row has none; offsets.filled() gives them all the same.",
     nullptr},
    {"valid", blob_valid, nullptr, valid_doc, nullptr},
    {nullptr, nullptr, nullptr, nullptr, nullptr}};
PyMethodDef blob_methods[] = {
    {"to_list", blob_to_list, METH_NOARGS,
     "to_list($self, /)\n--\n\nThe rows as a list of bytes (str for a text); None for a row without a value."},
    {"__array__", reinterpret_cast<PyCFunction>(reinterpret_cast<void (*)()>(blob_array)),
     METH_VARARGS | METH_KEYWORDS, nullptr},
    {nullptr, nullptr, 0, nullptr}};
const char blob_doc[] =
    "One run of bytes per row, of any length: blob holds them end to end and offsets says where each starts.";

}  // namespace

ref make_column(const module_state& state, column_data&& content) {
  auto* o = PyObject_New(column_object, reinterpret_cast<PyTypeObject*>(state[s_column]));
  if (o != nullptr) {
    ::new (static_cast<void*>(&o->content)) column_data(std::move(content));
    o->format[0] = o->content.format;
    o->format[1] = '\0';
    o->shape[0] = static_cast<Py_ssize_t>(o->content.length());
    o->shape[1] = static_cast<Py_ssize_t>(o->content.width);
    o->strides[0] = static_cast<Py_ssize_t>(o->content.width * o->content.item_size);
    o->strides[1] = static_cast<Py_ssize_t>(o->content.item_size);
  }
  return ref(reinterpret_cast<PyObject*>(o));
}

ref make_blob_column(const module_state& state, const char* name, bool is_text, column_data&& blob,
                     column_data&& offsets) {
  ref blob_column = make_column(state, std::move(blob));
  ref offsets_column = blob_column ? make_column(state, std::move(offsets)) : ref();
  if (!offsets_column) {
    return ref();
  }
  auto* o = PyObject_New(blob_object, reinterpret_cast<PyTypeObject*>(state[s_blob_column]));
  if (o != nullptr) {
    ::new (static_cast<void*>(&o->blob)) ref(std::move(blob_column));
    ::new (static_cast<void*>(&o->offsets)) ref(std::move(offsets_column));
    o->name = name;
    o->is_text = is_text;
  }
  return ref(reinterpret_cast<PyObject*>(o));
}

int add_column_types(PyObject* module, module_state& state) {
  PyType_Slot column_slots[] = {{Py_tp_doc, const_cast<char*>(column_doc)},
                                {Py_tp_new, reinterpret_cast<void*>(not_made_directly)},
                                {Py_tp_dealloc, reinterpret_cast<void*>(column_dealloc)},
                                {Py_tp_repr, reinterpret_cast<void*>(column_repr)},
                                {Py_tp_getset, column_getset},
                                {Py_tp_methods, column_methods},
                                {Py_mp_length, reinterpret_cast<void*>(column_length)},
                                {Py_bf_getbuffer, reinterpret_cast<void*>(column_getbuffer)},
                                {0, nullptr}};
  PyType_Slot blob_slots[] = {{Py_tp_doc, const_cast<char*>(blob_doc)},
                              {Py_tp_new, reinterpret_cast<void*>(not_made_directly)},
                              {Py_tp_dealloc, reinterpret_cast<void*>(blob_dealloc)},
                              {Py_tp_repr, reinterpret_cast<void*>(blob_repr)},
                              {Py_tp_getset, blob_getset},
                              {Py_tp_methods, blob_methods},
                              {Py_mp_length, reinterpret_cast<void*>(blob_length)},
                              {0, nullptr}};
  return add_final_type(module, state, s_column, "blfx.Column", sizeof(column_object), column_slots) == 0
             ? add_final_type(module, state, s_blob_column, "blfx.BlobColumn", sizeof(blob_object), blob_slots)
             : -1;
}

}  // namespace blfx_py
