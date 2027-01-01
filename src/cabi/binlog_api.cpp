// The binlog-compatible C interface's functions (docs/format-notes.md §16,
// §17, §18): opening and closing handles, the writer's setters, writing
// objects (with the memory-to-disk conversion of memory_form.hpp),
// flushing, peeking, skipping, reading and freeing objects
// (read_state.hpp), seeking by time, statistics and setting and reading the
// comment attributes.
//
// Every function that uses its handle looks it up in the registry
// (handles.hpp) and refuses one the registry does not hold (BLReadObject,
// which always returns 0, looks nothing up); each checks its pointers for
// null, catches every exception (std::bad_alloc included) and returns 0 on
// any failure; the create functions return BLINVALID_HANDLE_VALUE instead.
// A 0 is not always a failure: binlog_compat.h lists the exceptions
// (BLFreeObject that released nothing, BLCloseHandle whose handle is closed
// all the same). No function writes past a size the caller gave.
#include <blfx/binlog_compat.h>

#include "../api/reader_access.hpp"
#include "../api/writer_access.hpp"
#include "../internal_error.hpp"
#include "../types/wide.hpp"
#include "entry_call.hpp"
#include "handles.hpp"
#include "memory_form.hpp"
#include "read_state.hpp"

#include <blfx/file_info.hpp>
#include <blfx/metadata.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>
#include <blfx/system_time.hpp>
#include <blfx/writer.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using blfx::detail::cabi::handle_entry;
using blfx::detail::cabi::handle_kind;
using blfx::detail::cabi::reentered;
using blfx::detail::cabi::registry;
using blfx::detail::cabi::with_entry;

// The access modes (the Windows generic access bits; docs/format-notes.md
// §18). Exactly these three values open a file.
constexpr std::uint32_t access_read = 0x80000000u;
constexpr std::uint32_t access_write = 0x40000000u;
constexpr std::uint32_t access_read_write = access_read | access_write;  // opens for reading

// Names the calling thread as `entry`'s seeking thread for its lifetime
// (taken under the entry's mutex): cleared on every way out of the seek, a
// throw included, so no later call from this thread is refused.
class seeking_scope {
public:
  explicit seeking_scope(handle_entry& entry) noexcept : entry_(entry) {
    entry_.seeking.store(std::this_thread::get_id());
  }
  seeking_scope(const seeking_scope&) = delete;
  seeking_scope& operator=(const seeking_scope&) = delete;
  ~seeking_scope() { entry_.seeking.store(std::thread::id{}); }

private:
  handle_entry& entry_;
};

// The same for a metadata enumeration (`enumerating`): its callback's calls
// on the handle fail at once.
class enumerating_scope {
public:
  explicit enumerating_scope(handle_entry& entry) noexcept : entry_(entry) {
    entry_.enumerating.store(std::this_thread::get_id());
  }
  enumerating_scope(const enumerating_scope&) = delete;
  enumerating_scope& operator=(const enumerating_scope&) = delete;
  ~enumerating_scope() { entry_.enumerating.store(std::thread::id{}); }

private:
  handle_entry& entry_;
};

// Drops a handle value's reservation unless the open got as far as
// committing it.
class reservation {
public:
  explicit reservation(std::uintptr_t value) noexcept : value_(value) {}
  reservation(const reservation&) = delete;
  reservation& operator=(const reservation&) = delete;
  ~reservation() {
    if (!committed_) {
      registry().release(value_);
    }
  }
  bool commit(std::shared_ptr<handle_entry> entry) noexcept {
    committed_ = registry().commit(value_, std::move(entry));
    return committed_;
  }

private:
  std::uintptr_t value_;
  bool committed_ = false;
};

// Opens `path` for `access` and registers it. Everything that can fail
// apart from the open itself comes before the file is touched: the handle
// value is taken (so a used-up counter changes no file), the registry's
// room for it reserved and the entry made (so a failed allocation there
// changes no file either). Registering the opened reader or writer then
// cannot fail. The handle keeps `callback` (an Ex2 or Ex3W create's; null
// otherwise) and never calls it (docs/format-notes.md §19).
BLHANDLE open_handle(const std::filesystem::path& path, std::uint32_t access, IBLCallback* callback) {
  const bool reading = access == access_read || access == access_read_write;
  const auto value = registry().take_value();
  if (!value) {
    return BLINVALID_HANDLE_VALUE;
  }
  registry().reserve(*value);
  reservation reserved(*value);
  auto entry = std::make_shared<handle_entry>();
  entry->callback = callback;
  if (reading) {
    auto opened = blfx::reader::open(path);
    if (!opened) {
      return BLINVALID_HANDLE_VALUE;
    }
    entry->read.emplace(std::move(opened).value());
  } else {
    auto created = blfx::writer::create(path);
    if (!created) {
      return BLINVALID_HANDLE_VALUE;
    }
    entry->write.emplace(std::move(created).value());
  }
  if (!reserved.commit(std::move(entry))) {
    return BLINVALID_HANDLE_VALUE;  // not reached: the value was reserved above
  }
  return reinterpret_cast<BLHANDLE>(*value);
}

bool access_valid(std::uint32_t access) noexcept {
  return access == access_read || access == access_write || access == access_read_write;
}

