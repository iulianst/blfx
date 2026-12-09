// The differential test: blfx's C interface against the licensed library
// named by BLFX_ORACLE_LIBRARY (local only; off by default and refused in
// CI; never installed or released). Each check does the same calls on both
// libraries and compares what they give. Every file goes to a directory of
// its own under the system's temporary directory, removed at the end.
//
// Inputs: every object handed to the other library's read calls comes from
// oracle_files() (tests/support/oracle_inputs.hpp), whose objects the
// default build checks against blfx's object check
// (tests/unit/oracle_inputs_test.cpp): an object that fails it is one the
// other library reads past (docs/format-notes.md §18). Its BLFreeObject is
// called only after a read whose size covered every pointer member: a
// smaller read leaves partial pointers there, so those blocks are left to
// the process's end.
//
// The documented differences are asserted as differences, not compared
// (docs/format-notes.md §3, §16, §18): an object shorter than 32 bytes has
// no timestamp in blfx, where the other library peeks a value left over on
// the handle (only its return value is looked at) and its seek can stop on
// such an object, so a seek's landing is compared only where no such object
// precedes, in file order, the object blfx lands on; a skip without a peek
// is not compared; a pointer member a read's size cuts is excluded; the
// alignment gaps of a structure holding pointers are not compared, at any
// size; the header time of a file closed with no object is not compared,
// and a short last object is handed to the other writer inside a zeroed
// 32-byte buffer, since it reads 32 bytes there whatever the size.
//
// What differs between the other library's versions is chosen by the
// version it writes at file header 0x08, learned once from a file of one
// object written through it; a version the test has no expectations for
// fails every test that depends on them (oracle_inputs.hpp,
// library_expectations): the width of type 118's text in its files and in
// memory, set apart from blfx's, so the two reads' size fields are each
// checked against their own value and the texts compared unit by unit; the
// bytes past a short object read after a timestamp peek; and the object
// types it knows. No header time case whose exact offset reaches 2^63 ns is
// compared (the versions' Windows libraries can disagree there).
#include "oracle_inputs.hpp"
#include "oracle_library.hpp"

#include "blf_builder.hpp"
#include "failing_sink.hpp"
#include "seek_file.hpp"

#include <blfx/binlog_compat.h>
#include <blfx/file_info.hpp>
#include <blfx/io.hpp>
#include <blfx/metadata.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <cwchar>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace oracle = blfx::test::oracle;
using oracle::api;
using oracle::file_entry;
using oracle::file_kind;
using oracle::object_entry;

constexpr std::uint32_t read_mode = 0x80000000u;   // GENERIC_READ
constexpr std::uint32_t write_mode = 0x40000000u;  // GENERIC_WRITE
constexpr std::uint64_t canary = 0xDEADBEEFDEADBEEFull;
constexpr std::size_t guard = 64;
constexpr unsigned char fill = 0xCC;

#if defined(_WIN32)
constexpr bool compare_on_windows = true;
#else
constexpr bool compare_on_windows = false;
#endif
constexpr bool linux_library = !compare_on_windows;
static_assert(sizeof(void*) == 8, "the differential test runs on 64-bit targets");

// ---------------------------------------------------------------------------
// The run's directory and files.

const fs::path* created_dir = nullptr;

const fs::path& run_dir() {
  static const fs::path dir = [] {
    std::random_device rd;
    const fs::path p = fs::temp_directory_path() /
                       ("blfx_oracle_" + std::to_string(rd()) + "_" + std::to_string(rd()));
    fs::create_directories(p);
    return p;
  }();
  created_dir = &dir;
  return dir;
}

// A file name in the run's directory, as the narrow name both libraries
// take (the temporary directory's path is ASCII on the test machines).
std::string path_of(const std::string& name) {
  const std::string s = (run_dir() / name).string();
  for (const char c : s) {
    if (static_cast<unsigned char>(c) >= 0x80) {
      throw std::runtime_error("the temporary path is not ASCII: " + s);
    }
  }
  return s;
}

void write_bytes(const std::string& path, const std::vector<std::byte>& bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  if (!out) {
    throw std::runtime_error("cannot write " + path);
  }
}

std::vector<unsigned char> read_bytes(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  return std::vector<unsigned char>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// ---------------------------------------------------------------------------
// The two libraries.

const api& own() {
  static const api a = oracle::blfx_api();
  return a;
}

// The other library's functions, or null after a failure naming why (the
// library could not be loaded, or the guard found blfx's own functions).
const api* reference() {
  std::string problem;
  const oracle::loaded_library* lib = oracle::loaded_library::get(problem);
  if (lib == nullptr) {
    ADD_FAILURE() << "the licensed library is not available: " << problem;
    return nullptr;
  }
  return &lib->functions();
}

#define BLFX_REQUIRE_REFERENCE(name) \
  const api* name##_ptr = reference(); \
  if (name##_ptr == nullptr) {         \
    return;                            \
  }                                    \
  const api& name = *name##_ptr

// A handle of one library, closed when the object goes.
class handle {
public:
  handle(const api& a, const std::string& path, std::uint32_t mode) : a_(a), h_(a.create_file(path.c_str(), mode)) {}
  handle(const handle&) = delete;
  handle& operator=(const handle&) = delete;
  ~handle() {
    if (open()) {
      a_.close_handle(h_);
    }
  }
  bool open() const noexcept { return h_ != BLINVALID_HANDLE_VALUE && h_ != nullptr; }
  BLHANDLE get() const noexcept { return h_; }
  int close() {
    const int r = a_.close_handle(h_);
    h_ = BLINVALID_HANDLE_VALUE;
    return r;
  }

private:
  const api& a_;
  BLHANDLE h_;
};

// ---------------------------------------------------------------------------
// Objects in memory, as a caller hands them to BLWriteObject.

// The memory forms are made by oracle::to_memory (oracle_inputs.hpp), which
// the default build checks; this gives the structure as the write call
// takes it.
VBLObjectHeaderBase* object_of(oracle::memory_form& m) {
  return reinterpret_cast<VBLObjectHeaderBase*>(m.storage.data());
}

// ---------------------------------------------------------------------------
// Reading through one library.

struct read_result {
  int peeked = 0;
  VBLObjectHeaderBase base{};
  int returned = -1;
  std::vector<unsigned char> buffer;  // size + guard bytes, 0xCC before the read
};

// Whether a peeked header is the entry's: its 16 bytes as the entry holds
// them (signature, header size and version, size, type).
bool names_entry(const VBLObjectHeaderBase& base, const object_entry& e) {
  static_assert(sizeof base == 16, "the base header's 16 bytes");
  return e.bytes.size() >= 16 && std::memcmp(&base, e.bytes.data(), 16) == 0;
}

// Reads the object announced on `h`, whose peeked header is `base`, as the
// entry `e`, with a buffer of `size` bytes. When the header is not the
// entry's, the failure is recorded and nothing is read: an object that is
// not one of the list's (a wrong size field, a stream out of step) is
// never handed to a read call (docs/format-notes.md §5, §18). Nothing is
// freed here: see release().
read_result read_announced(const api& a, BLHANDLE h, const VBLObjectHeaderBase& base, const object_entry& e,
                           std::size_t size) {
  read_result r;
  r.peeked = 1;
  r.base = base;
  if (!names_entry(base, e)) {
    ADD_FAILURE() << "the peeked header is not the one of the object expected next (" << e.name
                  << "): not read";
    return r;
  }
  r.buffer.assign(size + guard, fill);
  std::memcpy(r.buffer.data(), &r.base, sizeof r.base);
  r.returned = a.read_object_secure(h, reinterpret_cast<VBLObjectHeaderBase*>(r.buffer.data()), size);
  return r;
}

// Peeks the next object of `h` and reads it, the entry it must be, with a
// buffer of `size` bytes (see read_announced).
read_result read_entry(const api& a, BLHANDLE h, const object_entry& e, std::size_t size) {
  VBLObjectHeaderBase base;
  std::memset(&base, fill, sizeof base);
  const int peeked = a.peek_object(h, &base);
  if (peeked != 1) {
    read_result r;
    r.peeked = peeked;
    r.base = base;
    return r;
  }
  return read_announced(a, h, base, e, size);
}

// Frees what a read of `e` with `size` bytes handed out, when the size
// covered every pointer member; a smaller read is left alone (in the other
// library its pointer members hold partial pointers), its blocks to the
// handle's close (blfx) or the process's end.
void release(const api& a, BLHANDLE h, const object_entry& e, std::size_t size, read_result& r) {
  if (r.returned != 1 || e.pointers.empty()) {
    return;
  }
  for (const auto& p : e.pointers) {
    if (p.slot + 8 > size) {
      return;
    }
  }
  EXPECT_EQ(a.free_object(h, reinterpret_cast<VBLObjectHeaderBase*>(r.buffer.data())), 1) << e.name;
}

std::uint64_t le_at(const unsigned char* p, std::size_t width) {
  std::uint64_t v = 0;
  for (std::size_t i = 0; i < width; ++i) {
    v |= std::uint64_t{p[i]} << (8 * i);
  }
  return v;
}

// ---------------------------------------------------------------------------
// The other library's version.

struct learned_expectations {
  std::optional<oracle::library_expectations> expectations;
  std::string problem;
};

learned_expectations learn_expectations(const api& ref) {
  learned_expectations out;
  const std::string path = path_of("version_probe.blf");
  {
    handle h(ref, path, write_mode);
    if (!h.open()) {
      out.problem = "the other library cannot create the version probe file";
      return out;
    }
    object_entry one;
    one.bytes = blfx::test::timed_object(2, 1000000, 1, 56);
    oracle::memory_form m = oracle::to_memory(one, 2);  // no pointer member: the width is not used
    if (ref.write_object(h.get(), object_of(m)) != 1) {
      out.problem = "the other library cannot write the version probe's object";
      return out;
    }
    if (h.close() != 1) {
      out.problem = "the other library cannot close the version probe file";
      return out;
    }
  }
  const auto bytes = read_bytes(path);
  if (bytes.size() < 0x0C) {
    out.problem = "the version probe file is shorter than its header's version field";
    return out;
  }
  const auto version = static_cast<std::uint32_t>(le_at(bytes.data() + 0x08, 4));
  out.expectations = oracle::expectations_for(version, linux_library);
  if (!out.expectations) {
    out.problem = "the other library writes version " + std::to_string(version) +
                  " at header 0x08, for which the test has no expectations";
  } else if (out.expectations->blfx_width != static_cast<int>(sizeof(wchar_t))) {
    out.expectations.reset();
    out.problem = "the expectations' width for blfx is not this platform's wchar_t";
  }
  return out;
}

// The expectations for the other library, learned once; null after a
// failure naming why, recorded in every test that asks.
const oracle::library_expectations* expectations(const api& ref) {
  static const learned_expectations learned = learn_expectations(ref);
  if (!learned.expectations) {
    ADD_FAILURE() << learned.problem;
    return nullptr;
  }
  return &*learned.expectations;
}

#define BLFX_REQUIRE_EXPECTATIONS(name, ref)                            \
  const oracle::library_expectations* name##_ptr = expectations(ref); \
  if (name##_ptr == nullptr) {                                        \
    return;                                                           \
  }                                                                   \
  const oracle::library_expectations& name = *name##_ptr

// Whether the entry's structure holds wide text (type 118): its pointer
// members' units are blfx's wchar_t, not bytes.
bool holds_wide_text(const object_entry& e) {
  for (const auto& p : e.pointers) {
    if (p.unit != 1) {
      return true;
    }
  }
  return false;
}

// The first difference between two reads of `e` with `size` bytes: the
// bytes outside the pointer members and the structure's alignment gaps
// (the other library can leave any value in a gap at a cut size,
// format-notes §18), then each pointer member the size holds whole by the
// units it points to (its length member's count, compared unit by unit at
// each side's width); a pointer member the size cuts is excluded. For wide
// text the size fields are not compared with each other but each with its
// side's expected value, since the two widths can differ. Empty when they
// agree.
std::string difference(const object_entry& e, std::size_t size, const oracle::library_expectations& x,
                       const read_result& mine, const read_result& theirs) {
  if (mine.peeked != theirs.peeked) {
    return "peek returned " + std::to_string(mine.peeked) + " in blfx, " + std::to_string(theirs.peeked);
  }
  if (mine.peeked != 1) {
    return {};  // neither has an object here: the caller says so
  }
  if (mine.returned != theirs.returned) {
    return "read returned " + std::to_string(mine.returned) + " in blfx, " + std::to_string(theirs.returned);
  }
  if (std::memcmp(&mine.base, &theirs.base, sizeof mine.base) != 0) {
    return "the peeked headers differ";
  }
  const unsigned char* a = mine.buffer.data();
  const unsigned char* b = theirs.buffer.data();
  for (std::size_t i = size; i < size + guard; ++i) {
    if (a[i] != fill || b[i] != fill) {
      return "a byte past the buffer's size was written (" + std::string(a[i] != fill ? "blfx" : "the other library") +
             ")";
    }
  }
  if (mine.returned != 1) {
    return {};
  }
  const bool wide = holds_wide_text(e);
  if (wide && size >= 12) {
    const std::uint64_t fa = le_at(a + 8, 4);
    const std::uint64_t fb = le_at(b + 8, 4);
    if (fa != x.blfx_type118_size) {
      return "blfx's size field is " + std::to_string(fa) + ", not " + std::to_string(x.blfx_type118_size);
    }
    if (fb != x.library_type118_size) {
      return "the other library's size field is " + std::to_string(fb) + ", not " +
             std::to_string(x.library_type118_size);
    }
  }
  for (std::size_t i = 0; i < size; ++i) {
    bool skipped = wide && i >= 8 && i < 12;
    for (const auto& p : e.pointers) {
      skipped = skipped || (i >= p.slot && i < p.slot + 8);
    }
    for (const auto& g : e.gaps) {
      skipped = skipped || (i >= g.at && i < g.at + g.count);
    }
    if (!skipped && a[i] != b[i]) {
      return "byte " + std::to_string(i) + " differs";
    }
  }
  for (const auto& p : e.pointers) {
    if (p.slot + 8 > size || p.length_at + p.length_width > size) {
      continue;
    }
    const unsigned char* pa = nullptr;
    const unsigned char* pb = nullptr;
    std::memcpy(&pa, a + p.slot, sizeof pa);
    std::memcpy(&pb, b + p.slot, sizeof pb);
    const std::uint64_t units = le_at(a + p.length_at, p.length_width);
    if (units == 0) {
      continue;  // an empty part: what its pointer holds is not looked at
    }
    if (pa == nullptr || pb == nullptr) {
      return "the pointer at " + std::to_string(p.slot) + " is null in one read";
    }
    const int width_a = p.unit == 1 ? 1 : x.blfx_width;
    const int width_b = p.unit == 1 ? 1 : x.library_width;
    if (!oracle::same_units(pa, width_a, pb, width_b, static_cast<std::size_t>(units))) {
      return "the part behind the pointer at " + std::to_string(p.slot) + " differs";
    }
  }
  return {};
}

// Both libraries read the file at `path` (each its own copy), which holds
// `objects` in order, each with a buffer of `size(entry)` bytes; every read
// is compared, and the statistics before and after; then neither has
// another object. Each object goes to the other library only after blfx
// read it, as the entry, at that size (every size here is at least 16
// bytes, at which blfx reads every listed object: format-notes §18).
template <class Size>
void compare_reads(const api& ref, const oracle::library_expectations& x, const std::string& path,
                   const std::vector<object_entry>& objects, Size size) {
  // Each library opens its own copy, so neither's sharing mode can keep the
  // other out.
  const std::string copy = path + ".copy";
  fs::copy_file(path, copy, fs::copy_options::overwrite_existing);
  handle mine(own(), path, read_mode);
  handle theirs(ref, copy, read_mode);
  ASSERT_TRUE(mine.open());
  ASSERT_TRUE(theirs.open());
  const auto statistics = [&](const char* when) {
    VBLFileStatisticsEx sa;
    VBLFileStatisticsEx sb;
    std::memset(&sa, 0, sizeof sa);
    std::memset(&sb, 0, sizeof sb);
    sa.mStatisticsSize = sb.mStatisticsSize = static_cast<uint32_t>(sizeof sa);
    EXPECT_EQ(own().get_file_statistics_ex(mine.get(), &sa), ref.get_file_statistics_ex(theirs.get(), &sb)) << when;
    EXPECT_EQ(std::memcmp(&sa, &sb, sizeof sa), 0) << "statistics " << when;
    VBLFileStatistics ta;
    VBLFileStatistics tb;
    std::memset(&ta, 0, sizeof ta);
    std::memset(&tb, 0, sizeof tb);
    ta.mStatisticsSize = tb.mStatisticsSize = static_cast<uint32_t>(sizeof ta);
    EXPECT_EQ(own().get_file_statistics(mine.get(), &ta), ref.get_file_statistics(theirs.get(), &tb)) << when;
    EXPECT_EQ(std::memcmp(&ta, &tb, sizeof ta), 0) << "short statistics " << when;
  };
  statistics("after opening");
  for (const auto& e : objects) {
    SCOPED_TRACE(e.name);
    const std::size_t n = size(e);
    read_result a = read_entry(own(), mine.get(), e, n);
    ASSERT_EQ(a.peeked, 1) << "blfx found no object";
    ASSERT_EQ(a.returned, 1) << "blfx did not read the object (buffer of " << n
                             << " bytes): the other library is not given it";
    read_result b = read_entry(ref, theirs.get(), e, n);
    const std::string diff = difference(e, n, x, a, b);
    release(own(), mine.get(), e, n, a);
    release(ref, theirs.get(), e, n, b);
    ASSERT_EQ(b.peeked, 1) << "the other library found no object";
    if (n >= e.memory_size) {
      EXPECT_EQ(b.returned, 1) << "the other library did not read the object at its structure's size";
    }
    ASSERT_TRUE(diff.empty()) << diff << " (buffer of " << n << " bytes)";
  }
  VBLObjectHeaderBase end;
  EXPECT_EQ(own().peek_object(mine.get(), &end), 0);
  EXPECT_EQ(ref.peek_object(theirs.get(), &end), 0);
  statistics("after reading");
}

// ---------------------------------------------------------------------------
// Writing.

const file_entry& file_named(const std::vector<file_entry>& files, const char* name) {
  for (const auto& f : files) {
    if (f.name == name) {
      return f;
    }
  }
  throw std::logic_error(std::string("no input file ") + name);
}

struct write_pattern {
  int level;
  unsigned flush_every;  // 0: never
  unsigned flush_flags;  // 1 container, 2 file, 3 both
};

const write_pattern patterns[] = {{0, 0, 0}, {1, 0, 0}, {6, 0, 0}, {9, 0, 0}, {6, 1, 1}, {0, 7, 3}, {9, 5, 2}};

std::string pattern_name(const write_pattern& p) {
  return "level" + std::to_string(p.level) + "_flush" + std::to_string(p.flush_every) + "_" +
         std::to_string(p.flush_flags);
}

// blfx's C++ writer writes the objects as they are.
void blfx_writes(const std::string& path, const std::vector<object_entry>& objects, const write_pattern& p) {
  blfx::writer_options options;
  options.compression_level = p.level;
  auto made = blfx::writer::create(fs::path(path), options);
  ASSERT_TRUE(made.has_value());
  blfx::writer w = std::move(made).value();
  unsigned count = 0;
  for (const auto& o : objects) {
    auto view = blfx::object_view::from_bytes(o.bytes);
    ASSERT_TRUE(view.has_value()) << o.name;
    ASSERT_TRUE(w.write(view.value()).has_value()) << o.name;
    if (p.flush_every != 0 && ++count % p.flush_every == 0) {
      ASSERT_TRUE(w.flush(static_cast<blfx::flush_mode>(p.flush_flags)).has_value());
    }
  }
  ASSERT_TRUE(w.close().has_value());
}

// A library writes the objects through its C interface, each in memory form,
// wide text at `wide_width` bytes per unit.
void c_writes(const api& a, int wide_width, const std::string& path, const std::vector<object_entry>& objects,
              const write_pattern& p) {
  handle h(a, path, write_mode);
  ASSERT_TRUE(h.open());
  ASSERT_EQ(a.set_write_options(h.get(), static_cast<uint32_t>(p.level), 0), 1);
  unsigned count = 0;
  for (const auto& o : objects) {
    oracle::memory_form m = oracle::to_memory(o, wide_width);
    ASSERT_EQ(a.write_object(h.get(), object_of(m)), 1) << o.name;
    if (p.flush_every != 0 && ++count % p.flush_every == 0) {
      ASSERT_EQ(a.flush_file_buffers(h.get(), p.flush_flags), 1);
    }
  }
  ASSERT_EQ(h.close(), 1);
}

std::size_t at_memory_size(const object_entry& e) { return e.memory_size; }

// ---------------------------------------------------------------------------
// Timestamp peeks and seeks.

struct timestamp_peek {
  int first = -1;
  int second = -1;
  std::uint64_t first_out = 0;
  std::uint64_t second_out = 0;
};

// The objects one library gives next on a handle, each read with its
// structure's size, until a peek finds none. A read that fails, or a peek
// naming another object than the entry expected, is recorded as a failure
// and ends the run, with `failed` set: two runs that both failed never
// compare equal as a pass.
struct run_of_reads {
  std::vector<std::vector<unsigned char>> objects;
  bool failed = false;
};

// The run on `h` of the entries from `from` on.
run_of_reads rest_of(const api& a, BLHANDLE h, const std::vector<object_entry>& objects, std::size_t from) {
  run_of_reads out;
  for (std::size_t i = from; i < objects.size(); ++i) {
    read_result r = read_entry(a, h, objects[i], objects[i].memory_size);
    if (r.peeked != 1) {
      break;
    }
    if (r.returned != 1) {
      ADD_FAILURE() << "the read of " << objects[i].name << " failed";
      out.failed = true;
      break;
    }
    out.objects.emplace_back(r.buffer.begin(),
                             r.buffer.begin() + static_cast<std::ptrdiff_t>(objects[i].memory_size));
    release(a, h, objects[i], objects[i].memory_size, r);
  }
  return out;
}

// A seek on a fresh handle on `path` to `target` in one library: its
// result, and the index of the object the next peek names (matched by its
// bytes), none when the peek finds no object; `ok` false when something
// failed (recorded), so that two failed seeks never compare equal.
struct seek_outcome {
  int returned = -1;
  std::optional<std::size_t> landed;
  bool ok = false;
};

seek_outcome seek_once(const api& a, const std::string& path, const std::vector<object_entry>& objects,
                       std::uint64_t target) {
  seek_outcome o;
  handle h(a, path, read_mode);
  if (!h.open()) {
    ADD_FAILURE() << "cannot open " << path;
    return o;
  }
  o.returned = a.seek_time(h.get(), target, nullptr, nullptr, 0);
  VBLObjectHeaderBase base;
  std::memset(&base, fill, sizeof base);
  if (a.peek_object(h.get(), &base) != 1) {
    o.ok = true;  // past the last object
    return o;
  }
  // The landing object is read as a list entry: the first entry whose 16
  // header bytes are the peeked ones (read_announced), at its own size.
  // The seek files hold only objects whose structure has no pointer
  // member, read as they are stored (format-notes §18), so the entries
  // that share a header differ only in bytes the read copies, compared
  // below.
  const object_entry* named = nullptr;
  for (const auto& e : objects) {
    if (names_entry(base, e)) {
      named = &e;
      break;
    }
  }
  if (named == nullptr) {
    ADD_FAILURE() << "the peeked header is none of the file's objects': not read";
    return o;
  }
  if (!named->pointers.empty()) {
    ADD_FAILURE() << "a seek file holds an object with pointer members: " << named->name;
    return o;
  }
  const std::size_t size = named->bytes.size();
  const read_result r = read_announced(a, h.get(), base, *named, size);
  if (r.returned != 1) {
    ADD_FAILURE() << "the landing object does not read";
    return o;
  }
  for (std::size_t i = 0; i < objects.size(); ++i) {
    const auto& e = objects[i];
    if (e.bytes.size() == size && std::memcmp(e.bytes.data(), r.buffer.data(), size) == 0) {
      o.landed = i;
      break;
    }
  }
  EXPECT_TRUE(o.landed.has_value()) << "the landing object is none of the file's";
  o.ok = o.landed.has_value();
  return o;
}

bool short_object_before(const std::vector<object_entry>& objects, std::optional<std::size_t> landed) {
  const std::size_t end = landed ? *landed : objects.size();
  for (std::size_t i = 0; i < end; ++i) {
    if (objects[i].bytes.size() < 32) {
      return true;
    }
  }
  return false;
}

// The file the hand assembler makes of `objects`: one stored container.
std::vector<std::byte> assembled(const std::vector<object_entry>& objects) {
  std::vector<std::byte> stream;
  for (const auto& o : objects) {
    blfx::test::append(stream, o.bytes, o.pad);
  }
  blfx::test::blf_builder b;
  b.container(stream);
  return b.bytes();
}

// ---------------------------------------------------------------------------
// Seek progress.

struct progress {
  int calls = 0;
  int cancel_at = 0;  // cancel on this call (1 = the first); 0 never
};

int BLFX_CALLBACK_CALL on_progress(void* argument, float) {
  auto* p = static_cast<progress*>(argument);
  ++p->calls;
  return p->cancel_at != 0 && p->calls >= p->cancel_at ? 1 : 0;
}

// After a peek of the first object (left pending), a seek to `target` with
// the callback (or none); the seek's result and the object the next peek
// and read give (`failed` set when something failed, recorded).
std::pair<int, run_of_reads> seek_with_pending_peek(const api& a, const std::string& path,
                                                    const std::vector<object_entry>& objects, std::uint64_t target,
                                                    bool callback, int cancel_at) {
  run_of_reads failed;
  failed.failed = true;
  handle h(a, path, read_mode);
  if (!h.open()) {
    ADD_FAILURE() << "cannot open " << path;
    return {-1, failed};
  }
  VBLObjectHeaderBase base;
  std::memset(&base, fill, sizeof base);
  if (a.peek_object(h.get(), &base) != 1) {
    ADD_FAILURE() << "the first object is not announced";
    return {-1, failed};
  }
  progress p;
  p.cancel_at = cancel_at;
  const int r = a.seek_time(h.get(), target, callback ? &p : nullptr, callback ? &on_progress : nullptr, 0);
  // The next object, whichever it is: read as the first entry (every
  // object of the series is a 56-byte CAN message, all with the same 16
  // header bytes, so the header check holds for any of them).
  return {r, rest_of(a, h.get(), {objects.front()}, 0)};
}

}  // namespace

