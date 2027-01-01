// Allocations of the writer (the counting allocator of
// tests/support/counting_new): writing allocates nothing once the writer is
// made (its buffers and zlib's state are allocated at create) and its kept
// buffers have grown to the largest object (the typed writes' buffer, and
// the copy write(object_view) makes of an object that does not fit the
// current container), and an
// allocation that fails anywhere, in blfx or in the sink, leaves a writer
// that close() turns into a file blfx reads cleanly, holding a prefix of
// the objects written and counting exactly them (docs/format-notes.md §8).
#include "api/writer_access.hpp"
#include "blf_builder.hpp"
#include "closing_test_sink.hpp"
#include "counting_new.hpp"
#include "failing_sink.hpp"
#include "io/file_sink_registry.hpp"
#include "object_read.hpp"
#include "writer_helpers.hpp"

#include <blfx/config.hpp>
#include <blfx/objects/ethernet.hpp>
#include <blfx/reader.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <new>
#include <random>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using blfx::errc;
using blfx::flush_mode;
using blfx::writer_options;
using blfx::test::make_object;
using blfx::test::read_le;
namespace cn = blfx::test::counting_new;

// See container_alloc_test.cpp: MSVC's debug library allocates an
// iterator-debugging proxy in string's noexcept move constructor; failing
// it terminates the process, so that size is never failed there.
std::size_t debug_proxy_size() {
#if defined(_MSC_VER) && defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL != 0
  return sizeof(std::_Container_proxy);
#else
  return 0;
#endif
}

// A sink that keeps only a byte count and the number of its writes (after
// the header, one per container): it allocates nothing.
class counting_sink final : public blfx::byte_sink {
public:
  blfx::result<void> write(std::span<const std::byte> d) override {
    size_ += d.size();
    ++writes_;
    return {};
  }
  int writes() const noexcept { return writes_; }
  blfx::result<void> write_at(std::uint64_t, std::span<const std::byte>) override { return {}; }
  blfx::result<void> flush() override { return {}; }
  blfx::result<void> truncate(std::uint64_t n) override {
    size_ = n;
    return {};
  }
  std::uint64_t size() const noexcept override { return size_; }

private:
  std::uint64_t size_ = 0;
  int writes_ = 0;
};

// A writer over a counting_sink, and the sink (owned by the writer).
struct counted_writer {
  std::optional<blfx::writer> w;
  const counting_sink* sink = nullptr;
};
counted_writer make_counted(const writer_options& o) {
  auto owned = std::make_unique<counting_sink>();
  counted_writer c;
  c.sink = owned.get();
  auto made = blfx::writer::create(std::move(owned), o);
  if (made) {
    c.w.emplace(std::move(made).value());
  }
  return c;
}

}  // namespace

// Once the largest object has been written across a container's end (its
// copy buffer has grown to it), thousands of objects over several
// compressed containers, a flush and close() allocate nothing.
TEST(WriterAlloc, ObjectViewWriteNoAllocationOnceGrown) {
  writer_options o;
  o.compression_level = 6;
  auto c = make_counted(o);
  ASSERT_TRUE(c.w.has_value());
  blfx::writer& w = *c.w;
  std::vector<std::vector<std::byte>> objects;
  for (std::uint32_t i = 0; i < 64; ++i) {
    objects.push_back(make_object(i % 2 == 0 ? 86 : 72, 55 + i, i + 1));
  }
  std::vector<blfx::object_view> views;
  for (const auto& obj : objects) {
    views.push_back(blfx::object_view::from_bytes(obj).value());
  }
  // 10 bytes of room left, then the largest object (118 bytes) across the
  // container's end.
  const auto filler = make_object(86, 131062, 99);
  ASSERT_TRUE(w.write(blfx::object_view::from_bytes(filler).value()).has_value());
  const int before = c.sink->writes();
  ASSERT_TRUE(w.write(views.back()).has_value());
  ASSERT_EQ(c.sink->writes(), before + 1) << "the warm-up object did not end a container";
  cn::reset();
  for (int round = 0; round < 100; ++round) {
    for (const auto& v : views) {
      ASSERT_TRUE(w.write(v).has_value());
    }
  }
  ASSERT_TRUE(w.flush(flush_mode::both).has_value());
  ASSERT_TRUE(w.close().has_value());
  const cn::stats s = cn::snapshot();
  EXPECT_EQ(s.count, 0u);
  EXPECT_GT(w.statistics().uncompressed_size, 3u * 131072u);  // several containers were written
}

// write(object_view) of an object that does not fit the current container
// copies the part past the room left into a buffer the writer keeps
// (blfx/writer.hpp): the first such object allocates it once, at the
// object's size; smaller ones, and objects that fit, allocate nothing; a
// larger one grows it once more.
TEST(WriterAlloc, ObjectViewCrossingGrowsItsCopyOnce) {
  auto c = make_counted(writer_options{});
  ASSERT_TRUE(c.w.has_value());
  blfx::writer& w = *c.w;
  const auto filler = make_object(86, 131062, 1);  // 10 bytes of room left
  const auto first = make_object(86, 1000, 2);
  const auto smaller = make_object(86, 400, 3);
  const auto larger = make_object(86, 2000, 4);
  const auto view = [](const std::vector<std::byte>& b) { return blfx::object_view::from_bytes(b).value(); };
  const int start = c.sink->writes();  // the header
  cn::reset();
  ASSERT_TRUE(w.write(view(filler)).has_value());  // fits: no copy
  ASSERT_TRUE(w.write(view(first)).has_value());   // crosses
  cn::stats s = cn::snapshot();
  ASSERT_EQ(c.sink->writes(), start + 1) << "`first` did not end a container";
  EXPECT_EQ(s.count, 1u);
  EXPECT_EQ(s.largest, 1000u);
  cn::reset();
  // 131072 - 990 bytes of room left after `first`: 130 fillers of 1000
  // bytes leave 82, then `smaller` crosses.
  for (int i = 0; i < 130; ++i) {
    ASSERT_TRUE(w.write(view(first)).has_value());
  }
  ASSERT_EQ(c.sink->writes(), start + 1);
  ASSERT_TRUE(w.write(view(smaller)).has_value());
  s = cn::snapshot();
  EXPECT_EQ(s.count, 0u);
  ASSERT_EQ(c.sink->writes(), start + 2) << "`smaller` did not end a container";
  // Then `larger` until one crosses: one allocation, of its size.
  cn::reset();
  for (int i = 0; i < 70; ++i) {
    ASSERT_TRUE(w.write(view(larger)).has_value());
  }
  s = cn::snapshot();
  EXPECT_EQ(s.count, 1u);
  EXPECT_EQ(s.largest, 2000u);
  ASSERT_EQ(c.sink->writes(), start + 3) << "no `larger` ended a container";
  ASSERT_TRUE(w.close().has_value());
}

