// Hostile containers (internal: src/format/container_reader.hpp;
// docs/format-notes.md §4, §5). Each test names the file-derived field it
// attacks. Every size from the file is checked against the data end and the
// caps before a buffer is sized from it; a damaged container is refused with
// its own error and, in recovery mode, skipped.
#include "blf_builder.hpp"
#include "container_scan.hpp"

#include "format/zlib_codec.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {

using blfx::errc;
using blfx::recovery_mode;
using blfx::reader_options;
using blfx::test::blf_builder;
using blfx::test::container_options;
using blfx::test::noise;
using blfx::test::pattern;
using blfx::test::scan_containers;
using blfx::test::scan_outcome;

container_options zlib(int level = 6) {
  container_options o;
  o.level = level;
  return o;
}

reader_options recovering() {
  reader_options o;
  o.recovery = recovery_mode::recover;
  return o;
}

reader_options payload_cap(std::size_t cap) {
  reader_options o;
  o.max_container_payload = cap;
  return o;
}

std::vector<std::byte> bytes_of(std::initializer_list<unsigned> v) {
  std::vector<std::byte> out;
  for (const unsigned b : v) {
    out.push_back(static_cast<std::byte>(b));
  }
  return out;
}

// A 16-byte container base header with the given size: "LOBJ", header size
// 16, version 1, osz, type 10.
std::vector<std::byte> base_header(std::uint32_t osz) {
  std::vector<std::byte> h = bytes_of({'L', 'O', 'B', 'J', 16, 0, 1, 0});
  for (int i = 0; i < 4; ++i) {
    h.push_back(static_cast<std::byte>((osz >> (8 * i)) & 0xFF));
  }
  const auto type = bytes_of({10, 0, 0, 0});
  h.insert(h.end(), type.begin(), type.end());
  return h;
}

// The little-endian u32 at `offset` of `bytes`, read by hand.
std::uint32_t u32_at(const std::vector<std::byte>& bytes, std::uint64_t offset) {
  std::uint32_t v = 0;
  for (int i = 3; i >= 0; --i) {
    v = (v << 8) | std::to_integer<std::uint32_t>(bytes[static_cast<std::size_t>(offset) + static_cast<std::size_t>(i)]);
  }
  return v;
}

// One container, then the given error and the end (strict mode).
void expect_one_then(const scan_outcome& out, errc code, std::uint64_t error_offset) {
  ASSERT_FALSE(out.open_error);
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 2u);
  EXPECT_FALSE(out.events[0].is_error);
  ASSERT_TRUE(out.events[1].is_error);
  EXPECT_EQ(out.events[1].error.code, code);
  EXPECT_EQ(out.events[1].error.file_offset, error_offset);
}

// The only event is the given error (strict mode).
void expect_error(const scan_outcome& out, errc code, std::uint64_t error_offset = 144) {
  ASSERT_FALSE(out.open_error);
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 1u);
  ASSERT_TRUE(out.events[0].is_error);
  EXPECT_EQ(out.events[0].error.code, code);
  EXPECT_EQ(out.events[0].error.file_offset, error_offset);
}

// A memory source that counts the bytes read through it and can look at the
// buffer a read is about to fill, before it is filled (on_read), and after a
// read filled it (after_read). Either hook may throw, as a caller's own
// byte_source may.
class probe_source final : public blfx::byte_source {
public:
  explicit probe_source(std::vector<std::byte> bytes) : inner_(blfx::make_memory_source(std::move(bytes))) {}
  std::uint64_t size() const noexcept override { return inner_->size(); }
  blfx::result<void> read_at(std::uint64_t offset, std::span<std::byte> out) override {
    bytes_read += out.size();
    if (on_read) {
      on_read(offset, out);
    }
    auto read = inner_->read_at(offset, out);
    if (read && after_read) {
      after_read(offset, out);
    }
    return read;
  }

  std::uint64_t bytes_read = 0;
  std::function<void(std::uint64_t, std::span<const std::byte>)> on_read;
  std::function<void(std::uint64_t, std::span<const std::byte>)> after_read;

private:
  std::unique_ptr<blfx::byte_source> inner_;
};

}  // namespace

// A container size of 0x7fffffff in a short file: cut by the data end.
TEST(ContainerHostile, Osz7fffffffTruncated) {
  blf_builder b;
  b.container(noise(40, 1));  // osz 72, at 144
  container_options huge;
  huge.object_size = 0x7fffffff;
  b.container(noise(100, 2), huge);
  expect_one_then(scan_containers(b.bytes()), errc::truncated, 144 + 72);
}

// A container size below the 32-byte container header.
TEST(ContainerHostile, OszBelow32) {
  for (const std::uint32_t osz : {0u, 16u, 31u}) {
    SCOPED_TRACE(osz);
    blf_builder b;
    container_options o;
    o.object_size = osz;
    b.container(noise(40, 3), o);
    expect_error(scan_containers(b.bytes()), errc::corrupt_container);

    // In recovery mode it is a damaged header, searched past: the next
    // container is found, and nothing is stepped over by the bad size.
    const auto p = noise(64, 4);
    const std::uint64_t at_next = b.container(p);
    const auto out = scan_containers(b.bytes(), recovering(), 50);
    ASSERT_TRUE(out.ended) << "no end within 50 calls";
    ASSERT_EQ(out.events.size(), 2u);
    EXPECT_EQ(out.events[0].error.code, errc::corrupt_container);
    EXPECT_EQ(out.events[1].file_offset, at_next);
    EXPECT_EQ(out.events[1].payload, p);
  }
}

