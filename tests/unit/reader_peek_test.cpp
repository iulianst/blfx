// The C interface's peek and the read after it, from inside
// (reader_access::peek_for_read and next_for_read; docs/format-notes.md
// §18). Files come from the test-side hand assembler.
#include "blf_builder.hpp"
#include "seek_file.hpp"
#include "tail_file.hpp"

#include "api/reader_access.hpp"
#include "api/reader_whole.hpp"

#include <blfx/error.hpp>
#include <blfx/file_info.hpp>
#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <span>
#include <utility>
#include <vector>

namespace {

using blfx::errc;
using blfx::reader;
using blfx::detail::reader_access;
using blfx::object_flags;
using blfx::test::append;
using blfx::test::blf_builder;
using blfx::test::make_object;
using blfx::test::object_options;

reader open(const std::vector<std::byte>& file, blfx::reader_options o = {}) {
  auto r = reader::open(blfx::make_memory_source(file), o);
  EXPECT_TRUE(r.has_value());
  return std::move(r).value();
}

}  // namespace

namespace {

using bytes = std::vector<std::byte>;
constexpr std::uint64_t ms = 1000000;

// As the seek tests' fake crossing (tests/unit/seek_test.cpp): A (1 ms),
// then R (type 86, 2 ms), the last data object, ending at 0x48; R's body
// holds G1 (1.5 ms) and G2 (1.6 ms) whole, then the first `cut` bytes of
// G3 (1.7 ms, 96 bytes), which runs past 0x48. The index's entries name G1,
// so a seek that starts there frames objects out of step with the file's.
bytes fake_crossing_file(const bytes& g1, const bytes& g2, const bytes& g3, std::size_t cut) {
  const std::size_t body = g1.size() + g2.size() + cut;
  object_options ro;
  ro.timestamp = 2 * ms;
  bytes r = make_object(86, static_cast<std::uint32_t>(32 + body), 502, ro);
  std::size_t at = 32;
  for (const bytes* g : {&g1, &g2}) {
    std::copy(g->begin(), g->end(), r.begin() + static_cast<std::ptrdiff_t>(at));
    at += g->size();
  }
  std::copy(g3.begin(), g3.begin() + static_cast<std::ptrdiff_t>(cut), r.begin() + static_cast<std::ptrdiff_t>(at));
  blfx::test::indexed_file f({blfx::test::ns_object(1 * ms, 501), r}, 4000, 0);
  blfx::test::index_point p = f.point(1, blfx::test::read_le(g1, 24, 8));
  p.object_offset += 32;
  f.close({blfx::test::index_object({p, p}), blfx::test::tail_v1_object()});
  return f.bytes();
}

}  // namespace

// The C interface's peek and read decide a seek index crossing as the
// reader's peek() and next() do (docs/format-notes.md §16): after a seek
// that started at the index entry for G1 and a read of G2, G3's crossing
// ends the read that started at the entry (errc::truncated,
// index_relative), with the claim and the tail kept: at the peek when G3's
// header runs past 0x48 (cut 12 and 24), at the read after it otherwise
// (cut 56); in strict and recovery mode.
TEST(ReaderPeek, PeekAndReadDecideTheIndexCrossing) {
  const bytes g1 = blfx::test::timed_object(2, 1500000, 504);
  const bytes g2 = blfx::test::timed_object(2, 1600000, 505);
  const bytes g3 = blfx::test::timed_object(2, 1700000, 506, 96);
  for (const std::size_t cut : {std::size_t{12}, std::size_t{24}, std::size_t{56}}) {
    const bytes file = fake_crossing_file(g1, g2, g3, cut);
    for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
      SCOPED_TRACE(testing::Message() << "cut " << cut << " mode " << static_cast<int>(mode));
      blfx::reader_options o;
      o.recovery = mode;
      reader r = open(file, o);
      ASSERT_EQ(r.info().tail, blfx::tail_status::valid);
      ASSERT_TRUE(r.seek_time(1550000).value());
      std::optional<blfx::object_header> h;
      auto p2 = reader_access::peek_for_read(r, h);
      ASSERT_TRUE(p2.has_value() && p2.value() && h.has_value());
      ASSERT_EQ(h->timestamp, 1600000u);
      auto v2 = reader_access::next_for_read(r);
      ASSERT_TRUE(v2.has_value() && v2.value().has_value());
      EXPECT_TRUE(std::ranges::equal(v2.value()->bytes(), g2));
      h.reset();
      auto p3 = reader_access::peek_for_read(r, h);
      std::optional<blfx::error> cut_error;
      if (cut >= 40) {
        ASSERT_TRUE(p3.has_value()) << p3.error().message;
        ASSERT_TRUE(p3.value() && h.has_value());
        EXPECT_EQ(h->object_size, 96u);
        auto v3 = reader_access::next_for_read(r);
        ASSERT_FALSE(v3.has_value());
        cut_error = v3.error();
      } else {
        ASSERT_FALSE(p3.has_value());
        cut_error = p3.error();
      }
      EXPECT_EQ(cut_error->code, errc::truncated);
      EXPECT_TRUE(cut_error->index_relative);
      EXPECT_EQ(r.info().tail, blfx::tail_status::valid);
      EXPECT_TRUE(r.tail().index_decoded());
      EXPECT_EQ(r.info().objects_read, 1u);  // G2 only
      EXPECT_FALSE(reader_access::peek_for_read(r, h).value());
    }
  }
}

