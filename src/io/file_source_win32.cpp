// File source and file sink on Windows. Paths are opened through their wide
// (UTF-16) form, so any file name the file system holds can be used.
#include <blfx/io.hpp>

#include "../result_util.hpp"
#include "closing_sink.hpp"
#include "file_sink_registry.hpp"
#include "file_kind_win32.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace blfx {

namespace {

// ReadFile and WriteFile take a 32-bit length; larger requests are split.
constexpr std::size_t io_chunk = std::size_t{1} << 30;

// The message for a failed call; call it right after the failure.
std::string system_message(const char* what) {
  const DWORD code = GetLastError();
  return std::string(what) + " (Windows error " + std::to_string(code) + ")";
}

// Owns one Windows file handle; movable, so it can be held on the stack
// until the object that keeps it is made (a failed allocation then still
// closes it).
class handle {
public:
  explicit handle(HANDLE h) noexcept : h_(h) {}
  handle(handle&& other) noexcept : h_(other.h_) { other.h_ = INVALID_HANDLE_VALUE; }
  handle(const handle&) = delete;
  handle& operator=(const handle&) = delete;
  handle& operator=(handle&&) = delete;
  ~handle() {
    if (h_ != INVALID_HANDLE_VALUE) {
      CloseHandle(h_);
    }
  }
  HANDLE get() const noexcept { return h_; }
  // Gives up ownership: the caller closes the returned handle.
  HANDLE release() noexcept {
    const HANDLE h = h_;
    h_ = INVALID_HANDLE_VALUE;
    return h;
  }

private:
  HANDLE h_;
};

// The disk space a file sink reserves ahead of the data it appends
// (file_sink::reserve_ahead): nothing for a file below the first size, then
// at most four times what the file holds, and never more than the step.
constexpr std::uint64_t reserve_from = std::uint64_t{1} << 20;
constexpr std::uint64_t reserve_step = std::uint64_t{16} << 20;

// True for a plain file of a local NTFS volume, the only place where a file
// sink reserves disk space: there the space past the end of the file is no
// part of it (its size, what a reader sees, never changes) and is given back
// when the last handle to the file is closed, by the end of a program too.
// That was observed on NTFS, and not for a server's files, another file
// system, or a compressed, sparse or encrypted file. Any doubt is a no.
//
// In a 64-bit program Windows refuses a file information query whose buffer
// is not on an 8-byte boundary (ERROR_NOACCESS), also where the structure
// itself asks for less: hence each alignas(8) in this file.
bool can_reserve(HANDLE file) noexcept {
  alignas(8) FILE_BASIC_INFO basic{};
  constexpr DWORD unlike = FILE_ATTRIBUTE_COMPRESSED | FILE_ATTRIBUTE_SPARSE_FILE | FILE_ATTRIBUTE_ENCRYPTED |
                           FILE_ATTRIBUTE_REPARSE_POINT;
  if (!GetFileInformationByHandleEx(file, FileBasicInfo, &basic, sizeof basic) ||
      (basic.FileAttributes & unlike) != 0) {
    return false;
  }
  alignas(8) FILE_REMOTE_PROTOCOL_INFO remote{};
  if (GetFileInformationByHandleEx(file, FileRemoteProtocolInfo, &remote, sizeof remote) ||
      GetLastError() != ERROR_INVALID_PARAMETER) {  // what a local file's query fails with
    return false;
  }
  wchar_t name[16] = {};
  return GetVolumeInformationByHandleW(file, nullptr, 0, nullptr, nullptr, nullptr, name,
                                       static_cast<DWORD>(std::size(name))) &&
         std::wstring_view(name) == L"NTFS";
}

OVERLAPPED at_offset(std::uint64_t offset) noexcept {
  OVERLAPPED ov{};
  ov.Offset = static_cast<DWORD>(offset & 0xFFFFFFFFu);
  ov.OffsetHigh = static_cast<DWORD>(offset >> 32);
  return ov;
}

class file_source final : public byte_source {
public:
  file_source(handle h, std::uint64_t size) noexcept : h_(std::move(h)), size_(size) {}

