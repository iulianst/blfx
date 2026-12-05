// The structure check over real logs (local only; off by default, refused in
// CI, never installed or released). The directory is named at run time by
// the environment variable BLFX_REALFILE_DIR; every file there whose name
// ends in .blf (any case; not recursive) is checked, in name order, and
// named in the output only by its ordinal (#1, #2, ...).
//
// For every file:
// - the file header: "LOGG" and header length 144; when the file length
//   (0x10) is not zero, it equals the file's size (0 marks a file whose
//   writer did not close it); when the tail offset
//   (0x48) is not zero, 0x48 + 0x50 + 0x54 equals the file's size and the
//   tail container (and, when 0x54 is not zero, the final container) starts
//   on a container boundary (docs/format-notes.md §2, §15);
// - the containers, walked from 144 by their headers alone: "LOBJ", header
//   size 16, header version 1, type 10, an object size of at least 32 inside
//   the file, +18 and +20 zero, method 0 or 2, a stored payload's length
//   field equal to the object size - 32, and the next container right after
//   the osz mod 4 pad; a closed file ends exactly after its last pad, a file
//   whose writer did not close it may end inside that pad
//   (docs/format-notes.md §4);
// - every object, the closing tail's included, read in strict mode: none
//   read with its inner pad off (object_flags::padding_anomaly,
//   docs/format-notes.md §7), and every object of a type blfx decodes is
//   decoded and encoded back to its exact bytes, with one wide character
//   width and one CAN FD 64 form for the whole file (a file holds one of
//   each; the decode does not record which, docs/format-notes.md §13, §14):
//   the forms every object so far encodes back under are kept, and an
//   object that encodes back under none of them fails; a closing tail's
//   comment attributes with their unspecified bytes +44 to +47 left out
//   (docs/format-notes.md §11, §15). A tail the reader does not take as one
//   (0x48 zero, or a version field below 4010600, docs/format-notes.md §15)
//   is read as data, so its comment attributes are compared whole and their
//   bytes +44 to +47 may give a false FAIL;
// - a copy written with blfx (blfx::copy) to a directory of the run's own
//   under the system's temporary directory, read back object by object
//   beside the original and compared byte for byte, then deleted.
//
// A copy of a real log is as confidential as the log: the run's directory
// must lie outside the source and build trees (checked first), is created
// readable by its owner only (mode 0700 on POSIX; on Windows the per-user
// temporary directory's own access), each copy is deleted as soon as it has
// been read back, pass or fail, and the directory is removed when the test
// ends. A run that was killed cannot remove its directory, so every run,
// once its own directory passes the checks, removes the run directories
// (blfx_realfile_<digits>_<digits>, real directories, never a link) that
// earlier runs of the same user left in the temporary directory (POSIX: owned
// by the effective user; Windows: only when the temporary directory lies in
// the user's %LOCALAPPDATA%). A run started while another of the same user
// is running removes that run's directory, which then fails.
//
// Output (the only log): lines starting "blfx-realfile: ", holding counts,
// ordinals and type numbers only, never a name, path, payload, field value
// or error message:
//   file #N: K objects
//   type T: K objects          (over all files, by type number)
//   FAIL file #N object #I type T
//   PASS                        (no mismatch at all)
//   SETUP W                     (the run could not start; W is one of NODIR:
//                                BLFX_REALFILE_DIR unset or empty, UNLISTED:
//                                the directory cannot be listed, NOFILES: it
//                                holds no .blf file, TEMPDIR: the run's
//                                directory cannot be created or is not the
//                                owner's alone, INTREE: it lies in the source
//                                or build tree)
// A SETUP line is followed by gtest's own fixed failure lines.
// A FAIL names the object's index in the file's read order and its type
// number. A container check names the container's index among the file's
// containers with type 10 (a container is an object of type 10); a failure
// that has no object (the file header, the tail fields, a file that does not
// open, the copy's writing or deletion, an exception) is named object #0
// type 0, as is a read error, whose object type is not known. At most 100
// FAIL lines are printed per file; every mismatch is counted. The test
// ends with one EXPECT_EQ on the count of mismatches, so no gtest assertion
// prints file data.
#include <blfx/blfx.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