// A narrow name is taken as the platform's narrow file functions take it.
// On Windows that is the code page of the file functions: the ANSI code
// page, or the OEM one after SetFileApisToOEM (AreFileApisANSI), never the
// C runtime's locale (which std::filesystem::path would follow, so a
// process that switched its locale to UTF-8 would name another file than
// CreateFileA does). Bytes that are not valid in that code page fail the
// create; they are not replaced. Elsewhere the bytes are the name.
std::optional<std::filesystem::path> path_from_narrow(const char* name) {
#if defined(_WIN32)
  const std::size_t length = std::strlen(name);
  if (length == 0) {
    return std::filesystem::path();  // opens nothing: the open fails
  }
  if (length > static_cast<std::size_t>((std::numeric_limits<int>::max)())) {
    return std::nullopt;
  }
  const UINT code_page = AreFileApisANSI() ? CP_ACP : CP_OEMCP;
  const int units = MultiByteToWideChar(code_page, MB_ERR_INVALID_CHARS, name, static_cast<int>(length), nullptr, 0);
  if (units <= 0) {
    return std::nullopt;  // not valid in the code page
  }
  std::wstring wide(static_cast<std::size_t>(units), L'\0');
  if (MultiByteToWideChar(code_page, MB_ERR_INVALID_CHARS, name, static_cast<int>(length), wide.data(), units) !=
      units) {
    return std::nullopt;
  }
  return std::filesystem::path(std::move(wide));
#else
  return std::filesystem::path(std::string(name));
#endif
}

// A wide name is UTF-16 where wchar_t has 2 bytes (Windows) and UTF-32 where
// it has 4 (Linux). Invalid text is refused, never replaced: an unpaired
// surrogate in UTF-16; a surrogate value or a value above 0x10FFFF in
// UTF-32. On Windows the units go to the file system as they are; elsewhere
// the name is converted to UTF-8.
std::optional<std::filesystem::path> path_from_wide(const wchar_t* name) {
  if constexpr (sizeof(wchar_t) == 2) {
    std::wstring units;
    for (std::size_t i = 0; name[i] != 0; ++i) {
      const auto u = static_cast<std::uint32_t>(static_cast<std::uint16_t>(name[i]));
      if (u >= 0xD800 && u <= 0xDBFF) {
        const auto next = static_cast<std::uint32_t>(static_cast<std::uint16_t>(name[i + 1]));
        if (next < 0xDC00 || next > 0xDFFF) {
          return std::nullopt;  // a high surrogate not followed by a low one
        }
        units.push_back(name[i]);
        units.push_back(name[i + 1]);
        ++i;
      } else if (u >= 0xDC00 && u <= 0xDFFF) {
        return std::nullopt;  // a low surrogate on its own
      } else {
        units.push_back(name[i]);
      }
    }
    return std::filesystem::path(units);
  } else {
    std::string utf8;
    for (std::size_t i = 0; name[i] != 0; ++i) {
      const auto c = static_cast<std::uint32_t>(name[i]);
      if (c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) {
        return std::nullopt;
      }
      if (c < 0x80) {
        utf8.push_back(static_cast<char>(c));
      } else if (c < 0x800) {
        utf8.push_back(static_cast<char>(0xC0 | (c >> 6)));
        utf8.push_back(static_cast<char>(0x80 | (c & 0x3F)));
      } else if (c < 0x10000) {
        utf8.push_back(static_cast<char>(0xE0 | (c >> 12)));
        utf8.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
        utf8.push_back(static_cast<char>(0x80 | (c & 0x3F)));
      } else {
        utf8.push_back(static_cast<char>(0xF0 | (c >> 18)));
        utf8.push_back(static_cast<char>(0x80 | ((c >> 12) & 0x3F)));
        utf8.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
        utf8.push_back(static_cast<char>(0x80 | (c & 0x3F)));
      }
    }
    return std::filesystem::path(utf8);
  }
}

template <class Char>
bool provider_given(const Char* provider) noexcept {
  return provider != nullptr && provider[0] != 0;
}

// The create functions' common path: the name, access mode and provider are
// checked before any file is touched. The callback is only kept.
template <class Char, class ToPath>
BLHANDLE create(const Char* name, std::uint32_t access, const Char* provider, ToPath to_path,
                IBLCallback* callback = nullptr) {
  try {
    // blfx has no external logging providers: a non-empty one is refused.
    if (name == nullptr || !access_valid(access) || provider_given(provider)) {
      return BLINVALID_HANDLE_VALUE;
    }
    const std::optional<std::filesystem::path> path = to_path(name);
    if (!path) {
      return BLINVALID_HANDLE_VALUE;
    }
    return open_handle(*path, access, callback);
  } catch (...) {
    return BLINVALID_HANDLE_VALUE;
  }
}

// The values both statistics calls report (docs/format-notes.md §18).
struct statistics_values {
  std::uint8_t application_id = 0, major = 0, minor = 0, build = 0;
  std::uint64_t file_size = 0, uncompressed_size = 0;
  std::uint32_t object_count = 0, objects_read = 0;
  blfx::system_time start{}, last{};
  // +64..+75 (docs/format-notes.md §18): the header's 0x58 and 0x5C as held,
  // and the time zone the reader derived (time_zone_of): valid 1, daylight
  // saving and offset only when valid, else all three 0.
  std::uint32_t start_ns = 0, last_ns = 0;
  std::uint8_t time_zone_valid = 0, daylight_saving = 0;
  std::int16_t utc_offset = 0;
};

statistics_values values_of(const blfx::file_info& fi) noexcept {
  statistics_values v;
  v.application_id = fi.application_id;
  v.major = fi.application_major;
  v.minor = fi.application_minor;
  v.build = fi.application_build;
  v.file_size = fi.file_length;
  v.uncompressed_size = fi.uncompressed_size;
  v.object_count = fi.object_count;
  // Saturates as the header's object count does.
  constexpr std::uint64_t most = std::numeric_limits<std::uint32_t>::max();
  v.objects_read = static_cast<std::uint32_t>(fi.objects_read < most ? fi.objects_read : most);
  v.start = fi.measurement_start;
  v.last = fi.last_object_time;
  v.start_ns = fi.measurement_start_ns;
  v.last_ns = fi.last_object_time_ns;
  if (fi.time_zone) {
    v.time_zone_valid = 1;
    v.daylight_saving = fi.time_zone->daylight_saving ? 1 : 0;
    v.utc_offset = fi.time_zone->utc_offset_minutes;
  }
  return v;
}

