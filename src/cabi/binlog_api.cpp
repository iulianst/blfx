// The binlog-compatible C interface's functions (docs/format-notes.md §16,
// §17, §18): opening and closing handles, the writer's setters, writing
// objects (with the memory-to-disk conversion of memory_form.hpp),
// flushing, peeking, skipping and reading objects (read_state.hpp),
// statistics and the comment-attribute count. Freeing, seeking and the
// comment-attribute getters follow in later changes.
//
// Every function looks its handle up in the registry (handles.hpp) and
// refuses one the registry does not hold, checks its pointers for null,
// catches every exception (std::bad_alloc included) and returns 0 on any
// failure; the create functions return BLINVALID_HANDLE_VALUE instead. No
// function writes past a size the caller gave.
#include <blfx/binlog_compat.h>

#include "handles.hpp"
#include "memory_form.hpp"
#include "read_state.hpp"

#include <blfx/file_info.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>
#include <blfx/system_time.hpp>
#include <blfx/writer.hpp>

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
#include <utility>

namespace {

using blfx::detail::cabi::handle_entry;
using blfx::detail::cabi::registry;

// The access modes (the Windows generic access bits; docs/format-notes.md
// §18). Exactly these three values open a file.
constexpr std::uint32_t access_read = 0x80000000u;
constexpr std::uint32_t access_write = 0x40000000u;
constexpr std::uint32_t access_read_write = access_read | access_write;  // opens for reading

enum class handle_kind { any, reader, writer };

// Runs `fn(entry)` on the open entry `handle` names, holding the entry's
// mutex; 0 when the handle names no open entry of `kind`, when `fn` returns
// false, and when anything throws. An entry holding neither a reader nor a
// writer counts as closed whatever its mark says (defence in depth: a
// `handle_kind::any` call reads whichever one is set).
template <class F>
int with_entry(BLHANDLE handle, handle_kind kind, F&& fn) {
  try {
    const std::shared_ptr<handle_entry> entry = registry().find(handle);
    if (!entry) {
      return 0;
    }
    const std::lock_guard<std::mutex> lock(entry->mutex);
    if (entry->closed || (!entry->read && !entry->write) || (kind == handle_kind::reader && !entry->read) ||
        (kind == handle_kind::writer && !entry->write)) {
      return 0;
    }
    return fn(*entry) ? 1 : 0;
  } catch (...) {
    return 0;
  }
}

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
// cannot fail.
BLHANDLE open_handle(const std::filesystem::path& path, std::uint32_t access) {
  const bool reading = access == access_read || access == access_read_write;
  const auto value = registry().take_value();
  if (!value) {
    return BLINVALID_HANDLE_VALUE;
  }
  registry().reserve(*value);
  reservation reserved(*value);
  auto entry = std::make_shared<handle_entry>();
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
// checked before any file is touched.
template <class Char, class ToPath>
BLHANDLE create(const Char* name, std::uint32_t access, const Char* provider, ToPath to_path) {
  try {
    // blfx has no external logging providers: a non-empty one is refused.
    if (name == nullptr || !access_valid(access) || provider_given(provider)) {
      return BLINVALID_HANDLE_VALUE;
    }
    const std::optional<std::filesystem::path> path = to_path(name);
    if (!path) {
      return BLINVALID_HANDLE_VALUE;
    }
    return open_handle(*path, access);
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
      const unsigned char reserved[72] = {};
      put<64, sizeof reserved>(bytes, limit, reserved);
    }
    return true;
  });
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

int BLFX_CALL BLCloseHandle(BLHANDLE handle) {
  try {
    // Removed first: from here on no call finds the handle, and a call
    // already holding the entry sees `closed` once it gets the mutex.
    const std::shared_ptr<handle_entry> entry = registry().remove(handle);
    if (!entry) {
      return 0;
    }
    const std::lock_guard<std::mutex> lock(entry->mutex);
    entry->closed = true;
    // The read state goes before the reader: no held view outlives the
    // reader it points into, and the blocks and read records are freed here
    // even while another call still holds the entry. Allocates nothing.
    entry->reading.forget();
    entry->reading.blocks.clear();
    entry->reading.read_records.clear();
    int result = 1;
    if (entry->write) {
      result = entry->write->close() ? 1 : 0;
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
    const std::uint64_t max_object_size = blfx::reader_options{}.max_object_size;
    // A variable-length type: its structure converted to the disk form, its
    // size field not used (docs/format-notes.md §11, §18). The conversion
    // writes the signature and the type number checked here ("LOBJ", the
    // type its layout was found for), not a second read of the caller's
    // memory, which another thread may change in between.
    if (const blfx::detail::cabi::memory_layout* layout = blfx::detail::cabi::find_memory_layout(type)) {
      if (!blfx::detail::cabi::build_disk_form(*layout, bytes, blfx::writer_options{}.wide_char_width,
                                               max_object_size, e.write_buffer)) {
        return false;
      }
      auto view = blfx::object_view::from_bytes(e.write_buffer);
      return view && e.write->write(view.value()).has_value();
    }
    // Every other type: exactly its size field's bytes, as given; no byte
    // past them is read (docs/format-notes.md §3, §18).
    if (size > max_object_size) {
      return false;
    }
    const std::span<const std::byte> given(reinterpret_cast<const std::byte*>(bytes), size);
    auto view = blfx::object_view::from_bytes(given);
    return view && e.write->write(view.value()).has_value();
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
  // Comment attributes are not written in this release (docs/format-notes.md
  // §18): every call fails, on any handle.
  (void)handle;
  (void)name;
  (void)value;
  return 0;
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
  return with_entry(handle, handle_kind::reader, [&](handle_entry& e) {
    const auto n = e.read->tail().comment_attributes().size();
    constexpr std::size_t most = std::numeric_limits<std::uint32_t>::max();
    *count = static_cast<std::uint32_t>(n < most ? n : most);
    return true;
  });
}