// ---------------------------------------------------------------------------

// Checked first: every function resolves in the loaded file and none is
// blfx's own (otherwise every comparison below would be with blfx itself).
TEST(Oracle, ResolvesOutsideBlfx) {
  BLFX_REQUIRE_REFERENCE(ref);
  // loaded_library::get() refuses a library that fails the guard; these
  // two spot checks say so again in this test's own words.
  const api mine = oracle::blfx_api();
  EXPECT_TRUE(ref.create_file != mine.create_file);
  EXPECT_TRUE(ref.read_object_secure != mine.read_object_secure);
}

// The other library reads every file blfx writes, at every level and flush
// pattern, as blfx does: every object at its structure's size, and at
// smaller and larger sizes for the stored file.
TEST(Oracle, ReferenceReadsBlfxFiles) {
  BLFX_REQUIRE_REFERENCE(ref);
  BLFX_REQUIRE_EXPECTATIONS(x, ref);
  const auto files = oracle::oracle_files();
  const auto objects = oracle::written_objects(files, x);
  for (const auto& p : patterns) {
    SCOPED_TRACE(pattern_name(p));
    const std::string path = path_of("blfx_" + pattern_name(p) + ".blf");
    ASSERT_NO_FATAL_FAILURE(blfx_writes(path, objects, p));
    compare_reads(ref, x, path, objects, at_memory_size);
  }
  const std::string path = path_of("blfx_sizes.blf");
  ASSERT_NO_FATAL_FAILURE(blfx_writes(path, objects, patterns[0]));
  for (const std::size_t delta : {std::size_t{0}, std::size_t{64}}) {
    compare_reads(ref, x, path, objects, [delta](const object_entry& e) { return e.memory_size + delta; });
  }
  // Smaller: up to the last pointer member (excluded whole), into it (cut),
  // the header alone, 32 bytes, and one byte less than the structure.
  compare_reads(ref, x, path, objects, [](const object_entry& e) {
    return e.pointers.empty() ? e.memory_size - 1 : e.pointers.back().slot;
  });
  compare_reads(ref, x, path, objects, [](const object_entry& e) {
    return e.pointers.empty() ? e.memory_size - 1 : e.pointers.back().slot + 4;
  });
  compare_reads(ref, x, path, objects, [](const object_entry&) { return std::size_t{16}; });
  compare_reads(ref, x, path, objects, [](const object_entry&) { return std::size_t{32}; });
}

// blfx reads every file the other library writes as that library does.
TEST(Oracle, BlfxReadsReferenceFiles) {
  BLFX_REQUIRE_REFERENCE(ref);
  BLFX_REQUIRE_EXPECTATIONS(x, ref);
  const auto files = oracle::oracle_files();
  const auto objects = oracle::written_objects(files, x);
  for (const auto& p : patterns) {
    SCOPED_TRACE(pattern_name(p));
    const std::string path = path_of("ref_" + pattern_name(p) + ".blf");
    ASSERT_NO_FATAL_FAILURE(c_writes(ref, x.library_width, path, objects, p));
    compare_reads(ref, x, path, objects, at_memory_size);
  }
}

// Header 0x38 (docs/format-notes.md §3): the same calls on both writers,
// compared on the platform's library where the case says so; a file closed
// with no object is checked on blfx's side alone, and a case with an
// object compared with neither library is not run.
TEST(Oracle, HeaderLastObjectTime) {
  BLFX_REQUIRE_REFERENCE(ref);
  BLFX_REQUIRE_EXPECTATIONS(x, ref);
  for (const auto& c : oracle::header_time_cases()) {
    if (c.has_object && !c.compare_windows && !c.compare_linux) {
      continue;
    }
    SCOPED_TRACE(c.name);
    std::vector<std::vector<unsigned char>> header;
    for (const api* a : {&own(), &ref}) {
      const std::string path = path_of(std::string(a == &ref ? "ref" : "blfx") + "_time_" + c.name + ".blf");
      {
        handle h(*a, path, write_mode);
        ASSERT_TRUE(h.open());
        SYSTEMTIME start;
        static_assert(sizeof start == 16 && sizeof c.start == 16, "the 16 bytes of a start time");
        std::memcpy(&start, &c.start, sizeof start);
        ASSERT_EQ(a->set_measurement_start_time(h.get(), &start), 1);
        if (c.has_object) {
          object_entry first;
          first.bytes = blfx::test::timed_object(2, 1000000, 1, 56);
          oracle::memory_form f = oracle::to_memory(first, x.library_width);
          ASSERT_EQ(a->write_object(h.get(), object_of(f)), 1);
          blfx::test::object_options o;
          o.header_version = c.header_version;
          o.flags = c.flags;
          o.timestamp = c.raw;
          object_entry last;
          last.bytes = blfx::test::make_object(86, c.last_size, 2, o);
          // Zeros past a short object, up to 32 bytes.
          oracle::memory_form l = oracle::to_memory(last, x.library_width);
          ASSERT_EQ(a->write_object(h.get(), object_of(l)), 1);
        }
        ASSERT_EQ(h.close(), 1);
      }
      const auto bytes = read_bytes(path);
      ASSERT_GE(bytes.size(), 0x48u);
      header.emplace_back(bytes.begin() + 0x38, bytes.begin() + 0x48);
    }
    if (!c.has_object) {
      std::vector<unsigned char> want(16);
      std::memcpy(want.data(), &c.blfx_expected, 16);
      EXPECT_EQ(header[0], want) << "blfx's own value";
      continue;
    }
    if (compare_on_windows ? c.compare_windows : c.compare_linux) {
      EXPECT_EQ(header[0], header[1]);
    }
  }
}

// The timestamp peek and the seek on the case files (docs/format-notes.md
// §16): the same results for objects of 32 bytes or more, the flags-1
// overflow included; for a 16- or 24-byte object blfx fails the peek with
// the output unchanged while the other library returns 1 (its value is not
// looked at). Where the other library leaves the bytes past such an object
// undefined in the read that follows the peek (observed on 16- and 24-byte
// objects), only the object's own bytes are compared, and blfx's are zeros
// there.
TEST(Oracle, TimestampPeekAndSeek) {
  BLFX_REQUIRE_REFERENCE(ref);
  BLFX_REQUIRE_EXPECTATIONS(x, ref);
  for (const auto& f : oracle::oracle_files()) {
    if (f.kind != file_kind::timestamp_case && f.kind != file_kind::wrapping_seek) {
      continue;
    }
    SCOPED_TRACE(f.name);
    const std::string path = path_of(f.name + ".blf");
    write_bytes(path, assembled(f.objects));
    if (f.kind == file_kind::timestamp_case) {
      timestamp_peek peeks[2];
      std::vector<std::vector<unsigned char>> reads[2];
      int side = 0;
      for (const api* a : {&own(), &ref}) {
        handle h(*a, path, read_mode);
        ASSERT_TRUE(h.open());
        // blfx's side runs first: a failure there ends the test before the
        // other library reads anything.
        const run_of_reads first = rest_of(*a, h.get(), {f.objects.front()}, 0);
        ASSERT_FALSE(first.failed);
        ASSERT_EQ(first.objects.size(), 1u) << "the first object";
        reads[side] = first.objects;
        VBLObjectHeaderBase base;
        std::memset(&base, fill, sizeof base);
        ASSERT_EQ(a->peek_object(h.get(), &base), 1);
        timestamp_peek& p = peeks[side];
        std::uint64_t out = canary;
        p.first = a->peek_timestamp(h.get(), &base, &out);
        p.first_out = out;
        out = canary;
        p.second = a->peek_timestamp(h.get(), &base, &out);
        p.second_out = out;
        // The case object is still announced: read it as its entry, with
        // the header the peek gave (read_announced reads nothing when that
        // header is not the entry's), then what follows.
        const object_entry& pending = f.objects[f.case_index];
        const read_result r = read_announced(*a, h.get(), base, pending, pending.memory_size);
        ASSERT_EQ(r.returned, 1) << "the case object's read";
        reads[side].emplace_back(r.buffer.begin(), r.buffer.begin() + static_cast<std::ptrdiff_t>(pending.memory_size));
        const run_of_reads rest = rest_of(*a, h.get(), f.objects, f.case_index + 1);
        ASSERT_FALSE(rest.failed);
        for (const auto& o : rest.objects) {
          reads[side].push_back(o);
        }
        ASSERT_EQ(reads[side].size(), f.objects.size()) << "objects read";
        ++side;
      }
      const object_entry& c = f.objects[f.case_index];
      const std::size_t compared = oracle::bytes_compared_after_peek(x, c);
      if (compared < c.memory_size) {
        const auto& own_read = reads[0][f.case_index];
        for (std::size_t i = compared; i < own_read.size(); ++i) {
          EXPECT_EQ(own_read[i], 0u) << "blfx's byte " << i << " past the object";
        }
        for (auto& r : reads) {
          r[f.case_index].resize(compared);
        }
      }
      EXPECT_EQ(reads[0], reads[1]) << "the objects read";
      if (c.bytes.size() >= 32) {
        EXPECT_EQ(peeks[0].first, peeks[1].first);
        EXPECT_EQ(peeks[0].second, peeks[1].second);
        EXPECT_EQ(peeks[0].first_out, peeks[1].first_out);
        EXPECT_EQ(peeks[0].second_out, peeks[1].second_out);
      } else {
        EXPECT_EQ(peeks[0].first, 0);
        EXPECT_EQ(peeks[0].second, 0);
        EXPECT_EQ(peeks[0].first_out, canary);
        EXPECT_EQ(peeks[0].second_out, canary);
        EXPECT_EQ(peeks[1].first, 1);
        EXPECT_EQ(peeks[1].second, 1);
      }
    }
    for (const std::uint64_t target : oracle::seek_targets(f)) {
      SCOPED_TRACE(target);
      const seek_outcome mine = seek_once(own(), path, f.objects, target);
      if (!mine.ok) {
        continue;  // recorded; the other library is not given this seek
      }
      if (short_object_before(f.objects, mine.landed)) {
        continue;  // the other library may stop on the short object
      }
      const seek_outcome theirs = seek_once(ref, path, f.objects, target);
      EXPECT_TRUE(theirs.ok);
      EXPECT_EQ(mine.returned, theirs.returned);
      EXPECT_EQ(mine.landed, theirs.landed);
    }
  }
}