// The larger statistics structure's size: no member lies past it.
constexpr std::size_t statistics_ex_size = 136;
static_assert(sizeof(VBLFileStatisticsEx) == statistics_ex_size);

// Writes the `Size` bytes at `bytes` at offset `Offset` of the caller's
// structure when the whole member lies within `limit` bytes; a member the
// limit cuts is not written. Every member lies within the larger structure
// (checked at compile time), so Offset + Size cannot overflow.
template <std::size_t Offset, std::size_t Size>
void put(unsigned char* out, std::size_t limit, const void* bytes) noexcept {
  static_assert(Size <= statistics_ex_size && Offset <= statistics_ex_size - Size,
                "a statistics member lies within the larger structure");
  if (Offset + Size <= limit) {
    std::memcpy(out + Offset, bytes, Size);
  }
}

template <std::size_t Offset>
void put_time(unsigned char* out, std::size_t limit, const blfx::system_time& t) noexcept {
  const std::uint16_t f[8] = {t.year, t.month, t.day_of_week, t.day, t.hour, t.minute, t.second, t.millisecond};
  static_assert(sizeof f == 16);
  put<Offset, sizeof f>(out, limit, f);
}

// Fills the statistics structure at `out` whose own size is `own_size` (32
// or 136): every member that lies wholly within min(the size field, own
// size). The size field is read but never written; below 4 nothing is
// written and the call fails. The structure is reached only through byte
// copies at fixed offsets, never through its type.
int fill_statistics(BLHANDLE handle, void* out, std::uint32_t own_size) {
  if (out == nullptr) {
    return 0;
  }
  return with_entry(handle, handle_kind::any, [&](handle_entry& e) {
    auto* const bytes = static_cast<unsigned char*>(out);
    std::uint32_t stated = 0;
    std::memcpy(&stated, bytes, sizeof stated);
    if (stated < 4) {
      return false;
    }
    const std::uint32_t limit = stated < own_size ? stated : own_size;
    const statistics_values v = values_of(e.read ? e.read->info() : e.write->statistics());
    put<4, sizeof v.application_id>(bytes, limit, &v.application_id);
    put<5, sizeof v.major>(bytes, limit, &v.major);
    put<6, sizeof v.minor>(bytes, limit, &v.minor);
    put<7, sizeof v.build>(bytes, limit, &v.build);
    put<8, sizeof v.file_size>(bytes, limit, &v.file_size);
    put<16, sizeof v.uncompressed_size>(bytes, limit, &v.uncompressed_size);
    put<24, sizeof v.object_count>(bytes, limit, &v.object_count);
    put<28, sizeof v.objects_read>(bytes, limit, &v.objects_read);
    if (own_size > 32) {
      put_time<32>(bytes, limit, v.start);
      put_time<48>(bytes, limit, v.last);
      put<64, sizeof v.start_ns>(bytes, limit, &v.start_ns);
      put<68, sizeof v.time_zone_valid>(bytes, limit, &v.time_zone_valid);
      put<69, sizeof v.daylight_saving>(bytes, limit, &v.daylight_saving);
      put<70, sizeof v.utc_offset>(bytes, limit, &v.utc_offset);
      put<72, sizeof v.last_ns>(bytes, limit, &v.last_ns);
      const unsigned char reserved[60] = {};
      put<76, sizeof reserved>(bytes, limit, reserved);
    }
    return true;
  });
}

// ---------------------------------------------------------------------------
// Seeking (docs/format-notes.md §16)

using seek_callback = int(BLFX_CALLBACK_CALL*)(void*, float);

// The caller's progress callback, called at most once per `period_ms`
// milliseconds (0: no limit): always at the scan's start, then when the
// period has passed since the last call.
struct seek_progress {
  seek_callback callback = nullptr;
  void* argument = nullptr;
  std::uint16_t period_ms = 0;
  bool called = false;
  std::chrono::steady_clock::time_point last{};
};

bool report_progress(void* context, double progress) {
  auto& p = *static_cast<seek_progress*>(context);
  if (p.callback == nullptr) {
    return false;
  }
  const auto now = std::chrono::steady_clock::now();
  if (p.called && p.period_ms != 0 && now - p.last < std::chrono::milliseconds(p.period_ms)) {
    return false;
  }
  p.called = true;
  p.last = now;
  // The reader reports values in [0, 1], which a float keeps in [0, 1].
  return p.callback(p.argument, static_cast<float>(progress)) != 0;
}

// ---------------------------------------------------------------------------
// Comment attributes (docs/format-notes.md §15, §18)

// The platform's wide character, the unit the getters return.
constexpr int wchar_width = static_cast<int>(sizeof(wchar_t));
static_assert(wchar_width == 2 || wchar_width == 4);

// `part` (the attribute's name or value) in the platform's wchar_t units,
// converted by the one converter (format-notes §14): how many there are,
// the terminator not counted. Empty for a malformed attribute, whose width
// is unknown: it has no text to convert (give_text() gives it empty text).
std::optional<std::uint64_t> wide_units_of(const blfx::comment_attribute& a, const std::vector<std::byte>& part) {
  if (a.malformed || (a.width != 2 && a.width != 4)) {
    return std::nullopt;
  }
  return blfx::detail::count_converted({part, a.width}, wchar_width);
}

