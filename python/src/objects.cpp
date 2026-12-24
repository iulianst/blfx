#include "objects.hpp"

#include "arguments.hpp"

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
    if constexpr (is_character<E>) {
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

// ---------------------------------------------------------------------------
// Making objects
// ---------------------------------------------------------------------------
// An object with room for `size` bytes, which the caller fills before
// describe_bytes(). Null with MemoryError set.
object_base* allocate(const module_state& state, int kind, std::size_t size) {
  auto* type = reinterpret_cast<PyTypeObject*>(state[kind < 0 ? std::size_t{s_object}
                                                              : s_typed + static_cast<std::size_t>(kind)]);
  if (size > static_cast<std::size_t>(PY_SSIZE_T_MAX - type->tp_basicsize)) {
    PyErr_NoMemory();
    return nullptr;
  }
  object_base* o = PyObject_NewVar(object_base, type, static_cast<Py_ssize_t>(size));
  if (o != nullptr) {
    o->data = reinterpret_cast<std::byte*>(o) + type->tp_basicsize;
    o->kind = static_cast<std::int16_t>(kind);
    o->is_decoded = false;
  }
  return o;
}

std::byte* room_of(object_base* o) noexcept { return const_cast<std::byte*>(o->data); }

// `view` shows the object's bytes, here or where they were copied from.
void describe_bytes(object_base* o, const blfx::object_view& view, blfx::object_flags framing) noexcept {
  ::new (static_cast<void*>(&o->header)) blfx::object_header(view.header());
  o->body_offset = static_cast<std::uint32_t>(view.bytes().size() - view.body().size());
  o->framing = framing;
}

// The arguments of a constructor or of replace(), by name.
struct given_arguments {
  ref type;
  ref timestamp;
  ref header;
  static constexpr std::size_t most = 64;
  std::array<ref, most> fields;  // by place in fields_of<T>
};

// Takes the references of all arguments before any is converted, since that
// may run Python code. `takes`: "CanMessage()" or "replace()", for the errors.
bool sort_arguments(const module_state& state, int kind, std::span<const field> fields, const char* takes,
                    PyObject* args, PyObject* kwargs, given_arguments& out) {
  if (PyTuple_GET_SIZE(args) != 0) {
    PyErr_Format(PyExc_TypeError, "%s takes keyword arguments only", takes);
    return false;
  }
  PyObject* names = kind < 0 ? nullptr : state[s_names + static_cast<std::size_t>(kind)];
  const auto place_for = [&](PyObject* key) -> ref* {
    for (const bool by_pointer : {true, false}) {
      const auto is = [&](PyObject* name) {
        return by_pointer ? key == name : PyUnicode_Compare(key, name) == 0;
      };
      if (is(state[s_key_timestamp_ns])) {
        return &out.timestamp;
      }
      if (kind < 0) {
        continue;
      }
      if (is(state[s_key_type])) {
        return &out.type;
      }
      if (is(state[s_key_header])) {
        return &out.header;
      }
      Py_ssize_t i = 0;
      for (std::size_t at = 0; at < fields.size(); ++at) {
        if (!fields[at].is_helper && is(PyTuple_GET_ITEM(names, i++))) {
          return &out.fields[at];
        }
      }
    }
    return nullptr;
  };
  PyObject* key = nullptr;
  PyObject* value = nullptr;
  for (Py_ssize_t at = 0; kwargs != nullptr && PyDict_Next(kwargs, &at, &key, &value) != 0;) {
    ref* place = PyUnicode_Check(key) ? place_for(key) : nullptr;
    if (place == nullptr) {
      PyErr_Format(PyExc_TypeError, kind < 0 ? "%s of a type without a class takes only timestamp_ns, not %R"
                                             : "%s has no argument %R",
                   takes, key);
      return false;
    }
    *place = ref(new_ref(value));
  }
  return true;
}

// The frame data in a fixed array, and the count of the bytes in use, which
// data that is given sets. So it sets a further count, that of the bytes on
// the bus, which may be more.
template <auto Data, auto Count, auto... More>
struct counts_of {
  static constexpr auto data = Data;
  static constexpr auto count = Count;
  static constexpr auto more = std::tuple{More...};
};
struct nested_dlc {};  // the dlc of the message descriptor inside the LIN event

template <class T>
struct counted : std::false_type {};
template <>
struct counted<blfx::can_message> : std::true_type, counts_of<&blfx::can_message::data, &blfx::can_message::dlc> {};
template <>
struct counted<blfx::can_message2> : std::true_type, counts_of<&blfx::can_message2::data, &blfx::can_message2::dlc> {};
template <>
struct counted<blfx::can_error_frame_ext>
    : std::true_type, counts_of<&blfx::can_error_frame_ext::data, &blfx::can_error_frame_ext::dlc> {};
template <>
struct counted<blfx::lin_message> : std::true_type, counts_of<&blfx::lin_message::data, &blfx::lin_message::dlc> {};
template <>
struct counted<blfx::lin_crc_error> : std::true_type, counts_of<&blfx::lin_crc_error::data, &blfx::lin_crc_error::dlc> {
};
template <>
struct counted<blfx::lin_message2> : std::true_type, counts_of<&blfx::lin_message2::data, nested_dlc{}> {};
template <>
struct counted<blfx::lin_crc_error2> : std::true_type, counts_of<&blfx::lin_crc_error2::data, nested_dlc{}> {};
template <>
struct counted<blfx::lin_receive_error2> : std::true_type, counts_of<&blfx::lin_receive_error2::data, nested_dlc{}> {};
template <>
struct counted<blfx::lin_short_or_slow_response>
    : std::true_type,
      counts_of<&blfx::lin_short_or_slow_response::resp_bytes, &blfx::lin_short_or_slow_response::number_or_resp_bytes> {
};
template <>
struct counted<blfx::lin_short_or_slow_response2>
    : std::true_type,
      counts_of<&blfx::lin_short_or_slow_response2::resp_bytes,
                &blfx::lin_short_or_slow_response2::number_or_resp_bytes> {};
template <>
struct counted<blfx::flexray_vfr_receive_msg>
    : std::true_type,
      counts_of<&blfx::flexray_vfr_receive_msg::data_bytes, &blfx::flexray_vfr_receive_msg::data_count,
                &blfx::flexray_vfr_receive_msg::byte_count> {};
template <>
struct counted<blfx::flexray_vfr_receive_msg_ex>
    : std::true_type,
      counts_of<&blfx::flexray_vfr_receive_msg_ex::data_bytes, &blfx::flexray_vfr_receive_msg_ex::data_count,
                &blfx::flexray_vfr_receive_msg_ex::byte_count> {};
template <>
struct counted<blfx::flexray_vfr_start_cycle>
    : std::true_type, counts_of<&blfx::flexray_vfr_start_cycle::data_bytes, &blfx::flexray_vfr_start_cycle::nm_size> {};
template <>
struct counted<blfx::most_reg> : std::true_type, counts_of<&blfx::most_reg::reg_data, &blfx::most_reg::reg_data_len> {};

template <class T>
inline constexpr bool is_fd64 = std::is_same_v<T, blfx::can_fd_message64> || std::is_same_v<T, blfx::can_fd_error_frame64>;
template <class T>
inline constexpr bool is_xl =
    std::is_same_v<T, blfx::can_xl_channel_frame> || std::is_same_v<T, blfx::can_xl_channel_error_frame>;
template <class T>
inline constexpr bool has_kinds = requires(T& s) { s.kind; };

// Whether two template arguments of any type are the same.
template <auto A, auto B>
inline constexpr bool is_same_value = [] {
  if constexpr (std::is_same_v<decltype(A), decltype(B)>) {
    return A == B;
  } else {
    return false;
  }
}();
// Whether Read is the counted data of T.
template <class T, auto Read>
consteval bool is_counted_data() {
  if constexpr (counted<T>::value) {
    return is_same_value<Read, counted<T>::data>;
  } else {
    return false;
  }
}

// The place of a data member in fields_of<T>.
template <class T, auto Wanted>
consteval std::size_t place_of() {
  return std::apply(
      [](const auto&... m) {
        std::size_t i = 0;
        const bool found = ((is_same_value<std::remove_cvref_t<decltype(m)>::read, Wanted> || (++i, false)) || ...);
        return found ? i : throw "no such member";
      },
      typed<T>::members);
}

// The channel lies in the event structure for such a struct. Null: no event.
template <class T>
std::uint16_t* nested_channel(T& s) {
  const auto in = [](auto& event) -> std::uint16_t* {
    return event ? &event_channel(*event) : nullptr;
  };
  if constexpr (requires { s.lin_bus_event; }) {
    return in(s.lin_bus_event);
  } else if constexpr (requires { s.lin_synch_field_event; }) {
    return in(s.lin_synch_field_event);
  } else if constexpr (requires { s.lin_msg_descr_event; }) {
    return in(s.lin_msg_descr_event);
  } else {
    return in(s.lin_timestamp_event);
  }
}

template <class T, auto Read>
bool put_member(const module_state& state, T& s, const char* name, PyObject* value, conversions& made,
                std::optional<std::size_t>& data_size) {
  const place at{name};
  if constexpr (!is_data_member<Read>) {
    std::uint16_t* const held = nested_channel(s);
    if (held == nullptr) {
      PyErr_SetString(PyExc_ValueError, "channel lies in the event structure, which the object does not hold");
      return false;
    }
    std::uint16_t& channel = *held;
    const std::uint16_t before = channel;
    if (!from_python(state, value, at, made, channel)) {
      return false;
    }
    if (made.nested_channel && channel != before) {  // the event comes first in the table
      PyErr_Format(PyExc_ValueError, "channel is given twice: %u, and %u in the event", unsigned{channel},
                   unsigned{before});
      return false;
    }
    return true;
  } else {
    using V = std::remove_cvref_t<decltype(s.*Read)>;
    if (!from_python(state, value, at, made, s.*Read)) {
      return false;
    }
    if (value == Py_None) {
      return true;
    }
    if constexpr (is_counted_data<T, Read>()) {
      data_size = made.byte_count;
    } else if constexpr (is_optional<V>::value) {
      if constexpr (array_traits<typename is_optional<V>::value_type>::value) {
        using A = array_traits<typename is_optional<V>::value_type>;
        // A text may be shorter: zeros end it.
        if constexpr (std::is_same_v<typename A::element, std::byte>) {
          if (made.byte_count != A::size) {
            PyErr_Format(PyExc_ValueError, "%s takes %zu bytes, not %zu", name, A::size, made.byte_count);
            return false;
          }
        }
      }
    }
    return true;
  }
}

bool refuse_count(const char* name, unsigned long long count, std::size_t size) {
  PyErr_Format(PyExc_ValueError, "%s=%llu does not fit data of %zu bytes", name, count, size);
  return false;
}

// The size of a CAN FD 64 or CAN XL struct's data.
template <class T>
std::size_t part_size([[maybe_unused]] const T& s) noexcept {
  if constexpr (is_fd64<T> || is_xl<T>) {
    return s.data ? s.data->size() : 0;
  } else {
    return 0;
  }
}

template <auto Count, class T>
void follow_size(T& s, const given_arguments& given, std::size_t size) {
  if (!given.fields[place_of<T, Count>()]) {
    s.*Count = static_cast<typename std::remove_cvref_t<decltype(s.*Count)>::value_type>(size);
  }
}

// The counts of a fixed array: set by the data unless they are given too.
// Data as long as the array goes with any count, as in an object that was read.
template <class T>
bool follow_data(T& s, const given_arguments& given, const conversions& made,
                 std::optional<std::size_t> data_size, std::size_t old_size) {
  if constexpr (counted<T>::value) {
    using C = counted<T>;
    if (!data_size) {
      return true;
    }
    const std::size_t size = *data_size;
    const bool whole = size == (s.*C::data)->size();
    if constexpr (std::is_same_v<std::remove_cvref_t<decltype(C::count)>, nested_dlc>) {
      if (!s.lin_timestamp_event) {
        return true;
      }
      std::uint8_t& dlc = s.lin_timestamp_event->lin_msg_descr_event.dlc;
      if (!made.nested_dlc) {
        dlc = static_cast<std::uint8_t>(size);
      }
      return whole || dlc == size || refuse_count("dlc", dlc, size);
    } else {
      follow_size<C::count>(s, given, size);
      if constexpr (std::tuple_size_v<std::remove_cvref_t<decltype(C::more)>> != 0) {
        follow_size<std::get<0>(C::more)>(s, given, size);
      }
      const auto& held = s.*C::count;
      return whole || !held || *held == size || refuse_count(fields_of<T>[place_of<T, C::count>()].name, *held, size);
    }
  } else if constexpr (is_fd64<T>) {
    static constexpr std::uint8_t lengths[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 20, 24, 32, 48, 64};
    const bool has_dlc = static_cast<bool>(given.fields[place_of<T, &T::dlc>()]);
    if (!given.fields[place_of<T, &T::data>()] && !has_dlc) {
      return true;
    }
    const std::size_t size = part_size(s);
    if (!has_dlc && size != old_size) {
      const auto* code = std::find(std::begin(lengths), std::end(lengths), size);
      if (code == std::end(lengths)) {
        PyErr_Format(PyExc_ValueError, "%zu bytes are no CAN FD data length: give dlc too", size);
        return false;
      }
      s.dlc = static_cast<std::uint8_t>(code - lengths);
    }
    return !s.dlc || size == 0 || (*s.dlc < std::size(lengths) && lengths[*s.dlc] >= size) ||
           refuse_count("dlc", *s.dlc, size);
  } else if constexpr (is_xl<T>) {
    if (part_size(s) != old_size && !given.fields[place_of<T, &T::dlc>()]) {
      PyErr_SetString(PyExc_TypeError, "data needs dlc too: what it counts depends on the frame's flags");
      return false;
    }
    return true;
  } else {
    return true;
  }
}

// A struct with every member there, 0 or empty unless the struct says
// otherwise. The extension block of the CAN FD 64 types, which the format
// leaves out as a whole, is left out.
template <class T>
T blank() {
  T s{};
  s.header.flags = 2;  // nanoseconds
  std::apply(
      [&](const auto&... m) {
        const auto one = [&](const auto& field) {
          constexpr auto read = std::remove_cvref_t<decltype(field)>::read;
          if constexpr (is_data_member<read>) {
            using V = std::remove_cvref_t<decltype(s.*read)>;
            if constexpr (is_optional<V>::value &&
                          !(is_fd64<T> && std::is_same_v<V, std::optional<blfx::can_fd_ext_frame_data>>)) {
              if (!(s.*read)) {
                (s.*read).emplace();
              }
            }
          }
        };
        (one(m), ...);
      },
      typed<T>::members);
  return s;
}

// Gives the header the time. Its unit stays when the time fits it.
bool set_time(blfx::object_header& header, std::uint64_t ns) {
  constexpr std::uint64_t ten_us = 10000;
  if ((header.flags & 1u) == 0) {
    header.timestamp = ns;
    return true;
  }
  if (ns % ten_us == 0) {
    header.timestamp = ns / ten_us;
    return true;
  }
  if (header.original_timestamp) {  // in the same unit
    if (*header.original_timestamp > std::numeric_limits<std::uint64_t>::max() / ten_us) {
      PyErr_SetString(PyExc_ValueError, "the object's original timestamp does not fit nanoseconds");
      return false;
    }
    *header.original_timestamp *= ten_us;
  }
  header.flags = (header.flags & ~3u) | 2u;
  header.timestamp = ns;
  return true;
}

bool to_time(PyObject* value, std::uint64_t& out) {
  unsigned long long ns = 0;
  const bool ok = to_unsigned(value, place{"timestamp_ns"}, std::numeric_limits<std::int64_t>::max(), ns);
  out = ns;
  return ok;
}

bool differs(const char* name, PyObject* is, PyObject* wanted) {
  const ref a(is);
  const ref b(wanted);
  if (a && b) {
    PyErr_Format(PyExc_ValueError, "%s would be %.80R in the object, not %.80R", name, a.get(), b.get());
  }
  return false;
}

// Whether the header's fields of the mask are as wanted; a ValueError if not.
bool same_header(const module_state& state, const blfx::object_header& is, const blfx::object_header& wanted,
                 std::uint32_t mask) {
  return std::apply(
      [&](const auto&... m) {
        std::uint32_t at = 0;
        const auto one = [&](const auto& field) {
          constexpr auto read = std::remove_cvref_t<decltype(field)>::read;
          const bool is_given = ((mask >> at++) & 1u) != 0;
          if constexpr (is_data_member<read>) {
            if (is_given && !same(is.*read, wanted.*read)) {
              return differs((std::string("header.") + field.name).c_str(), to_python(state, is.*read),
                             to_python(state, wanted.*read));
            }
          }
          return true;
        };
        return (one(m) && ...);
      },
      record<blfx::object_header>::members);
}

// Puts the arguments into the struct.
template <class T>
bool fill(const module_state& state, T& s, const given_arguments& given, conversions& made) {
  if (given.type) {
    unsigned long long type = 0;
    if (!to_unsigned(given.type.get(), place{"type"}, std::numeric_limits<std::uint32_t>::max(), type)) {
      return false;
    }
    if (!blfx::detail::accepts_type<T>(static_cast<std::uint32_t>(type))) {
      PyErr_Format(PyExc_ValueError, "%s objects have no type %llu", typed<T>::name, type);
      return false;
    }
    if constexpr (has_kinds<T>) {
      s.kind = static_cast<blfx::object_type>(type);
    }
  }
  if (given.header && !from_python(state, given.header.get(), place{"header"}, made, s.header)) {
    return false;
  }
  std::optional<std::size_t> data_size;
  const std::size_t old_size = part_size(s);
  const bool ok = std::apply(
      [&](const auto&... m) {
        std::size_t at = 0;
        const auto one = [&](const auto& field) {
          PyObject* value = given.fields[at++].get();
          if constexpr (std::remove_cvref_t<decltype(field)>::is_helper) {
            return true;
          } else {
            return value == nullptr ||
                   put_member<T, std::remove_cvref_t<decltype(field)>::read>(state, s, field.name, value, made,
                                                                             data_size);
          }
        };
        return (one(m) && ...);
      },
      typed<T>::members);
  if (!ok || !follow_data(s, given, made, data_size, old_size)) {
    return false;
  }
  if (!given.timestamp) {
    return true;
  }
  const blfx::object_header asked = s.header;
  std::uint64_t ns = 0;
  return to_time(given.timestamp.get(), ns) && set_time(s.header, ns) &&
         same_header(state, s.header, asked, made.header_fields);
}

template <class T>
PyObject* refuse(const blfx::error& e) {
  PyErr_Format(PyExc_ValueError, "%s: %s", typed<T>::name, e.message.c_str());
  return nullptr;
}

template <class T>
std::optional<std::vector<std::byte>> bytes_of_struct(const T& s, const blfx::encode_options& options) {
  const auto size = s.encoded_size(options);
  if (!size) {
    return std::nullopt;
  }
  std::vector<std::byte> out(static_cast<std::size_t>(size.value()));
  return s.encode_to(out, options) ? std::optional(std::move(out)) : std::nullopt;
}

// What replace() started from: every member not given stays as it was.
struct original {
  const blfx::encode_options& options;
  bool padding_may_change;  // CAN FD 64 data or its block was given: what follows is laid out anew
};

// Whether the encoder writes the same bytes whatever the integer member is: it
// computes the member itself.
template <class T, auto Read>
bool is_computed(T s, const blfx::encode_options& options) {
  const auto before = bytes_of_struct(s, options);
  *(s.*Read) = static_cast<typename std::remove_cvref_t<decltype(s.*Read)>::value_type>(*(s.*Read) ^ 1u);
  return before && before == bytes_of_struct(s, options);
}

// Reads the bytes of `o` back. Every member given must be in them as it is in
// `wanted`, or it is a ValueError; when `from` is set so must every other,
// but for the lengths the encoder computes.
template <class T>
bool holds(const module_state& state, object_base* o, const T& wanted, const given_arguments& given,
           std::uint32_t header_fields, const original* from) {
  const auto view = blfx::object_view::from_bytes(bytes_held(o));
  if (!view) {
    refuse<T>(view.error());
    return false;
  }
  describe_bytes(o, view.value(), view.value().anomalies());
  std::optional<blfx::error> error;
  const T* held = decode_in_place<T>(o, error);
  if (held == nullptr) {
    refuse<T>(*error);
    return false;
  }
  const std::uint64_t unit = (wanted.header.flags & 1u) != 0 ? 10000 : 1;
  if (given.timestamp && o->header.timestamp_ns() != wanted.header.timestamp * unit) {
    PyErr_SetString(PyExc_ValueError, "the object would not hold this timestamp_ns");
    return false;
  }
  if (!same_header(state, held->header, wanted.header, header_fields)) {
    return false;
  }
  return std::apply(
      [&](const auto&... m) {
        std::size_t at = 0;
        const auto one = [&](const auto& field) {
          using M = std::remove_cvref_t<decltype(field)>;
          const bool is_given = static_cast<bool>(given.fields[at++]);
          if constexpr (!M::is_helper) {
            if (!is_given && from == nullptr) {
              return true;
            }
            const auto& now = std::invoke(M::read, *held);
            const auto& then = std::invoke(M::read, wanted);
            if (same(now, then)) {
              return true;
            }
            using V = std::remove_cvref_t<decltype(now)>;
            if constexpr (is_data_member<M::read> && is_optional<V>::value) {
              if constexpr (std::is_integral_v<typename is_optional<V>::value_type>) {
                if (!is_given && now && then && is_computed<T, M::read>(wanted, from->options)) {
                  return true;
                }
              }
            }
            if constexpr (is_fd64<T>) {
              if (!is_given && from->padding_may_change &&
                  (std::strcmp(field.name, "trailing") == 0 || std::strcmp(field.name, "data_gap") == 0)) {
                return true;
              }
            }
            return differs(field.name, to_python(state, now), to_python(state, then));
          } else {
            return true;
          }
        };
        return (one(m) && ...);
      },
      typed<T>::members);
}

template <class T>
inline constexpr int kind_number = static_cast<int>(index_of<T, typed_structs>::value);

// The object of the struct.
template <class T>
PyObject* encoded(const module_state& state, const T& s, const blfx::encode_options& options,
                  const given_arguments& given, std::uint32_t header_fields, const original* from) {
  struct room {
    const module_state& state;
    ref object;
  } made{state, ref()};
  const auto request = [](void* context, std::uint64_t size) -> blfx::result<std::span<std::byte>> {
    room& r = *static_cast<room*>(context);
    object_base* o = allocate(r.state, kind_number<T>, static_cast<std::size_t>(size));
    if (o == nullptr) {
      return blfx::detail::error_result<std::span<std::byte>>(blfx::error{blfx::errc::invalid_state, 0, 0, 0, false, {}});
    }
    r.object = ref(reinterpret_cast<PyObject*>(o));
    return std::span<std::byte>(room_of(o), static_cast<std::size_t>(size));
  };
  const auto done = s.encode_with(options, blfx::output_provider(&made, request));
  if (!done) {
    return PyErr_Occurred() != nullptr ? nullptr : refuse<T>(done.error());
  }
  return holds(state, as_object(made.object.get()), s, given, header_fields, from) ? made.object.release() : nullptr;
}

template <class T>
PyObject* typed_new(PyTypeObject* type, PyObject* args, PyObject* kwargs) noexcept {
  return guarded([&]() -> PyObject* {
    const auto* state = static_cast<const module_state*>(PyType_GetModuleState(type));
    given_arguments given;
    if (state == nullptr ||
        !sort_arguments(*state, kind_number<T>, fields_of<T>, typed<T>::name, args, kwargs, given)) {
      return nullptr;
    }
    if (has_kinds<T> && !given.type) {
      std::string types;
      for (std::uint32_t n = 0; n < type_numbers; ++n) {
        if (blfx::detail::accepts_type<T>(n)) {
          types.append(types.empty() ? "" : ", ").append(std::to_string(n));
        }
      }
      PyErr_Format(PyExc_TypeError, "%s needs type, one of %s", typed<T>::name, types.c_str());
      return nullptr;
    }
    T s = blank<T>();
    conversions made;
    return fill(*state, s, given, made) ? encoded(*state, s, {}, given, made.header_fields, nullptr) : nullptr;
  });
}

// Whether the object can be given a time, with these flags; a ValueError if not.
bool takes_time(const object_base* o, std::uint32_t flags) {
  if (bytes_held(o).size() < 32 || o->header.header_version < 1 || o->header.header_version > 3) {
    PyErr_SetString(PyExc_ValueError, "the object holds no timestamp");
    return false;
  }
  // The unit is that of the original timestamp too, and the header's version
  // says whether there is one.
  if (((flags ^ o->header.flags) & 1u) != 0 &&
      (o->framing & blfx::object_flags::header_mismatch) != blfx::object_flags::none) {
    PyErr_SetString(PyExc_ValueError, "the object's header is not of its type's version: its time stays a multiple of "
                                      "10000 ns");
    return false;
  }
  return true;
}

template <class T>
PyObject* replaced(const module_state& state, PyObject* self, const given_arguments& given) {
  std::optional<blfx::error> error;
  const T* old = decode_in_place<T>(as_object(self), error);
  if (old == nullptr) {
    return raise_error(state, *error, false);
  }
  const auto bytes = bytes_held(as_object(self));
  // The options that give the object's own bytes back, if any do.
  blfx::encode_options options;
  std::optional<std::vector<std::byte>> again;
  bool is_whole = false;  // the struct holds all that the bytes do
  for (const int width : {2, 4}) {
    for (const auto form : {blfx::fd64_form::full, blfx::fd64_form::compact}) {
      if (is_whole) {
        break;
      }
      auto tried = bytes_of_struct(*old, blfx::encode_options{width, form});
      is_whole = tried && std::ranges::equal(*tried, bytes);
      // Else those of the first that work, or of a text's own width.
      if (is_whole || (tried && (!again || (again->size() != bytes.size() && tried->size() == bytes.size())))) {
        options = {width, form};
        again = std::move(tried);
      }
    }
  }
  T s = *old;  // its spans show self's bytes
  original from{options, false};
  if constexpr (is_fd64<T>) {
    const auto is_padding = [](std::span<const std::byte> rest) {
      return std::ranges::all_of(rest, [](std::byte b) { return b == std::byte{0}; });
    };
    if ((given.fields[place_of<T, &T::data>()] || given.fields[place_of<T, &T::ext_frame_data>()]) &&
        !given.fields[place_of<T, &T::data_gap>()] &&
        !given.fields[place_of<T, &T::trailing>()] && is_padding(s.trailing) &&
        (!s.data_gap || is_padding(*s.data_gap))) {
      s.trailing = {};
      if (s.data_gap) {
        s.data_gap = std::span<const std::byte>();
      }
      from.padding_may_change = true;
    }
  }
  conversions made;
  if (!fill(state, s, given, made) || (given.timestamp && !takes_time(as_object(self), s.header.flags))) {
    return nullptr;
  }
  if (is_whole) {
    return encoded(state, s, options, given, made.header_fields, &from);
  }
  // The bytes hold something that no member shows. A change that leaves all
  // others in place is made in them.
  const auto changed = bytes_of_struct(s, options);
  bool fits = again && changed && changed->size() == again->size();
  object_base* copy = fits ? allocate(state, kind_number<T>, bytes.size()) : nullptr;
  if (fits && copy == nullptr) {
    return nullptr;
  }
  ref object(reinterpret_cast<PyObject*>(copy));
  if (fits) {
    std::byte* out = room_of(copy);
    std::memcpy(out, bytes.data(), bytes.size());
    for (std::size_t i = 0; i < changed->size() && fits; ++i) {
      if ((*changed)[i] != (*again)[i]) {
        fits = i < bytes.size() && bytes[i] == (*again)[i];
        if (fits) {
          out[i] = (*changed)[i];
        }
      }
    }
  }
  if (!fits) {
    PyErr_SetString(PyExc_ValueError,
                    "the object holds bytes that no member shows, and this change would lose them");
    return nullptr;
  }
  return holds(state, copy, s, given, made.header_fields, &from) ? object.release() : nullptr;
}

// What the code that does not know the struct at compile time needs of it.
struct kind_info {
  const char* name;
  std::span<const field> fields;
  blfx::object_flags (*flags)(object_base*);
  channel_answer (*channel)(const blfx::object_view&);
  PyObject* (*replaced)(const module_state&, PyObject*, const given_arguments&);
};
template <class... Ts>
constexpr auto make_kinds(blfx::detail::type_list<Ts...>) {
  return std::array<kind_info, sizeof...(Ts)>{
      kind_info{typed<Ts>::name, fields_of<Ts>, &all_flags<Ts>, &channel_in<Ts>,
                &replaced<Ts>}...};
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
PyObject* object_new(PyTypeObject*, PyObject*, PyObject*) noexcept {
  PyErr_SetString(PyExc_TypeError, "make an object with its class, as in blfx.CanMessage(id=1), or from its bytes "
                                   "with blfx.Object.from_bytes()");
  return nullptr;
}

PyObject* object_from_bytes(PyObject* cls, PyObject* data) noexcept {
  return guarded([&]() -> PyObject* {
    auto* type = reinterpret_cast<PyTypeObject*>(cls);
    const auto* state = static_cast<const module_state*>(PyType_GetModuleState(type));
    conversions made;
    std::span<const std::byte> bytes;
    if (state == nullptr || !to_bytes(data, place{"data"}, made, bytes)) {
      return nullptr;
    }
    const auto view = blfx::object_view::from_bytes(bytes);
    if (!view) {
      PyErr_SetString(PyExc_ValueError, view.error().message.c_str());
      return nullptr;
    }
    ref object(make_object(*state, view.value(), view.value().anomalies()));
    if (object && PyObject_TypeCheck(object.get(), type) == 0) {
      PyErr_Format(PyExc_ValueError, "the bytes are an object of type %lu, not a %s",
                   static_cast<unsigned long>(view.value().type()), type->tp_name);
      return nullptr;
    }
    return object.release();
  });
}

// A copy with another time in the header, and nothing else changed.
PyObject* with_time(const module_state& state, PyObject* self, PyObject* time) {
  std::uint64_t ns = 0;
  if (!to_time(time, ns)) {
    return nullptr;
  }
  const object_base* o = as_object(self);
  const auto bytes = bytes_held(o);
  if (!takes_time(o, o->header.flags)) {
    return nullptr;
  }
  blfx::object_header header = o->header;
  if (!set_time(header, ns)) {
    return nullptr;
  }
  if (!takes_time(o, header.flags)) {
    return nullptr;
  }
  object_base* copy = allocate(state, o->kind, bytes.size());
  if (copy == nullptr) {
    return nullptr;
  }
  ref object(reinterpret_cast<PyObject*>(copy));
  const std::span<std::byte> room(room_of(copy), bytes.size());
  std::memcpy(room.data(), bytes.data(), bytes.size());
  bool ok = blfx::store_le<std::uint32_t>(room, 16, header.flags) &&
            blfx::store_le<std::uint64_t>(room, 24, header.timestamp);
  if (header.original_timestamp) {
    ok = blfx::store_le<std::uint64_t>(room, 32, *header.original_timestamp) && ok;
  }
  const auto view = blfx::object_view::from_bytes(room);
  if (!ok || !view) {
    PyErr_SetString(PyExc_SystemError, "blfx: the copy is no object");
    return nullptr;
  }
  describe_bytes(copy, view.value(), o->framing);
  return object.release();
}

PyObject* object_replace(PyObject* self, PyObject* args, PyObject* kwargs) noexcept {
  return guarded([&]() -> PyObject* {
    const module_state* state = state_of(self);
    if (state == nullptr) {
      return nullptr;
    }
    const object_base* o = as_object(self);
    const kind_info* kind = kind_of(o);
    const Py_ssize_t count = kwargs != nullptr ? PyDict_GET_SIZE(kwargs) : 0;
    given_arguments given;
    if (!sort_arguments(*state, o->kind, kind != nullptr ? kind->fields : std::span<const field>{}, "replace()", args,
                        kwargs, given)) {
      return nullptr;
    }
    if (count == 0) {
      return new_ref(self);
    }
    return count == 1 && given.timestamp ? with_time(*state, self, given.timestamp.get())
                                         : kind->replaced(*state, self, given);
  });
}

template <class F>
PyCFunction as_method(F* f) noexcept {
  return reinterpret_cast<PyCFunction>(reinterpret_cast<void (*)()>(f));
}

PyMethodDef object_methods[] = {
    {"to_dict", object_to_dict, METH_NOARGS,
     "to_dict()\n--\n\nThe object as a dict: type, timestamp_ns, anomalies, then every member (body for a type "
     "without a class of its own)."},
    {"replace", as_method(object_replace), METH_VARARGS | METH_KEYWORDS,
     "replace(**members)\n--\n\nA copy with these members changed, as the class takes them; every other byte that "
     "is not computed from them stays. Any object with a timestamp takes timestamp_ns."},
    {"from_bytes", object_from_bytes, METH_O | METH_CLASS,
     "from_bytes(data, /)\n--\n\nThe object these bytes are, of the class of its type: what bytes(obj) gives."},
    {nullptr, nullptr, 0, nullptr}};

// ---------------------------------------------------------------------------
// The classes
// ---------------------------------------------------------------------------
int add_to_module(PyObject* module, const char* full_name, PyObject* object) {
  return PyObject_SetAttrString(module, std::strrchr(full_name, '.') + 1, object);
}

int add_object(PyObject* module, module_state& state) {
  static const char doc[] =
      "An object of a BLF file, holding its own copy of its bytes. A type blfx has a layout for has the "
      "subclass of its name, which also makes new ones; any other is an Object, made by from_bytes().";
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
  // The first line is what help() and inspect.signature() show.
  std::string doc = std::strrchr(typed<T>::name, '.') + 1;
  doc += has_kinds<T> ? "(*, type, timestamp_ns=0, header=..." : "(*, timestamp_ns=0, header=...";
  for (const field& f : fields_of<T>) {
    if (!f.is_helper) {
      doc.append(", ").append(f.name).append("=...");
    }
  }
  doc += ")\n--\n\nAn object of type " + std::to_string(static_cast<std::uint32_t>(T::type)) + " (";
  doc += blfx::name(T::type);
  doc += "). A member the object is too short to hold is None. In a new object, members not given are 0 or empty, "
         "and the lengths and counts of its data follow the data.";
  PyType_Slot slots[] = {{Py_tp_doc, doc.data()},
                         {Py_tp_new, reinterpret_cast<void*>(typed_new<T>)},
                         {Py_tp_getset, getset.data()},
                         {0, nullptr}};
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

PyObject* make_object(const module_state& state, const blfx::object_view& view, blfx::object_flags framing) {
  const auto bytes = view.bytes();
  object_base* o = allocate(state, typed_index(view.type()), bytes.size());
  if (o == nullptr) {
    return nullptr;
  }
  std::memcpy(room_of(o), bytes.data(), bytes.size());
  describe_bytes(o, view, framing);
  return reinterpret_cast<PyObject*>(o);
}

held_object held_by(PyObject* object) noexcept {
  const object_base* o = as_object(object);
  return {bytes_held(o), o->header.object_type_raw, o->framing};
}

std::size_t size_in_memory(PyObject* object) noexcept {
  return static_cast<std::size_t>(Py_TYPE(object)->tp_basicsize + Py_SIZE(object));
}

PyObject* info_to_python(const module_state& state, const blfx::file_info& info) {
  return record_to_python(state, info);
}

}  // namespace blfx_py
