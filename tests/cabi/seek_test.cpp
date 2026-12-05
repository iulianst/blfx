// Seeking by time through the C interface (docs/format-notes.md §15, §16):
// the same seek as the C++ reader's, so the same files and targets land on
// the same objects (the C++ halves are in tests/unit/seek_test.cpp); every
// outcome drops an announced object; the progress callback, its period and
// a cancel, which leaves the stream where the scan started. "None" means
// BLSeekTime returns 0 and the next peek finds no object. Every expected
// landing is worked by hand in the comments, from the key rule: flags bit 0
// set, the raw timestamp x 10000 modulo 2^64; any other flags, the raw
// value as nanoseconds; an object shorter than 32 bytes has no key and is
// never the target; the first object in file order whose key is at or
// after the target.
#include "cabi_files.hpp"
#include "read_files.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <future>
#include <limits>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace {

using blfx::test::filled_base;
using blfx::test::guarded_buffer;
using blfx::test::narrow;
using blfx::test::ns_object;
using blfx::test::one_container_file;
using blfx::test::scratch_dir;
using blfx::test::timed_object;
using bytes = std::vector<std::byte>;

constexpr std::uint32_t read_mode = 0x80000000u;  // GENERIC_READ
constexpr std::uint64_t ms = 1000000;
constexpr std::uint64_t max64 = std::numeric_limits<std::uint64_t>::max();
constexpr std::uint64_t canary = 0xDEADBEEFDEADBEEFull;
// 2^64 / 10000 + 1: its x 10000 product is 2^64 + 8384, so its key wraps to
// 8384 (format-notes §16).
constexpr std::uint64_t overflow_raw = 1844674407370956;

// A read handle on the file at `path`, closed when the object goes.
class handle {
public:
  explicit handle(const std::filesystem::path& path) : h_(BLCreateFile(narrow(path).c_str(), read_mode)) {
    EXPECT_NE(h_, BLINVALID_HANDLE_VALUE);
  }
  handle(const handle&) = delete;
  handle& operator=(const handle&) = delete;
  ~handle() { BLCloseHandle(h_); }
  BLHANDLE get() const noexcept { return h_; }

private:
  BLHANDLE h_;
};

// The next object of `h`, peeked and read whole (every object here is read
// as stored); empty when the peek finds none.
std::optional<bytes> next_object(BLHANDLE h) {
  VBLObjectHeaderBase base = filled_base();
  if (BLPeekObject(h, &base) != 1) {
    return std::nullopt;
  }
  guarded_buffer b(base.mObjectSize);
  b.put_base(base);
  EXPECT_EQ(BLReadObjectSecure(h, b.object(), b.size()), 1);
  EXPECT_TRUE(b.guard_intact());
  bytes out(b.size());
  std::memcpy(out.data(), b.data(), b.size());
  return out;
}

// A fresh handle on `path` seeks to `target` with no callback: the object
// it lands on (the next peek names it), or empty when the seek returns 0
// (the next peek then finds no object).
std::optional<bytes> lands(const std::filesystem::path& path, std::uint64_t target) {
  handle h(path);
  const int sought = BLSeekTime(h.get(), target, nullptr, nullptr, 0);
  EXPECT_TRUE(sought == 0 || sought == 1);
  auto got = next_object(h.get());
  EXPECT_EQ(sought == 1, got.has_value()) << "the seek's result and the next peek disagree";
  return got;
}

void expect_lands(const std::filesystem::path& path, const std::vector<std::uint64_t>& targets,
                  const std::optional<bytes>& want, const char* what) {
  for (const std::uint64_t t : targets) {
    SCOPED_TRACE(::testing::Message() << what << ", target " << t);
    EXPECT_EQ(lands(path, t), want);
  }
}

// Writes `file` into `dir` as `name`; its path.
std::filesystem::path put(const scratch_dir& dir, const char* name, const bytes& file) {
  const auto p = dir / name;
  blfx::test::write_file(p, file);
  return p;
}

// What a progress callback saw.
// The callback's argument is the record itself, so a wrong argument cannot
// count a call.
struct calls {
  int count = 0;
  int cancel_at = 0;  // cancel on this call (1 = the first); 0 never
  std::vector<float> progress;
};