namespace {

void expect_same_header(const blfx::object_header& got, const blfx::object_header& want) {
  EXPECT_EQ(got.signature, want.signature);
  EXPECT_EQ(got.header_size, want.header_size);
  EXPECT_EQ(got.header_version, want.header_version);
  EXPECT_EQ(got.object_size, want.object_size);
  EXPECT_EQ(got.object_type_raw, want.object_type_raw);
  EXPECT_EQ(got.flags, want.flags);
  EXPECT_EQ(got.client_index_or_static_size, want.client_index_or_static_size);
  EXPECT_EQ(got.timestamp_status, want.timestamp_status);
  EXPECT_EQ(got.object_version, want.object_version);
  EXPECT_EQ(got.timestamp, want.timestamp);
  EXPECT_EQ(got.original_timestamp, want.original_timestamp);
}

// One peek and the read after it: an error (its code and where) at the peek
// or at the read, or the peeked header and everything the object's view
// reports.
struct read_step {
  bool is_error = false;
  errc code = errc::invalid_state;
  std::uint64_t stream_offset = 0;
  bool index_relative = false;
  blfx::object_header peeked;
  bytes object;
  blfx::object_header header;
  std::size_t body_offset = 0;
  object_flags anomalies = object_flags::none;
  bool bytes_only = false;  // a C read's view with body offset 0: its header not decoded
};

// Reads `file` to its end, a peek before every read: with the reader's peek()
// and next(), or with the C interface's entries (peek_for_read(), then
// next_for_read(), whose view holds the bytes only: its header, body offset
// and anomalies are next()'s for a tail object only, and are not recorded for
// an object of the stream, which is marked bytes_only). A seek to `seek_ns`
// comes first when given. The counts the reader reports at the end are
// appended as a last step's stream_offset (objects_read) and body_offset
// (tail status).
std::vector<read_step> read_steps(const bytes& file, const blfx::reader_options& options, bool c_style,
                                  std::optional<std::uint64_t> seek_ns = std::nullopt) {
  reader r = open(file, options);
  if (seek_ns) {
    EXPECT_TRUE(r.seek_time(*seek_ns).value());
  }
  std::vector<read_step> steps;
  const auto error_step = [&](const blfx::error& e) {
    read_step st;
    st.is_error = true;
    st.code = e.code;
    st.stream_offset = e.stream_offset;
    st.index_relative = e.index_relative;
    steps.push_back(st);
  };
  for (int guard = 0; guard < 1000; ++guard) {
    read_step st;
    if (c_style) {
      std::optional<blfx::object_header> h;
      auto p = reader_access::peek_for_read(r, h);
      if (!p) {
        EXPECT_FALSE(h.has_value()) << "a failed peek kept a header";
        error_step(p.error());
        continue;
      }
      if (!p.value()) {
        EXPECT_FALSE(h.has_value()) << "a peek at the end kept a header";
        break;
      }
      st.peeked = *h;
    } else {
      auto p = r.peek();
      if (!p) {
        error_step(p.error());
        continue;
      }
      if (!p.value()) {
        break;
      }
      st.peeked = *p.value();
    }
    auto v = c_style ? reader_access::next_for_read(r) : r.next();
    if (!v) {
      error_step(v.error());
      continue;
    }
    if (!v.value().has_value()) {
      ADD_FAILURE() << "a peek named an object the read did not give";
      break;
    }
    const blfx::object_view& view = *v.value();
    st.object.assign(view.bytes().begin(), view.bytes().end());
    st.bytes_only = c_style && view.bytes().size() == view.body().size();
    if (st.bytes_only) {
      // Nothing but the bytes: an empty header, no anomalies.
      const blfx::object_header none{};
      expect_same_header(view.header(), none);
      EXPECT_EQ(view.anomalies(), object_flags::none);
    } else {
      // A C read's view of a stream object has body offset 0 and nothing
      // else; a tail object's (body offset 16 or more) is next()'s.
      st.header = view.header();
      st.body_offset = view.bytes().size() - view.body().size();
      st.anomalies = view.anomalies();
    }
    steps.push_back(std::move(st));
  }
  read_step counts;
  counts.stream_offset = r.info().objects_read;
  counts.body_offset = static_cast<std::size_t>(r.info().tail);
  steps.push_back(counts);
  return steps;
}

void expect_same_steps(const std::vector<read_step>& c_read, const std::vector<read_step>& plain) {
  ASSERT_EQ(c_read.size(), plain.size());
  for (std::size_t i = 0; i < plain.size(); ++i) {
    SCOPED_TRACE(testing::Message() << "step " << i);
    ASSERT_EQ(c_read[i].is_error, plain[i].is_error);
    EXPECT_EQ(c_read[i].stream_offset, plain[i].stream_offset);
    if (plain[i].is_error) {
      EXPECT_EQ(c_read[i].code, plain[i].code);
      EXPECT_EQ(c_read[i].index_relative, plain[i].index_relative);
      continue;
    }
    expect_same_header(c_read[i].peeked, plain[i].peeked);
    EXPECT_EQ(c_read[i].object, plain[i].object);
    if (c_read[i].body_offset != 0 || i + 1 == plain.size()) {  // a tail object, or the counts
      expect_same_header(c_read[i].header, plain[i].header);
      EXPECT_EQ(c_read[i].body_offset, plain[i].body_offset);
      EXPECT_EQ(c_read[i].anomalies, plain[i].anomalies);
    }
  }
}

// A file the C interface's peek, read and skip are checked on, with the
// options it is read with, and how many objects a read of it gives (the C
// read's view of `stream_objects` of them holds the bytes only).
struct file_case {
  const char* name;
  bytes file;
  blfx::reader_options options;
  std::size_t objects;
  std::size_t stream_objects;
};

// The files PeekAndReadAreTheReaders describes (below).
std::vector<file_case> peek_files() {
  struct header_case {
    std::uint32_t type;
    std::uint32_t size;
    std::uint16_t version;
  };
  const header_case cases[] = {{86, 56, 1}, {86, 48, 2}, {33, 48, 2}, {33, 48, 1}, {86, 56, 7}, {86, 16, 1},
                               {86, 20, 1}, {86, 28, 1}, {33, 36, 2}, {33, 32, 2}, {86, 32, 7}, {33, 40, 2},
                               {86, 32, 3}, {86, 24, 3}};
  bytes stream;
  std::uint32_t seed = 50;
  for (const header_case& c : cases) {
    object_options o;
    o.header_version = c.version;
    o.header_size = c.version == 2 ? 40 : 32;
    o.flags = 0x0A0B0C0Du;
    o.client_index = 0x0305;
    o.object_version = 0x0607;
    o.timestamp = 0x1112131415161718u + seed;
    o.original_timestamp = 0x2122232425262728u + seed;
    append(stream, make_object(c.type, c.size, seed++, o));
  }
  append(stream, make_object(71, 69, seed++));  // padded by 1 byte, written without it
  append(stream, make_object(86, 56, seed++));
  blfx::test::container_options compressed;
  compressed.level = 6;
  blf_builder stored_file;
  stored_file.container(stream);
  blf_builder compressed_file;
  compressed_file.container(stream, compressed);
  blf_builder split_file;
  split_file.split(stream, {10, 30, 7, 50});

  object_options bad;
  bad.object_size = 1000;
  bytes first;
  append(first, make_object(86, 56, 1));
  append(first, make_object(86, 56, 2, bad));
  append(first, make_object(86, 56, 3));
  bytes second;
  append(second, make_object(86, 56, 4));
  append(second, make_object(86, 56, 5));
  blf_builder cut_file;
  cut_file.container(first);
  cut_file.container(second);

  const bytes tailed = fake_crossing_file(blfx::test::timed_object(2, 1500000, 504),
                                          blfx::test::timed_object(2, 1600000, 505),
                                          blfx::test::timed_object(2, 1700000, 506, 96), 56);

  blfx::reader_options strict;
  blfx::reader_options recover;
  recover.recovery = blfx::recovery_mode::recover;
  blfx::reader_options with_tail;
  with_tail.return_tail_objects = true;
  return {{"stored", stored_file.bytes(), strict, 16, 16},
          {"compressed", compressed_file.bytes(), strict, 16, 16},
          {"split", split_file.bytes(), strict, 16, 16},
          {"cut, recovery", cut_file.bytes(), recover, 4, 4},
          {"cut, strict", cut_file.bytes(), strict, 1, 1},
          {"tail objects", tailed, with_tail, 4, 2}};
}

}  // namespace