// A bad_alloc growing that copy buffer propagates before anything of the
// object is placed: the writer is not failed, the same write then
// succeeds, and the file holds every object once.
TEST(WriterAlloc, FailedCrossingCopyGrowthLeavesTheWriterUsable) {
  auto state = std::make_shared<blfx::test::sink_state>();
  auto made = blfx::writer::create(std::make_unique<blfx::test::failing_sink>(state), writer_options{});
  ASSERT_TRUE(made.has_value());
  blfx::writer& w = made.value();
  const auto filler = make_object(86, 131062, 1);
  const auto crossing = make_object(72, 1001, 2);
  ASSERT_TRUE(w.write(blfx::object_view::from_bytes(filler).value()).has_value());
  const int writes = state->writes;  // the header's, none for the filler (it fits)
  const auto view = blfx::object_view::from_bytes(crossing).value();
  const int before = cn::injected_failures();
  cn::fail_after(0);
  bool threw = false;
  try {
    (void)w.write(view);
  } catch (const std::bad_alloc&) {
    threw = true;
  }
  cn::fail_after(-1);
  ASSERT_TRUE(threw);
  EXPECT_EQ(cn::injected_failures(), before + 1);
  EXPECT_EQ(state->writes, writes) << "the failed write reached the sink";
  const auto r = w.write(view);
  ASSERT_TRUE(r.has_value()) << r.error().message;
  EXPECT_EQ(state->writes, writes + 1) << "the object did not end a container";
  ASSERT_TRUE(w.close().has_value());
  const auto out = blfx::test::read_all(state->bytes);
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.objects(), 2u);
  EXPECT_EQ(out.events[0].bytes, filler);
  EXPECT_EQ(out.events[1].bytes, crossing);
  EXPECT_EQ(read_le(state->bytes, 0x20, 4), 2u);
}

namespace {
// A sink that keeps every byte in a vector reserved up front, so that its
// writes allocate nothing while they fit.
class reserved_sink final : public blfx::byte_sink {
public:
  explicit reserved_sink(std::vector<std::byte>* out) : out_(out) { out_->reserve(std::size_t{1} << 20); }
  blfx::result<void> write(std::span<const std::byte> d) override {
    out_->insert(out_->end(), d.begin(), d.end());
    ++writes_;
    return {};
  }
  blfx::result<void> write_at(std::uint64_t offset, std::span<const std::byte> d) override {
    std::copy(d.begin(), d.end(), out_->begin() + static_cast<std::ptrdiff_t>(offset));
    return {};
  }
  blfx::result<void> flush() override { return {}; }
  std::uint64_t size() const noexcept override { return out_->size(); }
  int writes() const noexcept { return writes_; }

private:
  std::vector<std::byte>* out_;
  int writes_ = 0;
};
}  // namespace

// blfx 0.1's typed write (typed_write_buffer, then write_encoded over that
// buffer) of an object that ends a container: the object lies in the
// writer's own buffer, out of the sink's reach, so it is written from there
// without a copy and allocates nothing; it reads back whole, and 0x20
// counts it.
TEST(WriterAlloc, LegacyTypedWriteAcrossAContainerIsNotCopied) {
  std::vector<std::byte> file;
  auto owned = std::make_unique<reserved_sink>(&file);
  const reserved_sink* const sink = owned.get();
  auto made = blfx::writer::create(std::move(owned), writer_options{});
  ASSERT_TRUE(made.has_value());
  blfx::writer& w = made.value();
  using blfx::detail::writer_access;
  const auto filler = make_object(86, 131062, 1);  // 10 bytes of room left
  const auto object = make_object(72, 1001, 2);
  ASSERT_TRUE(w.write(blfx::object_view::from_bytes(filler).value()).has_value());
  ASSERT_TRUE(writer_access::typed_write_options(w).has_value());
  auto buffer = writer_access::typed_write_buffer(w, object.size());  // grows the writer's buffer
  ASSERT_TRUE(buffer.has_value());
  std::copy(object.begin(), object.end(), buffer.value().begin());
  const int writes = sink->writes();
  cn::reset();
  const auto r = writer_access::write_bytes(w, buffer.value());
  const cn::stats s = cn::snapshot();
  ASSERT_TRUE(r.has_value()) << r.error().message;
  EXPECT_EQ(s.count, 0u);
  ASSERT_EQ(sink->writes(), writes + 1) << "the object did not end a container";
  ASSERT_TRUE(w.close().has_value());
  const auto out = blfx::test::read_all(file);
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.objects(), 2u);
  EXPECT_EQ(out.events[0].bytes, filler);
  EXPECT_EQ(out.events[1].bytes, object);
  EXPECT_EQ(read_le(file, 0x20, 4), 2u);
}

namespace {
// A typed struct that encodes as the bytes of `image`.
struct image_struct {
  const std::vector<std::byte>* image = nullptr;
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const {
    return std::uint64_t{image->size()};
  }
  blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options&) const {
    std::copy(image->begin(), image->end(), out.begin());
    return {};
  }
};

// The same, encoded in one call through the writer's provider
// (blfx/writer.hpp, detail::encodable_with).
struct image_struct_with : image_struct {
  // Declared here too: encode_with is used only beside the type's own
  // encoded_size and encode_to.
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options& options) const {
    return image_struct::encoded_size(options);
  }
  blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options& options) const {
    return image_struct::encode_to(out, options);
  }
  blfx::result<void> encode_with(const blfx::encode_options&, const blfx::output_provider& output) const {
    auto out = output.request(image->size());
    if (!out) {
      return blfx::detail::error_result<void>(out.error());
    }
    std::copy(image->begin(), image->end(), out.value().begin());
    return {};
  }
};
static_assert(blfx::detail::encodable_with<image_struct_with>);
}  // namespace

