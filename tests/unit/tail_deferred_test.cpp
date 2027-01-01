// The tail claim's walk over the container headers (docs/format-notes.md
// §15), which open() leaves to the read of the data or to the first call
// that needs its answer. The rule under test: apart from info() before the
// claim is decided, a reader gives the same objects, errors, tail and seek
// results whether the walk is made first (check_tail() right after open())
// or not, for valid and damaged files in both recovery modes; open() makes
// a small number of reads whatever the number of containers; and an error
// or exception of the source during the walk loses nothing.
#include "blf_builder.hpp"
#include "failing_sink.hpp"
#include "tail_file.hpp"

#include "api/reader_access.hpp"
#include "format/file_header.hpp"
#include "format/object_stream.hpp"
#include "format/tail.hpp"

#include <blfx/error.hpp>
#include <blfx/file_info.hpp>
#include <blfx/io.hpp>
#include <blfx/metadata.hpp>
#include <blfx/object.hpp>
#include <blfx/reader.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using blfx::errc;
using blfx::reader;
using blfx::reader_options;
using blfx::recovery_mode;
using blfx::tail_status;
using blfx::test::blf_builder;
using blfx::test::make_object;
using blfx::test::tail_file;
using bytes = std::vector<std::byte>;

// The standard file (tail_file.hpp): data containers at 144 and 344, the
// tail container at 488, the final one at 636.
constexpr std::uint64_t data_a = 144;
constexpr std::uint64_t data_b = 344;
constexpr std::uint64_t tail_at = 488;

// What a source does, shared with the test that gave it away.
struct source_control {
  std::uint64_t reads = 0;
  // Reads that touch [bad_from, bad_to) fail, or throw.
  std::uint64_t bad_from = 0;
  std::uint64_t bad_to = 0;
  bool throws = false;
  errc code = errc::io_error;
  std::uint64_t failures = UINT64_MAX;  // how many reads fail so; then all is well
};

class controlled_source final : public blfx::byte_source {
public:
  controlled_source(const bytes& file, source_control& control)
      : inner_(blfx::make_memory_source(file)), control_(&control) {}
  std::uint64_t size() const noexcept override { return inner_->size(); }
  blfx::result<void> read_at(std::uint64_t offset, std::span<std::byte> out) override {
    ++control_->reads;
    if (offset < control_->bad_to && offset + out.size() > control_->bad_from && control_->failures > 0) {
      --control_->failures;
      if (control_->throws) {
        throw std::runtime_error("the source");
      }
      return blfx::test::failed(blfx::error{control_->code, offset, 0, 0, false, "bad sector"});
    }
    return inner_->read_at(offset, out);
  }

private:
  std::unique_ptr<blfx::byte_source> inner_;
  source_control* control_;
};

reader open(const bytes& file, source_control& control, const reader_options& o = {}) {
  auto r = reader::open(std::make_unique<controlled_source>(file, control), o);
  if (!r) {
    throw std::logic_error("open: " + r.error().message);
  }
  return std::move(r).value();
}

reader_options modes(unsigned m) {
  reader_options o;
  o.recovery = (m & 1) != 0 ? recovery_mode::recover : recovery_mode::strict;
  o.return_tail_objects = (m & 2) != 0;
  return o;
}

std::string text(const blfx::error& e) {
  return "error " + std::to_string(static_cast<int>(e.code)) + " " + std::to_string(e.file_offset) + " " +
         std::to_string(e.stream_offset) + " " + std::to_string(e.object_index) +
         (e.index_relative ? " relative " : " ") + e.message + "\n";
}

std::string text(std::span<const std::byte> b) {
  std::uint64_t h = 1469598103934665603u;
  for (const std::byte x : b) {
    h = (h ^ std::to_integer<std::uint64_t>(x)) * 1099511628211u;
  }
  return std::to_string(b.size()) + ":" + std::to_string(h);
}

std::string state_of(const reader& r) {
  const blfx::file_info& i = r.info();
  return "state " + std::to_string(static_cast<int>(i.tail)) + "@" + std::to_string(i.tail_check_offset) + " " +
         std::to_string(i.objects_read) + "\n";
}

