#include "objects.hpp"

#include <algorithm>
#include <cstring>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

namespace blfx_py {

static_assert(std::is_same_v<typed_structs, blfx::detail::typed_structs>,
              "typed_table.hpp is older than blfx/visit.hpp: run python/make_typed.py");

namespace {

// ---------------------------------------------------------------------------
// Values
// ---------------------------------------------------------------------------
PyObject* bytes_of(const void* data, std::size_t size) {
  return PyBytes_FromStringAndSize(static_cast<const char*>(data), static_cast<Py_ssize_t>(size));
}

template <class T>
struct array_traits : std::false_type {};
template <class E, std::size_t N>
struct array_traits<std::array<E, N>> : std::true_type {
  using element = E;
};
template <class T>
struct is_optional : std::false_type {};
template <class T>
struct is_optional<std::optional<T>> : std::true_type {};

template <class T>
PyObject* record_to_python(const module_state& state, const T& value);

template <class V>
PyObject* to_python(const module_state& state, const V& v) {
  if constexpr (is_optional<V>::value) {
    if (!v) {
      Py_RETURN_NONE;
    }
    return to_python(state, *v);
  } else if constexpr (std::is_same_v<V, bool>) {
    return PyBool_FromLong(v ? 1 : 0);
  } else if constexpr (std::is_same_v<V, double>) {
    return PyFloat_FromDouble(v);
  } else if constexpr (std::is_integral_v<V> && std::is_signed_v<V>) {
    return PyLong_FromLongLong(v);
  } else if constexpr (std::is_integral_v<V>) {
    if constexpr (sizeof(V) <= sizeof(unsigned long)) {
      return PyLong_FromUnsignedLong(v);
    } else {
      return PyLong_FromUnsignedLongLong(v);
    }
  } else if constexpr (std::is_same_v<V, std::span<const std::byte>> || std::is_same_v<V, std::string_view>) {
    return bytes_of(v.data(), v.size());
  } else if constexpr (std::is_same_v<V, blfx::wide_text>) {
    const std::string text = v.to_utf8();  // valid UTF-8: invalid units became U+FFFD
    return PyUnicode_DecodeUTF8(text.data(), static_cast<Py_ssize_t>(text.size()), nullptr);
  } else if constexpr (std::is_same_v<V, blfx::tail_status>) {
    return PyObject_CallFunction(state[s_tail_status], "i", static_cast<int>(v));
  } else if constexpr (array_traits<V>::value) {
    using E = typename array_traits<V>::element;
    if constexpr (std::is_same_v<E, std::byte> || std::is_same_v<E, char>) {
      return bytes_of(v.data(), v.size());
    } else {
      ref out(PyTuple_New(static_cast<Py_ssize_t>(v.size())));
      for (std::size_t i = 0; out && i < v.size(); ++i) {
        PyObject* item = to_python(state, v[i]);
        if (item == nullptr) {
          return nullptr;
        }
        PyTuple_SET_ITEM(out.get(), static_cast<Py_ssize_t>(i), item);
      }
      return out.release();
    }
  } else {
    return record_to_python(state, v);
  }
}

// Fills `out`, a new named tuple, with the values; null when one failed.
template <class... Makers>
PyObject* fill_tuple(PyObject* type, Makers&&... makers) {
  ref out(PyStructSequence_New(reinterpret_cast<PyTypeObject*>(type)));
  if (!out) {
    return nullptr;
  }
  Py_ssize_t i = 0;
  const auto put = [&](auto& make) {
    PyObject* item = make();
    if (item == nullptr) {
      return false;
    }
    PyStructSequence_SetItem(out.get(), i++, item);
    return true;
  };
  return (put(makers) && ...) ? out.release() : nullptr;
}

template <class T>
PyObject* record_to_python(const module_state& state, const T& value) {
  return std::apply(
      [&](const auto&... m) {
        return fill_tuple(state[s_records + index_of<T, records>::value],
                          [&] { return to_python(state, std::invoke(std::remove_cvref_t<decltype(m)>::read, value)); }...);
      },
      record<T>::members);
}

PyObject* flags_to_python(const module_state& state, blfx::object_flags flags) {
  if (flags == blfx::object_flags::none) {
    return new_ref(state[s_no_flags]);
  }
  return PyObject_CallFunction(state[s_object_flags], "k",
                               static_cast<unsigned long>(static_cast<std::uint32_t>(flags)));
}

// ---------------------------------------------------------------------------
// The objects
// ---------------------------------------------------------------------------
// An object owns its bytes: they follow it in the same allocation, which
// never moves, so a decoded struct's spans into them live as long as it does.
struct object_base {
  PyObject_VAR_HEAD  // ob_size: the number of bytes held
  const std::byte* data;
  blfx::object_header header;
  std::uint32_t body_offset;
  blfx::object_flags framing;  // what the reader noticed
  // The place of its struct in typed_structs, -1 for none; its class is the
  // struct's (Python assigns no other to __class__: their layouts differ).
  std::int16_t kind;
  bool is_decoded;
};
template <class T>
struct typed_object {
  object_base base;
  alignas(T) std::byte decoded[sizeof(T)];
};

object_base* as_object(PyObject* self) noexcept { return reinterpret_cast<object_base*>(self); }

std::span<const std::byte> bytes_held(const object_base* o) noexcept {
  return {o->data, static_cast<std::size_t>(Py_SIZE(o))};
}

// The decoded struct of an object of T's kind, decoding it the first time.
// Null with `error` set when the decode fails.
template <class T>
const T* decode_in_place(object_base* o, std::optional<blfx::error>& error) {
  static_assert(std::is_trivially_destructible_v<T> && alignof(T) <= alignof(std::max_align_t));
  std::byte* storage = reinterpret_cast<typed_object<T>*>(o)->decoded;
  if (!o->is_decoded) {
    auto view = blfx::object_view::from_bytes(bytes_held(o));
    if (!view) {
      error.emplace(std::move(view).error());
      return nullptr;
    }
    auto decoded = blfx::decode<T>(view.value());
    if (!decoded) {
      error.emplace(std::move(decoded).error());
      return nullptr;
    }
    ::new (static_cast<void*>(storage)) T(std::move(decoded).value());
    o->is_decoded = true;
  }
  return std::launder(reinterpret_cast<const T*>(storage));
}

template <class T, auto Read>
PyObject* get_member(PyObject* self, void*) noexcept {
  return guarded([&]() -> PyObject* {
    const module_state* state = state_of(self);
    if (state == nullptr) {
      return nullptr;
    }
    std::optional<blfx::error> error;
    const T* s = decode_in_place<T>(as_object(self), error);
    return s != nullptr ? to_python(*state, std::invoke(Read, *s)) : raise_error(*state, *error, false);
  });
}

struct field {
  const char* name;
  getter get;
  bool is_helper;
};

template <class T>
constexpr auto make_fields() {
  return std::apply(
      [](const auto&... m) {
        return std::array<field, sizeof...(m)>{
            field{m.name, &get_member<T, std::remove_cvref_t<decltype(m)>::read>,
                  std::remove_cvref_t<decltype(m)>::is_helper}...};
      },
      typed<T>::members);
}
template <class T>
inline constexpr auto fields_of = make_fields<T>();

template <class T>
auto make_getset() {
  std::array<PyGetSetDef, fields_of<T>.size() + 1> out{};
  for (std::size_t i = 0; i < fields_of<T>.size(); ++i) {
    out[i] = PyGetSetDef{fields_of<T>[i].name, fields_of<T>[i].get, nullptr, nullptr, nullptr};
  }
  return out;
}

template <class T>
blfx::object_flags all_flags(object_base* o) {
  std::optional<blfx::error> error;
  if (const T* s = decode_in_place<T>(o, error)) {
    return o->framing | s->anomalies;
  }
  auto view = blfx::object_view::from_bytes(bytes_held(o));
  return view ? o->framing | blfx::detail::opaque_fallback(view.value()).anomalies()
              : o->framing | blfx::object_flags::typed_decode_failed;
}

template <class T>
channel_answer channel_in(const blfx::object_view& view) {
  if constexpr (has_channel<T>) {
    auto decoded = blfx::decode<T>(view);
    if (decoded) {
      if (const auto channel = channel_of(decoded.value())) {
        return {channel_match::yes, *channel};
      }
    }
    return {channel_match::unknown};
  } else {
    return {channel_match::no};
  }
}

// What the code that does not know the struct at compile time needs of it.
struct kind_info {
  const char* name;
  std::span<const field> fields;
  blfx::object_flags (*flags)(object_base*);
  channel_answer (*channel)(const blfx::object_view&);
};
template <class... Ts>
constexpr auto make_kinds(blfx::detail::type_list<Ts...>) {
  return std::array<kind_info, sizeof...(Ts)>{
      kind_info{typed<Ts>::name, fields_of<Ts>, &all_flags<Ts>, &channel_in<Ts>}...};
}
constexpr auto kinds = make_kinds(typed_structs{});

template <class... Ts>
constexpr auto make_type_index(blfx::detail::type_list<Ts...>) {
  std::array<std::int16_t, type_numbers> out{};
  for (std::uint32_t n = 0; n < type_numbers; ++n) {
    out[n] = -1;
    std::int16_t i = 0;
    // The first struct that accepts the number, as blfx::visit() looks.
    ((out[n] < 0 && blfx::detail::accepts_type<Ts>(n) ? void(out[n] = i) : void(), ++i), ...);
  }
  return out;
}
constexpr auto type_index = make_type_index(typed_structs{});

const kind_info* kind_of(const object_base* o) noexcept {
  return o->kind < 0 ? nullptr : &kinds[static_cast<std::size_t>(o->kind)];
}

PyObject* object_new(PyTypeObject* type, PyObject*, PyObject*) noexcept {
  PyErr_Format(PyExc_TypeError, "%s objects come from a blfx.Reader and cannot be made directly", type->tp_name);
  return nullptr;
}

void object_dealloc(PyObject* self) noexcept {
  PyTypeObject* type = Py_TYPE(self);
  type->tp_free(self);  // nothing in the object needs a destructor (decode_in_place)
  Py_DECREF(type);
}

int object_getbuffer(PyObject* self, Py_buffer* buffer, int flags) noexcept {
  const auto bytes = bytes_held(as_object(self));
  return PyBuffer_FillInfo(buffer, self, const_cast<std::byte*>(bytes.data()),
                           static_cast<Py_ssize_t>(bytes.size()), 1, flags);
}

PyObject* type_to_python(const module_state& state, std::uint32_t type) {
  PyObject* named = type < type_numbers ? state[s_types + type] : nullptr;
  return named != nullptr ? new_ref(named) : PyLong_FromUnsignedLong(type);
}

PyObject* object_type(PyObject* self, void*) noexcept {
  const module_state* state = state_of(self);
  return state != nullptr ? type_to_python(*state, as_object(self)->header.object_type_raw) : nullptr;
}

PyObject* object_timestamp_ns(PyObject* self, void*) noexcept {
  const auto ns = as_object(self)->header.timestamp_ns();
  if (!ns) {
    Py_RETURN_NONE;
  }
  return PyLong_FromUnsignedLongLong(*ns);
}

PyObject* object_header(PyObject* self, void*) noexcept {
  return guarded([&]() -> PyObject* {
    const module_state* state = state_of(self);
    return state != nullptr ? record_to_python(*state, as_object(self)->header) : nullptr;
  });
}

PyObject* object_anomalies(PyObject* self, void*) noexcept {
  return guarded([&]() -> PyObject* {
    const module_state* state = state_of(self);
    if (state == nullptr) {
      return nullptr;
    }
    object_base* o = as_object(self);
    const kind_info* kind = kind_of(o);
    return flags_to_python(*state, kind != nullptr ? kind->flags(o) : o->framing);
  });
}

PyObject* object_channel(PyObject*, void*) noexcept { Py_RETURN_NONE; }

PyObject* object_body(PyObject* self, void*) noexcept {
  const auto body = bytes_held(as_object(self)).subspan(as_object(self)->body_offset);
  return bytes_of(body.data(), body.size());
}

PyObject* object_to_dict(PyObject* self, PyObject*) noexcept {
  return guarded([&]() -> PyObject* {
    const module_state* state = state_of(self);
    ref out(state != nullptr ? PyDict_New() : nullptr);
    if (!out) {
      return nullptr;
    }
    const auto put = [&](PyObject* key, PyObject* owned) {
      const ref value(owned);
      return value && PyDict_SetItem(out.get(), key, value.get()) == 0;
    };
    if (!put((*state)[s_key_type], object_type(self, nullptr)) ||
        !put((*state)[s_key_timestamp_ns], object_timestamp_ns(self, nullptr)) ||
        !put((*state)[s_key_anomalies], object_anomalies(self, nullptr))) {
      return nullptr;
    }
    const kind_info* kind = kind_of(as_object(self));
    if (kind == nullptr) {
      return put((*state)[s_key_body], object_body(self, nullptr)) ? out.release() : nullptr;
    }
    PyObject* names = (*state)[s_names + static_cast<std::size_t>(as_object(self)->kind)];
    Py_ssize_t i = 0;
    for (const field& f : kind->fields) {
      if (!f.is_helper && !put(PyTuple_GET_ITEM(names, i++), f.get(self, nullptr))) {
        return nullptr;
      }
    }
    return out.release();
  });
}

// `name=value` for repr(): nothing for an absent or empty value, the size of
// long bytes. False with an exception set.
bool describe(PyObject* parts, const char* name, PyObject* owned) {
  const ref value(owned);
  if (!value) {
    return false;
  }
  const bool is_bytes = PyBytes_Check(value.get()) != 0;
  if (value.get() == Py_None || (is_bytes && PyBytes_GET_SIZE(value.get()) == 0)) {
    return true;
  }
  const ref part(is_bytes && PyBytes_GET_SIZE(value.get()) > 64
                     ? PyUnicode_FromFormat("%s=<%zd bytes>", name, PyBytes_GET_SIZE(value.get()))
                     : PyUnicode_FromFormat("%s=%R", name, value.get()));
  return part && PyList_Append(parts, part.get()) == 0;
}

PyObject* object_repr(PyObject* self) noexcept {
  return guarded([&]() -> PyObject* {
    const module_state* state = state_of(self);
    if (state == nullptr) {
      return nullptr;
    }
    const object_base* o = as_object(self);
    const kind_info* kind = kind_of(o);
    const ref parts(PyList_New(0));
    if (!parts || !describe(parts.get(), "timestamp_ns", object_timestamp_ns(self, nullptr))) {
      return nullptr;
    }
    if (kind == nullptr) {
      if (!describe(parts.get(), "type", PyLong_FromUnsignedLong(o->header.object_type_raw)) ||
          !describe(parts.get(), "body", object_body(self, nullptr))) {
        return nullptr;
      }
    } else {
      for (const field& f : kind->fields) {
        if (f.is_helper || describe(parts.get(), f.name, f.get(self, nullptr))) {
          continue;
        }
        if (!PyErr_ExceptionMatches((*state)[s_blf_error])) {
          return nullptr;
        }
        // A damaged object still has a repr.
        PyErr_Clear();
        const ref damaged(PyUnicode_FromFormat("<%zd bytes that do not decode>", Py_SIZE(o)));
        if (!damaged || PyList_Append(parts.get(), damaged.get()) < 0) {
          return nullptr;
        }
        break;
      }
    }
    const ref space(PyUnicode_FromString(" "));
    const ref joined(space ? PyUnicode_Join(space.get(), parts.get()) : nullptr);
    return joined ? PyUnicode_FromFormat("<%s %U>", kind != nullptr ? kind->name : "blfx.Object", joined.get())
                  : nullptr;
  });
}

PyGetSetDef object_getset[] = {
    {"type", object_type, nullptr, "The object's type: an ObjectType member, or an int for a number without one.",
     nullptr},
    {"timestamp_ns", object_timestamp_ns, nullptr,
     "The timestamp in nanoseconds, or None when the object holds none or it does not fit 64 bits.", nullptr},
    {"header", object_header, nullptr, "The object's header as the file holds it (ObjectHeader).", nullptr},
    {"anomalies", object_anomalies, nullptr,
     "What blfx noticed about the object (ObjectFlags), its typed decode included.", nullptr},
    {"channel", object_channel, nullptr, "The channel, or None for a type or an object without one.", nullptr},
    {"body", object_body, nullptr, "The bytes after the header; memoryview(obj) is the whole object, uncopied.",
     nullptr},
    {nullptr, nullptr, nullptr, nullptr, nullptr}};
PyMethodDef object_methods[] = {
    {"to_dict", object_to_dict, METH_NOARGS,
     "to_dict()\n--\n\nThe object as a dict: type, timestamp_ns, anomalies, then every member (body for a type "
     "without a class of its own)."},
    {nullptr, nullptr, 0, nullptr}};

#ifdef Py_TPFLAGS_IMMUTABLETYPE
constexpr unsigned long final_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_IMMUTABLETYPE;
#else
constexpr unsigned long final_flags = Py_TPFLAGS_DEFAULT;  // Python 3.9
#endif

// ---------------------------------------------------------------------------
// The classes
// ---------------------------------------------------------------------------
int add_to_module(PyObject* module, const char* full_name, PyObject* object) {
  return PyObject_SetAttrString(module, std::strrchr(full_name, '.') + 1, object);
}

int add_object(PyObject* module, module_state& state) {
  static const char doc[] =
      "An object read from a BLF file, holding its own copy of the object's bytes. A type blfx has a "
      "layout for comes as the subclass of its name; any other as an Object.";
  PyType_Slot slots[] = {{Py_tp_doc, const_cast<char*>(doc)},
                         {Py_tp_new, reinterpret_cast<void*>(object_new)},
                         {Py_tp_dealloc, reinterpret_cast<void*>(object_dealloc)},
                         {Py_tp_repr, reinterpret_cast<void*>(object_repr)},
                         {Py_tp_getset, object_getset},
                         {Py_tp_methods, object_methods},
                         {Py_bf_getbuffer, reinterpret_cast<void*>(object_getbuffer)},
                         {0, nullptr}};
  PyType_Spec spec{"blfx.Object", static_cast<int>(sizeof(object_base)), 1,
                   static_cast<unsigned int>(final_flags | Py_TPFLAGS_BASETYPE), slots};
  state.refs[s_object] = PyType_FromModuleAndSpec(module, &spec, nullptr);
  return state[s_object] != nullptr ? add_to_module(module, "blfx.Object", state[s_object]) : -1;
}

template <class T>
int add_typed(PyObject* module, module_state& state) {
  static auto getset = make_getset<T>();
  static_assert(static_cast<std::uint32_t>(T::type) < type_numbers);
  constexpr std::size_t kind = index_of<T, typed_structs>::value;
  std::string doc = "An object of type " + std::to_string(static_cast<std::uint32_t>(T::type)) + " (";
  doc += blfx::name(T::type);
  doc += "). A member the object is too short to hold is None.";
  PyType_Slot slots[] = {{Py_tp_doc, doc.data()}, {Py_tp_getset, getset.data()}, {0, nullptr}};
  PyType_Spec spec{typed<T>::name, static_cast<int>(sizeof(typed_object<T>)), 1,
                   static_cast<unsigned int>(final_flags), slots};
  const ref bases(PyTuple_Pack(1, state[s_object]));
  if (!bases) {
    return -1;
  }
  state.refs[s_typed + kind] = PyType_FromModuleAndSpec(module, &spec, bases.get());
  if (state[s_typed + kind] == nullptr || add_to_module(module, typed<T>::name, state[s_typed + kind]) < 0) {
    return -1;
  }
  const auto count = std::count_if(fields_of<T>.begin(), fields_of<T>.end(), [](const field& f) { return !f.is_helper; });
  ref names(PyTuple_New(static_cast<Py_ssize_t>(count)));
  Py_ssize_t i = 0;
  for (const field& f : fields_of<T>) {
    if (!names) {
      return -1;
    }
    if (!f.is_helper) {
      PyObject* name = PyUnicode_InternFromString(f.name);
      if (name == nullptr) {
        return -1;
      }
      PyTuple_SET_ITEM(names.get(), i++, name);
    }
  }
  state.refs[s_names + kind] = names.release();
  return 0;
}

int add_named_tuple(PyObject* module, module_state& state, std::size_t where, const char* name, const char* doc,
                    PyStructSequence_Field* fields, int count) {
  PyStructSequence_Desc desc{name, doc, fields, count};
  state.refs[where] = reinterpret_cast<PyObject*>(PyStructSequence_NewType(&desc));
  return state[where] != nullptr ? add_to_module(module, name, state[where]) : -1;
}

template <class T>
int add_record(PyObject* module, module_state& state) {
  static auto fields = std::apply(
      [](const auto&... m) {
        return std::array<PyStructSequence_Field, sizeof...(m) + 1>{PyStructSequence_Field{m.name, nullptr}...,
                                                                    PyStructSequence_Field{nullptr, nullptr}};
      },
      record<T>::members);
  return add_named_tuple(module, state, s_records + index_of<T, records>::value, record<T>::name, nullptr,
                         fields.data(), static_cast<int>(fields.size()) - 1);
}

template <class... Ts>
int add_all_typed(PyObject* module, module_state& state, blfx::detail::type_list<Ts...>) {
  return ((add_typed<Ts>(module, state) == 0) && ...) ? 0 : -1;
}
template <class... Ts>
int add_all_records(PyObject* module, module_state& state, blfx::detail::type_list<Ts...>) {
  return ((add_record<Ts>(module, state) == 0) && ...) ? 0 : -1;
}

}  // namespace

int add_object_types(PyObject* module, module_state& state) {
  static PyStructSequence_Field comment_fields[] = {
      {"name", "the name (empty when malformed)"},
      {"value", "the value (empty when malformed)"},
      {"width", "2 or 4: the bytes per character in the file; 0 when malformed"},
      {"malformed", "the text is malformed: name_bytes holds it whole"},
      {"name_bytes", "the name as the file holds it"},
      {"value_bytes", "the value as the file holds it"},
      {nullptr, nullptr}};
  static PyStructSequence_Field tail_fields[] = {
      {"objects", "the tail region's objects (type 115)"},
      {"comment_attributes", "the file's comment attributes, by name"},
      {"index_decoded", "a seek index was found"},
      {"metadata_index_decoded", "the tail lists at least one metadata document"},
      {nullptr, nullptr}};
  if (add_object(module, state) < 0 || add_all_typed(module, state, typed_structs{}) < 0 ||
      add_all_records(module, state, records{}) < 0 ||
      add_named_tuple(module, state, s_comment_attribute, "blfx.CommentAttribute",
                      "One comment attribute of a file's closing tail.", comment_fields, 6) < 0) {
    return -1;
  }
  return add_named_tuple(module, state, s_tail_info, "blfx.TailInfo", "What a file's closing tail holds.", tail_fields,
                         4);
}

int typed_index(std::uint32_t type) noexcept { return type < type_numbers ? type_index[type] : -1; }

channel_answer channel_of_view(const blfx::object_view& view) {
  const int kind = typed_index(view.type());
  return kind < 0 ? channel_answer{channel_match::unknown} : kinds[static_cast<std::size_t>(kind)].channel(view);
}

PyObject* make_object(const module_state& state, const blfx::object_view& view) {
  const auto bytes = view.bytes();
  const int kind = typed_index(view.type());
  auto* type = reinterpret_cast<PyTypeObject*>(state[kind < 0 ? std::size_t{s_object}
                                                              : s_typed + static_cast<std::size_t>(kind)]);
  object_base* o = PyObject_NewVar(object_base, type, static_cast<Py_ssize_t>(bytes.size()));
  if (o == nullptr) {
    return nullptr;
  }
  std::byte* data = reinterpret_cast<std::byte*>(o) + type->tp_basicsize;
  std::memcpy(data, bytes.data(), bytes.size());
  o->data = data;
  ::new (static_cast<void*>(&o->header)) blfx::object_header(view.header());
  o->body_offset = static_cast<std::uint32_t>(bytes.size() - view.body().size());
  o->framing = view.anomalies();
  o->kind = static_cast<std::int16_t>(kind);
  o->is_decoded = false;
  return reinterpret_cast<PyObject*>(o);
}

PyObject* info_to_python(const module_state& state, const blfx::file_info& info) {
  return record_to_python(state, info);
}

}  // namespace blfx_py