// BLSetMeasurementStartTime2 (docs/format-notes.md §2, §3): the same calls
// through both libraries, then the headers compared: 0x24..0x37 (the
// application build, the time zone flags and offset, the start) and 0x58 on
// both platforms; 0x38..0x47 and 0x5C with the Windows library, and with
// the Linux library where the case says so. 0x08 (the version field) is
// not compared. Only for a library writing 5090200 (the other version has
// no such function: skipped, naming it); the functions of the second phase
// are resolved and guarded first.
TEST(Oracle, HeaderStartTime2) {
  BLFX_REQUIRE_REFERENCE(ref_base);
  BLFX_REQUIRE_EXPECTATIONS(x, ref_base);
  if (!x.has_start_time_2) {
    GTEST_SKIP() << "the other library writes version 5050600 at header 0x08, which has no "
                    "BLSetMeasurementStartTime2";
  }
  std::string problem;
  const oracle::loaded_library* lib = oracle::loaded_library::get(problem);
  ASSERT_NE(lib, nullptr) << problem;
  const api* ref_ptr = lib->functions_59(problem);
  ASSERT_NE(ref_ptr, nullptr) << problem;
  const api& ref = *ref_ptr;
  for (const auto& c : oracle::start_time_2_cases()) {
    SCOPED_TRACE(c.name);
    std::vector<std::vector<unsigned char>> header;
    for (const api* a : {&own(), &ref}) {
      const std::string path = path_of(std::string(a == &ref ? "ref" : "blfx") + "_st2_" + c.name + ".blf");
      {
        handle h(*a, path, write_mode);
        ASSERT_TRUE(h.open());
        SYSTEMTIME start;
        static_assert(sizeof start == 16 && sizeof c.start == 16, "the 16 bytes of a start time");
        std::memcpy(&start, &c.start, sizeof start);
        ASSERT_EQ(a->set_measurement_start_time_2(h.get(), &start, c.ns, c.valid, c.offset, c.dst), 1);
        if (c.old_setter_after) {
          ASSERT_EQ(a->set_measurement_start_time(h.get(), &start), 1);
        }
        object_entry last;
        last.bytes = blfx::test::timed_object(c.flags, c.raw, 1, 56);
        oracle::memory_form m = oracle::to_memory(last, x.library_width);
        ASSERT_EQ(a->write_object(h.get(), object_of(m)), 1);
        ASSERT_EQ(h.close(), 1);
      }
      header.push_back(read_bytes(path));
      ASSERT_GE(header.back().size(), 0x60u);
    }
    const auto range = [&header](std::size_t i, std::size_t from, std::size_t to) {
      return std::vector<unsigned char>(header[i].begin() + static_cast<std::ptrdiff_t>(from),
                                        header[i].begin() + static_cast<std::ptrdiff_t>(to));
    };
    EXPECT_EQ(range(0, 0x24, 0x38), range(1, 0x24, 0x38)) << "time zone and start";
    EXPECT_EQ(range(0, 0x58, 0x5C), range(1, 0x58, 0x5C)) << "start nanoseconds";
    if (compare_on_windows || c.compare_linux) {
      EXPECT_EQ(range(0, 0x38, 0x48), range(1, 0x38, 0x48)) << "last object time";
      EXPECT_EQ(range(0, 0x5C, 0x60), range(1, 0x5C, 0x60)) << "last object time nanoseconds";
    }
  }
}

// A seek with a pending peek, with and without a progress callback, a
// cancelled one and one past the last object, on the series written by
// each library: the same result and the same next object.
TEST(Oracle, SeekPendingPeekAndCancel) {
  BLFX_REQUIRE_REFERENCE(ref);
  BLFX_REQUIRE_EXPECTATIONS(x, ref);
  const auto files = oracle::oracle_files();
  const file_entry& series = file_named(files, "series");
  const std::string by_blfx = path_of("series_blfx.blf");
  const std::string by_ref = path_of("series_ref.blf");
  ASSERT_NO_FATAL_FAILURE(blfx_writes(by_blfx, series.objects, {6, 0, 0}));
  ASSERT_NO_FATAL_FAILURE(c_writes(ref, x.library_width, by_ref, series.objects, {6, 0, 0}));
  const auto targets = oracle::seek_targets(series);
  for (const std::string& path : {by_blfx, by_ref}) {
    SCOPED_TRACE(path);
    for (const std::uint64_t target : targets) {
      SCOPED_TRACE(target);
      for (const int mode : {0, 1, 2}) {  // no callback; one returning 0; one cancelling at its first call
        SCOPED_TRACE(mode);
        const auto mine = seek_with_pending_peek(own(), path, series.objects, target, mode != 0, mode == 2 ? 1 : 0);
        if (mine.second.failed) {
          continue;  // recorded; the other library is not given this seek
        }
        const auto theirs = seek_with_pending_peek(ref, path, series.objects, target, mode != 0, mode == 2 ? 1 : 0);
        EXPECT_FALSE(theirs.second.failed);
        EXPECT_EQ(mine.first, theirs.first);
        EXPECT_EQ(mine.second.objects, theirs.second.objects);
      }
    }
  }
}

// The file a writer leaves when its sink fails part-way (the torn container
// cut back, docs/format-notes.md §8): the other library opens and reads it
// without crashing, and gives the objects blfx gives.
TEST(Oracle, ReferenceReadsTruncatedFile) {
  BLFX_REQUIRE_REFERENCE(ref);
  const auto files = oracle::oracle_files();
  const file_entry& series = file_named(files, "series");
  auto state = std::make_shared<blfx::test::sink_state>();
  state->fail_write = 3;  // the header, two containers, then the third fails
  {
    blfx::writer_options options;
    options.compression_level = 0;
    auto made = blfx::writer::create(std::make_unique<blfx::test::failing_sink>(state), options);
    ASSERT_TRUE(made.has_value());
    blfx::writer w = std::move(made).value();
    for (const auto& o : series.objects) {
      auto view = blfx::object_view::from_bytes(o.bytes);
      ASSERT_TRUE(view.has_value());
      if (!w.write(view.value())) {
        break;
      }
    }
    EXPECT_FALSE(w.close().has_value());
  }
  ASSERT_GE(state->writes, 4) << "the failure was never reached";
  const std::string path = path_of("truncated.blf");
  write_bytes(path, state->bytes);
  std::vector<std::vector<unsigned char>> got[2];
  int side = 0;
  for (const api* a : {&own(), &ref}) {
    handle h(*a, path, read_mode);
    ASSERT_TRUE(h.open());
    // blfx's side runs first: a failed read there ends the test before the
    // other library reads anything.
    const run_of_reads run = rest_of(*a, h.get(), series.objects, 0);
    ASSERT_FALSE(run.failed);
    got[side++] = run.objects;
    ASSERT_FALSE(got[0].empty()) << "blfx read no object of the torn file";
  }
  EXPECT_EQ(got[0], got[1]);
}

// The Ex2 create functions' callbacks (docs/format-notes.md §19): the same
// calls through both libraries, each given a recording callback of the
// extended interface, reach neither callback. The calls are those under
// which the other library was seen to call none, all through the narrow
// Ex2 create: a 3000-object write with a flush and the close, a full read,
// a file with a container cut short, a missing file, a missing directory
// and a provider string naming no provider. Each write, the flush, the
// close and each open of an existing file must succeed, and the full read
// must give the 3000 objects written; the failing creates' results are
// compared elsewhere. One extra leg, never observed on the other library,
// reads the full file through the wide Ex2 create, with its own recorder:
// its open failing is reported, not skipped.
TEST(Oracle, Ex2CallbackNeverCalled) {
  BLFX_REQUIRE_REFERENCE(ref);
  struct recorder : IBLCallback2 {
    int messages = 0;
    int events = 0;
    void OutputMessage(BLMessageType, BLMessageLevel, const char*) override { ++messages; }
    void SignalEvent(BLHANDLE, BLEvent) override { ++events; }
  };
  // The 56-byte objects a read handle gives, peeked and read, until a peek
  // fails; an object of another size or a failed read is reported and ends
  // the count.
  const auto read_count = [](const api& a, BLHANDLE r) {
    int n = 0;
    for (; n < 4000; ++n) {
      VBLObjectHeaderBase base;
      std::memset(&base, 0, sizeof base);
      if (a.peek_object(r, &base) != 1) {
        break;
      }
      if (base.mObjectSize != 56) {
        ADD_FAILURE() << "object " << n << " has size " << base.mObjectSize;
        break;
      }
      std::vector<std::uint64_t> buffer(16);
      std::memcpy(buffer.data(), &base, sizeof base);
      if (a.read_object_secure(r, reinterpret_cast<VBLObjectHeaderBase*>(buffer.data()), 128) != 1) {
        ADD_FAILURE() << "the read of object " << n << " failed";
        break;
      }
    }
    return n;
  };
  std::vector<std::vector<std::byte>> objects;
  for (std::uint64_t i = 1; i <= 3000; ++i) {
    objects.push_back(blfx::test::timed_object(2, i * 1000000, 1, 56));
  }
  auto cut = blfx::test::one_container_file(std::vector<std::vector<std::byte>>(objects.begin(), objects.begin() + 20));
  cut.resize(cut.size() - 100);
  const std::string cut_path = path_of("ex2_cut.blf");
  write_bytes(cut_path, cut);
  recorder recorded[2];
  recorder wide_recorded[2];
  int side = 0;
  for (const api* a : {&own(), &ref}) {
    SCOPED_TRACE(side == 0 ? "blfx" : "reference");
    recorder& callback = recorded[side];
    recorder& wide_callback = wide_recorded[side];
    const std::string name = std::string(side++ == 0 ? "blfx" : "ref") + "_ex2.blf";
    const std::string path = path_of(name);
    BLHANDLE w = a->create_file_ex2(path.c_str(), write_mode, nullptr, nullptr, &callback);
    ASSERT_TRUE(w != BLINVALID_HANDLE_VALUE && w != nullptr);
    for (std::size_t i = 0; i < objects.size(); ++i) {
      std::vector<std::uint64_t> storage((objects[i].size() + 7) / 8);
      std::memcpy(storage.data(), objects[i].data(), objects[i].size());
      ASSERT_EQ(a->write_object(w, reinterpret_cast<VBLObjectHeaderBase*>(storage.data())), 1) << i;
      if (i == objects.size() / 2) {
        ASSERT_EQ(a->flush_file_buffers(w, BL_FLUSH_STREAM | BL_FLUSH_FILE), 1);
      }
    }
    ASSERT_EQ(a->close_handle(w), 1);
    // The full read and the cut file, through the narrow create (observed).
    BLHANDLE r = a->create_file_ex2(path.c_str(), read_mode, nullptr, nullptr, &callback);
    ASSERT_TRUE(r != BLINVALID_HANDLE_VALUE && r != nullptr);
    EXPECT_EQ(read_count(*a, r), 3000);
    EXPECT_EQ(a->close_handle(r), 1);
    BLHANDLE c = a->create_file_ex2(cut_path.c_str(), read_mode, nullptr, nullptr, &callback);
    ASSERT_TRUE(c != BLINVALID_HANDLE_VALUE && c != nullptr);
    read_count(*a, c);  // what a cut file gives is compared elsewhere
    EXPECT_EQ(a->close_handle(c), 1);
    // The extra leg: the full read through the wide create (not observed on
    // the other library).
    const std::wstring wide_path = fs::path(path).wstring();
    BLHANDLE rw = a->create_file_ex2_w(wide_path.c_str(), read_mode, nullptr, nullptr, &wide_callback);
    EXPECT_TRUE(rw != BLINVALID_HANDLE_VALUE && rw != nullptr) << "the wide Ex2 create failed (an unobserved leg)";
    if (rw != BLINVALID_HANDLE_VALUE && rw != nullptr) {
      EXPECT_EQ(read_count(*a, rw), 3000) << "through the wide Ex2 create (an unobserved leg)";
      EXPECT_EQ(a->close_handle(rw), 1);
    }
    const std::string missing = path_of("ex2_missing.blf");
    BLHANDLE m = a->create_file_ex2(missing.c_str(), read_mode, nullptr, nullptr, &callback);
    if (m != BLINVALID_HANDLE_VALUE && m != nullptr) {
      a->close_handle(m);
    }
    const std::string in_missing_dir = (run_dir() / "ex2_no_such_dir" / "x.blf").string();
    BLHANDLE d = a->create_file_ex2(in_missing_dir.c_str(), write_mode, nullptr, nullptr, &callback);
    if (d != BLINVALID_HANDLE_VALUE && d != nullptr) {
      a->close_handle(d);
    }
    const std::string with_provider = path_of(name + ".provider");
    BLHANDLE p = a->create_file_ex2(with_provider.c_str(), write_mode, "blfx_no_such_provider", nullptr, &callback);
    if (p != BLINVALID_HANDLE_VALUE && p != nullptr) {
      a->close_handle(p);
    }
  }
  for (const recorder& r : recorded) {
    EXPECT_EQ(r.messages, 0);
    EXPECT_EQ(r.events, 0);
  }
  for (const recorder& r : wide_recorded) {
    EXPECT_EQ(r.messages, 0) << "through the wide Ex2 create (an unobserved leg)";
    EXPECT_EQ(r.events, 0) << "through the wide Ex2 create (an unobserved leg)";
  }
}

// ---------------------------------------------------------------------------
// Tail and final regions of several containers (docs/format-notes.md §15).

namespace {

std::vector<std::byte> bytes_of_file(const std::string& path) {
  const std::vector<unsigned char> raw = read_bytes(path);
  std::vector<std::byte> out(raw.size());
  if (!raw.empty()) {
    std::memcpy(out.data(), raw.data(), raw.size());
  }
  return out;
}

// What blfx makes of a file the other library wrote: its tail status, the
// objects next() returns, the tail's objects and the attributes listed.
struct blfx_view {
  blfx::tail_status status = blfx::tail_status::none;
  std::vector<std::vector<std::byte>> objects;
  std::size_t tail_objects = 0;
  std::size_t attributes = 0;
  bool ok = false;
};

blfx_view blfx_reads(const std::vector<std::byte>& file) {
  blfx_view v;
  auto opened = blfx::reader::open(blfx::make_memory_source(file));
  if (!opened.has_value()) {
    ADD_FAILURE() << "blfx cannot open the file: " << opened.error().message;
    return v;
  }
  blfx::reader r = std::move(opened).value();
  v.status = r.info().tail;
  v.tail_objects = r.tail().objects().size();
  v.attributes = r.tail().comment_attributes().size();
  for (;;) {
    auto o = r.next();
    if (!o.has_value()) {
      ADD_FAILURE() << "blfx's read failed: " << o.error().message;
      return v;
    }
    if (!o.value().has_value()) {
      break;
    }
    const auto b = o.value()->bytes();
    v.objects.emplace_back(b.begin(), b.end());
  }
  v.ok = true;
  return v;
}

// The other library's attribute count on a file (a file with fewer than
// 125 metadata documents only: it cannot open one with more).
int reference_attribute_count(const api& a, const std::string& path) {
  handle h(a, path, read_mode);
  if (!h.open()) {
    ADD_FAILURE() << "cannot open " << path;
    return -1;
  }
  uint32_t count = 0;
  if (a.get_num_comment_attributes(h.get(), &count) != 1) {
    ADD_FAILURE() << "the attribute count failed";
    return -1;
  }
  return static_cast<int>(count);
}

// Every comment attribute one library's getters list for the file at
// `path`, names by index then values by name, any count and length: each
// text asked with a buffer of 64 units, then again at the size a
// too-small call gives back.
struct full_listing {
  std::vector<std::wstring> names, values;
  bool ok = false;
};

full_listing list_all_attributes(const api& a, const std::string& path) {
  full_listing out;
  handle h(a, path, read_mode);
  if (!h.open()) {
    ADD_FAILURE() << "cannot open " << path;
    return out;
  }
  uint32_t count = 0;
  if (a.get_num_comment_attributes(h.get(), &count) != 1) {
    ADD_FAILURE() << "the attribute count failed";
    return out;
  }
  const auto text = [](const std::function<int(wchar_t*, uint32_t*)>& call, std::wstring& to) {
    std::vector<wchar_t> b(64, L'\0');
    uint32_t size = static_cast<uint32_t>(b.size() * sizeof(wchar_t));
    if (call(b.data(), &size) != 1) {
      if (size <= b.size() * sizeof(wchar_t) || size % sizeof(wchar_t) != 0) {
        return false;
      }
      b.assign(size / sizeof(wchar_t), L'\0');
      if (call(b.data(), &size) != 1) {
        return false;
      }
    }
    to.assign(b.data());
    return true;
  };
  for (uint32_t i = 0; i < count; ++i) {
    std::wstring name;
    if (!text([&](wchar_t* b, uint32_t* n) { return a.get_comment_attribute_name(h.get(), i, b, n); }, name)) {
      ADD_FAILURE() << "name " << i << " not given";
      return out;
    }
    out.names.push_back(std::move(name));
  }
  for (const std::wstring& name : out.names) {
    std::wstring value;
    if (!text([&](wchar_t* b, uint32_t* n) { return a.get_comment_attribute_string(h.get(), name.c_str(), b, n); },
              value)) {
      ADD_FAILURE() << "a listed name's value not given";
      return out;
    }
    out.values.push_back(std::move(value));
  }
  out.ok = true;
  return out;
}

}  // namespace

