// The test-side BLF hand assembler (blf_builder.hpp).
#include "blf_builder.hpp"

#include <zlib.h>

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>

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

std::vector<std::uint64_t> blf_builder::split(std::span<const std::byte> stream, const std::vector<std::size_t>& pieces,
                                              const container_options& options) {
  std::vector<std::uint64_t> offsets;
  std::size_t at = 0;
  for (const std::size_t n : pieces) {
    if (n > stream.size() - at) {
      throw std::out_of_range("blf_builder: pieces longer than the stream");
    }
    offsets.push_back(container(stream.subspan(at, n), options));
    at += n;
  }
  if (at < stream.size()) {
    offsets.push_back(container(stream.subspan(at), options));
  }
  return offsets;
}

std::uint64_t blf_builder::add_tail_container(std::span<const std::byte> payload, const container_options& options) {
  tail_offset_ = container(payload, options);
  tail_length_ = static_cast<std::uint32_t>(bytes_.size() - tail_offset_);
  return tail_offset_;
}

std::uint64_t blf_builder::add_final_container(std::span<const std::byte> payload, const container_options& options) {
  const std::uint64_t at = container(payload, options);
  final_length_ = static_cast<std::uint32_t>(bytes_.size() - at);
  return at;
}

std::vector<std::uint64_t> blf_builder::region(std::span<const std::byte> stream, const region_options& o) {
  std::vector<std::size_t> pieces = o.pieces;
  std::size_t total = 0;
  for (const std::size_t n : pieces) {
    total += n;
  }
  if (total > stream.size()) {
    throw std::out_of_range("blf_builder: pieces longer than the stream");
  }
  if (total < stream.size()) {
    pieces.push_back(stream.size() - total);
  }
  std::vector<std::uint64_t> offsets;
  std::size_t at = 0;
  for (std::size_t i = 0; i < pieces.size(); ++i) {
    container_options co;
    co.level = i < o.levels.size() ? o.levels[i] : o.level;
    if (o.unpadded && *o.unpadded == i) {
      co.pad = 0;
    }
    offsets.push_back(container(stream.subspan(at, pieces[i]), co));
    at += pieces[i];
  }
  zeros(o.trailing_zeros);
  return offsets;
}

std::vector<std::uint64_t> blf_builder::add_tail_region(std::span<const std::byte> stream, const region_options& o) {
  const std::uint64_t start = bytes_.size();
  auto offsets = region(stream, o);
  tail_offset_ = start;
  tail_length_ = static_cast<std::uint32_t>(bytes_.size() - start);
  return offsets;
}

std::vector<std::uint64_t> blf_builder::add_final_region(std::span<const std::byte> stream, const region_options& o) {
  const std::uint64_t start = bytes_.size();
  auto offsets = region(stream, o);
  final_length_ = static_cast<std::uint32_t>(bytes_.size() - start);
  return offsets;
}

void blf_builder::set_tail_pointers() {
  set_tail_pointers(tail_offset_, tail_length_, final_length_);
  put_u64(0x10, bytes_.size());
}

void blf_builder::set_tail_pointers(std::uint64_t offset, std::uint32_t tail_length, std::uint32_t final_length) {
  put_u64(0x48, offset);
  put_u32(0x50, tail_length);
  put_u32(0x54, final_length);
}

void blf_builder::raw(std::span<const std::byte> bytes) { bytes_.insert(bytes_.end(), bytes.begin(), bytes.end()); }

void blf_builder::zeros(std::size_t n) { bytes_.insert(bytes_.end(), n, std::byte{0}); }

void blf_builder::put_u16(std::uint64_t offset, std::uint16_t v) { put_le(bytes_, offset, v, 2); }
void blf_builder::put_u32(std::uint64_t offset, std::uint32_t v) { put_le(bytes_, offset, v, 4); }
void blf_builder::put_u64(std::uint64_t offset, std::uint64_t v) { put_le(bytes_, offset, v, 8); }

std::vector<std::byte> make_object(std::uint32_t type, std::uint32_t size, std::uint32_t seed,
                                   const object_options& o) {
  if (size < 16 || o.signature.size() != 4) {
    throw std::invalid_argument("blf_builder: an object has 16 bytes or more and a four-character signature");
  }
  std::vector<std::byte> out;
  for (const char c : o.signature) {
    out.push_back(static_cast<std::byte>(c));
  }
  append_le(out, o.header_size, 2);
  append_le(out, o.header_version, 2);
  append_le(out, o.object_size.value_or(size), 4);
  append_le(out, type, 4);
  std::vector<std::byte> common;
  if (o.header_version == 1 || o.header_version == 2 || o.header_version == 3) {
    append_le(common, o.flags, 4);
    append_le(common, o.client_index, 2);
    append_le(common, o.object_version, 2);
    append_le(common, o.timestamp, 8);
    if (o.header_version == 2) {
      append_le(common, o.original_timestamp, 8);
    }
  }
  const std::size_t room = size - out.size();
  common.resize(std::min(common.size(), room));
  out.insert(out.end(), common.begin(), common.end());
  const auto body = pattern(size - out.size(), seed);
  out.insert(out.end(), body.begin(), body.end());
  return out;
}

