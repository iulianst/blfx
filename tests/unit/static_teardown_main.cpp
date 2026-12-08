// A writer and a create_file_sink() sink with static storage duration,
// destroyed during static destruction (tests/CMakeLists.txt). Both holders
// are constructed empty before main(); main() first uses the file-sink
// registry, then fills them, so anything static the registry's first use
// made is destroyed before them. Destroying them erases their sinks from the
// registry; the writer's destructor also closes its file. Exit status 0 means
// that ran without a crash (and, under the sanitizers, cleanly).
#include <blfx/io.hpp>
#include <blfx/writer.hpp>

#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace {

// Constant-initialised: the standard does not order their destruction
// against `cleanup` below, only after anything static main() makes (the
// registry's first use included).
std::unique_ptr<blfx::byte_sink> static_sink;
std::optional<blfx::writer> static_writer;

// Removes the program's directory at exit. Whichever runs first, the files
// are released before the removal: if this runs before the holders'
// destructors, it empties them itself (still during static destruction,
// after the registry's first use), so the files are closed even on Windows,
// which does not remove an open file.
struct temp_cleanup {
  fs::path dir;
  ~temp_cleanup() {
    static_writer.reset();
    static_sink.reset();
    if (!dir.empty()) {
      std::error_code ignored;
      fs::remove_all(dir, ignored);
    }
  }
};

temp_cleanup cleanup;

}  // namespace

int main() {
  std::random_device rd;
  cleanup.dir = fs::temp_directory_path() /
                ("blfx_static_teardown_" + std::to_string(rd()) + "_" + std::to_string(rd()));
  std::error_code ec;
  fs::create_directories(cleanup.dir, ec);
  if (ec) {
    std::fputs("cannot create the temporary directory\n", stderr);
    return 2;
  }
  // The registry's first use in this process.
  {
    auto first = blfx::create_file_sink(cleanup.dir / "first.blf");
    if (!first) {
      std::fputs("create_file_sink failed\n", stderr);
      return 3;
    }
  }
  auto sink = blfx::create_file_sink(cleanup.dir / "held.blf");
  auto written = blfx::create_file_sink(cleanup.dir / "written.blf");
  if (!sink || !written) {
    std::fputs("create_file_sink failed\n", stderr);
    return 4;
  }
  static_sink = std::move(sink).value();
  auto w = blfx::writer::create(std::move(written).value());
  if (!w || !w.value().set_sync_on_close(false)) {
    std::fputs("writer::create failed\n", stderr);
    return 5;
  }
  static_writer.emplace(std::move(w).value());
  return 0;
}