// The other library writes tails and final regions of several containers;
// blfx opens its files with a valid tail at levels 0 and 6, returns every
// data object it wrote (the header's object count) and keeps every object
// of both regions:
// - [CAN][20000 metadata documents of 8 bytes][CAN]: a tail of three
//   containers. The other library cannot open a file with 125 documents or
//   more, so it is never handed this one; its attribute count is 0 by
//   construction.
// - one attribute whose value is 70,000 characters: a final region of two
//   containers (more at 4-byte text);
// - 10,000 attributes a00000 to a09999: a final region of six containers.
// The attribute counts blfx lists are the other library's, and so are the
// names by index and the values by name of the two attribute files.
TEST(Oracle, BlfxReadsReferenceRegions) {
  BLFX_REQUIRE_REFERENCE(ref);
  const object_entry can = oracle::end_of_container_series().front();
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    const auto common = [&](const std::string& path, const std::function<void(BLHANDLE)>& body) {
      handle h(ref, path, write_mode);
      ASSERT_TRUE(h.open());
      ASSERT_EQ(ref.set_write_options(h.get(), static_cast<uint32_t>(level), 0), 1);
      oracle::memory_form m = oracle::to_memory(can, 2);
      ASSERT_EQ(ref.write_object(h.get(), object_of(m)), 1);
      body(h.get());
      ASSERT_EQ(ref.write_object(h.get(), object_of(m)), 1);
      ASSERT_EQ(h.close(), 1);
    };
    struct written {
      std::string path;
      std::size_t documents;
      int attributes;  // -1: asked of the other library
    };
    const std::string docs = path_of("regions_docs_" + std::to_string(level) + ".blf");
    const std::string long_value = path_of("regions_long_" + std::to_string(level) + ".blf");
    const std::string many = path_of("regions_many_" + std::to_string(level) + ".blf");
    ASSERT_NO_FATAL_FAILURE(common(docs, [&](BLHANDLE h) {
      for (std::uint32_t i = 0; i < 20000; ++i) {
        char doc[8];
        std::memcpy(doc, &i, sizeof i);
        std::memset(doc + 4, 'd', 4);
        ASSERT_EQ(ref.write_metadata(h, doc, 8, 1), 1) << i;
      }
    }));
    ASSERT_NO_FATAL_FAILURE(common(long_value, [&](BLHANDLE h) {
      const std::wstring value(70000, L'x');
      ASSERT_EQ(ref.set_comment_attribute_string(h, L"long", value.c_str()), 1);
    }));
    ASSERT_NO_FATAL_FAILURE(common(many, [&](BLHANDLE h) {
      for (int i = 0; i < 10000; ++i) {
        wchar_t name[8];
        std::swprintf(name, 8, L"a%05d", i);
        ASSERT_EQ(ref.set_comment_attribute_string(h, name, L"v"), 1) << i;
      }
    }));
    for (const written& w : {written{docs, 20000, 0}, written{long_value, 0, -1}, written{many, 0, -1}}) {
      SCOPED_TRACE(w.path);
      const std::vector<std::byte> file = bytes_of_file(w.path);
      ASSERT_GE(file.size(), 144u);
      const auto counts = oracle::count_regions(file);
      ASSERT_TRUE(counts);
      const blfx_view v = blfx_reads(file);
      ASSERT_TRUE(v.ok);
      EXPECT_EQ(v.status, blfx::tail_status::valid);
      EXPECT_EQ(v.objects.size(), 2 + w.documents);
      EXPECT_EQ(v.objects.size(), blfx::test::read_le(file, 0x20, 4)) << "the header's object count";
      EXPECT_EQ(v.objects.front(), can.bytes);
      EXPECT_EQ(v.objects.back(), can.bytes);
      EXPECT_EQ(v.tail_objects, counts->tail_objects);
      const int listed = w.attributes >= 0 ? w.attributes : reference_attribute_count(ref, w.path);
      EXPECT_EQ(static_cast<int>(v.attributes), listed);
      if (w.attributes < 0) {
        // The names by index and the values by name, through both
        // libraries' getters.
        const full_listing theirs = list_all_attributes(ref, w.path);
        const full_listing mine = list_all_attributes(own(), w.path);
        ASSERT_TRUE(theirs.ok && mine.ok);
        EXPECT_EQ(theirs.names.size(), static_cast<std::size_t>(listed));
        EXPECT_TRUE(mine.names == theirs.names);
        EXPECT_TRUE(mine.values == theirs.values);
      }
      EXPECT_EQ(v.attributes, counts->final_objects);
      if (w.path == docs) {
        EXPECT_GE(counts->tail_containers, 3u);
      } else {
        EXPECT_GE(counts->final_containers, 2u);
      }
    }
  }
}

// End-of-container seek index entries (docs/format-notes.md §16) on the
// other library's own files: [1000 CAN messages][stream flush][20 more],
// container A of 56000 bytes, B of 1120, levels 0 and 6; the first entry
// (the library's own (B, 0)) edited to 500 ms at each place of the list.
// An entry that names an object, (A, A's length), is followed by both
// libraries: 500.5 ms and 1001 ms land on object 1000, 0 on object 0. The
// others are refused: blfx lands where the exact scan lands (object 500,
// object 1000, object 0); the other library's seek returns 0 with nothing
// to peek for 500.5 ms and 1001 ms, whose search passes the entry, and
// lands on object 0 for 0.
TEST(Oracle, EndOfContainerSeekEntries) {
  BLFX_REQUIRE_REFERENCE(ref);
  constexpr std::uint64_t ms = 1000000;
  const auto series = oracle::end_of_container_series();
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    const std::string base = path_of("eoc_base_" + std::to_string(level) + ".blf");
    {
      handle h(ref, base, write_mode);
      ASSERT_TRUE(h.open());
      ASSERT_EQ(ref.set_write_options(h.get(), static_cast<uint32_t>(level), 0), 1);
      for (std::size_t i = 0; i < series.size(); ++i) {
        oracle::memory_form m = oracle::to_memory(series[i], 2);
        ASSERT_EQ(ref.write_object(h.get(), object_of(m)), 1);
        if (i + 1 == oracle::end_of_container_flush_after) {
          ASSERT_EQ(ref.flush_file_buffers(h.get(), BL_FLUSH_STREAM), 1);
        }
      }
      ASSERT_EQ(h.close(), 1);
    }
    const std::vector<std::byte> file = bytes_of_file(base);
    const auto containers = oracle::data_containers(file);
    ASSERT_EQ(containers.size(), 2u);
    ASSERT_EQ(containers[0].payload, 56000u);
    ASSERT_EQ(containers[1].payload, 1120u);
    for (const auto& edit : oracle::end_of_container_edits()) {
      SCOPED_TRACE(edit.name);
      const auto& c = containers[edit.in_first ? 0 : 1];
      const auto offset = static_cast<std::uint32_t>(c.payload + (edit.past_end ? 1 : 0));
      const auto edited = oracle::with_first_index_entry(file, 500 * ms, c.offset, offset);
      ASSERT_TRUE(edited);
      const std::string path = path_of("eoc_" + edit.name + "_" + std::to_string(level) + ".blf");
      write_bytes(path, *edited);
      struct target {
        std::uint64_t at;
        std::size_t followed;  // the landing when the entry is followed
        std::size_t scanned;   // the exact scan's
        bool passes_entry;     // the search passes the entry
      };
      for (const target& t : {target{500 * ms + ms / 2, 1000, 500, true}, target{1001 * ms, 1000, 1000, true},
                              target{0, 0, 0, false}}) {
        SCOPED_TRACE(t.at);
        // blfx: the entry when it names an object, else the exact scan.
        auto opened = blfx::reader::open(blfx::make_memory_source(*edited));
        ASSERT_TRUE(opened.has_value());
        blfx::reader r = std::move(opened).value();
        ASSERT_EQ(r.info().tail, blfx::tail_status::valid);
        auto sought = r.seek_time(t.at);
        ASSERT_TRUE(sought.has_value() && sought.value());
        auto next = r.next();
        ASSERT_TRUE(next.has_value() && next.value().has_value());
        const auto got = next.value()->bytes();
        EXPECT_EQ(std::vector<std::byte>(got.begin(), got.end()),
                  series[edit.followed ? t.followed : t.scanned].bytes);
        // The other library: the same landing when the entry is followed
        // or not passed; 0 with nothing to peek when a refused entry is.
        const seek_outcome o = seek_once(ref, path, series, t.at);
        if (edit.followed || !t.passes_entry) {
          EXPECT_EQ(o.returned, 1);
          EXPECT_EQ(o.landed, std::optional<std::size_t>{edit.followed ? t.followed : t.scanned});
        } else {
          EXPECT_EQ(o.returned, 0);
          EXPECT_FALSE(o.landed.has_value());
        }
      }
    }
  }
}

// ---------------------------------------------------------------------------
// The closing tail blfx writes (docs/format-notes.md §8, §15, §16).

namespace {

// A CAN message (type 86, 56 bytes, flags 2) at `ns` with mID `id`: its
// bytes are its memory form (no pointer member).
VBLCANMessage2 tail_can(std::uint64_t ns, std::uint32_t id) {
  VBLCANMessage2 m;
  std::memset(&m, 0, sizeof m);
  m.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
  m.mHeader.mBase.mHeaderSize = 32;
  m.mHeader.mBase.mHeaderVersion = 1;
  m.mHeader.mBase.mObjectSize = sizeof m;
  m.mHeader.mBase.mObjectType = BL_OBJ_TYPE_CAN_MESSAGE2;
  m.mHeader.mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS;
  m.mHeader.mObjectTimeStamp = ns;
  m.mID = id;
  return m;
}

// `n` CAN messages, the i-th at ns_of(i) with mID i, written at `level` by
// the other library (through its C interface) and by blfx's C++ writer.
void ref_writes_cans(const api& ref, const std::string& path, int level, std::size_t n,
                     const std::function<std::uint64_t(std::size_t)>& ns_of) {
  handle h(ref, path, write_mode);
  ASSERT_TRUE(h.open());
  ASSERT_EQ(ref.set_write_options(h.get(), static_cast<uint32_t>(level), 0), 1);
  for (std::size_t i = 0; i < n; ++i) {
    VBLCANMessage2 m = tail_can(ns_of(i), static_cast<std::uint32_t>(i));
    ASSERT_EQ(ref.write_object(h.get(), &m.mHeader.mBase), 1) << i;
  }
  ASSERT_EQ(h.close(), 1);
}

void blfx_writes_cans(const std::string& path, int level, std::size_t n,
                      const std::function<std::uint64_t(std::size_t)>& ns_of) {
  blfx::writer_options options;
  options.compression_level = level;
  auto made = blfx::writer::create(fs::path(path), options);
  ASSERT_TRUE(made.has_value());
  blfx::writer w = std::move(made).value();
  for (std::size_t i = 0; i < n; ++i) {
    const VBLCANMessage2 m = tail_can(ns_of(i), static_cast<std::uint32_t>(i));
    std::vector<std::byte> b(sizeof m);
    std::memcpy(b.data(), &m, sizeof m);
    ASSERT_TRUE(w.write(blfx::object_view::from_bytes(b).value()).has_value()) << i;
  }
  ASSERT_TRUE(w.close().has_value());
}

// The tail region's payload (0x48, 0x50), its containers walked by hand,
// with every seek index entry's and every metadata document entry's last 4
// bytes (unspecified) set to 0 (docs/format-notes.md §15).
std::optional<std::vector<std::byte>> masked_tail_payload(const std::vector<std::byte>& file) {
  if (file.size() < 144) {
    return std::nullopt;
  }
  const std::uint64_t at = blfx::test::read_le(file, 0x48, 8);
  const std::uint64_t length = blfx::test::read_le(file, 0x50, 4);
  if (at < 144 || at > file.size() || length > file.size() - at) {
    return std::nullopt;
  }
  std::vector<std::byte> region(144);
  region.insert(region.end(), file.begin() + static_cast<std::ptrdiff_t>(at),
                file.begin() + static_cast<std::ptrdiff_t>(at + length));
  const auto walked = blfx::test::walk_file(region);
  if (!walked.clean) {
    return std::nullopt;
  }
  std::vector<std::byte> p = walked.stream;
  bool first = true;
  bool first_v1 = true;
  for (std::size_t o = 0; o + 32 <= p.size();) {
    const std::uint64_t osz = blfx::test::read_le(p, o + 8, 4);
    if (osz < 32 || osz > p.size() - o) {
      return std::nullopt;
    }
    const std::uint64_t version = blfx::test::read_le(p, o + 22, 2);
    if (version == 0) {
      const std::size_t prefix = first ? 24 : 16;
      first = false;
      for (std::size_t e = o + 32 + prefix; e + 24 <= o + osz; e += 24) {
        std::memset(p.data() + e + 20, 0, 4);
      }
    } else if (version == 1) {
      const std::size_t prefix = first_v1 ? 28 : 16;
      first_v1 = false;
      for (std::size_t e = o + 32 + prefix; e + 16 <= o + osz; e += 16) {
        std::memset(p.data() + e + 12, 0, 4);
      }
    }
    o += static_cast<std::size_t>(osz);
  }
  return p;
}

// Where a seek to `target` lands: the mID of the CAN message read after it
// (through `a`'s C interface), or none past the last object; `returned`
// gets the seek's return value.
std::optional<std::uint32_t> c_seek_lands(const api& a, const std::string& path, std::uint64_t target,
                                          int* returned = nullptr) {
  handle h(a, path, read_mode);
  if (!h.open()) {
    ADD_FAILURE() << "cannot open " << path;
    return std::nullopt;
  }
  const int r = a.seek_time(h.get(), target, nullptr, nullptr, 0);
  if (returned != nullptr) {
    *returned = r;
  }
  VBLCANMessage2 m;
  std::memset(&m, 0, sizeof m);
  m.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
  m.mHeader.mBase.mHeaderSize = 32;
  m.mHeader.mBase.mHeaderVersion = 1;
  m.mHeader.mBase.mObjectSize = sizeof m;
  m.mHeader.mBase.mObjectType = BL_OBJ_TYPE_CAN_MESSAGE2;
  VBLObjectHeaderBase base;
  if (a.peek_object(h.get(), &base) != 1) {
    return std::nullopt;
  }
  if (a.read_object_secure(h.get(), &m.mHeader.mBase, sizeof m) != 1) {
    ADD_FAILURE() << "the landing object was not read";
    return std::nullopt;
  }
  return m.mID;
}

std::optional<std::uint32_t> blfx_seek_lands(const std::string& path, std::uint64_t target) {
  auto opened = blfx::reader::open(fs::path(path));
  if (!opened) {
    ADD_FAILURE() << opened.error().message;
    return std::nullopt;
  }
  EXPECT_TRUE(opened.value().seek_time(target).has_value());
  auto next = opened.value().next();
  if (!next || !next.value()) {
    return std::nullopt;
  }
  const auto b = next.value()->bytes();
  std::vector<std::byte> v(b.begin(), b.end());
  return static_cast<std::uint32_t>(blfx::test::read_le(v, 36, 4));
}

}  // namespace

// The tail blfx writes is the other library's, byte for byte (the entries'
// unspecified last 4 bytes masked): 1, 1001, 84084 and 1002001 CAN messages
// 1 ms apart at level 0; 0x48, 0x50 and 0x54 equal. The tail container's
// +28 is masked (the other library's value varies from run to run); blfx
// writes it 0.
TEST(Oracle, OwnTailMatchesReference) {
  BLFX_REQUIRE_REFERENCE(ref);
  constexpr std::uint64_t ms = 1000000;
  for (const std::size_t n : {std::size_t{1}, std::size_t{1001}, std::size_t{84084}, std::size_t{1002001}}) {
    SCOPED_TRACE(n);
    const auto ns_of = [](std::size_t i) { return (std::uint64_t{i} + 1) * ms; };
    const std::string theirs = path_of("tail_ref_" + std::to_string(n) + ".blf");
    const std::string mine = path_of("tail_blfx_" + std::to_string(n) + ".blf");
    ASSERT_NO_FATAL_FAILURE(ref_writes_cans(ref, theirs, 0, n, ns_of));
    ASSERT_NO_FATAL_FAILURE(blfx_writes_cans(mine, 0, n, ns_of));
    const auto a = bytes_of_file(mine);
    const auto b = bytes_of_file(theirs);
    for (const auto& [at, width] : {std::pair<std::uint64_t, int>{0x48, 8}, {0x50, 4}, {0x54, 4}}) {
      EXPECT_EQ(blfx::test::read_le(a, at, width), blfx::test::read_le(b, at, width)) << at;
    }
    const std::uint64_t tail_at = blfx::test::read_le(a, 0x48, 8);
    ASSERT_GT(tail_at, 0u);
    EXPECT_EQ(blfx::test::read_le(a, tail_at + 28, 4), 0u);
    const auto pa = masked_tail_payload(a);
    const auto pb = masked_tail_payload(b);
    ASSERT_TRUE(pa.has_value());
    ASSERT_TRUE(pb.has_value());
    EXPECT_EQ(*pa, *pb);
  }
}

