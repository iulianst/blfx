// Typed writes of a caller's own encodable type that breaks its contract
// (blfx/writer.hpp, the encodable_object and encodable_with contracts): a
// short encode, a failed or throwing one, one that calls the writer back,
// one whose bytes or size are wrong, sizes the writer refuses before
// encode_to runs, and for encode_with requests the writer refuses. The struct
// is encoded straight into the current container when it fits there, else
// into the writer's fallback buffer; either may hold an earlier object's or
// container's bytes, which must never reach the file. Builds with
// BLFX_DEBUG_VIEWS encode into an allocation of their own; the in-place
// cases are meant for builds without it, and pass in both. Public API only.
#include "blf_builder.hpp"
#include "failing_sink.hpp"
#include "object_read.hpp"
#include "writer_helpers.hpp"

#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <stdexcept>
#include <vector>

namespace {

using blfx::errc;
using blfx::flush_mode;
using blfx::writer_options;
using blfx::test::make_sink_writer;
using blfx::test::walk_file;
using blfx::test::write_bytes;

constexpr const char* busy_message =
    "the writer is busy writing an object (a call from encode_to, encode_with or a sink callback)";

void put_le(std::span<std::byte> out, std::size_t at, std::uint64_t v, std::size_t n) {
  for (std::size_t i = 0; i < n; ++i) {
    out[at + i] = static_cast<std::byte>((v >> (8 * i)) & 0xFF);
  }
}

// A version-1 object header into `out` (its first 32 bytes, or all of a
// shorter `out`, at least 16): "LOBJ", header size 32, version 1, the given
// size field and type, the rest zero.
void put_header(std::span<std::byte> out, std::uint32_t size_field, std::uint32_t type) {
  std::fill(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(std::min<std::size_t>(32, out.size())),
            std::byte{0});
  put_le(out, 0, 0x4A424F4Cu, 4);
  put_le(out, 4, 32, 2);
  put_le(out, 6, 1, 2);
  put_le(out, 8, size_field, 4);
  put_le(out, 12, type, 4);
}

// An object of `size` bytes: its header, then `fill` bytes.
std::vector<std::byte> filled_object(std::uint32_t type, std::uint32_t size, std::byte fill) {
  std::vector<std::byte> o(size, fill);
  put_header(o, size, type);
  return o;
}

writer_options level0() {
  writer_options o;
  o.compression_level = 0;
  return o;
}

// encoded_size() says `size`; encode_to() writes only a valid 32-byte header
// of that size and type (and counts its calls).
struct header_only {
  std::uint64_t size = 0;
  std::uint32_t type = 65;
  int* calls = nullptr;
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return size; }
  blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options&) const {
    if (calls != nullptr) {
      ++*calls;
    }
    if (out.size() >= 16) {
      put_header(out, static_cast<std::uint32_t>(size), type);
    }
    return {};
  }
};

// encode_to() copies `image`.
struct image_object {
  const std::vector<std::byte>* image = nullptr;
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const {
    return std::uint64_t{image->size()};
  }
  blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options&) const {
    std::copy(image->begin(), image->end(), out.begin());
    return {};
  }
};

// Writes objects of 0xFF payload (type 86, no inner pad) until fewer than
// 1000 bytes of the container are left, then ends the container: the next
// object goes to payload offset 0 of a new container, over 0xFF bytes.
void fill_container_with_ff(blfx::writer& w) {
  const auto ff = filled_object(86, 1000, std::byte{0xFF});
  for (int i = 0; i < 131; ++i) {  // 131 x 1000 bytes of 131,072
    ASSERT_TRUE(write_bytes(w, ff).has_value());
  }
  ASSERT_TRUE(w.flush(flush_mode::container).has_value());
}

