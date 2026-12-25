// Reads a log object by object, each as the struct of its type.
// Usage: read_log <log.blf>
#include <blfx/blfx.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <span>
#include <string>

namespace {

template <class... Fs>
struct overloaded : Fs... {
  using Fs::operator()...;
};
template <class... Fs>
overloaded(Fs...) -> overloaded<Fs...>;

std::string hex(std::span<const std::byte> bytes) {
  std::string out;
  char two[3];
  for (const std::byte b : bytes) {
    std::snprintf(two, sizeof two, "%02x", std::to_integer<unsigned>(b));
    out += two;
  }
  return out;
}

double seconds(const blfx::object_header& header) {
  return static_cast<double>(header.timestamp_ns().value_or(0)) / 1e9;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::fprintf(stderr, "usage: read_log <log.blf>\n");
    return 2;
  }
  auto opened = blfx::reader::open(argv[1]);
  if (!opened) {
    std::fprintf(stderr, "read_log: %s: %s\n", make_error_code(opened.error().code).message().c_str(),
                 opened.error().message.c_str());
    return 1;
  }
  blfx::reader& log = opened.value();

  unsigned long can = 0, can_fd = 0, texts = 0, others = 0;
  for (;;) {
    auto next = log.next();
    if (!next) {  // damage in the file, or an I/O error
      const blfx::error& e = next.error();
      std::fprintf(stderr, "read_log: object %llu: %s\n", static_cast<unsigned long long>(e.object_index),
                   e.message.c_str());
      return 1;
    }
    const std::optional<blfx::object_view>& object = next.value();
    if (!object) {
      break;  // the end of the file
    }
    blfx::visit(*object, overloaded{
        [&](const blfx::can_message2& m) {
          if (can++ < 3) {
            std::printf("%.6f CAN    channel %u id %03x data %s\n", seconds(m.header),
                        static_cast<unsigned>(m.channel.value_or(0)), static_cast<unsigned>(m.id.value_or(0)),
                        hex(m.valid_data()).c_str());
          }
        },
        [&](const blfx::can_fd_message64& m) {
          if (can_fd++ < 1) {
            std::printf("%.6f CAN FD channel %u id %03x data %s\n", seconds(m.header),
                        static_cast<unsigned>(m.channel.value_or(0)), static_cast<unsigned>(m.id.value_or(0)),
                        m.data ? hex(*m.data).c_str() : "none");
          }
        },
        [&](const blfx::app_text& t) {
          ++texts;
          if (t.text) {
            std::printf("%.6f text   \"%.*s\"\n", seconds(t.header), static_cast<int>(t.text->size()),
                        reinterpret_cast<const char*>(t.text->data()));
          }
        },
        // Types without a struct, and objects whose bytes do not decode.
        [&](const blfx::object_view& v) {
          ++others;
          std::printf("%.6f type %u, body %s\n", seconds(v.header()), static_cast<unsigned>(v.type()),
                      hex(v.body()).c_str());
        },
        // Every struct not named above.
        [&](const auto&) { ++others; },
    });
  }
  std::printf("%lu CAN, %lu CAN FD, %lu texts, %lu others\n", can, can_fd, texts, others);
  return 0;
}