// The other library seeks in blfx's files through blfx's index as in its
// own (300000 CAN messages 1 µs apart: increasing, a spike of 1000 s in the
// middle, a restart half way; level 6), and blfx's seek lands there too.
TEST(Oracle, ReferenceSeeksOwnIndex) {
  BLFX_REQUIRE_REFERENCE(ref);
  constexpr std::size_t n = 300000;
  constexpr std::uint64_t spike = 1000000000000;
  const std::function<std::uint64_t(std::size_t)> shapes[] = {
      [](std::size_t i) { return 1000 * std::uint64_t{i}; },
      [](std::size_t i) { return i == n / 2 ? spike : 1000 * std::uint64_t{i}; },
      [](std::size_t i) { return i < n / 2 ? 1000 * std::uint64_t{i} : 1000 * std::uint64_t{i - n / 2}; }};
  const char* names[] = {"increasing", "spike", "restart"};
  for (std::size_t s = 0; s < 3; ++s) {
    SCOPED_TRACE(names[s]);
    const std::string theirs = path_of(std::string("seek_ref_") + names[s] + ".blf");
    const std::string mine = path_of(std::string("seek_blfx_") + names[s] + ".blf");
    ASSERT_NO_FATAL_FAILURE(ref_writes_cans(ref, theirs, 6, n, shapes[s]));
    ASSERT_NO_FATAL_FAILURE(blfx_writes_cans(mine, 6, n, shapes[s]));
    std::vector<std::uint64_t> targets = {spike - 1, spike, spike + 1};
    for (std::uint64_t k = 0; k <= 24; ++k) {
      targets.push_back(1000 * n / 24 * k);
      targets.push_back(1000 * n / 24 * k + 1);
    }
    for (const std::uint64_t t : targets) {
      SCOPED_TRACE(t);
      // The other library's return (0 past its file's largest time, on its
      // own file too) and landing are the same on both files.
      int returned_theirs = -1;
      int returned_mine = -1;
      const auto on_theirs = c_seek_lands(ref, theirs, t, &returned_theirs);
      EXPECT_EQ(c_seek_lands(ref, mine, t, &returned_mine), on_theirs);
      EXPECT_EQ(returned_mine, returned_theirs);
      EXPECT_EQ(blfx_seek_lands(mine, t), on_theirs);
    }
  }
}

// Empty data containers as the other library writes them, at level 0: no
// object; a flush on an empty writer, then close; objects, a flush, then
// close. The same data containers (offsets and payload lengths) and the
// same 0x48, 0x50 and 0x54.
TEST(Oracle, EmptyContainersMatchReference) {
  BLFX_REQUIRE_REFERENCE(ref);
  struct shape {
    const char* name;
    std::size_t before_flush;  // objects before the flush
    bool flush;
  };
  for (const shape& c : {shape{"no_object", 0, false}, shape{"flush_close", 0, true},
                         shape{"objects_flush_close", 3, true}}) {
    SCOPED_TRACE(c.name);
    const std::string theirs = path_of(std::string("empty_ref_") + c.name + ".blf");
    const std::string mine = path_of(std::string("empty_blfx_") + c.name + ".blf");
    {
      handle h(ref, theirs, write_mode);
      ASSERT_TRUE(h.open());
      ASSERT_EQ(ref.set_write_options(h.get(), 0, 0), 1);
      for (std::size_t i = 0; i < c.before_flush; ++i) {
        VBLCANMessage2 m = tail_can(1000000 * (i + 1), static_cast<std::uint32_t>(i));
        ASSERT_EQ(ref.write_object(h.get(), &m.mHeader.mBase), 1);
      }
      if (c.flush) {
        ASSERT_EQ(ref.flush_file_buffers(h.get(), BL_FLUSH_STREAM), 1);
      }
      ASSERT_EQ(h.close(), 1);
    }
    {
      blfx::writer_options options;
      options.compression_level = 0;
      auto made = blfx::writer::create(fs::path(mine), options);
      ASSERT_TRUE(made.has_value());
      blfx::writer w = std::move(made).value();
      for (std::size_t i = 0; i < c.before_flush; ++i) {
        const VBLCANMessage2 m = tail_can(1000000 * (i + 1), static_cast<std::uint32_t>(i));
        std::vector<std::byte> b(sizeof m);
        std::memcpy(b.data(), &m, sizeof m);
        ASSERT_TRUE(w.write(blfx::object_view::from_bytes(b).value()).has_value());
      }
      if (c.flush) {
        ASSERT_TRUE(w.flush(blfx::flush_mode::container).has_value());
      }
      ASSERT_TRUE(w.close().has_value());
    }
    const auto a = bytes_of_file(mine);
    const auto b = bytes_of_file(theirs);
    const auto ca = oracle::data_containers(a);
    const auto cb = oracle::data_containers(b);
    ASSERT_EQ(ca.size(), cb.size());
    for (std::size_t i = 0; i < ca.size(); ++i) {
      EXPECT_EQ(ca[i].offset, cb[i].offset) << i;
      EXPECT_EQ(ca[i].payload, cb[i].payload) << i;
    }
    for (const auto& [at, width] : {std::pair<std::uint64_t, int>{0x48, 8}, {0x50, 4}, {0x54, 4}}) {
      EXPECT_EQ(blfx::test::read_le(a, at, width), blfx::test::read_le(b, at, width)) << at;
    }
  }
}

// An entry due right after an exactly full data container: 1000
// application-text objects of source 0 fill the first container, the
// first CAN after them is due. Without a flush the entry is (0x90, 131072)
// in both libraries' files, with a flush after the fill (the next
// container, 0); the data containers and the masked tail payloads are
// equal; levels 0 and 6; the other library's seek to 1 ms lands on that CAN
// in blfx's file as in its own, and to 1 ms + 1 ns on the next.
TEST(Oracle, EntryAfterExactFillMatchesReference) {
  BLFX_REQUIRE_REFERENCE(ref);
  BLFX_REQUIRE_EXPECTATIONS(x, ref);
  const auto series = oracle::exact_fill_series();
  for (const int level : {0, 6}) {
    for (const bool flush : {false, true}) {
      SCOPED_TRACE(std::to_string(level) + (flush ? " flush" : " no flush"));
      const std::string tag = std::to_string(level) + (flush ? "_flush" : "");
      const std::string theirs = path_of("fill_ref_" + tag + ".blf");
      const std::string mine = path_of("fill_blfx_" + tag + ".blf");
      {
        handle h(ref, theirs, write_mode);
        ASSERT_TRUE(h.open());
        ASSERT_EQ(ref.set_write_options(h.get(), static_cast<uint32_t>(level), 0), 1);
        for (std::size_t i = 0; i < series.size(); ++i) {
          oracle::memory_form m = oracle::to_memory(series[i], x.library_width);
          ASSERT_EQ(ref.write_object(h.get(), object_of(m)), 1) << series[i].name;
          if (flush && i + 1 == 1000) {
            ASSERT_EQ(ref.flush_file_buffers(h.get(), BL_FLUSH_STREAM), 1);
          }
        }
        ASSERT_EQ(h.close(), 1);
      }
      {
        blfx::writer_options options;
        options.compression_level = level;
        auto made = blfx::writer::create(fs::path(mine), options);
        ASSERT_TRUE(made.has_value());
        blfx::writer w = std::move(made).value();
        for (std::size_t i = 0; i < series.size(); ++i) {
          ASSERT_TRUE(w.write(blfx::object_view::from_bytes(series[i].bytes).value()).has_value());
          if (flush && i + 1 == 1000) {
            ASSERT_TRUE(w.flush(blfx::flush_mode::container).has_value());
          }
        }
        ASSERT_TRUE(w.close().has_value());
      }
      const auto a = bytes_of_file(mine);
      const auto b = bytes_of_file(theirs);
      const auto ca = oracle::data_containers(a);
      const auto cb = oracle::data_containers(b);
      ASSERT_EQ(ca.size(), cb.size());
      for (std::size_t i = 0; i < ca.size(); ++i) {
        EXPECT_EQ(ca[i].offset, cb[i].offset) << i;
        EXPECT_EQ(ca[i].payload, cb[i].payload) << i;
      }
      const auto pa = masked_tail_payload(a);
      const auto pb = masked_tail_payload(b);
      ASSERT_TRUE(pa.has_value());
      ASSERT_TRUE(pb.has_value());
      EXPECT_EQ(*pa, *pb);
      ASSERT_GE(pa->size(), 80u);
      EXPECT_EQ(blfx::test::read_le(*pa, 64, 8), flush ? ca[1].offset : 0x90u);
      EXPECT_EQ(blfx::test::read_le(*pa, 72, 4), flush ? 0u : 131072u);
      for (const std::uint64_t t : {std::uint64_t{1000000}, std::uint64_t{1000001}}) {
        SCOPED_TRACE(t);
        int returned_theirs = -1;
        int returned_mine = -1;
        const auto on_theirs = c_seek_lands(ref, theirs, t, &returned_theirs);
        EXPECT_EQ(on_theirs, std::optional<std::uint32_t>{t == 1000000 ? 0u : 1u});
        EXPECT_EQ(c_seek_lands(ref, mine, t, &returned_mine), on_theirs);
        EXPECT_EQ(returned_mine, returned_theirs);
      }
    }
  }
}

namespace {

// One step of a file both libraries write: a CAN message, a metadata
// document, an object of the inputs, or a flush (bit 0).
struct md_step {
  enum class kind { can, document, entry, flush } k = kind::can;
  std::uint64_t ns = 0;
  std::uint32_t id = 0;
  std::vector<std::byte> text;
  std::uint8_t type = 0;
  const object_entry* e = nullptr;
};

md_step md_can(std::uint64_t ns, std::uint32_t id) {
  md_step s;
  s.ns = ns;
  s.id = id;
  return s;
}

// A document of `length` bytes of a pattern seeded by `seed`.
md_step md_document(std::size_t length, std::uint8_t type, std::uint32_t seed) {
  md_step s;
  s.k = md_step::kind::document;
  s.type = type;
  s.text.resize(length);
  for (std::size_t i = 0; i < length; ++i) {
    s.text[i] = static_cast<std::byte>((i * 31 + seed * 7 + 1) & 0xFF);
  }
  return s;
}

md_step md_entry(const object_entry& e) {
  md_step s;
  s.k = md_step::kind::entry;
  s.e = &e;
  return s;
}

md_step md_flush() {
  md_step s;
  s.k = md_step::kind::flush;
  return s;
}

void ref_writes_steps(const api& ref, int library_width, const std::string& path, int level,
                      const std::vector<md_step>& steps) {
  handle h(ref, path, write_mode);
  ASSERT_TRUE(h.open());
  ASSERT_EQ(ref.set_write_options(h.get(), static_cast<uint32_t>(level), 0), 1);
  for (std::size_t i = 0; i < steps.size(); ++i) {
    const md_step& s = steps[i];
    switch (s.k) {
      case md_step::kind::can: {
        VBLCANMessage2 m = tail_can(s.ns, s.id);
        ASSERT_EQ(ref.write_object(h.get(), &m.mHeader.mBase), 1) << i;
        break;
      }
      case md_step::kind::document:
        ASSERT_EQ(ref.write_metadata(h.get(), reinterpret_cast<const char*>(s.text.data()),
                                     static_cast<uint32_t>(s.text.size()), s.type),
                  1)
            << i;
        break;
      case md_step::kind::entry: {
        oracle::memory_form m = oracle::to_memory(*s.e, library_width);
        ASSERT_EQ(ref.write_object(h.get(), object_of(m)), 1) << s.e->name;
        break;
      }
      case md_step::kind::flush:
        ASSERT_EQ(ref.flush_file_buffers(h.get(), BL_FLUSH_STREAM), 1);
        break;
    }
  }
  ASSERT_EQ(h.close(), 1);
}

void blfx_writes_steps(const std::string& path, int level, const std::vector<md_step>& steps) {
  blfx::writer_options options;
  options.compression_level = level;
  auto made = blfx::writer::create(fs::path(path), options);
  ASSERT_TRUE(made.has_value());
  blfx::writer w = std::move(made).value();
  for (std::size_t i = 0; i < steps.size(); ++i) {
    const md_step& s = steps[i];
    switch (s.k) {
      case md_step::kind::can: {
        const VBLCANMessage2 m = tail_can(s.ns, s.id);
        std::vector<std::byte> b(sizeof m);
        std::memcpy(b.data(), &m, sizeof m);
        ASSERT_TRUE(w.write(blfx::object_view::from_bytes(b).value()).has_value()) << i;
        break;
      }
      case md_step::kind::document: {
        const auto r = w.write_metadata(std::span<const std::byte>{s.text}, s.type);
        ASSERT_TRUE(r.has_value()) << i << ": " << r.error().message;
        break;
      }
      case md_step::kind::entry:
        ASSERT_TRUE(w.write(blfx::object_view::from_bytes(s.e->bytes).value()).has_value()) << s.e->name;
        break;
      case md_step::kind::flush:
        ASSERT_TRUE(w.flush(blfx::flush_mode::container).has_value());
        break;
    }
  }
  ASSERT_TRUE(w.close().has_value());
}

struct enumerated_document {
  std::uint8_t type = 0;
  std::vector<std::byte> bytes;
};

std::int32_t BLFX_CALLBACK_CALL collect_document(const char* data, std::uint32_t length, std::uint8_t type,
                                                 void* argument) {
  auto* out = static_cast<std::vector<enumerated_document>*>(argument);
  enumerated_document d;
  d.type = type;
  if (data != nullptr) {
    d.bytes.resize(length);
    std::memcpy(d.bytes.data(), data, length);
  }
  out->push_back(std::move(d));
  return 1;
}

// The documents the other library's BLEnumMetadata lists in the file at
// `path` (fewer than 125 documents: neither version opens more, §15).
std::vector<enumerated_document> reference_documents(const api& ref, const std::string& path) {
  std::vector<enumerated_document> out;
  handle h(ref, path, read_mode);
  if (!h.open()) {
    ADD_FAILURE() << "cannot open " << path;
    return out;
  }
  EXPECT_EQ(ref.enum_metadata(h.get(), collect_document, &out), 1);
  return out;
}

// Both files' data containers (offsets and payload lengths), 0x20,
// 0x48, 0x50 and 0x54, and masked tail payloads are equal.
void expect_same_closing(const std::vector<std::byte>& a, const std::vector<std::byte>& b, bool compare_count) {
  const auto ca = oracle::data_containers(a);
  const auto cb = oracle::data_containers(b);
  ASSERT_EQ(ca.size(), cb.size());
  for (std::size_t i = 0; i < ca.size(); ++i) {
    EXPECT_EQ(ca[i].offset, cb[i].offset) << i;
    EXPECT_EQ(ca[i].payload, cb[i].payload) << i;
  }
  if (compare_count) {
    EXPECT_EQ(blfx::test::read_le(a, 0x20, 4), blfx::test::read_le(b, 0x20, 4));
  }
  for (const auto& [at, width] : {std::pair<std::uint64_t, int>{0x48, 8}, {0x50, 4}, {0x54, 4}}) {
    EXPECT_EQ(blfx::test::read_le(a, at, width), blfx::test::read_le(b, at, width)) << at;
  }
  const auto pa = masked_tail_payload(a);
  const auto pb = masked_tail_payload(b);
  ASSERT_TRUE(pa.has_value());
  ASSERT_TRUE(pb.has_value());
  EXPECT_EQ(*pa, *pb);
}

// At level 6 (docs/format-notes.md §8, §15): the bytes the format leaves
// unspecified (a document chunk's +44..+47, each entry's last 4 bytes),
// which blfx writes 0 and the other library fills with values that differ
// from run to run, compress to different lengths, so the compressed
// offsets (0x48, 0x50, later containers, the container offsets inside the
// entries) are not comparable. Compared instead: every container of both
// files (data, tail, final) in the same order with the same method and
// declared length; 0x20 when asked; and the inflated payloads, equal once
// those bytes are masked and each entry's container offset is replaced by
// the index of the container it names in its own file.
void expect_same_inflated(const std::vector<std::byte>& a, const std::vector<std::byte>& b, bool compare_count) {
  const auto wa = blfx::test::walk_file(a);
  const auto wb = blfx::test::walk_file(b);
  ASSERT_TRUE(wa.clean) << wa.problem;
  ASSERT_TRUE(wb.clean) << wb.problem;
  ASSERT_EQ(wa.containers.size(), wb.containers.size());
  for (std::size_t i = 0; i < wa.containers.size(); ++i) {
    EXPECT_EQ(wa.containers[i].method, wb.containers[i].method) << i;
    EXPECT_EQ(wa.containers[i].declared_length, wb.containers[i].declared_length) << i;
  }
  if (compare_count) {
    EXPECT_EQ(blfx::test::read_le(a, 0x20, 4), blfx::test::read_le(b, 0x20, 4));
  }
  // Each file's payloads, by region (data before 0x48, then the tail region
  // of 0x50 bytes, then the final region), with the masks above.
  struct regions {
    std::vector<std::byte> data, tail, final;
  };
  const auto split = [](const std::vector<std::byte>& f, const blfx::test::walked_file& w) {
    regions r;
    const std::uint64_t tail_at = blfx::test::read_le(f, 0x48, 8);
    const std::uint64_t final_at = tail_at + blfx::test::read_le(f, 0x50, 4);
    for (const auto& c : w.containers) {
      auto& to = c.offset < tail_at ? r.data : c.offset < final_at ? r.tail : r.final;
      to.insert(to.end(), c.payload.begin(), c.payload.end());
    }
    // Document chunks (type 65, source 2): +44..+47 unspecified.
    for (std::size_t o = 0; o + 48 <= r.data.size(); ++o) {
      if (blfx::test::read_le(r.data, o, 4) == 0x4A424F4Cu && blfx::test::read_le(r.data, o + 4, 2) == 32 &&
          blfx::test::read_le(r.data, o + 12, 4) == 65 && blfx::test::read_le(r.data, o + 32, 4) == 2) {
        std::memset(r.data.data() + o + 44, 0, 4);
      }
    }
    std::vector<std::uint64_t> offsets;
    for (const auto& c : w.containers) {
      offsets.push_back(c.offset);
    }
    const auto index_of = [&offsets](std::uint64_t at) -> std::uint64_t {
      const auto it = std::find(offsets.begin(), offsets.end(), at);
      if (it == offsets.end()) {
        ADD_FAILURE() << "an entry names " << at << ", where no container starts";
        return UINT64_MAX;
      }
      return static_cast<std::uint64_t>(it - offsets.begin());
    };
    const auto put = [&r](std::size_t at, std::uint64_t v) {
      for (int k = 0; k < 8; ++k) {
        r.tail[at + static_cast<std::size_t>(k)] = static_cast<std::byte>((v >> (8 * k)) & 0xFF);
      }
    };
    bool first = true;
    bool first_v1 = true;
    for (std::size_t o = 0; o + 32 <= r.tail.size();) {
      const std::uint64_t osz = blfx::test::read_le(r.tail, o + 8, 4);
      if (osz < 32 || osz > r.tail.size() - o) {
        ADD_FAILURE() << "a tail object of " << osz << " bytes at " << o;
        break;
      }
      const std::uint64_t version = blfx::test::read_le(r.tail, o + 22, 2);
      if (version == 0) {
        const std::size_t prefix = first ? 24 : 16;
        first = false;
        for (std::size_t e = o + 32 + prefix; e + 24 <= o + osz; e += 24) {
          put(e + 8, index_of(blfx::test::read_le(r.tail, e + 8, 8)));
          std::memset(r.tail.data() + e + 20, 0, 4);
        }
      } else if (version == 1) {
        const std::size_t prefix = first_v1 ? 28 : 16;
        first_v1 = false;
        for (std::size_t e = o + 32 + prefix; e + 16 <= o + osz; e += 16) {
          put(e, index_of(blfx::test::read_le(r.tail, e, 8)));
          std::memset(r.tail.data() + e + 12, 0, 4);
        }
      }
      o += static_cast<std::size_t>(osz);
    }
    return r;
  };
  const regions ra = split(a, wa);
  const regions rb = split(b, wb);
  EXPECT_TRUE(ra.data == rb.data);
  EXPECT_TRUE(ra.tail == rb.tail);
  EXPECT_TRUE(ra.final == rb.final);
}

}  // namespace