  std::uint64_t size() const noexcept override { return size_; }

  result<void> read_at(std::uint64_t offset, std::span<std::byte> out) override {
    // Compared in u64 without forming offset + out.size(), which could wrap.
    if (offset > size_ || size_ - offset < out.size()) {
      return detail::fail(errc::truncated, "read past the end of the file", offset);
    }
    std::size_t done = 0;
    while (done < out.size()) {
      const std::size_t want = (out.size() - done < io_chunk) ? out.size() - done : io_chunk;
      OVERLAPPED ov = at_offset(offset + done);  // <= size_, checked above
      DWORD got = 0;
      if (!ReadFile(h_.get(), out.data() + done, static_cast<DWORD>(want), &got, &ov)) {
        if (GetLastError() == ERROR_HANDLE_EOF) {
          return detail::fail(errc::truncated, "the file became shorter while open", offset + done);
        }
        return detail::fail(errc::io_error, system_message("read failed"), offset + done);
      }
      if (got == 0) {
        return detail::fail(errc::truncated, "the file became shorter while open", offset + done);
      }
      done += got;
    }
    return {};
  }

private:
  handle h_;
  std::uint64_t size_;
};

class file_sink final : public detail::closing_sink {
public:
  explicit file_sink(handle h) noexcept : h_(std::move(h)) { detail::run_file_sink_constructed_hook(); }
  // Its registry entry lives in it, so it never moves (file_sink_registry.hpp).
  file_sink(const file_sink&) = delete;
  file_sink& operator=(const file_sink&) = delete;
  file_sink(file_sink&&) = delete;
  file_sink& operator=(file_sink&&) = delete;
  // A registered sink leaves the registry before its storage is freed.
  ~file_sink() override { hook_.unregister(); }

  // Puts the sink in the registry (create_file_sink() only, once the sink
  // is made); cannot fail.
  void enrol(detail::file_sink_registry& registry) noexcept { registry.insert(hook_, *this); }

  result<void> write(std::span<const std::byte> data) override {
    if (released()) {
      return closed_error();
    }
    reserve_ahead(data.size());
    // A write that fails may leave bytes past size_: see reserve_ahead(). Set
    // before the write, since making the error's message can throw.
    const reserving before = std::exchange(reserve_, reserving::never);
    auto r = write_range(size_, data);
    if (!r.has_value()) {
      return r;
    }
    reserve_ = before;
    size_ += data.size();  // write_range checked that it fits
    return {};
  }

  result<void> write_at(std::uint64_t offset, std::span<const std::byte> data) override {
    // Compared in u64 without forming offset + data.size(), which could wrap.
    if (offset > size_ || size_ - offset < data.size()) {
      return detail::fail(errc::invalid_argument, "rewrite past the end of the file", offset);
    }
    if (released()) {
      return closed_error();
    }
    return write_range(offset, data);
  }

  result<void> flush() override {
    if (released()) {
      return closed_error();
    }
    detail::count_file_sink_sync();
    if (!FlushFileBuffers(h_.get())) {
      return detail::fail(errc::io_error, system_message("flush failed"), size_);
    }
    return {};
  }

  result<void> flush_for_close(bool durable) override {
    if (released()) {
      return closed_error();
    }
    return durable ? flush() : result<void>{};
  }

  result<void> truncate(std::uint64_t new_size) override {
    if (new_size > size_) {
      return detail::fail(errc::invalid_argument, "truncate cannot grow the file", new_size);
    }
    if (released()) {
      return closed_error();
    }
    LARGE_INTEGER pos{};
    pos.QuadPart = static_cast<LONGLONG>(new_size);  // <= size_, which the file holds
    if (!SetFilePointerEx(h_.get(), pos, nullptr, FILE_BEGIN) || !SetEndOfFile(h_.get())) {
      return detail::fail(errc::io_error, system_message("truncate failed"), new_size);
    }
    size_ = new_size;
    reserved_ = 0;  // the cut gave the space past the new end back
    return {};
  }