// The C interface's peek and read give exactly what peek() and next() give:
// every peeked header, every object's bytes (and a tail object's header, body
// offset and anomalies), every error at the same place, and the same
// objects_read and tail status at the end; the C read's view of every object
// of the stream holds its bytes only. The objects: headers of versions 1, 2
// and 3 with every field set, objects shorter than their header (16 to 36
// bytes; CAN_and_General §3.1.3 to §3.1.6), an unknown header version, a
// version on a type whose objects carry another one (header_mismatch,
// docs/format-notes.md §9), and a padded type written without its pad byte
// (padding_anomaly, §7); in one stored container, one compressed container
// and split into pieces of 10, 30, 7 and 50 bytes. Also an object whose size
// runs past the stream's end, in recovery mode (searched, §5) and in strict
// mode, and a file with a seek index and a closing tail read with
// return_tail_objects (the tail's objects served after the data, §15).
TEST(ReaderPeek, PeekAndReadAreTheReaders) {
  const std::vector<file_case> files = peek_files();
  bool padding_seen = false;
  bool mismatch_seen = false;
  for (const file_case& f : files) {
    SCOPED_TRACE(f.name);
    const auto plain = read_steps(f.file, f.options, false);
    std::size_t objects = 0;
    for (std::size_t i = 0; i + 1 < plain.size(); ++i) {
      objects += plain[i].is_error ? 0u : 1u;
      padding_seen = padding_seen || blfx::has(plain[i].anomalies, object_flags::padding_anomaly);
      mismatch_seen = mismatch_seen || blfx::has(plain[i].anomalies, object_flags::header_mismatch);
    }
    EXPECT_EQ(objects, f.objects);
    const auto c_read = read_steps(f.file, f.options, true);
    std::size_t bytes_only = 0;
    for (const read_step& st : c_read) {
      bytes_only += st.bytes_only ? 1u : 0u;
    }
    EXPECT_EQ(bytes_only, f.stream_objects);
    expect_same_steps(c_read, plain);
  }
  EXPECT_TRUE(padding_seen);
  EXPECT_TRUE(mismatch_seen);
}