// The other library enumerates the documents blfx writes (BINLOG manual
// §2.29, §2.30; docs/format-notes.md §12.1): [CAN][23 bytes of type 1][17
// bytes of type 0x81][5000 bytes of type 2][CAN] at levels 0 and 6 give
// exactly three callbacks with the lengths, types and bytes written.
TEST(Oracle, ReferenceEnumeratesOwnDocuments) {
  BLFX_REQUIRE_REFERENCE(ref);
  ASSERT_NE(ref.enum_metadata, nullptr);
  const std::vector<md_step> steps = {md_can(1000000, 1), md_document(23, 0x01, 1), md_document(17, 0x81, 2),
                                      md_document(5000, 0x02, 3), md_can(2000000, 2)};
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    const std::string mine = path_of("md_enum_blfx_" + std::to_string(level) + ".blf");
    ASSERT_NO_FATAL_FAILURE(blfx_writes_steps(mine, level, steps));
    const auto got = reference_documents(ref, mine);
    ASSERT_EQ(got.size(), 3u);
    for (std::size_t i = 0; i < 3; ++i) {
      SCOPED_TRACE(i);
      EXPECT_EQ(got[i].type, steps[i + 1].type);
      EXPECT_TRUE(got[i].bytes == steps[i + 1].text);
    }
  }
}

// Documents first and after objects, and 124 documents of 1 to 4100 bytes
// between objects (the most the other library opens), written by both
// libraries at levels 0 and 6: at level 0 the same data containers, 0x20,
// 0x48, 0x50, 0x54 and masked tail payload (docs/format-notes.md §8, §15);
// at level 6 as expect_same_inflated() compares them; the other library
// enumerates blfx's 124 documents as written.
TEST(Oracle, OwnDocumentTailMatchesReference) {
  BLFX_REQUIRE_REFERENCE(ref);
  BLFX_REQUIRE_EXPECTATIONS(x, ref);
  ASSERT_NE(ref.enum_metadata, nullptr);
  constexpr std::uint64_t ms = 1000000;
  std::vector<std::pair<std::string, std::vector<md_step>>> shapes;
  {
    std::vector<md_step> s = {md_document(10, 0x01, 1), md_document(3000, 0x02, 2), md_document(2048, 0x80, 3)};
    for (std::uint32_t i = 0; i < 1500; ++i) {
      s.push_back(md_can((i + 1) * ms, i));
    }
    shapes.emplace_back("first", std::move(s));
  }
  {
    std::vector<md_step> s;
    for (std::uint32_t i = 0; i < 1500; ++i) {
      s.push_back(md_can((i + 1) * ms, i));
    }
    s.push_back(md_document(6000, 0x03, 4));
    s.push_back(md_document(2049, 0x05, 5));
    for (std::uint32_t i = 1500; i < 3000; ++i) {
      s.push_back(md_can((i + 1) * ms, i));
    }
    shapes.emplace_back("after", std::move(s));
  }
  {
    std::vector<md_step> s = {md_can(ms, 0)};
    for (std::uint32_t i = 0; i < 124; ++i) {
      s.push_back(md_document(1 + (i * 37) % 4100, static_cast<std::uint8_t>(i * 3), i));
    }
    s.push_back(md_can(2 * ms, 1));
    shapes.emplace_back("124", std::move(s));
  }
  for (const auto& [name, steps] : shapes) {
    for (const int level : {0, 6}) {
      const std::string tag = name + "_" + std::to_string(level);
      SCOPED_TRACE(tag);
      const std::string theirs = path_of("md_tail_ref_" + tag + ".blf");
      const std::string mine = path_of("md_tail_blfx_" + tag + ".blf");
      ASSERT_NO_FATAL_FAILURE(ref_writes_steps(ref, x.library_width, theirs, level, steps));
      ASSERT_NO_FATAL_FAILURE(blfx_writes_steps(mine, level, steps));
      if (level == 0) {
        ASSERT_NO_FATAL_FAILURE(expect_same_closing(bytes_of_file(mine), bytes_of_file(theirs), true));
      } else {
        ASSERT_NO_FATAL_FAILURE(expect_same_inflated(bytes_of_file(mine), bytes_of_file(theirs), true));
      }
      if (name == "124") {
        const auto got = reference_documents(ref, mine);
        ASSERT_EQ(got.size(), 124u);
        for (std::size_t i = 0; i < 124; ++i) {
          EXPECT_EQ(got[i].type, steps[i + 1].type) << i;
          EXPECT_TRUE(got[i].bytes == steps[i + 1].text) << i;
        }
      }
    }
  }
}

// The other library reads every object of a blfx file with documents it
// can open (fewer than 125; docs/format-notes.md §15): [CAN][124 documents
// of 8 bytes][CAN] at levels 0 and 6. It peeks and skips the same objects,
// in type and size, as blfx's reader returns, and as many as 0x20 counts.
TEST(Oracle, ReferenceReadsOwnDocumentFile) {
  BLFX_REQUIRE_REFERENCE(ref);
  std::vector<md_step> steps = {md_can(1000000, 0)};
  for (std::uint32_t i = 0; i < 124; ++i) {
    steps.push_back(md_document(8, 0x01, i));
  }
  steps.push_back(md_can(2000000, 1));
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    const std::string mine = path_of("md_whole_blfx_" + std::to_string(level) + ".blf");
    ASSERT_NO_FATAL_FAILURE(blfx_writes_steps(mine, level, steps));
    const std::vector<std::byte> file = bytes_of_file(mine);
    const blfx_view v = blfx_reads(file);
    ASSERT_TRUE(v.ok);
    ASSERT_EQ(v.objects.size(), 126u);
    std::vector<std::pair<std::uint32_t, std::uint32_t>> expected;
    for (const auto& o : v.objects) {
      expected.emplace_back(static_cast<std::uint32_t>(blfx::test::read_le(o, 12, 4)),
                            static_cast<std::uint32_t>(blfx::test::read_le(o, 8, 4)));
    }
    std::vector<std::pair<std::uint32_t, std::uint32_t>> got;
    handle h(ref, mine, read_mode);
    ASSERT_TRUE(h.open());
    VBLObjectHeaderBase base{};
    while (got.size() < 1000 && ref.peek_object(h.get(), &base) == 1) {
      got.emplace_back(base.mObjectType, base.mObjectSize);
      ASSERT_EQ(ref.skip_object(h.get(), &base), 1) << got.size();
    }
    EXPECT_EQ(got, expected);
    EXPECT_EQ(got.size(), blfx::test::read_le(file, 0x20, 4));
  }
}

// A document right after an exactly full data container: 32
// application-text objects of source 0 of 4096 bytes fill it, then a
// 10-byte and a 3000-byte document, with and without a flush after the
// fill, at levels 0 and 6. The first document's entry is (0x90, 131072)
// without the flush and (the next container, 0) with it, in both
// libraries' files; the data containers and masked tail payloads are equal
// (at level 6 as expect_same_inflated() compares them; 0x20 is not
// compared: the other library does not count source-0 application texts,
// docs/format-notes.md §8).
TEST(Oracle, DocumentAfterExactFillMatchesReference) {
  BLFX_REQUIRE_REFERENCE(ref);
  BLFX_REQUIRE_EXPECTATIONS(x, ref);
  const auto series = oracle::document_fill_series();
  for (const int level : {0, 6}) {
    for (const bool flush : {false, true}) {
      const std::string tag = std::to_string(level) + (flush ? "_flush" : "");
      SCOPED_TRACE(tag);
      std::vector<md_step> steps;
      for (const auto& e : series) {
        steps.push_back(md_entry(e));
      }
      if (flush) {
        steps.push_back(md_flush());
      }
      steps.push_back(md_document(10, 0x01, 1));
      steps.push_back(md_document(3000, 0x02, 2));
      const std::string theirs = path_of("md_fill_ref_" + tag + ".blf");
      const std::string mine = path_of("md_fill_blfx_" + tag + ".blf");
      ASSERT_NO_FATAL_FAILURE(ref_writes_steps(ref, x.library_width, theirs, level, steps));
      ASSERT_NO_FATAL_FAILURE(blfx_writes_steps(mine, level, steps));
      const auto a = bytes_of_file(mine);
      const auto b = bytes_of_file(theirs);
      if (level == 0) {
        ASSERT_NO_FATAL_FAILURE(expect_same_closing(a, b, false));
      } else {
        ASSERT_NO_FATAL_FAILURE(expect_same_inflated(a, b, false));
      }
      const auto pa = masked_tail_payload(a);
      ASSERT_TRUE(pa.has_value());
      const auto containers = oracle::data_containers(a);
      ASSERT_GE(containers.size(), 2u);
      // The 56-byte version-0 object, then the first version-1 object: its
      // first entry at 56 + 32 + 28.
      ASSERT_GE(pa->size(), 56u + 60u + 32u);
      EXPECT_EQ(blfx::test::read_le(*pa, 116, 8), flush ? containers[1].offset : 0x90u);
      EXPECT_EQ(blfx::test::read_le(*pa, 124, 4), flush ? 0u : 131072u);
    }
  }
}

// 7,000 and 20,000 documents of 8 bytes (a tail of one container, and of
// three), written by both libraries and compared as bytes only: neither
// library reads these files (the other library opens no file of 125
// documents or more, docs/format-notes.md §15). Level 0: 0x48, 0x50, 0x54
// and the masked tail payload equal. Level 6: the same tail containers, in
// number, declared lengths and pads, and 0x50 their sum.
TEST(Oracle, ManyDocumentsTailMatchesReference) {
  BLFX_REQUIRE_REFERENCE(ref);
  BLFX_REQUIRE_EXPECTATIONS(x, ref);
  for (const std::uint32_t n : {7000u, 20000u}) {
    std::vector<md_step> steps;
    for (std::uint32_t i = 0; i < n; ++i) {
      steps.push_back(md_document(8, 0x01, i));
    }
    for (const int level : {0, 6}) {
      const std::string tag = std::to_string(n) + "_" + std::to_string(level);
      SCOPED_TRACE(tag);
      const std::string theirs = path_of("md_many_ref_" + tag + ".blf");
      const std::string mine = path_of("md_many_blfx_" + tag + ".blf");
      ASSERT_NO_FATAL_FAILURE(ref_writes_steps(ref, x.library_width, theirs, level, steps));
      ASSERT_NO_FATAL_FAILURE(blfx_writes_steps(mine, level, steps));
      const auto a = bytes_of_file(mine);
      const auto b = bytes_of_file(theirs);
      if (level == 0) {
        ASSERT_NO_FATAL_FAILURE(expect_same_closing(a, b, true));
        continue;
      }
      const auto region = [](const std::vector<std::byte>& f) {
        const std::uint64_t at = blfx::test::read_le(f, 0x48, 8);
        const std::uint64_t length = blfx::test::read_le(f, 0x50, 4);
        std::vector<std::byte> r(144);
        if (at >= 144 && at <= f.size() && length <= f.size() - at) {
          r.insert(r.end(), f.begin() + static_cast<std::ptrdiff_t>(at),
                   f.begin() + static_cast<std::ptrdiff_t>(at + length));
        }
        return blfx::test::walk_file(r);
      };
      const auto wa = region(a);
      const auto wb = region(b);
      ASSERT_TRUE(wa.clean) << wa.problem;
      ASSERT_TRUE(wb.clean) << wb.problem;
      ASSERT_EQ(wa.containers.size(), wb.containers.size());
      EXPECT_EQ(wa.containers.size(), n == 7000 ? 1u : 3u);
      std::uint64_t sum = 0;
      for (std::size_t i = 0; i < wa.containers.size(); ++i) {
        EXPECT_EQ(wa.containers[i].declared_length, wb.containers[i].declared_length) << i;
        EXPECT_EQ(wa.containers[i].method, wb.containers[i].method) << i;
        EXPECT_EQ(wa.containers[i].pad, wa.containers[i].object_size % 4) << i;
        sum += wa.containers[i].object_size + wa.containers[i].pad;
      }
      EXPECT_EQ(blfx::test::read_le(a, 0x50, 4), sum);
      EXPECT_EQ(blfx::test::read_le(a, 0x20, 4), blfx::test::read_le(b, 0x20, 4));
    }
  }
}

// A level changed mid-file (docs/format-notes.md §8): 3000 CAN messages at
// one level, the level changed, then 3000 more (or none: the change right
// after the last object), 0 to 6 and 6 to 0, through the other library's
// BLSetWriteOptions and blfx's set_compression_level. Every container of
// both files (data, tail and final, walked by hand) has the same method and
// declared length in the same order; compressed bytes are not compared.
TEST(Oracle, LevelChangeMatchesReference) {
  BLFX_REQUIRE_REFERENCE(ref);
  struct shape {
    int from, to;
    std::size_t after;  // objects after the change
  };
  for (const shape& c : {shape{0, 6, 3000}, shape{6, 0, 3000}, shape{0, 6, 0}, shape{6, 0, 0}}) {
    const std::string tag = std::to_string(c.from) + "_" + std::to_string(c.to) + "_" + std::to_string(c.after);
    SCOPED_TRACE(tag);
    const std::string theirs = path_of("level_ref_" + tag + ".blf");
    const std::string mine = path_of("level_blfx_" + tag + ".blf");
    const std::size_t before = 3000;
    {
      handle h(ref, theirs, write_mode);
      ASSERT_TRUE(h.open());
      ASSERT_EQ(ref.set_write_options(h.get(), static_cast<uint32_t>(c.from), 0), 1);
      for (std::size_t i = 0; i < before + c.after; ++i) {
        if (i == before) {
          ASSERT_EQ(ref.set_write_options(h.get(), static_cast<uint32_t>(c.to), 0), 1);
        }
        VBLCANMessage2 m = tail_can(1000000 * (i + 1), static_cast<std::uint32_t>(i));
        ASSERT_EQ(ref.write_object(h.get(), &m.mHeader.mBase), 1) << i;
      }
      if (c.after == 0) {
        ASSERT_EQ(ref.set_write_options(h.get(), static_cast<uint32_t>(c.to), 0), 1);
      }
      ASSERT_EQ(h.close(), 1);
    }
    {
      blfx::writer_options options;
      options.compression_level = c.from;
      auto made = blfx::writer::create(fs::path(mine), options);
      ASSERT_TRUE(made.has_value());
      blfx::writer w = std::move(made).value();
      for (std::size_t i = 0; i < before + c.after; ++i) {
        if (i == before) {
          ASSERT_TRUE(w.set_compression_level(c.to).has_value());
        }
        const VBLCANMessage2 m = tail_can(1000000 * (i + 1), static_cast<std::uint32_t>(i));
        std::vector<std::byte> b(sizeof m);
        std::memcpy(b.data(), &m, sizeof m);
        ASSERT_TRUE(w.write(blfx::object_view::from_bytes(b).value()).has_value()) << i;
      }
      if (c.after == 0) {
        ASSERT_TRUE(w.set_compression_level(c.to).has_value());
      }
      ASSERT_TRUE(w.close().has_value());
    }
    const auto a = blfx::test::walk_file(bytes_of_file(mine));
    const auto b = blfx::test::walk_file(bytes_of_file(theirs));
    ASSERT_TRUE(a.clean) << a.problem;
    ASSERT_TRUE(b.clean) << b.problem;
    ASSERT_EQ(a.containers.size(), b.containers.size());
    for (std::size_t i = 0; i < a.containers.size(); ++i) {
      EXPECT_EQ(a.containers[i].method, b.containers[i].method) << i;
      EXPECT_EQ(a.containers[i].declared_length, b.containers[i].declared_length) << i;
    }
  }
}

