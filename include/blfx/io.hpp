/// @file
/// Byte sources and sinks: where blfx reads a file from and writes it to.
///
/// A byte_source reads at any 64-bit offset; a read is all or nothing. A
/// byte_sink appends, rewrites bytes it already holds (the file header at
/// close) and can be truncated (to drop a container torn by a failed write).
/// Files and memory buffers are provided; callers may implement their own.
///
/// A caller's own source or sink may throw from any member function but
/// size(). blfx does not swallow the exception: it propagates out of the
/// reader's or writer's call that called the source or sink (except the
/// writer's destructor and move assignment, which swallow it). What that
/// reader or writer is left in is stated per call in blfx/reader.hpp and
/// blfx/writer.hpp (their "Exceptions" paragraphs). size() is noexcept, so an
/// exception thrown from it ends the program (std::terminate). A source that
/// becomes shorter, or whose reads fail, is covered at byte_source::read_at();
/// a sink's errors at byte_sink::write(). The rules on threads are in
/// blfx/reader.hpp and blfx/writer.hpp.
///
/// Files (open_file_source() and create_file_sink()): only a regular file is
/// accepted (errc::io_error for a directory,
/// FIFO, pipe or device; opening never waits for a FIFO's other end). On
/// Windows a raw volume or disk (`\\.\C:`, `\\.\PhysicalDrive0`) counts as a
/// device: it is refused because Windows reports no file attributes for it
/// (checked without administrator rights; an administrator's raw volume
/// handle has not been tried). The path is passed to CreateFileW as given:
/// a path longer than MAX_PATH needs the `\\?\` prefix unless the process
/// has long paths enabled.
#ifndef BLFX_IO_HPP
#define BLFX_IO_HPP

#include <blfx/error.hpp>
#include <blfx/export.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <vector>

#ifdef _MSC_VER
// Exported classes have standard-library members (C4251); see error.hpp.
#pragma warning(push)
#pragma warning(disable : 4251 4275)
#endif

namespace blfx {

/// Where a reader reads a file from (see blfx/io.hpp).
class BLFX_API byte_source {
public:
  /// Destroys the source.
  virtual ~byte_source();
  /// The source's size in bytes. It must not throw: the function is
  /// noexcept, so an exception from it ends the program (std::terminate).
  virtual std::uint64_t size() const noexcept = 0;
  /// Fills all of `out` from `offset`, or returns an error. A range that does
  /// not lie inside size() is errc::truncated and leaves `out` unchanged. A
  /// failure during the read itself (an I/O error, or a file that became
  /// shorter than size() since it was opened, also errc::truncated) may leave
  /// `out` partly written: its contents are then unspecified. It may throw;
  /// the exception propagates out of the reader's call (blfx/reader.hpp).
  virtual result<void> read_at(std::uint64_t offset, std::span<std::byte> out) = 0;
};

/// Where a writer writes a file to (see blfx/io.hpp). write(), write_at(),
/// flush() and truncate() may throw: the exception propagates out of the
/// writer's call, which leaves the writer failed (blfx/writer.hpp).
class BLFX_API byte_sink {
public:
  /// Destroys the sink.
  virtual ~byte_sink();
  /// Appends at size(). On an error size() does not change, but a file sink
  /// may already hold some of the bytes past size(); later writes overwrite
  /// them from size() on, and truncate(size()) removes them.
  virtual result<void> write(std::span<const std::byte>) = 0;
  /// Overwrites bytes the sink already holds; a range reaching past size() is
  /// errc::invalid_argument and writes nothing.
  virtual result<void> write_at(std::uint64_t offset, std::span<const std::byte>) = 0;
  /// Passes buffered bytes on (a file's buffers to the operating system).
  virtual result<void> flush() = 0;
  /// Shrinks the sink to `size` bytes; later writes append there. A size above
  /// size() is errc::invalid_argument. The default is errc::not_supported.
  virtual result<void> truncate(std::uint64_t size);
  /// The number of bytes the sink holds.
  /// A writer's statistics() calls it; when statistics() runs on several
  /// threads at once, size() is called concurrently. It must not throw: the
  /// function is noexcept, so an exception from it ends the program
  /// (std::terminate).
  virtual std::uint64_t size() const noexcept = 0;
};

/// Opens an existing file for reading. Its size is taken at open. Only a
/// regular file is accepted (see blfx/io.hpp for files).
BLFX_API result<std::unique_ptr<byte_source>> open_file_source(const std::filesystem::path&);
/// A source over `bytes`, which it owns.
BLFX_API std::unique_ptr<byte_source> make_memory_source(std::vector<std::byte> bytes);
/// Creates (or empties) a file for writing. Given straight to
/// writer::create, the sink is one of blfx's own file sinks: close() syncs it
/// to disk unless writer::set_sync_on_close(false) was called. Wrapped in a
/// caller's own sink, it is that caller's sink: close() calls the wrapper's
/// flush(), so it stays synced when the wrapper forwards flush(). Only a
/// regular file is accepted (see blfx/io.hpp for files).
///
/// On Windows, a file past 1 MiB on a local NTFS volume has disk space asked
/// for ahead of its data, at most 16 MiB and at most four times what it
/// holds, so that Windows extends it less often. The space is never part of
/// the file: its size and its contents are those of the data written, at any
/// moment. Windows takes the unused space back when the last program that has
/// the file open closes it or ends; until then other programs have that much
/// less free space. When the space is refused, writing goes on without it.
BLFX_API result<std::unique_ptr<byte_sink>> create_file_sink(const std::filesystem::path&);

/// A sink that keeps everything written in memory. write() and write_at()
/// accept spans over bytes() itself. A write past the vector's max_size() is
/// errc::invalid_argument (reachable on a 32-bit target only).
class BLFX_API memory_sink final : public byte_sink {
public:
  /// An empty sink.
  memory_sink();
  /// Destroys the sink and the bytes it holds.
  ~memory_sink() override;
  /// Appends at size() (byte_sink::write).
  result<void> write(std::span<const std::byte>) override;
  /// Overwrites bytes the sink holds (byte_sink::write_at).
  result<void> write_at(std::uint64_t offset, std::span<const std::byte>) override;
  /// Does nothing: the bytes are in memory already.
  result<void> flush() override;
  /// Shrinks the sink (byte_sink::truncate).
  result<void> truncate(std::uint64_t size) override;
  /// The number of bytes the sink holds.
  std::uint64_t size() const noexcept override;
  /// Everything the sink holds.
  const std::vector<std::byte>& bytes() const noexcept;

private:
  std::vector<std::byte> bytes_;
};

}  // namespace blfx

#ifdef _MSC_VER
#pragma warning(pop)
#endif

#endif