// The C interface's short ways for an object that lies whole in the payload
// (src/api/reader_whole.hpp), each with the function for any object behind
// it, give what next() gives on the same files: every object's bytes, its
// first bytes at the peek, every error at its place, the same objects_read.
// A buffer larger than the object gets zeros after it, a smaller one what
// fits, and nothing is written past it. Objects are read and skipped in
// turn. Each short way was taken (else this shows nothing), and each
// refused one wrote nothing.
TEST(ReaderPeek, WholeObjectsAreTheReaders) {
  constexpr std::byte mark{0xA5};
  std::size_t whole[3] = {};    // peeks, reads, skips that took the short way
  std::size_t refused = 0;
  for (const file_case& f : peek_files()) {
    SCOPED_TRACE(f.name);
    reader plain = open(f.file, f.options);
    reader r = open(f.file, f.options);
    for (std::size_t i = 0;; ++i) {
      SCOPED_TRACE(testing::Message() << "object " << i);
      ASSERT_LT(i, 1000u);
      auto expected = plain.next();
      std::array<std::byte, 32> first;
      first.fill(mark);
      std::uint32_t object_size = 0;
      const bool peeked = reader_access::peek_whole(r, first.data(), first.size(), object_size);
      if (!peeked) {
        ++refused;
        EXPECT_EQ(object_size, 0u);
        EXPECT_TRUE(std::ranges::all_of(first, [](std::byte b) { return b == mark; }));
        std::optional<blfx::object_header> h;
        auto p = reader_access::peek_for_read(r, h);
        if (!p) {
          ASSERT_FALSE(expected.has_value());
          EXPECT_EQ(p.error().code, expected.error().code);
          continue;
        }
        if (!p.value()) {
          ASSERT_TRUE(expected.has_value());
          EXPECT_FALSE(expected.value().has_value());
          break;
        }
      }
      if (i % 3 == 2) {
        if (reader_access::skip_whole(r)) {
          ++whole[2];
          EXPECT_TRUE(peeked);
        } else {
          EXPECT_FALSE(peeked);
          auto s = reader_access::skip_for_read(r);
          if (!s) {
            ASSERT_FALSE(expected.has_value());
            EXPECT_EQ(s.error().code, expected.error().code);
            continue;
          }
          EXPECT_TRUE(s.value());
        }
        ASSERT_TRUE(expected.has_value() && expected.value().has_value());
        continue;
      }
      // Every other read into a buffer too small for most objects.
      std::array<unsigned char, 160> out;
      out.fill(0xA5);
      const std::size_t size = i % 2 == 0 ? 128 : 20;
      const bool read = reader_access::read_whole(r, out.data(), size);
      EXPECT_EQ(read, peeked);
      if (!read) {
        EXPECT_TRUE(std::ranges::all_of(out, [](unsigned char b) { return b == 0xA5; }));
        auto v = reader_access::next_for_read(r);
        if (!v) {
          ASSERT_FALSE(expected.has_value());
          EXPECT_EQ(v.error().code, expected.error().code);
          continue;
        }
        ASSERT_TRUE(expected.has_value() && expected.value().has_value() && v.value().has_value());
        EXPECT_TRUE(std::ranges::equal(v.value()->bytes(), expected.value()->bytes()));
        continue;
      }
      ++whole[1];
      ASSERT_TRUE(expected.has_value() && expected.value().has_value());
      const std::span<const std::byte> object = expected.value()->bytes();
      EXPECT_EQ(object_size, object.size());
      for (std::size_t n = 0; n < out.size(); ++n) {
        const std::byte want = n >= size ? mark : n < object.size() ? object[n] : std::byte{0};
        ASSERT_EQ(std::byte{out[n]}, want) << "byte " << n;
      }
      for (std::size_t n = 0; n < first.size(); ++n) {
        ASSERT_EQ(first[n], n < object.size() ? object[n] : mark) << "peeked byte " << n;
      }
      ++whole[0];
    }
    EXPECT_EQ(r.info().objects_read, plain.info().objects_read);
    EXPECT_EQ(r.info().tail, plain.info().tail);
  }
  EXPECT_GT(whole[0], 5u);
  EXPECT_GT(whole[1], 5u);
  EXPECT_GT(whole[2], 2u);
  EXPECT_GT(refused, 5u);

  // A reader that was moved from holds nothing to look at.
  reader from = open(peek_files().front().file);
  const reader to = std::move(from);
  std::array<unsigned char, 32> out{};
  std::uint32_t object_size = 0;
  EXPECT_FALSE(reader_access::peek_whole(from, reinterpret_cast<std::byte*>(out.data()), out.size(), object_size));
  EXPECT_FALSE(reader_access::read_whole(from, out.data(), out.size()));
  EXPECT_FALSE(reader_access::skip_whole(from));
}