  std::uint64_t size() const noexcept override { return size_; }

  result<void> close() override {
    if (released()) {
      return {};
    }
    // The handle is released by this call whatever CloseHandle returns.
    if (!CloseHandle(h_.release())) {
      return detail::fail(errc::io_error, system_message("closing the file failed"), size_);
    }
    return {};
  }

private:
  // INVALID_HANDLE_VALUE is also the current process's pseudo handle, so a
  // released sink must never pass it to a file call.
  bool released() const noexcept { return h_.get() == INVALID_HANDLE_VALUE; }
  static result<void> closed_error() { return detail::fail(errc::io_error, "the file is closed"); }

  // Before `n` bytes are appended: asks Windows for the disk space they and
  // the next writes need, in one request. NTFS otherwise extends the file's
  // space in many small steps, each inside a write, which took up to a
  // fifth of the time of a large file's writes. Only the space is asked for: the
  // file's size moves with the data alone, so what a reader finds, also
  // after the writing program was ended, is the same with and without it.
  //
  // It is an attempt: when Windows refuses it (a nearly full disk, a quota)
  // the writes go on as if it had not been made, and it is not tried again.
  // A request below the file's size would cut the file, so none is made once
  // a failed write may have left more in the file than size_ says; no other
  // handle can write to it (it is shared for reading only).
  void reserve_ahead(std::uint64_t n) noexcept {
    if (reserve_ == reserving::never || size_ < reserve_from || n > reserve_step) {
      return;
    }
    const std::uint64_t end = size_ + n;  // both far below 2^63: size_ is what the file holds
    if (end <= reserved_) {
      return;
    }
    if (reserve_ == reserving::unknown && !can_reserve(h_.get())) {
      reserve_ = reserving::never;
      return;
    }
    reserve_ = reserving::yes;
    const std::uint64_t ahead = size_ < reserve_step / 4 ? 4 * size_ : reserve_step;
    alignas(8) FILE_ALLOCATION_INFO space{};
    space.AllocationSize.QuadPart = static_cast<LONGLONG>(end + ahead);
    if (!SetFileInformationByHandle(h_.get(), FileAllocationInfo, &space, sizeof space)) {
      reserve_ = reserving::never;
      return;
    }
    reserved_ = end + ahead;
  }

  result<void> write_range(std::uint64_t offset, std::span<const std::byte> data) {
    // Keeps every offset within LONGLONG (checked before subtracting).
    constexpr std::uint64_t offset_limit = ~std::uint64_t{0} >> 1;
    if (offset > offset_limit || data.size() > offset_limit - offset) {
      return detail::fail(errc::invalid_argument, "write beyond the largest file offset", offset);
    }
    std::size_t done = 0;
    while (done < data.size()) {
      const std::size_t want = (data.size() - done < io_chunk) ? data.size() - done : io_chunk;
      OVERLAPPED ov = at_offset(offset + done);
      DWORD put = 0;
      if (!WriteFile(h_.get(), data.data() + done, static_cast<DWORD>(want), &put, &ov)) {
        return detail::fail(errc::io_error, system_message("write failed"), offset + done);
      }
      if (put == 0) {  // a success that wrote nothing: GetLastError() means nothing here
        return detail::fail(errc::io_error, "write made no progress", offset + done);
      }
      done += put;
    }
    return {};
  }

  handle h_;
  std::uint64_t size_ = 0;
  enum class reserving : unsigned char { unknown, yes, never };
  reserving reserve_ = reserving::unknown;
  std::uint64_t reserved_ = 0;  // the disk space asked for, from the file's start
  detail::file_sink_hook hook_;
};

static_assert(!std::is_copy_constructible_v<file_sink> && !std::is_copy_assignable_v<file_sink> &&
              !std::is_move_constructible_v<file_sink> && !std::is_move_assignable_v<file_sink>);

}  // namespace