int BLFX_CALLBACK_CALL record(void* argument, float progress) {
  auto* c = static_cast<calls*>(argument);
  ++c->count;
  c->progress.push_back(progress);
  return c->cancel_at != 0 && c->count >= c->cancel_at ? 1 : 0;
}

}  // namespace

// S16 (16 bytes), A (flags 2, 1 ms), OVF (flags 1, raw 2^64 / 10000 + 1,
// key 8384), S24 (24 bytes), B (flags 2, 2 ms). Target 0: S16 has no key,
// A's 1000000 >= 0 -> A. 1.5 ms: A's 1000000 and OVF's 8384 are below it,
// S24 has no key, B's 2000000 -> B. 3 ms: nothing reaches it -> none.
TEST(CabiSeek, KeylessAndOverflowFile) {
  scratch_dir dir;
  const bytes s16 = blfx::test::make_object(86, 16, 11);
  const bytes a = ns_object(1 * ms, 12);
  const bytes ovf = timed_object(1, overflow_raw, 13);
  const bytes s24 = timed_object(2, 0, 14, 24);
  const bytes b = ns_object(2 * ms, 15);
  const auto p = put(dir, "keyless.blf", one_container_file({s16, a, ovf, s24, b}));
  EXPECT_EQ(lands(p, 0), a);
  EXPECT_EQ(lands(p, 1500000), b);
  EXPECT_EQ(lands(p, 3 * ms), std::nullopt);
}

// The five files of wrapping keys (format-notes §16), every object 56
// bytes, header version 1, one stored container, no index; OV = flags 1,
// raw 2^64 / 10000 + 1, key (2^64 + 8384) mod 2^64 = 8384.
TEST(CabiSeek, WrappingKeyCases) {
  scratch_dir dir;
  const bytes ov = timed_object(1, overflow_raw, 20);
  {
    // (a) [A 1 ms][OV][C 5 ms]: up to 1000000, A comes first; above it A is
    // below the target and so is OV (8384), C's 5000000 is reached up to
    // 5000000; above that nothing.
    const bytes a = ns_object(1 * ms, 21);
    const bytes c = ns_object(5 * ms, 22);
    const auto p = put(dir, "a.blf", one_container_file({a, ov, c}));
    expect_lands(p, {0, 8383, 8384, 8385, 1000000}, a, "(a) A");
    expect_lands(p, {1000001, 2000000, 5000000}, c, "(a) C");
    expect_lands(p, {6000000, max64 - 1, max64}, std::nullopt, "(a) none");
  }
  {
    // (b) [OV][A 1 ms][B 2 ms]: OV's 8384 serves targets up to 8384; then A
    // up to 1000000, B up to 2000000, then nothing.
    const bytes a = ns_object(1 * ms, 23);
    const bytes b = ns_object(2 * ms, 24);
    const auto p = put(dir, "b.blf", one_container_file({ov, a, b}));
    expect_lands(p, {0, 5000, 8384}, ov, "(b) OV");
    expect_lands(p, {8385, 10000, 1000000}, a, "(b) A");
    expect_lands(p, {1500000, 2000000}, b, "(b) B");
    expect_lands(p, {2000001, max64}, std::nullopt, "(b) none");
    // Landed on OV, the timestamp peek reports the same wrapped key.
    handle h(p);
    ASSERT_EQ(BLSeekTime(h.get(), 5000, nullptr, nullptr, 0), 1);
    VBLObjectHeaderBase base = filled_base();
    ASSERT_EQ(BLPeekObject(h.get(), &base), 1);
    std::uint64_t ts = canary;
    EXPECT_EQ(BLPeekTimestamp(h.get(), &base, &ts), 1);
    EXPECT_EQ(ts, 8384u);
  }
  {
    // (c) X: flags 1, raw 1844674407370955, key 18446744073709550000
    // (no overflow).
    const bytes x = timed_object(1, 1844674407370955, 25);
    const auto p = put(dir, "c.blf", one_container_file({ns_object(1 * ms, 26), x, ns_object(5 * ms, 27)}));
    expect_lands(p, {2000000, 6000000, 18446744073709550000u}, x, "(c) X");
    expect_lands(p, {18446744073709550001u, max64}, std::nullopt, "(c) none");
  }
  {
    // (d) Y: flags 1, raw 2^64 - 1, key (2^64 - 1) x 10000 mod 2^64 =
    // 2^64 - 10000 = 18446744073709541616.
    const bytes first = ns_object(1 * ms, 28);
    const bytes y = timed_object(1, max64, 29);
    const auto p = put(dir, "d.blf", one_container_file({first, y, ns_object(5 * ms, 30)}));
    expect_lands(p, {0, 1000000}, first, "(d) 1 ms");
    expect_lands(p, {2000000, 6000000, 18446744073709541615u, 18446744073709541616u}, y, "(d) Y");
    expect_lands(p, {max64}, std::nullopt, "(d) none");
  }
  {
    // (e) Z: flags 2, raw 2^64 - 1: its key is the raw value, at or after
    // every target.
    const bytes z = timed_object(2, max64, 31);
    const auto p = put(dir, "e.blf", one_container_file({ns_object(1 * ms, 32), z, ns_object(5 * ms, 33)}));
    expect_lands(p, {2000000, max64 - 1, max64}, z, "(e) Z");
  }
}

