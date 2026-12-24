// Python values as C++ ones, for calls that take them. Every conversion ends
// before the C++ value is used: __index__ and a buffer's exporter may run any
// Python code.
#ifndef BLFX_PYTHON_ARGUMENTS_HPP
#define BLFX_PYTHON_ARGUMENTS_HPP

#include "support.hpp"

#include <algorithm>
#include <bit>
#include <cstring>
#include <filesystem>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

namespace blfx_py {

// The path as the operating system takes it; false with an exception set
// (ValueError for an embedded null).
bool to_path(PyObject* value, std::filesystem::path& out);

// What an error calls the value: "header.flags".
struct place {
  const char* name;
  const place* up = nullptr;
};
std::string name_of(const place& at);

// What the converted values of one call point into, and what was seen.
struct conversions {
  std::vector<ref> kept;
  std::size_t byte_count = 0;       // the size of the last bytes converted
  std::uint32_t header_fields = 0;  // the fields of an object_header that were given, a bit each
  bool nested_dlc = false;          // the dlc inside a LIN event was given
  bool nested_channel = false;      // the channel inside one was
};

// An int in the range, or false with an exception set: TypeError (a bool is
// no int here) or OverflowError.
bool to_unsigned(PyObject* value, const place& at, unsigned long long most, unsigned long long& out);
bool to_signed(PyObject* value, const place& at, long long least, long long most, long long& out);
bool to_double(PyObject* value, const place& at, double& out);
bool to_bool(PyObject* value, const place& at, bool& out);
// The bytes of a buffer as they are now. They live as long as `made`.
bool to_bytes(PyObject* value, const place& at, conversions& made, std::span<const std::byte>& out);
bool to_wide_text(PyObject* value, const place& at, conversions& made, blfx::wide_text& out);
// `value`, a tuple or a list, as a tuple of exactly `count` items; null with an
// exception set.
ref to_items(PyObject* value, const place& at, std::size_t count);

template <class T>
struct array_traits : std::false_type {};
template <class E, std::size_t N>
struct array_traits<std::array<E, N>> : std::true_type {
  using element = E;
  static constexpr std::size_t size = N;
};
template <class T>
struct is_optional : std::false_type {};
template <class T>
struct is_optional<std::optional<T>> : std::true_type {
  using value_type = T;
};
template <class E>
inline constexpr bool is_character = std::is_same_v<E, std::byte> || std::is_same_v<E, char>;

template <class T>
bool record_from_python(const module_state& state, PyObject* value, const place& at, conversions& made, T& out);

template <class V>
bool from_python(const module_state& state, PyObject* value, const place& at, conversions& made, V& out) {
  if constexpr (is_optional<V>::value) {
    if (value == Py_None) {
      out.reset();
      return true;
    }
    if (!out) {
      out.emplace();
    }
    return from_python(state, value, at, made, *out);
  } else if constexpr (std::is_same_v<V, bool>) {
    return to_bool(value, at, out);
  } else if constexpr (std::is_same_v<V, double>) {
    return to_double(value, at, out);
  } else if constexpr (std::is_integral_v<V> && std::is_signed_v<V>) {
    long long number = 0;
    const bool ok = to_signed(value, at, std::numeric_limits<V>::min(), std::numeric_limits<V>::max(), number);
    out = static_cast<V>(number);
    return ok;
  } else if constexpr (std::is_integral_v<V>) {
    unsigned long long number = 0;
    const bool ok = to_unsigned(value, at, std::numeric_limits<V>::max(), number);
    out = static_cast<V>(number);
    return ok;
  } else if constexpr (std::is_same_v<V, std::span<const std::byte>>) {
    return to_bytes(value, at, made, out);
  } else if constexpr (std::is_same_v<V, blfx::wide_text>) {
    return to_wide_text(value, at, made, out);
  } else if constexpr (array_traits<V>::value) {
    using E = typename array_traits<V>::element;
    constexpr std::size_t size = array_traits<V>::size;
    if constexpr (is_character<E>) {
      // Shorter bytes are padded with zeros. A text may be shorter; who else
      // may is put_member's rule, and nothing in a nested struct.
      std::span<const std::byte> bytes;
      if (!to_bytes(value, at, made, bytes)) {
        return false;
      }
      if (bytes.size() > size || (bytes.size() < size && std::is_same_v<E, std::byte> && at.up != nullptr)) {
        PyErr_Format(PyExc_ValueError, "%s holds %zu bytes, not %zu", name_of(at).c_str(), size, bytes.size());
        return false;
      }
      out = V{};
      if (!bytes.empty()) {
        std::memcpy(out.data(), bytes.data(), bytes.size());
      }
      return true;
    } else {
      const ref items = to_items(value, at, size);
      for (std::size_t i = 0; items && i < size; ++i) {
        if (!from_python(state, PyTuple_GET_ITEM(items.get(), static_cast<Py_ssize_t>(i)), at, made, out[i])) {
          return false;
        }
      }
      return static_cast<bool>(items);
    }
  } else {
    return record_from_python(state, value, at, made, out);
  }
}

template <auto Read>
inline constexpr bool is_data_member = std::is_member_object_pointer_v<decltype(Read)>;

// A dict replaces the fields it names; a tuple gives all of them.
template <class T>
bool record_from_python(const module_state& state, PyObject* value, const place& at, conversions& made, T& out) {
  constexpr std::size_t count = std::tuple_size_v<std::remove_cvref_t<decltype(record<T>::members)>>;
  std::array<ref, count> given;
  if (PyDict_Check(value)) {
    Py_ssize_t left = PyDict_GET_SIZE(value);
    std::apply(
        [&](const auto&... m) {
          std::size_t i = 0;
          const auto look = [&](const char* name) {
            const ref key(PyErr_Occurred() == nullptr ? PyUnicode_FromString(name) : nullptr);
            PyObject* item = key ? PyDict_GetItemWithError(value, key.get()) : nullptr;
            if (item != nullptr) {
              given[i] = ref(new_ref(item));
              --left;
            }
            ++i;
          };
          (look(m.name), ...);
        },
        record<T>::members);
    if (PyErr_Occurred() != nullptr) {
      return false;
    }
    if (left != 0) {
      PyErr_Format(PyExc_TypeError, "%s: the dict has a key that is no field of %s", name_of(at).c_str(),
                   record<T>::name);
      return false;
    }
  } else {
    const ref items = to_items(value, at, count);
    if (!items) {
      return false;
    }
    for (std::size_t i = 0; i < count; ++i) {
      given[i] = ref(new_ref(PyTuple_GET_ITEM(items.get(), static_cast<Py_ssize_t>(i))));
    }
  }
  return std::apply(
      [&](const auto&... m) {
        std::size_t i = 0;
        const auto put = [&](const auto& field) {
          constexpr auto read = std::remove_cvref_t<decltype(field)>::read;
          PyObject* item = given[i++].get();
          if (item == nullptr) {
            return true;
          }
          const place here{field.name, &at};
          if constexpr (std::is_same_v<T, blfx::object_header>) {
            made.header_fields |= std::uint32_t{1} << (i - 1);
          }
          if constexpr (std::is_same_v<T, blfx::lin_message_descriptor>) {
            made.nested_dlc = made.nested_dlc || std::strcmp(field.name, "dlc") == 0;
          }
          if constexpr (std::is_same_v<T, blfx::lin_bus_event>) {
            made.nested_channel = made.nested_channel || std::strcmp(field.name, "channel") == 0;
          }
          if constexpr (is_data_member<read>) {
            return from_python(state, item, here, made, out.*read);
          } else {
            // Computed from the others, which come first: only its own value
            // can be given.
            auto wanted = read(out);
            if (!from_python(state, item, here, made, wanted)) {
              return false;
            }
            if (wanted != read(out)) {
              PyErr_Format(PyExc_ValueError, "%s is computed from the other fields and does not fit them",
                           name_of(here).c_str());
              return false;
            }
            return true;
          }
        };
        return (put(m) && ...);
      },
      record<T>::members);
}

// Whether two members hold the same value, bit by bit.
template <class V>
bool same(const V& a, const V& b) {
  if constexpr (is_optional<V>::value) {
    return a.has_value() == b.has_value() && (!a || same(*a, *b));
  } else if constexpr (std::is_same_v<V, double>) {
    return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
  } else if constexpr (std::is_integral_v<V>) {
    return a == b;
  } else if constexpr (std::is_same_v<V, std::span<const std::byte>>) {
    return std::ranges::equal(a, b);
  } else if constexpr (std::is_same_v<V, blfx::wide_text>) {
    return a.width() == b.width() ? std::ranges::equal(a.bytes(), b.bytes()) : a.to_utf8() == b.to_utf8();
  } else if constexpr (array_traits<V>::value) {
    return a == b;
  } else {
    return std::apply(
        [&](const auto&... m) {
          const auto one = [&](const auto& field) {
            constexpr auto read = std::remove_cvref_t<decltype(field)>::read;
            if constexpr (is_data_member<read>) {
              return same(a.*read, b.*read);
            } else {
              return true;
            }
          };
          return (one(m) && ...);
        },
        record<V>::members);
  }
}

}  // namespace blfx_py

#endif