// Gives `part` to the caller: with `*bytes` at least the size it needs
// (its units and a terminator, in bytes) and a buffer, writes them and that
// size to `*bytes` and returns true; with a smaller `*bytes` (or no
// buffer) writes only the needed size to `*bytes` and returns false. A
// malformed attribute gives empty text, the terminator alone (one
// wchar_t), so that a caller enumerating by index with a size probe and a
// retry at the size given back always gets an answer and goes on to the
// next index; name_is() still never finds it. A size past 32 bits fails
// with nothing written. The units are written little-endian (convert_into),
// which is the platform's own wchar_t order: blfx builds for little-endian
// hosts only (blfx/endian.hpp).
bool give_text(const blfx::comment_attribute& a, const std::vector<std::byte>& part, wchar_t* out,
               std::uint32_t* bytes) {
  const std::optional<std::uint64_t> converted = wide_units_of(a, part);
  const std::uint64_t units = converted.value_or(0);  // malformed: empty
  // The units count at most the part's bytes / 2, which fits; the product
  // is checked against 32 bits below.
  const std::uint64_t needed = (units + 1) * sizeof(wchar_t);
  if (needed > std::numeric_limits<std::uint32_t>::max()) {
    return false;
  }
  if (out == nullptr || *bytes < needed) {
    *bytes = static_cast<std::uint32_t>(needed);
    return false;
  }
  if (converted) {
    const std::size_t text_bytes = static_cast<std::size_t>(units) * sizeof(wchar_t);
    blfx::detail::convert_into({part, a.width}, wchar_width,
                               std::span<std::byte>(reinterpret_cast<std::byte*>(out), text_bytes));
  }
  out[static_cast<std::size_t>(units)] = L'\0';
  *bytes = static_cast<std::uint32_t>(needed);
  return true;
}

// Whether the attribute's name, converted to wchar_t, is exactly `name`.
// A malformed attribute never matches, the empty name included. Names are
// compared after conversion, so invalid units compare as the U+FFFD they
// become: a `name` holding U+FFFD, or two names that differ only in their
// invalid units, match the first such attribute in the listed (sorted)
// order.
bool name_is(const blfx::comment_attribute& a, std::wstring_view name) {
  const std::optional<std::uint64_t> units = wide_units_of(a, a.name);
  if (!units || *units != name.size()) {  // no units: malformed
    return false;
  }
  std::wstring converted(name.size(), L'\0');
  blfx::detail::convert_into({a.name, a.width}, wchar_width,
                             std::span<std::byte>(reinterpret_cast<std::byte*>(converted.data()),
                                                  converted.size() * sizeof(wchar_t)));
  return converted == name;
}

// The attributes a handle lists (format-notes §18), in this order: on a
// read handle, the file's (tail().comment_attributes(): those with a key,
// sorted by it, then the malformed ones and those with no key) merged with
// the attributes set on the handle (`own`, sorted by the same key), an own
// attribute standing in for the file's of the same key, then the file's
// with no key; on a write handle, the attributes set so far alone (`own`).
// Nothing is allocated: the keys are compared in place.
struct attribute_listing {
  std::span<const blfx::comment_attribute> file;
  const blfx::detail::attribute_store* own = nullptr;

  [[nodiscard]] bool own_empty() const noexcept { return own == nullptr || own->empty(); }

  // Calls visit(attribute) for each in the listed order until it returns
  // true; returns whether one did.
  template <class Visit>
  bool each(Visit&& visit) const {
    using store_iterator = blfx::detail::attribute_store::const_iterator;
    store_iterator it{};
    store_iterator end{};
    if (own != nullptr) {
      it = own->begin();
      end = own->end();
    }
    std::size_t i = 0;
    while (i < file.size()) {
      const blfx::comment_attribute& f = file[i];
      // The file's attributes with no key are last in its list: from the
      // first of them on, the merge is over.
      const std::optional<int> order =
          f.malformed ? std::nullopt
                      : blfx::detail::compare_attribute_key(
                            f.name, f.width, it != end ? std::u16string_view(it->first) : std::u16string_view());
      if (!order) {
        break;
      }
      if (it == end || *order < 0) {
        if (visit(f)) {
          return true;
        }
        ++i;
        continue;
      }
      if (*order == 0) {
        ++i;  // the attribute set on the handle replaces the file's
      }
      if (visit(it->second)) {
        return true;
      }
      ++it;
    }
    for (; it != end; ++it) {
      if (visit(it->second)) {
        return true;
      }
    }
    for (; i < file.size(); ++i) {
      if (visit(file[i])) {
        return true;
      }
    }
    return false;
  }

  [[nodiscard]] std::size_t count() const {
    if (own_empty()) {
      return file.size();
    }
    std::size_t n = 0;
    (void)each([&n](const blfx::comment_attribute&) {
      ++n;
      return false;
    });
    return n;
  }

  // The attribute at `index` in the listed order; null past the end.
  [[nodiscard]] const blfx::comment_attribute* at(std::uint64_t index) const {
    if (own_empty()) {
      return index < file.size() ? &file[static_cast<std::size_t>(index)] : nullptr;
    }
    const blfx::comment_attribute* found = nullptr;
    std::uint64_t k = 0;
    (void)each([&](const blfx::comment_attribute& a) {
      if (k++ == index) {
        found = &a;
        return true;
      }
      return false;
    });
    return found;
  }
};

// Whether what listing_of() lists can be told: false when a read handle's
// source failed while its closing tail was checked (reader::check_tail()).
bool can_list(handle_entry& e) { return !e.read || e.read->check_tail().has_value(); }

// What `e` lists: a write handle's attributes set so far, or a read
// handle's file attributes and those set on it.
attribute_listing listing_of(handle_entry& e) {
  if (e.write) {
    return attribute_listing{{}, blfx::detail::writer_access::pending_attributes(*e.write)};
  }
  return attribute_listing{e.read->tail().comment_attributes(), &e.own_attributes};
}

