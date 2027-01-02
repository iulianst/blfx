// The writer's own object checks, the header's object count, the closing
// of a file the writer opened, the container's slot for an object built in
// place, and the writer's private entries called from inside a typed
// write (internal API: object views made directly, bypassing
// object_view::from_bytes, so that the writer's checks are tested on their
// own; a writer made over a test sink it closes as its own file;
// docs/format-notes.md §4, §8).
#include "api/view_access.hpp"
#include "api/writer_access.hpp"
#include "blf_builder.hpp"
#include "closing_test_sink.hpp"
#include "failing_sink.hpp"
#include "format/container_writer.hpp"
#include "format/object_writer.hpp"
#include "object_read.hpp"
#include "writer_helpers.hpp"

#include <blfx/object.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using blfx::errc;
using blfx::flush_mode;
using blfx::test::make_object;
using blfx::test::make_sink_writer;
using blfx::test::read_le;
using blfx::test::write_bytes;

blfx::object_view raw_view(const std::vector<std::byte>& bytes) {
  return blfx::detail::view_access::make(blfx::object_header{}, bytes, 0, blfx::object_flags::none, nullptr, 0);
}

// A writer over a closing_test_sink, closed by the writer as its own file.
blfx::writer own_file_writer(const std::shared_ptr<blfx::test::sink_state>& state) {
  blfx::writer_options o;
  o.compression_level = 0;
  auto made = blfx::detail::writer_access::create_closing(std::make_unique<blfx::test::closing_test_sink>(state), o);
  if (!made) {
    throw std::runtime_error("create_closing failed: " + made.error().message);
  }
  return std::move(made).value();
}

}  // namespace

// write() refuses, writing nothing, a view whose bytes do not hold a
// well-formed object, whatever made the view.
TEST(Writer, RefusesBadSignatureAndOszBelow16) {
  auto s = make_sink_writer();
  auto bad_sig = make_object(86, 56, 1);
  bad_sig[0] = std::byte{'X'};
  blfx::test::object_options size_8;
  size_8.object_size = 8;
  const auto osz8 = make_object(200, 16, 1, size_8);
  blfx::test::object_options size_20;
  size_20.object_size = 20;
  const auto osz20 = make_object(200, 16, 1, size_20);
  blfx::test::object_options size_12;
  size_12.object_size = 12;
  const auto osz12_long = make_object(200, 40, 1, size_12);
  for (const std::vector<std::byte>* bytes : {static_cast<const std::vector<std::byte>*>(&bad_sig), &osz8, &osz20, &osz12_long}) {
    auto r = s->write(raw_view(*bytes));
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, errc::invalid_object);
  }
  const auto short_object = make_object(200, 16, 1);
  const std::vector<std::byte> cut(short_object.begin(), short_object.begin() + 15);
  auto r = s->write(raw_view(cut));
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_object);
  EXPECT_EQ(s->statistics().object_count, 0u);
  EXPECT_EQ(s->statistics().uncompressed_size, 144u);
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(blfx::test::no_object_file_problem(s.bytes()), "");
  // A size field of 16 on a 16-byte object is written.
  auto t = make_sink_writer();
  EXPECT_TRUE(t->write(raw_view(short_object)).has_value());
}

// The header's 32-bit object count saturates at 2^32 - 1, never wraps.
TEST(Writer, HeaderObjectCountSaturates) {
  using blfx::detail::header_object_count;
  EXPECT_EQ(header_object_count(0), 0u);
  EXPECT_EQ(header_object_count(4294967294u), 4294967294u);
  EXPECT_EQ(header_object_count(4294967295u), 4294967295u);
  EXPECT_EQ(header_object_count(4294967296u), 4294967295u);
  EXPECT_EQ(header_object_count(4294967297u), 4294967295u);
  EXPECT_EQ(header_object_count(~std::uint64_t{0}), 4294967295u);
}

// The writer's header counts through header_object_count: 2^32 + 1 objects
// read as 2^32 - 1 in statistics() and in the closed file's 0x20, not as 1.
TEST(Writer, HeaderObjectCountSaturatesInHeader) {
  auto s = make_sink_writer();
  ASSERT_TRUE(write_bytes(*s, make_object(86, 56, 1)).has_value());
  blfx::detail::writer_access::count_more_objects(*s, std::uint64_t{1} << 32);
  EXPECT_EQ(s->statistics().object_count, 4294967295u);
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(read_le(s.bytes(), 0x20, 4), 4294967295u);
}

