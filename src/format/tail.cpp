// The closing tail: the claim's checks, the tail and final regions, and
// the comment attributes (docs/format-notes.md §14, §15).
#include "tail.hpp"

#include "../api/view_access.hpp"
#include "../bytes/checked.hpp"
#include "../result_util.hpp"
#include "../types/type_facts.hpp"
#include "../types/wide.hpp"
#include "container_reader.hpp"
#include "object_stream.hpp"
#include "recording_source.hpp"

#include <blfx/endian.hpp>

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <utility>

namespace blfx::detail {

namespace {

// Offsets in a type-65 object (CAN_and_General §3.21; docs/format-notes.md
// §12.1, §15).
constexpr std::size_t attr_text_length = 40;
constexpr std::size_t attr_text = 48;

// The tail and final regions are read strictly, under the reader's caps.
reader_options strict(const reader_options& options) noexcept {
  reader_options o = options;
  o.recovery = recovery_mode::strict;
  return o;
}


// A region's payload, its containers' joined: its size and its first
// min(16, size) bytes.
struct payload_start {
  std::uint64_t size = 0;
  std::array<std::byte, 16> head{};
  std::size_t head_size = 0;
};

// The objects of the region [at, at + length) (inside the file), made of
// one or more whole containers, each of type `type` and whole, their copies
// within the payload cap; empty when anything else is found
// (docs/format-notes.md §15). Any error the source reports is returned as
// the error. `start` receives the region's joined payload size and first
// bytes; `first_pass` and `object_pass` the payload bytes each pass's
// containers yielded.
//
// The region is read three times, each over a strict region reader (one
// step rule, docs/format-notes.md §15): the walk of its container headers
// (16 bytes each, no payload), which must land on its end; the payload's
// size and first bytes; the objects. Each pass's containers together yield
// at most the payload cap, so a region of many containers that each inflate
// to the cap costs one cap of inflation per pass.
result<std::optional<std::vector<object>>> read_region(byte_source& source, std::uint64_t at, std::uint64_t length,
                                                       std::uint32_t type, const reader_options& options,
                                                       payload_start& start, std::uint64_t& first_pass,
                                                       std::uint64_t& object_pass) {
  using none = std::optional<std::vector<object>>;
  // A region holds at least one container (32 bytes or more).
  if (length < container_header_size) {
    return none{};
  }
  const std::uint64_t end = at + length;  // within the file: no wrap
  const reader_options o = strict(options);
  const std::uint64_t cap = options.max_container_payload;
  recording_source recorded(source);
  // A stream error is the source's when the source reported one; else the
  // region is not what the claim says.
  const auto refused = [&recorded]() -> result<std::optional<std::vector<object>>> {
    if (recorded.failure()) {
      return fail(*recorded.failure());
    }
    return none{};
  };
  {
    // The walk, first: no payload is read or inflated before it has landed.
    auto walker = container_reader::open_strict_region(recorded, at, end, o, cap);
    if (!walker) {
      return fail(std::move(walker).error());
    }
    auto stop = walker.value().walk_to(end);
    if (!stop) {
      return fail(std::move(stop).error());
    }
    if (stop.value().what != walk_stop::kind::landed) {
      return none{};
    }
  }
  {
    // The payload as the container scan gives it (the bytes a read of the
    // whole file finds here), read on its own first; its buffers are freed
    // before the object stream's are made. Empty containers add nothing.
    auto first = container_reader::open_strict_region(recorded, at, end, o, cap);
    if (!first) {
      return fail(std::move(first).error());
    }
    container_reader& containers = first.value();
    for (;;) {
      auto got = containers.next();
      if (!got) {
        first_pass += containers.payload_yielded();
        return refused();
      }
      if (!got.value()) {
        break;
      }
      const std::span<const std::byte> payload = got.value()->payload;
      start.size += payload.size();  // at most the cap in total: no wrap
      const std::size_t take = std::min(payload.size(), start.head.size() - start.head_size);
      std::copy_n(payload.begin(), take, start.head.begin() + static_cast<std::ptrdiff_t>(start.head_size));
      start.head_size += take;
    }
    first_pass += containers.payload_yielded();
  }
  auto containers = container_reader::open_strict_region(recorded, at, end, o, cap);
  if (!containers) {
    return fail(std::move(containers).error());
  }
  object_stream stream(std::move(containers).value(), o);
  std::vector<object> objects;
  // What the copies will hold, counted before each one is made, at most the
  // payload cap: every object's bytes plus object_copy_cost; for an
  // attribute also attribute_copy_cost and its name and value text, which
  // the parsed attribute copies from the object's bytes after +48 (at most
  // osz - 48 bytes; parse_attribute). The count runs over the whole region,
  // all its containers together. A payload of many tiny objects would
  // otherwise cost several times its own size; such a tail is refused, and
  // the whole file is read instead. The array of copies grows
  // geometrically, so its largest allocation stays below twice the cap.
  // Sorting the attributes afterwards (order_attributes) adds at most a
  // linear amount per attribute (its key, no larger than its name, an
  // index and a slot in the reordered array), below the 256 bytes per
  // attribute already charged here.
  std::uint64_t kept = 0;
  const auto note_pass = [&stream, &object_pass]() noexcept { object_pass += stream.payload_yielded(); };
  for (;;) {
    auto framed = stream.frame();
    if (!framed) {
      note_pass();
      return refused();
    }
    if (!framed.value()) {
      break;
    }
    if (stream.framed().type != type) {
      note_pass();
      return none{};
    }
    const std::uint64_t size = stream.framed().object_size;
    std::uint64_t cost = size + object_copy_cost;
    if (type == attribute_object_type) {
      cost += attribute_copy_cost + (size > attr_text ? size - attr_text : 0);
    }
    kept += cost;  // below 2^34 per object: no wrap
    if (kept > options.max_container_payload) {
      note_pass();
      return none{};
    }
    auto taken = stream.take();
    if (!taken) {
      note_pass();
      return refused();
    }
    // As the reader hands the object out: the flags the stream set (its
    // container's length mismatch, a padding anomaly after it) and its
    // header version's.
    const std::span<const std::byte> bytes = taken.value();
    const decoded_header d = decode_common_header(bytes, stream.framed().object_size);
    const object_flags flags = framed_anomalies(stream.framed().flags, stream.framed().type, d.header.header_version);
    objects.emplace_back(view_access::make(d.header, bytes, d.body_offset, flags, nullptr, 0));
    stream.release();
  }
  note_pass();
  return std::optional<std::vector<object>>{std::move(objects)};
}

}  // namespace

comment_attribute parse_attribute(std::span<const std::byte> object) {
  comment_attribute a;
  a.malformed = true;
  const auto length = load_le<std::uint32_t>(object, attr_text_length);
  if (!length || object.size() < attr_text) {
    return a;  // too short for its text length field or for its text's start
  }
  // object.size() >= 48 was checked before the subtraction.
  const std::uint64_t room = object.size() - attr_text;
  const std::span<const std::byte> held = object.subspan(attr_text);
  if (*length > room) {
    a.name.assign(held.begin(), held.end());  // the text runs past the object: what it holds
    return a;
  }
  const std::span<const std::byte> text = held.first(*length);
  const int width = detect_attribute_width(text);
  if (width == 0) {
    a.name.assign(text.begin(), text.end());
    return a;
  }
  // The width test found exactly two zero units, the last unit one of them.
  const auto w = static_cast<std::size_t>(width);
  std::size_t first_zero = 0;
  for (std::size_t i = 0; i < text.size() / w; ++i) {
    bool zero = true;
    for (std::size_t k = 0; k < w; ++k) {
      zero = zero && text[i * w + k] == std::byte{0};
    }
    if (zero) {
      first_zero = i;
      break;
    }
  }
  const std::size_t name_end = first_zero * w;
  const std::size_t value_end = text.size() - w;  // the last unit is the second terminator
  a.name.assign(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(name_end));
  a.value.assign(text.begin() + static_cast<std::ptrdiff_t>(name_end + w),
                 text.begin() + static_cast<std::ptrdiff_t>(value_end));
  a.width = width;
  a.malformed = false;
  return a;
}

void order_attributes(std::vector<comment_attribute>& attributes, std::uint64_t* compares) {
  struct keyed {
    std::u16string key;
    std::size_t index;
  };
  std::vector<keyed> keys;
  std::vector<std::size_t> unkeyed;
  keys.reserve(attributes.size());
  for (std::size_t i = 0; i < attributes.size(); ++i) {
    const comment_attribute& a = attributes[i];
    std::optional<std::u16string> key;
    if (!a.malformed) {
      key = attribute_key(a.name, a.width);
    }
    if (key) {
      keys.push_back({std::move(*key), i});
    } else {
      unkeyed.push_back(i);
    }
  }
  std::uint64_t count = 0;
  // Stable: of equal keys the earlier in the list stays first, so the last
  // of each run below is the last in the list.
  std::stable_sort(keys.begin(), keys.end(), [&count](const keyed& x, const keyed& y) {
    ++count;
    return x.key < y.key;
  });
  std::vector<comment_attribute> out;
  out.reserve(keys.size() + unkeyed.size());
  for (std::size_t i = 0; i < keys.size(); ++i) {
    if (i + 1 < keys.size()) {
      ++count;
      if (keys[i].key == keys[i + 1].key) {
        continue;  // a later attribute of the same name follows
      }
    }
    out.push_back(std::move(attributes[keys[i].index]));
  }
  for (const std::size_t i : unkeyed) {
    out.push_back(std::move(attributes[i]));
  }
  attributes = std::move(out);
  if (compares != nullptr) {
    *compares = count;
  }
}

result<tail_check> check_tail(byte_source& source, const raw_header& header, std::uint64_t file_size,
                              const reader_options& options) {
  region_stats ignored;
  return check_tail_with_stats(source, header, file_size, options, ignored);
}

namespace {

tail_check refused_check(tail_status status, std::uint64_t at, std::uint64_t file_size) {
  tail_check r;
  r.status = status;
  r.check_offset = at;
  r.data_end = file_size;
  return r;
}

// The checks after the walk: the tail region, the sizes, the final region.
// `header`'s 0x48 and 0x50 lie within the file.
result<tail_check> check_regions(byte_source& source, const raw_header& header, std::uint64_t file_size,
                                 const reader_options& options, region_stats& stats) {
  const auto refuse = [&](tail_status status, std::uint64_t at) { return refused_check(status, at, file_size); };
  const std::uint64_t off = header.tail_offset;
  payload_start tail_start;
  auto objects = read_region(source, off, header.tail_length, tail_object_type, options, tail_start,
                             stats.tail_first_pass, stats.tail_object_pass);
  if (!objects) {
    return fail(std::move(objects).error());
  }
  if (!objects.value()) {
    return refuse(tail_status::bad_tail_container, off);
  }

  // Both sums are within the file's size or compared as checked sums.
  const std::uint64_t final_at = off + header.tail_length;  // within the file: no wrap
  const auto whole = checked_add(final_at, header.final_length);
  const bool complete = whole && *whole == file_size;
  const bool final_missing = header.final_length > 0 && final_at == file_size;
  if (!complete && !final_missing) {
    return refuse(tail_status::size_mismatch, final_at);
  }
  std::vector<comment_attribute> attributes;
  std::vector<object> final_objects;
  payload_start final_start;
  const bool has_final = complete && header.final_length > 0;
  if (has_final) {
    auto finals = read_region(source, final_at, header.final_length, attribute_object_type, options, final_start,
                              stats.final_first_pass, stats.final_object_pass);
    if (!finals) {
      return fail(std::move(finals).error());
    }
    if (!finals.value()) {
      return refuse(tail_status::bad_final_container, final_at);
    }
    attributes.reserve(finals.value()->size());
    for (const object& a : *finals.value()) {
      attributes.push_back(parse_attribute(a.view().bytes()));
    }
    order_attributes(attributes, nullptr);  // final_objects keep every object, in file order
    if (options.return_tail_objects) {
      final_objects = std::move(*finals.value());  // counted in the copies' bound with the attributes
    }
  }
  tail_check r;
  r.status = complete ? tail_status::valid : tail_status::final_container_missing;
  r.check_offset = off;
  r.data_end = off;
  r.objects = std::move(*objects.value());
  r.attributes = std::move(attributes);
  r.final_objects = std::move(final_objects);
  // Each region's payload is at most the payload cap (a size_t) in 64 bits:
  // the sum does not wrap.
  r.after_size = tail_start.size + final_start.size;
  r.after_head = tail_start.head;
  r.after_head_size = tail_start.head_size;
  for (std::size_t i = 0; i < final_start.head_size && r.after_head_size < r.after_head.size(); ++i) {
    r.after_head[r.after_head_size++] = final_start.head[i];
  }
  return r;
}

}  // namespace

result<walk_stop> walk_to_tail(byte_source& source, std::uint32_t header_length, std::uint64_t tail_offset,
                               std::uint64_t file_size, const reader_options& options) {
  // Every container header from the header length up to 0x48, strictly, with
  // the step rules of the scan that reads the data.
  auto walker = container_reader::open_region(source, header_length, file_size, strict(options));
  if (!walker) {
    return fail(std::move(walker).error());
  }
  return walker.value().walk_to(tail_offset);
}

tail_status walk_status(const walk_stop& stop) noexcept {
  return stop.what == walk_stop::kind::passed ? tail_status::not_a_boundary : tail_status::walk_failed;
}

result<tail_check> check_tail_with_stats(byte_source& source, const raw_header& header, std::uint64_t file_size,
                                         const reader_options& options, region_stats& stats, tail_walk walk) {
  const auto refuse = [&](tail_status status, std::uint64_t at) { return refused_check(status, at, file_size); };

  const std::uint64_t off = header.tail_offset;
  if (off == 0) {
    return refuse(tail_status::none, 0);
  }
  if (header.version_field < min_tail_version) {
    return refuse(tail_status::version_too_old, 8);
  }
  const auto tail_end = checked_add(off, header.tail_length);
  if (off < header.header_length || off > file_size || !tail_end || *tail_end > file_size) {
    return refuse(tail_status::offset_out_of_range, off);
  }

  if (walk == tail_walk::now) {
    auto stop = walk_to_tail(source, header.header_length, off, file_size, options);
    if (!stop) {
      return fail(std::move(stop).error());
    }
    if (stop.value().what != walk_stop::kind::landed) {
      return refuse(walk_status(stop.value()), stop.value().offset);
    }
    return check_regions(source, header, file_size, options, stats);
  }
  auto regions = check_regions(source, header, file_size, options, stats);
  if (regions && (regions.value().status == tail_status::valid ||
                  regions.value().status == tail_status::final_container_missing)) {
    regions.value().walk_pending = true;
    return regions;
  }
  // Refused, or unreadable: a walk that does not land comes before either.
  auto stop = walk_to_tail(source, header.header_length, off, file_size, options);
  if (!stop) {
    return fail(std::move(stop).error());
  }
  if (stop.value().what != walk_stop::kind::landed) {
    return refuse(walk_status(stop.value()), stop.value().offset);
  }
  return regions;
}

}  // namespace blfx::detail