// The typed write's buffer is kept: once it has grown to the largest object,
// further typed writes of that size or smaller allocate nothing, also when
// the objects are encoded in place and one then does not fit the room left
// (the buffer grows to the largest object either way). 1000 rounds of 420
// bytes cross three containers. Through encoded_size() and encode_to(), and
// through encode_with().
template <class Struct>
void expect_no_allocation_once_grown() {
  auto made = blfx::writer::create(std::make_unique<counting_sink>(), writer_options{});
  ASSERT_TRUE(made.has_value());
  blfx::writer& w = made.value();
  const auto large = make_object(86, 300, 1);
  const auto small = make_object(72, 120, 2);
  ASSERT_TRUE(w.write(Struct{{&large}}).has_value());  // the buffer grows to 300 bytes
  cn::reset();
  for (int round = 0; round < 1000; ++round) {
    ASSERT_TRUE(w.write(Struct{{&small}}).has_value());
    ASSERT_TRUE(w.write(Struct{{&large}}).has_value());
  }
  const cn::stats s = cn::snapshot();
  EXPECT_EQ(s.count, 0u);
  ASSERT_TRUE(w.close().has_value());
}

struct image_struct_two_calls : image_struct {};

TEST(WriterAlloc, TypedWriteNoAllocationOnceGrown) { expect_no_allocation_once_grown<image_struct_two_calls>(); }

TEST(WriterAlloc, TypedWriteWithNoAllocationOnceGrown) { expect_no_allocation_once_grown<image_struct_with>(); }

namespace {
// encode_with() asks for its 1000 bytes, swallows a std::bad_alloc from the
// request, and returns success.
struct swallowing_with {
  bool* threw = nullptr;
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return std::uint64_t{1000}; }
  blfx::result<void> encode_to(std::span<std::byte>, const blfx::encode_options&) const { return {}; }
  blfx::result<void> encode_with(const blfx::encode_options&, const blfx::output_provider& output) const {
    try {
      (void)output.request(1000);
    } catch (const std::bad_alloc&) {
      *threw = true;
    }
    return {};
  }
};
}  // namespace

// A bad_alloc taking the provider's target (the fallback buffer growing),
// swallowed by the type: the request was neither granted nor refused, so
// the write returns errc::invalid_object and writes nothing; the writer is
// not failed and the next write succeeds.
TEST(WriterAlloc, SwallowedTargetAllocationFailureWritesNothing) {
  auto made = blfx::writer::create(std::make_unique<counting_sink>(), writer_options{});
  ASSERT_TRUE(made.has_value());
  blfx::writer& w = made.value();
  bool threw = false;
  const int before = cn::injected_failures();
  cn::fail_after(0);
  const auto r = w.write(swallowing_with{&threw});
  cn::fail_after(-1);
  EXPECT_TRUE(threw);
  EXPECT_EQ(cn::injected_failures(), before + 1);
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_object);
  EXPECT_EQ(r.error().message, "encode_with returned without an output granted to it");
  EXPECT_EQ(w.statistics().object_count, 0u);
  const auto o = make_object(86, 56, 1);
  ASSERT_TRUE(blfx::test::write_bytes(w, o).has_value());
  ASSERT_TRUE(w.close().has_value());
  EXPECT_EQ(w.statistics().object_count, 1u);
}

namespace {
// encode_with() asks for its 1000 bytes with the next allocation made to
// fail, armed right before the request (so that nothing else the writer
// allocates first, such as its provider in a BLFX_DEBUG_VIEWS build, takes
// the failure), and lets the std::bad_alloc from the request propagate.
struct throwing_with {
  bool* asked = nullptr;
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return std::uint64_t{1000}; }
  blfx::result<void> encode_to(std::span<std::byte>, const blfx::encode_options&) const { return {}; }
  blfx::result<void> encode_with(const blfx::encode_options&, const blfx::output_provider& output) const {
    *asked = true;
    cn::fail_after(0);
    auto out = output.request(1000);
    cn::fail_after(-1);
    ADD_FAILURE() << "the request did not throw";
    return out ? blfx::result<void>{} : blfx::detail::error_result<void>(out.error());
  }
};
}  // namespace

// A std::bad_alloc thrown by the writer's provider (its fallback buffer
// growing for the target) out of encode_with() and the write: the
// exception reaches the caller, nothing is written and the writer is as
// before, not failed; the next write succeeds and the header counts that
// object alone.
TEST(WriterAlloc, TargetAllocationFailureFromTheRequestWritesNothing) {
  auto made = blfx::writer::create(std::make_unique<counting_sink>(), writer_options{});
  ASSERT_TRUE(made.has_value());
  blfx::writer& w = made.value();
  bool asked = false;
  const int before = cn::injected_failures();
  EXPECT_THROW((void)w.write(throwing_with{&asked}), std::bad_alloc);
  cn::fail_after(-1);
  EXPECT_TRUE(asked);
  EXPECT_EQ(cn::injected_failures(), before + 1);
  EXPECT_EQ(w.statistics().object_count, 0u);
  const auto o = make_object(86, 56, 1);
  ASSERT_TRUE(blfx::test::write_bytes(w, o).has_value());
  ASSERT_TRUE(w.close().has_value());
  EXPECT_EQ(w.statistics().object_count, 1u);
}

// A caller's type holding a blfx Ethernet frame that hides what its encode
// did: an error's own bad_alloc included (counted in `thrown`).
struct hiding_frame {
  const blfx::ethernet_frame* frame = nullptr;
  int* thrown = nullptr;
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return std::uint64_t{0}; }
  blfx::result<void> encode_to(std::span<std::byte>, const blfx::encode_options&) const { return {}; }
  blfx::result<void> encode_with(const blfx::encode_options& o, const blfx::output_provider& output) const {
    try {
      (void)frame->encode_with(o, output);
    } catch (const std::bad_alloc&) {
      ++*thrown;
    }
    return {};
  }
};

// Where the writer's next object goes: noted by a write that then fails.
struct noting_struct {
  std::uintptr_t* at = nullptr;
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return std::uint64_t{64}; }
  blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options&) const {
    *at = reinterpret_cast<std::uintptr_t>(out.data());
    return blfx::test::failed(blfx::error{errc::invalid_argument, 0, 0, 0, false, {}});
  }
};