// next() until two ends in a row (strict: an error, then the end), at most
// `limit` calls; the state after every error and at the end.
std::string read_on(reader& r, int limit = 400) {
  std::string out;
  for (int ends = 0; ends < 2 && limit > 0; --limit) {
    auto v = r.next();
    if (!v) {
      out += text(v.error());
      if (r.peek() && !r.peek().value()) {
        out += state_of(r);  // the error ended the read
      }
    } else if (!v.value()) {
      ++ends;
      out += "end\n";
    } else {
      out += text(v.value()->bytes()) + "/" + std::to_string(static_cast<unsigned>(v.value()->anomalies())) + "\n";
    }
  }
  return out + state_of(r);
}

std::string tail_of(reader& r) {
  const blfx::tail_info& t = r.tail();
  std::string out = "tail " + std::to_string(t.index_decoded()) + std::to_string(t.metadata_index_decoded());
  for (const blfx::object& o : t.objects()) {
    out += " " + text(o.view().bytes());
  }
  for (const blfx::comment_attribute& a : t.comment_attributes()) {
    out += " " + a.name_utf8() + "=" + a.value_utf8();
  }
  return out + "\n" + state_of(r);
}

using script = std::function<std::string(reader&)>;

// What a caller may do first with a reader just opened. Each call on the
// reader stands in a statement of its own: the operands of one `+` may be
// evaluated in any order, and compilers differ.
const std::vector<std::pair<const char*, script>>& scripts() {
  static const std::vector<std::pair<const char*, script>> all = {
      {"read",
       [](reader& r) {
         std::string out = read_on(r);
         out += tail_of(r);
         return out;
       }},
      {"read twice",
       [](reader& r) {
         std::string out = read_on(r);
         EXPECT_TRUE(r.rewind().has_value());
         out += read_on(r);
         return out;
       }},
      {"tail",
       [](reader& r) {
         std::string out = tail_of(r);
         out += read_on(r);
         return out;
       }},
      {"some, then tail",
       [](reader& r) {
         std::string out;
         for (int i = 0; i < 2; ++i) {
           auto v = r.next();
           out += v ? "ok " : text(v.error());
         }
         out += tail_of(r);
         out += read_on(r);
         out += tail_of(r);
         return out;
       }},
      {"peek and skip",
       [](reader& r) {
         std::string out;
         for (int i = 0; i < 12; ++i) {
           auto p = r.peek();
           out += !p ? text(p.error()) : p.value() ? std::to_string(p.value()->object_size) + " " : "none ";
           auto s = r.skip();
           out += !s ? text(s.error()) : s.value() ? "skipped " : "end ";
         }
         // Part-way through the file the claim may still be open: the status
         // is then the one open() gave, which the decided one may replace
         // (StatusTurnsWhenTheReadMeetsTheDamage). Only the count is compared.
         out += "after " + std::to_string(r.info().objects_read) + "\n";
         out += read_on(r);
         return out;
       }},
      {"the C interface's peek and skip",
       [](reader& r) {
         std::string out;
         for (int i = 0; i < 40; ++i) {
           std::optional<blfx::object_header> h;
           auto p = blfx::detail::reader_access::peek_for_read(r, h);
           out += !p ? text(p.error()) : p.value() ? std::to_string(h->object_size) + " " : "none ";
           auto s = blfx::detail::reader_access::skip_for_read(r);
           out += !s ? text(s.error()) : s.value() ? "skipped " : "end ";
         }
         out += "after " + std::to_string(r.info().objects_read) + "\n";
         out += read_on(r);
         return out;
       }},
      {"seek",
       [](reader& r) {
         std::string out;
         for (const bool exact : {false, true}) {
           for (const std::uint64_t t : {std::uint64_t{0}, std::uint64_t{2500000}, UINT64_MAX}) {
             auto s = r.seek_time(t, blfx::seek_options{exact});
             out += !s ? text(s.error()) : s.value() ? "found " : "none ";
             out += state_of(r);
             out += read_on(r);
           }
         }
         return out;
       }},
      {"metadata",
       [](reader& r) {
         int n = 0;
         auto e = blfx::detail::reader_access::for_each_metadata(
             r, &n, [](void* count, const blfx::metadata_document&) { return ++*static_cast<int*>(count) < 100; });
         std::string out = std::to_string(n) + (e ? "\n" : text(e.error()));
         out += state_of(r);
         out += read_on(r);
         return out;
       }},
  };
  return all;
}