// 1. A short encode: the bytes encode_to() leaves unwritten are written as
// zeros, in place over an earlier container's 0xFF bytes (the object the
// first of the second container, its 1-byte inner pad on 0xFF too: type 65
// is padded, 201 mod 4 = 1), and in the fallback buffer after an earlier
// 0xFF object built there.
TEST(TypedWriteHostile, ShortEncodeLeavesZeros) {
  const header_only short_object{201, 65, nullptr};
  std::vector<std::byte> expected(201, std::byte{0});
  put_header(expected, 201, 65);

  {
    SCOPED_TRACE("in place");
    auto s = make_sink_writer(level0());
    fill_container_with_ff(*s);
    ASSERT_TRUE(s->write(short_object).has_value());
    ASSERT_TRUE(s->close().has_value());
    const auto walked = walk_file(blfx::test::data_region(s.bytes()));
    ASSERT_TRUE(walked.clean) << walked.problem;
    ASSERT_EQ(walked.containers.size(), 2u);
    // The precondition: the first container's bytes under the object and its
    // pad are 0xFF (the first 0xFF object's payload from byte 32 on).
    const std::vector<std::byte>& first = walked.containers[0].payload;
    for (std::size_t i = 32; i <= 201; ++i) {
      ASSERT_EQ(first[i], std::byte{0xFF}) << i;
    }
    std::vector<std::byte> with_pad = expected;
    with_pad.push_back(std::byte{0});
    EXPECT_EQ(walked.containers[1].payload, with_pad);
  }
  {
    SCOPED_TRACE("fallback");
    auto s = make_sink_writer(level0());
    // 100 bytes of room: the 300-byte 0xFF object is built in the fallback
    // buffer; then 50 bytes of room, so the short object is built there too.
    ASSERT_TRUE(write_bytes(*s, blfx::test::make_object(86, 131072 - 100, 1)).has_value());
    const auto ff = filled_object(86, 300, std::byte{0xFF});
    ASSERT_TRUE(s->write(image_object{&ff}).has_value());
    ASSERT_TRUE(write_bytes(*s, blfx::test::make_object(86, 131072 - 200 - 50, 2)).has_value());
    ASSERT_TRUE(s->write(short_object).has_value());
    ASSERT_TRUE(s->close().has_value());
    const auto out = blfx::test::read_all(s.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.objects(), 4u);
    EXPECT_EQ(out.events[1].bytes, ff);
    EXPECT_EQ(out.events[3].bytes, expected);
  }
}

// encode_to() writes 200 bytes of 0xEE (a valid header first), then
// returns an error.
struct failing_encode {
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return std::uint64_t{200}; }
  blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options&) const {
    std::fill(out.begin(), out.end(), std::byte{0xEE});
    put_header(out, 200, 86);
    return blfx::test::failed(blfx::error{errc::invalid_argument, 0, 0, 0, false, "caller's encode failed"});
  }
};

// encode_to() writes half of its 200 bytes, then throws.
struct throwing_encode {
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return std::uint64_t{200}; }
  blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options&) const {
    put_header(out, 200, 86);
    std::fill(out.begin() + 32, out.begin() + 100, std::byte{0xEE});
    throw std::runtime_error("caller's encode threw");
  }
};

// The file of one 56-byte object written alone, as the reference for "the
// file is the one written without the call".
std::vector<std::byte> one_object_file(const std::vector<std::byte>& object) {
  auto s = make_sink_writer(level0());
  if (!write_bytes(*s, object).has_value() || !s->close().has_value()) {
    ADD_FAILURE() << "reference write failed";
  }
  return s.bytes();
}

// 2. A failed encode: its error is returned unchanged, nothing is written,
// and the writer is not failed: the next write succeeds, and the file is
// the one written without the failed call.
TEST(TypedWriteHostile, FailedEncodeWritesNothing) {
  const auto good = blfx::test::make_object(86, 56, 3);
  auto s = make_sink_writer(level0());
  const auto r = s->write(failing_encode{});
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_argument);
  EXPECT_EQ(r.error().message, "caller's encode failed");
  EXPECT_EQ(s->statistics().object_count, 0u);
  ASSERT_TRUE(write_bytes(*s, good).has_value());
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(s.bytes(), one_object_file(good));
}