// A container size smaller than the bytes really written: the payload is
// the first osz - 32 bytes, and the next header is looked for at osz + pad,
// where the rest of the data is: refused there.
TEST(ContainerHostile, OszSmallerThanReal) {
  blf_builder b;
  const auto data = noise(100, 4);
  container_options o;
  o.object_size = 82;  // 50 data bytes, pad 2
  b.container(data, o);
  const auto out = scan_containers(b.bytes());
  expect_one_then(out, errc::corrupt_container, 144 + 84);
  EXPECT_EQ(out.events[0].payload, std::vector<std::byte>(data.begin(), data.begin() + 50));

  // The same for a zlib container: its stream is cut short.
  blf_builder z;
  const auto stream = blfx::test::zlib_compress(noise(3000, 5), 6);
  container_options oz = zlib();
  oz.object_size = static_cast<std::uint32_t>(32 + stream.size() - 10);
  z.container(noise(3000, 5), oz);
  const auto outz = scan_containers(z.bytes());
  ASSERT_GE(outz.events.size(), 1u);
  ASSERT_TRUE(outz.events[0].is_error);
  EXPECT_EQ(outz.events[0].error.code, errc::corrupt_container);
  EXPECT_EQ(outz.events[0].error.file_offset, 144u);
}

// Methods other than 0 and 2 are refused, not guessed.
TEST(ContainerHostile, UnknownMethod) {
  for (const std::uint16_t method : {std::uint16_t{1}, std::uint16_t{3}, std::uint16_t{0xFFFF}}) {
    SCOPED_TRACE(method);
    blf_builder b;
    container_options o;
    o.method = method;
    b.container(noise(40, 6), o);
    expect_error(scan_containers(b.bytes()), errc::unsupported_compression);
  }
}

// Method 0 on a zlib stream: the stream's bytes are the stored payload, and
// the declared (uncompressed) length disagrees with them.
TEST(ContainerHostile, Method0OnZlibBytes) {
  const auto payload = pattern(4000, 7);
  const auto stream = blfx::test::zlib_compress(payload, 6);
  blf_builder b;
  container_options o = zlib();
  o.method = 0;
  b.container(payload, o);
  const auto out = scan_containers(b.bytes());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 1u);
  ASSERT_FALSE(out.events[0].is_error);
  EXPECT_EQ(out.events[0].payload, stream);
  EXPECT_TRUE(out.events[0].length_mismatch);
}

// Method 2 on stored bytes: not a zlib stream.
TEST(ContainerHostile, Method2OnStoredBytes) {
  blf_builder b;
  container_options o;
  o.method = 2;
  b.container(noise(100, 8), o);
  expect_error(scan_containers(b.bytes()), errc::corrupt_container);
}

// A declared length that disagrees with the stream: shorter (the stream
// holds more), longer (it ends first), and far above the default cap.
TEST(ContainerHostile, DeclaredLengthWrong) {
  const auto payload = pattern(4096, 9);
  for (const std::uint32_t declared : {1000u, 200000u, 0xFFFFFFF0u}) {
    SCOPED_TRACE(declared);
    blf_builder b;
    container_options o = zlib();
    o.declared_length = declared;
    b.container(payload, o);
    expect_error(scan_containers(b.bytes()), errc::corrupt_container);
  }
  // With the cap lowered below the declared length.
  blf_builder b;
  container_options o = zlib();
  o.declared_length = 200000;
  b.container(payload, o);
  expect_error(scan_containers(b.bytes(), payload_cap(1024)), errc::corrupt_container);
}

// A stored payload above the payload cap, in a complete file.
TEST(ContainerHostile, StoredPayloadAboveCap) {
  blf_builder b;
  b.container(noise(2048, 10));
  expect_error(scan_containers(b.bytes(), payload_cap(1024)), errc::corrupt_container);
  // At the cap exactly: read.
  blf_builder ok;
  ok.container(noise(1024, 10));
  const auto out = scan_containers(ok.bytes(), payload_cap(1024));
  ASSERT_EQ(out.events.size(), 1u);
  EXPECT_FALSE(out.events[0].is_error);
}

// Compressed input above 2 x cap + 1024, with a declared length within the
// cap, in a complete file: a valid stream of 1000 bytes followed by zero
// bytes up to 3073, which would read correctly without the cap. At 3072
// exactly it is read.
TEST(ContainerHostile, CompressedInputAboveCap) {
  const auto payload = pattern(1000, 11);
  const auto stream = blfx::test::zlib_compress(payload, 6);
  ASSERT_LT(stream.size(), 3072u);
  for (const std::size_t compressed : {std::size_t{3073}, std::size_t{3072}}) {
    SCOPED_TRACE(compressed);
    blf_builder b;
    container_options o = zlib();
    o.after_data.assign(compressed - stream.size(), std::byte{0});
    b.container(payload, o);
    const auto out = scan_containers(b.bytes(), payload_cap(1024));
    if (compressed > 3072) {
      expect_error(out, errc::corrupt_container);
    } else {
      ASSERT_EQ(out.events.size(), 1u);
      ASSERT_FALSE(out.events[0].is_error);
      EXPECT_EQ(out.events[0].payload, payload);
    }
  }
}

// A declared length above the cap, with a stream that really holds that much.
TEST(ContainerHostile, DeclaredLengthAboveCap) {
  blf_builder b;
  b.container(pattern(2048, 12), zlib());
  expect_error(scan_containers(b.bytes(), payload_cap(1024)), errc::corrupt_container);
}

// The compressed-input cap is computed without wrapping: with the largest
// payload cap, 2 x cap + 1024 saturates instead of wrapping to 1022, so a
// container whose compressed bytes exceed 1022 is still read.
TEST(ContainerHostile, HugeCapDoesNotWrap) {
  const auto payload = noise(2000, 13);
  ASSERT_GT(blfx::test::zlib_compress(payload, 1).size(), 1022u);
  blf_builder b;
  b.container(payload, zlib(1));
  const auto out = scan_containers(b.bytes(), payload_cap(std::numeric_limits<std::size_t>::max()));
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 1u);
  ASSERT_FALSE(out.events[0].is_error);
  EXPECT_EQ(out.events[0].payload, payload);
  EXPECT_EQ(blfx::detail::compressed_cap(std::numeric_limits<std::uint64_t>::max()),
            std::numeric_limits<std::uint64_t>::max());
  EXPECT_EQ(blfx::detail::compressed_cap(1024), 3072u);
}

