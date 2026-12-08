// File source and file sink on POSIX systems (paths are the native bytes,
// UTF-8 in practice).
#include <blfx/io.hpp>

#include "../result_util.hpp"
#include "closing_sink.hpp"
#include "file_sink_registry.hpp"

#include <cerrno>
#include <cstring>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

static_assert(sizeof(off_t) == 8, "blfx needs 64-bit file offsets");

namespace blfx {

namespace {

// Larger requests are split; also keeps each count within ssize_t.
constexpr std::size_t io_chunk = std::size_t{1} << 30;
// Every offset blfx passes to the system stays within off_t.
constexpr std::uint64_t offset_limit = ~std::uint64_t{0} >> 1;

// strerror_r comes in two forms: XSI returns an int and fills the buffer,
// GNU returns the text (which may not be the buffer). One of these two
// overloads matches whichever the C library declares.
[[maybe_unused]] const char* strerror_text(int rc, const char* buffer) {
  return rc == 0 ? buffer : "unknown error";
}
[[maybe_unused]] const char* strerror_text(const char* text, const char*) {
  return text != nullptr ? text : "unknown error";
}

// The message for a failed call; call it right after the failure. Uses
// strerror_r: strerror may return a buffer another thread overwrites.
std::string system_message(const char* what) {
  const int code = errno;
  char buffer[256] = {};
  const char* const text = strerror_text(::strerror_r(code, buffer, sizeof buffer), buffer);
  return std::string(what) + " (" + text + ")";
}

// Owns one file descriptor; movable, so it can be held on the stack until
// the object that keeps it is made (a failed allocation then still closes
// it).
class descriptor {
public:
  explicit descriptor(int fd) noexcept : fd_(fd) {}
  descriptor(descriptor&& other) noexcept : fd_(other.fd_) { other.fd_ = -1; }
  descriptor(const descriptor&) = delete;
  descriptor& operator=(const descriptor&) = delete;
  descriptor& operator=(descriptor&&) = delete;
  ~descriptor() {
    if (fd_ >= 0) {
      ::close(fd_);
    }
  }
  int get() const noexcept { return fd_; }
  // Gives up ownership: the caller closes the returned descriptor.
  int release() noexcept {
    const int fd = fd_;
    fd_ = -1;
    return fd;
  }

private:
  int fd_;
};

class file_source final : public byte_source {
public:
  file_source(descriptor fd, std::uint64_t size) noexcept : fd_(std::move(fd)), size_(size) {}

  std::uint64_t size() const noexcept override { return size_; }

  result<void> read_at(std::uint64_t offset, std::span<std::byte> out) override {
    // Compared in u64 without forming offset + out.size(), which could wrap.
    if (offset > size_ || size_ - offset < out.size()) {
      return detail::fail(errc::truncated, "read past the end of the file", offset);
    }
    std::size_t done = 0;
    while (done < out.size()) {
      const std::size_t want = (out.size() - done < io_chunk) ? out.size() - done : io_chunk;
      // offset + done <= size_, which came from fstat and fits off_t.
      const ssize_t got = ::pread(fd_.get(), out.data() + done, want, static_cast<off_t>(offset + done));
      if (got < 0) {
        if (errno == EINTR) {
          continue;
        }
        return detail::fail(errc::io_error, system_message("read failed"), offset + done);
      }
      if (got == 0) {
        return detail::fail(errc::truncated, "the file became shorter while open", offset + done);
      }
      done += static_cast<std::size_t>(got);
    }
    return {};
  }

private:
  descriptor fd_;
  std::uint64_t size_;
};

class file_sink final : public detail::closing_sink {
public:
  explicit file_sink(descriptor fd, std::uint64_t size) noexcept : fd_(std::move(fd)), size_(size) {
    detail::run_file_sink_constructed_hook();
  }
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
    if (fd_.get() < 0) {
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
    if (fd_.get() < 0) {
      return closed_error();
    }
    return write_range(offset, data);
  }

  result<void> flush() override {
    if (fd_.get() < 0) {
      return closed_error();
    }
    detail::count_file_sink_sync();
    // Retried when a signal interrupts it, as ftruncate is below.
    while (::fsync(fd_.get()) != 0) {
      if (errno != EINTR) {
        return detail::fail(errc::io_error, system_message("flush failed"), size_);
      }
    }
    return {};
  }

  result<void> flush_for_close(bool durable) override {
    if (fd_.get() < 0) {
      return closed_error();
    }
    return durable ? flush() : result<void>{};
  }

  result<void> truncate(std::uint64_t new_size) override {
    if (new_size > size_) {
      return detail::fail(errc::invalid_argument, "truncate cannot grow the file", new_size);
    }
    if (fd_.get() < 0) {
      return closed_error();
    }
    // new_size <= size_ <= offset_limit, so it fits off_t.
    while (::ftruncate(fd_.get(), static_cast<off_t>(new_size)) != 0) {
      if (errno != EINTR) {
        return detail::fail(errc::io_error, system_message("truncate failed"), new_size);
      }
    }
    size_ = new_size;
    return {};
  }