namespace {

// As the seek tests' falling claim with an index (tests/unit/seek_test.cpp,
// ClaimFallingDuringIndexSeekRescans): data objects at 10 s, 2 ms and 3 ms
// (container A: the first two; container B: the third, then the first 32
// bytes of D), D (type 200, 88 bytes, 4 ms) whose last 56 bytes are the
// tail container's seek index, its one entry naming the 2-ms object, then
// two attributes. Every check passes at open, but D comes back whole read
// on past 0x48.
bytes falling_index_file(bytes& d) {
  const std::vector<bytes> data{blfx::test::ns_object(10000 * ms, 83), blfx::test::ns_object(2 * ms, 84),
                                blfx::test::ns_object(3 * ms, 85)};
  const bytes t = blfx::test::index_object({blfx::test::index_point{2 * ms, 144, 56, 0}});
  object_options od;
  od.timestamp = 4 * ms;
  d = make_object(200, static_cast<std::uint32_t>(32 + t.size()), 4, od);
  std::copy(t.begin(), t.end(), d.begin() + 32);
  blf_builder b;
  bytes a;
  append(a, data[0]);
  append(a, data[1]);
  bytes last;
  append(last, data[2]);
  last.insert(last.end(), d.begin(), d.begin() + 32);
  b.container(a);
  b.container(last);
  b.add_tail_container(t);
  const auto a1 = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string_view(u"N1\0X1\0", 6)));
  const auto a2 = blfx::test::attribute_object(blfx::test::utf16_bytes(std::u16string_view(u"AB\0C\0", 5)));
  bytes fp;
  append(fp, a1);
  append(fp, a2, 2);
  b.add_final_container(fp);
  b.set_tail_pointers();
  return b.bytes();
}

}  // namespace