// Flipped bytes early (header, first data) and late (data end, checksum) in
// a zlib stream.
TEST(ContainerHostile, FlippedZlibBytes) {
  const auto payload = pattern(5000, 14);
  const auto stream = blfx::test::zlib_compress(payload, 6);
  ASSERT_GT(stream.size(), 20u);
  for (const std::size_t at : {std::size_t{0}, std::size_t{1}, std::size_t{2}, std::size_t{5}, stream.size() - 6,
                               stream.size() - 4, stream.size() - 1}) {
    SCOPED_TRACE(at);
    auto damaged = stream;
    damaged[at] ^= std::byte{0xFF};
    blf_builder b;
    container_options o;
    o.method = 2;
    o.declared_length = static_cast<std::uint32_t>(payload.size());
    o.data = damaged;
    b.container({}, o);
    expect_error(scan_containers(b.bytes()), errc::corrupt_container);
  }
}

// Bytes after the stream's end inside the container: non-zero is refused,
// zero is accepted.
TEST(ContainerHostile, NonZeroAfterStreamEnd) {
  const auto payload = pattern(3000, 15);
  {
    blf_builder b;
    container_options o = zlib();
    o.after_data = bytes_of({0, 0, 1});
    b.container(payload, o);
    expect_error(scan_containers(b.bytes()), errc::corrupt_container);
  }
  {
    blf_builder b;
    container_options o = zlib();
    o.after_data = bytes_of({0, 0, 0, 0, 0});
    b.container(payload, o);
    const auto out = scan_containers(b.bytes());
    ASSERT_EQ(out.events.size(), 1u);
    ASSERT_FALSE(out.events[0].is_error);
    EXPECT_EQ(out.events[0].payload, payload);
  }
}

// A zlib stream that fills its declared length but whose end (its last 1 to
// 4 checksum bytes) is cut off by a container size that is too small: refused
// with its own message, not "ends before the declared length".
TEST(ContainerHostile, ZlibEndCutMessage) {
  const auto payload = pattern(1000, 23);
  const auto stream = blfx::test::zlib_compress(payload, 6);
  for (std::size_t cut = 1; cut <= 4; ++cut) {
    SCOPED_TRACE(cut);
    blf_builder b;
    container_options o;
    o.method = 2;
    o.declared_length = 1000;
    o.data = std::vector<std::byte>(stream.begin(), stream.end() - static_cast<std::ptrdiff_t>(cut));
    b.container({}, o);
    const auto out = scan_containers(b.bytes());
    expect_error(out, errc::corrupt_container);
    ASSERT_FALSE(out.events.empty());
    const std::string& message = out.events[0].error.message;
    EXPECT_NE(message.find("fills the declared length but its end is cut off"), std::string::npos) << message;
  }
}

// A zlib container that declares length 0 and whose stream is empty or cut
// anywhere before its end: refused, and the message does not claim the
// stream "fills the declared length" (it fills nothing; it is only cut off).
TEST(ContainerHostile, ZlibEndCutDeclaredZeroMessage) {
  const auto stream = blfx::test::zlib_compress(std::span<const std::byte>{}, 6);
  ASSERT_GT(stream.size(), 2u);
  for (std::size_t keep = 0; keep < stream.size(); ++keep) {
    SCOPED_TRACE(keep);
    blf_builder b;
    container_options o;
    o.method = 2;
    o.declared_length = 0;
    o.data = std::vector<std::byte>(stream.begin(), stream.begin() + static_cast<std::ptrdiff_t>(keep));
    b.container({}, o);
    const auto out = scan_containers(b.bytes());
    expect_error(out, errc::corrupt_container);
    ASSERT_FALSE(out.events.empty());
    const std::string& message = out.events[0].error.message;
    EXPECT_EQ(message.find("fills the declared length"), std::string::npos) << message;
    EXPECT_NE(message.find("cut off before its end"), std::string::npos) << message;
  }
}

// 1 to 15 bytes after the last container that are not all zero: a cut file.
TEST(ContainerHostile, TrailingNonZero1to15) {
  for (std::size_t n = 1; n <= 15; ++n) {
    SCOPED_TRACE(n);
    blf_builder b;
    b.container(noise(64, 16));  // osz 96, no pad
    b.zeros(n - 1);
    b.raw(bytes_of({0x01}));
    expect_one_then(scan_containers(b.bytes()), errc::truncated, 144 + 96);
  }
}

// 16 or more bytes after the last container that are not a container header.
TEST(ContainerHostile, TrailingGarbageNotAContainer) {
  blf_builder b;
  b.container(noise(64, 17));
  b.raw(noise(16, 18));
  expect_one_then(scan_containers(b.bytes()), errc::corrupt_container, 144 + 96);
}

// A bad signature, header size or type where a container must start.
TEST(ContainerHostile, NotAContainerHeader) {
  container_options sig;
  sig.signature = "LOBX";
  container_options hs;
  hs.header_size = 32;
  container_options type;
  type.type = 200;
  for (const auto& o : {sig, hs, type}) {
    blf_builder b;
    b.container(noise(40, 19), o);
    expect_error(scan_containers(b.bytes()), errc::corrupt_container);
  }
}

