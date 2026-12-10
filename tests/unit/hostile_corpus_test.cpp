// The hostile corpus (tests/support/hostile_corpus.hpp) checked against blfx:
// the corpus is written into a scratch directory exactly as the program
// blfx_hostile_corpus writes it, its manifest read back, and every file read
// through the C interface (when built) and the C++ reader in strict and in
// recovery mode; each outcome must be the one its manifest row gives.
#include "hostile_corpus.hpp"

#include <blfx/error.hpp>
#include <blfx/file_info.hpp>
#include <blfx/metadata.hpp>
#include <blfx/object.hpp>
#include <blfx/objects/general.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>
#include <blfx/visit.hpp>

#if BLFX_TEST_WITH_C_ABI
#include <blfx/binlog_compat.h>
#endif

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

namespace hc = blfx::test::hostile;
using outcome = std::map<std::string, std::string>;

// The most calls a read makes before the test calls it a hang.
constexpr std::size_t call_limit = 1000000;

std::string name_of(blfx::errc e) {
  switch (e) {
    case blfx::errc::not_blf: return "not_blf";
    case blfx::errc::bad_header: return "bad_header";
    case blfx::errc::io_error: return "io_error";
    case blfx::errc::truncated: return "truncated";
    case blfx::errc::corrupt_container: return "corrupt_container";
    case blfx::errc::unsupported_compression: return "unsupported_compression";
    case blfx::errc::corrupt_object: return "corrupt_object";
    case blfx::errc::too_large: return "too_large";
    case blfx::errc::invalid_object: return "invalid_object";
    case blfx::errc::invalid_argument: return "invalid_argument";
    case blfx::errc::invalid_state: return "invalid_state";
    case blfx::errc::not_supported: return "not_supported";
    case blfx::errc::end_of_file: return "end_of_file";
  }
  return "errc_" + std::to_string(static_cast<int>(e));
}

std::string name_of(blfx::tail_status s) {
  switch (s) {
    case blfx::tail_status::none: return "none";
    case blfx::tail_status::valid: return "valid";
    case blfx::tail_status::final_container_missing: return "final_container_missing";
    case blfx::tail_status::version_too_old: return "version_too_old";
    case blfx::tail_status::offset_out_of_range: return "offset_out_of_range";
    case blfx::tail_status::not_a_boundary: return "not_a_boundary";
    case blfx::tail_status::bad_tail_container: return "bad_tail_container";
    case blfx::tail_status::bad_final_container: return "bad_final_container";
    case blfx::tail_status::size_mismatch: return "size_mismatch";
    case blfx::tail_status::walk_failed: return "walk_failed";
  }
  return "tail_" + std::to_string(static_cast<int>(s));
}

std::string join(const std::vector<std::string>& parts, char sep, const char* empty) {
  if (parts.empty()) {
    return empty;
  }
  std::string s;
  for (std::size_t i = 0; i < parts.size(); ++i) {
    s += (i == 0 ? "" : std::string(1, sep)) + parts[i];
  }
  return s;
}

// A fresh directory under the system's temporary directory, removed with
// everything in it when the object goes.
class scratch {
public:
  scratch() {
    std::random_device rd;
    path_ = std::filesystem::temp_directory_path() /
            ("blfx_hostile_corpus_" + std::to_string(rd()) + "_" + std::to_string(rd()));
    std::filesystem::create_directories(path_);
  }
  scratch(const scratch&) = delete;
  scratch& operator=(const scratch&) = delete;
  ~scratch() {
    std::error_code ec;
    std::filesystem::remove_all(path_, ec);
  }
  const std::filesystem::path& path() const noexcept { return path_; }

private:
  std::filesystem::path path_;
};

// ---- C++ ------------------------------------------------------------------

// Where a seek lands: "ns:" and the raw timestamp of the object it positions
// before, "none" at the end, or the error.
std::string landing(const std::filesystem::path& path, blfx::reader_options options, bool exact) {
  auto r = blfx::reader::open(path, options);
  if (!r) {
    return "open:" + name_of(r.error().code);
  }
  blfx::reader rd = std::move(r).value();
  auto s = rd.seek_time(hc::seek_target_ns, blfx::seek_options{exact});
  if (!s) {
    return "error:" + name_of(s.error().code);
  }
  if (!s.value()) {
    return "none";
  }
  auto n = rd.next();
  if (!n || !n.value()) {
    return "lost";
  }
  return "ns:" + std::to_string(n.value()->header().timestamp);
}