// [1 ms, flags 2][24 bytes, flags 1][5 ms, flags 2], target 2 ms: the
// 24-byte object has no key (it holds no timestamp), so the 5-ms object;
// target 1 ms: the 1-ms object, first in file order.
TEST(CabiSeek, ShortObjectNeverTarget) {
  scratch_dir dir;
  const bytes first = ns_object(1 * ms, 40);
  const bytes short_one = timed_object(1, 0, 41, 24);
  const bytes last = ns_object(5 * ms, 42);
  const auto p = put(dir, "short.blf", one_container_file({first, short_one, last}));
  EXPECT_EQ(lands(p, 2 * ms), last);
  EXPECT_EQ(lands(p, 1 * ms), first);
}

// For each case object (raw timestamp 2000000) in a file 1 ms / case /
// 3 ms (flags 2): flags with bit 0 (1, 3, 0xFFFFFFFF) give 20 s; any other
// flags (2, 0, 4, 0x80000002) give 2 ms; a 16- or 24-byte object has no
// key; header versions 0, 4 and 0xFFFF (flags 2) are ignored, the key is
// 2 ms. Targets 0, 1.5 ms, 2 ms, 2.5 ms, 3 ms, 19 s and 21 s.
TEST(CabiSeek, FlagAndHeaderCaseFiles) {
  scratch_dir dir;
  const bytes first = ns_object(1 * ms, 50);
  const bytes last = ns_object(3 * ms, 51);
  const std::vector<std::uint64_t> targets{0, 1500000, 2 * ms, 2500000, 3 * ms, 19000 * ms, 21000 * ms};
  int n = 0;
  const auto check = [&](const bytes& case_object, const std::vector<std::optional<bytes>>& want, const char* what) {
    const std::string name = "case_" + std::to_string(n++) + ".blf";
    const auto p = put(dir, name.c_str(), one_container_file({first, case_object, last}));
    for (std::size_t i = 0; i < targets.size(); ++i) {
      SCOPED_TRACE(::testing::Message() << what << ", target " << targets[i]);
      EXPECT_EQ(lands(p, targets[i]), want[i]);
    }
  };
  for (const std::uint32_t flags : {2u, 0u, 4u, 0x80000002u}) {
    const bytes c = timed_object(flags, 2 * ms, 52);
    check(c, {first, c, c, last, last, std::nullopt, std::nullopt}, "ns-like flags");
  }
  for (const std::uint32_t flags : {1u, 3u, 0xFFFFFFFFu}) {
    const bytes c = timed_object(flags, 2 * ms, 53);
    check(c, {first, c, c, c, c, c, std::nullopt}, "10-us flags");
  }
  for (const std::uint32_t size : {16u, 24u}) {
    const bytes c = timed_object(2, 2 * ms, 54, size);
    check(c, {first, last, last, last, last, std::nullopt, std::nullopt}, "short object");
  }
  for (const std::uint32_t version : {0u, 4u, 0xFFFFu}) {
    bytes c = timed_object(2, 2 * ms, 55);
    blfx::test::put_field(c, 6, version, 2);
    check(c, {first, c, c, last, last, std::nullopt, std::nullopt}, "header version");
  }
}