// 3. A throwing encode: the exception reaches the caller, nothing is
// written, and the writer is neither failed nor left inside the write: the
// next write succeeds, and the file is the one written without the call.
TEST(TypedWriteHostile, ThrowingEncodeWritesNothing) {
  const auto good = blfx::test::make_object(86, 56, 3);
  auto s = make_sink_writer(level0());
  EXPECT_THROW((void)s->write(throwing_encode{}), std::runtime_error);
  EXPECT_EQ(s->statistics().object_count, 0u);
  const auto next = write_bytes(*s, good);
  ASSERT_TRUE(next.has_value()) << next.error().message;
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(s.bytes(), one_object_file(good));
}

// encode_to() calls every other writer function on its own writer, records
// what each returned, then encodes a 56-byte object.
struct reentering_encode {
  blfx::writer* w = nullptr;
  const std::vector<std::byte>* image = nullptr;
  std::vector<blfx::result<void>>* results = nullptr;
  std::uint64_t* count_seen = nullptr;
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const {
    return std::uint64_t{image->size()};
  }
  blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options&) const {
    const auto nested = blfx::test::make_object(86, 40, 9);
    results->push_back(write_bytes(*w, nested));
    results->push_back(w->write(image_object{&nested}));
    results->push_back(w->flush(flush_mode::container));
    results->push_back(w->flush(flush_mode::file));
    results->push_back(w->set_compression_level(6));
    results->push_back(w->set_application(1, 2, 3, 4));
    results->push_back(w->set_measurement_start(blfx::system_time{2021, 3, 2, 9, 13, 14, 15, 678}));
    results->push_back(w->set_measurement_start(blfx::system_time{2021, 3, 2, 9, 13, 14, 15, 678}, 123456789,
                                                blfx::time_zone_info{120, true}));
    results->push_back(w->set_comment_attribute(u"a", u"b"));
    results->push_back(w->close());
    *count_seen = w->statistics().object_count;  // statistics() is allowed
    std::copy(image->begin(), image->end(), out.begin());
    return {};
  }
};

// A caller's type whose unary operator& is deleted: the writer takes its
// address with std::addressof.
struct no_address_of {
  const std::vector<std::byte>* image = nullptr;
  void operator&() const = delete;
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const {
    return std::uint64_t{image->size()};
  }
  blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options&) const {
    std::copy(image->begin(), image->end(), out.begin());
    return {};
  }
};

// 4. Calls on the writer from inside encode_to() return
// errc::invalid_state and change nothing (statistics() is allowed); the
// outer write then succeeds and the file holds only its object, in place
// and in the fallback buffer.
TEST(TypedWriteHostile, ReenteringCallsAreRefused) {
  const auto outer = blfx::test::make_object(86, 56, 3);
  for (const bool in_place : {true, false}) {
    SCOPED_TRACE(in_place);
    auto s = make_sink_writer(level0());
    std::vector<std::byte> filler;
    if (!in_place) {
      filler = blfx::test::make_object(86, 131072 - 20, 1);
      ASSERT_TRUE(write_bytes(*s, filler).has_value());
    }
    std::vector<blfx::result<void>> results;
    std::uint64_t count_seen = 99;
    const reentering_encode e{&*s.w, &outer, &results, &count_seen};
    const auto r = s->write(e);
    ASSERT_TRUE(r.has_value()) << r.error().message;
    ASSERT_EQ(results.size(), 10u);
    for (std::size_t i = 0; i < results.size(); ++i) {
      ASSERT_FALSE(results[i].has_value()) << i;
      EXPECT_EQ(results[i].error().code, errc::invalid_state) << i;
      EXPECT_EQ(results[i].error().message, busy_message) << i;
    }
    EXPECT_EQ(count_seen, in_place ? 0u : 1u);
    ASSERT_TRUE(s->close().has_value());
    const auto out = blfx::test::read_all(s.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.objects(), in_place ? 1u : 2u);
    EXPECT_EQ(out.events.back().bytes, outer);
    EXPECT_EQ(s->statistics().compression_level, 0u);  // the nested setter changed nothing
    EXPECT_EQ(s->statistics().application_id, 0u);
  }

  auto t = make_sink_writer(level0());
  ASSERT_TRUE(t->write(no_address_of{&outer}).has_value());
  ASSERT_TRUE(t->close().has_value());
  EXPECT_EQ(t.bytes(), one_object_file(outer));
}

