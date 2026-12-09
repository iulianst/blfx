// The differential test's inputs (oracle_inputs.hpp). Every image is made
// here by hand: the variable-length objects by the hand-written images of
// expected_images.hpp, the fixed-size objects from the size blfx's typed
// struct encodes to, filled with the hand assembler's pattern, and the
// timestamp and seek files as the C interface's own tests build them.
#include "oracle_inputs.hpp"

#include "blf_builder.hpp"
#include "expected_images.hpp"
#include "seek_file.hpp"

#include <blfx/options.hpp>
#include <blfx/visit.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace blfx::test::oracle {
namespace {

namespace img = blfx_expected_images;

constexpr std::uint64_t ms = 1000000;
constexpr std::uint64_t max64 = std::numeric_limits<std::uint64_t>::max();
// 2^64 / 10000 + 1: its x 10000 product passes 2^64 (format-notes §16).
constexpr std::uint64_t overflow_raw = 1844674407370956;

// The types padded inside a container (format-notes §7).
std::size_t pad_of(std::uint32_t type, std::size_t size) {
  switch (type) {
    case 6: case 7: case 8: case 9: case 32: case 33: case 65: case 69: case 71: case 72:
    case 76: case 77: case 78: case 79: case 80: case 81: case 83: case 84: case 85:
    case 90: case 92: case 93: case 96: case 97: case 102:
      return size % 4;
    default:
      return 0;
  }
}

std::uint32_t type_of(const std::vector<std::byte>& o) { return static_cast<std::uint32_t>(read_le(o, 12, 4)); }

// The pointer members of a variable-length type's 64-bit structure, the
// structure's size and its alignment gaps (format-notes §11, §12, §17):
// {slot, length member, length width, unit}, {first byte, count}. Written
// by hand from the measured layouts.
struct pointer_layout {
  std::size_t memory_size;
  std::vector<pointer_slot> pointers;
  std::vector<byte_span> gaps;
};

pointer_layout layout_of(std::uint32_t type) {
  const std::size_t w = sizeof(wchar_t);
  switch (type) {
    case 6: case 7: case 8: case 9: return {56, {{40, 32, 4, 1}, {48, 36, 4, 1}}, {}};
    case 32: return {72, {{64, 56, 4, 1}}, {{47, 1}, {53, 3}, {60, 4}}};
    case 33: return {80, {{72, 64, 4, 1}}, {{55, 1}, {61, 3}, {68, 4}}};
    case 65: return {56, {{48, 40, 4, 1}}, {{44, 4}}};
    case 69: return {56, {{48, 42, 2, 1}}, {{44, 4}}};
    case 71: return {64, {{56, 54, 2, 1}}, {}};
    case 72: return {72, {{56, 48, 4, 1}, {64, 52, 4, 1}}, {}};
    case 76: case 77: case 84: case 85: return {80, {{72, 64, 4, 1}}, {{68, 4}}};
    case 78: return {88, {{80, 76, 4, 1}}, {{44, 4}}};
    case 79: case 80: return {88, {{80, 72, 4, 1}}, {{76, 4}}};
    case 81: return {96, {{88, 80, 4, 1}}, {{84, 4}}};
    case 83: return {56, {{48, 46, 2, 1}}, {}};
    case 92: return {48, {{40, 36, 4, 1}}, {}};
    case 93: return {56, {{48, 42, 2, 1}}, {{44, 4}}};
    case 96: return {88, {{64, 48, 4, 1}, {72, 52, 4, 1}, {80, 56, 4, 1}}, {{45, 3}, {60, 4}}};
    case 97: return {80, {{72, 64, 2, 1}}, {{55, 1}, {58, 2}, {66, 6}}};
    case 102: return {64, {{56, 44, 2, 1}}, {{52, 4}}};
    case 118: return {88, {{64, 48, 4, w}, {72, 52, 4, w}, {80, 56, 4, w}}, {{38, 2}, {60, 4}}};
    case 119: return {80, {{56, 44, 4, 1}, {64, 48, 4, 1}, {72, 52, 4, 1}}, {}};
    case 120: case 121: case 122: case 123: return {72, {{64, 54, 2, 1}}, {}};
    case 128: return {64, {{48, 36, 4, 1}, {56, 40, 4, 1}}, {{44, 4}}};
    case 139: return {144, {{136, 52, 2, 1}}, {{35, 1}, {42, 2}, {49, 1}, {59, 1}, {65, 3}}};
    case 140: return {152, {{144, 60, 2, 1}}, {{33, 3}, {67, 1}, {78, 2}, {92, 4}}};
    default: return {0, {}, {}};
  }
}

// The types whose object size field the reference writer takes only as
// the object's size on disk; for every other type whose structure holds
// pointers it takes only the structure's size plus the parts' bytes in
// memory (format-notes §18). Written by hand from the observed split.
bool size_field_is_disk_size(std::uint32_t type) {
  return type == 71 || type == 78 || type == 83 || type == 92 || type == 102 || (type >= 120 && type <= 123) ||
         type == 128 || type == 139 || type == 140;
}

bool has_pointers(std::uint32_t type) { return !layout_of(type).pointers.empty(); }

// A variable-length object: its image, pad, structure size and pointers.
object_entry variable(std::string name, std::vector<std::byte> bytes) {
  const std::uint32_t type = type_of(bytes);
  pointer_layout l = layout_of(type);
  if (l.pointers.empty()) {
    throw std::logic_error("oracle_inputs: no pointer layout for type " + std::to_string(type));
  }
  object_entry e;
  e.name = std::move(name);
  e.pad = pad_of(type, bytes.size());
  e.memory_size = l.memory_size;
  e.pointers = std::move(l.pointers);
  e.gaps = std::move(l.gaps);
  e.bytes = std::move(bytes);
  return e;
}

// An object read as it is stored: a fixed-size or CAN FD 64 object, whose
// structure is `memory_size` bytes.
object_entry stored(std::string name, std::vector<std::byte> bytes, std::size_t memory_size) {
  object_entry e;
  e.name = std::move(name);
  e.pad = pad_of(type_of(bytes), bytes.size());
  e.memory_size = memory_size;
  e.bytes = std::move(bytes);
  return e;
}

// A 56-byte CAN message (type 86) at `ns` nanoseconds, flags 2, CAN id `id`.
object_entry can_at(std::string name, std::uint64_t ns, std::uint32_t id, std::uint32_t seed) {
  auto o = timed_object(2, ns, seed, 56);
  put_field(o, 36, id, 4);
  return stored(std::move(name), std::move(o), 56);
}

// A fixed-size typed struct T: the size its default value encodes to, the
// header of that encoding (signature, header size and version, size, type),
// flags 2, a timestamp of 2 ms, every byte after the header the
// assembler's pattern.
template <class T>
void add_fixed(std::vector<object_entry>& out) {
  const auto number = static_cast<std::uint32_t>(T::type);
  if (has_pointers(number) || number == 101 || number == 104) {
    return;  // made by hand below
  }
  const blfx::encode_options options;
  const T value{};
  auto size = value.encoded_size(options);
  if (!size) {
    throw std::logic_error("oracle_inputs: no encoded size for type " + std::to_string(number));
  }
  std::vector<std::byte> o(static_cast<std::size_t>(size.value()));
  if (!value.encode_to(o, options)) {
    throw std::logic_error("oracle_inputs: cannot encode type " + std::to_string(number));
  }
  const auto header_size = static_cast<std::size_t>(read_le(o, 4, 2));
  const auto filler = pattern(o.size(), number);
  for (std::size_t i = header_size; i < o.size(); ++i) {
    o[i] = filler[i];
  }
  if (o.size() >= 32) {
    put_field(o, 16, 2, 4);
    put_field(o, 24, 2 * ms, 8);
  }
  out.push_back(stored("type_" + std::to_string(number), std::move(o), static_cast<std::size_t>(size.value())));
}

template <class... Ts>
void add_fixed_types(std::vector<object_entry>& out, blfx::detail::type_list<Ts...>) {
  (add_fixed<Ts>(out), ...);
}

// A CAN FD 64 object (format-notes §13) with 8 data bytes and an
// extension block: the full form (the whole structure, the block at its
// place) or the compact form (the block right after the data).
object_entry canfd64(std::uint32_t type, bool full) {
  const std::size_t fixed = type == 101 ? 72 : 76;
  const std::size_t structure = type == 101 ? 144 : 152;
  const std::size_t block = full ? fixed + 64 : fixed + 8;
  const std::size_t size = full ? structure : fixed + 16;
  object_options oo;
  oo.flags = 2;
  oo.timestamp = 2 * ms;
  auto o = make_object(type, static_cast<std::uint32_t>(size), 7, oo);
  put_field(o, 33, 8, 1);  // DLC
  put_field(o, 34, 8, 1);  // valid data bytes
  put_field(o, type == 101 ? 67 : 42, block, 1);  // extension data offset
  if (full) {
    for (std::size_t i = fixed + 8; i < block; ++i) {
      o[i] = std::byte{0};  // the unused data bytes
    }
    if (type == 104) {
      o[148] = o[149] = o[150] = o[151] = std::byte{0};  // tail padding
    }
  }
  return stored(std::string(full ? "full_" : "compact_") + std::to_string(type), std::move(o), structure);
}

// The type-118 image at 2-byte units, its texts widened to `width`-byte
// units (format-notes §14): the size and the lengths (in units) follow.
std::vector<std::byte> test_structure_at(int width) {
  const auto two = img::test_structure_bytes();
  if (width == 2) {
    return two;
  }
  std::vector<std::byte> o(two.begin(), two.begin() + 60);
  for (std::size_t at = 60; at + 1 < two.size(); at += 2) {
    o.push_back(two[at]);
    o.push_back(two[at + 1]);
    o.push_back(std::byte{0});
    o.push_back(std::byte{0});
  }
  put_field(o, 8, o.size(), 4);
  return o;
}

std::vector<object_entry> every_type_objects() {
  std::vector<object_entry> v;
  add_fixed_types(v, blfx::detail::typed_structs{});
  for (const std::uint32_t n : {6u, 7u, 8u, 9u}) {
    v.push_back(variable("type_" + std::to_string(n), img::environment_variable_bytes(n)));
  }
  v.push_back(variable("type_65", img::app_text_bytes()));
  v.push_back(variable("type_72", img::system_variable_bytes()));
  v.push_back(variable("type_92", img::event_comment_bytes()));
  v.push_back(variable("type_93", img::wlan_frame_bytes()));
  v.push_back(variable("type_96", img::global_marker_bytes()));
  v.push_back(variable("type_97", img::afdx_frame_bytes()));
  v.push_back(variable("type_128", img::trigger_condition_bytes()));
  v.push_back(variable("type_139", img::can_xl_channel_frame_bytes()));
  v.push_back(variable("type_140", img::can_xl_channel_error_frame_bytes()));
  v.push_back(variable("type_71", img::ethernet_frame_bytes()));
  v.push_back(variable("type_102", img::ethernet_rx_error_bytes()));
  for (const std::uint32_t n : {120u, 121u, 122u, 123u}) {
    v.push_back(variable("type_" + std::to_string(n), img::frame_ex_bytes(n)));
  }
  v.push_back(variable("type_32", img::most_pkt_bytes()));
  v.push_back(variable("type_33", img::most_pkt2_bytes()));
  v.push_back(variable("type_69", img::most_alloc_tab_bytes()));
  v.push_back(variable("type_76", img::most150_message_bytes()));
  v.push_back(variable("type_77", img::most150_pkt_bytes()));
  v.push_back(variable("type_78", img::most_ethernet_pkt_bytes()));
  v.push_back(variable("type_79", img::most150_message_fragment_bytes()));
  v.push_back(variable("type_80", img::most150_pkt_fragment_bytes()));
  v.push_back(variable("type_81", img::most_ethernet_pkt_fragment_bytes()));
  v.push_back(variable("type_83", img::most150_alloc_tab_bytes()));
  v.push_back(variable("type_84", img::most50_message_bytes()));
  v.push_back(variable("type_85", img::most50_pkt_bytes()));
  v.push_back(variable("type_119", img::diag_request_interpretation_bytes()));
  for (const std::uint32_t n : {101u, 104u}) {
    v.push_back(canfd64(n, true));
    v.push_back(canfd64(n, false));
  }
  return v;
}

// [1 ms][case object][3 ms]; the case object's id is 0x222 where it has one.
file_entry timestamp_case(std::string name, std::uint32_t flags, std::uint64_t raw, std::uint16_t version = 1,
                          std::uint32_t size = 56) {
  auto o = timed_object(flags, raw, 2, size);
  if (size >= 40) {
    put_field(o, 36, 0x222, 4);
  }
  put_field(o, 6, version, 2);
  file_entry f;
  f.name = "timestamp_" + name;
  f.kind = file_kind::timestamp_case;
  f.objects.push_back(can_at("a", 1 * ms, 0x111, 1));
  f.objects.push_back(stored(std::move(name), std::move(o), 56));
  f.objects.push_back(can_at("s", 3 * ms, 0x333, 3));
  f.case_index = 1;
  return f;
}

file_entry wrapping(std::string name, std::vector<object_entry> objects) {
  file_entry f;
  f.name = "wrapping_" + std::move(name);
  f.kind = file_kind::wrapping_seek;
  f.objects = std::move(objects);
  return f;
}

object_entry timed(std::string name, std::uint32_t flags, std::uint64_t raw, std::uint32_t seed) {
  return stored(std::move(name), timed_object(flags, raw, seed), 56);
}

std::uint64_t le(const std::vector<std::byte>& b, std::size_t at, std::size_t width) {
  return read_le(b, at, static_cast<int>(width));
}

// Whether `width` is one the test's wide text can have (bytes per unit).
bool wide_width_known(int width) { return width == 2 || width == 4; }

// The size field a read of the test's type-118 object returns with its
// texts at `width` bytes per unit (format-notes §18): the 64-bit structure
// plus the texts' units at that width.
std::size_t type118_read_size(int width) {
  const auto bytes = img::test_structure_bytes();
  const std::uint64_t units = le(bytes, 48, 4) + le(bytes, 52, 4) + le(bytes, 56, 4);
  return layout_of(118).memory_size + static_cast<std::size_t>(units) * static_cast<std::size_t>(width);
}

// The exact time offset in nanoseconds of a last object (format-notes §3):
// raw x 10000 under flags bit 0, else raw under bit 1, else none; none for
// an object shorter than 32 bytes, which carries no timestamp. Whether it
// reaches 2^63, without forming a product past 64 bits.
bool offset_reaches_2_63(const header_time_case& c) {
  constexpr std::uint64_t two_63 = std::uint64_t{1} << 63;
  if (!c.has_object || c.last_size < 32) {
    return false;
  }
  if ((c.flags & 1u) != 0) {
    return c.raw >= two_63 / 10000 + 1;  // 922337203685478 x 10000 is the first product past 2^63
  }
  if ((c.flags & 2u) != 0) {
    return c.raw >= two_63;
  }
  return false;
}

}  // namespace

