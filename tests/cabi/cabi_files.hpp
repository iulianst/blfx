// Files for the C interface tests: a scratch directory of their own, BLF
// files made by blfx's C++ writer or the test-side hand assembler, and
// their bytes read back (tests only, public API).
#ifndef BLFX_TESTS_CABI_CABI_FILES_HPP
#define BLFX_TESTS_CABI_CABI_FILES_HPP

#include <blfx/binlog_compat.h>
#include <blfx/writer.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace blfx::test {

// A fresh directory under the system's temporary directory, removed with
// everything in it when the object goes.
class scratch_dir {
public:
  scratch_dir() {
    std::random_device rd;
    path_ = std::filesystem::temp_directory_path() /
            ("blfx_cabi_" + std::to_string(rd()) + "_" + std::to_string(rd()));
    std::filesystem::create_directories(path_);
  }
  scratch_dir(const scratch_dir&) = delete;
  scratch_dir& operator=(const scratch_dir&) = delete;
  ~scratch_dir() {
    std::error_code ec;
    std::filesystem::remove_all(path_, ec);
  }

  const std::filesystem::path& path() const noexcept { return path_; }
  std::filesystem::path operator/(const char* name) const { return path_ / name; }

  // How many entries the directory holds.
  std::size_t entries() const {
    std::size_t n = 0;
    for (const auto& e : std::filesystem::directory_iterator(path_)) {
      (void)e;
      ++n;
    }
    return n;
  }

private:
  std::filesystem::path path_;
};

// The narrow name the C interface takes for `p` (the temporary directory's
// path is ASCII on the test machines; anything else fails the test there).
inline std::string narrow(const std::filesystem::path& p) {
  const std::string s = p.string();
  for (const char c : s) {
    if (static_cast<unsigned char>(c) >= 0x80) {
      throw std::runtime_error("the scratch path is not ASCII: " + s);
    }
  }
  return s;
}

// The same name as wide characters, widened unit by unit from ASCII (so the
// test does not depend on a locale).
inline std::wstring wide(const std::filesystem::path& p) {
  const std::string s = narrow(p);
  return std::wstring(s.begin(), s.end());
}

inline std::vector<std::byte> file_bytes(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  if (!in) {
    throw std::runtime_error("cannot read " + p.string());
  }
  std::vector<char> chars((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  std::vector<std::byte> bytes(chars.size());
  for (std::size_t i = 0; i < chars.size(); ++i) {
    bytes[i] = static_cast<std::byte>(chars[i]);
  }
  return bytes;
}

inline void write_file(const std::filesystem::path& p, const std::vector<std::byte>& bytes) {
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  if (!out) {
    throw std::runtime_error("cannot write " + p.string());
  }
}

// A closed BLF file with no objects, written by blfx's C++ writer.
inline void write_empty_blf(const std::filesystem::path& p) {
  auto w = blfx::writer::create(p);
  if (!w || !w.value().close()) {
    throw std::runtime_error("cannot write " + p.string());
  }
}

// A little-endian field of `bytes` read by hand.
inline std::uint64_t le(const std::vector<std::byte>& bytes, std::size_t offset, std::size_t size) {
  std::uint64_t v = 0;
  for (std::size_t i = 0; i < size; ++i) {
    v |= static_cast<std::uint64_t>(bytes.at(offset + i)) << (8 * i);
  }
  return v;
}

}  // namespace blfx::test

#endif