// The names of the flags set in `f`, sorted (blfx/object.hpp).
std::vector<std::string> flag_names(blfx::object_flags f) {
  static const char* const names[] = {"header_mismatch",        "padding_anomaly",    "typed_unavailable",
                                      "fixed_part_short",       "data_truncated",     "ext_overlaps",
                                      "exceeds_documented_max", "malformed",          "container_length_mismatch",
                                      "typed_decode_failed",    "data_gap_dropped"};
  std::vector<std::string> out;
  const auto bits = static_cast<std::uint32_t>(f);
  for (unsigned i = 0; i < 32; ++i) {
    if ((bits >> i) & 1u) {
      out.push_back(i < std::size(names) ? std::string(names[i]) : "bit" + std::to_string(i));
    }
  }
  std::sort(out.begin(), out.end());
  return out;
}

outcome observe_cxx(const std::filesystem::path& path, blfx::recovery_mode mode, const outcome& wanted) {
  outcome o;
  blfx::reader_options options;
  options.recovery = mode;
  auto opened = blfx::reader::open(path, options);
  if (!opened) {
    o["open"] = name_of(opened.error().code);
    return o;
  }
  o["open"] = "ok";
  blfx::reader rd = std::move(opened).value();
  std::size_t objects = 0;
  std::size_t flagged = 0;
  blfx::object_flags all_flags = blfx::object_flags::none;
  std::vector<std::string> errors;
  bool any_text = false;
  bool replaced = false;
  bool ended = false;
  for (std::size_t call = 0; call < call_limit; ++call) {
    auto n = rd.next();
    if (!n) {
      errors.push_back(name_of(n.error().code));
      if (mode == blfx::recovery_mode::strict) {
        ended = true;
        break;
      }
      continue;
    }
    if (!n.value()) {
      ended = true;
      break;
    }
    ++objects;
    const blfx::object_view& v = *n.value();
    blfx::object_flags f = v.anomalies();
    blfx::visit(v, [&](const auto& x) -> int {
      using T = std::decay_t<decltype(x)>;
      if constexpr (std::is_same_v<T, blfx::object_view>) {
        f = f | x.anomalies();
      } else {
        f = f | x.anomalies;
        if constexpr (std::is_same_v<T, blfx::test_structure>) {
          for (const auto* t : {&x.executing_object_name, &x.name, &x.text}) {
            if (t->has_value()) {
              any_text = true;
              const std::u16string u = (*t)->to_utf16();
              replaced = replaced || u.find(u'\xFFFD') != std::u16string::npos;
            }
          }
        }
      }
      return 0;
    });
    flagged += f == blfx::object_flags::none ? 0 : 1;
    all_flags = all_flags | f;
  }
  if (!ended) {
    errors.push_back("no_end_within_call_limit");
  }
  o["objects"] = std::to_string(objects);
  o["flagged"] = std::to_string(flagged);
  o["flags"] = join(flag_names(all_flags), ',', "-");
  o["errors"] = join(errors, ',', "none");
  o["tail"] = name_of(rd.info().tail);
  if (any_text) {
    o["wide"] = replaced ? "fffd" : "clean";
  }
  std::vector<std::string> attrs;
  for (const blfx::comment_attribute& a : rd.tail().comment_attributes()) {
    attrs.push_back(a.malformed ? std::string("#malformed") : a.name_utf8() + ":" + a.value_utf8());
  }
  o["attrs"] = join(attrs, '|', "-");
  if (wanted.count("docs") != 0 || wanted.count("doc_count") != 0 || wanted.count("doc_error") != 0) {
    std::vector<std::string> docs;
    auto r = blfx::for_each_metadata(
        path,
        [&](const blfx::metadata_document& d) {
          docs.push_back(std::to_string(d.data.size()) + ":" + std::to_string(d.type) +
                         (blfx::has(d.anomalies, blfx::object_flags::malformed) ? "!" : ""));
          return true;
        },
        options);
    o["docs"] = join(docs, '|', "-");
    o["doc_count"] = std::to_string(docs.size());
    o["doc_error"] = r ? std::string("none") : name_of(r.error().code);
  }
  if (wanted.count("seek") != 0 || wanted.count("seek_exact") != 0) {
    o["seek"] = landing(path, options, false);
    o["seek_exact"] = landing(path, options, true);
  }
  return o;
}

// ---- C ----------------------------------------------------------------------

#if BLFX_TEST_WITH_C_ABI

std::string narrow(const std::filesystem::path& p) {
  const std::string s = p.string();
  for (const char c : s) {
    if (static_cast<unsigned char>(c) >= 0x80) {
      throw std::runtime_error("the scratch path is not ASCII: " + s);
    }
  }
  return s;
}

