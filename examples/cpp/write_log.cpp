// Writes a small log, which the other examples read.
// Usage: write_log <new.blf>
#include <blfx/blfx.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <span>
#include <stdexcept>
#include <string_view>

namespace {

constexpr std::uint64_t ms = 1'000'000;  // nanoseconds

// The header of an object at `ns` nanoseconds after the start. Flags 2 says
// that the timestamp counts nanoseconds. blfx fills in the sizes and the type.
blfx::object_header at(std::uint64_t ns) {
  blfx::object_header header;
  header.flags = 2;
  header.timestamp = ns;
  return header;
}

// Stores a little-endian number at an offset. store_le() refuses a place
// outside the bytes.
template <class T>
void put(std::span<std::byte> bytes, std::size_t offset, T value) {
  if (!blfx::store_le<T>(bytes, offset, value)) {
    throw std::out_of_range("put");
  }
}

void write_demo(const char* path) {
  blfx::writer_options options;
  options.compression_level = 6;
  // 15 December 2026 (a Tuesday), 10:00 in UTC+1: what timestamp 0 stands for.
  options.measurement_start = blfx::system_time{2026, 12, 2, 15, 10, 0, 0, 0};
  options.time_zone = blfx::time_zone_info{60, false};

  auto out = blfx::writer::create(path, options).value();
  out.set_comment_attribute(u"Location", u"Test bench 3").value();
  out.write_metadata("<session>demo</session>", blfx::metadata_type::general).value();

  const std::string_view text = "engine started";
  blfx::app_text note;
  note.header = at(0);
  note.source = blfx::app_text::source_measurement_comment;
  note.text = std::as_bytes(std::span(text));  // viewed, not copied: keep it alive until write() returns
  out.write(note).value();

  for (std::uint32_t i = 0; i < 10000; ++i) {
    blfx::can_message2 frame;
    frame.header = at((i + 1) * ms);
    frame.channel = static_cast<std::uint16_t>(1 + i % 2);
    frame.flags = blfx::can_flags(0, false);  // received, not a remote frame
    frame.dlc = std::uint8_t{4};
    frame.id = 0x100 + i % 4;
    frame.data.emplace();  // eight zero bytes
    put<std::uint32_t>(*frame.data, 0, i);
    // A struct is written up to its last member that is set, so a whole
    // object needs the last ones too.
    frame.frame_length = 0;
    frame.bit_count = std::uint8_t{0};
    frame.reserved1 = std::uint8_t{0};
    frame.reserved2 = std::uint16_t{0};
    out.write(frame).value();

    if (i % 1000 == 0) {
      std::array<std::byte, 12> data{};
      data[0] = static_cast<std::byte>(i / 1000);
      blfx::can_fd_message64 fd;
      fd.header = at((i + 1) * ms + 500'000);
      fd.channel = std::uint8_t{1};
      fd.dlc = std::uint8_t{9};  // the DLC code of 12 bytes
      fd.id = 0x200;
      fd.flags = (1u << 12) | (1u << 13);  // FDF and BRS
      fd.data = data;                      // sets valid_data_bytes too
      out.write(fd).value();
    }
  }

  // An object of a type blfx has no struct for, given as its bytes.
  std::array<std::byte, 36> raw{};
  put<std::uint32_t>(raw, 0, 0x4A424F4C);  // "LOBJ"
  put<std::uint16_t>(raw, 4, 32);          // header size
  put<std::uint16_t>(raw, 6, 1);           // header version
  put<std::uint32_t>(raw, 8, 36);          // object size
  put<std::uint32_t>(raw, 12, 200);        // object type
  put<std::uint32_t>(raw, 16, 2);          // flags: nanoseconds
  put<std::uint64_t>(raw, 24, 10001 * ms);
  out.write(blfx::object_view::from_bytes(raw).value()).value();

  // Always close: the destructor closes too, but cannot tell you that it failed.
  out.close().value();
  const blfx::file_info info = out.statistics();
  std::printf("%s: %u objects, %llu bytes\n", path, static_cast<unsigned>(info.object_count),
              static_cast<unsigned long long>(info.file_length));
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::fprintf(stderr, "usage: write_log <new.blf>\n");
    return 2;
  }
  try {
    write_demo(argv[1]);
  } catch (const std::exception& e) {  // value() throws on an error
    std::fprintf(stderr, "write_log: %s\n", e.what());
    return 1;
  }
  return 0;
}