void append(std::vector<std::byte>& stream, std::span<const std::byte> object, std::size_t pad, std::byte pad_byte) {
  stream.insert(stream.end(), object.begin(), object.end());
  stream.insert(stream.end(), pad, pad_byte);
}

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

namespace blfx::test {

namespace {

std::uint64_t get_le(const std::vector<std::byte>& in, std::uint64_t offset, int width) {
  std::uint64_t v = 0;
  for (int i = width - 1; i >= 0; --i) {
    v = (v << 8) | std::to_integer<std::uint64_t>(in[static_cast<std::size_t>(offset) + static_cast<std::size_t>(i)]);
  }
  return v;
}

}  // namespace

std::uint64_t read_le(const std::vector<std::byte>& file, std::uint64_t offset, int width) {
  if (width < 1 || width > 8 || offset > file.size() || file.size() - offset < static_cast<std::uint64_t>(width)) {
    throw std::out_of_range("read_le: field outside the file");
  }
  return get_le(file, offset, width);
}

walked_file walk_file(const std::vector<std::byte>& file) {
  walked_file out;
  std::uint64_t offset = 144;
  while (offset < file.size()) {
    if (file.size() - offset < 32) {
      out.clean = false;
      out.problem = "fewer than 32 bytes at " + std::to_string(offset);
      return out;
    }
    walked_container c;
    c.offset = offset;
    c.signature_ok = get_le(file, offset, 4) == 0x4A424F4Cu && get_le(file, offset + 4, 2) == 16 &&
                     get_le(file, offset + 6, 2) == 1 && get_le(file, offset + 12, 4) == 10;
    c.object_size = static_cast<std::uint32_t>(get_le(file, offset + 8, 4));
    c.method = static_cast<std::uint16_t>(get_le(file, offset + 16, 2));
    c.zero_fields = get_le(file, offset + 18, 2) == 0 && get_le(file, offset + 20, 4) == 0 &&
                    get_le(file, offset + 28, 4) == 0;
    c.declared_length = static_cast<std::uint32_t>(get_le(file, offset + 24, 4));
    if (!c.signature_ok || c.object_size < 32 || file.size() - offset < c.object_size) {
      out.clean = false;
      out.problem = "a bad or cut container at " + std::to_string(offset);
      return out;
    }
    const auto first = file.begin() + static_cast<std::ptrdiff_t>(offset);
    c.data.assign(first + 32, first + static_cast<std::ptrdiff_t>(c.object_size));
    if (c.method == 0) {
      if (c.data.size() != c.declared_length) {
        out.clean = false;
        out.problem = "a stored payload whose length is not its +24 at " + std::to_string(offset);
        return out;
      }
      c.payload = c.data;
    } else if (c.method == 2) {
      c.payload.resize(c.declared_length);
      uLongf got = c.declared_length;
      uLong used = static_cast<uLong>(c.data.size());
      // uncompress2 reports how much of the input the stream used: bytes
      // after the stream's end are refused, not ignored.
      const int rc = uncompress2(reinterpret_cast<Bytef*>(c.payload.data()), &got,
                                 reinterpret_cast<const Bytef*>(c.data.data()), &used);
      if (rc != Z_OK || got != c.declared_length) {
        out.clean = false;
        out.problem = "a zlib payload that does not inflate to its length at " + std::to_string(offset);
        return out;
      }
      if (used != c.data.size()) {
        out.clean = false;
        out.problem = "bytes after the zlib stream's end at " + std::to_string(offset);
        return out;
      }
    } else {
      out.clean = false;
      out.problem = "method " + std::to_string(c.method) + " at " + std::to_string(offset);
      return out;
    }
    const std::uint64_t end = offset + c.object_size;
    c.pad = c.object_size % 4;
    if (file.size() - end < c.pad) {
      out.clean = false;
      out.problem = "a missing pad after the container at " + std::to_string(offset);
      return out;
    }
    for (std::uint64_t i = 0; i < c.pad; ++i) {
      c.pad_zero = c.pad_zero && file[static_cast<std::size_t>(end + i)] == std::byte{0};
    }
    out.stream.insert(out.stream.end(), c.payload.begin(), c.payload.end());
    out.containers.push_back(std::move(c));
    offset = end + out.containers.back().pad;
  }
  return out;
}

}  // namespace blfx::test