class c_handle {
public:
  explicit c_handle(const std::filesystem::path& p) : h_(BLCreateFile(narrow(p).c_str(), 0x80000000u)) {}
  c_handle(const c_handle&) = delete;
  c_handle& operator=(const c_handle&) = delete;
  ~c_handle() {
    if (h_ != BLINVALID_HANDLE_VALUE) {
      BLCloseHandle(h_);
    }
  }
  BLHANDLE get() const noexcept { return h_; }
  bool ok() const noexcept { return h_ != BLINVALID_HANDLE_VALUE; }

private:
  BLHANDLE h_;
};

// A zeroed, 8-byte aligned buffer of at least `size` bytes.
struct object_buffer {
  explicit object_buffer(std::size_t n) : words((n + 7) / 8, 0), size(n) {}
  VBLObjectHeaderBase* object() { return reinterpret_cast<VBLObjectHeaderBase*>(words.data()); }
  std::vector<std::uint64_t> words;
  std::size_t size;
};

// The buffer a read of the announced object gets: its size capped at the
// 64 MiB object cap, at least 4096 bytes (more than any structure).
std::size_t read_size(const VBLObjectHeaderBase& base) {
  return std::max<std::size_t>(std::min<std::size_t>(base.mObjectSize, std::size_t{64} << 20), 4096);
}

// ASCII text from wide units (anything else as '?').
std::string ascii(const wchar_t* s) {
  std::string out;
  for (; *s != 0; ++s) {
    out.push_back(*s > 0 && *s < 0x80 ? static_cast<char>(*s) : '?');
  }
  return out;
}

int BLFX_CALLBACK_CALL collect_document(const char*, uint32_t length, uint8_t type, void* context) {
  static_cast<std::vector<std::string>*>(context)->push_back(std::to_string(length) + ":" + std::to_string(type));
  return 1;
}

outcome observe_c(const std::filesystem::path& path, const outcome& wanted) {
  outcome o;
  std::size_t objects = 0;
  std::size_t failed_reads = 0;
  std::size_t failed_skips = 0;
  bool any_text = false;
  bool replaced = false;
  {
    c_handle h(path);
    if (!h.ok()) {
      o["create"] = "fails";
      return o;
    }
    o["create"] = "ok";
    for (std::size_t call = 0; call < call_limit; ++call) {
      VBLObjectHeaderBase base{};
      if (BLPeekObject(h.get(), &base) != 1) {
        break;
      }
      object_buffer buf(read_size(base));
      std::memcpy(buf.object(), &base, sizeof base);
      if (BLReadObjectSecure(h.get(), buf.object(), buf.size) == 1) {
        ++objects;
        if (base.mObjectType == BL_OBJ_TYPE_TEST_STRUCTURE) {
          const auto* t = reinterpret_cast<const VBLTestStructure*>(buf.object());
          const std::pair<const BL_WCHAR*, std::uint32_t> texts[] = {
              {t->mExecutingObjectName, t->mExecutingObjectNameLength},
              {t->mName, t->mNameLength},
              {t->mText, t->mTextLength}};
          for (const auto& [p, n] : texts) {
            for (std::uint32_t i = 0; p != nullptr && i < n; ++i) {
              any_text = true;
              replaced = replaced || static_cast<std::uint32_t>(p[i]) == 0xFFFDu;
            }
          }
        }
        BLFreeObject(h.get(), buf.object());
      } else {
        ++failed_reads;
        if (BLSkipObject(h.get(), &base) != 1) {
          ++failed_skips;
        }
      }
    }
  }
  o["objects"] = std::to_string(objects);
  o["failed_reads"] = std::to_string(failed_reads);
  o["failed_skips"] = std::to_string(failed_skips);
  if (any_text) {
    o["wide"] = replaced ? "fffd" : "verbatim";
  }
  {
    c_handle h(path);
    std::uint32_t count = 0;
    if (BLGetNumCommentAttributes(h.get(), &count) == 1) {
      o["attr_count"] = std::to_string(count);
      std::vector<std::string> attrs;
      for (std::uint32_t i = 0; i < count; ++i) {
        std::uint32_t size = 0;
        BLGetCommentAttributeName(h.get(), i, nullptr, &size);
        std::vector<wchar_t> name(size / sizeof(wchar_t) + 1, 0);
        if (BLGetCommentAttributeName(h.get(), i, name.data(), &size) != 1) {
          attrs.push_back("#name_failed");
          continue;
        }
        std::uint32_t vsize = 0;
        BLGetCommentAttributeString(h.get(), name.data(), nullptr, &vsize);
        std::vector<wchar_t> value(vsize / sizeof(wchar_t) + 1, 0);
        if (BLGetCommentAttributeString(h.get(), name.data(), value.data(), &vsize) != 1) {
          attrs.push_back(ascii(name.data()) + ":#value_failed");
          continue;
        }
        attrs.push_back(ascii(name.data()) + ":" + ascii(value.data()));
      }
      o["attrs"] = join(attrs, '|', "-");
    } else {
      o["attr_count"] = "failed";
    }
  }
  if (wanted.count("docs") != 0 || wanted.count("doc_count") != 0) {
    c_handle h(path);
    std::vector<std::string> docs;
    if (BLEnumMetadata(h.get(), collect_document, &docs) == 1) {
      o["docs"] = join(docs, '|', "-");
      o["doc_count"] = std::to_string(docs.size());
    } else {
      o["docs"] = o["doc_count"] = "failed";
    }
  }
  if (wanted.count("seek") != 0) {
    c_handle h(path);
    std::string landed = "none";
    if (BLSeekTime(h.get(), hc::seek_target_ns, nullptr, nullptr, 0) == 1) {
      VBLObjectHeaderBase base{};
      landed = "lost";
      if (BLPeekObject(h.get(), &base) == 1) {
        // The buffer is at least 4096 bytes and the read writes exactly its
        // size, so +24..+31 lie inside it whatever the object's size field.
        object_buffer buf(read_size(base));
        std::memcpy(buf.object(), &base, sizeof base);
        if (BLReadObjectSecure(h.get(), buf.object(), buf.size) == 1 && base.mObjectSize >= 32) {
          std::uint64_t ts = 0;
          std::memcpy(&ts, reinterpret_cast<const unsigned char*>(buf.words.data()) + 24, sizeof ts);
          landed = "ns:" + std::to_string(ts);
        }
        BLFreeObject(h.get(), buf.object());
      }
    }
    o["seek"] = landed;
  }
  return o;
}