// `text` (the platform's wchar_t units) as UTF-16 code units: copied as
// they are where wchar_t is 2 bytes (unpaired surrogates included), else
// converted, each character above U+FFFF becoming a surrogate pair; empty
// when a 4-byte unit has no UTF-16 form (a surrogate value or a value above
// U+10FFFF), the conversion rule of type-118 writes (format-notes §14).
std::optional<std::u16string> utf16_of(std::wstring_view text) {
  const auto bytes = std::as_bytes(std::span<const wchar_t>(text.data(), text.size()));
  if constexpr (wchar_width == 2) {
    std::u16string out(text.size(), u'\0');
    std::memcpy(out.data(), bytes.data(), bytes.size());
    return out;
  } else {
    const std::optional<std::uint64_t> units = blfx::detail::count_valid({bytes, wchar_width}, 2);
    if (!units) {
      return std::nullopt;
    }
    std::u16string out(static_cast<std::size_t>(*units), u'\0');
    (void)blfx::detail::convert_into({bytes, wchar_width}, 2,
                                     std::as_writable_bytes(std::span<char16_t>(out.data(), out.size())));
    return out;
  }
}

}  // namespace

// ---------------------------------------------------------------------------
// Opening and closing
// ---------------------------------------------------------------------------

BLHANDLE BLFX_CALL BLCreateFile(const char* fileName, uint32_t access) {
  return create<char>(fileName, access, nullptr, path_from_narrow);
}

BLHANDLE BLFX_CALL BLCreateFileW(const wchar_t* fileName, uint32_t access) {
  return create<wchar_t>(fileName, access, nullptr, path_from_wide);
}

BLHANDLE BLFX_CALL BLCreateFileEx(const char* fileName, uint32_t access, const char* provider, const char* host) {
  (void)host;  // not used
  return create<char>(fileName, access, provider, path_from_narrow);
}

BLHANDLE BLFX_CALL BLCreateFileExW(const wchar_t* fileName, uint32_t access, const wchar_t* provider,
                                   const wchar_t* host) {
  (void)host;  // not used
  return create<wchar_t>(fileName, access, provider, path_from_wide);
}

// As the Ex create functions; the callback is kept with the handle and
// never called (docs/format-notes.md §19).
BLHANDLE BLFX_CALL BLCreateFileEx2(const char* fileName, uint32_t access, const char* provider, const char* host,
                                   IBLCallback* callback) {
  (void)host;  // not used
  return create<char>(fileName, access, provider, path_from_narrow, callback);
}

BLHANDLE BLFX_CALL BLCreateFileEx2W(const wchar_t* fileName, uint32_t access, const wchar_t* provider,
                                    const wchar_t* host, IBLCallback* callback) {
  (void)host;  // not used
  return create<wchar_t>(fileName, access, provider, path_from_wide, callback);
}

// As BLCreateFileEx2W. providerInfo belongs to an external provider, which
// blfx does not have: it is never read, whatever it points to.
BLHANDLE BLFX_CALL BLCreateFileEx3W(const wchar_t* fileName, uint32_t access, const wchar_t* provider,
                                    void* providerInfo, const wchar_t* host, IBLCallback* callback) {
  (void)providerInfo;  // never dereferenced
  (void)host;          // not used
  return create<wchar_t>(fileName, access, provider, path_from_wide, callback);
}

int BLFX_CALL BLCloseHandle(BLHANDLE handle) {
  try {
    // A close from the seek's callback on the handle being sought fails and
    // leaves the handle open: checked before the handle is removed, since
    // the seek holds the entry's mutex on this thread.
    if (const std::shared_ptr<handle_entry> found = registry().find(handle); found && reentered(*found)) {
      return 0;
    }
    // Removed first: from here on no call finds the handle, and a call
    // already holding the entry sees `closed` once it gets the mutex.
    const std::shared_ptr<handle_entry> entry = registry().remove(handle);
    if (!entry) {
      return 0;
    }
    const std::lock_guard<std::mutex> lock(entry->mutex);
    entry->closed = true;
    // The read state goes before the reader: no held view outlives the
    // reader it points into, and the blocks (with the entry a free kept)
    // and read records are freed here even while another call still holds
    // the entry. Allocates nothing.
    entry->reading.forget();
    entry->reading.release_blocks();
    entry->reading.read_records.clear();
    int result = 1;
    if (entry->write) {
      try {
        result = entry->write->close() ? 1 : 0;
      } catch (...) {
        result = 0;
      }
      // Destroyed here, under the entry's mutex, on both paths. After a
      // throw (an allocation failure) its close() was interrupted, and the
      // writer's destructor calls it again, which finishes the file as far
      // as it can (format-notes §18): a 0 from such a close can leave a
      // finished file. Either way the file is released before this call
      // returns, and no later holder of the entry closes it again.
      entry->write.reset();
    }
    entry->read.reset();
    return result;
  } catch (...) {
    return 0;
  }
}

// ---------------------------------------------------------------------------
// Writing
// ---------------------------------------------------------------------------

int BLFX_CALL BLSetApplication(BLHANDLE handle, uint8_t applicationId, uint8_t major, uint8_t minor,
                               uint8_t build) {
  return with_entry(handle, handle_kind::writer, [&](handle_entry& e) {
    return e.write->set_application(applicationId, major, minor, build).has_value();
  });
}

int BLFX_CALL BLSetWriteOptions(BLHANDLE handle, uint32_t compressionLevel, uint32_t flags) {
  (void)flags;  // accepted and ignored (docs/format-notes.md §18)
  return with_entry(handle, handle_kind::writer, [&](handle_entry& e) {
    // A level above 9 acts as 9 (docs/format-notes.md §4); limited here, in
    // 32 bits, so no level becomes a negative int.
    const int level = static_cast<int>(compressionLevel < 9u ? compressionLevel : 9u);
    return e.write->set_compression_level(level).has_value();
  });
}

int BLFX_CALL BLSetMeasurementStartTime(BLHANDLE handle, SYSTEMTIME* startTime) {
  if (startTime == nullptr) {
    return 0;
  }
  return with_entry(handle, handle_kind::writer, [&](handle_entry& e) {
    const blfx::system_time t{startTime->wYear,   startTime->wMonth,  startTime->wDayOfWeek,
                              startTime->wDay,    startTime->wHour,   startTime->wMinute,
                              startTime->wSecond, startTime->wMilliseconds};
    return e.write->set_measurement_start(t).has_value();
  });
}

