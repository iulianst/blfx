// Options for reading a BLF file.
//
// The two caps bound every allocation blfx sizes from a file: no object
// buffer grows past max_object_size and no container payload, stored or
// decompressed, past max_container_payload. A file that needs more is
// refused, never read partly. The recovery mode decides what happens after a
// damaged container or object: strict stops there, recover skips it and
// reports the skip as an error before reading on.
#ifndef BLFX_OPTIONS_HPP
#define BLFX_OPTIONS_HPP

#include <cstddef>

namespace blfx {

enum class recovery_mode { strict, recover };

struct reader_options {
  std::size_t max_object_size = 64u << 20;         // largest object read, in bytes
  std::size_t max_container_payload = 16u << 20;   // largest container payload, in bytes
  recovery_mode recovery = recovery_mode::strict;  // what a damaged container or object does
  bool return_tail_objects = false;                // true: tail objects returned by next() too
};

}  // namespace blfx

#endif