std::optional<library_expectations> expectations_for(std::uint32_t version_field, bool linux_library) {
  // The library's text width: 2 bytes on Windows; on Linux 4 bytes for the
  // version writing 5050600 and 2 for the one writing 5090200 (observed in
  // the files each wrote and in the units each read call returned). blfx's
  // C interface keeps the platform's wchar_t with both. The version writing
  // 5090200 also leaves the bytes past a short object undefined when it is
  // read after a timestamp peek (observed on 16- and 24-byte objects; taken
  // here for any object shorter than its structure), and knows the 2026
  // types.
  int library_width = 0;
  bool after_peek = false;
  bool new_types = false;
  bool start_time_2 = false;
  const int blfx_width = linux_library ? 4 : 2;
  if (version_field == 5050600) {
    library_width = linux_library ? 4 : 2;
    after_peek = true;
  } else if (version_field == 5090200) {
    library_width = 2;
    new_types = true;
    start_time_2 = true;
  } else {
    return std::nullopt;
  }
  library_expectations x;
  x.library_width = library_width;
  x.blfx_width = blfx_width;
  x.library_type118_size = type118_read_size(library_width);
  x.blfx_type118_size = type118_read_size(blfx_width);
  x.compare_bytes_after_peek = after_peek;
  x.knows_new_types = new_types;
  x.has_start_time_2 = start_time_2;
  return x;
}