// BLSetMeasurementStartTime2 (BINLOG manual §2.20; format-notes §2, §18):
// any non-zero flag byte counts as set (format-notes §2); daylight saving and
// the offset only with a valid time zone, as the writer stores them.
int BLFX_CALL BLSetMeasurementStartTime2(BLHANDLE handle, SYSTEMTIME* startTime, uint32_t startTimeNs,
                                         uint8_t timezoneInfoValid, int16_t utcOffset, uint8_t isDST) {
  if (startTime == nullptr) {
    return 0;
  }
  return with_entry(handle, handle_kind::writer, [&](handle_entry& e) {
    const blfx::system_time t{startTime->wYear,   startTime->wMonth,  startTime->wDayOfWeek,
                              startTime->wDay,    startTime->wHour,   startTime->wMinute,
                              startTime->wSecond, startTime->wMilliseconds};
    std::optional<blfx::time_zone_info> zone;
    if (timezoneInfoValid != 0) {
      zone = blfx::time_zone_info{utcOffset, isDST != 0};
    }
    return e.write->set_measurement_start(t, startTimeNs, zone).has_value();
  });
}

namespace {

// BLWriteObject's fill of a planned disk form (writer_access::fill_ref).
struct disk_fill {
  const blfx::detail::cabi::disk_plan* plan;
  const blfx::detail::cabi::memory_layout* layout;
  const unsigned char* object;

  static bool run(const void* context, std::span<std::byte> out) noexcept {
    const auto* f = static_cast<const disk_fill*>(context);
    return blfx::detail::cabi::fill_disk_form(*f->plan, *f->layout, f->object, out);
  }
};

// BLWriteObject for a variable-length type: its structure converted to the
// disk form, its size field not used (docs/format-notes.md §11, §18). The
// plan reads each length and pointer once and computes the size; the fill
// then builds the object straight into the writer's span of that size (the
// current container when it fits) and writes the signature and the type
// number the caller checked ("LOBJ", the type its layout was found for), not
// a second read of the caller's memory, which another thread may change in
// between.
bool write_converted(blfx::writer& w, const blfx::detail::cabi::memory_layout& layout, const unsigned char* bytes,
                     std::uint64_t max_object_size) {
  const std::optional<blfx::detail::cabi::disk_plan> plan =
      blfx::detail::cabi::plan_disk_form(layout, bytes, blfx::writer_options{}.wide_char_width, max_object_size);
  if (!plan) {
    return false;
  }
  const disk_fill fill{&*plan, &layout, bytes};
  return blfx::detail::writer_access::write_disk_form(w, plan->size, {&fill, &disk_fill::run}).has_value();
}

// BLWriteObject's fill of a type that is not converted: one copy of the
// caller's first-read size bytes (write_given), refused (false) when the
// copy's signature, size field or type is not what the first read found.
struct given_fill {
  const unsigned char* object;
  std::uint32_t size;
  std::uint32_t type;
  blfx::detail::cabi::copy_fn copy;

  static bool run(const void* context, std::span<std::byte> out) noexcept {
    const auto* f = static_cast<const given_fill*>(context);
    if (out.size() != f->size) {
      return false;
    }
    if (f->copy == nullptr) {
      std::memcpy(out.data(), f->object, out.size());
    } else {
      f->copy(out.data(), f->object, out.size());
    }
    std::uint32_t signature = 0;
    std::uint32_t size = 0;
    std::uint32_t type = 0;
    std::memcpy(&signature, out.data(), sizeof signature);
    std::memcpy(&size, out.data() + 8, sizeof size);
    std::memcpy(&type, out.data() + 12, sizeof type);
    return signature == BL_OBJ_SIGNATURE && size == f->size && type == f->type;
  }
};

}  // namespace

bool blfx::detail::cabi::write_given(blfx::writer& w, const unsigned char* object, std::uint32_t size,
                                     std::uint32_t type, copy_fn copy) {
  // The writer's span is exactly `size` bytes (write_disk_form builds the
  // object in a span of the size it is given), so the copy reads exactly
  // them; the writer's checks then read only the copy.
  const given_fill fill{object, size, type, copy};
  return blfx::detail::writer_access::write_disk_form(w, size, {&fill, &given_fill::run}).has_value();
}

int BLFX_CALL BLWriteObject(BLHANDLE handle, VBLObjectHeaderBase* object) {
  if (object == nullptr) {
    return 0;
  }
  return with_entry(handle, handle_kind::writer, [&](handle_entry& e) {
    const auto* const bytes = reinterpret_cast<const unsigned char*>(object);
    // The base header's 16 bytes are the only ones read before the checks
    // every type gets: the signature, a size of at least 16, and never a
    // log container (docs/format-notes.md §18).
    std::uint32_t signature = 0;
    std::uint32_t size = 0;
    std::uint32_t type = 0;
    std::memcpy(&signature, bytes, sizeof signature);
    std::memcpy(&size, bytes + 8, sizeof size);
    std::memcpy(&type, bytes + 12, sizeof type);
    if (signature != BL_OBJ_SIGNATURE || size < 16 || type == BL_OBJ_TYPE_LOG_CONTAINER) {
      return false;
    }
    // The reader's default object cap, a constant: no reader_options is made
    // on a call.
    constexpr std::uint64_t max_object_size = blfx::reader_options{}.max_object_size;
    // A variable-length type: converted to its disk form (write_converted).
    if (const blfx::detail::cabi::memory_layout* layout = blfx::detail::cabi::find_memory_layout(type)) {
      return write_converted(*e.write, *layout, bytes, max_object_size);
    }
    // Every other type: exactly the first-read size field's bytes, copied
    // once (write_given); no byte past them is read (docs/format-notes.md
    // §3, §18).
    if (size > max_object_size) {
      return false;
    }
    return blfx::detail::cabi::write_given(*e.write, bytes, size, type);
  });
}

