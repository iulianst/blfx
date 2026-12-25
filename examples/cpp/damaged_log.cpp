// Damages a copy of a log in memory in two ways and reads what is left.
// Usage: damaged_log <log.blf>
#include <blfx/blfx.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <utility>
#include <vector>

namespace {

std::vector<std::byte> load(const char* path) {
  auto file = blfx::open_file_source(path).value();
  std::vector<std::byte> bytes(static_cast<std::size_t>(file->size()));
  file->read_at(0, bytes).value();
  return bytes;
}

void read_all(const char* what, std::vector<std::byte> file, blfx::recovery_mode mode) {
  blfx::reader_options options;
  options.recovery = mode;
  auto log = blfx::reader::open(blfx::make_memory_source(std::move(file)), options).value();
  unsigned long objects = 0;
  std::printf("%s, %s mode\n", what, mode == blfx::recovery_mode::strict ? "strict" : "recover");
  for (;;) {
    auto next = log.next();
    if (!next) {
      const blfx::error& e = next.error();
      std::printf("  error after %lu objects: %s\n    (code %s, file offset %llu, object %llu)\n", objects,
                  e.message.c_str(), make_error_code(e.code).message().c_str(),
                  static_cast<unsigned long long>(e.file_offset), static_cast<unsigned long long>(e.object_index));
      continue;  // strict mode: the next call says "end". Recover mode: it reads on.
    }
    if (!next.value()) {
      break;
    }
    ++objects;
  }
  std::printf("  %lu objects read\n", objects);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::fprintf(stderr, "usage: damaged_log <log.blf>\n");
    return 2;
  }
  try {
    const std::vector<std::byte> whole = load(argv[1]);

    std::vector<std::byte> cut(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(whole.size() * 6 / 10));
    read_all("cut off at 60%", cut, blfx::recovery_mode::strict);

    std::vector<std::byte> broken = whole;
    std::fill_n(broken.begin() + static_cast<std::ptrdiff_t>(whole.size() / 2), 16, std::byte{0xFF});
    read_all("16 bytes overwritten", broken, blfx::recovery_mode::strict);
    read_all("16 bytes overwritten", broken, blfx::recovery_mode::recover);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "damaged_log: %s\n", e.what());
    return 1;
  }
  return 0;
}