// The crossing a read that started at a seek index entry meets, decided by
// a read from the first object that makes the claim fall too (format-notes
// §15, §16): the stream adopts the crossing and reads on as a read of the
// whole file. A 2.5-ms seek starts at the entry and lands on the 3-ms
// object; the C interface's peek and read then meet D and hand it out
// whole, as peek() and next() do, and the claim has fallen; in strict and
// recovery mode, with and without return_tail_objects.
TEST(ReaderPeek, PeekAndReadAdoptTheCrossing) {
  bytes d;
  const bytes file = falling_index_file(d);
  for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
    for (const bool tail_objects : {false, true}) {
      SCOPED_TRACE(testing::Message() << "mode " << static_cast<int>(mode) << " return_tail_objects "
                                      << tail_objects);
      blfx::reader_options o;
      o.recovery = mode;
      o.return_tail_objects = tail_objects;
      {
        reader r = open(file, o);
        ASSERT_EQ(r.info().tail, blfx::tail_status::valid);
        ASSERT_TRUE(r.tail().index_decoded());
      }
      const auto plain = read_steps(file, o, false, 2500000);
      ASSERT_GE(plain.size(), 3u);
      EXPECT_EQ(plain[1].object, d);
      EXPECT_EQ(plain.back().body_offset, static_cast<std::size_t>(blfx::tail_status::not_a_boundary));
      expect_same_steps(read_steps(file, o, true, 2500000), plain);
    }
  }
}

