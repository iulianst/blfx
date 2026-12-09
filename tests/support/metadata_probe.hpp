// Runs the metadata enumeration with its probe (src/format/metadata_scan.hpp)
// over a test source, for the hostile and work-bound tests (tests only;
// static builds, which reach src/).
#ifndef BLFX_TESTS_SUPPORT_METADATA_PROBE_HPP
#define BLFX_TESTS_SUPPORT_METADATA_PROBE_HPP

#include "metadata_file.hpp"

#include "format/metadata_scan.hpp"

#include <blfx/error.hpp>
#include <blfx/file_info.hpp>
#include <blfx/io.hpp>
#include <blfx/metadata.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace blfx::test {

struct probed {
  enumerated got;
  detail::metadata_scan_probe probe;
};

// for_each_metadata's work over `source` (the header, the tail claim, then
// the scan), with `probe` as set by the caller; every document kept, and
// `stop_after` documents at most (0: all).
inline probed probed_scan(byte_source& source, detail::metadata_scan_probe probe = {},
                          const reader_options& options = {}, std::size_t stop_after = 0,
                          std::function<void(const metadata_document&)> also = {}) {
  probed p;
  p.probe = probe;
  struct ctx {
    probed* p;
    std::size_t stop_after;
    std::function<void(const metadata_document&)>* also;
  } c{&p, stop_after, &also};
  const auto visit = [](void* context, const metadata_document& d) -> bool {
    ctx& x = *static_cast<ctx*>(context);
    x.p->got.documents.push_back(delivered{byte_vector(d.data.begin(), d.data.end()), d.type, d.anomalies});
    if (*x.also) {
      (*x.also)(d);
    }
    return x.stop_after == 0 || x.p->got.documents.size() < x.stop_after;
  };
  auto r = detail::scan_metadata_of(source, options, &c, visit, &p.probe);
  if (!r) {
    p.got.failure = r.error();
  }
  return p;
}

inline probed probed_scan(const byte_vector& file, detail::metadata_scan_probe probe = {},
                          const reader_options& options = {}) {
  logging_source s(file);
  return probed_scan(s, probe, options);
}

// The scan alone over `file` through `source` (the tail copies from a
// reader opened on a copy, the region from the header and 0x48), so that
// `source` logs only the scan's reads. A file without a standing claim
// scans the whole file in leading-run mode. The visitor stops after
// `stop_after` documents (0: never), a guard for mutated builds. With
// `opened`, the tail copies and the claim come from that file instead: a
// source whose bytes changed after the reader was opened (the C interface
// enumerates through a handle opened before).
inline probed region_scan(const byte_vector& file, byte_source& source, detail::metadata_scan_probe probe = {},
                          const reader_options& options = {}, std::size_t stop_after = 0,
                          const byte_vector* opened = nullptr) {
  probed p;
  p.probe = probe;
  auto r = reader::open(make_memory_source(opened != nullptr ? *opened : file));
  if (!r) {
    p.got.failure = r.error();
    return p;
  }
  detail::metadata_region region;
  region.source = &source;
  region.header_length = static_cast<std::uint32_t>(read_le(file, 4, 4));
  const std::uint64_t at = read_le(file, 0x48, 8);
  const tail_status status = r.value().info().tail;
  const bool claim = status == tail_status::valid || status == tail_status::final_container_missing;
  region.end = claim ? at : file.size();
  if (claim) {
    region.tail_objects = r.value().tail().objects();
  }
  struct ctx {
    enumerated* got;
    std::size_t stop_after;
  } c{&p.got, stop_after};
  const auto visit = [](void* context, const metadata_document& d) -> bool {
    ctx& x = *static_cast<ctx*>(context);
    x.got->documents.push_back(delivered{byte_vector(d.data.begin(), d.data.end()), d.type, d.anomalies});
    return x.stop_after == 0 || x.got->documents.size() < x.stop_after;
  };
  auto s = detail::scan_metadata(region, options, &c, visit, &p.probe);
  if (!s) {
    p.got.failure = s.error();
  }
  return p;
}

constexpr std::uint64_t mib = std::uint64_t{1} << 20;

}  // namespace blfx::test

#endif