// A file the writer opened is closed by close(), once, after the header was
// rewritten and flushed; the sink is then destroyed. A failing close is
// close()'s error (named after the writer's own error when it had failed),
// and a second close() returns it again.
TEST(Writer, OwnFileClosedOnceAndItsErrorReported) {
  {
    auto state = std::make_shared<blfx::test::sink_state>();
    auto w = own_file_writer(state);
    ASSERT_TRUE(write_bytes(w, make_object(86, 56, 1)).has_value());
    ASSERT_TRUE(w.close().has_value());
    EXPECT_EQ(state->closes, 1);
    EXPECT_EQ(state->calls_after_close, 0);
    EXPECT_TRUE(state->destroyed);
    EXPECT_EQ(read_le(state->bytes, 0x20, 4), 1u);
    EXPECT_TRUE(w.close().has_value());
  }
  {
    auto state = std::make_shared<blfx::test::sink_state>();
    auto w = own_file_writer(state);
    ASSERT_TRUE(write_bytes(w, make_object(86, 56, 1)).has_value());
    state->fail_close = true;
    auto c = w.close();
    ASSERT_FALSE(c.has_value());
    EXPECT_EQ(c.error().code, errc::io_error);
    EXPECT_NE(c.error().message.find("closing_test_sink: close failed"), std::string::npos) << c.error().message;
    EXPECT_EQ(state->closes, 1);
    EXPECT_EQ(state->calls_after_close, 0);
    EXPECT_TRUE(state->destroyed);
    EXPECT_EQ(read_le(state->bytes, 0x20, 4), 1u);  // the header was rewritten before the close
    auto again = w.close();
    ASSERT_FALSE(again.has_value());
    EXPECT_EQ(again.error().message, c.error().message);
  }
  {
    auto state = std::make_shared<blfx::test::sink_state>();
    auto w = own_file_writer(state);
    ASSERT_TRUE(write_bytes(w, make_object(86, 56, 1)).has_value());
    state->fail_write = state->writes;
    ASSERT_FALSE(w.flush(flush_mode::container).has_value());
    state->fail_close = true;
    auto c = w.close();
    ASSERT_FALSE(c.has_value());
    const std::string& m = c.error().message;
    EXPECT_EQ(m.find("failing_sink: write failed"), 0u) << m;
    EXPECT_NE(m.find("closing the file failed: closing_test_sink: close failed"), std::string::npos) << m;
    EXPECT_EQ(state->closes, 1);
    EXPECT_TRUE(state->destroyed);
  }
}

