// fuzz_decode: one object, built from (type, header version, header size,
// options, body) as fuzz_support.hpp describes, through every typed decoder
// (blfx::visit picks the one of the object's type) and back through its
// encoder, asserting the round trip of a canonical output
// (docs/format-notes.md §11). The object lives in an allocation of exactly
// its size, so a decoded span past its end is an overflow the address
// sanitizer reports when the encoder copies it.
#include "fuzz_support.hpp"

#include <blfx/object.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  using namespace blfx::fuzz;
  if (size < decode_prefix) {
    return 0;
  }
  const std::uint32_t type = load_u32(data);
  const std::uint16_t version = load_u16(data + 4);
  const std::uint16_t header_size = load_u16(data + 6);
  const blfx::encode_options options = decode_options(data[8]);
  const std::size_t body = size - decode_prefix;
  const std::size_t osz = 16 + body;
  if (osz > decode_max_object) {
    return 0;
  }
  // Exactly osz bytes: nothing after the object is addressable.
  const auto object = std::make_unique<std::byte[]>(osz);
  const std::uint32_t signature = 0x4A424F4Cu;  // "LOBJ"
  const auto size_field = static_cast<std::uint32_t>(osz);
  std::memcpy(object.get(), &signature, 4);
  std::memcpy(object.get() + 4, &header_size, 2);
  std::memcpy(object.get() + 6, &version, 2);
  std::memcpy(object.get() + 8, &size_field, 4);
  std::memcpy(object.get() + 12, &type, 4);
  if (body != 0) {
    std::memcpy(object.get() + 16, data + decode_prefix, body);
  }
  auto view = blfx::object_view::from_bytes(std::span<const std::byte>(object.get(), osz));
  check(view.has_value());  // a well-formed base header by construction
  decode_and_round_trip(view.value(), options);
  return 0;
}