// 6. Encoded bytes whose size field (196) differs from the encoded size
// (200) are refused as write(object_view) refuses them: errc::invalid_object,
// nothing written.
TEST(TypedWriteHostile, SizeFieldOtherThanEncodedSizeRefused) {
  struct mismatched {
    blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return std::uint64_t{200}; }
    blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options&) const {
      put_header(out, 196, 86);
      return {};
    }
  };
  auto s = make_sink_writer(level0());
  const auto r = s->write(mismatched{});
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_object);
  EXPECT_EQ(s->statistics().object_count, 0u);
  EXPECT_EQ(s->statistics().uncompressed_size, 144u);
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(blfx::test::no_object_file_problem(s.bytes()), "");
}

// 7. An encoded size above the 64 MiB cap (errc::invalid_argument) or below
// 16 bytes (errc::invalid_object) is refused before encode_to() runs.
TEST(TypedWriteHostile, CapAndMinimumRefusedBeforeEncoding) {
  auto s = make_sink_writer(level0());
  int calls = 0;
  const std::uint64_t cap = blfx::reader_options{}.max_object_size;
  for (const std::uint64_t size : {cap + 1, std::uint64_t{0xFFFFFFFFu}, std::uint64_t{1} << 40}) {
    const auto r = s->write(header_only{size, 86, &calls});
    ASSERT_EQ(calls, 0) << size;
    ASSERT_FALSE(r.has_value()) << size;
    EXPECT_EQ(r.error().code, errc::invalid_argument) << size;
  }
  for (const std::uint64_t size : {std::uint64_t{15}, std::uint64_t{0}}) {
    const auto r = s->write(header_only{size, 86, &calls});
    ASSERT_EQ(calls, 0) << size;
    ASSERT_FALSE(r.has_value()) << size;
    EXPECT_EQ(r.error().code, errc::invalid_object) << size;
  }
  ASSERT_TRUE(s->write(header_only{16, 86, &calls}).has_value());  // the smallest object
  EXPECT_EQ(calls, 1);
  ASSERT_TRUE(s->close().has_value());
}

// 11. A sink that throws on the write of a container the typed object
// fills exactly (in place, so the commit ends it): the throw reaches the
// caller and the writer is failed, as writer.hpp says of an exception that
// leaves a write once it began writing.
TEST(TypedWriteHostile, SinkThrowAtCommitFailsTheWriter) {
  auto state = std::make_shared<blfx::test::sink_state>();
  auto made = blfx::writer::create(std::make_unique<blfx::test::failing_sink>(state), level0());
  ASSERT_TRUE(made.has_value());
  blfx::writer& w = made.value();
  state->fail_write = state->writes;  // the next write to the sink: the full container
  state->throw_instead = true;
  const header_only full{131072, 86, nullptr};
  EXPECT_THROW((void)w.write(full), std::runtime_error);
  const auto next = write_bytes(w, blfx::test::make_object(86, 56, 2));
  ASSERT_FALSE(next.has_value());
  EXPECT_EQ(next.error().code, errc::io_error);
  EXPECT_EQ(next.error().message, "a write was interrupted by an exception");
}

// 12. A sink that calls the writer back from its write() while a typed
// write commits an object that fills the container exactly (the commit
// writes the container): every call but statistics() is refused with the
// busy error and changes nothing, as from encode_to; the write succeeds and
// the file holds the objects written, at the level set before.
class calling_back_sink : public blfx::test::failing_sink {
public:
  using failing_sink::failing_sink;
  blfx::writer* w = nullptr;
  std::vector<blfx::result<void>> results;
  std::uint64_t statistics_seen = 0;

  blfx::result<void> write(std::span<const std::byte> data) override {
    if (w != nullptr) {
      blfx::writer& back = *w;
      w = nullptr;
      results.push_back(back.flush(flush_mode::container));
      results.push_back(back.set_compression_level(6));
      results.push_back(back.set_application(9, 9, 9, 9));
      results.push_back(write_bytes(back, blfx::test::make_object(86, 56, 4)));
      results.push_back(back.close());
      statistics_seen = back.statistics().uncompressed_size;  // allowed
    }
    return failing_sink::write(data);
  }
};