// classify_object() (the writes' one reading of the object rules) gives
// each object the first rule it breaks, in the order writer.hpp states, and
// check_object() the errc and message of that rule; for an object of 32 bytes
// or more, head_is_writable() (the one reading of an object placed with room
// after it) is true for exactly the objects classified ok. Expected values are worked
// from the rules here, not taken from the classifier: spans below, at and
// above 16 bytes and above the cap, each signature byte wrong, size fields
// of 15, 16, the span's size, one either side of it and the span's size
// with a high byte set (0x00010038 against 56 bytes), types 10, 1, 65 and
// 0x0A00000A, with and without container objects allowed.
TEST(Writer, ObjectClassifiedByTheDefinedRules) {
  using blfx::detail::object_class;
  std::size_t counts[8] = {};
  const auto expect_class = [&](std::span<const std::byte> s, bool allow, object_class want, std::uint32_t field) {
    const auto v = blfx::detail::classify_object(s, allow);
    EXPECT_EQ(static_cast<int>(v.kind), static_cast<int>(want));
    if (s.size() >= 32 && want != object_class::too_large) {
      const auto head = blfx::detail::read_object_head(s.data());
      EXPECT_EQ(blfx::detail::head_is_writable(head, static_cast<std::uint32_t>(s.size()), allow),
                want == object_class::ok);
    }
    const auto checked = blfx::detail::check_object(s, allow);
    ++counts[static_cast<int>(want)];
    if (want == object_class::ok) {
      EXPECT_TRUE(checked.has_value());
      return;
    }
    ASSERT_FALSE(checked.has_value());
    const std::string n = std::to_string(s.size());
    const std::string f = std::to_string(field);
    std::string message;
    blfx::errc code = blfx::errc::invalid_object;
    switch (want) {
      case object_class::too_large:
        code = blfx::errc::invalid_argument;
        message = "an object of " + n + " bytes is larger than the reader's default object cap of " +
                  std::to_string(blfx::detail::max_written_object) + " bytes";
        break;
      case object_class::too_small: message = "an object needs at least 16 bytes, got " + n; break;
      case object_class::no_lobj: message = "the object does not start with \"LOBJ\""; break;
      case object_class::size_below_16: message = "object size " + f + " is below 16"; break;
      case object_class::size_mismatch: message = "object size " + f + " differs from the " + n + " bytes given"; break;
      case object_class::time_offset: message = "the object's time offset reaches 2^63 nanoseconds"; break;
      default:
        message = "a type-10 object (a log container) would end the reference reader's read; "
                  "writer_options::allow_container_objects writes it";
        break;
    }
    EXPECT_EQ(checked.error().code, code);
    EXPECT_EQ(checked.error().message, message);
  };
  for (const std::size_t span_size : {0u, 4u, 15u, 16u, 17u, 32u, 48u, 56u, 57u}) {
    for (int signature = 0; signature < 5; ++signature) {  // 0: "LOBJ"; 1-4: byte signature - 1 wrong
      for (const std::uint64_t size_field :
           {std::uint64_t{15}, std::uint64_t{16}, std::uint64_t{span_size}, std::uint64_t{span_size} + 1,
            std::uint64_t{span_size} - 1, std::uint64_t{span_size} | 0x00010000u,
            std::uint64_t{span_size} | 0x01000000u}) {
        for (const std::uint32_t type : {10u, 1u, 65u, 0x0A00000Au}) {
          for (const bool allow : {false, true}) {
            std::vector<std::byte> o(std::max<std::size_t>(span_size, 16));
            const char lobj[4] = {'L', 'O', 'B', 'J'};
            for (std::size_t i = 0; i < 4; ++i) {
              o[i] = static_cast<std::byte>(lobj[i]);
            }
            if (signature != 0) {
              o[static_cast<std::size_t>(signature - 1)] ^= std::byte{0x20};
            }
            for (std::size_t i = 0; i < 4; ++i) {
              o[8 + i] = static_cast<std::byte>((size_field >> (8 * i)) & 0xFF);
              o[12 + i] = static_cast<std::byte>((type >> (8 * i)) & 0xFF);
            }
            const auto field = static_cast<std::uint32_t>(size_field & 0xFFFFFFFFu);
            object_class want = object_class::ok;
            if (span_size < 16) {
              want = object_class::too_small;
            } else if (signature != 0) {
              want = object_class::no_lobj;
            } else if (field < 16) {
              want = object_class::size_below_16;
            } else if (field != span_size) {
              want = object_class::size_mismatch;
            } else if (type == 10 && !allow) {
              want = object_class::container;
            }
            SCOPED_TRACE(::testing::Message() << span_size << " " << signature << " " << size_field << " " << type
                                              << " " << allow);
            expect_class(std::span<const std::byte>{o.data(), span_size}, allow, want, field);
          }
        }
      }
    }
  }
  // Above the cap, whatever the bytes hold; at the cap, written.
  std::vector<std::byte> big(blfx::detail::max_written_object + 1);
  const std::uint64_t n = big.size();
  const char lobj[4] = {'L', 'O', 'B', 'J'};
  for (std::size_t i = 0; i < 4; ++i) {
    big[i] = static_cast<std::byte>(lobj[i]);
    big[8 + i] = static_cast<std::byte>((n >> (8 * i)) & 0xFF);
  }
  big[12] = std::byte{1};
  expect_class(big, false, object_class::too_large, 0);
  big.pop_back();
  for (std::size_t i = 0; i < 4; ++i) {
    big[8 + i] = static_cast<std::byte>(((n - 1) >> (8 * i)) & 0xFF);
  }
  expect_class(big, false, object_class::ok, 0);

  // The time offset rule, last (format-notes §3 step 2, §8): every case of
  // time_offset_cases() on a 56-byte object; header versions 0, 2 and 0xFFFF
  // change nothing (the version is not looked at); a 32-byte object is
  // judged, 20- and 31-byte objects whose bytes from +16 are all 0xFF
  // (flags 0xFFFFFFFF and as much of a timestamp as they hold) carry none;
  // an earlier rule wins: a type-10 object is a container unless allowed,
  // then refused for its offset, and a size mismatch is that.
  for (const auto& c : blfx::test::time_offset_cases()) {
    for (const std::uint16_t version : {std::uint16_t{1}, std::uint16_t{0}, std::uint16_t{2}, std::uint16_t{0xFFFF}}) {
      SCOPED_TRACE(::testing::Message() << c.flags << " " << c.raw << " version " << version);
      blfx::test::object_options o;
      o.flags = c.flags;
      o.timestamp = c.raw;
      auto object = make_object(86, 56, 7, o);  // a version-1 header, then its version patched
      object[6] = static_cast<std::byte>(version & 0xFF);
      object[7] = static_cast<std::byte>(version >> 8);
      expect_class(object, false, c.refused ? object_class::time_offset : object_class::ok, 56);
    }
  }
  blfx::test::object_options ten_us;
  ten_us.flags = 1;
  ten_us.timestamp = 100000000000000000u;
  expect_class(make_object(86, 32, 8, ten_us), false, object_class::time_offset, 32);
  for (const std::uint32_t size : {20u, 31u}) {
    auto shorter = make_object(86, size, 9);
    std::fill(shorter.begin() + 16, shorter.end(), std::byte{0xFF});
    expect_class(shorter, false, object_class::ok, size);
  }
  expect_class(make_object(10, 56, 10, ten_us), false, object_class::container, 56);
  expect_class(make_object(10, 56, 10, ten_us), true, object_class::time_offset, 56);
  blfx::test::object_options mismatch = ten_us;
  mismatch.object_size = 57;
  expect_class(make_object(86, 56, 11, mismatch), false, object_class::size_mismatch, 57);

  for (const std::size_t c : counts) {
    EXPECT_GT(c, 0u);  // every class was met
  }
}