#endif

// ---- the check ----------------------------------------------------------------

// The value an expected token stands for here: wide=q31@W is U+FFFD when
// wchar_t is not W bytes wide (the C interface converts), the units as
// stored when it is (format-notes §14, §18).
std::string resolve(const std::string& key, const std::string& value) {
  if (key == "wide" && value.rfind("q31@", 0) == 0) {
    const std::size_t width = static_cast<std::size_t>(std::stoul(value.substr(4)));
    return width == sizeof(wchar_t) ? "verbatim" : "fffd";
  }
  return value;
}

void expect_outcome(const std::string& row, const char* api, const outcome& expected, const outcome& observed,
                    const std::vector<std::string>& required) {
  for (const std::string& key : required) {
    EXPECT_EQ(expected.count(key), 1u) << row << " (" << api << "): the manifest gives no " << key;
  }
  for (const auto& [key, value] : expected) {
    const auto it = observed.find(key);
    if (it == observed.end()) {
      ADD_FAILURE() << row << " (" << api << "): " << key << " not observed, expected " << value;
      continue;
    }
    EXPECT_EQ(it->second, resolve(key, value)) << row << " (" << api << "): " << key;
  }
}

std::vector<std::string> row_ids() {
  std::vector<std::string> ids;
  for (const hc::corpus_row& r : hc::rows()) {
    ids.push_back(r.id);
  }
  return ids;
}

// The corpus written into a scratch directory as blfx_hostile_corpus writes
// it: every row, or only the row `only` names; its manifest read back.
struct written_corpus {
  scratch dir;
  std::size_t count = 0;
  std::vector<hc::manifest_row> manifest;

  explicit written_corpus(const std::string& only = {}) {
    std::function<bool(const hc::corpus_row&)> select;
    if (!only.empty()) {
      select = [&only](const hc::corpus_row& r) { return r.id == only; };
    }
    count = hc::write_corpus(dir.path(), select);
    manifest = hc::read_manifest(dir.path() / "manifest.tsv");
  }
};

// The whole corpus, written once for the manifest tests.
written_corpus& corpus() {
  static written_corpus c;
  return c;
}

class HostileCorpus : public ::testing::TestWithParam<std::string> {};