// A level change right after an exact fill (docs/format-notes.md §8, a
// known difference): the 1000 objects of exact_fill_series() fill the
// first data container exactly, the level is changed A -> B, then the 10
// CAN messages. The other library holds the full container and compresses
// it at B when it writes it; blfx wrote it at once at A. Container 0's
// method is the writer's level then (stored at 0, zlib otherwise), every
// later container is at B in both, and the declared lengths are equal.
// With the level set back to A before the next write, every container has
// the same method in both files.
TEST(Oracle, LevelChangeAfterExactFill) {
  BLFX_REQUIRE_REFERENCE(ref);
  BLFX_REQUIRE_EXPECTATIONS(x, ref);
  const auto series = oracle::exact_fill_series();
  ASSERT_GT(series.size(), 1000u);
  const auto method_of = [](int level) -> std::uint16_t { return level == 0 ? 0 : 2; };
  for (const auto& [from, to] : {std::pair<int, int>{0, 6}, {6, 0}}) {
    for (const bool back : {false, true}) {
      const std::string tag = std::to_string(from) + "_" + std::to_string(to) + (back ? "_back" : "");
      SCOPED_TRACE(tag);
      const std::string theirs = path_of("fill_level_ref_" + tag + ".blf");
      const std::string mine = path_of("fill_level_blfx_" + tag + ".blf");
      {
        handle h(ref, theirs, write_mode);
        ASSERT_TRUE(h.open());
        ASSERT_EQ(ref.set_write_options(h.get(), static_cast<uint32_t>(from), 0), 1);
        for (std::size_t i = 0; i < series.size(); ++i) {
          oracle::memory_form m = oracle::to_memory(series[i], x.library_width);
          ASSERT_EQ(ref.write_object(h.get(), object_of(m)), 1) << series[i].name;
          if (i + 1 == 1000) {
            ASSERT_EQ(ref.set_write_options(h.get(), static_cast<uint32_t>(to), 0), 1);
            if (back) {
              ASSERT_EQ(ref.set_write_options(h.get(), static_cast<uint32_t>(from), 0), 1);
            }
          }
        }
        ASSERT_EQ(h.close(), 1);
      }
      {
        blfx::writer_options options;
        options.compression_level = from;
        auto made = blfx::writer::create(fs::path(mine), options);
        ASSERT_TRUE(made.has_value());
        blfx::writer w = std::move(made).value();
        for (std::size_t i = 0; i < series.size(); ++i) {
          ASSERT_TRUE(w.write(blfx::object_view::from_bytes(series[i].bytes).value()).has_value());
          if (i + 1 == 1000) {
            ASSERT_TRUE(w.set_compression_level(to).has_value());
            if (back) {
              ASSERT_TRUE(w.set_compression_level(from).has_value());
            }
          }
        }
        ASSERT_TRUE(w.close().has_value());
      }
      const auto a = blfx::test::walk_file(bytes_of_file(mine));
      const auto b = blfx::test::walk_file(bytes_of_file(theirs));
      ASSERT_TRUE(a.clean) << a.problem;
      ASSERT_TRUE(b.clean) << b.problem;
      ASSERT_EQ(a.containers.size(), b.containers.size());
      ASSERT_GE(a.containers.size(), 2u);
      EXPECT_EQ(a.containers[0].declared_length, 131072u);
      const int last = back ? from : to;
      EXPECT_EQ(a.containers[0].method, method_of(from));
      EXPECT_EQ(b.containers[0].method, method_of(last));
      for (std::size_t i = 0; i < a.containers.size(); ++i) {
        EXPECT_EQ(a.containers[i].declared_length, b.containers[i].declared_length) << i;
        if (i > 0) {
          EXPECT_EQ(a.containers[i].method, method_of(last)) << i;
          EXPECT_EQ(b.containers[i].method, method_of(last)) << i;
        }
      }
    }
  }
}

namespace {

// The documents blfx's BLEnumMetadata lists in the file at `path`, and its
// return value.
std::vector<enumerated_document> own_documents(const std::string& path, std::int32_t* result = nullptr) {
  std::vector<enumerated_document> out;
  handle h(own(), path, read_mode);
  if (!h.open()) {
    ADD_FAILURE() << "blfx cannot open " << path;
    return out;
  }
  const std::int32_t r = own().enum_metadata(h.get(), collect_document, &out);
  if (result != nullptr) {
    *result = r;
  }
  return out;
}

void expect_same_documents(const std::vector<enumerated_document>& a, const std::vector<enumerated_document>& b) {
  ASSERT_EQ(a.size(), b.size());
  for (std::size_t i = 0; i < a.size(); ++i) {
    EXPECT_EQ(a[i].type, b[i].type) << i;
    EXPECT_TRUE(a[i].bytes == b[i].bytes) << i;
  }
}

void save_bytes(const std::string& path, const std::vector<std::byte>& bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

// The offset in `file` of the tail's first version-1 type-115 object (a
// stored tail container), or 0.
std::uint64_t first_version_one(const std::vector<std::byte>& file) {
  const std::uint64_t tail = blfx::test::read_le(file, 0x48, 8);
  const std::uint64_t length = blfx::test::read_le(file, 0x50, 4);
  std::uint64_t at = tail + 32;
  while (at + 32 <= tail + length && at + 32 <= file.size()) {
    const std::uint64_t osz = blfx::test::read_le(file, at + 8, 4);
    if (osz < 32) {
      return 0;
    }
    if (blfx::test::read_le(file, at + 12, 4) == 115 && blfx::test::read_le(file, at + 22, 2) == 1) {
      return at;
    }
    at += osz;
  }
  return 0;
}

}  // namespace

// blfx enumerates documents of 2049, 6000 and 2^24 - 1 bytes the other
// library wrote in chunks, with that library's callbacks (docs/format-notes.md
// §12.1, §15).
TEST(Oracle, OwnEnumerationOfReferenceDocuments) {
  BLFX_REQUIRE_REFERENCE(ref);
  BLFX_REQUIRE_EXPECTATIONS(x, ref);
  const std::vector<md_step> steps = {md_can(1000000, 1), md_document(2049, 0x01, 1), md_document(6000, 0x02, 2),
                                      md_document((std::size_t{1} << 24) - 1, 0x03, 3), md_can(2000000, 2)};
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    const std::string theirs = path_of("md_enum_ref_" + std::to_string(level) + ".blf");
    ASSERT_NO_FATAL_FAILURE(ref_writes_steps(ref, x.library_width, theirs, level, steps));
    const auto expected = reference_documents(ref, theirs);
    ASSERT_EQ(expected.size(), 3u);
    std::int32_t r = 0;
    const auto got = own_documents(theirs, &r);
    EXPECT_EQ(r, 1);
    ASSERT_NO_FATAL_FAILURE(expect_same_documents(got, expected));
  }
}

// The leading run (docs/format-notes.md §15): the other library's [doc][doc]
// file with its tail cut (0x48..0x57 zeroed) and with an empty version-1
// list, and synthetic [app2][app0][app2'][CAN] files without a tail and
// with an empty list: the same callbacks from both libraries.
TEST(Oracle, LeadingRunMatchesReference) {
  BLFX_REQUIRE_REFERENCE(ref);
  BLFX_REQUIRE_EXPECTATIONS(x, ref);
  std::vector<std::pair<std::string, std::vector<std::byte>>> files;
  {
    const std::string theirs = path_of("md_lead_ref.blf");
    ASSERT_NO_FATAL_FAILURE(
        ref_writes_steps(ref, x.library_width, theirs, 0, {md_document(40, 0x01, 1), md_document(50, 0x02, 2)}));
    const auto file = bytes_of_file(theirs);
    auto cut = file;
    std::fill(cut.begin() + 0x48, cut.begin() + 0x58, std::byte{0});
    files.emplace_back("cut", cut);
    auto empty = file;
    const std::uint64_t v1 = first_version_one(empty);
    ASSERT_NE(v1, 0u);
    empty[static_cast<std::size_t>(v1) + 46] = std::byte{12};
    empty[static_cast<std::size_t>(v1) + 47] = std::byte{0};
    files.emplace_back("empty_list", empty);
  }
  for (const bool with_tail : {false, true}) {
    blfx::test::object_options o;
    o.flags = 0;
    o.timestamp = 0;
    std::vector<std::byte> stream;
    for (const std::uint32_t source : {2u, 0u, 2u}) {
      std::vector<std::byte> chunk = blfx::test::make_object(65, 48 + 16, source + 1, o);
      std::fill(chunk.begin() + 32, chunk.begin() + 48, std::byte{0});
      chunk[32] = static_cast<std::byte>(source);
      chunk[36] = std::byte{16};
      chunk[39] = std::byte{1};
      chunk[40] = std::byte{16};
      blfx::test::append(stream, chunk);
    }
    const VBLCANMessage2 m = tail_can(3000000, 3);
    std::vector<std::byte> can(sizeof m);
    std::memcpy(can.data(), &m, sizeof m);
    blfx::test::append(stream, can);
    blfx::test::blf_builder b;
    b.container(stream);
    if (with_tail) {
      std::vector<std::byte> tail = blfx::test::make_object(115, 56, 1);
      std::fill(tail.begin() + 32, tail.end(), std::byte{0});
      tail[46] = std::byte{8};
      tail[48] = std::byte{8};
      tail[50] = std::byte{24};
      blfx::test::object_options v;
      v.object_version = 1;
      v.flags = 0;
      std::vector<std::byte> list = blfx::test::make_object(115, 60, 2, v);
      std::fill(list.begin() + 32, list.end(), std::byte{0});
      list[46] = std::byte{12};
      list[48] = std::byte{12};
      list[56] = std::byte{16};
      blfx::test::append(tail, list);
      b.add_tail_container(tail);
      b.set_tail_pointers();
    }
    files.emplace_back(with_tail ? "apps_empty_list" : "apps_no_tail", b.bytes());
  }
  for (const auto& [name, file] : files) {
    SCOPED_TRACE(name);
    const std::string path = path_of("md_lead_" + name + ".blf");
    save_bytes(path, file);
    const auto expected = reference_documents(ref, path);
    std::int32_t r = 0;
    const auto got = own_documents(path, &r);
    EXPECT_EQ(r, 1);
    ASSERT_NO_FATAL_FAILURE(expect_same_documents(got, expected));
  }
}

// blfx enumerates the other library's exact-fill files, whose first entry
// is (0x90, 131072) (the payload's length: the next container's first
// byte; docs/format-notes.md §15), as that library does.
TEST(Oracle, OwnEnumerationAfterExactFill) {
  BLFX_REQUIRE_REFERENCE(ref);
  BLFX_REQUIRE_EXPECTATIONS(x, ref);
  const auto series = oracle::document_fill_series();
  for (const int level : {0, 6}) {
    SCOPED_TRACE(level);
    std::vector<md_step> steps;
    for (const auto& e : series) {
      steps.push_back(md_entry(e));
    }
    steps.push_back(md_document(10, 0x01, 1));
    steps.push_back(md_document(3000, 0x02, 2));
    const std::string theirs = path_of("md_fill_enum_ref_" + std::to_string(level) + ".blf");
    ASSERT_NO_FATAL_FAILURE(ref_writes_steps(ref, x.library_width, theirs, level, steps));
    const auto expected = reference_documents(ref, theirs);
    ASSERT_EQ(expected.size(), 2u);
    const auto got = own_documents(theirs);
    ASSERT_NO_FATAL_FAILURE(expect_same_documents(got, expected));
  }
}

// The other library's document file with its entry edited
// (docs/format-notes.md §15): the entry as written gives the document in
// both libraries; one byte past it, and past the payload's length, give no
// document in blfx, BLEnumMetadata still 1 and for_each_metadata no error.
TEST(Oracle, EditedEntryRefused) {
  BLFX_REQUIRE_REFERENCE(ref);
  BLFX_REQUIRE_EXPECTATIONS(x, ref);
  const std::string theirs = path_of("md_edit_ref.blf");
  ASSERT_NO_FATAL_FAILURE(ref_writes_steps(ref, x.library_width, theirs, 0,
                                           {md_can(1000000, 1), md_can(2000000, 2), md_document(77, 0x05, 1),
                                            md_can(3000000, 3)}));
  const auto file = bytes_of_file(theirs);
  const std::uint64_t v1 = first_version_one(file);
  ASSERT_NE(v1, 0u);
  const std::uint64_t container = blfx::test::read_le(file, v1 + 60, 8);
  const std::uint64_t offset = blfx::test::read_le(file, v1 + 68, 4);
  const std::uint64_t payload = blfx::test::read_le(file, container + 24, 4);
  {
    const auto expected = reference_documents(ref, theirs);
    ASSERT_EQ(expected.size(), 1u);
    ASSERT_NO_FATAL_FAILURE(expect_same_documents(own_documents(theirs), expected));
  }
  for (const std::uint64_t edited : {offset + 1, payload + 1}) {
    SCOPED_TRACE(edited);
    auto changed = file;
    for (int i = 0; i < 4; ++i) {
      changed[static_cast<std::size_t>(v1) + 68 + static_cast<std::size_t>(i)] = static_cast<std::byte>((edited >> (8 * i)) & 0xFF);
    }
    const std::string path = path_of("md_edit_" + std::to_string(edited) + ".blf");
    save_bytes(path, changed);
    std::int32_t r = 0;
    EXPECT_EQ(own_documents(path, &r).size(), 0u);
    EXPECT_EQ(r, 1);
    std::size_t n = 0;
    const auto e = blfx::for_each_metadata(fs::path(path), [&](const blfx::metadata_document&) {
      ++n;
      return true;
    });
    EXPECT_TRUE(e.has_value());
    EXPECT_EQ(n, 0u);
  }
}

// End-of-container entries in a file the other library wrote, [CAN x 10]
// [flush][document] (docs/format-notes.md §15): the entry edited to (A,
// A's payload length), A the first data container, names the next
// container's first byte and gives the document in blfx; (B, B's payload
// length), B the document's container with no data container after it,
// gives none. BLEnumMetadata returns 1 and for_each_metadata no error.
TEST(Oracle, EndOfContainerEntries) {
  BLFX_REQUIRE_REFERENCE(ref);
  BLFX_REQUIRE_EXPECTATIONS(x, ref);
  std::vector<md_step> steps;
  for (std::uint32_t i = 0; i < 10; ++i) {
    steps.push_back(md_can((i + 1) * 1000000ull, i + 1));
  }
  steps.push_back(md_flush());
  steps.push_back(md_document(90, 0x01, 1));
  const std::string theirs = path_of("md_eoc_ref.blf");
  ASSERT_NO_FATAL_FAILURE(ref_writes_steps(ref, x.library_width, theirs, 0, steps));
  const auto file = bytes_of_file(theirs);
  const auto expected = reference_documents(ref, theirs);
  ASSERT_EQ(expected.size(), 1u);
  const std::uint64_t v1 = first_version_one(file);
  ASSERT_NE(v1, 0u);
  const auto containers = oracle::data_containers(file);
  ASSERT_EQ(containers.size(), 2u);
  const std::uint64_t a = containers[0].offset;
  const std::uint64_t b = containers[1].offset;
  ASSERT_EQ(blfx::test::read_le(file, v1 + 60, 8), b);
  struct edit {
    std::uint64_t container;
    std::uint64_t offset;
    bool document;
  };
  for (const edit& e : {edit{a, containers[0].payload, true}, edit{b, containers[1].payload, false}}) {
    SCOPED_TRACE(std::to_string(e.container) + ", " + std::to_string(e.offset));
    auto changed = file;
    for (int i = 0; i < 8; ++i) {
      changed[static_cast<std::size_t>(v1) + 60 + static_cast<std::size_t>(i)] =
          static_cast<std::byte>((e.container >> (8 * i)) & 0xFF);
    }
    for (int i = 0; i < 4; ++i) {
      changed[static_cast<std::size_t>(v1) + 68 + static_cast<std::size_t>(i)] =
          static_cast<std::byte>((e.offset >> (8 * i)) & 0xFF);
    }
    const std::string path = path_of("md_eoc_" + std::to_string(e.container) + ".blf");
    save_bytes(path, changed);
    std::int32_t r = 0;
    const auto got = own_documents(path, &r);
    EXPECT_EQ(r, 1);
    if (e.document) {
      ASSERT_NO_FATAL_FAILURE(expect_same_documents(got, expected));
    } else {
      EXPECT_EQ(got.size(), 0u);
    }
    const auto cpp = blfx::for_each_metadata(fs::path(path), [](const blfx::metadata_document&) { return true; });
    EXPECT_TRUE(cpp.has_value());
  }
}

