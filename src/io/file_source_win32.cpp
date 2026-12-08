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

#include <memory>
#include <string>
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
    auto r = write_range(size_, data);
    if (!r.has_value()) {
      return r;
    }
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
  FILE_BASIC_INFO info{};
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