// A caller's type that is the bytes it holds, built in the writer's own
// room through encode_with().
struct held_bytes {
  const std::vector<std::byte>* bytes;
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return std::uint64_t{bytes->size()}; }
  blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options&) const {
    std::copy(bytes->begin(), bytes->end(), out.begin());
    return {};
  }
  blfx::result<void> encode_with(const blfx::encode_options& o, const blfx::output_provider& output) const {
    auto out = output.request(bytes->size());
    return out ? encode_to(out.value(), o) : blfx::test::failed(out.error());
  }
};

// One object written into a container that has room after it, each way an
// object can get there: refused with check_object()'s error and nothing
// placed, or placed with its type's pad, counted, and the last object of the
// header's 0x38 and of the closing tail's headers (format-notes §3, §7,
// §15). An object under 32 bytes takes the general path, the others the
// one that reads the header once, so sizes lie on both sides of 32; the
// flags and timestamps are on both sides of each limit; type 321 (65 + 256)
// has no row, so no pad.
TEST(Writer, ObjectWithRoomAfterItCheckedPaddedAndRecorded) {
  struct one {
    std::vector<std::byte> bytes;
    bool refused;
    std::uint32_t pad;
    blfx::detail::last_object last;
  };
  std::vector<one> cases;
  const auto add = [&](std::uint32_t type, std::uint32_t size, bool refused, const blfx::test::object_options& o) {
    const bool timed = size >= 32;
    cases.push_back({make_object(type, size, 3, o), refused, type == 65 || type == 96 ? size % 4 : 0,
                     {size, timed ? o.flags : 0, timed ? o.timestamp : 0}});
  };
  blfx::test::object_options good;
  good.timestamp = 5'000'000'000;
  for (const std::uint32_t size : {16u, 17u, 31u, 32u, 33u, 34u, 47u, 48u, 56u, 57u, 58u, 59u, 63u, 64u, 65u, 1027u}) {
    for (const std::uint32_t type : {86u, 65u, 96u, 321u}) {
      add(type, size, false, good);
    }
    add(10, size, true, good);
    for (const std::uint32_t field : {0u, 15u, size - 1, size + 1, size + 0x10000u}) {
      blfx::test::object_options o = good;
      o.object_size = field;
      add(86, size, true, o);
    }
    for (const char* signature : {"XOBJ", "LXBJ", "LOXJ", "LOBX"}) {
      blfx::test::object_options o = good;
      o.signature = signature;
      add(86, size, true, o);
    }
  }
  for (const std::uint32_t size : {32u, 57u}) {
    for (const auto& c : blfx::test::time_offset_cases()) {
      blfx::test::object_options o;
      o.flags = c.flags;
      o.timestamp = c.raw;
      add(65, size, c.refused, o);
    }
  }

  blfx::writer_options options;
  options.compression_level = 0;
  options.measurement_start = blfx::system_time{2026, 12, 1, 7, 10, 0, 0, 0};
  const auto earlier = make_object(86, 2000, 1);  // and the writer's own buffer takes its size
  const std::vector<std::byte> refused_bytes(1500, std::byte{0x44});
  using write_fn = blfx::result<void> (*)(blfx::writer&, const std::vector<std::byte>&);
  const write_fn ways[] = {
      [](blfx::writer& w, const std::vector<std::byte>& o) { return w.write(raw_view(o)); },
      [](blfx::writer& w, const std::vector<std::byte>& o) { return w.write(held_bytes{&o}); },
      // The C interface's copy, which answers with no error: check_object()'s
      // stands in for it. It reads the type and a size field of the
      // object's bytes first, as BLWriteObject does.
      [](blfx::writer& w, const std::vector<std::byte>& o) -> blfx::result<void> {
        const auto type = static_cast<std::uint32_t>(read_le(o, 12, 4));
        if (blfx::detail::writer_access::write_copy(w, o.data(), static_cast<std::uint32_t>(o.size()), type, nullptr)) {
          return {};
        }
        auto r = blfx::detail::check_object(o, false);
        return r ? blfx::test::failed({errc::invalid_state, 0, 0, 0, false, "a writable object was refused"})
                 : std::move(r);
      },
  };
  for (std::size_t way = 0; way < std::size(ways); ++way) {
    for (std::size_t i = 0; i < cases.size(); ++i) {
      const one& c = cases[i];
      SCOPED_TRACE(::testing::Message() << "way " << way << " case " << i << " size " << c.bytes.size());
      auto s = make_sink_writer(options);
      ASSERT_TRUE(s->write(held_bytes{&earlier}).has_value());
      // Refused, its bytes left where the next object goes: nothing may be
      // read past the end of an object shorter than 32 bytes (as flags,
      // these bytes carry no unit, so no rule would refuse them).
      ASSERT_FALSE(s->write(held_bytes{&refused_bytes}).has_value());
      const auto r = ways[way](*s, c.bytes);
      ASSERT_EQ(r.has_value(), !c.refused);
      if (c.refused) {
        const auto want = blfx::detail::check_object(c.bytes, false);
        ASSERT_FALSE(want.has_value());
        EXPECT_EQ(r.error().code, want.error().code);
        EXPECT_EQ(r.error().message, want.error().message);
      }
      ASSERT_TRUE(s->close().has_value());
      std::vector<std::byte> stream = earlier;
      if (!c.refused) {
        blfx::test::append(stream, c.bytes, c.pad);
      }
      const auto parts = blfx::test::closed_parts(s.bytes());
      ASSERT_TRUE(parts.has_tail);
      ASSERT_GE(parts.data.size(), 176 + stream.size());
      EXPECT_EQ(read_le(parts.data, 144 + 24, 4), stream.size());
      EXPECT_TRUE(std::equal(stream.begin(), stream.end(), parts.data.begin() + 176));
      EXPECT_EQ(read_le(parts.data, 0x20, 4), c.refused ? 1u : 2u);
      const blfx::detail::last_object before{2000, 2, 0};
      const blfx::detail::last_object& last = c.refused ? before : c.last;
      EXPECT_TRUE(blfx::test::same_time(blfx::test::read_time(parts.data, 0x38),
                                        blfx::detail::last_object_time(options.measurement_start, last)));
      // The tail region is stored: its container's header, then the first
      // tail object, with the last object of 32 bytes or more's fields.
      const blfx::detail::last_object& timed = last.object_size >= 32 ? last : before;
      ASSERT_GE(parts.tail.size(), 64u);
      EXPECT_EQ(read_le(parts.tail, 32 + 16, 4), timed.flags);
      EXPECT_EQ(read_le(parts.tail, 32 + 24, 8), timed.timestamp);
    }
  }
}