// Runs every script with the claim decided first and with it left open, in
// every mode, and compares; the decided status is check_tail()'s of
// src/format, which walks before anything else. Returns how many files
// ended with a status only the walk gives.
int compare(const bytes& file) {
  int walked = 0;
  for (unsigned m = 0; m < 4; ++m) {
    SCOPED_TRACE("mode " + std::to_string(m));
    const reader_options o = modes(m);
    auto plain = reader::open(blfx::make_memory_source(file), o);
    if (!plain) {
      continue;  // refused before any claim matters
    }
    auto source = blfx::make_memory_source(file);
    const auto header =
        blfx::detail::parse_file_header(std::span<const std::byte>(file).first(144), file.size()).value();
    const auto want = blfx::detail::check_tail(*source, header, file.size(), o).value();
    for (const auto& [name, run] : scripts()) {
      SCOPED_TRACE(name);
      reader first = reader::open(blfx::make_memory_source(file), o).value();
      EXPECT_TRUE(first.check_tail().has_value());
      EXPECT_EQ(first.info().tail, want.status);
      EXPECT_EQ(first.info().tail_check_offset, want.check_offset);
      reader later = reader::open(blfx::make_memory_source(file), o).value();
      EXPECT_EQ(run(later), run(first));
    }
    walked += want.status == tail_status::walk_failed || want.status == tail_status::not_a_boundary;
  }
  return walked;
}

}  // namespace

// Every byte of the data containers' headers, of an object header and of the
// tail fields set to other values, and every truncation in steps: the claim
// decided first or on the way, all the same.
TEST(TailDeferred, SameAsDecidedFirstWhateverIsDamaged) {
  const tail_file f;
  int walked = 0;
  walked += compare(f.bytes());
  std::vector<std::uint64_t> places;
  for (const std::uint64_t c : {data_a, data_b}) {
    for (std::uint64_t i = 0; i < 48; ++i) {
      places.push_back(c + i);  // the container's header, its first object's
    }
  }
  for (std::uint64_t i = 0x48; i < 0x58; ++i) {
    places.push_back(i);
  }
  for (const std::uint64_t at : places) {
    for (const unsigned v : {0x00u, 0x01u, 0x20u, 0x58u, 0xFFu}) {
      SCOPED_TRACE(::testing::Message() << "byte " << at << " = " << v);
      bytes damaged = f.bytes();
      damaged[static_cast<std::size_t>(at)] = static_cast<std::byte>(v);
      walked += compare(damaged);
      if (::testing::Test::HasFailure()) {
        return;
      }
    }
  }
  for (std::size_t n = 144; n < f.bytes().size(); n += 7) {
    SCOPED_TRACE(::testing::Message() << "cut at " << n);
    bytes cut = f.bytes();
    cut.resize(n);
    walked += compare(cut);
  }
  EXPECT_GT(walked, 100);  // the comparison met the case it is about
}