// The file cut at every length, from the header's end to its full size. A
// cut at a container's end, inside or after its pad, ends cleanly with every
// container before it; any other cut delivers the containers before it and
// then reports errc::truncated (docs/format-notes.md §4).
TEST(ContainerHostile, CutAtEveryLength) {
  blf_builder b;
  struct span_t {
    std::uint64_t offset, end, padded;  // the container's start, its end, its pad's end
  };
  std::vector<span_t> cs;
  const std::vector<std::vector<std::byte>> payloads = {noise(55, 20), pattern(700, 21), noise(30, 22)};
  for (std::size_t i = 0; i < payloads.size(); ++i) {
    const std::uint64_t off = b.container(payloads[i], i == 1 ? zlib() : container_options{});
    cs.push_back({off, off + u32_at(b.bytes(), off + 8), b.size()});
  }
  // The first and last containers (osz 87 and 62) have pads of 3 and 2 bytes.
  ASSERT_EQ(cs[0].padded - cs[0].end, 3u);
  ASSERT_EQ(cs[2].padded - cs[2].end, 2u);
  const auto& full = b.bytes();
  for (std::uint64_t len = 144; len <= full.size(); ++len) {
    SCOPED_TRACE(len);
    const std::vector<std::byte> cut(full.begin(), full.begin() + static_cast<std::ptrdiff_t>(len));
    std::size_t whole = 0;  // containers that end at or before len
    bool clean = len == 144;
    for (const auto& c : cs) {
      if (c.end <= len) {
        ++whole;
      }
      if (len >= c.end && len <= c.padded) {
        clean = true;  // at the container's end, in its pad, or at its pad's end
      }
    }
    const auto out = scan_containers(cut);
    ASSERT_TRUE(out.ended);
    EXPECT_EQ(out.containers(), whole);
    if (clean) {
      EXPECT_TRUE(out.errors().empty());
    } else {
      ASSERT_EQ(out.errors().size(), 1u);
      EXPECT_EQ(out.errors()[0], errc::truncated);
      EXPECT_TRUE(out.events.back().is_error);
    }
  }
}

// ---------------------------------------------------------------------------
// Recovery mode: a damaged container is reported and skipped, the scan moves
// strictly forward and ends.
// ---------------------------------------------------------------------------

// Garbage where a container should start: strict mode stops there; recovery
// mode reports it and finds the next container.
TEST(ContainerRecovery, CorruptHeaderSkipsToNext) {
  blf_builder b;
  const auto p1 = noise(40, 30);
  const auto p2 = noise(60, 31);
  b.container(p1);              // osz 72 at 144
  b.raw(noise(37, 32));         // at 216
  b.container(p2);              // at 253
  expect_one_then(scan_containers(b.bytes()), errc::corrupt_container, 216);

  const auto out = scan_containers(b.bytes(), recovering());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 3u);
  EXPECT_EQ(out.events[0].payload, p1);
  ASSERT_TRUE(out.events[1].is_error);
  EXPECT_EQ(out.events[1].error.code, errc::corrupt_container);
  EXPECT_EQ(out.events[1].error.file_offset, 216u);
  EXPECT_EQ(out.events[2].file_offset, 253u);
  EXPECT_EQ(out.events[2].payload, p2);
}

// A container size beyond the data end in the middle of a file: strict mode
// reports a cut file; recovery mode searches on from the next byte and reads
// the containers after it. The number of calls is bounded so that a search
// that does not move forward fails here instead of hanging.
TEST(ContainerRecovery, OszBeyondDataEndThenGood) {
  blf_builder b;
  const auto pa = noise(40, 33);
  const auto pc = noise(50, 34);
  const auto pd = pattern(900, 35);
  b.container(pa);  // at 144, osz 72
  container_options huge;
  huge.object_size = 0x7fffffff;
  b.container(noise(100, 36), huge);  // at 216, 132 bytes
  const std::uint64_t at_c = b.container(pc);
  b.container(pd, zlib());
  ASSERT_EQ(at_c, 216u + 132);

  expect_one_then(scan_containers(b.bytes()), errc::truncated, 216);

  const auto out = scan_containers(b.bytes(), recovering(), 50);
  ASSERT_TRUE(out.ended) << "no end within 50 calls";
  ASSERT_EQ(out.events.size(), 4u);
  EXPECT_EQ(out.events[0].payload, pa);
  ASSERT_TRUE(out.events[1].is_error);
  EXPECT_EQ(out.events[1].error.code, errc::corrupt_container);
  EXPECT_EQ(out.events[1].error.file_offset, 216u);
  EXPECT_EQ(out.events[2].file_offset, at_c);
  EXPECT_EQ(out.events[2].payload, pc);
  EXPECT_EQ(out.events[3].payload, pd);
}

// When no container follows, a size beyond the data end is a cut file in
// recovery mode too.
TEST(ContainerRecovery, OszBeyondDataEndAtEndTruncated) {
  blf_builder b;
  b.container(noise(40, 37));
  container_options huge;
  huge.object_size = 0x7fffffff;
  b.container(noise(100, 38), huge);
  const auto out = scan_containers(b.bytes(), recovering(), 50);
  expect_one_then(out, errc::truncated, 216);
}

// A container that frames correctly but whose payload fails is stepped over
// by its size, never searched byte by byte: each container is inflated once,
// even when the bad payload holds what looks like a container header.
TEST(ContainerRecovery, BadPayloadSteppedOverByOsz) {
  const auto pa = pattern(3000, 40);
  const auto pc = pattern(4000, 41);
  // A fake container inside the bad one's data: a valid-looking header of
  // size 48 with method 2, then 16 bytes that are no zlib stream.
  auto fake = base_header(48);
  const auto fake_rest = bytes_of({2, 0, 0, 0, 0, 0, 0, 0, 100, 0, 0, 0, 0, 0, 0, 0});
  fake.insert(fake.end(), fake_rest.begin(), fake_rest.end());
  const auto junk = noise(16, 42);
  fake.insert(fake.end(), junk.begin(), junk.end());
  ASSERT_EQ(fake.size(), 48u);

  blf_builder b;
  b.container(pa, zlib());
  container_options bad;
  bad.method = 2;
  bad.declared_length = 100;
  bad.data = fake;
  const std::uint64_t at_bad = b.container({}, bad);
  b.container(pc, zlib());

  const std::uint64_t strict_before = blfx::detail::inflate_call_count();
  expect_one_then(scan_containers(b.bytes()), errc::corrupt_container, at_bad);
  EXPECT_EQ(blfx::detail::inflate_call_count() - strict_before, 2u);

  const std::uint64_t before = blfx::detail::inflate_call_count();
  const auto out = scan_containers(b.bytes(), recovering(), 50);
  const std::uint64_t inflated = blfx::detail::inflate_call_count() - before;
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 3u);
  EXPECT_EQ(out.events[0].payload, pa);
  ASSERT_TRUE(out.events[1].is_error);
  EXPECT_EQ(out.events[1].error.code, errc::corrupt_container);
  EXPECT_EQ(out.events[1].error.file_offset, at_bad);
  EXPECT_EQ(out.events[2].payload, pc);
  EXPECT_EQ(inflated, 3u);
}