// A blfx struct takes room in the container that still holds an earlier
// container's object of its size, is refused (its payload lies there), and
// making the error fails: a type that hides the exception writes nothing,
// not the old object.
TEST(WriterAlloc, HiddenAllocationFailureAfterTheRoomWasTakenWritesNothing) {
#if BLFX_DEBUG_VIEWS
  GTEST_SKIP() << "the room is an allocation of its own, gone after each write";
#else
  writer_options o;
  o.compression_level = 0;
  auto s = blfx::test::make_sink_writer(o);
  std::uintptr_t at = 0;
  ASSERT_FALSE(s->write(noting_struct{&at}).has_value());
  blfx::ethernet_frame frame;
  const std::vector<std::byte> payload(10, std::byte{0x44});
  frame.payload = std::span<const std::byte>(payload);
  ASSERT_TRUE(s->write(frame).has_value());  // 74 bytes at offset 0
  ASSERT_TRUE(s->flush(flush_mode::container).has_value());
  frame.payload = std::span<const std::byte>(reinterpret_cast<const std::byte*>(at) + 40, 10);
  int thrown = 0;
  cn::never_fail_size(debug_proxy_size());
  cn::fail_after(0);
  const auto r = s->write(hiding_frame{&frame, &thrown});
  cn::fail_after(-1);
  cn::never_fail_size(0);
  EXPECT_EQ(thrown, 1);
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_object);
  EXPECT_EQ(s->statistics().object_count, 1u);
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(blfx::test::read_all(s.bytes()).objects(), 1u);
#endif
}

// Every allocation in turn is made to fail, from create() to close(). After
// the throw the caller goes on as a careless one would (the remaining
// writes, a flush, close()); the file then reads cleanly: a prefix of the
// objects, as many as 0x20 says, at most followed by the start of one cut
// object (truncated).
TEST(WriterAlloc, EveryAllocationFailureLeavesReadableFile) {
  std::vector<std::vector<std::byte>> objects;
  for (std::uint32_t i = 0; i < 3000; ++i) {
    objects.push_back(make_object(i % 3 == 0 ? 72 : 86, 56 + (i % 5), i + 1));
  }
  cn::never_fail_size(debug_proxy_size());
  int failures = 0;
  for (int k = 0;; ++k) {
    SCOPED_TRACE(k);
    auto state = std::make_shared<blfx::test::sink_state>();
    std::optional<blfx::writer> w;
    const int before = cn::injected_failures();
    bool threw = false;
    std::size_t next = 0;
    try {
      cn::fail_after(k);
      writer_options o;
      o.compression_level = k % 2 == 0 ? 6 : 0;
      auto made = blfx::writer::create(std::make_unique<blfx::test::failing_sink>(state), o);
      if (!made) {
        cn::fail_after(-1);
        FAIL() << made.error().message;
      }
      w.emplace(std::move(made).value());
      for (; next < objects.size(); ++next) {
        if (next == 2000) {
          (void)w->flush(flush_mode::container);
        }
        (void)blfx::test::write_bytes(*w, objects[next]);
      }
      (void)w->close();
      cn::fail_after(-1);
    } catch (const std::bad_alloc&) {
      cn::fail_after(-1);
      threw = true;
    }
    if (cn::injected_failures() == before) {
      EXPECT_FALSE(threw);
      break;
    }
    ++failures;
    ASSERT_TRUE(threw);
    if (!w) {
      continue;  // create() threw: no writer
    }
    // The careless caller: the rest of the objects, a flush, close().
    for (++next; next < objects.size(); ++next) {
      (void)blfx::test::write_bytes(*w, objects[next]);
    }
    (void)w->flush(flush_mode::both);
    (void)w->close();
    const auto out = blfx::test::read_all(state->bytes);
    ASSERT_FALSE(out.open_error.has_value());
    ASSERT_TRUE(out.ended);
    const auto got = out.object_events();
    const auto counted = read_le(state->bytes, 0x20, 4);
    ASSERT_EQ(got.size(), counted);
    for (std::size_t i = 0; i < got.size(); ++i) {
      ASSERT_EQ(got[i].bytes, objects[i]) << i;
    }
    const auto errors = out.errors();
    ASSERT_LE(errors.size(), 1u);
    if (!errors.empty()) {
      EXPECT_EQ(errors[0], errc::truncated);
    }
    EXPECT_EQ(read_le(state->bytes, 0x10, 8), state->bytes.size());
  }
  cn::never_fail_size(0);
  EXPECT_GT(failures, 5);
}