// The place of a due object (the 1001st) in the closing tail's seek index,
// when the object before it, or the one before that, fills a container
// exactly: the first is placed after the full container, the second in the
// next one, behind the object between (format-notes §15).
TEST(Writer, DueObjectAfterAFullContainerIndexed) {
  for (const bool one_between : {false, true}) {
    SCOPED_TRACE(one_between);
    blfx::writer_options options;
    options.compression_level = 0;
    auto s = make_sink_writer(options);
    const auto small = make_object(86, 32, 1);
    const std::uint32_t before = one_between ? 998 : 999;
    for (std::uint32_t i = 0; i < before; ++i) {
      ASSERT_TRUE(s->write(held_bytes{&small}).has_value());
    }
    const auto filling = make_object(86, 131072 - 32 * before, 2);
    ASSERT_TRUE(s->write(held_bytes{&filling}).has_value());
    if (one_between) {
      ASSERT_TRUE(s->write(held_bytes{&small}).has_value());
    }
    ASSERT_TRUE(s->write(held_bytes{&small}).has_value());
    ASSERT_TRUE(s->close().has_value());
    const auto parts = blfx::test::closed_parts(s.bytes());
    ASSERT_GE(parts.tail.size(), 32u + 56u + 24u);
    EXPECT_EQ(read_le(parts.tail, 32 + 56 + 8, 8), one_between ? 144u + 32u + 131072u : 144u);
    EXPECT_EQ(read_le(parts.tail, 32 + 56 + 16, 4), one_between ? 32u : 131072u);
  }
}

