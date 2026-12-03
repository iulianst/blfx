// A byte sink over a file the writer opened itself and closes at close()
// (internal). close() releases the operating-system file (descriptor or
// handle) and reports the operating system's error from releasing it; the
// file is released whatever the result, and released before any error text
// is made. After close() every call but size() returns errc::io_error
// without reaching the operating system, so a released descriptor number
// that the process reuses for another file is never written to.
#ifndef BLFX_SRC_IO_CLOSING_SINK_HPP
#define BLFX_SRC_IO_CLOSING_SINK_HPP

#include <blfx/error.hpp>
#include <blfx/io.hpp>

#include <filesystem>
#include <memory>

namespace blfx::detail {

class closing_sink : public byte_sink {
public:
  // Releases the file; a second call does nothing and succeeds.
  virtual result<void> close() = 0;
};

// What create_file_sink() makes: creates (or empties) a regular file.
result<std::unique_ptr<closing_sink>> create_closing_file_sink(const std::filesystem::path& path);

}  // namespace blfx::detail

#endif
