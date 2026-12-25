// Counts the objects of a time window, without reading what lies before it.
// Usage: seek_time <log.blf> <from seconds> <to seconds>
#include <blfx/blfx.hpp>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>

int main(int argc, char** argv) {
  if (argc != 4) {
    std::fprintf(stderr, "usage: seek_time <log.blf> <from seconds> <to seconds>\n");
    return 2;
  }
  const auto from = static_cast<std::uint64_t>(std::atof(argv[2]) * 1e9);
  const auto to = static_cast<std::uint64_t>(std::atof(argv[3]) * 1e9);
  try {
    auto log = blfx::reader::open(argv[1]).value();
    std::printf("seek index in the file: %s\n", log.tail().index_decoded() ? "yes" : "no");
    if (!log.seek_time(from).value()) {
      std::printf("nothing at or after %.3f s\n", static_cast<double>(from) / 1e9);
      return 0;
    }
    unsigned long count = 0;
    std::uint64_t first = 0, last = 0;
    while (const auto object = log.next().value()) {
      const auto ns = object->header().timestamp_ns();
      if (!ns) {
        continue;  // an object without a timestamp
      }
      if (*ns >= to) {
        break;  // right for a log in ascending time order
      }
      first = count == 0 ? *ns : first;
      last = *ns;
      ++count;
    }
    std::printf("%lu objects, first %.6f s, last %.6f s\n", count, static_cast<double>(first) / 1e9,
                static_cast<double>(last) / 1e9);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "seek_time: %s\n", e.what());
    return 1;
  }
  return 0;
}