// An unknown method is a payload failure too: stepped over in recovery mode.
TEST(ContainerRecovery, UnknownMethodSteppedOver) {
  blf_builder b;
  container_options m1;
  m1.method = 1;
  const auto p = noise(80, 43);
  b.container(noise(40, 44), m1);
  b.container(p);
  const auto out = scan_containers(b.bytes(), recovering(), 50);
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 2u);
  ASSERT_TRUE(out.events[0].is_error);
  EXPECT_EQ(out.events[0].error.code, errc::unsupported_compression);
  EXPECT_EQ(out.events[1].payload, p);
}

// The search reads the file in chunks; a container header across a chunk
// edge is still found (the search from 217 reads 4096 bytes up to 4313; the
// next container starts at 4305, 8 bytes before that edge).
TEST(ContainerRecovery, SearchFindsHeaderAcrossChunkEdge) {
  blf_builder b;
  b.container(noise(40, 45));     // at 144, osz 72
  b.raw(noise(4305 - 216, 46));   // garbage from 216
  const auto p = noise(64, 47);
  ASSERT_EQ(b.container(p), 4305u);
  const auto out = scan_containers(b.bytes(), recovering(), 50);
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 3u);
  EXPECT_EQ(out.events[1].error.file_offset, 216u);
  EXPECT_EQ(out.events[2].file_offset, 4305u);
  EXPECT_EQ(out.events[2].payload, p);
}

// The step budget: 64 back-to-back container headers whose sizes all run
// past the data end. Each is reported once, the last as a cut file; the scan
// ends within one call per header.
//
// Positions, worked by hand: the headers lie at 144 + 16k (k = 0..63), the
// file ends at 144 + 1024 = 1168. Call k (k < 63) examines its own header
// (1) and searches from 145 + 16k to the next header at 160 + 16k, examining
// the 15 positions between them (the hit itself is examined by the next
// call): 16 per call, 63 x 16 = 1008. Call 63 examines 1152 (1); its search
// from 1153 has 15 bytes left, fewer than a header, so it examines nothing
// and the size past the end is a cut file. 1008 + 1 = 1009: each of
// 144..1152 exactly once.
TEST(ContainerRecovery, StepBudget) {
  blf_builder b;
  for (int i = 0; i < 64; ++i) {
    b.raw(base_header(0x7fffffff));
  }
  ASSERT_EQ(b.size(), 1168u);
  const auto out = scan_containers(b.bytes(), recovering(), 64 + 2);
  ASSERT_TRUE(out.ended) << "no end within 66 calls";
  ASSERT_EQ(out.events.size(), 64u);
  for (std::size_t i = 0; i < 63; ++i) {
    EXPECT_EQ(out.events[i].error.code, errc::corrupt_container);
    EXPECT_EQ(out.events[i].error.file_offset, 144u + 16 * i);
  }
  EXPECT_EQ(out.events[63].error.code, errc::truncated);
  EXPECT_EQ(out.positions, 1009u);
}

// A wrong container size that still lies inside the file hides the
// containers inside its span: the scan steps over it by that size and never
// searches inside it. A documented limitation (docs/format-notes.md §5). Zlib: the bytes after the stream's end are not
// zero, so the container is refused; strict mode stops there, recovery mode
// skips to the container after the span, and the container inside it is
// lost.
TEST(ContainerRecovery, WrongInFileOszHidesContainersInsideZlib) {
  const auto pa = pattern(600, 80);
  const auto pb = noise(50, 81);
  const auto pc = noise(70, 82);
  blf_builder b;
  const std::uint64_t at_a = b.container(pa, zlib());
  b.container(pb);
  const std::uint64_t at_c = b.container(pc);
  b.put_u32(at_a + 8, static_cast<std::uint32_t>(at_c - at_a));  // A's size now spans B

  expect_error(scan_containers(b.bytes()), errc::corrupt_container, at_a);

  const auto out = scan_containers(b.bytes(), recovering(), 50);
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 2u);
  ASSERT_TRUE(out.events[0].is_error);
  EXPECT_EQ(out.events[0].error.code, errc::corrupt_container);
  EXPECT_EQ(out.events[0].error.file_offset, at_a);
  EXPECT_EQ(out.events[1].file_offset, at_c);
  EXPECT_EQ(out.events[1].payload, pc);
}