TEST(TypedWriteHostile, SinkCallbackCallsAreRefused) {
  auto state = std::make_shared<blfx::test::sink_state>();
  auto sink = std::make_unique<calling_back_sink>(state);
  calling_back_sink* const back = sink.get();
  auto made = blfx::writer::create(std::move(sink), level0());
  ASSERT_TRUE(made.has_value());
  blfx::writer& w = made.value();
  back->w = &w;
  const header_only full{131072, 86, nullptr};
  ASSERT_TRUE(w.write(full).has_value());
  ASSERT_EQ(back->results.size(), 5u);
  EXPECT_NE(back->statistics_seen, 0u);
  for (std::size_t i = 0; i < back->results.size(); ++i) {
    ASSERT_FALSE(back->results[i].has_value()) << i;
    EXPECT_EQ(back->results[i].error().code, errc::invalid_state) << i;
    EXPECT_EQ(back->results[i].error().message, busy_message) << i;
  }
  ASSERT_TRUE(write_bytes(w, blfx::test::make_object(86, 56, 5)).has_value());
  ASSERT_TRUE(w.close().has_value());
  EXPECT_EQ(w.statistics().object_count, 2u);
  EXPECT_EQ(w.statistics().compression_level, 0u);
  EXPECT_EQ(w.statistics().application_id, 0u);
}

// ---------------------------------------------------------------------------
// The same contract for a caller's type with encode_with (blfx/writer.hpp,
// detail::encodable_with): the writer's provider grants one request of 16
// bytes to 64 MiB, zeroed, in place or in the fallback buffer, and writes
// nothing for a second request, a refused one, none, or bytes that are not
// the object asked for.

constexpr const char* no_output_message = "encode_with returned without an output granted to it";

// encode_with() asks for each of `sizes` in turn (recording what each
// request returned), then writes a valid 32-byte header into the first span
// granted, of size field `size_field` (0: the size asked for) and type
// `type`; it throws instead when `throw_after` is set, after writing half
// of the span. encode_to() is never called (it fails the test).
struct with_requests {
  std::vector<std::uint64_t> sizes;
  std::uint32_t size_field = 0;
  std::uint32_t type = 65;
  bool throw_after = false;
  std::vector<blfx::result<std::span<std::byte>>>* seen = nullptr;

  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const {
    return sizes.empty() ? std::uint64_t{16} : sizes.front();
  }
  blfx::result<void> encode_to(std::span<std::byte>, const blfx::encode_options&) const {
    ADD_FAILURE() << "encode_to called for a type with encode_with";
    return {};
  }
  blfx::result<void> encode_with(const blfx::encode_options&, const blfx::output_provider& output) const {
    std::span<std::byte> first;
    for (const std::uint64_t size : sizes) {
      auto r = output.request(size);
      if (r && first.empty()) {
        first = r.value();
      }
      if (seen != nullptr) {
        seen->push_back(std::move(r));
      }
    }
    if (first.size() >= 32) {
      put_header(first, size_field != 0 ? size_field : static_cast<std::uint32_t>(first.size()), type);
      if (throw_after) {
        std::fill(first.begin() + 32, first.begin() + static_cast<std::ptrdiff_t>(first.size() / 2),
                  std::byte{0xEE});
        throw std::runtime_error("caller's encode_with threw");
      }
    }
    return {};
  }
};
static_assert(blfx::detail::encodable_with<with_requests>);

