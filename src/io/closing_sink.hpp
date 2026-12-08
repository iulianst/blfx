// A byte sink over a file the writer opened itself and closes at close()
// (internal). close() releases the operating-system file (descriptor or
// handle) and reports the operating system's error from releasing it; the
// file is released whatever the result, and released before any error text
// is made. After close() every call but size() returns errc::io_error
// without reaching the operating system, so a released descriptor number
// that the process reuses for another file is never written to.
//
// blfx's own file sinks are closing sinks: writer::create(path) makes one,
// and create_file_sink() makes one and registers it (file_sink_registry.hpp),
// so that a writer given that sink finds it there.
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
  // The flush a writer's close() makes (writer::set_sync_on_close): with
  // `durable`, flush() (the operating system's sync of the file); without,
  // nothing and success, since every write already went to the operating
  // system (a file sink keeps no buffer of its own). After close(),
  // errc::io_error whatever `durable` is.
  virtual result<void> flush_for_close(bool durable) = 0;
};

// Creates (or empties) a regular file, as create_file_sink() does, without
// registering the sink: writer::create(path) knows the file it opened. Only
// create_file_sink() registers its sinks.
result<std::unique_ptr<closing_sink>> create_closing_file_sink(const std::filesystem::path& path);

}  // namespace blfx::detail

#endif