// close() of a writer over a file it opened (a closing_test_sink, closed
// and destroyed by the writer as its own file), while each allocation of
// close() in turn fails, in two cases: a failed writer whose header rewrite
// and close fail too, and a sound writer whose close alone fails. The
// exception leaves close(); the writer never calls the sink after closing
// it, nor a destroyed sink; the next close() returns the error an
// uninterrupted close() returns, or, when the throw came while the close's
// own error was being made, the same with the close named as interrupted
// (never success); the file is closed once in all and the writer is closed.
// A write() and a flush() made between the throw and the retry are refused
// (errc::invalid_state once close() has rewritten the header, else the
// failed writer's own error) and add nothing to the file.
TEST(WriterAlloc, CloseOfOwnFileUnderAllocationFailure) {
  struct run {
    std::shared_ptr<blfx::test::sink_state> state = std::make_shared<blfx::test::sink_state>();
    std::optional<blfx::writer> w;
  };
  const auto prepare = [](bool writer_failed) {
    run r;
    writer_options o;
    o.compression_level = 0;
    auto made =
        blfx::detail::writer_access::create_closing(std::make_unique<blfx::test::closing_test_sink>(r.state), o);
    if (!made) {
      throw std::runtime_error(made.error().message);
    }
    r.w.emplace(std::move(made).value());
    if (!blfx::test::write_bytes(*r.w, make_object(86, 56, 1)) || !r.w->flush(flush_mode::container)) {
      throw std::runtime_error("the first container was not written");
    }
    if (writer_failed) {
      (void)blfx::test::write_bytes(*r.w, make_object(86, 56, 2));
      r.state->fail_write = r.state->writes;
      if (r.w->flush(flush_mode::container)) {
        throw std::runtime_error("the second container's write did not fail");
      }
      r.state->fail_write_at = true;
    }
    r.state->fail_close = true;
    return r;
  };
  const std::string interrupted = "closing the file was interrupted by an exception";
  cn::never_fail_size(debug_proxy_size());
  for (const bool writer_failed : {true, false}) {
    SCOPED_TRACE(writer_failed ? "failed writer" : "sound writer");
    std::string want;
    {
      run r = prepare(writer_failed);
      auto c = r.w->close();
      ASSERT_FALSE(c.has_value());
      want = c.error().message;
    }
    const auto cut = want.find("; closing the file failed: ");
    const std::string want_interrupted =
        cut == std::string::npos ? interrupted : want.substr(0, cut) + "; " + interrupted;
    int failures = 0;
    int interrupted_seen = 0;
    for (int k = 0;; ++k) {
      SCOPED_TRACE(k);
      run r = prepare(writer_failed);
      const int before = cn::injected_failures();
      bool threw = false;
      try {
        cn::fail_after(k);
        auto c = r.w->close();
        cn::fail_after(-1);
        ASSERT_FALSE(c.has_value());
        EXPECT_EQ(c.error().message, want);
      } catch (const std::bad_alloc&) {
        cn::fail_after(-1);
        threw = true;
      }
      if (cn::injected_failures() == before) {
        EXPECT_FALSE(threw);
        EXPECT_EQ(r.state->closes, 1);
        EXPECT_TRUE(r.state->destroyed);
        break;
      }
      ++failures;
      ASSERT_TRUE(threw);
      // Between the throw and the retry, write() and flush() are refused.
      // The file's close is called only once close() has rewritten the
      // header: from then on the writer is closing (errc::invalid_state,
      // also for the failed writer); before, the writer has failed (the
      // failed writer, or the sound one whose sink threw while close()
      // wrote its empty data container or its closing tail, which the sink
      // allocates for) and reports its own failure.
      const bool closing = r.state->closes == 1;
      const bool sink_threw = !closing && !writer_failed;
      const int flushes_at_throw = r.state->flushes;
      const auto late_write = blfx::test::write_bytes(*r.w, make_object(86, 56, 3));
      const auto late_flush = r.w->flush(flush_mode::both);
      for (const auto* late : {&late_write, &late_flush}) {
        ASSERT_FALSE(late->has_value());
        if (closing) {
          EXPECT_EQ(late->error().code, errc::invalid_state);
          EXPECT_EQ(late->error().message, "the writer is closing; call close() again");
        } else {
          EXPECT_EQ(late->error().code, errc::io_error);
          if (sink_threw) {
            // The sound writer is failed by the throw: its own failure,
            // the interruption.
            EXPECT_EQ(late->error().message.rfind("a write was interrupted by an exception", 0), 0u)
                << late->error().message;
          }
        }
      }
      auto again = r.w->close();
      // A closing writer's file was synced (flush_for_close) before the
      // throw: the retry does not sync it again.
      if (closing) {
        EXPECT_EQ(r.state->flushes, flushes_at_throw);
      }
      ASSERT_FALSE(again.has_value());
      EXPECT_EQ(again.error().code, errc::io_error);
      if (again.error().message == want_interrupted) {
        ++interrupted_seen;
      } else if (sink_threw) {
        EXPECT_EQ(again.error().message,
                  "a write was interrupted by an exception; closing the file failed: closing_test_sink: close failed");
      } else {
        EXPECT_EQ(again.error().message, want);
      }
      EXPECT_EQ(r.w->close().error().message, again.error().message);
      EXPECT_TRUE(r.w->statistics().closed);
      EXPECT_EQ(r.state->closes, 1);
      EXPECT_EQ(r.state->calls_after_close, 0);
      EXPECT_TRUE(r.state->destroyed);
      // The first container is whole (and, for the sound writer, the header
      // was rewritten): blfx reads its object.
      const auto out = blfx::test::read_all(r.state->bytes);
      ASSERT_TRUE(out.ended);
      EXPECT_EQ(out.objects(), 1u);
    }
    EXPECT_GT(failures, 0);
    EXPECT_GT(interrupted_seen, 0);
  }
  cn::never_fail_size(0);
}

// close() over a caller's sink whose flush fails, and over a file the writer
// opened whose close fails, while each allocation of close() in turn fails.
// After the throw, the caller writes a small object and one larger than a
// container, ends the current container, calls every setter, reads the
// statistics, then calls close() again. Every write() that succeeds reaches
// the file and its count; once close() has rewritten the header (the writer
// is closing) every one of these calls is errc::invalid_state and changes
// nothing, and statistics() reports the header written, not closed; a setter
// that succeeds reaches the header; the writer never calls its own file
// after closing it (docs/format-notes.md §8).
TEST(WriterAlloc, CallsAfterCloseThrewPastHeaderRewrite) {
  const blfx::system_time start{2021, 3, 2, 9, 13, 14, 15, 678};
  cn::never_fail_size(debug_proxy_size());
  for (const bool own_file : {false, true}) {
    SCOPED_TRACE(own_file ? "own file, close fails" : "caller sink, flush fails");
    int closing_seen = 0;
    for (int k = 0;; ++k) {
      SCOPED_TRACE(k);
      auto state = std::make_shared<blfx::test::sink_state>();
      writer_options o;
      o.compression_level = 0;
      std::optional<blfx::writer> w;
      if (own_file) {
        auto made =
            blfx::detail::writer_access::create_closing(std::make_unique<blfx::test::closing_test_sink>(state), o);
        ASSERT_TRUE(made.has_value());
        w.emplace(std::move(made).value());
      } else {
        auto made = blfx::writer::create(std::make_unique<blfx::test::failing_sink>(state), o);
        ASSERT_TRUE(made.has_value());
        w.emplace(std::move(made).value());
      }
      ASSERT_TRUE(blfx::test::write_bytes(*w, make_object(86, 56, 1)).has_value());
      if (own_file) {
        state->fail_close = true;
      } else {
        state->fail_flush = true;
      }
      const int before = cn::injected_failures();
      bool threw = false;
      try {
        cn::fail_after(k);
        (void)w->close();
        cn::fail_after(-1);
      } catch (const std::bad_alloc&) {
        cn::fail_after(-1);
        threw = true;
      }
      if (cn::injected_failures() == before) {
        EXPECT_FALSE(threw);
        break;
      }
      ASSERT_TRUE(threw);
      const auto small = make_object(86, 56, 2);
      const auto large = make_object(200, 131072 + 64, 3);
      std::vector<blfx::result<void>> writes;
      writes.push_back(blfx::test::write_bytes(*w, small));
      writes.push_back(blfx::test::write_bytes(*w, large));
      const auto flushed = w->flush(flush_mode::container);
      const auto app = w->set_application(1, 2, 3, 4);
      const auto level = w->set_compression_level(1);
      const auto started = w->set_measurement_start(start);
      const auto comment = w->set_comment_attribute(u"N", u"V");
      const blfx::file_info stats = w->statistics();
      const bool closing = !writes[0].has_value() && writes[0].error().code == errc::invalid_state;
      if (closing) {
        ++closing_seen;
        const std::vector<blfx::result<void>>& ws = writes;
        for (const blfx::result<void>* r : {&ws[0], &ws[1], &flushed, &app, &level, &started, &comment}) {
          ASSERT_FALSE(r->has_value());
          EXPECT_EQ(r->error().code, errc::invalid_state);
          EXPECT_EQ(r->error().message, "the writer is closing; call close() again");
        }
        // The header close() wrote, the writer not yet closed.
        EXPECT_FALSE(stats.closed);
        EXPECT_EQ(stats.object_count, 1u);
        EXPECT_EQ(stats.application_id, 0u);
        EXPECT_EQ(stats.file_length, read_le(state->bytes, 0x10, 8));
      }
      std::size_t accepted = 0;
      for (const auto& r : writes) {
        if (r.has_value()) {
          ++accepted;
        }
      }
      (void)w->close();
      EXPECT_TRUE(w->statistics().closed);
      EXPECT_EQ(state->calls_after_close, 0);
      const auto out = blfx::test::read_all(state->bytes);
      ASSERT_FALSE(out.open_error.has_value());
      ASSERT_TRUE(out.ended);
      EXPECT_TRUE(out.errors().empty());
      // The header counts the file's objects. An object accepted after the
      // throw means close() had not failed the writer (its first object was
      // written whole), and it is in the file; a closing writer's file holds
      // the first object only.
      EXPECT_EQ(read_le(state->bytes, 0x20, 4), out.objects());
      if (accepted != 0) {
        EXPECT_EQ(out.objects(), 1 + accepted);
      }
      if (closing) {
        EXPECT_EQ(out.objects(), 1u);
      }
      EXPECT_EQ(read_le(state->bytes, 0x0C, 1), app.has_value() ? 1u : 0u);
    }
    EXPECT_GT(closing_seen, 0);
  }
  cn::never_fail_size(0);
}