bool added_in_2026(std::uint32_t type) { return type == 108 || type == 134 || (type >= 136 && type <= 141); }

bool same_units(const unsigned char* a, int a_width, const unsigned char* b, int b_width, std::size_t units) {
  const auto known = [](int w) { return w == 1 || wide_width_known(w); };
  if (!known(a_width) || !known(b_width)) {
    throw std::logic_error("oracle_inputs: a code unit of an unknown width");
  }
  const auto wa = static_cast<std::size_t>(a_width);
  const auto wb = static_cast<std::size_t>(b_width);
  const auto unit_at = [](const unsigned char* p, std::size_t width) {
    std::uint32_t v = 0;
    for (std::size_t k = 0; k < width; ++k) {
      v |= std::uint32_t{p[k]} << (8 * k);
    }
    return v;
  };
  for (std::size_t i = 0; i < units; ++i) {
    if (unit_at(a + i * wa, wa) != unit_at(b + i * wb, wb)) {
      return false;
    }
  }
  return true;
}

std::size_t bytes_compared_after_peek(const library_expectations& x, const object_entry& e) {
  if (x.compare_bytes_after_peek || e.bytes.size() >= e.memory_size) {
    return e.memory_size;
  }
  return e.bytes.size();
}

std::uint32_t memory_form::size_field() const {
  std::uint32_t v = 0;
  std::memcpy(&v, reinterpret_cast<const unsigned char*>(storage.data()) + 8, sizeof v);
  return v;
}