// The same with a stored container: its payload is whatever its size spans,
// so the container inside becomes part of it, with no error in either mode;
// only the length mismatch is flagged.
TEST(ContainerRecovery, WrongInFileOszHidesContainersInsideStored) {
  const auto pa = noise(55, 83);  // osz 87, pad 3
  const auto pb = noise(50, 84);
  const auto pc = noise(70, 85);
  blf_builder b;
  const std::uint64_t at_a = b.container(pa);
  const std::uint64_t at_b = b.container(pb);
  const std::uint64_t at_c = b.container(pc);
  b.put_u32(at_a + 8, static_cast<std::uint32_t>(at_c - at_a));
  const std::vector<std::byte> swallowed(b.bytes().begin() + static_cast<std::ptrdiff_t>(at_a + 32),
                                         b.bytes().begin() + static_cast<std::ptrdiff_t>(at_c));
  ASSERT_EQ(at_b, at_a + 87 + 3);

  for (const auto& options : {reader_options{}, recovering()}) {
    SCOPED_TRACE(options.recovery == recovery_mode::recover ? "recover" : "strict");
    const auto out = scan_containers(b.bytes(), options, 50);
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.events.size(), 2u);
    EXPECT_TRUE(out.errors().empty());
    EXPECT_EQ(out.events[0].file_offset, at_a);
    EXPECT_EQ(out.events[0].payload, swallowed);
    EXPECT_TRUE(out.events[0].length_mismatch);
    EXPECT_EQ(out.events[1].file_offset, at_c);
    EXPECT_EQ(out.events[1].payload, pc);
  }
}

// "LOBJ" at every 4th byte of a 64 KiB region, so every 16 bytes
// there start with the signature but none is a container header (its header
// size field reads "LO"). Recovery mode searches through the region once and
// finds the container after it, and reads no more than three times the
// file's bytes (the search's read bound: windows overlap by 15 bytes, so it
// reads each byte about once).
//
// Positions, worked by hand: 144 (A, stepped over to 216; 145..215 are never
// examined), 216 (no header: its size field reads "LO"), the search from 217
// examining every position up to 65751, the one before C (65751 - 217 + 1 =
// 65535: no position before C holds a header, and the windows follow each
// other without a gap), then 65752 (C), whose end is the data end. 1 + 1 +
// 65535 + 1 = 65538.
TEST(ContainerRecovery, LobjAtEveryFourthByte) {
  const auto pa = noise(40, 86);
  const auto pc = noise(64, 87);
  blf_builder b;
  b.container(pa);  // at 144, osz 72
  const auto lobj = bytes_of({'L', 'O', 'B', 'J'});
  for (int i = 0; i < 16384; ++i) {
    b.raw(lobj);
  }
  const std::uint64_t at_c = b.container(pc);
  ASSERT_EQ(at_c, 216u + 65536);

  probe_source source(b.bytes());
  const auto out = blfx::test::scan_source(source, 144, recovering(), 10);
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 3u);
  EXPECT_EQ(out.events[0].payload, pa);
  ASSERT_TRUE(out.events[1].is_error);
  EXPECT_EQ(out.events[1].error.code, errc::corrupt_container);
  EXPECT_EQ(out.events[1].error.file_offset, 216u);
  EXPECT_EQ(out.events[2].file_offset, at_c);
  EXPECT_EQ(out.events[2].payload, pc);
  EXPECT_EQ(out.positions, 65538u);
  EXPECT_LE(source.bytes_read, 3 * b.size());
}

// The search keeps its window across calls: 65536 back-to-back container
// headers whose size (16) is below 32, each found by the search from the one
// before it, cost one read of each header (16 bytes) plus the windows, not a
// fresh 4096-byte window per header (which would read 256 MiB here).
TEST(ContainerRecovery, SearchWindowKeptAcrossCalls) {
  constexpr int count = 65536;
  blf_builder b;
  const auto h = base_header(16);
  for (int i = 0; i < count; ++i) {
    b.raw(h);
  }
  const auto p = noise(64, 88);
  const std::uint64_t at_p = b.container(p);

  probe_source source(b.bytes());
  const auto out = blfx::test::scan_source(source, 144, recovering(), count + 10);
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), static_cast<std::size_t>(count) + 1);
  EXPECT_EQ(out.errors().size(), static_cast<std::size_t>(count));
  EXPECT_EQ(out.events.back().file_offset, at_p);
  EXPECT_EQ(out.events.back().payload, p);
  EXPECT_LE(source.bytes_read, 3 * b.size());
}

// Sizing a payload buffer costs nothing in proportion to the size: nothing
// is zero-filled, so recovery over failing containers that each declare a
// large length costs O(file size) plus one inflate per container
// (docs/format-notes.md §5). Seen from the source: the buffer handed to the last read still
// holds what the first read wrote, through an empty container and a failing
// zlib container declaring the same length in between (a zero-fill on
// either would have cleared it).
TEST(ContainerRecovery, PayloadBufferNotZeroFilled) {
  constexpr std::size_t n = 4096;
  const std::vector<std::byte> a5(n, std::byte{0xA5});
  blf_builder b;
  b.container(a5);
  b.container({});
  container_options bad;
  bad.method = 2;
  bad.declared_length = static_cast<std::uint32_t>(n);
  bad.data = std::vector<std::byte>(64, std::byte{0});  // compression method 0: refused before any output
  const std::uint64_t at_bad = b.container({}, bad);
  const auto last = noise(n, 89);
  const std::uint64_t at_last = b.container(last);

  probe_source source(b.bytes());
  bool seen = false;
  bool stale = false;
  source.on_read = [&](std::uint64_t offset, std::span<const std::byte> out) {
    if (offset == at_last + 32 && out.size() == n) {
      seen = true;
      stale = std::all_of(out.begin(), out.end(), [](std::byte x) { return x == std::byte{0xA5}; });
    }
  };
  const auto out = blfx::test::scan_source(source, 144, recovering(), 10);
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.events.size(), 4u);
  EXPECT_EQ(out.events[0].payload, a5);
  EXPECT_TRUE(out.events[1].payload.empty());
  ASSERT_TRUE(out.events[2].is_error);
  EXPECT_EQ(out.events[2].error.file_offset, at_bad);
  EXPECT_EQ(out.events[3].payload, last);
  ASSERT_TRUE(seen);
  EXPECT_TRUE(stale) << "the payload buffer was filled before the last read";
}