// The C interface's copy is refused, and read by nobody, by a writer that is
// closed, has failed, or is busy (a call from its sink); and the writer's own
// buffer still grows to the largest object written, in the container or not.
TEST(Writer, CopyNeedsAReadyWriter) {
  using blfx::detail::writer_access;
  static int copies;
  copies = 0;
  const auto counting = [](void* out, const void* in, std::size_t n) noexcept {
    ++copies;
    std::memcpy(out, in, n);
  };
  const auto object = make_object(86, 56, 1);
  const auto larger = make_object(86, 5000, 2);
  const auto write = [&](blfx::writer& w, const std::vector<std::byte>& o) {
    return writer_access::write_copy(w, o.data(), static_cast<std::uint32_t>(o.size()), 86, counting);
  };
  auto s = make_sink_writer();
  EXPECT_TRUE(write(*s, object));
  EXPECT_TRUE(write(*s, object));
  EXPECT_LT(writer_access::fallback_capacity(*s), larger.size());
  EXPECT_TRUE(write(*s, larger));
  EXPECT_GE(writer_access::fallback_capacity(*s), larger.size());
  EXPECT_EQ(copies, 3);
  EXPECT_EQ(s->statistics().object_count, 3u);
  ASSERT_TRUE(s->close().has_value());
  const auto closed_file = s.bytes();
  EXPECT_FALSE(write(*s, object));
  EXPECT_EQ(s.bytes(), closed_file);

  auto failing = make_sink_writer();
  ASSERT_TRUE(write(*failing, object));
  failing.state->fail_write = failing.state->writes;
  ASSERT_FALSE(failing->flush(flush_mode::container).has_value());
  EXPECT_FALSE(write(*failing, object));

  // From inside encode_with the writer is busy: the room offered there holds
  // the object being built.
  auto busy = make_sink_writer();
  ASSERT_TRUE(write(*busy, object));
  struct calls_back {
    blfx::writer* w;
    const std::vector<std::byte>* bytes;
    bool* written;
    blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return std::uint64_t{bytes->size()}; }
    blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options&) const {
      std::copy(bytes->begin(), bytes->end(), out.begin());
      *written = blfx::detail::writer_access::write_copy(*w, bytes->data(), static_cast<std::uint32_t>(bytes->size()), 86, nullptr);
      return {};
    }
  };
  bool written = true;
  EXPECT_TRUE(busy->write(calls_back{&*busy, &object, &written}).has_value());
  EXPECT_FALSE(written);
  EXPECT_EQ(busy->statistics().object_count, 2u);

  EXPECT_EQ(copies, 5);
  blfx::writer moved_to = std::move(*busy);
  EXPECT_FALSE(write(*busy, object));
  EXPECT_EQ(copies, 5);
}

// The C interface's copy around a container's end: an object that leaves up
// to 5 bytes free, or none, or reaches past it, with and without a pad, is
// written like any other, and the stream is every object with its pad.
TEST(Writer, CopyAroundTheContainersEnd) {
  blfx::writer_options options;
  options.compression_level = 0;
  for (const std::uint32_t type : {86u, 96u}) {
    for (const std::uint32_t size : {20u, 56u, 57u, 58u, 59u}) {
      for (int left = -4; left <= 5; ++left) {
        SCOPED_TRACE(::testing::Message() << "type " << type << " size " << size << " left " << left);
        const auto first = make_object(86, static_cast<std::uint32_t>(131072 - static_cast<int>(size) - left), 1);
        const auto second = make_object(type, size, 2);
        auto s = make_sink_writer(options);
        std::vector<std::byte> stream;
        for (const auto* o : {&first, &second, &second}) {
          const auto n = static_cast<std::uint32_t>(o->size());
          const std::uint32_t t = o == &first ? 86 : type;
          ASSERT_TRUE(blfx::detail::writer_access::write_copy(*s, o->data(), n, t, nullptr));
          blfx::test::append(stream, *o, t == 96 ? n % 4 : 0);
        }
        ASSERT_TRUE(s->close().has_value());
        const auto walked = blfx::test::walk_file(blfx::test::data_region(s.bytes()));
        ASSERT_TRUE(walked.clean) << walked.problem;
        EXPECT_EQ(walked.stream, stream);
        EXPECT_EQ(walked.containers.at(0).declared_length, 131072u);
      }
    }
  }
}

// The slot for an object built in place is the payload buffer's span at
// [32 + held, 32 + held + n): payload offset `held`, right after the bytes
// held, so a stored container is written from that buffer with the object
// in place behind its 32-byte header (docs/format-notes.md §4). The slot is
// empty when the object does not fit the room left (or is empty), and
// taking it changes nothing until it is committed.
TEST(ContainerSlot, AtPayloadOffsetHeldAndOnlyWhenItFits) {
  auto made = blfx::detail::container_writer::make(144);
  ASSERT_TRUE(made.has_value());
  blfx::detail::container_writer& c = made.value();
  auto state = std::make_shared<blfx::test::sink_state>();
  blfx::test::failing_sink sink(state);

  const auto first = make_object(86, 40, 1);
  ASSERT_TRUE(c.put(sink, first, 0).has_value());
  ASSERT_EQ(c.held(), 40u);
  EXPECT_TRUE(c.slot(0).bytes().empty());
  EXPECT_TRUE(c.slot(131072 - 40 + 1).bytes().empty());
  const blfx::detail::payload_slot whole = c.slot(131072 - 40);  // exactly the room left
  EXPECT_EQ(whole.bytes().size(), 131072u - 40u);
  EXPECT_EQ(whole.held_at, 40u);

  const blfx::detail::payload_slot slot = c.slot(56);
  ASSERT_EQ(slot.bytes().size(), 56u);
  EXPECT_EQ(slot.held_at, 40u);
  EXPECT_EQ(slot.bytes().data(), whole.bytes().data());
  EXPECT_EQ(c.held(), 40u);  // taking a slot moves nothing
  const auto second = make_object(86, 56, 2);
  std::memcpy(slot.bytes().data(), second.data(), second.size());
  c.commit(slot);
  EXPECT_EQ(c.held(), 96u);
  EXPECT_EQ(c.slot(8).bytes().data(), slot.bytes().data() + 56);
  ASSERT_TRUE(c.end_container(sink, 0).has_value());

  // The stored container: its header, then both objects exactly where they
  // were placed (offset 144 + 32 in the sink: the file header is not here,
  // so the container starts at the sink's offset 0).
  const std::vector<std::byte>& out = state->bytes;
  ASSERT_EQ(out.size(), 32u + 96u);
  EXPECT_EQ(read_le(out, 24, 4), 96u);
  EXPECT_TRUE(std::equal(first.begin(), first.end(), out.begin() + 32));
  EXPECT_TRUE(std::equal(second.begin(), second.end(), out.begin() + 32 + 40));

  // A full container has no slot.
  const auto big = make_object(86, 131072, 3);
  ASSERT_TRUE(c.put(sink, big, 0).has_value());
  ASSERT_TRUE(c.full());
  EXPECT_TRUE(c.slot(16).bytes().empty());
}

