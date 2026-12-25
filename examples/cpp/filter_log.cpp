// Copies the CAN and CAN FD frames of one channel into a new file, moved to
// channel 9.
// Usage: filter_log <log.blf> <new.blf> <channel>
#include <blfx/blfx.hpp>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>

int main(int argc, char** argv) {
  if (argc != 4) {
    std::fprintf(stderr, "usage: filter_log <log.blf> <new.blf> <channel>\n");
    return 2;
  }
  const int channel = std::atoi(argv[3]);
  try {
    auto log = blfx::reader::open(argv[1]).value();

    // The new file does not take over the old one's header by itself.
    blfx::writer_options options;
    options.measurement_start = log.info().measurement_start;
    options.measurement_start_ns = log.info().measurement_start_ns;
    options.time_zone = log.info().time_zone;
    auto out = blfx::writer::create(argv[2], options).value();

    unsigned long read = 0, written = 0;
    while (const auto object = log.next().value()) {
      ++read;
      if (object->type() == static_cast<std::uint32_t>(blfx::object_type::can_message2)) {
        auto frame = blfx::decode<blfx::can_message2>(*object).value();
        if (frame.channel == channel) {
          frame.channel = std::uint16_t{9};
          out.write(frame).value();
          ++written;
        }
      } else if (object->type() == static_cast<std::uint32_t>(blfx::object_type::can_fd_message64)) {
        auto frame = blfx::decode<blfx::can_fd_message64>(*object).value();
        if (frame.channel == channel) {
          frame.channel = std::uint8_t{9};
          out.write(frame).value();
          ++written;
        }
      }
      // To keep an object as it is: out.write(*object).value();
    }
    out.close().value();
    std::printf("read %lu objects, wrote %lu\n", read, written);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "filter_log: %s\n", e.what());
    return 1;
  }
  return 0;
}