// 4. A short encode_with: the bytes it leaves unwritten are written as
// zeros, in place over an earlier container's 0xFF bytes (its 1-byte inner
// pad too), and in the fallback buffer after an earlier 0xFF object built
// there (as test 1).
TEST(TypedWriteHostile, ShortEncodeWithLeavesZeros) {
  const with_requests short_object{{201}, 0, 65, false, nullptr};
  std::vector<std::byte> expected(201, std::byte{0});
  put_header(expected, 201, 65);
  {
    SCOPED_TRACE("in place");
    auto s = make_sink_writer(level0());
    fill_container_with_ff(*s);
    ASSERT_TRUE(s->write(short_object).has_value());
    ASSERT_TRUE(s->close().has_value());
    const auto walked = walk_file(blfx::test::data_region(s.bytes()));
    ASSERT_TRUE(walked.clean) << walked.problem;
    ASSERT_EQ(walked.containers.size(), 2u);
    const std::vector<std::byte>& first = walked.containers[0].payload;
    for (std::size_t i = 32; i <= 201; ++i) {
      ASSERT_EQ(first[i], std::byte{0xFF}) << i;
    }
    std::vector<std::byte> with_pad = expected;
    with_pad.push_back(std::byte{0});
    EXPECT_EQ(walked.containers[1].payload, with_pad);
  }
  {
    SCOPED_TRACE("fallback");
    auto s = make_sink_writer(level0());
    ASSERT_TRUE(write_bytes(*s, blfx::test::make_object(86, 131072 - 100, 1)).has_value());
    const auto ff = filled_object(86, 300, std::byte{0xFF});
    ASSERT_TRUE(s->write(image_object{&ff}).has_value());
    ASSERT_TRUE(write_bytes(*s, blfx::test::make_object(86, 131072 - 200 - 50, 2)).has_value());
    ASSERT_TRUE(s->write(short_object).has_value());
    ASSERT_TRUE(s->close().has_value());
    const auto out = blfx::test::read_all(s.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.objects(), 4u);
    EXPECT_EQ(out.events[1].bytes, ff);
    EXPECT_EQ(out.events[3].bytes, expected);
  }
}

// 5. Two requests: the second returns errc::invalid_state and the write
// returns it; no request: errc::invalid_object. Nothing is written either
// time, the writer is not failed, and the next untyped write succeeds.
TEST(TypedWriteHostile, SecondRequestOrNoneWritesNothing) {
  const auto good = blfx::test::make_object(86, 56, 3);
  auto s = make_sink_writer(level0());
  std::vector<blfx::result<std::span<std::byte>>> seen;
  const auto twice = s->write(with_requests{{200, 200}, 0, 65, false, &seen});
  ASSERT_FALSE(twice.has_value());
  EXPECT_EQ(twice.error().code, errc::invalid_state);
  ASSERT_EQ(seen.size(), 2u);
  EXPECT_TRUE(seen[0].has_value());
  ASSERT_FALSE(seen[1].has_value());
  EXPECT_EQ(seen[1].error().code, errc::invalid_state);
  EXPECT_EQ(s->statistics().object_count, 0u);
  ASSERT_TRUE(write_bytes(*s, good).has_value());

  const auto none = s->write(with_requests{{}, 0, 65, false, nullptr});
  ASSERT_FALSE(none.has_value());
  EXPECT_EQ(none.error().code, errc::invalid_object);
  EXPECT_EQ(none.error().message, no_output_message);
  EXPECT_EQ(s->statistics().object_count, 1u);
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(s.bytes(), one_object_file(good));
}

// 6. A request the writer refuses (above the 64 MiB cap), ignored by a type
// that returns success: the write returns that refusal, errc::invalid_argument,
// and nothing is written.
TEST(TypedWriteHostile, IgnoredRefusalWritesNothing) {
  const std::uint64_t cap = blfx::reader_options{}.max_object_size;
  auto s = make_sink_writer(level0());
  std::vector<blfx::result<std::span<std::byte>>> seen;
  const auto r = s->write(with_requests{{cap + 1}, 0, 65, false, &seen});
  ASSERT_EQ(seen.size(), 1u);
  ASSERT_FALSE(seen[0].has_value());
  EXPECT_EQ(seen[0].error().code, errc::invalid_argument);
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_argument);
  EXPECT_EQ(r.error().message, seen[0].error().message);
  EXPECT_EQ(s->statistics().object_count, 0u);
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(blfx::test::no_object_file_problem(s.bytes()), "");
}

// 7. An object whose size field (196) is not the size asked for (200) is
// refused as write(object_view) refuses it: errc::invalid_object, nothing
// written.
TEST(TypedWriteHostile, EncodeWithSizeFieldMismatchRefused) {
  auto s = make_sink_writer(level0());
  const auto r = s->write(with_requests{{200}, 196, 86, false, nullptr});
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_object);
  EXPECT_EQ(s->statistics().object_count, 0u);
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(blfx::test::no_object_file_problem(s.bytes()), "");
}