// An announced object is dropped by every seek: peek the first object,
// seek to 2 ms -> 1, and the next peek names the 2-ms object (a kept
// announcement would make that peek fail). After a seek past the end the
// timestamp peek finds nothing announced (its output unchanged), and the
// next peek finds no object.
TEST(CabiSeek, DropsPending) {
  scratch_dir dir;
  const bytes a = ns_object(1 * ms, 60);
  const bytes b = ns_object(2 * ms, 61);
  const bytes c = ns_object(3 * ms, 62);
  const auto p = put(dir, "drops.blf", one_container_file({a, b, c}));
  {
    handle h(p);
    VBLObjectHeaderBase base = filled_base();
    ASSERT_EQ(BLPeekObject(h.get(), &base), 1);
    ASSERT_EQ(BLSeekTime(h.get(), 2 * ms, nullptr, nullptr, 0), 1);
    EXPECT_EQ(next_object(h.get()), b);
    EXPECT_EQ(next_object(h.get()), c);
  }
  {
    handle h(p);
    VBLObjectHeaderBase base = filled_base();
    ASSERT_EQ(BLPeekObject(h.get(), &base), 1);
    EXPECT_EQ(BLSeekTime(h.get(), 3 * ms + 1, nullptr, nullptr, 0), 0);
    std::uint64_t ts = canary;
    EXPECT_EQ(BLPeekTimestamp(h.get(), &base, &ts), 0);
    EXPECT_EQ(ts, canary);
    EXPECT_EQ(next_object(h.get()), std::nullopt);
  }
}

// K (16 bytes), A (flags 2, 1 ms), B (flags 2, 2 ms): read up to A, then a
// seek to 2 ms whose callback cancels on its first call: 0, the callback
// called once with the caller's argument; the scan started at the first
// object (no index), so the next peek names K, and K's timestamp peek
// fails with the output unchanged (it is shorter than 32 bytes).
TEST(CabiSeek, CancelOnFirstCallback) {
  scratch_dir dir;
  const bytes k = blfx::test::make_object(86, 16, 70);
  const bytes a = ns_object(1 * ms, 71);
  const bytes b = ns_object(2 * ms, 72);
  const auto p = put(dir, "cancel.blf", one_container_file({k, a, b}));
  handle h(p);
  EXPECT_EQ(next_object(h.get()), k);
  EXPECT_EQ(next_object(h.get()), a);
  calls c;
  c.cancel_at = 1;
  EXPECT_EQ(BLSeekTime(h.get(), 2 * ms, &c, record, 0), 0);
  EXPECT_EQ(c.count, 1);
  VBLObjectHeaderBase base = filled_base();
  ASSERT_EQ(BLPeekObject(h.get(), &base), 1);
  EXPECT_EQ(base.mObjectSize, 16u);
  std::uint64_t ts = canary;
  EXPECT_EQ(BLPeekTimestamp(h.get(), &base, &ts), 0);
  EXPECT_EQ(ts, canary);
  guarded_buffer kb(16);
  kb.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h.get(), kb.object(), kb.size()), 1);
  EXPECT_EQ(std::memcmp(kb.data(), k.data(), 16), 0);
  EXPECT_EQ(next_object(h.get()), a);
}

namespace {

// 1000 objects, object i at (i + 1) ms (object 0 at 0.5 ms), in containers
// of 4000 payload bytes, with a seek index naming every 100th object at its
// own timestamp.
blfx::test::indexed_file index_file() {
  std::vector<bytes> data;
  for (std::size_t i = 0; i < 1000; ++i) {
    const std::uint64_t ns = i == 0 ? ms / 2 : (i + 1) * ms;
    data.push_back(timed_object(2, ns, static_cast<std::uint32_t>(i + 100)));
  }
  blfx::test::indexed_file f(std::move(data), 4000, 0);
  std::vector<blfx::test::index_point> entries;
  for (std::size_t i = 0; i < 1000; i += 100) {
    entries.push_back(f.point(i, i == 0 ? ms / 2 : (i + 1) * ms));
  }
  f.close({blfx::test::index_object(entries), blfx::test::tail_v1_object()});
  return f;
}

}  // namespace