memory_form to_memory(const object_entry& e, int wide_width) {
  if (!wide_width_known(wide_width)) {
    throw std::logic_error("oracle_inputs: a wide width other than 2 or 4");
  }
  memory_form m;
  if (e.pointers.empty()) {
    const std::size_t size = e.bytes.size() < 32 ? 32 : e.bytes.size();
    m.storage.assign((size + 7) / 8, 0);
    std::memcpy(m.storage.data(), e.bytes.data(), e.bytes.size());
    return m;
  }
  m.storage.assign((e.memory_size + 7) / 8, 0);
  auto* base = reinterpret_cast<unsigned char*>(m.storage.data());
  const auto type = static_cast<std::uint32_t>(le(e.bytes, 12, 4));
  std::uint64_t counted = 0;
  for (const auto& p : e.pointers) {
    counted += le(e.bytes, p.length_at, p.length_width);
  }
  std::size_t disk_unit = 1;
  std::size_t start = e.bytes.size() - static_cast<std::size_t>(counted);
  if (type == 118) {
    start = 60;
    disk_unit = counted == 0 ? 2 : (e.bytes.size() - 60) / static_cast<std::size_t>(counted);
  }
  const std::size_t members = start < e.pointers.front().slot ? start : e.pointers.front().slot;
  std::memcpy(base, e.bytes.data(), members);
  std::size_t at = start;
  std::uint64_t in_memory = e.memory_size;
  for (const auto& p : e.pointers) {
    const auto n = static_cast<std::size_t>(le(e.bytes, p.length_at, p.length_width));
    // A text's units at the width of the library the form is handed to.
    const std::size_t unit_bytes = p.unit == 1 ? 1 : static_cast<std::size_t>(wide_width);
    std::vector<unsigned char> part;
    for (std::size_t i = 0; i < n; ++i) {
      const std::uint64_t unit = le(e.bytes, at + i * disk_unit, disk_unit);
      for (std::size_t k = 0; k < unit_bytes; ++k) {
        part.push_back(static_cast<unsigned char>((unit >> (8 * k)) & 0xFF));
      }
    }
    at += n * disk_unit;
    in_memory += part.size();
    m.parts.push_back(std::move(part));
    unsigned char* data = n == 0 ? nullptr : m.parts.back().data();
    std::memcpy(base + p.slot, &data, sizeof data);
  }
  const std::uint64_t field = size_field_is_disk_size(type) ? e.bytes.size() : in_memory;
  if (field > std::numeric_limits<std::uint32_t>::max()) {
    throw std::logic_error("oracle_inputs: a memory form's size passes 32 bits");
  }
  const auto size = static_cast<std::uint32_t>(field);
  std::memcpy(base + 8, &size, sizeof size);
  return m;
}

std::vector<file_entry> oracle_files() {
  std::vector<file_entry> files;

  file_entry all;
  all.name = "every_type";
  all.kind = file_kind::every_type;
  all.objects = every_type_objects();
  files.push_back(std::move(all));

  for (const int width : {2, 4}) {
    file_entry f;
    f.name = "wide_text_" + std::to_string(width);
    f.kind = file_kind::wide_text;
    f.wide_width = width;
    f.objects.push_back(can_at("a", 1 * ms, 0x111, 1));
    f.objects.push_back(variable("test_structure", test_structure_at(width)));
    f.objects.push_back(can_at("s", 3 * ms, 0x333, 3));
    files.push_back(std::move(f));
  }

  constexpr std::uint64_t raw = 2 * ms;
  for (const std::uint32_t flags : {2u, 1u, 3u, 0xFFFFFFFFu, 0u, 4u, 0x80000002u}) {
    files.push_back(timestamp_case("flags_" + std::to_string(flags), flags, raw));
  }
  for (const std::uint16_t version : {std::uint16_t{0}, std::uint16_t{4}, std::uint16_t{0xFFFF}}) {
    files.push_back(timestamp_case("version_" + std::to_string(version), 2, raw, version));
  }
  files.push_back(timestamp_case("short_16", 2, raw, 1, 16));
  files.push_back(timestamp_case("short_24", 2, raw, 1, 24));
  files.push_back(timestamp_case("overflow", 1, overflow_raw));

  const auto ov = [] { return timed("ov", 1, overflow_raw, 20); };
  files.push_back(wrapping("a", {timed("a", 2, 1 * ms, 21), ov(), timed("c", 2, 5 * ms, 22)}));
  files.push_back(wrapping("b", {ov(), timed("a", 2, 1 * ms, 23), timed("b", 2, 2 * ms, 24)}));
  files.push_back(wrapping("c", {timed("first", 2, 1 * ms, 26), timed("x", 1, 1844674407370955, 25),
                                 timed("last", 2, 5 * ms, 27)}));
  files.push_back(wrapping("d", {timed("first", 2, 1 * ms, 28), timed("y", 1, max64, 29),
                                 timed("last", 2, 5 * ms, 30)}));
  files.push_back(wrapping("e", {timed("first", 2, 1 * ms, 31), timed("z", 2, max64, 32),
                                 timed("last", 2, 5 * ms, 33)}));

  file_entry series;
  series.name = "series";
  series.kind = file_kind::seek_series;
  for (std::uint32_t i = 0; i < 20000; ++i) {
    series.objects.push_back(can_at("series_" + std::to_string(i), (std::uint64_t{i} + 1) * ms, i, i % 64 + 1));
  }
  files.push_back(std::move(series));
  return files;
}