// Claims whose walk does not land, in files whose tail is sound: bytes
// between the containers, a data container whose size takes in the tail, an
// object that runs on past 0x48, damage in the middle of many containers.
TEST(TailDeferred, SameAsDecidedFirstForSoundTails) {
  const bytes one = make_object(86, 56, 1);
  const bytes t = make_object(115, 56, 7);
  const auto close = [&t](blf_builder& b) {
    b.add_tail_container(t);
    b.set_tail_pointers();
  };
  for (const std::size_t junk : {1u, 2u, 3u, 8u, 16u, 40u}) {  // zeros before 0x48
    SCOPED_TRACE(junk);
    blf_builder b;
    b.container(one);
    b.zeros(junk);
    close(b);
    EXPECT_EQ(compare(b.bytes()), 4);
  }
  for (const std::size_t pad : {1u, 2u}) {  // B's pad should be 3: with it the step passes 0x48
    SCOPED_TRACE(pad);
    blf_builder b;
    b.container(one);
    blfx::test::container_options short_pad;
    short_pad.pad = pad;
    b.container(make_object(115, 115, 2), short_pad);
    close(b);
    EXPECT_EQ(compare(b.bytes()), 4);
  }
  {
    // The one container (at 144) reaches to the file's end and holds one
    // object X, the tail container (at 210) inside it, and five bytes after X:
    // "\0LOBJ", the last two bytes of the tail's object and its container's
    // pad. They are too few to look for a shifted start (format-notes §7),
    // and the claim refused as X is read must not lend it the tail's bytes.
    bytes t_last = make_object(115, 59, 7);
    t_last[57] = std::byte{0};
    t_last[58] = std::byte{'L'};
    blf_builder b;
    const bytes start(66, std::byte{0});  // the container's header, X's and two bytes of its body
    b.raw(start);
    ASSERT_EQ(b.size(), 210u);
    blfx::test::container_options no_pad;
    no_pad.pad = 0;
    b.add_tail_container(t_last, no_pad);
    b.raw(bytes{std::byte{'O'}, std::byte{'B'}, std::byte{'J'}});
    const auto end = static_cast<std::uint32_t>(b.size());
    b.set_tail_pointers(210, end - 210, 0);
    bytes file = b.bytes();
    blf_builder other;
    other.container(one);
    std::copy_n(other.bytes().begin() + 144, 32, file.begin() + 144);  // a container header
    const bytes shell = make_object(86, 32, 2);
    std::copy(shell.begin(), shell.end(), file.begin() + 176);
    const auto put = [&file](std::size_t at, std::uint32_t v) {
      for (std::size_t i = 0; i < 4; ++i) {
        file[at + i] = static_cast<std::byte>((v >> (8 * i)) & 0xFF);
      }
    };
    put(144 + 8, end - 144);
    put(144 + 24, end - 176);
    put(176 + 8, end - 5 - 176);
    EXPECT_EQ(compare(file), 4);
  }
  for (const std::uint32_t size : {std::uint32_t{32}, std::uint32_t{84}, std::uint32_t{92}, std::uint32_t{176},
                                   std::uint32_t{180}, std::uint32_t{4000}}) {  // B (88 bytes) misstates its size
    SCOPED_TRACE(size);
    blf_builder b;
    b.container(one);
    blfx::test::container_options wrong;
    wrong.object_size = size;
    b.container(one, wrong);
    close(b);
    EXPECT_EQ(compare(b.bytes()), 4);
  }
  for (const std::uint32_t size : {120u, 112u, 57u, 4000u}) {  // the last object runs into the tail's payload, or past it
    SCOPED_TRACE(size);
    blf_builder b;
    b.container(one);
    blfx::test::object_options longer;
    longer.object_size = size;
    b.container(make_object(86, 56, 2, longer));
    close(b);
    EXPECT_EQ(compare(b.bytes()), 0);
  }
  {
    blf_builder b;  // an unpadded last data container: 0x48 right at its end
    blfx::test::container_options no_pad;
    no_pad.pad = 0;
    b.container(make_object(115, 115, 2), no_pad);
    close(b);
    EXPECT_EQ(compare(b.bytes()), 0);
  }
  {
    blf_builder b;  // no data container at all: 0x48 is the header's end
    close(b);
    EXPECT_EQ(compare(b.bytes()), 0);
  }
  for (const int bad : {0, 7, 19}) {
    SCOPED_TRACE(bad);
    blf_builder b;
    std::uint64_t at = 0;
    for (int i = 0; i < 20; ++i) {
      const std::uint64_t c = b.container(one);
      at = i == bad ? c : at;
    }
    close(b);
    blf_builder header = b;
    header.put_u32(at + 12, 11);  // not a container
    EXPECT_EQ(compare(header.bytes()), 4);
    b.put_u16(at + 16, 7);  // a method no reader knows: the payload fails, the walk does not
    EXPECT_EQ(compare(b.bytes()), 0);
  }
}

// open() reads the same small number of times for 3 and for 3000
// containers; the walk is made once, by the first call that needs it, and
// not at all by a read to the end.
TEST(TailDeferred, OpenMakesFewReads) {
  std::uint64_t counts[2] = {};
  for (int k = 0; k < 2; ++k) {
    const int n = k == 0 ? 3 : 3000;
    blf_builder b;
    for (int i = 0; i < n; ++i) {
      b.container(make_object(86, 56, 1));
    }
    b.add_tail_container(make_object(115, 56, 7));
    b.set_tail_pointers();
    source_control control;
    reader r = open(b.bytes(), control);
    counts[k] = control.reads;
    EXPECT_LE(control.reads, 16u);
    EXPECT_EQ(r.info().tail, tail_status::valid);
    EXPECT_EQ(control.reads, counts[k]);

    (void)r.tail();
    EXPECT_GE(control.reads - counts[k], static_cast<std::uint64_t>(n));
    const std::uint64_t decided = control.reads;
    (void)r.tail();
    EXPECT_TRUE(r.check_tail().has_value());
    EXPECT_EQ(control.reads, decided);

    source_control other;
    reader to_end = open(b.bytes(), other);
    (void)read_on(to_end, n + 10);
    const std::uint64_t read = other.reads;
    EXPECT_EQ(to_end.tail().objects().size(), 1u);
    EXPECT_EQ(other.reads, read);
  }
  EXPECT_EQ(counts[0], counts[1]);
}