// A caller's exception thrown out of a search's read (a throwing byte_source,
// or an allocation failure while the failure is reported) leaves no window
// behind: the window is valid only after a read filled it. Garbage at 144,
// containers at 1000 and 4800; the search's first 4096-byte read throws once,
// before the source filled the buffer or after. Calling next() again reports
// the garbage again and finds the container at 1000 (a stale window would
// scan bytes that were never read from its start: the container at 1000 is
// then lost, or reported at the wrong offset).
namespace {

struct read_thrown {};

void expect_search_window_dropped(bool fill_first) {
  const auto pa = noise(64, 95);
  const auto pb = noise(64, 96);
  blf_builder b;
  b.raw(noise(1000 - 144, 97));
  const std::uint64_t at_a = b.container(pa);
  ASSERT_EQ(at_a, 1000u);
  b.raw(noise(4800 - static_cast<std::size_t>(b.size()), 98));
  const std::uint64_t at_b = b.container(pb);
  ASSERT_EQ(at_b, 4800u);

  probe_source source(b.bytes());
  bool thrown = false;
  const auto hook = [&](std::uint64_t, std::span<const std::byte> out) {
    if (!thrown && out.size() == 4096) {
      thrown = true;
      throw read_thrown{};
    }
  };
  if (fill_first) {
    source.after_read = hook;
  } else {
    source.on_read = hook;
  }
  auto opened = blfx::detail::container_reader::open(source, 144, source.size(), recovering());
  ASSERT_TRUE(opened.has_value());
  auto& reader = opened.value();
  EXPECT_THROW((void)reader.next(), read_thrown);
  ASSERT_TRUE(thrown);

  const auto r1 = reader.next();  // the garbage again, searched again
  ASSERT_FALSE(r1.has_value());
  EXPECT_EQ(r1.error().code, errc::corrupt_container);
  EXPECT_EQ(r1.error().file_offset, 144u);
  const auto ra = reader.next();
  ASSERT_TRUE(ra.has_value() && ra.value().has_value());
  EXPECT_EQ(ra.value()->file_offset, at_a);
  EXPECT_TRUE(std::equal(ra.value()->payload.begin(), ra.value()->payload.end(), pa.begin(), pa.end()));
  const auto r2 = reader.next();  // the garbage after A (osz 96, no pad)
  ASSERT_FALSE(r2.has_value());
  EXPECT_EQ(r2.error().file_offset, at_a + 96);
  const auto rb = reader.next();
  ASSERT_TRUE(rb.has_value() && rb.value().has_value());
  EXPECT_EQ(rb.value()->file_offset, at_b);
  const auto end = reader.next();
  ASSERT_TRUE(end.has_value());
  EXPECT_FALSE(end.value().has_value());
}

}  // namespace

TEST(ContainerRecovery, SearchWindowDroppedWhenReadThrowsBeforeFill) {
  expect_search_window_dropped(false);
}

TEST(ContainerRecovery, SearchWindowDroppedWhenReadThrowsAfterFill) {
  expect_search_window_dropped(true);
}

// positions_examined() counts each position once, also when a search read
// throws and the caller calls next() again: the retry examines the offset
// and the search's earlier windows again but counts none twice. 16000 bytes
// of garbage after the header, recovery mode, the source throwing 0, 1 or 3
// times on the read of the search's second window (at 145 + 4081: the first
// window, from 145, examines 4081 positions), so each retry reads the first
// window again and examines it again: the count is the same each time
// (15985: every position from 144 to 16144 - 16 = 16128, the last with 16
// bytes after it, once).
TEST(ContainerRecovery, PositionsCountedOnceAcrossThrows) {
  blf_builder b;
  b.raw(noise(16000, 99));
  for (const int throws : {0, 1, 3}) {
    SCOPED_TRACE(throws);
    probe_source source(b.bytes());
    constexpr std::uint64_t second_window = 145 + 4081;
    int left = throws;
    source.on_read = [&](std::uint64_t offset, std::span<const std::byte> out) {
      if (offset == second_window && out.size() == 4096 && left > 0) {
        --left;
        throw read_thrown{};
      }
    };
    auto opened = blfx::detail::container_reader::open(source, 144, source.size(), recovering());
    ASSERT_TRUE(opened.has_value());
    auto& reader = opened.value();
    for (int i = 0; i < throws; ++i) {
      EXPECT_THROW((void)reader.next(), read_thrown);
    }
    EXPECT_EQ(left, 0);
    const auto r = reader.next();
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, errc::corrupt_container);
    EXPECT_EQ(r.error().file_offset, 144u);
    const auto end = reader.next();
    ASSERT_TRUE(end.has_value());
    EXPECT_FALSE(end.value().has_value());
    EXPECT_EQ(reader.positions_examined(), 15985u);
  }
}

// A search hit is counted by the call that reads it, not by the search that
// found it. A damaged byte at 144, a container at 145: the first call
// examines 144 and searches from 145, whose fresh window holds the header at
// its first position, so the search examines nothing before the hit and the
// count after that call is 1 (144 alone). The next call reads the container
// at 145 and counts it: 2, each of 144 and 145 once.
TEST(ContainerRecovery, SearchHitAtWindowStartCountedByNextCall) {
  blf_builder b;
  b.raw(bytes_of({1}));
  const auto p = noise(40, 100);
  ASSERT_EQ(b.container(p), 145u);  // osz 72, no pad: ends at 217, the data end

  auto source = blfx::make_memory_source(b.bytes());
  auto opened = blfx::detail::container_reader::open(*source, 144, source->size(), recovering());
  ASSERT_TRUE(opened.has_value());
  auto& reader = opened.value();
  const auto r1 = reader.next();
  ASSERT_FALSE(r1.has_value());
  EXPECT_EQ(r1.error().code, errc::corrupt_container);
  EXPECT_EQ(r1.error().file_offset, 144u);
  EXPECT_EQ(reader.positions_examined(), 1u);
  const auto r2 = reader.next();
  ASSERT_TRUE(r2.has_value() && r2.value().has_value());
  EXPECT_EQ(r2.value()->file_offset, 145u);
  EXPECT_TRUE(std::equal(r2.value()->payload.begin(), r2.value()->payload.end(), p.begin(), p.end()));
  EXPECT_EQ(reader.positions_examined(), 2u);
  const auto end = reader.next();
  ASSERT_TRUE(end.has_value());
  EXPECT_FALSE(end.value().has_value());
  EXPECT_EQ(reader.positions_examined(), 2u);
}