namespace detail {

// Only a file on a file system is accepted: a device (NUL, CON, a serial
// port) or a pipe has no stable size, no rewrite and no truncate.
result<void> require_disk_file(void* const file) {
  SetLastError(ERROR_SUCCESS);
  const DWORD type = GetFileType(file);
  if (type != FILE_TYPE_DISK) {
    if (type == FILE_TYPE_UNKNOWN && GetLastError() != ERROR_SUCCESS) {
      return detail::fail(errc::io_error, system_message("cannot read the file type"));
    }
    return detail::fail(errc::io_error, "not a regular file");
  }
  // FILE_TYPE_DISK also covers a directory and a raw volume or disk
  // (\\.\C:, \\.\PhysicalDrive0), which have no file size of their own.
  // A file system answers the basic-information query for its files and
  // directories; on a raw volume or disk handle it fails (observed without
  // administrator rights: ERROR_INVALID_FUNCTION), and that refuses it too.
  // A reparse point is not refused: the handle was opened without
  // FILE_FLAG_OPEN_REPARSE_POINT, so a link is already followed, and a file
  // a filter manages (deduplicated, a cloud placeholder) keeps that bit.
  alignas(8) FILE_BASIC_INFO info{};
  if (!GetFileInformationByHandleEx(file, FileBasicInfo, &info, sizeof info)) {
    return detail::fail(errc::io_error, system_message("not a regular file (no file attributes)"));
  }
  if ((info.FileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE)) != 0) {
    return detail::fail(errc::io_error, "not a regular file");
  }
  return {};
}

}  // namespace detail

result<std::unique_ptr<byte_source>> open_file_source(const std::filesystem::path& path) {
  handle h(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
  if (h.get() == INVALID_HANDLE_VALUE) {
    return detail::fail(errc::io_error, system_message("cannot open the file for reading"));
  }
  auto disk = detail::require_disk_file(h.get());
  if (!disk.has_value()) {
    return detail::fail(std::move(disk).error());
  }
  LARGE_INTEGER size{};
  if (!GetFileSizeEx(h.get(), &size)) {
    return detail::fail(errc::io_error, system_message("cannot read the file size"));
  }
  if (size.QuadPart < 0) {  // GetFileSizeEx succeeded: GetLastError() means nothing here
    return detail::fail(errc::io_error, "the file size is negative");
  }
  // h stays owned here until file_source is constructed (after make_unique's
  // allocation), so a std::bad_alloc closes it.
  return std::unique_ptr<byte_source>(
      std::make_unique<file_source>(std::move(h), static_cast<std::uint64_t>(size.QuadPart)));
}

namespace {

result<std::unique_ptr<file_sink>> make_file_sink(const std::filesystem::path& path) {
  // FILE_READ_ATTRIBUTES: require_disk_file reads the file's attributes.
  handle h(CreateFileW(path.c_str(), GENERIC_WRITE | FILE_READ_ATTRIBUTES, FILE_SHARE_READ, nullptr,
                       CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
  if (h.get() == INVALID_HANDLE_VALUE) {
    return detail::fail(errc::io_error, system_message("cannot create the file"));
  }
  auto disk = detail::require_disk_file(h.get());
  if (!disk.has_value()) {
    return detail::fail(std::move(disk).error());
  }
  return std::make_unique<file_sink>(std::move(h));
}

}  // namespace

result<std::unique_ptr<detail::closing_sink>> detail::create_closing_file_sink(const std::filesystem::path& path) {
  auto sink = make_file_sink(path);
  if (!sink.has_value()) {
    return detail::fail(std::move(sink).error());
  }
  return std::unique_ptr<detail::closing_sink>(std::move(sink).value());
}

result<std::unique_ptr<byte_sink>> create_file_sink(const std::filesystem::path& path) {
  // The registry is made (its only allocation) before the file is opened
  // and emptied, so registering the sink below cannot fail.
  detail::file_sink_registry& registry = detail::file_sink_registry::get();
  auto sink = make_file_sink(path);
  if (!sink.has_value()) {
    return detail::fail(std::move(sink).error());
  }
  sink.value()->enrol(registry);
  return std::unique_ptr<byte_sink>(std::move(sink).value());
}

}  // namespace blfx