namespace {

// One call of a skip run (skip_steps): a peek, a skip or a read, and what it
// gave: an error (its code and where), the end, or the object (a peek's
// header, a skip's true, a read's bytes).
struct skip_step {
  char call = 'p';  // 'p' peek, 's' skip, 'r' read
  bool is_error = false;
  errc code = errc::invalid_state;
  std::uint64_t stream_offset = 0;
  bool index_relative = false;
  bool found = false;
  blfx::object_header peeked;
  bytes object;
};

// Reads `file` to its end in a run of three calls per object, the k-th
// object (k from 0) passed over by: (k + phase) % 3 == 0, a peek and a skip;
// 1, a skip with no peek before it; 2, a peek and a read; after an error,
// a peek and a skip. With the reader's peek(),
// skip() and next(), or with the C interface's entries (peek_for_read(),
// skip_for_read(), next_for_read()). A seek to `seek_ns` comes first when
// given. The counts the reader reports at the end are a last step's
// stream_offset (objects_read) and code (tail status, as a number).
std::vector<skip_step> skip_steps(const bytes& file, const blfx::reader_options& options, bool c_style, int phase,
                                  std::optional<std::uint64_t> seek_ns = std::nullopt) {
  reader r = open(file, options);
  if (seek_ns) {
    EXPECT_TRUE(r.seek_time(*seek_ns).value());
  }
  std::vector<skip_step> steps;
  bool after_error = false;
  const auto error_step = [&](char call, const blfx::error& e) {
    after_error = true;
    skip_step st;
    st.call = call;
    st.is_error = true;
    st.code = e.code;
    st.stream_offset = e.stream_offset;
    st.index_relative = e.index_relative;
    steps.push_back(st);
  };
  for (int k = 0; k < 1000; ++k) {
    // After an error the next object starts with a peek, which would meet
    // a skip the error left pending.
    const int kind = after_error ? 0 : (k + phase) % 3;
    after_error = false;
    if (kind != 1) {
      skip_step st;
      st.call = 'p';
      if (c_style) {
        std::optional<blfx::object_header> h;
        auto p = reader_access::peek_for_read(r, h);
        if (!p) {
          error_step('p', p.error());
          continue;
        }
        st.found = p.value();
        if (st.found) {
          st.peeked = *h;
        }
      } else {
        auto p = r.peek();
        if (!p) {
          error_step('p', p.error());
          continue;
        }
        st.found = p.value().has_value();
        if (st.found) {
          st.peeked = *p.value();
        }
      }
      steps.push_back(st);
      if (!st.found) {
        break;
      }
    }
    skip_step st;
    if (kind == 2) {
      st.call = 'r';
      auto v = c_style ? reader_access::next_for_read(r) : r.next();
      if (!v) {
        error_step('r', v.error());
        continue;
      }
      st.found = v.value().has_value();
      if (st.found) {
        st.object.assign(v.value()->bytes().begin(), v.value()->bytes().end());
      }
    } else {
      st.call = 's';
      auto v = c_style ? reader_access::skip_for_read(r) : r.skip();
      if (!v) {
        error_step('s', v.error());
        continue;
      }
      st.found = v.value();
    }
    steps.push_back(st);
    if (!st.found) {
      break;
    }
  }
  skip_step counts;
  counts.call = 'c';
  counts.stream_offset = r.info().objects_read;
  counts.code = static_cast<errc>(r.info().tail);
  steps.push_back(counts);
  return steps;
}

void expect_same_skip_steps(const std::vector<skip_step>& c_read, const std::vector<skip_step>& plain) {
  ASSERT_EQ(c_read.size(), plain.size());
  for (std::size_t i = 0; i < plain.size(); ++i) {
    SCOPED_TRACE(testing::Message() << "step " << i << " call " << plain[i].call);
    ASSERT_EQ(c_read[i].call, plain[i].call);
    ASSERT_EQ(c_read[i].is_error, plain[i].is_error);
    EXPECT_EQ(c_read[i].code, plain[i].code);
    EXPECT_EQ(c_read[i].stream_offset, plain[i].stream_offset);
    EXPECT_EQ(c_read[i].index_relative, plain[i].index_relative);
    EXPECT_EQ(c_read[i].found, plain[i].found);
    expect_same_header(c_read[i].peeked, plain[i].peeked);
    EXPECT_EQ(c_read[i].object, plain[i].object);
  }
}

}  // namespace