// info() after open() reports the claim as valid until the walk, or the
// read, has met the damage; no call hands out the tail before.
TEST(TailDeferred, StatusTurnsWhenTheReadMeetsTheDamage) {
  const tail_file f;
  blf_builder b = f.builder;
  b.put_u32(data_b + 12, 11);
  source_control control;
  reader r = open(b.bytes(), control);
  for (int i = 0; i < 3; ++i) {
    EXPECT_EQ(r.info().tail, tail_status::valid);
    EXPECT_EQ(r.info().tail_check_offset, tail_at);
    ASSERT_TRUE(r.next().value().has_value());
  }
  EXPECT_FALSE(r.next().has_value());
  EXPECT_EQ(r.info().tail, tail_status::walk_failed);
  EXPECT_EQ(r.info().tail_check_offset, data_b);
  EXPECT_TRUE(r.tail().objects().empty());
}

// A strict read that ends with an error in the middle of an object already
// framed: the call that passes over or takes the object decides the claim, as
// any other end of the read does. The object runs from a sound container into
// one whose payload cannot be read, which the walk would pass; a later
// container's damaged header refuses the tail.
TEST(TailDeferred, AnErrorPastTheFramedObjectsHeaderDecidesTheStatus) {
  blf_builder b;
  const bytes whole = make_object(86, 56, 1);
  b.container(bytes(whole.begin(), whole.begin() + 40));
  const std::uint64_t unreadable = b.container(bytes(whole.begin() + 40, whole.end()));
  const std::uint64_t later = b.container(make_object(86, 56, 2));
  b.add_tail_container(make_object(115, 56, 7));
  b.set_tail_pointers();
  b.put_u16(unreadable + 16, 7);
  b.put_u32(later + 12, 11);
  using call = std::pair<const char*, std::function<errc(reader&)>>;
  const std::vector<call> calls = {
      {"next", [](reader& r) { auto v = r.next(); return v ? errc{} : v.error().code; }},
      {"skip", [](reader& r) { auto v = r.skip(); return v ? errc{} : v.error().code; }},
      {"next_for_read",
       [](reader& r) { auto v = blfx::detail::reader_access::next_for_read(r); return v ? errc{} : v.error().code; }},
      {"skip_for_read",
       [](reader& r) { auto v = blfx::detail::reader_access::skip_for_read(r); return v ? errc{} : v.error().code; }},
  };
  for (const auto& [name, run] : calls) {
    SCOPED_TRACE(name);
    reader r = reader::open(blfx::make_memory_source(b.bytes()), modes(2)).value();
    std::optional<blfx::object_header> h;
    auto seen = blfx::detail::reader_access::peek_for_read(r, h);
    ASSERT_TRUE(seen.has_value() && seen.value());
    ASSERT_EQ(r.info().tail, tail_status::valid);  // not decided yet
    EXPECT_EQ(run(r), errc::unsupported_compression);
    EXPECT_EQ(r.info().tail, tail_status::walk_failed);
  }
}

// The source fails while the walk runs: each call returns the error its own
// way, the claim stays open, and the next need decides it.
TEST(TailDeferred, SourceErrorDuringTheWalk) {
  const tail_file f;
  source_control control;
  reader r = open(f.bytes(), control);
  auto held = r.next();
  ASSERT_TRUE(held && held.value());
  control.bad_from = data_b;
  control.bad_to = data_b + 16;
  auto checked = r.check_tail();
  ASSERT_FALSE(checked.has_value());
  EXPECT_EQ(checked.error().code, errc::io_error);
  EXPECT_TRUE(r.tail().objects().empty());
  EXPECT_TRUE(r.tail().comment_attributes().empty());
  EXPECT_EQ(r.info().tail, tail_status::valid);
  EXPECT_EQ(text(held.value()->bytes()), text(f.data[0]));  // no view was invalidated
  int n = 0;
  const auto visit = [](void* count, const blfx::metadata_document&) { return ++*static_cast<int*>(count) < 9; };
  EXPECT_FALSE(blfx::detail::reader_access::for_each_metadata(r, &n, visit).has_value());

  auto sought = r.seek_time(0);
  ASSERT_FALSE(sought.has_value());
  EXPECT_EQ(sought.error().code, errc::io_error);
  ASSERT_TRUE(r.next().has_value());  // the reader is at its end
  EXPECT_FALSE(r.next().value().has_value());

  control.bad_to = 0;
  EXPECT_EQ(r.tail().objects().size(), 2u);
  ASSERT_TRUE(r.rewind().has_value());
  EXPECT_EQ(text(r.next().value()->bytes()), text(f.data[0]));
}