// A cancel at a later call leaves the stream where the scan started. With
// the index, a seek to 500.5 ms starts at the last entry below it, object
// 400 (401 ms): cancelled at the third call, the next object is object
// 400, and the seek returned 0. Without it (a file of the same objects with
// no tail), the scan starts at the first object: the next object is object
// 0. A callback that never cancels lands on object 500 (501 ms) in both.
TEST(CabiSeek, CancelLaterReturnsToScanStart) {
  scratch_dir dir;
  const blfx::test::indexed_file f = index_file();
  const auto indexed = put(dir, "indexed.blf", f.bytes());
  const auto plain = put(dir, "plain.blf", one_container_file(f.objects));
  struct start_case {
    std::filesystem::path path;
    std::size_t start;
  };
  for (const start_case& s : {start_case{indexed, 400}, start_case{plain, 0}}) {
    SCOPED_TRACE(s.start);
    {
      handle h(s.path);
      calls c;
      c.cancel_at = 3;
      EXPECT_EQ(BLSeekTime(h.get(), 500500000, &c, record, 0), 0);
      EXPECT_EQ(c.count, 3);
      EXPECT_EQ(next_object(h.get()), f.objects[s.start]);
    }
    {
      handle h(s.path);
      calls c;
      EXPECT_EQ(BLSeekTime(h.get(), 500500000, &c, record, 0), 1);
      EXPECT_GE(c.count, 1);
      EXPECT_EQ(next_object(h.get()), f.objects[500]);
    }
  }
}

// 200 objects (1..200 ms) in 20 stored containers of 10 objects each, a
// seek past the last one (it scans the whole file): with period 0 the
// callback is called at least once, with the caller's argument, every
// progress value in [0, 1] and never less than the one before, the last
// above 0 (the scan reached later containers); with a period of 60000 ms
// (a seek takes far less) exactly once. No callback: the same result.
TEST(CabiSeek, PeriodAndProgress) {
  scratch_dir dir;
  std::vector<std::byte> stream;
  for (std::uint32_t i = 0; i < 200; ++i) {
    blfx::test::append(stream, ns_object((i + 1) * ms, i + 1));
  }
  blfx::test::blf_builder builder;
  builder.split(stream, std::vector<std::size_t>(20, 560));
  const auto p = put(dir, "two_hundred.blf", builder.bytes());
  {
    handle h(p);
    calls c;
    EXPECT_EQ(BLSeekTime(h.get(), 201 * ms, &c, record, 0), 0);
    EXPECT_GE(c.count, 1);
    ASSERT_EQ(c.progress.size(), static_cast<std::size_t>(c.count));
    float before = 0.0f;
    for (const float v : c.progress) {
      EXPECT_GE(v, 0.0f);
      EXPECT_LE(v, 1.0f);
      EXPECT_GE(v, before);
      before = v;
    }
    EXPECT_GT(c.progress.back(), 0.0f);
    EXPECT_EQ(next_object(h.get()), std::nullopt);
  }
  {
    handle h(p);
    calls c;
    EXPECT_EQ(BLSeekTime(h.get(), 201 * ms, &c, record, 60000), 0);
    EXPECT_EQ(c.count, 1);
  }
  {
    handle h(p);
    calls c;
    EXPECT_EQ(BLSeekTime(h.get(), 150 * ms, &c, record, 60000), 1);
    EXPECT_EQ(c.count, 1);
    const auto got = next_object(h.get());
    ASSERT_TRUE(got.has_value());
    EXPECT_EQ(blfx::test::le(*got, 24, 8), 150 * ms);
  }
  {
    handle h(p);
    EXPECT_EQ(BLSeekTime(h.get(), 150 * ms, nullptr, nullptr, 0), 1);
    const auto got = next_object(h.get());
    ASSERT_TRUE(got.has_value());
    EXPECT_EQ(blfx::test::le(*got, 24, 8), 150 * ms);
  }
}