// Each row's file written alone, with its own one-line manifest, then read.
TEST_P(HostileCorpus, OutcomesAsTheManifestGives) {
  const written_corpus one(GetParam());
  ASSERT_EQ(one.manifest.size(), 1u);
  const hc::manifest_row& m = one.manifest.front();
  ASSERT_EQ(m.id, GetParam());
  const std::filesystem::path path = one.dir.path() / m.file;
  ASSERT_TRUE(std::filesystem::is_regular_file(path)) << path.string();
  const std::vector<std::string> cxx_required{"open"};
  const std::vector<std::string> cxx_read{"open", "objects", "flagged", "errors", "tail"};
  for (const auto& [mode, text, api] :
       {std::tuple{blfx::recovery_mode::strict, &m.strict, "C++ strict"},
        std::tuple{blfx::recovery_mode::recover, &m.recover, "C++ recovery"}}) {
    const outcome expected = hc::parse_outcome(*text);
    const outcome observed = observe_cxx(path, mode, expected);
    expect_outcome(m.id, api, expected, observed, observed.at("open") == "ok" ? cxx_read : cxx_required);
  }
#if BLFX_TEST_WITH_C_ABI
  const outcome expected = hc::parse_outcome(m.c);
  const outcome observed = observe_c(path, expected);
  expect_outcome(m.id, "C", expected, observed,
                 observed.at("create") == "ok"
                     ? std::vector<std::string>{"create", "objects", "failed_reads", "failed_skips"}
                     : std::vector<std::string>{"create"});
#endif
}

INSTANTIATE_TEST_SUITE_P(Rows, HostileCorpus, ::testing::ValuesIn(row_ids()),
                         [](const ::testing::TestParamInfo<std::string>& i) { return i.param; });

// The manifest holds every row as the table gives it, in order, each file
// written.
TEST(HostileCorpusManifest, MatchesTheRows) {
  const auto& rows = hc::rows();
  ASSERT_EQ(corpus().count, rows.size());
  ASSERT_EQ(corpus().manifest.size(), rows.size());
  for (std::size_t i = 0; i < rows.size(); ++i) {
    const hc::corpus_row& r = rows[i];
    const hc::manifest_row& m = corpus().manifest[i];
    EXPECT_EQ(m.id, r.id);
    EXPECT_EQ(m.file, r.id + ".blf");
    EXPECT_EQ(m.defect_class, r.defect_class);
    EXPECT_EQ(m.c, r.c);
    EXPECT_EQ(m.strict, r.strict);
    EXPECT_EQ(m.recover, r.recover);
    EXPECT_EQ(m.ruling, r.ruling);
    EXPECT_EQ(m.source, r.source);
    EXPECT_EQ(m.note, r.note);
    EXPECT_TRUE(std::filesystem::is_regular_file(corpus().dir.path() / m.file)) << m.file;
  }
}

// Every defect class has a row, every row a known class; the
// cap and bomb rows the plan names are present.
TEST(HostileCorpusManifest, ClassesAndCapRows) {
  const auto& classes = hc::defect_classes();
  std::map<std::string, std::size_t> per_class;
  for (const hc::corpus_row& r : hc::rows()) {
    EXPECT_NE(std::find(classes.begin(), classes.end(), r.defect_class), classes.end()) << r.id;
    ++per_class[r.defect_class];
  }
  for (const std::string& c : classes) {
    EXPECT_GT(per_class[c], 0u) << c;
  }
  const std::vector<std::string> all = row_ids();
  const std::set<std::string> ids(all.begin(), all.end());
  for (const char* id : {"cap_object_osz_0x4000001", "cap_container_declared_16mib_plus_1",
                         "bomb_declared_4096_inflates_4mib", "bomb_declared_16mib_inflates_64mib"}) {
    EXPECT_EQ(ids.count(id), 1u) << id;
  }
}

// The rows whose expected outcome follows the format notes (or a choice made
// unattended) where the class rule says otherwise: each carries a note, and
// the list is pinned, so that none is dropped or added silently.
TEST(HostileCorpusManifest, FormatNotesOverClassRuleCounted) {
  std::vector<std::string> noted;
  for (const hc::corpus_row& r : hc::rows()) {
    if (!r.note.empty()) {
      noted.push_back(r.id);
    }
  }
  EXPECT_EQ(noted, (std::vector<std::string>{
                       "ct_stored_length_field_wrong", "ob_osz_200000_past_stream", "ob_header_version_7",
                       "cap_object_osz_at_cap_past_stream", "bomb_tail_container", "tb_closed_cut_before_tail",
                       "tail_offset_mid_container", "tail_offset_past_file", "tail_offset_below_header",
                       "tail_version_field_4010599", "tail_container_holds_can", "tail_final_holds_can",
                       "tail_sizes_mismatch", "seek_entry_outside_file", "seek_entry_at_non_boundary",
                       "seek_entry_past_payload", "seek_entry_names_other_object", "t4_region_missing_pad",
                       "t4_region_trailing_zeros", "t4_region_last_pad_missing"}));
}

}  // namespace