int BLFX_CALL BLFlushFileBuffers(BLHANDLE handle, uint32_t flags) {
  return with_entry(handle, handle_kind::writer, [&](handle_entry& e) {
    // Bit 0 closes the current container, bit 1 flushes the file; other
    // bits are ignored (docs/format-notes.md §18).
    // With neither bit the writer's state still decides: a failed or
    // closing writer fails the call, as with the other flags.
    const std::uint32_t bits = flags & 3u;
    return e.write->flush(static_cast<blfx::flush_mode>(bits)).has_value();
  });
}

int BLFX_CALL BLSetCommentAttributeString(BLHANDLE handle, const wchar_t* name, const wchar_t* value) {
  if (name == nullptr || value == nullptr) {
    return 0;
  }
  return with_entry(handle, handle_kind::any, [&](handle_entry& e) {
    // The text at width 2 on every platform, as the reference library 5.9
    // writes it (format-notes §15, §18).
    std::optional<std::u16string> n = utf16_of(name);
    std::optional<std::u16string> v = utf16_of(value);
    if (!n || !v) {
      return false;
    }
    if (e.write) {
      return e.write->set_comment_attribute(*n, *v).has_value();
    }
    // A read handle keeps the attribute itself, the file untouched; its key
    // is the name's UTF-16 code units, attribute_key() of its width-2 text.
    blfx::comment_attribute a;
    a.width = 2;
    const auto name_bytes = std::as_bytes(std::span<const char16_t>(n->data(), n->size()));
    const auto value_bytes = std::as_bytes(std::span<const char16_t>(v->data(), v->size()));
    a.name.assign(name_bytes.begin(), name_bytes.end());
    a.value.assign(value_bytes.begin(), value_bytes.end());
    e.own_attributes.insert_or_assign(std::move(*n), std::move(a));
    return true;
  });
}

// BLWriteMetadata (BINLOG manual §2.29; format-notes §12.1, §18): the
// writer's write_metadata. A null pointer, a length of 0 or of 2^24 and
// more (checked before the span is made), a read handle, a version field
// below 4010600, the tail cap, a busy, closed or failed writer: 0, nothing
// written. Any type byte is accepted, before and after objects.
int BLFX_CALL BLWriteMetadata(BLHANDLE handle, const char* data, uint32_t length, uint8_t type) {
  if (data == nullptr || length == 0 || length >= (uint32_t{1} << 24)) {
    return 0;
  }
  return with_entry(handle, handle_kind::writer, [&](handle_entry& e) {
    const std::span<const std::byte> document{reinterpret_cast<const std::byte*>(data), length};
    return e.write->write_metadata(document, type).has_value();
  });
}

// ---------------------------------------------------------------------------
// Reading
// ---------------------------------------------------------------------------

int BLFX_CALL BLPeekObject(BLHANDLE handle, VBLObjectHeaderBase* base) {
  if (base == nullptr) {
    return 0;
  }
  return with_entry(handle, handle_kind::reader, [&](handle_entry& e) {
    return blfx::detail::cabi::peek_object(*e.read, e.reading, reinterpret_cast<unsigned char*>(base));
  });
}

int BLFX_CALL BLPeekTimestamp(BLHANDLE handle, const VBLObjectHeaderBase* base, uint64_t* timestampNs) {
  // The caller's header is required but not read: the value comes from the
  // announced object alone (docs/format-notes.md §16).
  if (base == nullptr || timestampNs == nullptr) {
    return 0;
  }
  return with_entry(handle, handle_kind::reader, [&](handle_entry& e) {
    const std::optional<std::uint64_t> key = blfx::detail::cabi::peek_timestamp(e.reading);
    if (!key) {
      return false;  // *timestampNs unchanged
    }
    *timestampNs = *key;
    return true;
  });
}

int BLFX_CALL BLSkipObject(BLHANDLE handle, VBLObjectHeaderBase* base) {
  if (base == nullptr) {
    return 0;
  }
  return with_entry(handle, handle_kind::reader, [&](handle_entry& e) {
    return blfx::detail::cabi::skip_object(*e.read, e.reading, reinterpret_cast<const unsigned char*>(base));
  });
}

int BLFX_CALL BLReadObjectSecure(BLHANDLE handle, VBLObjectHeaderBase* object, size_t size) {
  if (object == nullptr) {
    return 0;
  }
  return with_entry(handle, handle_kind::reader, [&](handle_entry& e) {
    return blfx::detail::cabi::read_object_secure(*e.read, e.reading, reinterpret_cast<unsigned char*>(object),
                                                  size);
  });
}

int BLFX_CALL BLReadObject(BLHANDLE handle, VBLObjectHeaderBase* object) {
  // The read without a buffer size always fails and leaves the stream as it
  // was, an object announced by a peek still pending (docs/format-notes.md
  // §18).
  (void)handle;
  (void)object;
  return 0;
}

int BLFX_CALL BLFreeObject(BLHANDLE handle, VBLObjectHeaderBase* object) {
  if (object == nullptr) {
    return 0;
  }
  return with_entry(handle, handle_kind::reader, [&](handle_entry& e) {
    return blfx::detail::cabi::free_object(e.reading, reinterpret_cast<const unsigned char*>(object));
  });
}