// The file-sink registry (src/io/file_sink_registry.hpp): registering a
// sink, looking it up and removing it allocate nothing.
TEST(WriterAlloc, FileSinkRegistryAllocatesNothing) {
  blfx::detail::file_sink_registry& registry = blfx::detail::file_sink_registry::get();
  blfx::test::closing_test_sink sink(std::make_shared<blfx::test::sink_state>());
  blfx::detail::file_sink_hook hook;
  cn::reset();
  registry.insert(hook, sink);
  const bool found = registry.find(&sink) == &sink;
  const bool registered = hook.registered();
  hook.unregister();
  const bool gone = registry.find(&sink) == nullptr;
  const cn::stats st = cn::snapshot();
  EXPECT_TRUE(found);
  EXPECT_TRUE(registered);
  EXPECT_TRUE(gone);
  EXPECT_EQ(st.count, 0u);
}

// create_file_sink() while each of its allocations in turn fails: the
// std::bad_alloc leaves the registry as it was; once none fails, the sink is
// registered.
TEST(WriterAlloc, CreateFileSinkAllocationFailureLeavesTheRegistry) {
  std::random_device rd;
  const std::filesystem::path dir = std::filesystem::temp_directory_path() /
                                    ("blfx_alloc_sink_" + std::to_string(rd()) + "_" + std::to_string(rd()));
  std::filesystem::create_directories(dir);
  const std::filesystem::path path = dir / "s.blf";
  blfx::detail::file_sink_registry& registry = blfx::detail::file_sink_registry::get();
  const std::size_t registered = registry.size();
  cn::never_fail_size(debug_proxy_size());
  int failures = 0;
  for (int k = 0;; ++k) {
    SCOPED_TRACE(k);
    const int before = cn::injected_failures();
    bool threw = false;
    try {
      cn::fail_after(k);
      auto sink = blfx::create_file_sink(path);
      cn::fail_after(-1);
      ASSERT_TRUE(sink.has_value());
      EXPECT_EQ(registry.size(), registered + 1);
      EXPECT_TRUE(registry.contains(sink.value().get()));
    } catch (const std::bad_alloc&) {
      cn::fail_after(-1);
      threw = true;
    }
    EXPECT_EQ(registry.size(), registered);
    if (cn::injected_failures() == before) {
      EXPECT_FALSE(threw);
      break;
    }
    ++failures;
    EXPECT_TRUE(threw);
  }
  cn::never_fail_size(0);
  EXPECT_GT(failures, 0);
  std::error_code ignored;
  std::filesystem::remove_all(dir, ignored);
}

// close() of a writer over a registered file sink (as a create_file_sink()
// sink given to writer::create) whose header rewrite fails, while each
// allocation of close() in turn fails, with the sync at close on and off.
// Before the closing state a retried close() syncs again; after it, it does
// not. A throw before close() has finished its steps leaves them to be
// redone, the flush included (the writer cuts the sink back on the
// exception and the retry rewrites the header, which must reach the disk);
// a throw once the writer is closing (header rewritten, sink flushed) is
// followed by a close() that does not sync again.
TEST(WriterAlloc, RetriedCloseResyncsOnlyBeforeTheClosingState) {
  cn::never_fail_size(debug_proxy_size());
  for (const bool on : {true, false}) {
    SCOPED_TRACE(on ? "on" : "off");
    int closing_seen = 0;
    for (int k = 0;; ++k) {
      SCOPED_TRACE(k);
      auto state = std::make_shared<blfx::test::sink_state>();
      writer_options o;
      o.compression_level = 0;
      auto made = blfx::writer::create(std::make_unique<blfx::test::registered_test_sink>(state), o);
      ASSERT_TRUE(made.has_value());
      std::optional<blfx::writer> w;
      w.emplace(std::move(made).value());
      ASSERT_TRUE(w->set_sync_on_close(on).has_value());
      ASSERT_TRUE(blfx::test::write_bytes(*w, make_object(86, 56, 1)).has_value());
      state->fail_write_at = true;
      const int before = cn::injected_failures();
      bool threw = false;
      try {
        cn::fail_after(k);
        (void)w->close();
        cn::fail_after(-1);
      } catch (const std::bad_alloc&) {
        cn::fail_after(-1);
        threw = true;
      }
      if (cn::injected_failures() == before) {
        EXPECT_FALSE(threw);
        EXPECT_EQ(state->flushes + state->skipped_syncs, 1);
        break;
      }
      ASSERT_TRUE(threw);
      const int syncs = state->flushes + state->skipped_syncs;
      // The setter is refused only once close() has flushed (closing).
      const auto probe = w->set_sync_on_close(on);
      const bool closing = !probe.has_value();
      if (closing) {
        ++closing_seen;
        EXPECT_EQ(probe.error().message, "the writer is closing; call close() again");
        EXPECT_EQ(syncs, 1);
      }
      const auto again = w->close();
      ASSERT_FALSE(again.has_value());
      EXPECT_EQ(state->flushes + state->skipped_syncs, closing ? syncs : syncs + 1);
      EXPECT_EQ(state->skipped_syncs, on ? 0 : state->flushes + state->skipped_syncs);
      EXPECT_EQ(state->closes, 0);
    }
    EXPECT_GT(closing_seen, 0);
  }
  cn::never_fail_size(0);
}

