// Batches: the bytes of many objects in one block, and the classes Batch and
// Table that make columns of them.
#ifndef BLFX_PYTHON_BATCH_HPP
#define BLFX_PYTHON_BATCH_HPP

#include "columns.hpp"

#include <array>
#include <bitset>
#include <memory>
#include <span>

namespace blfx_py {

// The objects of a Batch: a copy of each one's bytes, in the order read. Once
// a Batch is handed out nothing changes them; the typed structs are decoded
// from them when a column first needs them.
class batch_data {
public:
  struct entry {
    std::size_t offset;
    std::uint32_t size;
    blfx::object_flags framing;  // what the reader noticed
    std::int16_t kind;           // the place in typed_structs, -1 for none
  };
  // The typed structs of one kind, one per row.
  struct decoded_rows {
    memory items;   // null until decoded
    memory failed;  // 1 for a row whose decode failed: a default struct with the header and anomalies
    memory framing; // object_flags by row
    std::size_t failures = 0;
  };

  // Adds a copy of an object. std::bad_alloc leaves the batch as it was.
  void append(std::span<const std::byte> bytes, std::uint32_t type, blfx::object_flags framing);
  // Room for about so much more, if there is memory for it.
  void reserve(std::size_t objects, std::size_t bytes) noexcept;

  std::size_t size() const noexcept { return entries_.size(); }
  std::size_t byte_count() const noexcept { return bytes_.size(); }
  // What the objects take in memory, each one's struct once decoded included.
  std::size_t cost() const noexcept { return cost_; }
  std::size_t rows_of(std::size_t kind) const noexcept { return rows_[kind]; }
  std::size_t others() const noexcept { return others_; }
  const py_vector<entry>& entries() const noexcept { return entries_; }
  std::span<const std::byte> bytes_of(const entry& e) const noexcept { return {bytes_.data() + e.offset, e.size}; }

  // Kinds the Reader's `types` leaves out: no batch can have rows of them.
  std::bitset<typed_count> excluded;
  std::array<decoded_rows, typed_count> decoded;

private:
  py_vector<std::byte> bytes_;
  py_vector<entry> entries_;
  std::array<std::size_t, typed_count> rows_{};
  std::size_t others_ = 0;
  std::size_t cost_ = 0;
};

// An empty Batch, to be filled through batch_of() before Python sees it.
ref make_batch(const module_state& state);
batch_data& batch_of(PyObject* batch) noexcept;

int add_batch_types(PyObject* module, module_state& state);

}  // namespace blfx_py

#endif