namespace {

// The comment attributes one library's C getters list for the file at
// `path`: the names by index, then each name's value (asked by name).
struct attribute_listing {
  std::vector<std::wstring> names;
  std::vector<std::wstring> values;
  bool ok = false;
};

attribute_listing list_attributes(const api& a, const std::string& path) {
  attribute_listing out;
  handle h(a, path, read_mode);
  if (!h.open()) {
    ADD_FAILURE() << "cannot open " << path;
    return out;
  }
  uint32_t count = 0;
  if (a.get_num_comment_attributes(h.get(), &count) != 1 || count > 64) {
    ADD_FAILURE() << "the attribute count failed or is above 64: " << count;
    return out;
  }
  constexpr std::size_t units = 64;
  for (uint32_t i = 0; i < count; ++i) {
    std::vector<wchar_t> b(units, L'\0');
    uint32_t size = units * sizeof(wchar_t);
    if (a.get_comment_attribute_name(h.get(), i, b.data(), &size) != 1) {
      ADD_FAILURE() << "name " << i << " not given";
      return out;
    }
    out.names.emplace_back(b.data());
  }
  for (const std::wstring& name : out.names) {
    std::vector<wchar_t> b(units, L'\0');
    uint32_t size = units * sizeof(wchar_t);
    if (a.get_comment_attribute_string(h.get(), name.c_str(), b.data(), &size) != 1) {
      ADD_FAILURE() << "a listed name's value not given";
      return out;
    }
    out.values.emplace_back(b.data());
  }
  out.ok = true;
  return out;
}

// The other library writes a level-0 file with one CAN message and the
// attributes set in the order given.
void ref_writes_attributes(const api& ref, const std::string& path,
                           const std::vector<std::pair<std::wstring, std::wstring>>& sets) {
  const object_entry can = oracle::end_of_container_series().front();
  handle h(ref, path, write_mode);
  ASSERT_TRUE(h.open());
  ASSERT_EQ(ref.set_write_options(h.get(), 0, 0), 1);
  oracle::memory_form m = oracle::to_memory(can, 2);
  ASSERT_EQ(ref.write_object(h.get(), object_of(m)), 1);
  for (const auto& [name, value] : sets) {
    ASSERT_EQ(ref.set_comment_attribute_string(h.get(), name.c_str(), value.c_str()), 1);
  }
  ASSERT_EQ(h.close(), 1);
}

}  // namespace

// The attribute order (docs/format-notes.md §15): blfx's getters list the
// other library's own files as that library does (the count, the names by
// index, each name's value), for attributes set as Zeta, Alpha, Mid; as b,
// B, a, A, _, 1, ab, Ab; the same name twice and three times; and names
// U+FF01, U+1F600, U+E000, U+D7FF, Z. For the last, a library writing
// 4-byte text orders by code point where blfx keeps UTF-16 order (a
// documented difference): there only the names and values are compared,
// not their order. Then the test edits a level-0 file of four attributes
// of equal size (Alfa, Beta, Mida, Zeta, values 1 to 4): the objects in
// reverse order, and the first object's name overwritten with the last's
// (two objects named Zeta): both libraries list each edited file alike.
TEST(Oracle, AttributeOrderMatchesReference) {
  BLFX_REQUIRE_REFERENCE(ref);
  BLFX_REQUIRE_EXPECTATIONS(x, ref);
  using sets = std::vector<std::pair<std::wstring, std::wstring>>;
  struct order_case {
    std::string name;
    sets attributes;
    bool code_point_differs;  // above U+FFFF mixed with U+E000..U+FFFF
  };
  const std::vector<order_case> cases = {
      {"zam", {{L"Zeta", L"1"}, {L"Alpha", L"2"}, {L"Mid", L"3"}}, false},
      {"case",
       {{L"b", L"1"}, {L"B", L"2"}, {L"a", L"3"}, {L"A", L"4"}, {L"_", L"5"}, {L"1", L"6"}, {L"ab", L"7"},
        {L"Ab", L"8"}},
       false},
      {"twice", {{L"N", L"A"}, {L"N", L"BB"}, {L"M", L"x"}, {L"N", L"CCC"}}, false},
      {"wide", {{L"\uFF01", L"1"}, {L"\U0001F600", L"2"}, {L"\uE000", L"3"}, {L"\uD7FF", L"4"}, {L"Z", L"5"}}, true},
  };
  for (const order_case& c : cases) {
    SCOPED_TRACE(c.name);
    const std::string path = path_of("attr_order_" + c.name + ".blf");
    ASSERT_NO_FATAL_FAILURE(ref_writes_attributes(ref, path, c.attributes));
    const attribute_listing theirs = list_attributes(ref, path);
    const attribute_listing mine = list_attributes(own(), path);
    ASSERT_TRUE(theirs.ok && mine.ok);
    if (c.code_point_differs && x.library_width == 4) {
      std::map<std::wstring, std::wstring> a;
      std::map<std::wstring, std::wstring> b;
      for (std::size_t i = 0; i < theirs.names.size(); ++i) {
        a[theirs.names[i]] = theirs.values[i];
      }
      for (std::size_t i = 0; i < mine.names.size(); ++i) {
        b[mine.names[i]] = mine.values[i];
      }
      EXPECT_EQ(mine.names.size(), theirs.names.size());
      EXPECT_EQ(b, a);
      continue;
    }
    EXPECT_EQ(mine.names, theirs.names);
    EXPECT_EQ(mine.values, theirs.values);
  }

  // The edited files.
  const std::string base = path_of("attr_order_edit.blf");
  ASSERT_NO_FATAL_FAILURE(
      ref_writes_attributes(ref, base, {{L"Zeta", L"4"}, {L"Mida", L"3"}, {L"Beta", L"2"}, {L"Alfa", L"1"}}));
  const std::vector<std::byte> file = bytes_of_file(base);
  ASSERT_GE(file.size(), 144u);
  const std::uint64_t final_at = blfx::test::read_le(file, 0x48, 8) + blfx::test::read_le(file, 0x50, 4);
  const std::uint64_t final_length = blfx::test::read_le(file, 0x54, 4);
  ASSERT_EQ(final_at + final_length, file.size());
  ASSERT_GE(final_length, 32u + 48u);
  // One stored container: its size field (+8) is 32 + the payload.
  const std::uint64_t container_size = blfx::test::read_le(file, final_at + 8, 4);
  const std::size_t payload_at = static_cast<std::size_t>(final_at) + 32;
  const std::uint64_t first_size = blfx::test::read_le(file, payload_at + 8, 4);
  const std::size_t chunk = static_cast<std::size_t>(first_size + first_size % 4);
  ASSERT_EQ(container_size - 32, 4 * chunk) << "not one stored container of four equal attribute objects";
  const std::size_t name_bytes = 4 * static_cast<std::size_t>(x.library_width);
  std::vector<std::vector<std::byte>> chunks;
  for (std::size_t k = 0; k < 4; ++k) {
    const auto from = file.begin() + static_cast<std::ptrdiff_t>(payload_at + k * chunk);
    chunks.emplace_back(from, from + static_cast<std::ptrdiff_t>(chunk));
    ASSERT_EQ(blfx::test::read_le(file, payload_at + k * chunk + 8, 4), first_size);
    ASSERT_EQ(blfx::test::read_le(file, payload_at + k * chunk + 12, 4), 65u);
  }
  const auto rebuilt = [&](const std::vector<std::vector<std::byte>>& order) {
    std::vector<std::byte> out(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(payload_at));
    for (const auto& c : order) {
      out.insert(out.end(), c.begin(), c.end());
    }
    out.insert(out.end(), file.begin() + static_cast<std::ptrdiff_t>(payload_at + 4 * chunk), file.end());
    return out;
  };
  std::vector<std::vector<std::byte>> reversed(chunks.rbegin(), chunks.rend());
  std::vector<std::vector<std::byte>> renamed = chunks;
  std::copy(chunks[3].begin() + 48, chunks[3].begin() + 48 + static_cast<std::ptrdiff_t>(name_bytes),
            renamed[0].begin() + 48);
  int n = 0;
  for (const auto& edited : {rebuilt(reversed), rebuilt(renamed)}) {
    SCOPED_TRACE(n);
    const std::string path = path_of("attr_order_edit_" + std::to_string(n++) + ".blf");
    save_bytes(path, edited);
    const attribute_listing theirs = list_attributes(ref, path);
    const attribute_listing mine = list_attributes(own(), path);
    ASSERT_TRUE(theirs.ok && mine.ok);
    EXPECT_EQ(mine.names, theirs.names);
    EXPECT_EQ(mine.values, theirs.values);
  }
}

namespace {

// The comment attributes a handle `h` of library `a` lists: the names by
// index, then each name's value by name (as list_attributes, on a handle
// already open, a write handle included).
attribute_listing list_handle(const api& a, BLHANDLE h) {
  attribute_listing out;
  uint32_t count = 0;
  if (a.get_num_comment_attributes(h, &count) != 1 || count > 64) {
    ADD_FAILURE() << "the attribute count failed or is above 64: " << count;
    return out;
  }
  constexpr std::size_t units = 64;
  for (uint32_t i = 0; i < count; ++i) {
    std::vector<wchar_t> b(units, L'\0');
    uint32_t size = units * sizeof(wchar_t);
    if (a.get_comment_attribute_name(h, i, b.data(), &size) != 1) {
      ADD_FAILURE() << "name " << i << " not given";
      return out;
    }
    out.names.emplace_back(b.data());
  }
  for (const std::wstring& name : out.names) {
    std::vector<wchar_t> b(units, L'\0');
    uint32_t size = units * sizeof(wchar_t);
    if (a.get_comment_attribute_string(h, name.c_str(), b.data(), &size) != 1) {
      ADD_FAILURE() << "a listed name's value not given";
      return out;
    }
    out.values.emplace_back(b.data());
  }
  out.ok = true;
  return out;
}

// The final region's payload of a level-0 file whose final region is one
// container, each attribute object's +44..+47 (unspecified in the other
// library's files) set to 0.
std::vector<std::byte> masked_final_payload(const std::vector<std::byte>& file) {
  const std::uint64_t final_at = blfx::test::read_le(file, 0x48, 8) + blfx::test::read_le(file, 0x50, 4);
  EXPECT_LE(final_at + 32, file.size());
  if (final_at + 32 > file.size()) {
    return {};
  }
  const std::uint64_t length = blfx::test::read_le(file, final_at + 24, 4);
  EXPECT_LE(final_at + 32 + length, file.size());
  if (final_at + 32 + length > file.size()) {
    return {};
  }
  const auto from = file.begin() + static_cast<std::ptrdiff_t>(final_at + 32);
  std::vector<std::byte> payload(from, from + static_cast<std::ptrdiff_t>(length));
  std::size_t at = 0;
  while (at + 48 <= payload.size()) {
    const auto size = static_cast<std::size_t>(blfx::test::read_le(payload, at + 8, 4));
    if (size < 48) {
      ADD_FAILURE() << "an attribute object of " << size << " bytes";
      break;
    }
    std::fill(payload.begin() + static_cast<std::ptrdiff_t>(at + 44),
              payload.begin() + static_cast<std::ptrdiff_t>(at + 48), std::byte{0});
    at += size + size % 4;
  }
  return payload;
}

// blfx's C++ writer writes a level-0 file with no object and the attributes
// set in the order given, at `width`.
void cpp_writes_attributes(const std::string& path, int width,
                           const std::vector<std::pair<std::wstring, std::wstring>>& sets) {
  blfx::writer_options options;
  options.compression_level = 0;
  options.wide_char_width = width;
  auto made = blfx::writer::create(fs::path(path), options);
  ASSERT_TRUE(made.has_value()) << made.error().message;
  blfx::writer w = std::move(made).value();
  const auto utf16 = [](const std::wstring& text) {
    std::u16string out;
    for (const wchar_t c : text) {
      const auto u = static_cast<std::uint32_t>(c);
      if (u > 0xFFFF) {
        out.push_back(static_cast<char16_t>(0xD800 + ((u - 0x10000) >> 10)));
        out.push_back(static_cast<char16_t>(0xDC00 + ((u - 0x10000) & 0x3FF)));
      } else {
        out.push_back(static_cast<char16_t>(u));
      }
    }
    return out;
  };
  for (const auto& [name, value] : sets) {
    const auto r = w.set_comment_attribute(utf16(name), utf16(value));
    ASSERT_TRUE(r.has_value()) << r.error().message;
  }
  const auto closed = w.close();
  ASSERT_TRUE(closed.has_value()) << closed.error().message;
}

}  // namespace

// Comment attributes blfx writes (docs/format-notes.md §15, §18), each case
// set by both libraries in the same order ("N1" = "V1" and "Name2" =
// "Value-2"; the same name twice and three times; Zeta, Alpha, Mid; b, B,
// a, A, _, 1, ab, Ab; an empty name and an empty value): the other library
// lists blfx's file (written through blfx's C interface, at 2-byte width;
// and through its C++ writer at the other library's width) as it lists its
// own; with 2-byte text, the final region's payload equals the other
// library's (+44..+47 masked); before the close, blfx's getters on its
// write handle give what the other library's give on its own; and a set on
// a read handle of the other library's file gives both libraries the same
// list, the file unchanged.
TEST(Oracle, AttributesWrittenMatchReference) {
  BLFX_REQUIRE_REFERENCE(ref);
  BLFX_REQUIRE_EXPECTATIONS(x, ref);
  using sets = std::vector<std::pair<std::wstring, std::wstring>>;
  const std::vector<std::pair<std::string, sets>> cases = {
      {"two", {{L"N1", L"V1"}, {L"Name2", L"Value-2"}}},
      {"twice", {{L"N", L"A"}, {L"N", L"BB"}}},
      {"thrice", {{L"N", L"A"}, {L"M", L"x"}, {L"N", L"BB"}, {L"N", L"CCC"}}},
      {"zam", {{L"Zeta", L"1"}, {L"Alpha", L"2"}, {L"Mid", L"3"}}},
      {"case",
       {{L"b", L"1"}, {L"B", L"2"}, {L"a", L"3"}, {L"A", L"4"}, {L"_", L"5"}, {L"1", L"6"}, {L"ab", L"7"},
        {L"Ab", L"8"}}},
      {"empty", {{L"", L"v"}, {L"n", L""}}},
      {"both_empty", {{L"", L""}}},
  };
  const auto write_with = [](const api& a, const std::string& path, const sets& attributes,
                             attribute_listing* before_close) {
    const object_entry can = oracle::end_of_container_series().front();
    handle h(a, path, write_mode);
    ASSERT_TRUE(h.open());
    ASSERT_EQ(a.set_write_options(h.get(), 0, 0), 1);
    oracle::memory_form m = oracle::to_memory(can, 2);
    ASSERT_EQ(a.write_object(h.get(), object_of(m)), 1);
    for (const auto& [name, value] : attributes) {
      ASSERT_EQ(a.set_comment_attribute_string(h.get(), name.c_str(), value.c_str()), 1);
    }
    *before_close = list_handle(a, h.get());
    ASSERT_EQ(h.close(), 1);
  };
  for (const auto& [name, attributes] : cases) {
    SCOPED_TRACE(name);
    const std::string theirs_path = path_of("attr_write_ref_" + name + ".blf");
    attribute_listing theirs_before;
    ASSERT_NO_FATAL_FAILURE(write_with(ref, theirs_path, attributes, &theirs_before));
    const attribute_listing theirs = list_attributes(ref, theirs_path);
    ASSERT_TRUE(theirs.ok && theirs_before.ok);
    EXPECT_EQ(theirs_before.names, theirs.names);
    EXPECT_EQ(theirs_before.values, theirs.values);

    // blfx's C interface: 2-byte text, which the other library reads only
    // where it reads 2-byte text.
    if (x.library_width == 2) {
      const std::string mine_path = path_of("attr_write_own_" + name + ".blf");
      attribute_listing mine_before;
      ASSERT_NO_FATAL_FAILURE(write_with(own(), mine_path, attributes, &mine_before));
      EXPECT_EQ(mine_before.names, theirs_before.names);
      EXPECT_EQ(mine_before.values, theirs_before.values);
      const attribute_listing read_by_them = list_attributes(ref, mine_path);
      ASSERT_TRUE(read_by_them.ok);
      EXPECT_EQ(read_by_them.names, theirs.names);
      EXPECT_EQ(read_by_them.values, theirs.values);
      EXPECT_EQ(masked_final_payload(bytes_of_file(mine_path)), masked_final_payload(bytes_of_file(theirs_path)));
    }

    // blfx's C++ writer at the other library's width.
    const std::string cpp_path = path_of("attr_write_cpp_" + name + ".blf");
    ASSERT_NO_FATAL_FAILURE(cpp_writes_attributes(cpp_path, x.library_width, attributes));
    const attribute_listing cpp = list_attributes(ref, cpp_path);
    ASSERT_TRUE(cpp.ok);
    EXPECT_EQ(cpp.names, theirs.names);
    EXPECT_EQ(cpp.values, theirs.values);

    // A set on a read handle of the other library's file: both list the
    // same, and the file is unchanged.
    const std::vector<std::byte> file = bytes_of_file(theirs_path);
    attribute_listing set_by[2];
    int k = 0;
    for (const api* a : {&ref, &own()}) {
      handle h(*a, theirs_path, read_mode);
      ASSERT_TRUE(h.open());
      ASSERT_EQ(a->set_comment_attribute_string(h.get(), L"Ma", L"set"), 1);
      ASSERT_EQ(a->set_comment_attribute_string(h.get(), attributes.front().first.c_str(), L"replaced"), 1);
      set_by[k++] = list_handle(*a, h.get());
      ASSERT_EQ(h.close(), 1);
    }
    ASSERT_TRUE(set_by[0].ok && set_by[1].ok);
    EXPECT_EQ(set_by[1].names, set_by[0].names);
    EXPECT_EQ(set_by[1].values, set_by[0].values);
    EXPECT_EQ(bytes_of_file(theirs_path), file);
  }
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  const int result = RUN_ALL_TESTS();
  if (created_dir != nullptr) {
    std::error_code ec;
    fs::remove_all(*created_dir, ec);
    if (ec) {
      std::cerr << "cannot remove " << created_dir->string() << ": " << ec.message() << '\n';
    }
  }
  return result;
}