// The seek index is allocated once, at create (docs/format-notes.md §15):
// after a warm-up of 2401 objects, 3002 more (three entries due, at
// ordinals 3002, 4003 and 5004) through write(object_view) and through a
// typed write allocate nothing, at level 0 and 6.
TEST(WriterAlloc, SeekIndexNoAllocationPerWrite) {
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    writer_options o;
    o.compression_level = level;
    auto c = make_counted(o);
    ASSERT_TRUE(c.w.has_value());
    blfx::writer& w = *c.w;
    const auto object = make_object(86, 56, 1);
    const auto view = blfx::object_view::from_bytes(object).value();
    // Warm-up: the typed buffer grows once, and the copy buffer of an
    // object crossing a container's end (2341 objects of 56 bytes cross the
    // first container's end) once.
    ASSERT_TRUE(w.write(image_struct_two_calls{{&object}}).has_value());
    for (int i = 0; i < 2400; ++i) {
      ASSERT_TRUE(w.write(view).has_value());
    }
    cn::reset();
    for (int i = 0; i < 1501; ++i) {
      ASSERT_TRUE(w.write(view).has_value());
      ASSERT_TRUE(w.write(image_struct_two_calls{{&object}}).has_value());
    }
    const cn::stats s = cn::snapshot();
    EXPECT_EQ(s.count, 0u);
    ASSERT_TRUE(w.close().has_value());
  }
}

// close() of a writer holding 1002001 objects (a full index thinned once,
// 500 entries) writes its tail without allocating (level 0 and 6).
TEST(WriterAlloc, CloseWritesTailWithoutAllocating) {
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    writer_options o;
    o.compression_level = level;
    auto c = make_counted(o);
    ASSERT_TRUE(c.w.has_value());
    blfx::writer& w = *c.w;
    const auto object = make_object(86, 16, 1);
    const auto view = blfx::object_view::from_bytes(object).value();
    for (int i = 0; i < 1002001; ++i) {
      ASSERT_TRUE(w.write(view).has_value());
    }
    const std::uint64_t before = c.sink->size();
    cn::reset();
    ASSERT_TRUE(w.close().has_value());
    const cn::stats s = cn::snapshot();
    EXPECT_EQ(s.count, 0u);
    EXPECT_GT(c.sink->size(), before);
    EXPECT_NE(w.statistics().tail_offset, 0u);  // the tail was written
  }
}

// Metadata documents (blfx/writer.hpp, write_metadata): a document
// allocates only the growth of the writer's document list (doubling from
// 16 entries) and, once, the copy of a document whose chunks do not fit the
// room left, kept for later ones; 5,000 documents of 6,000 bytes make at
// most ceil(log2(5000 / 16)) + 1 = 10 list allocations and that one copy.
// Objects written after them, and close(), allocate nothing.
TEST(WriterAlloc, MetadataAllocatesOnlyItsEntry) {
  auto c = make_counted(writer_options{});
  ASSERT_TRUE(c.w.has_value());
  blfx::writer& w = *c.w;
  std::vector<std::byte> doc(6000);
  for (std::size_t i = 0; i < doc.size(); ++i) {
    doc[i] = static_cast<std::byte>(i & 0xFF);
  }
  cn::reset();
  for (int i = 0; i < 5000; ++i) {
    ASSERT_TRUE(w.write_metadata(std::span<const std::byte>{doc}, 1).has_value()) << i;
  }
  cn::stats s = cn::snapshot();
  EXPECT_LE(s.count, 11u);
  EXPECT_GE(s.count, 10u);
  // The largest is the list of 8192 entries of 16 bytes; MSVC's
  // std::allocator adds up to 47 bytes to a block of 4096 bytes or more
  // (alignment and, in debug builds, a sentinel).
  EXPECT_LE(s.largest, 8192u * 16u + 64u);
  const auto object = make_object(86, 56, 1);
  const auto view = blfx::object_view::from_bytes(object).value();
  cn::reset();
  for (int i = 0; i < 5000; ++i) {
    ASSERT_TRUE(w.write(view).has_value());
  }
  ASSERT_TRUE(w.close().has_value());
  s = cn::snapshot();
  EXPECT_EQ(s.count, 0u);
  EXPECT_NE(w.statistics().tail_offset, 0u);
}

// The list's growth fails (the first allocation of a 6,000-byte document
// after three objects): std::bad_alloc propagates before any chunk is
// placed, and the writer is not failed: its count is still 3, an object and
// an 8-byte document are then written, and the closed file counts 5 objects
// and lists that one document.
TEST(WriterAlloc, MetadataListGrowthFailsFirst) {
  auto state = std::make_shared<blfx::test::sink_state>();
  auto made = blfx::writer::create(std::make_unique<blfx::test::failing_sink>(state), writer_options{});
  ASSERT_TRUE(made.has_value());
  blfx::writer& w = made.value();
  const auto object = make_object(86, 56, 1);
  for (int i = 0; i < 3; ++i) {
    ASSERT_TRUE(blfx::test::write_bytes(w, object).has_value());
  }
  const std::vector<std::byte> doc(6000, std::byte{'d'});
  cn::never_fail_size(debug_proxy_size());
  const int before = cn::injected_failures();
  cn::fail_after(0);
  bool threw = false;
  try {
    (void)w.write_metadata(std::span<const std::byte>{doc}, 1);
  } catch (const std::bad_alloc&) {
    threw = true;
  }
  cn::fail_after(-1);
  cn::never_fail_size(0);
  ASSERT_TRUE(threw);
  EXPECT_EQ(cn::injected_failures(), before + 1);
  EXPECT_EQ(w.statistics().object_count, 3u) << "chunks were placed";
  const auto again = blfx::test::write_bytes(w, object);
  ASSERT_TRUE(again.has_value()) << again.error().message;
  const auto small = w.write_metadata(std::string_view{"8 bytes!"}, 1);
  ASSERT_TRUE(small.has_value()) << small.error().message;
  ASSERT_TRUE(w.close().has_value());
  EXPECT_EQ(read_le(state->bytes, 0x20, 4), 5u);
  const auto parts = blfx::test::closed_parts(state->bytes);
  std::vector<std::byte> padded(144);
  padded.insert(padded.end(), parts.tail.begin(), parts.tail.end());
  const auto tail = blfx::test::walk_file(padded);
  ASSERT_TRUE(tail.clean) << tail.problem;
  ASSERT_EQ(tail.stream.size(), 56u + 60u + 16u);
  EXPECT_EQ(read_le(tail.stream, 56 + 32 + 20, 4), 1u);
}

