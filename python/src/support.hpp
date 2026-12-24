// Reference ownership, module state and the exception boundary.
#ifndef BLFX_PYTHON_SUPPORT_HPP
#define BLFX_PYTHON_SUPPORT_HPP

#define PY_SSIZE_T_CLEAN
#include <Python.h>

#include "typed_table.hpp"

#include <array>
#include <cstdint>
#include <exception>
#include <new>
#include <stdexcept>
#include <utility>

namespace blfx_py {

// Owns one reference (or none).
class ref {
public:
  ref() noexcept = default;
  explicit ref(PyObject* owned) noexcept : p_(owned) {}
  ref(ref&& other) noexcept : p_(std::exchange(other.p_, nullptr)) {}
  ref& operator=(ref&& other) noexcept {
    ref old(std::exchange(p_, std::exchange(other.p_, nullptr)));
    return *this;
  }
  ref(const ref&) = delete;
  ref& operator=(const ref&) = delete;
  ~ref() { Py_XDECREF(p_); }

  PyObject* get() const noexcept { return p_; }
  PyObject* release() noexcept { return std::exchange(p_, nullptr); }
  explicit operator bool() const noexcept { return p_ != nullptr; }

private:
  PyObject* p_ = nullptr;
};

inline PyObject* new_ref(PyObject* p) noexcept {
  Py_INCREF(p);
  return p;
}

inline constexpr std::size_t typed_count = list_size<typed_structs>::value;
inline constexpr std::size_t record_count = list_size<records>::value;
// Every type number blfx has a name for is below this.
inline constexpr std::size_t type_numbers = 256;
// Every blfx::errc is below this.
inline constexpr std::size_t error_numbers = 64;

// The module's references, all in one array so that traverse and clear
// cannot miss one.
enum slot : std::size_t {
  s_blf_error,
  s_error_code,
  s_object_type,
  s_object_flags,
  s_tail_status,
  s_no_flags,
  s_object,
  s_reader,
  s_writer,
  s_column_reader,
  s_batch,
  s_table,
  s_column,
  s_blob_column,
  s_comment_attribute,
  s_tail_info,
  s_key_type,
  s_key_timestamp_ns,
  s_key_anomalies,
  s_key_body,
  s_key_header,
  s_types,                             // ObjectType members by number
  s_errors = s_types + type_numbers,   // ErrorCode members by number
  s_typed = s_errors + error_numbers,  // the classes of typed_structs
  s_names = s_typed + typed_count,     // the member names of each, a tuple
  s_records = s_names + typed_count,   // the tuple types of records
  s_count = s_records + record_count
};
struct module_state {
  std::array<PyObject*, s_count> refs;
  PyObject* operator[](std::size_t i) const noexcept { return refs[i]; }
};

// The state of the module that made self's class. Null with TypeError set for
// a class of Python's own, which Python 3.9 lets a program assign to
// __class__.
inline module_state* state_of(PyObject* self) noexcept {
  return static_cast<module_state*>(PyType_GetModuleState(Py_TYPE(self)));
}

inline void set_python_error() noexcept {
  try {
    throw;
  } catch (const std::bad_alloc&) {
    PyErr_NoMemory();
  } catch (const std::invalid_argument& e) {
    PyErr_SetString(PyExc_ValueError, e.what());
  } catch (const std::domain_error& e) {
    PyErr_SetString(PyExc_ValueError, e.what());
  } catch (const std::length_error& e) {
    PyErr_SetString(PyExc_ValueError, e.what());
  } catch (const std::range_error& e) {
    PyErr_SetString(PyExc_ValueError, e.what());
  } catch (const std::out_of_range& e) {
    PyErr_SetString(PyExc_IndexError, e.what());
  } catch (const std::overflow_error& e) {
    PyErr_SetString(PyExc_OverflowError, e.what());
  } catch (const std::exception& e) {
    PyErr_SetString(PyExc_RuntimeError, e.what());
  } catch (...) {
    PyErr_SetString(PyExc_RuntimeError, "unknown C++ exception");
  }
}

// Every function CPython calls runs its body in here: no C++ exception
// crosses into C.
template <class F>
PyObject* guarded(F&& f) noexcept {
  try {
    return std::forward<F>(f)();
  } catch (...) {
    set_python_error();
    return nullptr;
  }
}

// tp_new of the classes whose objects only this module makes.
PyObject* not_made_directly(PyTypeObject* type, PyObject*, PyObject*) noexcept;

#ifdef Py_TPFLAGS_IMMUTABLETYPE
inline constexpr unsigned long final_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_IMMUTABLETYPE;
#else
inline constexpr unsigned long final_flags = Py_TPFLAGS_DEFAULT;  // Python 3.9
#endif

// Creates a class nothing can derive from and adds it to the module. 0, or
// -1 with an exception set.
int add_final_type(PyObject* module, module_state& state, std::size_t where, const char* name, std::size_t size,
                   PyType_Slot* slots);

// A new BlfError for `e`, or null with another exception set. No Python code
// runs in it, but on Python before 3.12 it may collect garbage. The positions are None when the error has no
// place in the file. `path` is named in the text (an error of opening it).
ref make_error(const module_state& state, const blfx::error& e, bool located, PyObject* path = nullptr);
// Raises it.
PyObject* raise_error(const module_state& state, const blfx::error& e, bool located, PyObject* path = nullptr);

}  // namespace blfx_py

#endif