// open() itself: an unreadable tail region fails it, as long as the walk
// would have got there; behind a damaged container it is never needed.
TEST(TailDeferred, SourceErrorInTheTailRegionAtOpen) {
  const tail_file f;
  source_control control;
  control.bad_from = tail_at + 16;
  control.bad_to = tail_at + 32;
  auto refused = reader::open(std::make_unique<controlled_source>(f.bytes(), control));
  ASSERT_FALSE(refused.has_value());
  EXPECT_EQ(refused.error().code, errc::io_error);
  blf_builder b = f.builder;
  b.put_u32(data_b + 12, 11);
  reader r = open(b.bytes(), control);
  EXPECT_EQ(r.info().tail, tail_status::walk_failed);
  EXPECT_EQ(r.info().tail_check_offset, data_b);
}

// The five calls that meet the end of the data, as the type of the object
// each gives (0 at the end), or minus its error's code. peek() is followed by
// a skip(), so that each call moves on by one.
std::vector<std::pair<const char*, std::function<int(reader&)>>> ending_calls() {
  const auto code = [](const blfx::error& e) { return -static_cast<int>(e.code); };
  const auto type = [](std::uint32_t t) { return static_cast<int>(t); };
  return {
      {"next", [=](reader& r) { auto v = r.next(); return !v ? code(v.error()) : v.value() ? type(v.value()->type()) : 0; }},
      {"peek",
       [=](reader& r) {
         auto v = r.peek();
         if (!v || !v.value()) {
           return !v ? code(v.error()) : 0;
         }
         const int seen = type(v.value()->object_type_raw);
         return r.skip().value() ? seen : 0;
       }},
      {"skip",
       [=](reader& r) {
         auto v = r.skip();
         return !v ? code(v.error()) : v.value() ? 1 : 0;
       }},
      {"peek_for_read",
       [=](reader& r) {
         std::optional<blfx::object_header> h;
         auto v = blfx::detail::reader_access::peek_for_read(r, h);
         if (!v || !v.value()) {
           return !v ? code(v.error()) : 0;
         }
         const int seen = type(h->object_type_raw);
         return r.skip().value() ? seen : 0;
       }},
      {"next_for_read",
       [=](reader& r) {
         auto v = blfx::detail::reader_access::next_for_read(r);
         if (!v || !v.value()) {
           return !v ? code(v.error()) : 0;
         }
         // Its header is left to the caller to decode: the type from the bytes.
         return type(blfx::detail::decode_common_header(v.value()->bytes(), 32).header.object_type_raw);
       }},
  };
}

// What `call` gives, call after call, to the second end in a row.
std::vector<int> give(reader& r, const std::function<int(reader&)>& call) {
  std::vector<int> out;
  for (int ends = 0; ends < 2 && out.size() < 50;) {
    const int got = call(r);
    ends = got == 0 ? ends + 1 : 0;
    out.push_back(got);
  }
  return out;
}

// `want` as skip() tells it: 1 for every object.
std::vector<int> as_told_by(const std::string& name, std::vector<int> want) {
  if (name == "skip") {
    std::replace_if(want.begin(), want.end(), [](int v) { return v > 0; }, 1);
  }
  return want;
}

constexpr int payload_error = -static_cast<int>(errc::unsupported_compression);
constexpr int source_error = -static_cast<int>(errc::io_error);

