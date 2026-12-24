#include "batch.hpp"

#include "facts.hpp"
#include "objects.hpp"

#include <algorithm>
#include <functional>
#include <list>
#include <string>

namespace blfx_py {
namespace {

// ---------------------------------------------------------------------------
// Rows
// ---------------------------------------------------------------------------
// The decoded structs of a table, seen without their type.
struct row_source {
  const std::byte* items;
  std::size_t stride;
  std::size_t count;
  const std::byte* failed;
};

struct column_desc;
using build_function = ref (*)(const module_state&, const row_source&, const column_desc&);

// Where a column's value lies in the struct of its row.
struct column_desc {
  const char* name;  // never freed
  build_function build;
  std::size_t offset;  // in the row's struct
  // The struct an optional nested one at `offset` holds, or null; `inner` is
  // then the value's place in that. Null when the value is not nested.
  const std::byte* (*enter)(const std::byte*);
  std::size_t inner;
  bool of_header;  // also there when the typed decode failed

  // The value's place for a row, or null when it is absent.
  const std::byte* at(const row_source& rows, std::size_t row) const noexcept {
    if (!of_header && rows.failed[row] != std::byte{0}) {
      return nullptr;
    }
    const std::byte* p = rows.items + row * rows.stride + offset;
    if (enter != nullptr) {
      p = enter(p);
      return p != nullptr ? p + inner : nullptr;
    }
    return p;
  }
};

template <class S>
const std::byte* enter_optional(const std::byte* p) {
  const auto& nested = *reinterpret_cast<const std::optional<S>*>(p);
  return nested ? reinterpret_cast<const std::byte*>(&*nested) : nullptr;
}

template <class V>
struct value_type {
  using type = V;
  static const V* get(const V& v) noexcept { return &v; }
};
template <class V>
struct value_type<std::optional<V>> {
  using type = V;
  static const V* get(const std::optional<V>& v) noexcept { return v ? &*v : nullptr; }
};

template <class T>
struct number_array : std::false_type {};
template <class E, std::size_t N>
struct number_array<std::array<E, N>> : std::true_type {
  using element = E;
  static constexpr std::size_t width = N;
};

// The column of a value of type M: a number, an array, bytes or a text, or
// an optional one. get(row) returns a pointer to it, or null.
template <class M, class Get>
ref column_of(const module_state& state, const char* name, std::size_t rows, Get&& get) {
  using V = typename value_type<M>::type;
  const auto value = [&](std::size_t row) -> const V* {
    const M* m = get(row);
    return m != nullptr ? value_type<M>::get(*m) : nullptr;
  };
  if constexpr (std::is_same_v<V, blfx::wide_text>) {
    return build_blob(state, name, true, rows, [&](std::size_t row) {
      const V* v = value(row);
      return v != nullptr ? std::optional(v->to_utf8()) : std::nullopt;
    });
  } else if constexpr (std::is_same_v<V, std::span<const std::byte>>) {
    return build_blob(state, name, false, rows, [&](std::size_t row) {
      const V* v = value(row);
      return v != nullptr ? std::optional(*v) : std::nullopt;
    });
  } else {
    const auto copy = [&](std::size_t row, std::byte* out) {
      const V* v = value(row);
      if (v != nullptr) {
        std::memcpy(out, v, sizeof(V));
      }
      return v != nullptr;
    };
    if constexpr (number_array<V>::value) {
      using E = typename number_array<V>::element;
      static_assert(sizeof(V) == sizeof(E) * number_array<V>::width);
      return build_column<E, number_array<V>::width>(state, name, sizeof(E) == 1 ? row_form::bytes : row_form::tuple,
                                                     rows, copy);
    } else {
      return build_column<V>(state, name, row_form::number, rows, copy);
    }
  }
}

// The column of a member of type M.
template <class M>
ref build_member(const module_state& state, const row_source& rows, const column_desc& d) {
  return column_of<M>(state, d.name, rows.count,
                      [&](std::size_t row) { return reinterpret_cast<const M*>(d.at(rows, row)); });
}

// The column of what the function Read makes of the struct S.
template <class S, auto Read>
ref build_computed(const module_state& state, const row_source& rows, const column_desc& d) {
  using M = std::remove_cvref_t<std::invoke_result_t<decltype(Read), const S&>>;
  M value;
  return column_of<M>(state, d.name, rows.count, [&](std::size_t row) -> const M* {
    const auto* s = reinterpret_cast<const S*>(d.at(rows, row));
    if (s == nullptr) {
      return nullptr;
    }
    value = Read(*s);
    return &value;
  });
}

// ---------------------------------------------------------------------------
// The columns of each struct
// ---------------------------------------------------------------------------
template <class V>
concept has_record = requires { record<V>::members; };

// The columns of a struct and the text their names point into.
struct column_list {
  std::vector<column_desc> columns;
  std::list<std::string> names;
};

// Adds the columns of the members of S, which lies at `base`, their names
// after `prefix`.
template <class S, class Members>
void describe(column_list& out, const std::string& prefix, const column_desc& base, const Members& members) {
  static const S sample{};
  const auto one = [&](const auto& m) {
    using entry = std::remove_cvref_t<decltype(m)>;
    if constexpr (!entry::is_helper) {
      column_desc d = base;
      const auto add = [&] {
        out.names.push_back(prefix + m.name);
        d.name = out.names.back().c_str();
        out.columns.push_back(d);
      };
      if constexpr (std::is_member_object_pointer_v<std::remove_const_t<decltype(entry::read)>>) {
        using M = std::remove_cvref_t<decltype(sample.*entry::read)>;
        using V = typename value_type<M>::type;
        const auto place = static_cast<std::size_t>(reinterpret_cast<const std::byte*>(&(sample.*entry::read)) -
                                                    reinterpret_cast<const std::byte*>(&sample));
        (d.enter != nullptr ? d.inner : d.offset) += place;
        if constexpr (has_record<V>) {
          if constexpr (!std::is_same_v<M, V>) {
            // No optional struct lies inside another.
            if (d.enter != nullptr) {
              throw std::runtime_error("blfx: an optional struct inside another");
            }
            d.enter = &enter_optional<V>;
          }
          describe<V>(out, prefix + m.name + '.', d, record<V>::members);
        } else {
          d.build = &build_member<M>;
          add();
        }
      } else {
        d.build = &build_computed<S, entry::read>;
        add();
      }
    }
  };
  std::apply([&](const auto&... m) { (one(m), ...); }, members);
}

// The columns of T by name: the header's fields, then its members.
template <class T>
const std::vector<column_desc>& columns_of() {
  static const column_list all = [] {
    column_list out;
    static const T sample{};
    column_desc base{nullptr, nullptr, 0, nullptr, 0, true};
    base.offset = static_cast<std::size_t>(reinterpret_cast<const std::byte*>(&sample.header) -
                                           reinterpret_cast<const std::byte*>(&sample));
    describe<blfx::object_header>(out, "header.", base, record<blfx::object_header>::members);
    describe<T>(out, "", column_desc{nullptr, nullptr, 0, nullptr, 0, false}, typed<T>::members);
    return out;
  }();
  return all.columns;
}

// What every table has, and what frames have in common.
enum fact : std::size_t {
  f_index,
  f_type,
  f_timestamp_ns,
  f_anomalies,
  f_channel,
  f_id,
  f_flags,
  f_length,
  f_payload,
  fact_count
};

template <class T, auto Read>
ref build_fact(const module_state& state, const char* name, const row_source& rows) {
  return build_computed<T, Read>(state, rows, column_desc{name, nullptr, 0, nullptr, 0, false});
}

using fact_function = ref (*)(const module_state&, const char*, const row_source&);
template <class T>
constexpr std::array<fact_function, fact_count> make_facts() {
  std::array<fact_function, fact_count> out{};
  if constexpr (has_channel<T>) {
    out[f_channel] = &build_fact<T, [](const T& s) { return channel_of(s); }>;
  }
  if constexpr (has_id<T>) {
    out[f_id] = &build_fact<T, [](const T& s) { return id_of(s); }>;
  }
  if constexpr (has_flags<T>) {
    out[f_flags] = &build_fact<T, [](const T& s) { return flags_of(s); }>;
  }
  if constexpr (has_payload<T>) {
    out[f_length] = &build_fact<T, [](const T& s) {
      const auto payload = payload_of(s);
      return payload ? std::optional(static_cast<std::uint32_t>(payload->size())) : std::nullopt;
    }>;
    out[f_payload] = &build_fact<T, [](const T& s) { return payload_of(s); }>;
  }
  return out;
}

// Decodes the rows of T's kind.
template <class T>
void decode_rows(batch_data& batch, std::size_t kind) {
  static_assert(std::is_trivially_destructible_v<T> && alignof(T) <= 8);
  batch_data::decoded_rows out;
  const std::size_t count = batch.rows_of(kind);
  out.items = memory(count, sizeof(T));
  out.failed = memory(count, 1);
  out.framing = memory(count, sizeof(blfx::object_flags));
  std::size_t row = 0;
  for (const batch_data::entry& e : batch.entries()) {
    if (e.kind != static_cast<std::int16_t>(kind)) {
      continue;
    }
    std::byte* place = out.items.get() + row * sizeof(T);
    std::memcpy(out.framing.get() + row * sizeof e.framing, &e.framing, sizeof e.framing);
    out.failed.get()[row] = std::byte{0};
    ++row;
    const auto view = blfx::object_view::from_bytes(batch.bytes_of(e));
    if (view) {
      auto decoded = blfx::decode<T>(view.value());
      if (decoded) {
        T* whole = ::new (static_cast<void*>(place)) T(std::move(decoded).value());
        // The header as the object has it, as Object.header is: a typed decode reads it by its type's version.
        whole->header = view.value().header();
        continue;
      }
    }
    T* damaged = ::new (static_cast<void*>(place)) T{};
    damaged->header = view ? view.value().header() : blfx::object_header{};
    damaged->anomalies = view ? blfx::detail::opaque_fallback(view.value()).anomalies()
                              : blfx::object_flags::typed_decode_failed;
    out.failed.get()[row - 1] = std::byte{1};
    ++out.failures;
  }
  batch.decoded[kind] = std::move(out);
}

struct table_kind {
  const char* name;  // of the class, without the module
  std::size_t struct_size;
  void (*decode)(batch_data&, std::size_t);
  const std::vector<column_desc>& (*columns)();
  std::array<fact_function, fact_count> facts;
  blfx::object_flags (*anomalies)(const std::byte*);
  const blfx::object_header& (*header)(const std::byte*);
};
template <class... Ts>
constexpr auto make_table_kinds(blfx::detail::type_list<Ts...>) {
  return std::array<table_kind, sizeof...(Ts)>{table_kind{
      typed<Ts>::name + sizeof("blfx.") - 1, sizeof(Ts), &decode_rows<Ts>, &columns_of<Ts>, make_facts<Ts>(),
      [](const std::byte* p) { return reinterpret_cast<const Ts*>(p)->anomalies; },
      [](const std::byte* p) -> const blfx::object_header& { return reinterpret_cast<const Ts*>(p)->header; }}...};
}
constexpr auto table_kinds = make_table_kinds(typed_structs{});

// ---------------------------------------------------------------------------
// Table
// ---------------------------------------------------------------------------
struct table_object {
  PyObject_HEAD
  std::shared_ptr<batch_data> batch;
  std::size_t kind;
  // The columns made so far: the facts, then the named ones.
  py_vector<ref> made;
  ref names;
};
table_object* as_table(PyObject* self) noexcept { return reinterpret_cast<table_object*>(self); }

ref make_table(const module_state& state, const std::shared_ptr<batch_data>& batch, std::size_t kind) {
  py_vector<ref> made(fact_count + table_kinds[kind].columns().size());
  auto* o = PyObject_New(table_object, reinterpret_cast<PyTypeObject*>(state[s_table]));
  if (o != nullptr) {
    ::new (static_cast<void*>(&o->batch)) std::shared_ptr<batch_data>(batch);
    ::new (static_cast<void*>(&o->made)) py_vector<ref>(std::move(made));
    ::new (static_cast<void*>(&o->names)) ref();
    o->kind = kind;
  }
  return ref(reinterpret_cast<PyObject*>(o));
}

void table_dealloc(PyObject* self) noexcept {
  PyTypeObject* type = Py_TYPE(self);
  std::destroy_at(&as_table(self)->batch);
  std::destroy_at(&as_table(self)->made);
  std::destroy_at(&as_table(self)->names);
  type->tp_free(self);
  Py_DECREF(type);
}

// The rows' structs, decoded the first time.
row_source rows_of(table_object* o) {
  const table_kind& kind = table_kinds[o->kind];
  batch_data::decoded_rows& rows = o->batch->decoded[o->kind];
  if (!rows.items) {
    kind.decode(*o->batch, o->kind);
  }
  return {rows.items.get(), kind.struct_size, o->batch->rows_of(o->kind), rows.failed.get()};
}

// The column with the place `where` in table_object::made, made by build()
// the first time.
template <class F>
PyObject* column_at(table_object* o, std::size_t where, F&& build) {
  if (!o->made[where]) {
    ref column = build();
    if (!column) {
      return nullptr;
    }
    o->made[where] = std::move(column);
  }
  return new_ref(o->made[where].get());
}

ref build_own_fact(const module_state& state, table_object* o, fact which) {
  const batch_data& batch = *o->batch;
  const table_kind& kind = table_kinds[o->kind];
  const std::size_t count = batch.rows_of(o->kind);
  if (which == f_index || which == f_type) {
    // Neither needs the decoded structs.
    std::size_t next = 0;
    const auto next_entry = [&] {
      while (batch.entries()[next].kind != static_cast<std::int16_t>(o->kind)) {
        ++next;
      }
      return next++;
    };
    if (which == f_index) {
      return build_column<std::uint64_t>(state, "index", row_form::number, count, [&](std::size_t, std::byte* out) {
        const std::uint64_t ordinal = next_entry();
        std::memcpy(out, &ordinal, sizeof ordinal);
        return true;
      });
    }
    return build_column<std::uint32_t>(state, "type", row_form::number, count, [&](std::size_t, std::byte* out) {
      std::memcpy(out, batch.bytes_of(batch.entries()[next_entry()]).data() + 12, 4);
      return true;
    });
  }
  const row_source rows = rows_of(o);
  const auto struct_of = [&](std::size_t row) { return rows.items + row * rows.stride; };
  if (which == f_timestamp_ns) {
    return build_column<std::uint64_t>(state, "timestamp_ns", row_form::number, count,
                                       [&](std::size_t row, std::byte* out) {
                                         const auto ns = kind.header(struct_of(row)).timestamp_ns();
                                         if (ns) {
                                           std::memcpy(out, &*ns, sizeof *ns);
                                         }
                                         return ns.has_value();
                                       });
  }
  return build_column<std::uint32_t>(
      state, "anomalies", row_form::number, count, [&](std::size_t row, std::byte* out) {
        blfx::object_flags framing;
        std::memcpy(&framing, batch.decoded[o->kind].framing.get() + row * sizeof framing, sizeof framing);
        const auto all = static_cast<std::uint32_t>(framing | kind.anomalies(struct_of(row)));
        std::memcpy(out, &all, sizeof all);
        return true;
      });
}

constexpr const char* fact_names[fact_count] = {"index", "type",  "timestamp_ns", "anomalies", "channel",
                                                "id",    "flags", "length",       "payload"};

// The closure is the fact.
PyObject* table_fact(PyObject* self, void* closure) noexcept {
  return guarded([&]() -> PyObject* {
    const module_state* state = state_of(self);
    if (state == nullptr) {
      return nullptr;
    }
    table_object* o = as_table(self);
    const auto which = static_cast<fact>(static_cast<const char* const*>(closure) - fact_names);
    if (which <= f_anomalies) {
      return column_at(o, which, [&] { return build_own_fact(*state, o, which); });
    }
    const fact_function build = table_kinds[o->kind].facts[which];
    if (build == nullptr) {
      Py_RETURN_NONE;
    }
    return column_at(o, which, [&] { return build(*state, fact_names[which], rows_of(o)); });
  });
}

// The place of the name among the table's columns, or -1. No exception.
Py_ssize_t find_column(const table_object* o, PyObject* key) {
  if (PyUnicode_Check(key)) {
    const auto& all = table_kinds[o->kind].columns();
    for (std::size_t i = 0; i < all.size(); ++i) {
      if (PyUnicode_CompareWithASCIIString(key, all[i].name) == 0) {
        return static_cast<Py_ssize_t>(i);
      }
    }
  }
  return -1;
}

PyObject* table_getitem(PyObject* self, PyObject* key) noexcept {
  return guarded([&]() -> PyObject* {
    const module_state* state = state_of(self);
    if (state == nullptr) {
      return nullptr;
    }
    table_object* o = as_table(self);
    const Py_ssize_t i = find_column(o, key);
    if (i < 0) {
      PyErr_SetObject(PyExc_KeyError, key);
      return nullptr;
    }
    const auto place = static_cast<std::size_t>(i);
    const column_desc& d = table_kinds[o->kind].columns()[place];
    return column_at(o, fact_count + place, [&] { return d.build(*state, rows_of(o), d); });
  });
}

int table_contains(PyObject* self, PyObject* key) noexcept {
  const ref found(guarded([&]() -> PyObject* { return PyBool_FromLong(find_column(as_table(self), key) >= 0 ? 1 : 0); }));
  return found ? found.get() == Py_True : -1;
}

Py_ssize_t table_length(PyObject* self) noexcept {
  return static_cast<Py_ssize_t>(as_table(self)->batch->rows_of(as_table(self)->kind));
}

PyObject* table_name(PyObject* self, void*) noexcept {
  return PyUnicode_FromString(table_kinds[as_table(self)->kind].name);
}

PyObject* table_names(PyObject* self, void*) noexcept {
  return guarded([&]() -> PyObject* {
    table_object* o = as_table(self);
    if (!o->names) {
      const auto& all = table_kinds[o->kind].columns();
      ref names(PyTuple_New(static_cast<Py_ssize_t>(all.size())));
      for (std::size_t i = 0; names && i < all.size(); ++i) {
        PyObject* name = PyUnicode_InternFromString(all[i].name);
        if (name == nullptr) {
          return nullptr;
        }
        PyTuple_SET_ITEM(names.get(), static_cast<Py_ssize_t>(i), name);
      }
      if (!names) {
        return nullptr;
      }
      o->names = std::move(names);
    }
    return new_ref(o->names.get());
  });
}

PyObject* table_failed(PyObject* self, void*) noexcept {
  return guarded([&]() -> PyObject* {
    table_object* o = as_table(self);
    rows_of(o);
    return PyLong_FromSize_t(o->batch->decoded[o->kind].failures);
  });
}

PyObject* table_repr(PyObject* self) noexcept {
  return PyUnicode_FromFormat("<blfx.Table %s, %zd rows>", table_kinds[as_table(self)->kind].name, table_length(self));
}

// ---------------------------------------------------------------------------
// Batch
// ---------------------------------------------------------------------------
struct batch_object {
  PyObject_HEAD
  std::shared_ptr<batch_data> data;
  std::array<ref, typed_count> tables;  // made so far
  ref others;                           // a tuple, once made
  ref others_index;                     // a Column, once made
};
batch_object* as_batch(PyObject* self) noexcept { return reinterpret_cast<batch_object*>(self); }

void batch_dealloc(PyObject* self) noexcept {
  PyTypeObject* type = Py_TYPE(self);
  std::destroy_at(&as_batch(self)->data);
  std::destroy_at(&as_batch(self)->tables);
  std::destroy_at(&as_batch(self)->others);
  std::destroy_at(&as_batch(self)->others_index);
  type->tp_free(self);
  Py_DECREF(type);
}

// The place of the class in typed_structs, or -1.
int kind_of_class(const module_state& state, PyObject* key) noexcept {
  for (std::size_t kind = 0; kind < typed_count; ++kind) {
    if (state[s_typed + kind] == key) {
      return static_cast<int>(kind);
    }
  }
  return -1;
}

// A new reference to the kind's Table.
PyObject* table_at(const module_state& state, batch_object* o, std::size_t kind) {
  if (!o->tables[kind]) {
    ref table = make_table(state, o->data, kind);
    if (!table) {
      return nullptr;
    }
    o->tables[kind] = std::move(table);
  }
  return new_ref(o->tables[kind].get());
}

PyObject* batch_getitem(PyObject* self, PyObject* key) noexcept {
  return guarded([&]() -> PyObject* {
    const module_state* state = state_of(self);
    if (state == nullptr) {
      return nullptr;
    }
    const int kind = kind_of_class(*state, key);
    if (kind < 0) {
      PyErr_Format(PyExc_TypeError, "a Batch is indexed by a class of object, like blfx.CanMessage2, not %R", key);
      return nullptr;
    }
    if (as_batch(self)->data->excluded[static_cast<std::size_t>(kind)]) {
      PyErr_Format(PyExc_KeyError, "the Reader's types leave out %s", table_kinds[static_cast<std::size_t>(kind)].name);
      return nullptr;
    }
    return table_at(*state, as_batch(self), static_cast<std::size_t>(kind));
  });
}

int batch_contains(PyObject* self, PyObject* key) noexcept {
  const module_state* state = state_of(self);
  if (state == nullptr) {
    return -1;
  }
  const int kind = kind_of_class(*state, key);
  return kind >= 0 && as_batch(self)->data->rows_of(static_cast<std::size_t>(kind)) != 0 ? 1 : 0;
}

Py_ssize_t batch_length(PyObject* self) noexcept {
  Py_ssize_t tables = 0;
  for (std::size_t kind = 0; kind < typed_count; ++kind) {
    tables += as_batch(self)->data->rows_of(kind) != 0 ? 1 : 0;
  }
  return tables;
}

// A Batch has an object, if only among the others, so it is never false.
int batch_bool(PyObject*) noexcept { return 1; }

PyObject* batch_iter(PyObject* self) noexcept {
  return guarded([&]() -> PyObject* {
    const module_state* state = state_of(self);
    const ref tables(state != nullptr ? PyTuple_New(batch_length(self)) : nullptr);
    if (!tables) {
      return nullptr;
    }
    Py_ssize_t i = 0;
    for (std::size_t kind = 0; kind < typed_count; ++kind) {
      if (as_batch(self)->data->rows_of(kind) != 0) {
        PyObject* table = table_at(*state, as_batch(self), kind);
        if (table == nullptr) {
          return nullptr;
        }
        PyTuple_SET_ITEM(tables.get(), i++, table);
      }
    }
    return PyObject_GetIter(tables.get());
  });
}

PyObject* batch_rows(PyObject* self, void*) noexcept { return PyLong_FromSize_t(as_batch(self)->data->size()); }

PyObject* batch_others(PyObject* self, void*) noexcept {
  return guarded([&]() -> PyObject* {
    const module_state* state = state_of(self);
    if (state == nullptr) {
      return nullptr;
    }
    batch_object* o = as_batch(self);
    if (!o->others) {
      const batch_data& data = *o->data;
      ref others(PyTuple_New(static_cast<Py_ssize_t>(data.others())));
      Py_ssize_t i = 0;
      for (const batch_data::entry& e : data.entries()) {
        if (!others) {
          return nullptr;
        }
        if (e.kind >= 0) {
          continue;
        }
        const auto view = blfx::object_view::from_bytes(data.bytes_of(e));
        PyObject* object = view ? make_object(*state, view.value(), e.framing) : raise_error(*state, view.error(), false);
        if (object == nullptr) {
          return nullptr;
        }
        PyTuple_SET_ITEM(others.get(), i++, object);
      }
      if (!others) {
        return nullptr;
      }
      o->others = std::move(others);
    }
    return new_ref(o->others.get());
  });
}

PyObject* batch_others_index(PyObject* self, void*) noexcept {
  return guarded([&]() -> PyObject* {
    const module_state* state = state_of(self);
    if (state == nullptr) {
      return nullptr;
    }
    batch_object* o = as_batch(self);
    if (!o->others_index) {
      const auto& entries = o->data->entries();
      std::uint64_t next = 0;
      ref made = build_column<std::uint64_t>(*state, "others_index", row_form::number, o->data->others(),
                                             [&](std::size_t, std::byte* out) {
                                               while (entries[next].kind >= 0) {
                                                 ++next;
                                               }
                                               std::memcpy(out, &next, sizeof next);
                                               ++next;
                                               return true;
                                             });
      if (!made) {
        return nullptr;
      }
      o->others_index = std::move(made);
    }
    return new_ref(o->others_index.get());
  });
}

PyObject* batch_repr(PyObject* self) noexcept {
  return PyUnicode_FromFormat("<blfx.Batch, %zu objects, %zd tables, %zu others>", as_batch(self)->data->size(),
                              batch_length(self), as_batch(self)->data->others());
}

void* fact_closure(fact which) noexcept { return const_cast<const char**>(&fact_names[which]); }

const char table_doc[] =
    "The objects of one class in a Batch, a row each. table[name] is the Column (or BlobColumn) of the member of that\n"
    "name; names lists them: header.<field>, then the members, a nested struct's with a dot. The attributes index,\n"
    "type, timestamp_ns and anomalies are columns every Table has; channel, id, flags, length and payload are the same\n"
    "facts under the same name for every type, None for a type without one. payload is also None where the format does\n"
    "not tell which of the type's bytes are a whole frame's data; its members have them.\n"
    "A Table keeps the bytes of its Batch; a column does not.";
const char batch_doc[] =
    "Objects read together. batch[cls] is the Table of a class, with no rows when the batch holds none of it, or a\n"
    "KeyError when the Reader's types leave the class out; iterating gives the tables that have rows.";

}  // namespace

void batch_data::append(std::span<const std::byte> bytes, std::uint32_t type, blfx::object_flags framing) {
  const int kind = typed_index(type);
  entries_.push_back(entry{bytes_.size(), static_cast<std::uint32_t>(bytes.size()), framing,
                           static_cast<std::int16_t>(kind)});
  try {
    bytes_.insert(bytes_.end(), bytes.begin(), bytes.end());
  } catch (...) {
    entries_.pop_back();
    throw;
  }
  cost_ += bytes.size() + sizeof(entry);
  if (kind < 0) {
    ++others_;
  } else {
    ++rows_[static_cast<std::size_t>(kind)];
    cost_ += table_kinds[static_cast<std::size_t>(kind)].struct_size;
  }
}

void batch_data::reserve(std::size_t objects, std::size_t bytes) noexcept {
  try {
    entries_.reserve(objects);
    bytes_.reserve(bytes);
  } catch (const std::exception&) {
    // append() takes it in smaller steps.
  }
}

ref make_batch(const module_state& state) {
  auto data = std::allocate_shared<batch_data>(py_allocator<batch_data>());
  auto* o = PyObject_New(batch_object, reinterpret_cast<PyTypeObject*>(state[s_batch]));
  if (o != nullptr) {
    ::new (static_cast<void*>(&o->data)) std::shared_ptr<batch_data>(std::move(data));
    ::new (static_cast<void*>(&o->tables)) std::array<ref, typed_count>();
    ::new (static_cast<void*>(&o->others)) ref();
    ::new (static_cast<void*>(&o->others_index)) ref();
  }
  return ref(reinterpret_cast<PyObject*>(o));
}

batch_data& batch_of(PyObject* batch) noexcept { return *as_batch(batch)->data; }

int add_batch_types(PyObject* module, module_state& state) {
  static PyGetSetDef table_getset[] = {
      {"name", table_name, nullptr, "The name of the objects' class.", nullptr},
      {"names", table_names, nullptr, "The names of the columns table[name] gives, a tuple.", nullptr},
      {"failed", table_failed, nullptr,
       "How many rows did not decode: their members have no value and their anomalies hold TYPED_DECODE_FAILED.",
       nullptr},
      {"index", table_fact, nullptr, "The place of each row's object in the Batch, from 0.", fact_closure(f_index)},
      {"type", table_fact, nullptr, "The type number.", fact_closure(f_type)},
      {"timestamp_ns", table_fact, nullptr, "The timestamp in nanoseconds.", fact_closure(f_timestamp_ns)},
      {"anomalies", table_fact, nullptr, "What blfx noticed about the object: the bits of ObjectFlags.",
       fact_closure(f_anomalies)},
      {"channel", table_fact, nullptr, "The channel.", fact_closure(f_channel)},
      {"id", table_fact, nullptr, "The frame's identifier, as the file holds it.", fact_closure(f_id)},
      {"flags", table_fact, nullptr, "The frame's flag word; the type says what its bits mean.", fact_closure(f_flags)},
      {"length", table_fact, nullptr, "The number of bytes payload has.", fact_closure(f_length)},
      {"payload", table_fact, nullptr,
       "The frame's data bytes the object holds, a BlobColumn. 0 bytes for a remote frame of CAN type 1 or 86.",
       fact_closure(f_payload)},
      {nullptr, nullptr, nullptr, nullptr, nullptr}};
  static PyGetSetDef batch_getset[] = {
      {"rows", batch_rows, nullptr, "The number of objects, those of others included.", nullptr},
      {"others", batch_others, nullptr, "The objects of types without a class, a tuple of Object.", nullptr},
      {"others_index", batch_others_index, nullptr, "The place in the Batch of each of others, a Column.", nullptr},
      {nullptr, nullptr, nullptr, nullptr, nullptr}};
  PyType_Slot table_slots[] = {{Py_tp_doc, const_cast<char*>(table_doc)},
                               {Py_tp_new, reinterpret_cast<void*>(not_made_directly)},
                               {Py_tp_dealloc, reinterpret_cast<void*>(table_dealloc)},
                               {Py_tp_repr, reinterpret_cast<void*>(table_repr)},
                               {Py_tp_getset, table_getset},
                               {Py_mp_length, reinterpret_cast<void*>(table_length)},
                               {Py_mp_subscript, reinterpret_cast<void*>(table_getitem)},
                               {Py_sq_contains, reinterpret_cast<void*>(table_contains)},
                               {0, nullptr}};
  PyType_Slot batch_slots[] = {{Py_tp_doc, const_cast<char*>(batch_doc)},
                               {Py_tp_new, reinterpret_cast<void*>(not_made_directly)},
                               {Py_tp_dealloc, reinterpret_cast<void*>(batch_dealloc)},
                               {Py_tp_repr, reinterpret_cast<void*>(batch_repr)},
                               {Py_tp_iter, reinterpret_cast<void*>(batch_iter)},
                               {Py_tp_getset, batch_getset},
                               {Py_nb_bool, reinterpret_cast<void*>(batch_bool)},
                               {Py_mp_length, reinterpret_cast<void*>(batch_length)},
                               {Py_mp_subscript, reinterpret_cast<void*>(batch_getitem)},
                               {Py_sq_contains, reinterpret_cast<void*>(batch_contains)},
                               {0, nullptr}};
  return add_final_type(module, state, s_table, "blfx.Table", sizeof(table_object), table_slots) == 0
             ? add_final_type(module, state, s_batch, "blfx.Batch", sizeof(batch_object), batch_slots)
             : -1;
}

}  // namespace blfx_py
