// Objects read from a file: the class Object, one subclass per typed struct.
#ifndef BLFX_PYTHON_OBJECTS_HPP
#define BLFX_PYTHON_OBJECTS_HPP

#include "support.hpp"

namespace blfx_py {

// Creates Object, its subclasses and the named tuple types in the module.
int add_object_types(PyObject* module, module_state& state);

// A Python object owning a copy of the viewed one. The view is not used
// after the call; null with MemoryError set.
PyObject* make_object(const module_state& state, const blfx::object_view& view);

// Whether the object of the view is on one of the channels: no only when
// blfx knows that it is not.
enum class channel_match { no, yes, unknown };
struct channel_answer {
  channel_match kind;       // no: the type has no channel; yes: `channel` is it
  std::uint32_t channel = 0;
};
channel_answer channel_of_view(const blfx::object_view& view);

// The place of the class in typed_structs for a type number, or -1.
int typed_index(std::uint32_t type) noexcept;

PyObject* info_to_python(const module_state& state, const blfx::file_info& info);

}  // namespace blfx_py

#endif