// A writer call from inside encode_to through blfx 0.1's typed-write steps
// (typed_write_options, typed_write_buffer, write_encoded) and the C
// interface's internal entries (write_bytes, write_disk_form) returns
// errc::invalid_state, touching no buffer: typed_write_buffer would resize
// the fallback buffer the outer object is being built in. The outer write
// (built in the fallback buffer: 20 bytes of room) then succeeds, and a
// flush after the refused write_disk_form is refused too (the refused call
// did not end the outer write's busy state).
TEST(Writer, LegacyAndInternalEntriesRefusedInsideEncode) {
  struct reentering {
    blfx::writer* w = nullptr;
    const std::vector<std::byte>* image = nullptr;
    std::vector<blfx::errc>* codes = nullptr;
    blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const {
      return std::uint64_t{image->size()};
    }
    blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options&) const {
      using blfx::detail::writer_access;
      const auto code = [](const auto& r) { return r.has_value() ? blfx::errc{} : r.error().code; };
      codes->push_back(code(writer_access::typed_write_buffer(*w, std::uint64_t{1} << 20)));
      codes->push_back(code(writer_access::typed_write_options(*w)));
      const auto nested = make_object(86, 40, 9);
      codes->push_back(code(writer_access::write_bytes(*w, nested)));
      const writer_access::fill_ref fill{nullptr, [](const void*, std::span<std::byte> o) noexcept {
                                           std::memset(o.data(), 0, o.size());
                                           return true;
                                         }};
      codes->push_back(code(writer_access::write_disk_form(*w, 100, fill)));
      codes->push_back(code(w->flush(flush_mode::container)));
      std::copy(image->begin(), image->end(), out.begin());
      return {};
    }
  };
  blfx::writer_options o;
  o.compression_level = 0;
  auto s = make_sink_writer(o);
  ASSERT_TRUE(write_bytes(*s, make_object(86, 131072 - 20, 1)).has_value());
  const auto outer = make_object(86, 300, 2);
  std::vector<blfx::errc> codes;
  const auto r = s->write(reentering{&*s.w, &outer, &codes});
  ASSERT_TRUE(r.has_value()) << r.error().message;
  ASSERT_EQ(codes.size(), 5u);
  for (std::size_t i = 0; i < codes.size(); ++i) {
    EXPECT_EQ(codes[i], errc::invalid_state) << i;
  }
  ASSERT_TRUE(s->close().has_value());
  const auto out = blfx::test::read_all(s.bytes());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.objects(), 2u);
  EXPECT_EQ(out.events[1].bytes, outer);
}