#ifndef _WIN32
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace {

namespace fs = std::filesystem;

constexpr std::uint64_t max_fail_lines_per_file = 100;
constexpr std::uint32_t container_type = 10;
constexpr std::uint32_t header_length = 144;

// The run's totals.
struct run_totals {
  std::uint64_t mismatches = 0;
  std::map<std::uint32_t, std::uint64_t> objects_per_type;
};

// One file's failures: counted, and printed up to the per-file limit.
class file_report {
public:
  file_report(std::uint64_t ordinal, run_totals& totals) : ordinal_(ordinal), totals_(totals) {}

  void fail(std::uint64_t object_index, std::uint32_t type) {
    ++totals_.mismatches;
    if (printed_ < max_fail_lines_per_file) {
      ++printed_;
      std::printf("blfx-realfile: FAIL file #%llu object #%llu type %lu\n", static_cast<unsigned long long>(ordinal_),
                  static_cast<unsigned long long>(object_index), static_cast<unsigned long>(type));
      std::fflush(stdout);
    }
  }
  // A failure with no object of its own.
  void fail_file() { fail(0, 0); }

private:
  std::uint64_t ordinal_;
  run_totals& totals_;
  std::uint64_t printed_ = 0;
};

// ---------------------------------------------------------------------------
// The directory, the files and the run's temporary directory.

// The path an environment variable holds; none when it is unset or empty.
#ifdef _WIN32
std::optional<fs::path> env_path(const wchar_t* name) {
  wchar_t* value = nullptr;
  std::size_t length = 0;
  if (_wdupenv_s(&value, &length, name) != 0 || value == nullptr) {
    return std::nullopt;
  }
  const std::wstring text(value);
  std::free(value);
#else
std::optional<fs::path> env_path(const char* name) {
  const char* value = std::getenv(name);
  if (value == nullptr) {
    return std::nullopt;
  }
  const std::string text(value);
#endif
  if (text.empty()) {
    return std::nullopt;
  }
  return fs::path(text);
}

std::optional<fs::path> realfile_dir() {
#ifdef _WIN32
  return env_path(L"BLFX_REALFILE_DIR");
#else
  return env_path("BLFX_REALFILE_DIR");
#endif
}

char ascii_lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

std::string lowered(const std::u8string& s) {
  std::string out;
  out.reserve(s.size());
  for (const char8_t c : s) {
    out.push_back(ascii_lower(static_cast<char>(c)));
  }
  return out;
}

// The regular files of `dir` whose extension is ".blf" in any case, sorted;
// empty with `listed` false when the directory cannot be listed.
std::vector<fs::path> blf_files(const fs::path& dir, bool& listed) {
  listed = false;
  std::vector<fs::path> files;
  std::error_code ec;
  fs::directory_iterator it(dir, ec);
  if (ec) {
    return files;
  }
  for (; it != fs::directory_iterator(); it.increment(ec)) {
    if (ec) {
      return {};
    }
    std::error_code type_ec;
    if (!it->is_regular_file(type_ec) || type_ec) {
      continue;
    }
    if (lowered(it->path().extension().u8string()) == ".blf") {
      files.push_back(it->path());
    }
  }
  if (ec) {
    return {};
  }
  std::sort(files.begin(), files.end());
  listed = true;
  return files;
}

// Whether `child` lies in `parent` or is it, compared after
// weakly_canonical, ignoring ASCII case on Windows; `on_error` when either
// cannot be resolved (the answer that fails closed for the caller).
bool path_in(const fs::path& child, const fs::path& parent, bool on_error) {
  std::error_code ec;
  const fs::path c = fs::weakly_canonical(child, ec);
  if (ec) {
    return on_error;
  }
  const fs::path p = fs::weakly_canonical(parent, ec);
  if (ec) {
    return on_error;
  }
#ifdef _WIN32
  std::string cs = lowered(c.generic_u8string());
  std::string ps = lowered(p.generic_u8string());
#else
  const std::u8string cu = c.generic_u8string();
  const std::u8string pu = p.generic_u8string();
  std::string cs(cu.begin(), cu.end());
  std::string ps(pu.begin(), pu.end());
#endif
  while (ps.size() > 1 && ps.back() == '/') {
    ps.pop_back();
  }
  if (cs == ps) {
    return true;
  }
  return cs.size() > ps.size() && cs.compare(0, ps.size(), ps) == 0 && (ps.back() == '/' || cs[ps.size()] == '/');
}

// True when either cannot be resolved: a temporary directory that might lie
// in a tree is refused.
bool lies_in(const fs::path& child, const fs::path& parent) { return path_in(child, parent, true); }

constexpr char run_directory_prefix[] = "blfx_realfile_";

// Whether `name` is a run directory's name: the prefix, digits, '_', digits.
bool is_run_directory_name(const std::u8string& name) {
  const std::string prefix(run_directory_prefix);
  if (name.size() <= prefix.size() || name.compare(0, prefix.size(), std::u8string(prefix.begin(), prefix.end())) != 0) {
    return false;
  }
  std::size_t digits = 0;
  std::size_t separators = 0;
  for (std::size_t i = prefix.size(); i < name.size(); ++i) {
    const char8_t c = name[i];
    if (c >= u8'0' && c <= u8'9') {
      ++digits;
    } else if (c == u8'_' && digits > 0 && separators == 0 && name[i - 1] != u8'_') {
      ++separators;
    } else {
      return false;
    }
  }
  return separators == 1 && name.back() != u8'_';
}

// Removes the run directories an earlier run of this user left in `base`
// (a killed run cannot remove its own), `own` excepted. Only real
// directories are removed, never a link; errors are ignored.
void remove_stale_run_directories(const fs::path& base, const fs::path& own) {
#ifdef _WIN32
  // Only the user's own temporary directory (in %LOCALAPPDATA%); a shared
  // one, or one whose place cannot be resolved, is left alone.
  const auto local = env_path(L"LOCALAPPDATA");
  if (!local.has_value() || !path_in(base, *local, false)) {
    return;
  }
#endif
  std::vector<fs::path> stale;
  std::error_code ec;
  fs::directory_iterator it(base, ec);
  if (ec) {
    return;
  }
  for (; it != fs::directory_iterator(); it.increment(ec)) {
    if (ec) {
      break;
    }
    const fs::path p = it->path();
    if (p.filename() == own.filename() || !is_run_directory_name(p.filename().u8string())) {
      continue;
    }
    std::error_code type_ec;
    if (fs::symlink_status(p, type_ec).type() != fs::file_type::directory || type_ec) {
      continue;
    }
#ifndef _WIN32
    struct stat st {};
    if (::lstat(p.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != ::geteuid()) {
      continue;
    }
#endif
    stale.push_back(p);
  }
  for (const auto& p : stale) {
    std::error_code remove_ec;
    fs::remove_all(p, remove_ec);
  }
}

// The run's own directory under the system's temporary directory, readable
// by its owner only, removed with everything in it when the guard is
// destroyed.
class run_directory {
public:
  run_directory() {
    std::error_code ec;
    const fs::path base = fs::temp_directory_path(ec);
    if (ec) {
      return;
    }
    fs::path p;
    try {
      std::random_device rd;
      p = base / (run_directory_prefix + std::to_string(rd()) + "_" + std::to_string(rd()));
    } catch (...) {
      return;  // never printed
    }
#ifdef _WIN32
    if (!fs::create_directory(p, ec) || ec) {
      return;
    }
    path_ = p;
#else
    // Created with mode 0700 at once (the umask can only clear bits), never
    // an existing one; then checked to be a directory of this user's with
    // no access for group or others.
    if (::mkdir(p.c_str(), 0700) != 0) {
      return;
    }
    struct stat st {};
    if (::lstat(p.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != ::geteuid() ||
        (st.st_mode & 0777) != 0700) {
      ::rmdir(p.c_str());
      return;
    }
    path_ = p;
#endif
    base_ = base;
  }
  run_directory(const run_directory&) = delete;
  run_directory& operator=(const run_directory&) = delete;
  ~run_directory() {
    if (path_) {
      std::error_code ec;
      fs::remove_all(*path_, ec);
    }
  }
  const std::optional<fs::path>& path() const noexcept { return path_; }
  // Removes what earlier runs of this user left beside this one. Nothing
  // it throws is printed (an exception's text may hold a path).
  void remove_stale() const {
    if (!path_) {
      return;
    }
    try {
      remove_stale_run_directories(base_, *path_);
    } catch (...) {
      // left for the next run
    }
  }

private:
  std::optional<fs::path> path_;
  fs::path base_;
};

// Deletes a file when destroyed (the copy of a real log, pass or fail).
class file_remover {
public:
  explicit file_remover(fs::path p) : path_(std::move(p)) {}
  file_remover(const file_remover&) = delete;
  file_remover& operator=(const file_remover&) = delete;
  ~file_remover() {
    std::error_code ec;
    fs::remove(path_, ec);
  }

private:
  fs::path path_;
};

// ---------------------------------------------------------------------------
// Little-endian fields read by hand.

template <std::size_t N>
std::uint64_t le(const std::array<std::byte, N>& b, std::size_t at, std::size_t width) {
  std::uint64_t v = 0;
  for (std::size_t i = width; i > 0; --i) {
    v = (v << 8) | std::to_integer<std::uint64_t>(b[at + i - 1]);
  }
  return v;
}

template <std::size_t N>
bool ascii_at(const std::array<std::byte, N>& b, std::size_t at, const char (&text)[5]) {
  for (std::size_t i = 0; i < 4; ++i) {
    if (b[at + i] != static_cast<std::byte>(text[i])) {
      return false;
    }
  }
  return true;
}

// ---------------------------------------------------------------------------
// The file header and the container walk (docs/format-notes.md §2, §4, §15).

void check_structure(blfx::byte_source& source, file_report& report) {
  const std::uint64_t size = source.size();
  std::array<std::byte, header_length> h{};
  if (size < header_length || !source.read_at(0, h)) {
    report.fail_file();
    return;
  }
  if (!ascii_at(h, 0, "LOGG") || le(h, 0x04, 4) != header_length) {
    report.fail_file();
    return;  // the walk starts at the header's end
  }
  // A closed file records its own length (docs/format-notes.md §2); the
  // provisional header of a file never closed holds zero there (§8).
  const std::uint64_t file_length = le(h, 0x10, 8);
  const bool closed = file_length != 0;
  if (closed && file_length != size) {
    report.fail_file();
  }
  const std::uint64_t tail_offset = le(h, 0x48, 8);
  const std::uint64_t tail_length = le(h, 0x50, 4);
  const std::uint64_t final_length = le(h, 0x54, 4);
  bool tail_landed = true;
  bool final_landed = true;
  std::uint64_t final_offset = 0;
  if (tail_offset != 0) {
    // Both lengths are below 2^32, so only the offset's addition can wrap.
    const bool sum_ok = tail_offset <= size && tail_length + final_length == size - tail_offset;
    if (!sum_ok) {
      report.fail_file();
    }
    // With the sum wrong the boundaries are not looked for (one failure).
    final_offset = tail_offset + tail_length;  // <= size when the sum holds
    tail_landed = !sum_ok;
    final_landed = !sum_ok || final_length == 0;
  }

  std::uint64_t pos = header_length;
  std::uint64_t index = 0;
  while (pos < size) {
    if (pos == tail_offset) {
      tail_landed = true;
    }
    if (pos == final_offset && final_length != 0) {
      final_landed = true;
    }
    std::array<std::byte, 32> c{};
    if (size - pos < c.size() || !source.read_at(pos, c)) {
      report.fail(index, container_type);
      return;
    }
    const std::uint64_t osz = le(c, 8, 4);
    const std::uint64_t method = le(c, 16, 2);
    const bool ok = ascii_at(c, 0, "LOBJ") && le(c, 4, 2) == 16 && le(c, 6, 2) == 1 &&
                    le(c, 12, 4) == container_type && osz >= 32 && osz <= size - pos && le(c, 18, 2) == 0 &&
                    le(c, 20, 4) == 0 && (method == 0 || method == 2) && (method != 0 || le(c, 24, 4) == osz - 32);
    if (!ok) {
      report.fail(index, container_type);
      return;  // no reliable next position
    }
    const std::uint64_t end = pos + osz;  // <= size
    const std::uint64_t pad = osz % 4;
    if (pad > size - end) {
      // The pad runs past the file: only a file whose writer did not close
      // it may lack (part of) its last container's pad.
      if (closed) {
        report.fail(index, container_type);
      }
      pos = size;
    } else {
      pos = end + pad;
    }
    ++index;
  }
  if (!tail_landed || !final_landed) {
    report.fail_file();
  }
}

// ---------------------------------------------------------------------------
// Typed re-encoding.

// The bytes of a closing tail's comment attribute (a type-65 object of the
// final container) that the writing library leaves unspecified: +44 to +47,
// which a typed encode writes as zero (docs/format-notes.md §11, §15).
constexpr std::uint32_t attribute_type = 65;
constexpr std::size_t attribute_unspecified_begin = 44;
constexpr std::size_t attribute_unspecified_end = 48;

// Whether `encoded` equals `original`, the bytes [begin, end) excluded.
bool same_except(std::span<const std::byte> encoded, std::span<const std::byte> original, std::size_t begin,
                 std::size_t end) {
  if (encoded.size() != original.size()) {
    return false;
  }
  for (std::size_t i = 0; i < original.size(); ++i) {
    if ((i < begin || i >= end) && encoded[i] != original[i]) {
      return false;
    }
  }
  return true;
}

// The four encode options (wide character width, CAN FD 64 form), one bit
// each in a set of forms.
constexpr std::array<blfx::encode_options, 4> all_options{{{2, blfx::fd64_form::full},
                                                           {2, blfx::fd64_form::compact},
                                                           {4, blfx::fd64_form::full},
                                                           {4, blfx::fd64_form::compact}}};
constexpr unsigned all_forms = (1u << all_options.size()) - 1;

// The forms of `allowed` under which `view` encodes back to its exact bytes
// (a tail attribute's unspecified bytes excepted, `tail_attribute`): all of
// `allowed` when `view` has no typed form, none when its typed decode failed.
unsigned reencodes(const blfx::object_view& view, bool tail_attribute, unsigned allowed,
                   std::vector<std::byte>& buffer) {
  const std::size_t skip_begin = tail_attribute ? attribute_unspecified_begin : 0;
  const std::size_t skip_end = tail_attribute ? attribute_unspecified_end : 0;
  const std::span<const std::byte> original = view.bytes();
  return blfx::visit(view, [&](const auto& x) -> unsigned {
    using T = std::remove_cvref_t<decltype(x)>;
    if constexpr (std::is_same_v<T, blfx::object_view>) {
      // An object of a type blfx decodes whose decode failed counts as a
      // mismatch; one of a type blfx has no struct for is not encoded.
      return blfx::has(x.anomalies(), blfx::object_flags::typed_decode_failed) ? 0u : allowed;
    } else {
      unsigned matched = 0;
      for (std::size_t i = 0; i < all_options.size(); ++i) {
        if ((allowed & (1u << i)) == 0) {
          continue;
        }
        const blfx::encode_options& options = all_options[i];
        auto size = x.encoded_size(options);
        if (!size.has_value() || size.value() != original.size()) {
          continue;
        }
        buffer.resize(original.size());
        if (!x.encode_to(std::span<std::byte>(buffer), options).has_value()) {
          continue;
        }
        if (same_except(buffer, original, skip_begin, skip_end)) {
          matched |= 1u << i;
        }
      }
      return matched;
    }
  });
}

// Reads every object of the file (the closing tail's included: a valid
// tail's objects are the ones objects_read does not count); returns how many
// were read.
std::uint64_t check_objects(const fs::path& file, file_report& report, run_totals& totals) {
  blfx::reader_options options;
  options.return_tail_objects = true;
  auto opened = blfx::reader::open(file, options);
  if (!opened.has_value()) {
    report.fail_file();
    return 0;
  }
  blfx::reader& reader = opened.value();
  std::vector<std::byte> buffer;
  std::uint64_t index = 0;
  std::uint64_t data_objects = 0;  // objects_read after the last object
  // The forms every object so far encodes back under: a file holds one wide
  // width and one CAN FD 64 form, so an object that agrees with none of
  // them fails (and leaves the set as it was).
  unsigned forms = all_forms;
  for (;;) {
    auto next = reader.next();
    if (!next.has_value()) {
      report.fail(next.error().object_index, 0);
      break;
    }
    if (!next.value().has_value()) {
      break;
    }
    const blfx::object_view& view = *next.value();
    const std::uint64_t data_read = reader.info().objects_read;
    const bool from_tail = data_read == data_objects;
    data_objects = data_read;
    ++totals.objects_per_type[view.type()];
    const bool padding_ok = !blfx::has(view.anomalies(), blfx::object_flags::padding_anomaly);
    // A tail read as data (see the file comment) is not from_tail here.
    const unsigned matched = reencodes(view, from_tail && view.type() == attribute_type, forms, buffer);
    if (matched != 0) {
      forms = matched;
    }
    if (!padding_ok || matched == 0) {
      report.fail(index, view.type());
    }
    ++index;
  }
  return index;
}

// ---------------------------------------------------------------------------
// The copy: written with blfx, read back beside the original, deleted.

void compare_copy(const fs::path& file, const fs::path& copy_path, file_report& report) {
  auto a = blfx::reader::open(file);
  auto b = blfx::reader::open(copy_path);
  if (!a.has_value() || !b.has_value()) {
    report.fail_file();
    return;
  }
  std::uint64_t index = 0;
  for (;;) {
    auto na = a.value().next();
    auto nb = b.value().next();
    if (!na.has_value() || !nb.has_value()) {
      report.fail(index, 0);
      return;
    }
    const auto& va = na.value();
    const auto& vb = nb.value();
    if (!va.has_value() && !vb.has_value()) {
      return;
    }
    if (!va.has_value() || !vb.has_value()) {
      report.fail(index, va.has_value() ? va->type() : vb->type());
      return;
    }
    const auto x = va->bytes();
    const auto y = vb->bytes();
    if (!std::equal(x.begin(), x.end(), y.begin(), y.end())) {
      report.fail(index, va->type());
    }
    ++index;
  }
}

void check_copy(const fs::path& file, const fs::path& run_dir, file_report& report) {
  const fs::path copy_path = run_dir / "copy.blf";
  {
    const file_remover remover(copy_path);
    {
      auto from = blfx::reader::open(file);
      if (!from.has_value()) {
        report.fail_file();
        return;
      }
      auto to = blfx::writer::create(copy_path);
      if (!to.has_value()) {
        report.fail_file();
        return;
      }
      const auto copied = blfx::copy(from.value(), to.value());
      const auto closed = to.value().close();
      if (!copied.has_value()) {
        report.fail(copied.error().object_index, 0);
      }
      if (!closed.has_value()) {
        report.fail_file();
      }
      if (!copied.has_value() || !closed.has_value()) {
        return;
      }
    }
    compare_copy(file, copy_path, report);
  }
  std::error_code ec;
  if (fs::exists(copy_path, ec) || ec) {
    report.fail_file();  // the copy was not deleted
  }
}

// Prints the fixed line of a run that could not start (the file comment
// lists the words).
void setup_failure(const char* word) {
  std::printf("blfx-realfile: SETUP %s\n", word);
  std::fflush(stdout);
}

TEST(RealFiles, StructureCheck) {
  const auto dir = realfile_dir();
  if (!dir.has_value()) {
    setup_failure("NODIR");  // name the directory of logs in BLFX_REALFILE_DIR
    FAIL();
  }
  bool listed = false;
  const auto files = blf_files(*dir, listed);
  if (!listed) {
    setup_failure("UNLISTED");
    FAIL();
  }
  if (files.empty()) {
    setup_failure("NOFILES");
    FAIL();
  }

  const run_directory run_dir;
  if (!run_dir.path().has_value()) {
    setup_failure("TEMPDIR");
    FAIL();
  }
  const bool in_source = lies_in(*run_dir.path(), fs::path(BLFX_REALFILE_SOURCE_TREE));
  const bool in_build = lies_in(*run_dir.path(), fs::path(BLFX_REALFILE_BUILD_TREE));
  if (in_source || in_build) {
    setup_failure("INTREE");  // point TMP or TMPDIR elsewhere
    FAIL();
  }
  run_dir.remove_stale();

  run_totals totals;
  std::uint64_t ordinal = 0;
  for (const auto& file : files) {
    ++ordinal;
    file_report report(ordinal, totals);
    std::uint64_t objects = 0;
    try {
      {
        auto source = blfx::open_file_source(file);
        if (source.has_value()) {
          check_structure(*source.value(), report);
        } else {
          report.fail_file();
        }
      }
      objects = check_objects(file, report, totals);
      check_copy(file, *run_dir.path(), report);
    } catch (...) {
      // Never printed: an exception's text may hold a path.
      report.fail_file();
    }
    std::printf("blfx-realfile: file #%llu: %llu objects\n", static_cast<unsigned long long>(ordinal),
                static_cast<unsigned long long>(objects));
    std::fflush(stdout);
  }
  for (const auto& [type, count] : totals.objects_per_type) {
    std::printf("blfx-realfile: type %lu: %llu objects\n", static_cast<unsigned long>(type),
                static_cast<unsigned long long>(count));
  }
  const std::uint64_t mismatches = totals.mismatches;
  if (mismatches == 0) {
    std::printf("blfx-realfile: PASS\n");
  }
  std::fflush(stdout);
  EXPECT_EQ(mismatches, 0u);
}

}  // namespace

// The test's own main, so that nothing but gtest's framing and the lines
// above is printed.
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