// A strict read ended by container A's payload error, B's header unreadable
// when the claim is to be decided: the read's own error comes first. The
// walk is made again for the tail's objects: when it succeeds they follow, as
// when the walk was made first; when it fails its error is told, once, and
// then the end, with no walk in every later call. A later check_tail(),
// rewind() or seek takes it up again.
TEST(TailDeferred, SourceErrorAfterTheReadsOwn) {
  const tail_file f;
  blf_builder b = f.builder;
  b.put_u16(data_a + 16, 7);
  for (const auto& [name, call] : ending_calls()) {
    SCOPED_TRACE(name);
    {
      source_control control;
      reader r = open(b.bytes(), control, modes(2));
      control.bad_from = data_b;
      control.bad_to = data_b + 16;
      control.failures = 1;
      EXPECT_EQ(give(r, call), as_told_by(name, {payload_error, 115, 115, 65, 65, 0, 0}));
      EXPECT_EQ(control.failures, 0u);
    }
    source_control control;
    reader r = open(b.bytes(), control, modes(2));
    control.bad_from = data_b;
    control.bad_to = data_b + 16;
    EXPECT_EQ(give(r, call), (std::vector<int>{payload_error, source_error, 0, 0}));
    const std::uint64_t reads = control.reads;
    EXPECT_EQ(call(r), 0);
    EXPECT_EQ(control.reads, reads);
    ASSERT_TRUE(r.rewind().has_value());
    EXPECT_EQ(give(r, call), (std::vector<int>{payload_error, source_error, 0, 0}));
    EXPECT_FALSE(r.seek_time(0).has_value());
    EXPECT_EQ(give(r, call), (std::vector<int>{source_error, 0, 0}));
    control.bad_to = 0;
    ASSERT_TRUE(r.check_tail().has_value());
    EXPECT_EQ(give(r, call), as_told_by(name, {115, 115, 65, 65, 0, 0}));
  }
}

// In recovery mode a source's errc::corrupt_container reads as damage: the
// read passes over B, whose header it could not see, and ends without an
// error, the claim not decided. The end decides it: the tail's objects
// follow, or the walk's error and then the end.
TEST(TailDeferred, SourceErrorReadAsDamage) {
  const tail_file f;
  constexpr int damage = -static_cast<int>(errc::corrupt_container);
  for (const auto& [name, call] : ending_calls()) {
    SCOPED_TRACE(name);
    std::vector<int> passed;  // what a walk made first gives, for one failed read
    for (const bool first : {true, false}) {
      source_control control;
      reader r = open(f.bytes(), control, modes(3));
      if (first) {
        ASSERT_TRUE(r.check_tail().has_value());
      }
      control.bad_from = data_b;
      control.bad_to = data_b + 16;
      control.code = errc::corrupt_container;
      control.failures = 1;
      const std::vector<int> got = give(r, call);
      EXPECT_EQ(control.failures, 0u);
      if (first) {
        passed = got;
        ASSERT_GE(got.size(), 6u);
        EXPECT_EQ(std::vector<int>(got.end() - 6, got.end()), as_told_by(name, {115, 115, 65, 65, 0, 0}));
        EXPECT_EQ(std::count(got.begin(), got.end(), damage), 1);
      } else {
        EXPECT_EQ(got, passed);
      }
    }
    source_control control;
    reader r = open(f.bytes(), control, modes(3));
    control.bad_from = data_b;
    control.bad_to = data_b + 16;
    control.code = errc::corrupt_container;
    std::vector<int> want(passed.begin(), passed.end() - 6);
    want.insert(want.end(), {damage, 0, 0});
    EXPECT_EQ(give(r, call), want);
  }
}

// Without return_tail_objects the end needs no answer from the tail: the
// claim is decided there, so that info() tells the final status, and an
// error met in that is left to check_tail(); the walk is not tried again.
TEST(TailDeferred, TheEndDecidesTheStatus) {
  const tail_file f;
  blf_builder b = f.builder;
  b.put_u16(data_a + 16, 7);
  b.put_u32(data_b + 12, 11);
  for (const auto& [name, call] : ending_calls()) {
    SCOPED_TRACE(name);
    source_control control;
    reader r = open(b.bytes(), control);
    control.bad_from = data_b;
    control.bad_to = data_b + 16;
    control.failures = 1;
    EXPECT_EQ(give(r, call), (std::vector<int>{payload_error, 0, 0}));
    EXPECT_EQ(r.info().tail, tail_status::walk_failed);
    EXPECT_EQ(r.info().tail_check_offset, data_b);

    source_control other;
    reader failing = open(b.bytes(), other);
    other.bad_from = data_b;
    other.bad_to = data_b + 16;
    EXPECT_EQ(give(failing, call), (std::vector<int>{payload_error, 0, 0}));
    EXPECT_EQ(failing.info().tail, tail_status::valid);
    const std::uint64_t reads = other.reads;
    EXPECT_EQ(call(failing), 0);
    EXPECT_EQ(other.reads, reads);
    auto told = failing.check_tail();
    ASSERT_FALSE(told.has_value());
    EXPECT_EQ(told.error().code, errc::io_error);
  }
}