// blfx 0.1's typed-write steps encode into the writer's fallback buffer
// (typed_write_buffer) and then write those bytes (write_encoded). An
// object larger than the container's room is put in two parts, the full
// container written to the sink between them; a sink that then makes a
// typed write larger than the fallback buffer would regrow it, freeing the
// bytes the second part is still to be copied from (a use after free), and
// place its object in the container being written. The sink's call is
// refused with the busy error instead, and the file is the one written
// without it, at level 0 and level 6.
TEST(Writer, LegacyBufferNotRegrownByASinkCallback) {
  struct big_typed {
    blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return std::uint64_t{1} << 20; }
    blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options&) const {
      const auto o = make_object(86, 32, 5);
      std::copy(o.begin(), o.end(), out.begin());
      out[8] = std::byte{0x00};
      out[9] = std::byte{0x00};
      out[10] = std::byte{0x10};  // size field 1 MiB
      out[11] = std::byte{0x00};
      return {};
    }
  };
  struct calling_sink : blfx::test::failing_sink {
    calling_sink(std::shared_ptr<blfx::test::sink_state> s, blfx::writer** back, std::vector<blfx::errc>* codes)
        : failing_sink(std::move(s)), back_(back), codes_(codes) {}
    blfx::result<void> write(std::span<const std::byte> data) override {
      if (*back_ != nullptr) {
        blfx::writer& w = **back_;
        *back_ = nullptr;
        const auto r = w.write(big_typed{});
        codes_->push_back(r.has_value() ? blfx::errc{} : r.error().code);
      }
      return failing_sink::write(data);
    }
    blfx::writer** back_;
    std::vector<blfx::errc>* codes_;
  };
  const auto object = make_object(86, 140000, 3);  // larger than a container's payload
  for (const int level : {0, 6}) {
    std::vector<std::byte> files[2];
    for (const bool armed : {false, true}) {
      auto state = std::make_shared<blfx::test::sink_state>();
      blfx::writer* back = nullptr;
      std::vector<blfx::errc> codes;
      blfx::writer_options o;
      o.compression_level = level;
      auto made = blfx::writer::create(std::make_unique<calling_sink>(state, &back, &codes), o);
      ASSERT_TRUE(made.has_value());
      blfx::writer& w = made.value();
      using blfx::detail::writer_access;
      ASSERT_TRUE(writer_access::typed_write_options(w).has_value());
      auto buffer = writer_access::typed_write_buffer(w, object.size());
      ASSERT_TRUE(buffer.has_value());
      std::copy(object.begin(), object.end(), buffer.value().begin());
      if (armed) {
        back = &w;
      }
      const auto r = writer_access::write_bytes(w, buffer.value());
      ASSERT_TRUE(r.has_value()) << r.error().message;
      back = nullptr;
      ASSERT_TRUE(w.close().has_value());
      if (armed) {
        ASSERT_EQ(codes.size(), 1u) << level;
        EXPECT_EQ(codes[0], errc::invalid_state) << level;
      }
      files[armed ? 1 : 0] = state->bytes;
    }
    EXPECT_TRUE(files[0] == files[1]) << level;
    const auto out = blfx::test::read_all(files[1]);
    ASSERT_TRUE(out.ended) << level;
    ASSERT_EQ(out.objects(), 1u) << level;
    EXPECT_EQ(out.events[0].bytes, object) << level;
    EXPECT_EQ(read_le(files[1], 0x20, 4), 1u) << level;
  }
}

// The writer writes an object from its fallback buffer without copying it
// only when the object lies wholly inside that buffer (lies_within): a span
// that starts inside and ends past it, or starts before it and ends inside,
// is a caller's span and is copied. Spans of one array stand for the
// buffer and the object.
TEST(Writer, FallbackTestNeedsTheWholeSpanInside) {
  std::array<std::byte, 64> a{};
  const std::span<const std::byte> all{a};
  const auto buffer = all.subspan(16, 32);                               // [16, 48)
  EXPECT_TRUE(blfx::detail::lies_within(buffer, buffer));                // exactly
  EXPECT_TRUE(blfx::detail::lies_within(all.subspan(20, 8), buffer));    // inside
  EXPECT_TRUE(blfx::detail::lies_within(all.subspan(47, 1), buffer));    // its last byte
  EXPECT_FALSE(blfx::detail::lies_within(all.subspan(40, 16), buffer));  // starts inside, ends past
  EXPECT_FALSE(blfx::detail::lies_within(all.subspan(47, 2), buffer));   // one byte past
  EXPECT_FALSE(blfx::detail::lies_within(all.subspan(8, 16), buffer));   // starts before, ends inside
  EXPECT_FALSE(blfx::detail::lies_within(all.subspan(15, 2), buffer));   // one byte before
  EXPECT_FALSE(blfx::detail::lies_within(all.subspan(8, 48), buffer));   // covers it
  EXPECT_FALSE(blfx::detail::lies_within(all.subspan(0, 8), buffer));    // wholly before
  EXPECT_FALSE(blfx::detail::lies_within(all.subspan(56, 8), buffer));   // wholly after
}

// The index builder's running maximum with flags-1 keys that wrap: raw x
// 10000 modulo 2^64 (format-notes §16). Ordinal i has raw i, except ordinal
// 500, which holds 2^60 + 1: 2^60 x 10000 = 2^64 x 625, so its key wraps to
// 10000, below ordinal 1000's key of 10^7; the entries at ordinals 1000 and
// 2001 hold 10^7 and 20010000. Such an object never reaches the builder
// through the writer (format-notes §8).
TEST(Writer, IndexBuilderKeyWrapsModulo2To64) {
  auto b = blfx::detail::index_builder::make();
  for (std::uint64_t i = 0; i < 2002; ++i) {
    const std::uint64_t raw = i == 500 ? (std::uint64_t{1} << 60) + 1 : i;
    b.record(blfx::detail::last_object{56, 1, raw}, blfx::detail::object_place{144, static_cast<std::uint32_t>(i)});
  }
  const auto e = b.entries();
  ASSERT_EQ(e.size(), 2u);
  EXPECT_EQ(e[0].key, 10000000u);
  EXPECT_EQ(e[1].key, 20010000u);
}