  std::uint64_t size() const noexcept override { return size_; }

  result<void> close() override {
    if (fd_.get() < 0) {
      return {};
    }
    // Not retried on EINTR: the descriptor is released by the first call
    // whatever it returns (POSIX leaves its state unspecified, Linux has
    // always released it), and a retry could close a descriptor another
    // thread has just been given.
    const int rc = ::close(fd_.release());
    if (rc != 0) {
      return detail::fail(errc::io_error, system_message("closing the file failed"), size_);
    }
    return {};
  }

private:
  static result<void> closed_error() { return detail::fail(errc::io_error, "the file is closed"); }

  result<void> write_range(std::uint64_t offset, std::span<const std::byte> data) {
    if (offset > offset_limit || data.size() > offset_limit - offset) {
      return detail::fail(errc::invalid_argument, "write beyond the largest file offset", offset);
    }
    std::size_t done = 0;
    while (done < data.size()) {
      const std::size_t want = (data.size() - done < io_chunk) ? data.size() - done : io_chunk;
      const ssize_t put = ::pwrite(fd_.get(), data.data() + done, want, static_cast<off_t>(offset + done));
      if (put < 0) {
        if (errno == EINTR) {
          continue;
        }
        return detail::fail(errc::io_error, system_message("write failed"), offset + done);
      }
      if (put == 0) {
        return detail::fail(errc::io_error, "write made no progress", offset + done);
      }
      done += static_cast<std::size_t>(put);
    }
    return {};
  }

  descriptor fd_;
  std::uint64_t size_;
  detail::file_sink_hook hook_;
};

static_assert(!std::is_copy_constructible_v<file_sink> && !std::is_copy_assignable_v<file_sink> &&
              !std::is_move_constructible_v<file_sink> && !std::is_move_assignable_v<file_sink>);

int open_retrying(const char* path, int flags, mode_t mode) {
  int fd = -1;
  do {
    fd = ::open(path, flags, mode);
  } while (fd < 0 && errno == EINTR);
  return fd;
}

// Opens `path` for a source or sink. O_NONBLOCK keeps a FIFO from blocking
// the open until its other end appears, O_NOCTTY keeps a terminal from
// becoming the controlling one; then only a regular file is accepted (a
// FIFO, device or socket has no stable size, no rewrite and no truncate),
// and O_NONBLOCK is cleared again.
struct opened_file {
  descriptor fd;
  std::uint64_t size;
};

result<opened_file> open_regular(const std::filesystem::path& path, int flags, const char* fail_text) {
  descriptor fd(open_retrying(path.c_str(), flags | O_NONBLOCK | O_NOCTTY | O_CLOEXEC, 0666));
  if (fd.get() < 0) {
    return detail::fail(errc::io_error, system_message(fail_text));
  }
  struct stat st {};
  if (::fstat(fd.get(), &st) != 0) {
    return detail::fail(errc::io_error, system_message("cannot read the file size"));
  }
  if (!S_ISREG(st.st_mode) || st.st_size < 0) {
    return detail::fail(errc::io_error, "not a regular file");
  }
  const int status = ::fcntl(fd.get(), F_GETFL);
  if (status < 0 || ::fcntl(fd.get(), F_SETFL, status & ~O_NONBLOCK) != 0) {
    return detail::fail(errc::io_error, system_message("cannot set the file to blocking I/O"));
  }
  return opened_file{std::move(fd), static_cast<std::uint64_t>(st.st_size)};
}

}  // namespace

result<std::unique_ptr<byte_source>> open_file_source(const std::filesystem::path& path) {
  auto opened = open_regular(path, O_RDONLY, "cannot open the file for reading");
  if (!opened.has_value()) {
    return detail::fail(std::move(opened).error());
  }
  // The descriptor stays owned by `opened` until file_source is constructed
  // (after make_unique's allocation), so a std::bad_alloc closes it.
  opened_file& file = opened.value();
  return std::unique_ptr<byte_source>(std::make_unique<file_source>(std::move(file.fd), file.size));
}

namespace {

result<std::unique_ptr<file_sink>> make_file_sink(const std::filesystem::path& path) {
  // O_TRUNC acts only on a regular file, the only kind accepted afterwards.
  auto opened = open_regular(path, O_WRONLY | O_CREAT | O_TRUNC, "cannot create the file");
  if (!opened.has_value()) {
    return detail::fail(std::move(opened).error());
  }
  opened_file& file = opened.value();
  return std::make_unique<file_sink>(std::move(file.fd), file.size);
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