std::vector<object_entry> written_objects(const std::vector<file_entry>& files, const library_expectations& x) {
  const auto named = [&files](const std::string& name) -> const file_entry& {
    for (const auto& f : files) {
      if (f.name == name) {
        return f;
      }
    }
    throw std::logic_error("oracle_inputs: no input file " + name);
  };
  if (!wide_width_known(x.library_width)) {
    throw std::logic_error("oracle_inputs: a library width other than 2 or 4");
  }
  std::vector<object_entry> v;
  for (const auto& o : named("every_type").objects) {
    if (x.knows_new_types || o.bytes.size() < 16 || !added_in_2026(type_of(o.bytes))) {
      v.push_back(o);
    }
  }
  for (const auto& o : named("wide_text_" + std::to_string(x.library_width)).objects) {
    v.push_back(o);
  }
  return v;
}

std::vector<std::uint64_t> seek_targets(const file_entry& file) {
  if (file.kind == file_kind::timestamp_case) {
    return {0, 1500000, 2 * ms, 2500000, 3 * ms, 19000 * ms, 21000 * ms};
  }
  if (file.kind == file_kind::seek_series) {
    return {0, 15000 * ms, 99000 * ms};
  }
  if (file.kind != file_kind::wrapping_seek) {
    return {};
  }
  if (file.name == "wrapping_a") {
    return {0, 8383, 8384, 8385, 1 * ms, 1 * ms + 1, 2 * ms, 5 * ms, 6 * ms, max64 - 1, max64};
  }
  if (file.name == "wrapping_b") {
    return {0, 5000, 8384, 8385, 10000, 1 * ms, 1500000, 2 * ms, 2 * ms + 1, max64};
  }
  if (file.name == "wrapping_c") {
    return {2 * ms, 6 * ms, 18446744073709550000u, 18446744073709550001u, max64};
  }
  if (file.name == "wrapping_d") {
    return {0, 1 * ms, 2 * ms, 6 * ms, 18446744073709541615u, 18446744073709541616u, max64};
  }
  return {2 * ms, 6 * ms, max64 - 1, max64};
}

