// Columns: one value per row in one block of memory, handed out through the
// buffer protocol. The classes Column and BlobColumn, and what fills them.
#ifndef BLFX_PYTHON_COLUMNS_HPP
#define BLFX_PYTHON_COLUMNS_HPP

#include "support.hpp"

#include <cstddef>
#include <cstring>
#include <limits>
#include <optional>
#include <type_traits>
#include <vector>

namespace blfx_py {

// C++ memory from Python's allocator: tracemalloc sees it, and so does a
// test that lets allocations fail. Used and freed with the GIL held.
template <class T>
struct py_allocator {
  using value_type = T;
  py_allocator() noexcept = default;
  template <class U>
  py_allocator(const py_allocator<U>&) noexcept {}
  T* allocate(std::size_t n) {
    static_assert(alignof(T) <= 8);
    void* p = n <= static_cast<std::size_t>(PY_SSIZE_T_MAX) / sizeof(T) ? PyMem_Malloc(n * sizeof(T)) : nullptr;
    if (p == nullptr) {
      throw std::bad_alloc();
    }
    return static_cast<T*>(p);
  }
  void deallocate(T* p, std::size_t) noexcept { PyMem_Free(p); }
  friend bool operator==(const py_allocator&, const py_allocator&) noexcept { return true; }
};
template <class T>
using py_vector = std::vector<T, py_allocator<T>>;

// A block of `count` things of `size` bytes, not initialised; never null.
class memory {
public:
  memory() noexcept = default;
  memory(std::size_t count, std::size_t size) {
    if (size != 0 && count > (static_cast<std::size_t>(PY_SSIZE_T_MAX) - 1) / size) {
      throw std::bad_alloc();
    }
    p_ = py_allocator<std::byte>().allocate(count * size + 1);
  }
  memory(memory&& other) noexcept : p_(std::exchange(other.p_, nullptr)) {}
  memory& operator=(memory&& other) noexcept {
    std::swap(p_, other.p_);
    return *this;
  }
  ~memory() { PyMem_Free(p_); }
  std::byte* get() const noexcept { return p_; }
  explicit operator bool() const noexcept { return p_ != nullptr; }

private:
  std::byte* p_ = nullptr;
};

// What to_list() makes of a row.
enum class row_form : unsigned char {
  number,
  tuple,    // of numbers
  bytes,
  offsets,  // the plain numbers, one more than there are rows
};

// The content of a Column. Its bytes never change once a Column holds it.
struct column_data {
  const char* name;  // for errors and repr(); lives as long as the module
  char format;       // of the struct module, native
  row_form form;
  std::size_t item_size;
  std::size_t width;   // the numbers of a row
  std::size_t rows;    // the entries of `valid`
  std::size_t absent = 0;
  memory data = {};
  memory valid = {};  // a 0 or 1 per row; none while every row has a value

  // The numbers of the first dimension.
  std::size_t length() const noexcept { return rows + (form == row_form::offsets ? 1 : 0); }
  void mark_absent(std::size_t row) {
    if (!valid) {
      valid = memory(rows, 1);
      std::memset(valid.get(), 1, rows);
    }
    valid.get()[row] = std::byte{0};
    ++absent;
  }
};

template <class E>
constexpr char format_of() {
  if constexpr (std::is_same_v<E, double>) {
    return 'd';
  } else if constexpr (std::is_same_v<E, std::byte> || std::is_same_v<E, char>) {
    return 'B';
  } else {
    static_assert(std::is_integral_v<E> && !std::is_same_v<E, bool>);
    constexpr const char* codes = std::is_signed_v<E> ? "b h   i       q" : "B H   I       Q";
    return codes[(sizeof(E) - 1) * 2];
  }
}

// The Column of the content.
ref make_column(const module_state& state, column_data&& content);
// The BlobColumn of the bytes of the rows end to end, and where each starts.
// `is_text`: the bytes are UTF-8 and to_list() gives str.
ref make_blob_column(const module_state& state, const char* name, bool is_text, column_data&& blob,
                     column_data&& offsets);

// A Column of `rows` rows of `Width` numbers of type E. read(row, out) writes
// a row's numbers and returns true, or returns false for a row without a value.
template <class E, std::size_t Width = 1, class Read>
ref build_column(const module_state& state, const char* name, row_form form, std::size_t rows, Read&& read) {
  column_data c{name, format_of<E>(), form, sizeof(E), Width, rows};
  c.data = memory(rows, sizeof(E) * Width);
  std::byte* out = c.data.get();
  for (std::size_t row = 0; row < rows; ++row, out += sizeof(E) * Width) {
    if (!read(row, out)) {
      std::memset(out, 0, sizeof(E) * Width);
      c.mark_absent(row);
    }
  }
  return make_column(state, std::move(c));
}

// A BlobColumn. read(row) returns an optional span or string of the row's
// bytes; it is called twice and gives the same both times.
template <class Read>
ref build_blob(const module_state& state, const char* name, bool is_text, std::size_t rows, Read&& read) {
  column_data offsets{name, 'Q', row_form::offsets, 8, 1, rows};
  offsets.data = memory(offsets.length(), 8);
  std::uint64_t end = 0;
  std::memcpy(offsets.data.get(), &end, 8);
  for (std::size_t row = 0; row < rows; ++row) {
    if (const auto bytes = read(row)) {
      end += bytes->size();
    } else {
      offsets.mark_absent(row);
    }
    std::memcpy(offsets.data.get() + (row + 1) * 8, &end, 8);
  }
  if (end > static_cast<std::uint64_t>(PY_SSIZE_T_MAX)) {
    throw std::bad_alloc();
  }
  column_data blob{name, 'B', row_form::number, 1, 1, static_cast<std::size_t>(end)};
  blob.data = memory(blob.rows, 1);
  std::byte* out = blob.data.get();
  for (std::size_t row = 0; row < rows; ++row) {
    const auto bytes = read(row);
    if (bytes && bytes->size() != 0) {
      std::memcpy(out, bytes->data(), bytes->size());
      out += bytes->size();
    }
  }
  return make_blob_column(state, name, is_text, std::move(blob), std::move(offsets));
}

int add_column_types(PyObject* module, module_state& state);

}  // namespace blfx_py

#endif
