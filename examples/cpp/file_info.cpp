// Prints what a file says about itself: its header, comment attributes and
// metadata documents. Reads no object.
// Usage: file_info <log.blf>
#include <blfx/blfx.hpp>

#include <cstdio>
#include <exception>

namespace {

void print_time(const char* what, const blfx::system_time& t) {
  std::printf("%s %04u-%02u-%02u %02u:%02u:%02u.%03u\n", what, t.year, t.month, t.day, t.hour, t.minute, t.second,
              t.millisecond);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::fprintf(stderr, "usage: file_info <log.blf>\n");
    return 2;
  }
  try {
    auto log = blfx::reader::open(argv[1]).value();
    const blfx::file_info& info = log.info();
    std::printf("closed        %s\n", info.closed ? "yes" : "no");
    std::printf("objects       %u (as the writer counted them)\n", static_cast<unsigned>(info.object_count));
    std::printf("size          %llu bytes, %llu uncompressed\n",
                static_cast<unsigned long long>(info.actual_file_size),
                static_cast<unsigned long long>(info.uncompressed_size));
    print_time("start        ", info.measurement_start);
    print_time("last object  ", info.last_object_time);
    if (info.time_zone) {
      std::printf("time zone     UTC%+d minutes%s\n", info.time_zone->utc_offset_minutes,
                  info.time_zone->daylight_saving ? ", daylight saving" : "");
    }
    log.check_tail().value();  // throws if the file cannot be read
    for (const blfx::comment_attribute& a : log.tail().comment_attributes()) {
      std::printf("attribute     %s = %s\n", a.name_utf8().c_str(), a.value_utf8().c_str());
    }
    blfx::for_each_metadata(argv[1], [](const blfx::metadata_document& d) {
      std::printf("metadata      type %u: %.*s\n", static_cast<unsigned>(d.type), static_cast<int>(d.data.size()),
                  reinterpret_cast<const char*>(d.data.data()));
      return true;  // go on with the next document
    }).value();
  } catch (const std::exception& e) {
    std::fprintf(stderr, "file_info: %s\n", e.what());
    return 1;
  }
  return 0;
}
