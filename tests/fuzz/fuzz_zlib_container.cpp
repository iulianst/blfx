// fuzz_zlib_container: container payload extraction with arbitrary method
// and length fields (docs/format-notes.md §4). The input is a control byte
// then a region of containers: the container reader scans the region,
// strict and in recovery, with a payload cap the control byte picks, and
// every payload it returns is read whole; a walk over the container headers
// goes to the middle of the region; and the region, taken as one zlib
// stream, is inflated into an output of a length taken from its first
// bytes. No result is asserted beyond the absence of a sanitizer report and
// the documented bounds: no payload above its cap.
#include "format/container_reader.hpp"
#include "format/zlib_codec.hpp"

#include "fuzz_support.hpp"

#include <blfx/io.hpp>
#include <blfx/options.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

constexpr int max_calls = 20000;

void scan(const std::vector<std::byte>& region, std::size_t cap, blfx::recovery_mode mode) {
  auto source = blfx::make_memory_source(region);
  blfx::reader_options ro;
  ro.max_container_payload = cap;
  ro.recovery = mode;
  auto opened = blfx::detail::container_reader::open_region(*source, 0, source->size(), ro);
  if (!opened) {
    return;
  }
  blfx::detail::container_reader cr = std::move(opened).value();
  for (int i = 0; i < max_calls; ++i) {
    auto next = cr.next();
    if (!next) {
      if (mode == blfx::recovery_mode::recover && !cr.exhausted()) {
        continue;
      }
      break;
    }
    if (!next.value()) {
      break;
    }
    const blfx::detail::container_info& c = *next.value();
    blfx::fuzz::check(c.payload.size() <= cap);
    blfx::fuzz::touch(c.payload);
  }

  auto walker = blfx::detail::container_reader::open_region(*source, 0, source->size(), ro);
  if (walker) {
    auto walked = walker.value().walk_to(source->size() / 2);
    (void)walked;
  }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  if (size < 1) {
    return 0;
  }
  static constexpr std::array<std::size_t, 4> caps = {64, 1024, 65536, std::size_t{1} << 20};
  const std::size_t cap = caps[data[0] & 3u];
  std::vector<std::byte> region(size - 1);
  for (std::size_t i = 1; i < size; ++i) {
    region[i - 1] = static_cast<std::byte>(data[i]);
  }
  scan(region, cap, blfx::recovery_mode::strict);
  scan(region, cap, blfx::recovery_mode::recover);

  // The region as one zlib stream, inflated into an output of exactly the
  // length its bytes 1-3 give (their low 20 bits: below 1 MiB), as a container's payload is.
  if (size >= 4) {
    const std::size_t out_size = (std::size_t{data[1]} | (std::size_t{data[2]} << 8) | (std::size_t{data[3]} << 16)) &
                                 0xFFFFFu;
    auto out = std::make_unique<std::byte[]>(out_size == 0 ? 1 : out_size);
    const auto r = blfx::detail::inflate_exact(std::span<const std::byte>(region.data() + 3, region.size() - 3),
                                               std::span<std::byte>(out.get(), out_size));
    if (r == blfx::detail::inflate_result::ok) {
      blfx::fuzz::touch(std::span<const std::byte>(out.get(), out_size));
    }
  }
  return 0;
}