// A retry whose counted range straddles the count's mark. Garbage at 144, a
// damaged container header H at 244 (size 16, below 32), garbage, a container
// C at 5000 (osz 96, the file ends at 5096). Worked by hand, the count after
// each call:
// - call 1 examines 144, then searches from 145: the window 145..4240 (4096
//   bytes) finds H at 244 after examining 145..243 (99): 100. H itself is
//   counted by call 2.
// - call 2 examines 244 (101); H's size is below 32, so it searches from 245
//   in the kept window, examining 245..4225 (3981, up to the window's last
//   position with 16 bytes after it): 4082. The read of the next window, at
//   4226, throws.
// - call 3 (the retry) examines 244 again (not counted) and searches from
//   245 with no window (the throw dropped it): the window 245..4340 examines
//   245..4325, a range that starts below the mark (4226) and ends above it,
//   of which 4226..4325 (100) are new: 4182; the window from 4326 finds C at
//   5000 after 4326..4999 (674): 4856.
// - call 4 reads C: 4857, each of 144..5000 once; call 5 ends the scan.
TEST(ContainerRecovery, RetryRangeStraddlesTheCountMark) {
  blf_builder b;
  b.raw(noise(100, 101));
  b.raw(base_header(16));  // H at 244
  b.raw(noise(5000 - 260, 102));
  const auto p = noise(64, 103);
  ASSERT_EQ(b.container(p), 5000u);
  ASSERT_EQ(b.size(), 5096u);

  probe_source source(b.bytes());
  int throws = 0;
  source.on_read = [&](std::uint64_t offset, std::span<const std::byte>) {
    if (offset == 4226 && throws == 0) {
      ++throws;
      throw read_thrown{};
    }
  };
  auto opened = blfx::detail::container_reader::open(source, 144, source.size(), recovering());
  ASSERT_TRUE(opened.has_value());
  auto& reader = opened.value();

  const auto r1 = reader.next();
  ASSERT_FALSE(r1.has_value());
  EXPECT_EQ(r1.error().code, errc::corrupt_container);
  EXPECT_EQ(r1.error().file_offset, 144u);
  EXPECT_EQ(reader.positions_examined(), 100u);

  EXPECT_THROW((void)reader.next(), read_thrown);
  ASSERT_EQ(throws, 1);
  EXPECT_EQ(reader.positions_examined(), 4082u);

  const auto r3 = reader.next();
  ASSERT_FALSE(r3.has_value());
  EXPECT_EQ(r3.error().code, errc::corrupt_container);
  EXPECT_EQ(r3.error().file_offset, 244u);
  EXPECT_EQ(r3.error().message, "container size 16 is below 32");
  EXPECT_EQ(reader.positions_examined(), 4856u);

  const auto r4 = reader.next();
  ASSERT_TRUE(r4.has_value() && r4.value().has_value());
  EXPECT_EQ(r4.value()->file_offset, 5000u);
  EXPECT_TRUE(std::equal(r4.value()->payload.begin(), r4.value()->payload.end(), p.begin(), p.end()));
  EXPECT_EQ(reader.positions_examined(), 4857u);
  const auto end = reader.next();
  ASSERT_TRUE(end.has_value());
  EXPECT_FALSE(end.value().has_value());
  EXPECT_EQ(reader.positions_examined(), 4857u);
}

// A reader moved from after a search keeps no window it no longer holds: its
// next search reads the file again and finds what a fresh search would.
TEST(ContainerRecovery, MovedFromReaderSearchesAgain) {
  blf_builder b;
  const auto pa = noise(40, 90);
  const auto pb = noise(50, 91);
  const auto pc = noise(60, 92);
  b.container(pa);                       // at 144
  const std::uint64_t at_g1 = b.size();
  b.raw(noise(37, 93));
  b.container(pb);
  const std::uint64_t at_g2 = b.size();
  b.raw(noise(41, 94));
  const std::uint64_t at_c = b.container(pc);
  ASSERT_LT(at_c + 92, at_g1 + 1 + 4096) << "the first search's window must cover the second garbage";

  auto source = blfx::make_memory_source(b.bytes());
  auto opened = blfx::detail::container_reader::open(*source, 144, source->size(), recovering());
  ASSERT_TRUE(opened.has_value());
  auto& reader = opened.value();
  const auto ra = reader.next();
  ASSERT_TRUE(ra.has_value() && ra.value().has_value());
  const auto rg1 = reader.next();  // the first garbage: searched, B found
  ASSERT_FALSE(rg1.has_value());
  EXPECT_EQ(rg1.error().file_offset, at_g1);
  const auto rb = reader.next();
  ASSERT_TRUE(rb.has_value() && rb.value().has_value());

  blfx::detail::container_reader moved(std::move(reader));
  const auto rg2 = reader.next();  // the second garbage, searched by the moved-from reader
  ASSERT_FALSE(rg2.has_value());
  EXPECT_EQ(rg2.error().file_offset, at_g2);
  const auto rc = reader.next();
  ASSERT_TRUE(rc.has_value() && rc.value().has_value());
  EXPECT_EQ(rc.value()->file_offset, at_c);
  EXPECT_TRUE(std::equal(rc.value()->payload.begin(), rc.value()->payload.end(), pc.begin(), pc.end()));

  const auto moved_g2 = moved.next();  // the moved-to reader reads on from the same place
  ASSERT_FALSE(moved_g2.has_value());
  EXPECT_EQ(moved_g2.error().file_offset, at_g2);
}