// The same with a source that throws: the exception leaves the call, and
// the call made again, whichever of the three it is, returns the read's own
// error, then the tail's objects.
TEST(TailDeferred, ThrowDuringTheWalkKeepsTheReadsError) {
  const tail_file f;
  blf_builder b = f.builder;
  b.put_u16(data_a + 16, 7);
  using call = std::function<errc(reader&)>;  // the error's code; errc{} when there is none
  const std::vector<call> calls = {
      [](reader& r) { auto v = r.next(); return v ? errc{} : v.error().code; },
      [](reader& r) { auto v = r.peek(); return v ? errc{} : v.error().code; },
      [](reader& r) { auto v = r.skip(); return v ? errc{} : v.error().code; },
      [](reader& r) {
        std::optional<blfx::object_header> h;
        auto v = blfx::detail::reader_access::peek_for_read(r, h);
        return v ? errc{} : v.error().code;
      },
      [](reader& r) { auto v = blfx::detail::reader_access::next_for_read(r); return v ? errc{} : v.error().code; },
  };
  for (std::size_t i = 0; i < calls.size(); ++i) {
    for (std::size_t k = 0; k < calls.size(); ++k) {
      SCOPED_TRACE(::testing::Message() << i << " then " << k);
      source_control control;
      reader r = open(b.bytes(), control, modes(2));
      control.bad_from = data_b;
      control.bad_to = data_b + 16;
      control.throws = true;
      EXPECT_THROW((void)calls[i](r), std::runtime_error);
      EXPECT_THROW((void)calls[k](r), std::runtime_error);
      EXPECT_THROW((void)r.tail(), std::runtime_error);
      EXPECT_THROW((void)r.seek_time(0), std::runtime_error);
      control.bad_to = 0;
      EXPECT_EQ(calls[k](r), errc::unsupported_compression);
      auto o = r.next();
      ASSERT_TRUE(o.has_value() && o.value().has_value());
      EXPECT_EQ(text(o.value()->bytes()), text(f.tail[0]));
    }
  }
}

// A rewind or a seek drops the error a throw left behind: the data read
// again gives its objects, its error once, then the end.
TEST(TailDeferred, RepositioningDropsTheKeptError) {
  const tail_file f;
  blf_builder b = f.builder;
  b.put_u16(data_b + 16, 7);
  for (const bool seek : {false, true}) {
    source_control control;
    reader r = open(b.bytes(), control);
    for (int i = 0; i < 3; ++i) {
      ASSERT_TRUE(r.next().value().has_value());
    }
    control.bad_from = data_a;  // the walk's first read; the stream is past it
    control.bad_to = data_a + 16;
    control.throws = true;
    EXPECT_THROW((void)r.next(), std::runtime_error);
    control.bad_to = 0;
    if (seek) {
      ASSERT_TRUE(r.seek_time(0).value());
    } else {
      ASSERT_TRUE(r.check_tail().has_value());
      ASSERT_TRUE(r.rewind().has_value());
    }
    for (std::size_t i = 0; i < 3; ++i) {
      auto v = r.next();
      ASSERT_TRUE(v.has_value() && v.value().has_value());
      EXPECT_EQ(text(v.value()->bytes()), text(f.data[i]));
    }
    auto e = r.next();
    ASSERT_FALSE(e.has_value());
    EXPECT_EQ(e.error().code, errc::unsupported_compression);
    auto end = r.next();
    ASSERT_TRUE(end.has_value());
    EXPECT_FALSE(end.value().has_value());
  }
}

TEST(TailDeferred, MovedFrom) {
  const tail_file f;
  reader r = reader::open(blfx::make_memory_source(f.bytes())).value();
  const reader other = std::move(r);
  auto checked = r.check_tail();  // NOLINT(bugprone-use-after-move)
  ASSERT_FALSE(checked.has_value());
  EXPECT_EQ(checked.error().code, errc::invalid_state);
}