// 8. An encode_with that throws after its request: the exception reaches the
// caller, nothing is written, the writer is neither failed nor busy.
TEST(TypedWriteHostile, ThrowingEncodeWithWritesNothing) {
  const auto good = blfx::test::make_object(86, 56, 3);
  auto s = make_sink_writer(level0());
  EXPECT_THROW((void)s->write(with_requests{{200}, 0, 86, true, nullptr}), std::runtime_error);
  EXPECT_EQ(s->statistics().object_count, 0u);
  const auto next = write_bytes(*s, good);
  ASSERT_TRUE(next.has_value()) << next.error().message;
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(s.bytes(), one_object_file(good));
}

// encode_with() calls every other writer function on its own writer (as
// reentering_encode does), then requests and copies its 56-byte object.
struct reentering_with {
  reentering_encode calls;
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options& o) const { return calls.encoded_size(o); }
  blfx::result<void> encode_to(std::span<std::byte>, const blfx::encode_options&) const {
    ADD_FAILURE() << "encode_to called for a type with encode_with";
    return {};
  }
  blfx::result<void> encode_with(const blfx::encode_options& o, const blfx::output_provider& output) const {
    auto out = output.request(calls.image->size());
    if (!out) {
      return blfx::test::failed(out.error());
    }
    return calls.encode_to(out.value(), o);
  }
};

// 8. Calls on the writer from inside encode_with() return
// errc::invalid_state and change nothing; the outer write succeeds, in place
// and in the fallback buffer (as test 4).
TEST(TypedWriteHostile, ReenteringCallsFromEncodeWithAreRefused) {
  const auto outer = blfx::test::make_object(86, 56, 3);
  for (const bool in_place : {true, false}) {
    SCOPED_TRACE(in_place);
    auto s = make_sink_writer(level0());
    if (!in_place) {
      ASSERT_TRUE(write_bytes(*s, blfx::test::make_object(86, 131072 - 20, 1)).has_value());
    }
    std::vector<blfx::result<void>> results;
    std::uint64_t count_seen = 99;
    const reentering_with e{reentering_encode{&*s.w, &outer, &results, &count_seen}};
    const auto r = s->write(e);
    ASSERT_TRUE(r.has_value()) << r.error().message;
    ASSERT_EQ(results.size(), 10u);
    for (std::size_t i = 0; i < results.size(); ++i) {
      ASSERT_FALSE(results[i].has_value()) << i;
      EXPECT_EQ(results[i].error().code, errc::invalid_state) << i;
      EXPECT_EQ(results[i].error().message, busy_message) << i;
    }
    EXPECT_EQ(count_seen, in_place ? 0u : 1u);
    ASSERT_TRUE(s->close().has_value());
    const auto out = blfx::test::read_all(s.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.objects(), in_place ? 1u : 2u);
    EXPECT_EQ(out.events.back().bytes, outer);
    EXPECT_EQ(s->statistics().compression_level, 0u);
    EXPECT_EQ(s->statistics().application_id, 0u);
  }
}

// 11. Requests below 16 bytes (0 and 15) return errc::invalid_object and no
// span; the write returns that refusal and writes nothing.
TEST(TypedWriteHostile, SmallRequestsRefused) {
  for (const std::uint64_t size : {std::uint64_t{0}, std::uint64_t{15}}) {
    SCOPED_TRACE(size);
    auto s = make_sink_writer(level0());
    std::vector<blfx::result<std::span<std::byte>>> seen;
    const auto r = s->write(with_requests{{size}, 0, 86, false, &seen});
    ASSERT_EQ(seen.size(), 1u);
    ASSERT_FALSE(seen[0].has_value());
    EXPECT_EQ(seen[0].error().code, errc::invalid_object);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, errc::invalid_object);
    EXPECT_EQ(s->statistics().object_count, 0u);
    ASSERT_TRUE(s->close().has_value());
    EXPECT_EQ(blfx::test::no_object_file_problem(s.bytes()), "");
  }
}

