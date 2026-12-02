// Which Windows file handles a file source or sink accepts (internal; the
// definition is in file_source_win32.cpp).
#ifndef BLFX_SRC_IO_FILE_KIND_WIN32_HPP
#define BLFX_SRC_IO_FILE_KIND_WIN32_HPP

#include <blfx/error.hpp>

namespace blfx::detail {

// Succeeds only for a handle to a file on a file system. A device (NUL, CON,
// a serial port), a pipe, a directory, a raw volume (\\.\C:) or a raw disk
// (\\.\PhysicalDrive0) is refused with errc::io_error. `file` is a HANDLE.
// The raw volume and disk refusal rests on Windows reporting no file
// attributes for such a handle: checked on handles a non-administrator can
// open (attributes only); an administrator's GENERIC_READ volume handle has
// not been tried.
result<void> require_disk_file(void* file);

}  // namespace blfx::detail

#endif