// A target after every key: 0, the next peek finds no object, and so does
// a second seek past the end; a seek to 0 then lands on the first object
// again.
TEST(CabiSeek, PastEnd) {
  scratch_dir dir;
  const bytes a = ns_object(1 * ms, 80);
  const bytes b = ns_object(2 * ms, 81);
  const auto p = put(dir, "past.blf", one_container_file({a, b}));
  handle h(p);
  EXPECT_EQ(BLSeekTime(h.get(), 2 * ms + 1, nullptr, nullptr, 0), 0);
  EXPECT_EQ(next_object(h.get()), std::nullopt);
  EXPECT_EQ(BLSeekTime(h.get(), max64, nullptr, nullptr, 0), 0);
  EXPECT_EQ(next_object(h.get()), std::nullopt);
  EXPECT_EQ(BLSeekTime(h.get(), 0, nullptr, nullptr, 0), 1);
  EXPECT_EQ(next_object(h.get()), a);
  EXPECT_EQ(next_object(h.get()), b);
}

// A handle the registry does not hold, a closed one and a write handle: 0,
// the callback never called.
TEST(CabiSeek, RefusedHandles) {
  scratch_dir dir;
  calls c;
  EXPECT_EQ(BLSeekTime(nullptr, 0, &c, record, 0), 0);
  EXPECT_EQ(BLSeekTime(BLINVALID_HANDLE_VALUE, 0, &c, record, 0), 0);
  BLHANDLE w = BLCreateFile(narrow(dir / "w.blf").c_str(), 0x40000000u);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLSeekTime(w, 0, &c, record, 0), 0);
  EXPECT_EQ(BLCloseHandle(w), 1);
  const auto p = put(dir, "one.blf", one_container_file({ns_object(1 * ms, 90)}));
  BLHANDLE r = BLCreateFile(narrow(p).c_str(), read_mode);
  ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLCloseHandle(r), 1);
  EXPECT_EQ(BLSeekTime(r, 0, &c, record, 0), 0);
  EXPECT_EQ(c.count, 0);
}

namespace {

// What a callback that calls back into the handle being sought saw: the
// results of its peek, its nested seek and its close of that handle, on
// its first call.
struct reentry {
  BLHANDLE handle = nullptr;
  int count = 0;
  int peeked = -1;
  int sought = -1;
  int closed = -1;
};

int BLFX_CALLBACK_CALL reenter(void* argument, float) {
  auto* r = static_cast<reentry*>(argument);
  if (r->count++ == 0) {
    VBLObjectHeaderBase base = filled_base();
    r->peeked = BLPeekObject(r->handle, &base);
    r->sought = BLSeekTime(r->handle, 0, nullptr, nullptr, 0);
    r->closed = BLCloseHandle(r->handle);
  }
  return 0;
}

}  // namespace

// A callback that calls the C interface on the handle being sought, from
// the seeking thread (format-notes §16): every such call returns 0 at once,
// without waiting for the handle (the seek holds it), the close included,
// which leaves the handle open. A (1 ms), B (2 ms), a seek to 2 ms: the
// seek goes on and lands on B (1), the next object read is B, and the
// handle's own close then returns 1. The seek runs on a thread of its own
// under a deadline: a call that waited for the handle would never return,
// so past the deadline the test process ends with a failure rather than
// hang.
TEST(CabiSeek, CallbackReentryFails) {
  scratch_dir dir;
  const bytes a = ns_object(1 * ms, 91);
  const bytes b = ns_object(2 * ms, 92);
  const auto p = put(dir, "reentry.blf", one_container_file({a, b}));
  BLHANDLE h = BLCreateFile(narrow(p).c_str(), read_mode);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  reentry r;
  r.handle = h;
  std::packaged_task<int()> seek([&] { return BLSeekTime(h, 2 * ms, &r, reenter, 0); });
  std::future<int> result = seek.get_future();
  std::thread seeker(std::move(seek));
  if (result.wait_for(std::chrono::seconds(30)) != std::future_status::ready) {
    std::fprintf(stderr, "CabiSeek.CallbackReentryFails: the seek did not return within 30 s "
                         "(a call from the callback waited for the handle)\n");
    std::fflush(stderr);
    std::_Exit(3);
  }
  seeker.join();
  EXPECT_EQ(result.get(), 1);
  EXPECT_GE(r.count, 1);
  EXPECT_EQ(r.peeked, 0);
  EXPECT_EQ(r.sought, 0);
  EXPECT_EQ(r.closed, 0);
  EXPECT_EQ(next_object(h), b);
  EXPECT_EQ(BLCloseHandle(h), 1);
}
