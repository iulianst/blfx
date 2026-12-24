#include "arguments.hpp"

#include <memory>

namespace blfx_py {
namespace {

bool wrong_type(PyObject* value, const place& at, const char* wanted) {
  PyErr_Format(PyExc_TypeError, "%s must be %s, not %.100s", name_of(at).c_str(), wanted, Py_TYPE(value)->tp_name);
  return false;
}

ref to_index(PyObject* value, const place& at) {
  if (PyBool_Check(value) || !PyIndex_Check(value)) {
    wrong_type(value, at, "an int");
    return ref();
  }
  return ref(PyNumber_Index(value));
}

}  // namespace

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

std::string name_of(const place& at) { return at.up != nullptr ? name_of(*at.up) + "." + at.name : at.name; }

namespace {
// An OverflowError with the number in it, unless Python will not write one so
// long.
bool out_of_range(const place& at, const std::string& least, const std::string& most, PyObject* number) {
  ref text(PyObject_Repr(number));
  if (!text) {
    PyErr_Clear();
    text = ref(PyUnicode_FromString("a longer number"));
  }
  if (text) {
    PyErr_Format(PyExc_OverflowError, "%s must be %s to %s, not %.100U", name_of(at).c_str(), least.c_str(),
                 most.c_str(), text.get());
  }
  return false;
}
}  // namespace

bool to_unsigned(PyObject* value, const place& at, unsigned long long most, unsigned long long& out) {
  const ref index = to_index(value, at);
  if (!index) {
    return false;
  }
  out = PyLong_AsUnsignedLongLong(index.get());
  const bool failed = out == std::numeric_limits<unsigned long long>::max() && PyErr_Occurred() != nullptr;
  if (failed && !PyErr_ExceptionMatches(PyExc_OverflowError)) {
    return false;
  }
  if (failed || out > most) {
    PyErr_Clear();
    return out_of_range(at, "0", std::to_string(most), index.get());
  }
  return true;
}

bool to_signed(PyObject* value, const place& at, long long least, long long most, long long& out) {
  const ref index = to_index(value, at);
  if (!index) {
    return false;
  }
  int overflow = 0;
  out = PyLong_AsLongLongAndOverflow(index.get(), &overflow);
  if (out == -1 && overflow == 0 && PyErr_Occurred() != nullptr) {
    return false;
  }
  if (overflow != 0 || out < least || out > most) {
    return out_of_range(at, std::to_string(least), std::to_string(most), index.get());
  }
  return true;
}

bool to_double(PyObject* value, const place& at, double& out) {
  if (PyBool_Check(value) || !PyNumber_Check(value)) {
    return wrong_type(value, at, "a float");
  }
  out = PyFloat_AsDouble(value);
  if (out == -1.0 && PyErr_Occurred() != nullptr) {
    return false;
  }
  if (PyFloat_Check(value) || out != out) {
    return true;
  }
  // An int, a Decimal, a Fraction: only one that a double holds exactly.
  const ref number(PyFloat_FromDouble(out));
  const int is_exact = number ? PyObject_RichCompareBool(value, number.get(), Py_EQ) : -1;
  if (is_exact == 0) {
    PyErr_Format(PyExc_ValueError, "%s: no double equals %.100R exactly", name_of(at).c_str(), value);
  }
  return is_exact == 1;
}

bool to_bool(PyObject* value, const place& at, bool& out) {
  if (!PyBool_Check(value)) {
    return wrong_type(value, at, "a bool");
  }
  out = value == Py_True;
  return true;
}

bool to_bytes(PyObject* value, const place& at, conversions& made, std::span<const std::byte>& out) {
  if (!PyObject_CheckBuffer(value)) {
    return wrong_type(value, at, "bytes");
  }
  // A bytes object never changes; of any other buffer, a copy.
  ref bytes(PyBytes_CheckExact(value) ? new_ref(value) : PyBytes_FromObject(value));
  if (!bytes) {
    return false;
  }
  out = {reinterpret_cast<const std::byte*>(PyBytes_AS_STRING(bytes.get())),
         static_cast<std::size_t>(PyBytes_GET_SIZE(bytes.get()))};
  made.byte_count = out.size();
  made.kept.push_back(std::move(bytes));
  return true;
}

bool to_wide_text(PyObject* value, const place& at, conversions& made, blfx::wide_text& out) {
  if (!PyUnicode_Check(value)) {
    return wrong_type(value, at, "a str");
  }
  ref units(PyUnicode_AsEncodedString(value, "utf-16-le", "strict"));
  if (!units) {
    return false;
  }
  auto text = blfx::wide_text::from_bytes({reinterpret_cast<const std::byte*>(PyBytes_AS_STRING(units.get())),
                                           static_cast<std::size_t>(PyBytes_GET_SIZE(units.get()))},
                                          2);
  if (!text) {
    PyErr_SetString(PyExc_ValueError, text.error().message.c_str());
    return false;
  }
  out = text.value();
  made.kept.push_back(std::move(units));
  return true;
}

ref to_items(PyObject* value, const place& at, std::size_t count) {
  if (!PyTuple_Check(value) && !PyList_Check(value)) {
    PyErr_Format(PyExc_TypeError, "%s must be a tuple of %zu values, not %.100s", name_of(at).c_str(), count,
                 Py_TYPE(value)->tp_name);
    return ref();
  }
  ref items(PySequence_Tuple(value));
  if (items && static_cast<std::size_t>(PyTuple_GET_SIZE(items.get())) != count) {
    PyErr_Format(PyExc_ValueError, "%s takes %zu values, not %zd", name_of(at).c_str(), count,
                 PyTuple_GET_SIZE(items.get()));
    return ref();
  }
  return items;
}

}  // namespace blfx_py