std::vector<header_time_case> header_time_cases() {
  constexpr start_time s2021{2021, 3, 2, 9, 13, 14, 15, 678};
  constexpr std::uint64_t day = 86400000 * ms;
  std::vector<header_time_case> v;
  const auto add = [&v](std::string name, start_time start, std::uint32_t flags, std::uint64_t raw, bool on_linux) {
    header_time_case c;
    c.name = std::move(name);
    c.start = start;
    c.flags = flags;
    c.raw = raw;
    c.compare_linux = on_linux;
    v.push_back(c);
  };
  // Huge and overflowing timestamps after a 2021 start (format-notes §3):
  // compared with the Linux library only where the offset is below 2^63 and
  // its sum stays below 2^63 ns after 1970 without a x 10000 overflow.
  add("ten_us_100", s2021, 1, 100, true);
  add("ns_one_hour", s2021, 2, 3600000 * ms, true);
  add("ten_us_no_overflow_edge", s2021, 1, 1844674407370955, false);
  add("ten_us_overflow", s2021, 1, overflow_raw, false);
  add("ten_us_overflow_plus_1s", s2021, 1, overflow_raw + 100000, false);
  add("ten_us_overflow_plus_1h", s2021, 1, overflow_raw + 360000000, false);
  add("ten_us_9e14", s2021, 1, 900000000000000, false);
  add("ten_us_1e15", s2021, 1, 1000000000000000, false);
  add("ten_us_2_63", s2021, 1, std::uint64_t{1} << 63, false);
  add("ten_us_max", s2021, 1, max64, false);
  add("ten_us_wrap_edge", s2021, 1, 184467440737095516, false);
  add("ten_us_wrap_edge_plus_1", s2021, 1, 184467440737095517, false);
  add("ten_us_wrap_edge_plus_1h", s2021, 1, 184467440737095517 + 360000000, false);
  add("ns_max", s2021, 2, max64, false);
  add("ns_max_less_1ms", s2021, 2, max64 - 1000000 + 1, false);
  add("ns_max_less_1_5ms", s2021, 2, max64 - 1500000 + 1, false);
  add("ns_max_less_1h", s2021, 2, max64 - 3600000 * ms + 1, false);
  add("ns_max_less_1d", s2021, 2, max64 - day + 1, false);
  add("ns_max_less_25d", s2021, 2, max64 - 25 * day + 1, false);
  add("ns_max_less_365d", s2021, 2, max64 - 365 * day + 1, false);
  add("ns_max_less_36500d", s2021, 2, max64 - 36500 * day + 1, false);
  add("ns_max_less_106751d", s2021, 2, max64 - 106751 * day + 1, false);
  add("ns_2_63_less_1", s2021, 2, (std::uint64_t{1} << 63) - 1, false);
  // The last raw value under bit 0 whose x 10000 product stays below 2^63,
  // and the first that reaches it.
  add("ten_us_2_63_edge_below", s2021, 1, 922337203685477, false);
  add("ten_us_2_63_edge", s2021, 1, 922337203685478, false);
  add("ns_2_63", s2021, 2, std::uint64_t{1} << 63, false);
  add("ns_1e19", s2021, 2, 10000000000000000000u, false);
  for (const std::uint64_t days : {24u, 25u, 50u, 365u, 49710u, 36500u, 73000u}) {
    add("ns_" + std::to_string(days) + "d", s2021, 2, days * day, true);
  }
  add("ns_2147483647ms", s2021, 2, 2147483647 * ms, true);
  add("ns_2147483648ms", s2021, 2, 2147483648 * ms, true);
  add("ns_2147483647s", s2021, 2, 2147483647000000000, true);
  add("ns_2147483648s", s2021, 2, 2147483648000000000, true);
  add("ns_4294967295s", s2021, 2, 4294967295000000000, true);
  add("ns_4294967296s", s2021, 2, 4294967296000000000, true);
  add("ns_106751d", s2021, 2, 106751 * day, false);
  add("ns_105850d", s2021, 2, 290 * 365 * day, false);
  // The edges of the Windows file-time range and invalid starts (format-
  // notes §3): compared with the Windows library only.
  add("ten_us_1e17", s2021, 1, 100000000000000000, false);
  add("ten_us_2_63_less_8_units", s2021, 1, 92233720368547758, false);
  add("ten_us_9e16", s2021, 1, 90000000000000000, false);
  add("ten_us_8e16", s2021, 1, 80000000000000000, false);
  add("ten_us_8_7e16", s2021, 1, 87000000000000000, false);
  add("start_1601_ten_us_max", {1601, 1, 1, 1, 0, 0, 0, 0}, 1, max64, false);
  add("start_1601_ns_1_5ms", {1601, 1, 1, 1, 0, 0, 0, 0}, 2, 1500000, false);
  add("start_1600_flags_0", {1600, 12, 0, 31, 23, 59, 59, 999}, 0, 0, false);
  add("start_1500_flags_0", {1500, 6, 0, 15, 12, 0, 0, 0}, 0, 0, false);
  add("start_1600_ns_1_5ms", {1600, 12, 0, 31, 23, 59, 59, 999}, 2, 1500000, false);
  add("start_30828_ns_10ms", {30828, 9, 4, 14, 2, 48, 5, 477}, 2, 10000000, false);
  add("start_30828_flags_0", {30828, 9, 4, 14, 2, 48, 5, 477}, 0, 0, false);
  add("start_30828_ms_0_ns_0", {30828, 9, 4, 14, 2, 48, 5, 0}, 2, 0, false);
  add("start_30828_dec_flags_0", {30828, 12, 0, 31, 0, 0, 0, 0}, 0, 0, false);
  add("start_30827_flags_0", {30827, 12, 5, 31, 23, 59, 59, 999}, 0, 0, false);
  add("start_30827_ns_1ms", {30827, 12, 5, 31, 23, 59, 59, 999}, 2, 1000000, false);
  add("start_30827_ns_500ms", {30827, 12, 5, 31, 23, 59, 59, 0}, 2, 500000000, false);
  add("start_month_13", {2021, 13, 2, 9, 13, 14, 15, 678}, 2, 1500000, false);
  add("start_feb_30", {2021, 2, 2, 30, 13, 14, 15, 678}, 2, 1500000, false);
  add("start_hour_24", {2021, 3, 2, 9, 24, 14, 15, 678}, 2, 1500000, false);
  add("start_ms_1000", {2021, 3, 2, 9, 13, 14, 15, 1000}, 2, 1500000, false);
  add("start_year_0", {0, 3, 2, 9, 13, 14, 15, 678}, 2, 1500000, false);
  // Ordinary values: the day of week is recomputed, the flag bits select
  // the unit, starts around 1970.
  add("start_dow_7", {2021, 3, 7, 9, 13, 14, 15, 678}, 2, 1500000, true);
  add("start_dow_5", {2021, 3, 5, 9, 13, 14, 15, 678}, 2, 1500000, true);
  add("start_1970", {1970, 1, 4, 1, 0, 0, 0, 0}, 2, 1500000, true);
  add("start_1969_to_1970", {1969, 12, 3, 31, 23, 59, 59, 999}, 2, 1 * ms, true);
  for (const std::uint32_t flags : {0u, 4u, 0x80000000u, 1u, 3u, 0xFFFFFFFFu, 2u, 0x80000002u}) {
    for (const std::uint64_t r : {std::uint64_t{1500000}, std::uint64_t{123456789}}) {
      add("flags_" + std::to_string(flags) + "_raw_" + std::to_string(r), s2021, flags, r, true);
    }
  }
  // Short last objects (nothing past them: the other library is given zeros
  // there) and header versions the writer ignores.
  for (const std::uint32_t size : {16u, 24u}) {
    for (const std::uint32_t flags : {1u, 2u}) {
      header_time_case c;
      c.name = "short_" + std::to_string(size) + "_flags_" + std::to_string(flags);
      c.start = s2021;
      c.last_size = size;
      c.flags = flags;
      c.raw = 999999999;
      c.compare_linux = true;
      v.push_back(c);
    }
  }
  for (const std::uint16_t version : {std::uint16_t{0}, std::uint16_t{4}, std::uint16_t{0xFFFF}}) {
    for (const std::uint32_t size : {32u, 56u}) {
      for (const std::uint32_t flags : {1u, 2u}) {
        header_time_case c;
        c.name = "version_" + std::to_string(version) + "_size_" + std::to_string(size) + "_flags_" +
                 std::to_string(flags);
        c.start = s2021;
        c.last_size = size;
        c.header_version = version;
        c.flags = flags;
        c.raw = 1500000;
        c.compare_linux = true;
        v.push_back(c);
      }
    }
  }
  // An exact time offset (format-notes §3) of 2^63 ns or more: compared
  // with neither library, since its versions' Windows libraries can
  // disagree there (§14).
  for (auto& c : v) {
    if (offset_reaches_2_63(c)) {
      c.compare_windows = false;
      c.compare_linux = false;
    }
  }
  // No object written: never compared (the other library's value is not
  // determined by the file, format-notes §3); blfx's own value asserted.
  {
    header_time_case c;
    c.name = "no_object";
    c.start = {2021, 3, 5, 9, 13, 14, 15, 678};
    c.has_object = false;
    c.compare_windows = false;
    c.blfx_expected = s2021;
    v.push_back(c);
    c.name = "no_object_month_13";
    c.start = {2021, 13, 2, 9, 13, 14, 15, 678};
    c.blfx_expected = start_time{};
    v.push_back(c);
  }
  return v;
}