// The copy of a document whose chunks do not fit the room left fails (its
// buffer's first growth: the list already has room): std::bad_alloc
// propagates before any chunk is placed, nothing reaches the sink, and the
// writer is not failed: the same document is then written and listed.
TEST(WriterAlloc, MetadataCopyGrowthFailsFirst) {
  auto state = std::make_shared<blfx::test::sink_state>();
  blfx::writer_options o;
  o.compression_level = 0;
  auto made = blfx::writer::create(std::make_unique<blfx::test::failing_sink>(state), o);
  ASSERT_TRUE(made.has_value());
  blfx::writer& w = made.value();
  ASSERT_TRUE(w.write_metadata(std::string_view{"8 bytes!"}, 1).has_value());  // the list: 16 entries
  ASSERT_TRUE(blfx::test::write_bytes(w, make_object(86, 130000, 1)).has_value());
  const std::vector<std::byte> doc(3000, std::byte{'d'});  // two chunks, 3104 bytes: 1016 bytes of room
  const std::size_t written = state->bytes.size();
  cn::never_fail_size(debug_proxy_size());
  const int before = cn::injected_failures();
  cn::fail_after(0);
  bool threw = false;
  try {
    (void)w.write_metadata(std::span<const std::byte>{doc}, 2);
  } catch (const std::bad_alloc&) {
    threw = true;
  }
  cn::fail_after(-1);
  cn::never_fail_size(0);
  ASSERT_TRUE(threw);
  EXPECT_EQ(cn::injected_failures(), before + 1);
  EXPECT_EQ(state->bytes.size(), written) << "bytes reached the sink";
  EXPECT_EQ(w.statistics().object_count, 2u) << "chunks were placed";
  const auto again = w.write_metadata(std::span<const std::byte>{doc}, 2);
  ASSERT_TRUE(again.has_value()) << again.error().message;
  ASSERT_TRUE(w.close().has_value());
  EXPECT_EQ(read_le(state->bytes, 0x20, 4), 4u);
  const auto parts = blfx::test::closed_parts(state->bytes);
  std::vector<std::byte> padded(144);
  padded.insert(padded.end(), parts.tail.begin(), parts.tail.end());
  const auto tail = blfx::test::walk_file(padded);
  ASSERT_TRUE(tail.clean) << tail.problem;
  ASSERT_EQ(tail.stream.size(), 56u + 60u + 2u * 16u);
  EXPECT_EQ(read_le(tail.stream, 56 + 32 + 20, 4), 2u);
}

// Comment attributes (blfx/writer.hpp, set_comment_attribute): a set
// allocates (its copy of the text and its place in the writer's store);
// close() writes them, 1,000 small ones and one value of 70,000 characters
// across the final region's containers, without allocating (levels 0 and
// 6).
TEST(WriterAlloc, CloseWritesAttributesWithoutAllocating) {
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    writer_options o;
    o.compression_level = level;
    auto c = make_counted(o);
    ASSERT_TRUE(c.w.has_value());
    blfx::writer& w = *c.w;
    ASSERT_TRUE(blfx::test::write_bytes(w, make_object(86, 56, 1)).has_value());
    cn::reset();
    ASSERT_TRUE(w.set_comment_attribute(u"N", u"V").has_value());
    EXPECT_GT(cn::snapshot().count, 0u);
    for (int i = 0; i < 1000; ++i) {
      const std::u16string name = u"a" + std::u16string(1, static_cast<char16_t>(u'0' + i % 10)) +
                                  std::u16string(1, static_cast<char16_t>(u'A' + i / 10 % 26)) +
                                  std::u16string(1, static_cast<char16_t>(u'a' + i / 260));
      ASSERT_TRUE(w.set_comment_attribute(name, u"value").has_value()) << i;
    }
    ASSERT_TRUE(w.set_comment_attribute(u"x", std::u16string(70000, u'x')).has_value());
    const std::uint64_t before = c.sink->size();
    cn::reset();
    ASSERT_TRUE(w.close().has_value());
    const cn::stats s = cn::snapshot();
    EXPECT_EQ(s.count, 0u);
    EXPECT_GT(c.sink->size(), before);
    if (level == 0) {
      EXPECT_GT(w.statistics().final_length, 140000u);
    }
  }
}

// Each allocation of a set failing in turn: std::bad_alloc propagates and
// the store is as it was (the earlier value of a name kept); the closed
// file lists exactly the attributes whose sets returned.
TEST(WriterAlloc, AttributeSetAllocationFailureStoresNothing) {
  cn::never_fail_size(debug_proxy_size());
  int failures_seen = 0;
  for (int k = 0;; ++k) {
    SCOPED_TRACE(k);
    auto state = std::make_shared<blfx::test::sink_state>();
    writer_options o;
    o.compression_level = 0;
    auto made = blfx::writer::create(std::make_unique<blfx::test::failing_sink>(state), o);
    ASSERT_TRUE(made.has_value());
    blfx::writer& w = made.value();
    ASSERT_TRUE(w.set_comment_attribute(u"N", u"old").has_value());
    const int before = cn::injected_failures();
    bool threw_new = false;
    bool threw_replace = false;
    cn::fail_after(k);
    try {
      (void)w.set_comment_attribute(u"M", std::u16string(100, u'm'));
    } catch (const std::bad_alloc&) {
      threw_new = true;
    }
    try {
      (void)w.set_comment_attribute(u"N", std::u16string(100, u'n'));
    } catch (const std::bad_alloc&) {
      threw_replace = true;
    }
    cn::fail_after(-1);
    if (cn::injected_failures() == before) {
      EXPECT_FALSE(threw_new || threw_replace);
      break;
    }
    ++failures_seen;
    ASSERT_TRUE(w.close().has_value());
    auto r = blfx::reader::open(blfx::make_memory_source(state->bytes));
    ASSERT_TRUE(r.has_value());
    const auto attributes = r.value().tail().comment_attributes();
    ASSERT_EQ(attributes.size(), threw_new ? 1u : 2u);
    const blfx::comment_attribute& n = attributes.back();
    EXPECT_EQ(n.name_utf16(), u"N");
    EXPECT_EQ(n.value_utf16(), threw_replace ? std::u16string(u"old") : std::u16string(100, u'n'));
  }
  cn::never_fail_size(0);
  EXPECT_GT(failures_seen, 0);
}
