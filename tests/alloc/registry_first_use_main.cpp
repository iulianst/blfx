// create_file_sink() makes the file-sink registry before it opens (and
// empties) the file: in a fresh process, where the registry does not exist
// yet, a std::bad_alloc from making it leaves an existing file untouched.
// Its own program, so that nothing in the process has made the registry
// (tests/CMakeLists.txt; counting allocator, static blfx, no sanitizers).
// The exit status is the test.
#include "counting_new.hpp"

#include <blfx/io.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <new>
#include <random>
#include <string>
#include <system_error>

namespace fs = std::filesystem;
namespace cn = blfx::test::counting_new;

namespace {

std::string content_of(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

int check(const fs::path& path) {
  const std::string before = "bytes that must survive";
  {
    std::ofstream out(path, std::ios::binary);
    out << before;
  }
  bool threw = false;
  try {
    cn::fail_after(0);  // the first allocation: making the registry
    auto sink = blfx::create_file_sink(path);
    cn::fail_after(-1);
  } catch (const std::bad_alloc&) {
    cn::fail_after(-1);
    threw = true;
  }
  if (!threw) {
    std::fputs("create_file_sink did not throw\n", stderr);
    return 3;
  }
  if (content_of(path) != before) {
    std::fputs("the file was opened before the registry was made\n", stderr);
    return 4;
  }
  // Once the registry exists, the sink is made (and the file emptied).
  auto sink = blfx::create_file_sink(path);
  if (!sink) {
    std::fputs("create_file_sink failed\n", stderr);
    return 5;
  }
  sink.value().reset();
  return content_of(path).empty() ? 0 : 6;
}

}  // namespace

int main() {
  std::random_device rd;
  const fs::path dir =
      fs::temp_directory_path() / ("blfx_registry_first_use_" + std::to_string(rd()) + "_" + std::to_string(rd()));
  std::error_code ec;
  fs::create_directories(dir, ec);
  if (ec) {
    std::fputs("cannot create the temporary directory\n", stderr);
    return 2;
  }
  const int rc = check(dir / "f.blf");
  fs::remove_all(dir, ec);
  return rc;
}
