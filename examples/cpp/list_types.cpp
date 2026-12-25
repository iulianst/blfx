// Counts the objects of each type from their headers alone.
// Usage: list_types <log.blf>
#include <blfx/blfx.hpp>

#include <cstdint>
#include <cstdio>
#include <exception>
#include <map>
#include <string_view>

int main(int argc, char** argv) {
  if (argc != 2) {
    std::fprintf(stderr, "usage: list_types <log.blf>\n");
    return 2;
  }
  try {
    auto log = blfx::reader::open(argv[1]).value();
    std::map<std::uint32_t, unsigned long> counts;
    while (const auto header = log.peek().value()) {
      ++counts[header->object_type_raw];
      log.skip().value();
    }
    for (const auto& [type, count] : counts) {
      const std::string_view name = blfx::name(static_cast<blfx::object_type>(type));
      std::printf("%4u %-24.*s %lu\n", static_cast<unsigned>(type), static_cast<int>(name.size()), name.data(),
                  count);
    }
  } catch (const std::exception& e) {
    std::fprintf(stderr, "list_types: %s\n", e.what());
    return 1;
  }
  return 0;
}