std::vector<start_time_2_case> start_time_2_cases() {
  static constexpr start_time s2021{2021, 3, 2, 9, 13, 14, 15, 678};
  std::vector<start_time_2_case> v;
  const auto add = [&v](std::string name, std::uint32_t ns, std::uint8_t valid, std::int16_t offset,
                        std::uint8_t dst, std::uint32_t flags, std::uint64_t raw) {
    start_time_2_case c;
    c.name = std::move(name);
    c.start = s2021;
    c.ns = ns;
    c.valid = valid;
    c.offset = offset;
    c.dst = dst;
    c.flags = flags;
    c.raw = raw;
    v.push_back(c);
  };
  // The observed case and the flag bytes: any non-zero counts as set; the
  // offset and daylight saving only with a valid time zone.
  add("observed", 123456789, 1, 120, 1, 2, 1 * ms);
  add("valid_2", 0, 2, 120, 0, 2, 1 * ms);
  add("valid_80", 0, 0x80, 120, 1, 2, 1 * ms);
  add("valid_ff", 0, 0xFF, -60, 0, 2, 1 * ms);
  add("dst_2", 0, 1, 120, 2, 2, 1 * ms);
  add("dst_ff", 0, 1, 330, 0xFF, 2, 1 * ms);
  add("invalid_with_dst", 0, 0, 120, 1, 2, 1 * ms);
  // Offsets as given.
  for (const std::int16_t offset : {std::int16_t{-32768}, std::int16_t{-1441}, std::int16_t{1441},
                                    std::int16_t{32767}}) {
    add("offset_" + std::to_string(offset), 0, 1, offset, 0, 2, 1 * ms);
  }
  // Nanoseconds at the 32-bit extremes and below 100 ns (format-notes §3).
  add("ns_7fffffff", 0x7FFFFFFFu, 1, 120, 0, 2, 1 * ms);
  add("ns_80000000", 0x80000000u, 1, 120, 0, 2, 1 * ms);
  add("ns_ffffffff", 0xFFFFFFFFu, 1, 120, 0, 2, 1 * ms);
  add("ns_999950_at_50", 999950, 0, 0, 0, 2, 50);
  add("ns_999950_at_49", 999950, 0, 0, 0, 2, 49);
  add("ns_999950_at_149", 999950, 0, 0, 0, 2, 149);
  add("ns_999950_at_1ms_50", 999950, 0, 0, 0, 2, 1 * ms + 50);
  add("ns_99_at_1", 99, 0, 0, 0, 2, 1);
  add("ns_999999_at_1", 999999, 0, 0, 0, 2, 1);
  add("ns_999950_ten_us_5", 999950, 0, 0, 0, 1, 5);
  add("ns_123456789_ten_us_123", 123456789, 1, 120, 0, 1, 123);
  add("ns_123456789_at_2_40", 123456789, 1, 120, 0, 2, (std::uint64_t{1} << 40) + 123);
  add("ns_ffffffff_at_2_40", 0xFFFFFFFFu, 1, 120, 0, 2, (std::uint64_t{1} << 40) + 123);
  // A last object with neither unit bit: flags 0, and two other values
  // without bit 0 or bit 1 (format-notes §3).
  add("ns_123456789_flags_0", 123456789, 1, 120, 0, 0, 1 * ms);
  add("ns_123456789_flags_4", 123456789, 1, 120, 0, 4, 1 * ms);
  add("ns_123456789_flags_80000000", 123456789, 1, 120, 0, 0x80000000u, 1 * ms);
  // The older call after it clears the nanoseconds and the time zone.
  add("old_setter_after", 123456789, 1, 120, 1, 2, 1 * ms + 123);
  v.back().old_setter_after = true;
  // Invalid starts, stored as given: year 1600 gives zeros at 0x38 and 0x5C
  // on both platforms; month 13 only on Windows (the Linux library
  // normalises it).
  add("year_1600", 123456789, 1, 120, 1, 2, 1 * ms);
  v.back().start = {1600, 3, 2, 9, 13, 14, 15, 678};
  add("month_13", 123456789, 1, 120, 1, 2, 1 * ms);
  v.back().start = {2021, 13, 2, 9, 13, 14, 15, 678};
  v.back().compare_linux = false;
  return v;
}

std::vector<object_entry> end_of_container_series() {
  std::vector<object_entry> out;
  for (std::uint32_t i = 0; i < 1020; ++i) {
    out.push_back(can_at("eoc_" + std::to_string(i), (std::uint64_t{i} + 1) * ms, i, i + 100));
  }
  return out;
}

std::vector<object_entry> exact_fill_series() {
  std::vector<object_entry> out;
  for (std::uint32_t i = 0; i < 1000; ++i) {
    const std::uint32_t size = i < 768 ? 132 : 128;
    object_options o;
    o.flags = 2;
    o.timestamp = 0;
    auto b = make_object(65, size, i + 1, o);
    put_field(b, 32, 0, 4);          // source 0
    put_field(b, 36, 0, 4);
    put_field(b, 40, size - 48, 4);  // the text's length
    put_field(b, 44, 0, 4);
    out.push_back(variable("fill_app0_" + std::to_string(i), std::move(b)));
  }
  for (std::uint32_t i = 0; i < exact_fill_cans; ++i) {
    out.push_back(can_at("fill_can_" + std::to_string(i), (std::uint64_t{i} + 1) * ms, i, i + 2000));
  }
  return out;
}

