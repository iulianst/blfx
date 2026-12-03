// The test-side BLF hand assembler (blf_builder.hpp).
#include "blf_builder.hpp"

#include <zlib.h>

#include <stdexcept>

namespace blfx::test {

namespace {

void append_le(std::vector<std::byte>& out, std::uint64_t v, int width) {
  for (int i = 0; i < width; ++i) {
    out.push_back(static_cast<std::byte>((v >> (8 * i)) & 0xFF));
  }
}

void put_le(std::vector<std::byte>& out, std::uint64_t offset, std::uint64_t v, int width) {
  if (offset > out.size() || out.size() - offset < static_cast<std::uint64_t>(width)) {
    throw std::out_of_range("blf_builder: field outside the file");
  }
  for (int i = 0; i < width; ++i) {
    out[static_cast<std::size_t>(offset) + static_cast<std::size_t>(i)] =
        static_cast<std::byte>((v >> (8 * i)) & 0xFF);
  }
}

}  // namespace

blf_builder::blf_builder(std::uint32_t header_length) {
  const std::size_t size = header_length > 144 ? header_length : 144;
  bytes_.assign(size, std::byte{0});
  bytes_[0] = std::byte{'L'};
  bytes_[1] = std::byte{'O'};
  bytes_[2] = std::byte{'G'};
  bytes_[3] = std::byte{'G'};
  put_u32(4, header_length);
  put_u32(8, 5050600);
}

std::uint64_t blf_builder::container(std::span<const std::byte> payload, const container_options& o) {
  std::vector<std::byte> data;
  if (o.data) {
    data = *o.data;
  } else if (o.level == 0) {
    data.assign(payload.begin(), payload.end());
  } else {
    data = zlib_compress(payload, o.level);
  }
  data.insert(data.end(), o.after_data.begin(), o.after_data.end());

  const std::uint64_t offset = bytes_.size();
  const std::uint64_t real_size = 32 + data.size();
  if (o.signature.size() != 4) {
    throw std::invalid_argument("blf_builder: a signature has four characters");
  }
  for (const char c : o.signature) {
    bytes_.push_back(static_cast<std::byte>(c));
  }
  append_le(bytes_, o.header_size.value_or(16), 2);
  append_le(bytes_, 1, 2);  // header version
  append_le(bytes_, o.object_size.value_or(static_cast<std::uint32_t>(real_size)), 4);
  append_le(bytes_, o.type.value_or(10), 4);
  append_le(bytes_, o.method.value_or(o.level == 0 ? 0 : 2), 2);
  append_le(bytes_, 0, 2);
  append_le(bytes_, 0, 4);
  append_le(bytes_, o.declared_length.value_or(static_cast<std::uint32_t>(payload.size())), 4);
  append_le(bytes_, 0, 4);
  bytes_.insert(bytes_.end(), data.begin(), data.end());
  bytes_.insert(bytes_.end(), o.pad.value_or(static_cast<std::size_t>(real_size % 4)), o.pad_byte);
  return offset;
}

void blf_builder::raw(std::span<const std::byte> bytes) { bytes_.insert(bytes_.end(), bytes.begin(), bytes.end()); }

void blf_builder::zeros(std::size_t n) { bytes_.insert(bytes_.end(), n, std::byte{0}); }

void blf_builder::put_u16(std::uint64_t offset, std::uint16_t v) { put_le(bytes_, offset, v, 2); }
void blf_builder::put_u32(std::uint64_t offset, std::uint32_t v) { put_le(bytes_, offset, v, 4); }
void blf_builder::put_u64(std::uint64_t offset, std::uint64_t v) { put_le(bytes_, offset, v, 8); }

std::vector<std::byte> zlib_compress(std::span<const std::byte> data, int level) {
  uLongf size = compressBound(static_cast<uLong>(data.size()));
  std::vector<std::byte> out(size);
  const int rc = compress2(reinterpret_cast<Bytef*>(out.data()), &size, reinterpret_cast<const Bytef*>(data.data()),
                           static_cast<uLong>(data.size()), level);
  if (rc != Z_OK) {
    throw std::runtime_error("blf_builder: compress2 failed");
  }
  out.resize(size);
  return out;
}

std::vector<std::byte> noise(std::size_t n, std::uint32_t seed) {
  std::vector<std::byte> out(n);
  std::uint32_t x = seed * 2654435761u + 1u;
  for (auto& b : out) {
    x = x * 1664525u + 1013904223u;  // a linear congruential generator
    auto v = static_cast<unsigned char>(x >> 24);
    if (v == 0x4C) {
      v = 0x4D;
    }
    b = static_cast<std::byte>(v);
  }
  return out;
}

std::vector<std::byte> pattern(std::size_t n, std::uint32_t seed) {
  std::vector<std::byte> out(n);
  for (std::size_t i = 0; i < n; ++i) {
    auto v = static_cast<unsigned char>((seed + i % 7) & 0xFF);
    if (v == 0x4C) {
      v = 0x4D;
    }
    out[i] = static_cast<std::byte>(v);
  }
  return out;
}

}  // namespace blfx::test