// The C interface's skip gives exactly what skip() gives, after a peek (the
// object the peek framed passed over without framing it again) and with no
// peek before it, interleaved with peeks and reads: every result, every
// error at the same place, and the same objects_read and tail status at the
// end. On the files of PeekAndReadAreTheReaders (header versions 1 to 3,
// short objects, padding and header anomalies, stored, compressed and split
// containers, an object running past the stream's end in recovery and
// strict mode, the tail's objects served after the data); an object the
// peek gives whose bytes run into a damaged container (the skip or read
// after the peek fails, recovery mode reading on after the damage); and
// after a seek
// that started at a seek index entry, where the skip meets the crossing:
// the read that started at the entry ends (errc::truncated, index_relative,
// the claim kept; docs/format-notes.md §16; with return_tail_objects the
// tail's two objects follow, each passed over or read once), at the cut G3
// is skipped from
// a peek, from no peek, or read, as the run reaches it; and where a read
// from the first object makes the claim fall too (the crossing adopted, D
// passed over whole), in strict and recovery mode.
TEST(ReaderPeek, SkipIsTheReaders) {
  for (const file_case& f : peek_files()) {
    for (int phase = 0; phase < 3; ++phase) {
      SCOPED_TRACE(testing::Message() << f.name << " phase " << phase);
      const auto plain = skip_steps(f.file, f.options, false, phase);
      std::size_t passed = 0;
      for (const skip_step& st : plain) {
        passed += (st.call == 's' || st.call == 'r') && !st.is_error && st.found ? 1u : 0u;
      }
      EXPECT_EQ(passed, f.objects);
      expect_same_skip_steps(skip_steps(f.file, f.options, true, phase), plain);
    }
  }
  {
    // An object whose header the first container holds and whose bytes run
    // into a damaged one (an unknown compression method, which recovery
    // mode steps over): the peek gives it, the skip or the read after it
    // fails, and recovery mode reads on with the objects after the damage.
    bytes first;
    append(first, make_object(86, 56, 1));
    const bytes big = make_object(86, 200, 2);
    first.insert(first.end(), big.begin(), big.begin() + 40);
    bytes rest(big.begin() + 40, big.end());
    bytes after;
    append(after, make_object(86, 56, 3));
    append(after, make_object(86, 56, 4));
    blf_builder damaged;
    damaged.container(first);
    blfx::test::container_options unknown;
    unknown.method = 99;
    damaged.container(rest, unknown);
    damaged.container(after);
    for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
      blfx::reader_options o;
      o.recovery = mode;
      for (int phase = 0; phase < 3; ++phase) {
        SCOPED_TRACE(testing::Message() << "damage, mode " << static_cast<int>(mode) << " phase " << phase);
        const auto plain = skip_steps(damaged.bytes(), o, false, phase);
        bool failed_after_peek = false;
        for (std::size_t i = 1; i < plain.size(); ++i) {
          failed_after_peek = failed_after_peek ||
                              (plain[i].is_error && plain[i].call != 'p' && plain[i - 1].call == 'p' && plain[i - 1].found);
        }
        // Phase 0 meets the big object (k = 1) with a skip and no peek.
        EXPECT_EQ(failed_after_peek, phase != 0);
        expect_same_skip_steps(skip_steps(damaged.bytes(), o, true, phase), plain);
      }
    }
  }
  const bytes g1 = blfx::test::timed_object(2, 1500000, 504);
  const bytes g2 = blfx::test::timed_object(2, 1600000, 505);
  const bytes g3 = blfx::test::timed_object(2, 1700000, 506, 96);
  bytes d;
  const bytes falling = falling_index_file(d);
  for (const auto mode : {blfx::recovery_mode::strict, blfx::recovery_mode::recover}) {
    blfx::reader_options o;
    o.recovery = mode;
    for (const std::size_t cut : {std::size_t{12}, std::size_t{24}, std::size_t{56}}) {
      const bytes file = fake_crossing_file(g1, g2, g3, cut);
      for (const bool tail_objects : {false, true}) {
        o.return_tail_objects = tail_objects;
        for (int phase = 0; phase < 3; ++phase) {
          SCOPED_TRACE(testing::Message() << "cut " << cut << " mode " << static_cast<int>(mode)
                                          << " return_tail_objects " << tail_objects << " phase " << phase);
          const auto plain = skip_steps(file, o, false, phase, 1550000);
          bool relative = false;
          std::size_t tail_served = 0;
          for (std::size_t i = 0; i < plain.size(); ++i) {
            relative = relative || (plain[i].is_error && plain[i].code == errc::truncated && plain[i].index_relative);
            // After the crossing's error, the tail's objects (when served)
            // are passed over or read: none is lost to a skip left pending.
            tail_served += relative && (plain[i].call == 's' || plain[i].call == 'r') && plain[i].found ? 1u : 0u;
          }
          EXPECT_TRUE(relative);
          EXPECT_EQ(tail_served, tail_objects ? 2u : 0u);
          EXPECT_EQ(static_cast<int>(plain.back().code), static_cast<int>(blfx::tail_status::valid));
          expect_same_skip_steps(skip_steps(file, o, true, phase, 1550000), plain);
        }
      }
      o.return_tail_objects = false;
    }
    for (const bool tail_objects : {false, true}) {
      o.return_tail_objects = tail_objects;
      for (int phase = 0; phase < 3; ++phase) {
        SCOPED_TRACE(testing::Message() << "falling claim, mode " << static_cast<int>(mode) << " return_tail_objects "
                                        << tail_objects << " phase " << phase);
        const auto plain = skip_steps(falling, o, false, phase, 2500000);
        EXPECT_EQ(static_cast<int>(plain.back().code), static_cast<int>(blfx::tail_status::not_a_boundary));
        expect_same_skip_steps(skip_steps(falling, o, true, phase, 2500000), plain);
      }
    }
  }
}