int BLFX_CALL BLSeekTime(BLHANDLE handle, uint64_t timestampNs, void* argument,
                         int(BLFX_CALLBACK_CALL* callback)(void*, float), uint16_t periodMs) {
  return with_entry(handle, handle_kind::reader, [&](handle_entry& e) {
    // While the seek runs, a call on this handle from this thread (the
    // callback calling back in) fails at once instead of locking again.
    const seeking_scope scope(e);
    // Every outcome drops the announced object, and the reader is about to
    // move: the held view (read_state::taken) goes first. A seek that
    // throws (an allocation failure) leaves the reader where it was, but
    // the seek's start has invalidated the held view, so an object a
    // refused read held is lost then too: the next peek names the object
    // after it (docs/format-notes.md §16, §18).
    e.reading.forget();
    seek_progress progress;
    progress.callback = callback;
    progress.argument = argument;
    progress.period_ms = periodMs;
    const blfx::detail::seek_hook hook{report_progress, &progress};
    auto sought = blfx::detail::reader_access::seek_time(*e.read, timestampNs, hook);
    // Found: 1. No object at or after the target, a cancel (positioned
    // where the scan started) and an error (the strict reader at its end):
    // 0.
    return sought.has_value() && sought.value() == blfx::detail::hooked_seek::found;
  });
}

// BLEnumMetadata (BINLOG manual §2.30; docs/format-notes.md §15, §18): the
// enumeration over the read handle's reader (its source and what its open
// kept), the reader's read state untouched. Each document goes to the
// callback in its own buffer of length + 1 bytes with a NUL after the
// document, freed when the callback returns. 1 whatever the enumeration
// met (as the reference library returns), 0 for a write handle or a null
// callback, and, through with_entry, when an allocation fails.
int BLFX_CALL BLEnumMetadata(BLHANDLE handle, BLEnumMetadataCallback callback, void* context) {
  if (callback == nullptr) {
    return 0;
  }
  return with_entry(handle, handle_kind::reader, [&](handle_entry& e) {
    // While it runs, a call on this handle from the callback fails at once.
    const enumerating_scope scope(e);
    struct target {
      BLEnumMetadataCallback callback;
      void* context;
    } to{callback, context};
    const auto visit = [](void* p, const blfx::metadata_document& d) -> bool {
      const target& t = *static_cast<const target*>(p);
      const std::size_t n = d.data.size();  // below 2^24
      auto copy = std::make_unique_for_overwrite<char[]>(n + 1);
      std::memcpy(copy.get(), d.data.data(), n);
      copy[n] = '\0';
      return t.callback(copy.get(), static_cast<uint32_t>(n), d.type, t.context) != 0;
    };
    (void)blfx::detail::reader_access::for_each_metadata(*e.read, &to, visit);
    return true;
  });
}

// ---------------------------------------------------------------------------
// Statistics and comment attributes
// ---------------------------------------------------------------------------

int BLFX_CALL BLGetFileStatistics(BLHANDLE handle, VBLFileStatistics* statistics) {
  return fill_statistics(handle, statistics, 32);
}

int BLFX_CALL BLGetFileStatisticsEx(BLHANDLE handle, VBLFileStatisticsEx* statistics) {
  return fill_statistics(handle, statistics, 136);
}

int BLFX_CALL BLGetNumCommentAttributes(BLHANDLE handle, uint32_t* count) {
  if (count == nullptr) {
    return 0;
  }
  return with_entry(handle, handle_kind::any, [&](handle_entry& e) {
    if (!can_list(e)) {
      return false;
    }
    const std::size_t n = listing_of(e).count();
    constexpr std::size_t most = std::numeric_limits<std::uint32_t>::max();
    *count = static_cast<std::uint32_t>(n < most ? n : most);
    return true;
  });
}

int BLFX_CALL BLGetCommentAttributeName(BLHANDLE handle, uint32_t index, wchar_t* name, uint32_t* sizeInBytes) {
  if (sizeInBytes == nullptr) {
    return 0;
  }
  return with_entry(handle, handle_kind::any, [&](handle_entry& e) {
    if (!can_list(e)) {
      if (name != nullptr) {
        *sizeInBytes = 0;  // as for an index past the list (below)
      }
      return false;
    }
    // The index is the attribute's place in the listed order: ascending
    // UTF-16 code units of the name, one per name, malformed ones last
    // (format-notes §15, §18), on a write handle as on a read handle.
    const blfx::comment_attribute* a = listing_of(e).at(index);
    if (a == nullptr) {
      // As the reference library (format-notes §18): the size set to 0, or
      // left as it was when no buffer is given.
      if (name != nullptr) {
        *sizeInBytes = 0;
      }
      return false;
    }
    return give_text(*a, a->name, name, sizeInBytes);
  });
}

int BLFX_CALL BLGetCommentAttributeString(BLHANDLE handle, const wchar_t* name, wchar_t* value,
                                          uint32_t* sizeInBytes) {
  if (name == nullptr || sizeInBytes == nullptr) {
    return 0;
  }
  return with_entry(handle, handle_kind::any, [&](handle_entry& e) {
    const std::wstring_view wanted(name);
    // The first attribute in the listed order with that name (each name is
    // listed once; only names that differ in invalid units can match the
    // same `wanted`, format-notes §18); a malformed one
    // (empty by index) never matches, not even the empty name. An unknown
    // name returns 0 with *sizeInBytes set to 0 and nothing written to the
    // buffer, or with *sizeInBytes left as it was when no buffer is given,
    // as the reference library does (format-notes §18). The same on a
    // write handle.
    // A read handle's own attribute of that name answers first: it is the
    // one the caller set (another can match `wanted` only through invalid
    // units of the file's).
    const blfx::comment_attribute* found = nullptr;
    for (const auto& own : e.own_attributes) {
      if (name_is(own.second, wanted)) {
        found = &own.second;
        break;
      }
    }
    if (found == nullptr) {
      if (!can_list(e)) {
        if (value != nullptr) {
          *sizeInBytes = 0;  // as for an unknown name
        }
        return false;
      }
      (void)listing_of(e).each([&](const blfx::comment_attribute& a) {
        if (name_is(a, wanted)) {
          found = &a;
          return true;
        }
        return false;
      });
    }
    if (found != nullptr) {
      return give_text(*found, found->value, value, sizeInBytes);
    }
    if (value != nullptr) {
      *sizeInBytes = 0;
    }
    return false;
  });
}
