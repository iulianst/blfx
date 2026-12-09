// blfx::for_each_metadata (blfx/metadata.hpp): the file's own view, opened
// as reader::open opens it, then the enumeration (docs/format-notes.md §15).
#include <blfx/metadata.hpp>

#include "../format/container_reader.hpp"
#include "../format/file_header.hpp"
#include "../format/metadata_scan.hpp"
#include "../format/tail.hpp"
#include "../result_util.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace blfx::detail {

result<void> scan_metadata_of(byte_source& source, const reader_options& options, void* context,
                              metadata_visit_fn visit, metadata_scan_probe* probe) {
  // The header, the tail claim and the first container, as reader::open
  // checks them (and with its errors); nothing is kept afterwards.
  const std::uint64_t size = source.size();
  std::array<std::byte, file_header_size> head{};
  const std::size_t n = size < head.size() ? static_cast<std::size_t>(size) : head.size();
  auto read = source.read_at(0, std::span<std::byte>{head.data(), n});
  if (!read) {
    return fail(std::move(read).error());
  }
  auto header = parse_file_header(std::span<const std::byte>{head.data(), n}, size);
  if (!header) {
    return fail(std::move(header).error());
  }
  auto checked = check_tail(source, header.value(), size, options);
  if (!checked) {
    return fail(std::move(checked).error());
  }
  const tail_check& tc = checked.value();
  auto containers = container_reader::open(source, header.value().header_length, tc.data_end, options);
  if (!containers) {
    return fail(std::move(containers).error());
  }
  const bool claim = tc.status == tail_status::valid || tc.status == tail_status::final_container_missing;
  metadata_region region;
  region.source = &source;
  region.header_length = header.value().header_length;
  region.end = tc.data_end;
  if (claim) {
    region.tail_objects = tc.objects;
  }
  return scan_metadata(region, options, context, visit, probe);
}

result<void> for_each_metadata_in(byte_source& source, const reader_options& options, void* context,
                                  metadata_visit_fn visit) {
  return scan_metadata_of(source, options, context, visit, nullptr);
}

result<void> for_each_metadata_at(const std::filesystem::path& path, const reader_options& options, void* context,
                                  metadata_visit_fn visit) {
  auto source = open_file_source(path);
  if (!source) {
    return fail(std::move(source).error());
  }
  return for_each_metadata_in(*source.value(), options, context, visit);
}

}  // namespace blfx::detail
