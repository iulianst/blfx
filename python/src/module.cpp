// The module blfx._blfx: its state, BlfError and the enums.
#include "batch.hpp"
#include "columns.hpp"
#include "objects.hpp"
#include "reader.hpp"
#include "writer.hpp"

#include <cstring>
#include <string>

namespace blfx_py {
namespace {

// The enum members' names for the text of an error.
const char* code_name(blfx::errc code) noexcept {
  for (const enumerator& e : errc_values) {
    if (e.value == static_cast<long long>(code)) {
      return e.name;
    }
  }
  return "?";
}

PyObject* number(std::uint64_t n) { return PyLong_FromUnsignedLongLong(n); }

bool set_attribute(PyObject* object, const char* name, PyObject* owned) {
  const ref value(owned);
  return value && PyObject_SetAttrString(object, name, value.get()) == 0;
}

int add_error(PyObject* module, module_state& state) {
  // The defaults make an instance raised by other code whole.
  const ref defaults(Py_BuildValue("{s:O,s:s,s:O,s:O,s:O,s:O}", "code", Py_None, "message", "", "file_offset", Py_None,
                                   "stream_offset", Py_None, "object_index", Py_None, "index_relative", Py_False));
  if (!defaults) {
    return -1;
  }
  state.refs[s_blf_error] = PyErr_NewExceptionWithDoc(
      "blfx.BlfError",
      "What blfx found wrong with a file, or an I/O error.\n\n"
      "code: an ErrorCode. message: the description alone.\n"
      "file_offset, stream_offset, object_index: where; None for an error of one object's fields or of opening the file.\n"
      "index_relative: stream_offset and object_index count from a seek index entry's object.",
      nullptr, defaults.get());
  return state[s_blf_error] != nullptr ? PyObject_SetAttrString(module, "BlfError", state[s_blf_error]) : -1;
}

template <std::size_t N>
int add_enum(PyObject* module, module_state& state, PyObject* enum_module, std::size_t where, const char* base,
             const char* name, const char* doc, const enumerator (&values)[N]) {
  const ref items(PyList_New(0));
  for (const enumerator& e : values) {
    const ref item(items ? Py_BuildValue("(sL)", e.name, e.value) : nullptr);
    if (!item || PyList_Append(items.get(), item.get()) < 0) {
      return -1;
    }
  }
  const ref make(PyObject_GetAttrString(enum_module, base));
  const ref args(Py_BuildValue("(sO)", name, items.get()));
  const ref kwargs(Py_BuildValue("{s:s}", "module", "blfx"));
  state.refs[where] = make && args && kwargs ? PyObject_Call(make.get(), args.get(), kwargs.get()) : nullptr;
  return state[where] != nullptr && set_attribute(state[where], "__doc__", PyUnicode_FromString(doc)) &&
                 PyObject_SetAttrString(module, name, state[where]) == 0
             ? 0
             : -1;
}

int add_enums(PyObject* module, module_state& state) {
  const ref enum_module(PyImport_ImportModule("enum"));
  if (!enum_module ||
      add_enum(module, state, enum_module.get(), s_object_type, "IntEnum", "ObjectType",
               "The object types of the format, by number.", object_type_values) < 0 ||
      add_enum(module, state, enum_module.get(), s_object_flags, "IntFlag", "ObjectFlags",
               "What blfx noticed about an object.", object_flags_values) < 0 ||
      add_enum(module, state, enum_module.get(), s_error_code, "IntEnum", "ErrorCode", "The kinds of BlfError.",
               errc_values) < 0 ||
      add_enum(module, state, enum_module.get(), s_tail_status, "IntEnum", "TailStatus",
               "What the reader made of a file's claim to a closing tail.", tail_status_values) < 0) {
    return -1;
  }
  for (const enumerator& e : object_type_values) {
    if (e.value < 0 || e.value >= static_cast<long long>(type_numbers)) {
      PyErr_SetString(PyExc_SystemError, "blfx: type_numbers is too small");
      return -1;
    }
    PyObject*& member = state.refs[s_types + static_cast<std::size_t>(e.value)];
    if (member == nullptr && (member = PyObject_CallFunction(state[s_object_type], "L", e.value)) == nullptr) {
      return -1;
    }
  }
  for (const enumerator& e : errc_values) {
    if (e.value < 0 || e.value >= static_cast<long long>(error_numbers)) {
      PyErr_SetString(PyExc_SystemError, "blfx: error_numbers is too small");
      return -1;
    }
    PyObject*& member = state.refs[s_errors + static_cast<std::size_t>(e.value)];
    if ((member = PyObject_CallFunction(state[s_error_code], "L", e.value)) == nullptr) {
      return -1;
    }
  }
  state.refs[s_no_flags] = PyObject_CallFunction(state[s_object_flags], "i", 0);
  return state[s_no_flags] != nullptr ? 0 : -1;
}

int module_exec(PyObject* module) noexcept {
  const ref done(guarded([&]() -> PyObject* {
    auto& state = *static_cast<module_state*>(PyModule_GetState(module));
    const std::pair<std::size_t, const char*> keys[] = {{s_key_type, "type"},
                                                        {s_key_timestamp_ns, "timestamp_ns"},
                                                        {s_key_anomalies, "anomalies"},
                                                        {s_key_body, "body"},
                                                        {s_key_header, "header"}};
    for (const auto& [where, text] : keys) {
      if ((state.refs[where] = PyUnicode_InternFromString(text)) == nullptr) {
        return nullptr;
      }
    }
    if (add_error(module, state) < 0 || add_enums(module, state) < 0 || add_object_types(module, state) < 0 ||
        add_column_types(module, state) < 0 || add_batch_types(module, state) < 0 ||
        add_reader_types(module, state) < 0 || add_writer_type(module, state) < 0 ||
        PyModule_AddStringConstant(module, "__version__", BLFX_VERSION_STRING) < 0) {
      return nullptr;
    }
    return new_ref(Py_None);
  }));
  return done ? 0 : -1;
}

int module_traverse(PyObject* module, visitproc visit, void* arg) noexcept {
  for (PyObject* p : static_cast<module_state*>(PyModule_GetState(module))->refs) {
    Py_VISIT(p);
  }
  return 0;
}

int module_clear(PyObject* module) noexcept {
  for (PyObject*& p : static_cast<module_state*>(PyModule_GetState(module))->refs) {
    Py_CLEAR(p);
  }
  return 0;
}

void module_free(void* module) noexcept { module_clear(static_cast<PyObject*>(module)); }

PyModuleDef_Slot module_slots[] = {{Py_mod_exec, reinterpret_cast<void*>(module_exec)}, {0, nullptr}};
PyModuleDef module_def = {PyModuleDef_HEAD_INIT,
                          "_blfx",
                          "The compiled part of blfx.",
                          static_cast<Py_ssize_t>(sizeof(module_state)),
                          nullptr,
                          module_slots,
                          module_traverse,
                          module_clear,
                          module_free};

}  // namespace

PyObject* not_made_directly(PyTypeObject* type, PyObject*, PyObject*) noexcept {
  PyErr_Format(PyExc_TypeError, "%s objects come from a blfx.Reader and cannot be made directly", type->tp_name);
  return nullptr;
}

int add_final_type(PyObject* module, module_state& state, std::size_t where, const char* name, std::size_t size,
                   PyType_Slot* slots) {
  PyType_Spec spec{name, static_cast<int>(size), 0, static_cast<unsigned int>(final_flags), slots};
  state.refs[where] = PyType_FromModuleAndSpec(module, &spec, nullptr);
  return state[where] != nullptr ? PyObject_SetAttrString(module, std::strrchr(name, '.') + 1, state[where]) : -1;
}

ref make_error(const module_state& state, const blfx::error& e, bool located, PyObject* path) {
  const ref message(
      PyUnicode_DecodeUTF8(e.message.data(), static_cast<Py_ssize_t>(e.message.size()), "replace"));
  if (!message) {
    return ref();
  }
  ref text;
  if (path != nullptr) {
    text = ref(PyUnicode_FromFormat("%U: %U [%s]", path, message.get(), code_name(e.code)));
  } else if (located) {
    text = ref(PyUnicode_FromFormat("%U [%s, file offset %llu, object %llu%s]", message.get(), code_name(e.code),
                                    static_cast<unsigned long long>(e.file_offset),
                                    static_cast<unsigned long long>(e.object_index),
                                    e.index_relative ? " after a seek index entry's" : ""));
  } else {
    text = ref(PyUnicode_FromFormat("%U [%s]", message.get(), code_name(e.code)));
  }
  ref exception(text ? PyObject_CallFunctionObjArgs(state[s_blf_error], text.get(), nullptr) : nullptr);
  if (!exception || !set_attribute(exception.get(), "message", new_ref(message.get())) ||
      !set_attribute(exception.get(), "code", new_ref(state[s_errors + static_cast<std::size_t>(e.code)]))) {
    return ref();
  }
  if (located && (!set_attribute(exception.get(), "file_offset", number(e.file_offset)) ||
                  !set_attribute(exception.get(), "stream_offset", number(e.stream_offset)) ||
                  !set_attribute(exception.get(), "object_index", number(e.object_index)) ||
                  !set_attribute(exception.get(), "index_relative", PyBool_FromLong(e.index_relative ? 1 : 0)))) {
    return ref();
  }
  return exception;
}

PyObject* raise_error(const module_state& state, const blfx::error& e, bool located, PyObject* path) {
  if (const ref exception = make_error(state, e, located, path)) {
    PyErr_SetObject(state[s_blf_error], exception.get());
  }
  return nullptr;
}

}  // namespace blfx_py

PyMODINIT_FUNC PyInit__blfx() { return PyModuleDef_Init(&blfx_py::module_def); }
