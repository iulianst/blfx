// fuzz_reader: the input is a whole file, read from a memory source. Each
// pass opens it, reads every object and decodes every typed one (with the
// round trip of fuzz_support.hpp), reads the closing tail and its comment
// attributes, seeks to a few times and reads on; the passes are strict,
// recovery, and each returning the tail's objects. Two of them read the
// tail before the first object, which decides its claim at once, and two
// leave that to the read. Built with
// BLFX_DEBUG_VIEWS (on with the sanitizers), every object handed out lives
// in an allocation of exactly its size, so a decoded span past an object's
// end is an overflow the address sanitizer reports.
#include "fuzz_support.hpp"

#include <blfx/io.hpp>
#include <blfx/metadata.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

using blfx::fuzz::touch;

// Bounds the work one input can ask for (every call moves the reader on,
// but a recovery read of a large input can report many damaged objects).
constexpr int max_calls = 20000;

void read_some(blfx::reader& r, const blfx::encode_options& options, int limit, bool recover,
               std::vector<std::uint64_t>* times) {
  for (int i = 0; i < limit; ++i) {
    auto next = r.next();
    if (!next) {
      if (recover) {
        continue;
      }
      return;
    }
    if (!next.value()) {
      return;
    }
    const blfx::object_view& v = *next.value();
    touch(v.bytes());
    if (times != nullptr && times->size() < 64) {
      if (auto ns = v.header().timestamp_ns()) {
        times->push_back(*ns);
      }
    }
    blfx::fuzz::decode_and_round_trip(v, options);
  }
}

void read_tail(blfx::reader& r) {
  const blfx::tail_info& tail = r.tail();
  for (const blfx::object& o : tail.objects()) {
    touch(o.view().bytes());
  }
  for (const blfx::comment_attribute& a : tail.comment_attributes()) {
    touch(a.name);
    touch(a.value);
    (void)a.name_utf8();
    (void)a.value_utf8();
    (void)a.name_utf16();
    (void)a.value_utf32();
  }
}

void one_pass(const std::uint8_t* data, std::size_t size, blfx::recovery_mode mode, bool tail_objects,
              bool tail_first) {
  blfx::reader_options ro;
  ro.max_object_size = blfx::fuzz::decode_max_object;  // the round trip relies on it
  ro.max_container_payload = std::size_t{1} << 22;
  ro.recovery = mode;
  ro.return_tail_objects = tail_objects;
  const bool recover = mode == blfx::recovery_mode::recover;
  std::vector<std::byte> bytes(size);
  for (std::size_t i = 0; i < size; ++i) {
    bytes[i] = static_cast<std::byte>(data[i]);
  }
  // The metadata enumeration over its own view of the same bytes: every
  // document's bytes read (a span past its buffer is caught by the
  // sanitizer), at most 100,000 documents.
  {
    auto source = blfx::make_memory_source(bytes);
    std::size_t documents = 0;
    (void)blfx::for_each_metadata(
        *source,
        [&](const blfx::metadata_document& d) {
          blfx::fuzz::touch(d.data);
          return ++documents < 100000;
        },
        ro);
  }
  auto opened = blfx::reader::open(blfx::make_memory_source(std::move(bytes)), ro);
  if (!opened) {
    return;
  }
  blfx::reader r = std::move(opened).value();
  (void)r.info();
  if (tail_first) {
    read_tail(r);
  }
  const blfx::encode_options options = blfx::fuzz::decode_options(size != 0 ? data[size - 1] : 0);
  std::vector<std::uint64_t> times;
  read_some(r, options, max_calls, recover, &times);
  read_tail(r);

  // Seeks: to the times seen, around them and to the ends of the range,
  // through the index (when one was decoded) and exactly; a few objects
  // read after each.
  std::vector<std::uint64_t> targets = {0, 1, UINT64_MAX};
  for (std::size_t i = 0; i < times.size() && i < 4; ++i) {
    targets.push_back(times[i]);
    targets.push_back(times[i] + 1);
  }
  if (!times.empty()) {
    targets.push_back(times.back());
  }
  for (const std::uint64_t t : targets) {
    for (const bool exact : {false, true}) {
      auto sought = r.seek_time(t, blfx::seek_options{exact});
      (void)sought;
      auto peeked = r.peek();
      (void)peeked;
      read_some(r, options, 3, recover, nullptr);
    }
  }
  if (r.rewind()) {
    for (int i = 0; i < 3; ++i) {
      auto skipped = r.skip();
      if (!skipped || !skipped.value()) {
        break;
      }
    }
    read_some(r, options, 64, recover, nullptr);
  }
  read_tail(r);
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  one_pass(data, size, blfx::recovery_mode::strict, false, true);
  one_pass(data, size, blfx::recovery_mode::recover, false, false);
  one_pass(data, size, blfx::recovery_mode::recover, true, true);
  one_pass(data, size, blfx::recovery_mode::strict, true, false);
  return 0;
}