// 11 and 12 through encode_with: a typed write that fills the container
// exactly commits it, so the sink is written inside the write. A throw there
// fails the writer; a call back from the sink is refused with the busy
// error.
TEST(TypedWriteHostile, SinkThrowAtEncodeWithCommitFailsTheWriter) {
  auto state = std::make_shared<blfx::test::sink_state>();
  auto made = blfx::writer::create(std::make_unique<blfx::test::failing_sink>(state), level0());
  ASSERT_TRUE(made.has_value());
  blfx::writer& w = made.value();
  state->fail_write = state->writes;
  state->throw_instead = true;
  EXPECT_THROW((void)w.write(with_requests{{131072}, 0, 86, false, nullptr}), std::runtime_error);
  const auto next = write_bytes(w, blfx::test::make_object(86, 56, 2));
  ASSERT_FALSE(next.has_value());
  EXPECT_EQ(next.error().code, errc::io_error);
  EXPECT_EQ(next.error().message, "a write was interrupted by an exception");
}

TEST(TypedWriteHostile, SinkCallbackDuringEncodeWithCommitRefused) {
  auto state = std::make_shared<blfx::test::sink_state>();
  auto sink = std::make_unique<calling_back_sink>(state);
  calling_back_sink* const back = sink.get();
  auto made = blfx::writer::create(std::move(sink), level0());
  ASSERT_TRUE(made.has_value());
  blfx::writer& w = made.value();
  back->w = &w;
  ASSERT_TRUE(w.write(with_requests{{131072}, 0, 86, false, nullptr}).has_value());
  ASSERT_EQ(back->results.size(), 5u);
  for (std::size_t i = 0; i < back->results.size(); ++i) {
    ASSERT_FALSE(back->results[i].has_value()) << i;
    EXPECT_EQ(back->results[i].error().code, errc::invalid_state) << i;
    EXPECT_EQ(back->results[i].error().message, busy_message) << i;
  }
  ASSERT_TRUE(w.close().has_value());
  EXPECT_EQ(w.statistics().object_count, 1u);
  EXPECT_EQ(w.statistics().compression_level, 0u);
  EXPECT_EQ(w.statistics().application_id, 0u);
}

// A second request after a refused first one returns the first refusal
// again; the write returns it and writes nothing.
TEST(TypedWriteHostile, SecondRequestAfterARefusalRefused) {
  const std::uint64_t cap = blfx::reader_options{}.max_object_size;
  auto s = make_sink_writer(level0());
  std::vector<blfx::result<std::span<std::byte>>> seen;
  const auto r = s->write(with_requests{{cap + 1, 200}, 0, 86, false, &seen});
  ASSERT_EQ(seen.size(), 2u);
  ASSERT_FALSE(seen[0].has_value());
  ASSERT_FALSE(seen[1].has_value());
  EXPECT_EQ(seen[1].error().code, errc::invalid_argument);
  EXPECT_EQ(seen[1].error().message, seen[0].error().message);
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_argument);
  EXPECT_EQ(s->statistics().object_count, 0u);
}

// encode_with() asks for `size` bytes, records the span's size, then
// returns an error (so nothing is written).
struct asks_then_fails {
  std::uint64_t size = 0;
  std::uint64_t* granted = nullptr;
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return size; }
  blfx::result<void> encode_to(std::span<std::byte>, const blfx::encode_options&) const { return {}; }
  blfx::result<void> encode_with(const blfx::encode_options&, const blfx::output_provider& output) const {
    auto out = output.request(size);
    *granted = out ? out.value().size() : 0;
    return blfx::test::failed(blfx::error{errc::invalid_argument, 0, 0, 0, false, "stop"});
  }
};

// The 64 MiB cap is the largest request granted: exactly the cap gives a
// span of that size; one byte more is refused (test 6).
TEST(TypedWriteHostile, RequestOfExactlyTheCapGranted) {
  const std::uint64_t cap = blfx::reader_options{}.max_object_size;
  auto s = make_sink_writer(level0());
  std::uint64_t granted = 0;
  const auto r = s->write(asks_then_fails{cap, &granted});
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().message, "stop");
  EXPECT_EQ(granted, cap);
  EXPECT_EQ(s->statistics().object_count, 0u);
}

}  // namespace