std::vector<object_entry> document_fill_series() {
  std::vector<object_entry> out;
  for (std::uint32_t i = 0; i < 32; ++i) {
    object_options o;
    o.flags = 2;
    o.timestamp = 0;
    auto b = make_object(65, 4096, i + 1, o);
    put_field(b, 32, 0, 4);          // source 0
    put_field(b, 36, 0, 4);
    put_field(b, 40, 4096 - 48, 4);  // the text's length
    put_field(b, 44, 0, 4);
    out.push_back(variable("docfill_app0_" + std::to_string(i), std::move(b)));
  }
  return out;
}

std::vector<end_of_container_edit> end_of_container_edits() {
  return {{"a_end", true, false, true},
          {"a_end_plus_1", true, true, false},
          {"b_end", false, false, false},
          {"b_end_plus_1", false, true, false}};
}

namespace {

// The 0x48..0x57 tail fields of a closed file, its regions' bounds checked
// against its size; empty when they do not hold.
struct tail_bounds {
  std::uint64_t tail_at = 0;
  std::uint64_t final_at = 0;
  std::uint64_t end = 0;
};

std::optional<tail_bounds> bounds_of(const std::vector<std::byte>& file) {
  if (file.size() < 144) {
    return std::nullopt;
  }
  const std::uint64_t at = read_le(file, 0x48, 8);
  const std::uint64_t tail_length = read_le(file, 0x50, 4);
  const std::uint64_t final_length = read_le(file, 0x54, 4);
  if (at < 144 || at > file.size() || file.size() - at != tail_length + final_length) {
    return std::nullopt;
  }
  return tail_bounds{at, at + tail_length, file.size()};
}

// The objects framed in `payload` by their size fields, type-65 ones
// followed by their pad; empty when an object does not frame.
std::optional<std::size_t> objects_in(const std::vector<std::byte>& payload) {
  std::size_t n = 0;
  std::uint64_t i = 0;
  while (i < payload.size()) {
    if (payload.size() - i < 16 || read_le(payload, i, 4) != 0x4A424F4Cu) {
      return std::nullopt;
    }
    const std::uint64_t osz = read_le(payload, i + 8, 4);
    const std::uint64_t type = read_le(payload, i + 12, 4);
    const std::uint64_t pad = type == 65 ? osz % 4 : 0;
    if (osz < 16 || osz + pad > payload.size() - i) {
      return std::nullopt;
    }
    i += osz + pad;
    ++n;
  }
  return n;
}

}  // namespace

std::vector<data_container> data_containers(const std::vector<std::byte>& file) {
  const walked_file w = walk_file(file);
  if (!w.clean || file.size() < 144) {
    return {};
  }
  const std::uint64_t at = read_le(file, 0x48, 8);
  std::vector<data_container> out;
  for (const walked_container& c : w.containers) {
    if (at == 0 || c.offset < at) {
      out.push_back({c.offset, c.payload.size()});
    }
  }
  return out;
}

std::optional<std::vector<std::byte>> with_first_index_entry(const std::vector<std::byte>& file,
                                                             std::uint64_t timestamp, std::uint64_t container,
                                                             std::uint32_t offset) {
  const auto b = bounds_of(file);
  const walked_file w = walk_file(file);
  if (!b || !w.clean) {
    return std::nullopt;
  }
  std::vector<std::byte> payload;
  std::vector<const walked_container*> tail;
  for (const walked_container& c : w.containers) {
    if (c.offset >= b->tail_at && c.offset < b->final_at) {
      tail.push_back(&c);
      payload.insert(payload.end(), c.payload.begin(), c.payload.end());
    }
  }
  // The first object: a version-0 type-115 object with a 32-byte header of
  // version 1 and its first form's prefix (8 + 24n at +46, n >= 1), the
  // first entry at +56 (format-notes §15).
  if (tail.empty() || payload.size() < 80 || read_le(payload, 0, 4) != 0x4A424F4Cu ||
      read_le(payload, 4, 2) != 32 || read_le(payload, 6, 2) != 1 || read_le(payload, 12, 4) != 115 ||
      read_le(payload, 22, 2) != 0 || read_le(payload, 8, 4) < 80 || read_le(payload, 46, 2) < 32) {
    return std::nullopt;
  }
  put_field(payload, 56, timestamp, 8);
  put_field(payload, 64, container, 8);
  put_field(payload, 72, offset, 4);
  blf_builder region;
  std::size_t at = 0;
  for (const walked_container* c : tail) {
    container_options o;
    o.level = c->method == 0 ? 0 : 6;
    region.container(std::span<const std::byte>(payload).subspan(at, c->payload.size()), o);
    at += c->payload.size();
  }
  const auto made = region.bytes();
  std::vector<std::byte> out(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(b->tail_at));
  out.insert(out.end(), made.begin() + 144, made.end());
  out.insert(out.end(), file.begin() + static_cast<std::ptrdiff_t>(b->final_at), file.end());
  put_field(out, 0x50, made.size() - 144, 4);
  put_field(out, 0x10, out.size(), 8);
  return out;
}

std::optional<region_counts> count_regions(const std::vector<std::byte>& file) {
  const auto b = bounds_of(file);
  const walked_file w = walk_file(file);
  if (!b || !w.clean || b->tail_at == 0) {
    return std::nullopt;
  }
  region_counts r;
  std::vector<std::byte> tail;
  std::vector<std::byte> fin;
  for (const walked_container& c : w.containers) {
    if (c.offset >= b->tail_at && c.offset < b->final_at) {
      ++r.tail_containers;
      tail.insert(tail.end(), c.payload.begin(), c.payload.end());
    } else if (c.offset >= b->final_at) {
      ++r.final_containers;
      fin.insert(fin.end(), c.payload.begin(), c.payload.end());
    }
  }
  const auto t = objects_in(tail);
  const auto f = objects_in(fin);
  if (!t || !f) {
    return std::nullopt;
  }
  r.tail_objects = *t;
  r.final_objects = *f;
  return r;
}

}  // namespace blfx::test::oracle
