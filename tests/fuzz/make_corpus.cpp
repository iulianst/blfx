// make_corpus <dir>: writes the fuzz targets' seed corpus into
// <dir>/<target>/, at build time. The seeds are synthetic, made here: one
// object of every type the type table knows (type 10, a log container,
// aside), its variable parts given small non-zero lengths, and for every
// type whose C structure holds pointers two more, one with every part
// empty and one with every other part empty; each written as its bytes
// and, for every type with a typed struct, again through that struct's
// encoder, by blfx's own writer: files at every compression level (0 to
// 9), with 4-byte wide text and the compact CAN FD 64 form, with a
// container per object, and one file per object. blfx writes a closing
// tail with its own seek index and the comment attributes set on the
// writer (docs/format-notes.md §8, §15): two files carry attributes set
// through the writer, at 2- and 4-byte width (a name set twice, an empty
// name and value, a name above U+FFFF), each read back here as set. The
// files that carry chosen index entries or hand-made attributes are a
// tail-less writer's file (version field 4010599) with a tail
// region and a final region of type-65 attribute objects appended here
// byte by byte (one container each, or several, stored or compressed), as
// §15 describes them (2- and 4-byte text, an empty
// name and an empty value, a name held twice, invalid units, malformed
// attributes, no attributes, the final container missing), some with a
// version-0 seek index ahead of the tail's version-1 object (entries naming
// the file's containers, in order and out of order, one naming an offset
// past the file, and one index object cut short); each is opened again here
// and must read as the tail it was built to be: its status, its objects,
// whether an index was decoded, each attribute's width, raw units and
// converted name and value (or a malformed one's raw bytes), and for the
// valid index that every entry validates on a seek. The write targets
// (fuzz_writer, fuzz_cabi_write) get scripts in their input layout
// (fuzz_support.hpp) that write those objects, all in one script at several
// options, with the other write calls between them, one script per
// object, and scripts of objects of types no row knows. No real log and no
// file written by another library is used.
#include "format/seek_index.hpp"
#include "format/zlib_codec.hpp"
#include "types/type_table.hpp"
#if BLFX_FUZZ_C_ABI
#include "cabi/memory_form.hpp"
#endif

#include "fuzz_support.hpp"

#include <blfx/file_info.hpp>
#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>
#include <blfx/visit.hpp>
#include <blfx/writer.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using bytes = std::vector<std::byte>;

void put(bytes& b, std::size_t at, std::uint64_t v, std::size_t width) {
  for (std::size_t i = 0; i < width; ++i) {
    b[at + i] = static_cast<std::byte>((v >> (8 * i)) & 0xFFu);
  }
}

// Which variable parts an object built here leaves empty.
enum class empty_parts { none, all, every_other };

// One object of the type `row` describes: its header (signature, header
// size and version, size, type; flags 2, nanoseconds, and `time`), its
// fixed part zero, and for a variable-length type, parts of 3, 5 and 7
// units after it (wide text: 2-byte units), those `empty` names empty.
bytes object_of(const blfx::detail::type_row& row, std::uint64_t time, empty_parts empty) {
  const std::uint16_t version = row.header_size == 0 ? 1 : row.header_version;
  const std::uint16_t header_size = row.header_size == 0 ? 32 : row.header_size;
  std::size_t osz = std::max<std::size_t>({row.disk_fixed_size, header_size, 32});
  bytes tail;
#if BLFX_FUZZ_C_ABI
  const auto* layout = blfx::detail::cabi::find_memory_layout(row.number);
  std::vector<std::uint32_t> lengths;
  if (layout != nullptr) {
    for (std::size_t j = 0; j < layout->parts.size(); ++j) {
      const bool none = empty == empty_parts::all || (empty == empty_parts::every_other && j % 2 == 0);
      const std::uint32_t units = none ? 0 : static_cast<std::uint32_t>(3 + 2 * j);
      lengths.push_back(units);
      for (std::uint32_t u = 0; u < units; ++u) {
        tail.push_back(static_cast<std::byte>('A' + u));
        if (layout->wide_text) {
          tail.push_back(std::byte{0});
        }
      }
    }
  }
#else
  (void)empty;
#endif
  if (row.kind == blfx::detail::layout_kind::can_fd64) {
    for (int i = 0; i < 8; ++i) {
      tail.push_back(static_cast<std::byte>(0x10 + i));
    }
  }
  bytes o(osz, std::byte{0});
  o.insert(o.end(), tail.begin(), tail.end());
  put(o, 0, 0x4A424F4Cu, 4);
  put(o, 4, header_size, 2);
  put(o, 6, version, 2);
  put(o, 8, o.size(), 4);
  put(o, 12, row.number, 4);
  put(o, 16, 2, 4);  // flags: nanoseconds
  put(o, 24, time, 8);
#if BLFX_FUZZ_C_ABI
  if (layout != nullptr) {
    for (std::size_t j = 0; j < lengths.size(); ++j) {
      const blfx::detail::member_row& r = layout->members[layout->length_rows[j]];
      put(o, r.disk_offset, lengths[j], r.size);
    }
  }
#endif
  if (row.kind == blfx::detail::layout_kind::can_fd64) {
    put(o, 34, 8, 1);  // valid data bytes
  }
  return o;
}

// Every object, with its name: "type<N>", and for a type whose structure
// holds pointers also "type<N>_empty" and "type<N>_every_other".
std::vector<std::pair<std::string, bytes>> all_objects() {
  std::vector<std::pair<std::string, bytes>> out;
  std::uint64_t time = 1000000;
  for (const blfx::detail::type_row& row : blfx::detail::type_rows()) {
    if (row.number == 10) {
      continue;  // a log container inside the stream: the writer refuses it
    }
    const std::string name = "type" + std::to_string(row.number);
    out.emplace_back(name, object_of(row, time, empty_parts::none));
    time += 1000000;
#if BLFX_FUZZ_C_ABI
    if (blfx::detail::cabi::find_memory_layout(row.number) != nullptr) {
      out.emplace_back(name + "_empty", object_of(row, time, empty_parts::all));
      time += 1000000;
      out.emplace_back(name + "_every_other", object_of(row, time, empty_parts::every_other));
      time += 1000000;
    }
#endif
  }
  return out;
}

// The typed struct's encoding of `object` with `options`, when it has one.
bool typed_encoding(const bytes& object, const blfx::encode_options& options, bytes& out) {
  auto view = blfx::object_view::from_bytes(object);
  if (!view) {
    return false;
  }
  bool made = false;
  blfx::visit(view.value(), [&](const auto& v) {
    using V = std::remove_cvref_t<decltype(v)>;
    if constexpr (!std::is_same_v<V, blfx::object_view>) {
      auto size = v.encoded_size(options);
      if (size) {
        out.assign(static_cast<std::size_t>(size.value()), std::byte{0});
        made = v.encode_to(out, options).has_value();
      }
    }
  });
  return made;
}

[[noreturn]] void fail(const std::string& what) {
  std::fprintf(stderr, "make_corpus: %s\n", what.c_str());
  std::exit(1);
}

void save(const fs::path& path, const bytes& b) {
  std::ofstream f(path, std::ios::binary);
  f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
  if (!f) {
    fail("cannot write " + path.string());
  }
}

bytes load(const fs::path& path) {
  std::ifstream f(path, std::ios::binary);
  std::vector<char> c((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  bytes b(c.size());
  std::memcpy(b.data(), c.data(), c.size());
  return b;
}

// Writes `objects` to a file with blfx's writer: each object's bytes, then
// (with `typed`) its typed struct's encoding; with `flush_each`, every
// object in its own container.
bytes write_file(const fs::path& path, const std::vector<bytes>& objects, const blfx::writer_options& options,
                 bool typed, bool flush_each) {
  auto made = blfx::writer::create(path, options);
  if (!made) {
    fail("writer::create: " + made.error().message);
  }
  blfx::writer w = std::move(made).value();
  blfx::encode_options eo;
  eo.wide_char_width = options.wide_char_width;
  eo.can_fd_form = options.can_fd_form;
  for (const bytes& o : objects) {
    auto view = blfx::object_view::from_bytes(o);
    if (!view || !w.write(view.value())) {
      fail("write of a type-" + std::to_string(view ? view.value().type() : 0) + " object");
    }
    bytes enc;
    if (typed && typed_encoding(o, eo, enc)) {
      auto v2 = blfx::object_view::from_bytes(enc);
      if (!v2 || !w.write(v2.value())) {
        fail("write of a typed encoding");
      }
    }
    if (flush_each && !w.flush(blfx::flush_mode::container)) {
      fail("flush");
    }
  }
  if (!w.close()) {
    fail("close");
  }
  return load(path);
}

// fuzz_decode's seed for `object` (fuzz_support.hpp's layout).
bytes decode_seed(const bytes& object, std::uint8_t option_bits) {
  bytes s(blfx::fuzz::decode_prefix);
  for (int i = 0; i < 4; ++i) {
    s[static_cast<std::size_t>(i)] = object[12 + static_cast<std::size_t>(i)];  // type
  }
  s[4] = object[6];
  s[5] = object[7];  // header version
  s[6] = object[4];
  s[7] = object[5];  // header size
  s[8] = static_cast<std::byte>(option_bits);
  s.insert(s.end(), object.begin() + 16, object.end());
  return s;
}

// fuzz_cabi's seed: the script, then the file.
bytes cabi_seed(const std::vector<std::uint8_t>& script, const bytes& file) {
  bytes s;
  s.push_back(static_cast<std::byte>(script.size()));
  for (const std::uint8_t b : script) {
    s.push_back(static_cast<std::byte>(b));
  }
  s.insert(s.end(), file.begin(), file.end());
  return s;
}

constexpr std::uint8_t op(unsigned code, unsigned arg) { return static_cast<std::uint8_t>(code | (arg << 3)); }

// The write targets' seed (fuzz_support.hpp's write layout): the options
// byte, then each object under the control byte `objects_op`; with
// `extras`, after every eighth object a container flush, a compression
// level, the application, the start with its nanoseconds and time zone, a
// comment attribute and a metadata document of three chunks, then at the
// end the plain start, a file flush and a second attribute of the same
// name.
bytes write_seed(std::uint8_t options, const std::vector<bytes>& objects, std::uint8_t objects_op, bool extras) {
  namespace wi = blfx::fuzz::write_input;
  bytes s;
  const auto byte = [&](unsigned v) { s.push_back(static_cast<std::byte>(v & 0xFFu)); };
  const auto number = [&](std::uint64_t v, int width) {
    for (int i = 0; i < width; ++i) {
      byte(static_cast<unsigned>(v >> (8 * i)));
    }
  };
  const auto start = [&]() {
    for (const unsigned f : {2026u, 12u, 4u, 10u, 13u, 14u, 15u, 16u}) {
      number(f, 2);
    }
  };
  const auto attribute = [&](std::u16string_view name, std::u16string_view value) {
    byte(op(wi::op_attribute, 0));
    byte(static_cast<unsigned>(name.size() | (value.size() << 4)));
    for (const char16_t u : name) {
      number(u, 2);
    }
    for (const char16_t u : value) {
      number(u, 2);
    }
  };
  byte(options);
  std::size_t n = 0;
  for (const bytes& o : objects) {
    byte(objects_op);
    s.insert(s.end(), o.begin(), o.end());
    if (extras && ++n % 8 == 0) {
      byte(op(wi::op_flush, 1));
      byte(op(wi::op_level, static_cast<unsigned>(n % 10)));
      byte(op(wi::op_header, 0));
      number(0x01020304u + n, 4);
      byte(op(wi::op_header, 2));
      start();
      number(123456 + n, 4);
      byte(static_cast<unsigned>(n % 4));
      number(120, 2);
      attribute(u"key" + std::u16string(1, static_cast<char16_t>(u'a' + n % 26)), u"value");
      byte(op(wi::op_metadata, 0));
      number(5000, 2);
      byte(static_cast<unsigned>(n % 256));
      for (std::size_t i = 0; i < 5000; ++i) {
        byte(static_cast<unsigned>('a' + (i + n) % 26));
      }
    }
  }
  if (extras) {
    byte(op(wi::op_header, 1));
    start();
    byte(op(wi::op_flush, 2));
    attribute(u"keya", u"last");
  }
  return s;
}

// Scripts (fuzz_cabi.cpp's calls): peek and timestamp, read at the
// structure's size plus 64, free, the comment attributes; peek, a 16-byte
// read, peek, skip; a mix with seeks, the object's own size, a copy freed,
// the statistics and the attributes; and reads at sizes that cut a pointer
// slot (the structure's size less one, 20 and 28 bytes), each freed, the
// last as a copy.
std::vector<std::vector<std::uint8_t>> scripts() {
  std::vector<std::uint8_t> a, b, c, d, e, f;
  for (int i = 0; i < 50; ++i) {
    a.insert(a.end(), {op(0, 0), op(1, 0), op(2, 27), op(4, 0), op(7, 16)});
  }
  for (int i = 0; i < 60; ++i) {
    b.insert(b.end(), {op(0, 0), op(2, 4), op(0, 0), op(3, 0)});
  }
  for (int i = 0; i < 20; ++i) {
    c.insert(c.end(), {op(0, 0), op(2, 25), op(4, 16), op(0, 0), op(6, 22), op(2, 22), op(0, 0), op(1, 0),
                       op(5, 4), op(7, 0), op(7, 16)});
  }
  for (int i = 0; i < 25; ++i) {
    d.insert(d.end(), {op(0, 0), op(2, 24), op(4, 0), op(0, 0), op(2, 5), op(4, 0), op(0, 0), op(2, 7),
                       op(4, 16), op(4, 0)});
  }
  // Metadata enumerations (op 7 with arg bit 8) between peeks and reads.
  for (int i = 0; i < 30; ++i) {
    e.insert(e.end(), {op(7, 15), op(0, 0), op(7, 8), op(2, 25), op(7, 9), op(3, 0), op(5, 4), op(7, 12)});
  }
  // Attributes set on the read handle (op 7 with arg bits 16 and 4) between
  // reads, skips and the attribute calls alone.
  for (int i = 0; i < 25; ++i) {
    f.insert(f.end(), {op(7, 20), op(0, 0), op(2, 25), op(7, 21), op(3, 0), op(7, 22), op(7, 23), op(7, 16)});
  }
  for (auto* s : {&a, &b, &c, &d, &e, &f}) {
    s->resize(std::min<std::size_t>(s->size(), 255));
  }
  return {a, b, c, d, e, f};
}

// ---------------------------------------------------------------------------
// Files with a closing tail and comment attributes (docs/format-notes.md §2,
// §4, §15), appended by hand to a file blfx's writer made.

// One comment attribute's text as it is built: units of `width` bytes.
struct attribute_text {
  std::vector<std::uint32_t> units;  // name NUL value NUL, or anything for a malformed one
  int width = 2;
  std::uint32_t claimed_extra = 0;   // added to the text length field (past the object: malformed)
  bool malformed = false;            // what the reader must make of it
  std::u32string name, value;        // a well-formed one's name and value converted, invalid units as U+FFFD
};

// `name` NUL `value` NUL in UTF-16 (width 2) or UTF-32 (width 4) units.
attribute_text text_of(std::u32string_view name, std::u32string_view value, int width) {
  attribute_text a;
  a.width = width;
  const auto add = [&a, width](std::u32string_view s) {
    for (const char32_t c : s) {
      if (width == 2 && c > 0xFFFF) {
        a.units.push_back(0xD800 + ((c - 0x10000) >> 10));
        a.units.push_back(0xDC00 + ((c - 0x10000) & 0x3FF));
      } else {
        a.units.push_back(c);
      }
    }
    a.units.push_back(0);
  };
  add(name);
  add(value);
  a.name = name;
  a.value = value;
  return a;
}

// The text's bytes: its units, `width` bytes each, little-endian.
bytes text_bytes(const attribute_text& a) {
  bytes text;
  for (const std::uint32_t u : a.units) {
    for (int i = 0; i < a.width; ++i) {
      text.push_back(static_cast<std::byte>((u >> (8 * i)) & 0xFFu));
    }
  }
  return text;
}

// A stored container (method 0) holding `payload`, then its pad: object
// size mod 4 bytes (§4).
bytes stored_container(const bytes& payload) {
  bytes c(32, std::byte{0});
  put(c, 0, 0x4A424F4Cu, 4);
  put(c, 4, 16, 2);
  put(c, 6, 1, 2);
  put(c, 8, 32 + payload.size(), 4);
  put(c, 12, 10, 4);
  put(c, 24, payload.size(), 4);
  c.insert(c.end(), payload.begin(), payload.end());
  c.resize(c.size() + (32 + payload.size()) % 4, std::byte{0});
  return c;
}

// A container holding `payload` at `level`: stored (0), else one zlib
// stream made by blfx's codec (method 2, its declared length the payload's
// size); then its pad, object size mod 4 bytes (§4).
bytes container_at(const bytes& payload, int level) {
  if (level == 0) {
    return stored_container(payload);
  }
  blfx::detail::deflater z;
  const auto bound = blfx::detail::deflater::bound(payload.size());
  if (!bound) {
    fail("container: payload too long");
  }
  bytes stream(static_cast<std::size_t>(*bound));
  const auto made = z.compress_into(payload, level, stream);
  if (!made) {
    fail("container: compression failed");
  }
  stream.resize(*made);
  bytes c(32, std::byte{0});
  put(c, 0, 0x4A424F4Cu, 4);
  put(c, 4, 16, 2);
  put(c, 6, 1, 2);
  put(c, 8, 32 + stream.size(), 4);
  put(c, 12, 10, 4);
  put(c, 16, 2, 2);
  put(c, 24, payload.size(), 4);
  c.insert(c.end(), stream.begin(), stream.end());
  c.resize(c.size() + (32 + stream.size()) % 4, std::byte{0});
  return c;
}

// A tail or final region (§15): `payload` cut into containers of
// pieces[0], pieces[1], ... bytes, the rest in one more (none when nothing
// is left; one empty container for an empty payload), each at `level`.
// `count` receives the number of containers.
bytes region_of(const bytes& payload, const std::vector<std::size_t>& pieces, int level, std::size_t& count) {
  bytes out;
  count = 0;
  std::size_t at = 0;
  const auto add = [&](std::size_t n) {
    const bytes part(payload.begin() + static_cast<std::ptrdiff_t>(at),
                     payload.begin() + static_cast<std::ptrdiff_t>(at + n));
    const bytes c = container_at(part, level);
    out.insert(out.end(), c.begin(), c.end());
    at += n;
    ++count;
  };
  for (const std::size_t n : pieces) {
    if (n > payload.size() - at) {
      fail("region: pieces longer than the payload");
    }
    add(n);
  }
  if (at < payload.size() || count == 0) {
    add(payload.size() - at);
  }
  return out;
}

// A type-115 object of object version 1 with a 28-byte body (§15), the
// flags and time stamp of the last data object.
bytes tail_object(std::uint64_t time) {
  bytes o(60, std::byte{0});
  put(o, 0, 0x4A424F4Cu, 4);
  put(o, 4, 32, 2);
  put(o, 6, 1, 2);
  put(o, 8, o.size(), 4);
  put(o, 12, 115, 4);
  put(o, 16, 2, 4);   // flags: nanoseconds
  put(o, 22, 1, 2);   // object version 1
  put(o, 24, time, 8);
  return o;
}

// One seek index entry (§15): a timestamp, the file offset of the container
// the object starts in, and the object's offset in that container's payload.
struct index_point {
  std::uint64_t time = 0;
  std::uint64_t container = 0;
  std::uint32_t offset = 0;
};

// A seek index object (§15): type 115, header size 32 and version 1, object
// version 0, flags 2; a 24-byte prefix whose bytes 14..15 hold 8 + 24n,
// 16..17 hold 8, 18..19 hold 24 and 20..23 the interval 1000; then the n
// entries of 24 bytes (the last 4 unspecified, zero here). With `cut`, that
// many bytes are taken off its end (the size field follows, the prefix
// still counting n).
bytes index_object(const std::vector<index_point>& entries, std::uint64_t time, std::size_t cut = 0) {
  const std::size_t n = entries.size();
  bytes o(56 + 24 * n, std::byte{0});
  put(o, 0, 0x4A424F4Cu, 4);
  put(o, 4, 32, 2);
  put(o, 6, 1, 2);
  put(o, 12, 115, 4);
  put(o, 16, 2, 4);  // flags: nanoseconds
  put(o, 24, time, 8);
  put(o, 32 + 14, 8 + 24 * n, 2);
  put(o, 32 + 16, 8, 2);
  put(o, 32 + 18, 24, 2);
  put(o, 32 + 20, 1000, 4);
  for (std::size_t i = 0; i < n; ++i) {
    put(o, 56 + 24 * i, entries[i].time, 8);
    put(o, 56 + 24 * i + 8, entries[i].container, 8);
    put(o, 56 + 24 * i + 16, entries[i].offset, 4);
  }
  o.resize(o.size() - cut);
  put(o, 8, o.size(), 4);
  return o;
}

// A later seek index object (§15): as index_object() but with a 16-byte
// prefix whose bytes 14..15 hold 24n; its entries continue the list.
bytes index_later_object(const std::vector<index_point>& entries, std::uint64_t time) {
  const std::size_t n = entries.size();
  bytes o(48 + 24 * n, std::byte{0});
  put(o, 0, 0x4A424F4Cu, 4);
  put(o, 4, 32, 2);
  put(o, 6, 1, 2);
  put(o, 8, o.size(), 4);
  put(o, 12, 115, 4);
  put(o, 16, 2, 4);  // flags: nanoseconds
  put(o, 24, time, 8);
  put(o, 32 + 14, 24 * n, 2);
  for (std::size_t i = 0; i < n; ++i) {
    put(o, 48 + 24 * i, entries[i].time, 8);
    put(o, 48 + 24 * i + 8, entries[i].container, 8);
    put(o, 48 + 24 * i + 16, entries[i].offset, 4);
  }
  return o;
}

std::uint64_t load_at(const bytes& b, std::size_t at, std::size_t width) {
  std::uint64_t v = 0;
  for (std::size_t i = 0; i < width; ++i) {
    v |= static_cast<std::uint64_t>(b.at(at + i)) << (8 * i);
  }
  return v;
}

// The entry naming each object of `file`, a file of blfx's writer at level 0
// with a container per object: each container is stored (its payload, one
// object, from +32), so the entry is the container's offset, payload offset
// 0, and the object's raw timestamp (+24; flags 2, so also its seek key).
std::vector<index_point> entries_of(const bytes& file) {
  std::vector<index_point> out;
  std::size_t at = 144;  // the file header's length
  while (at < file.size()) {
    if (at + 64 > file.size() || load_at(file, at, 4) != 0x4A424F4Cu || load_at(file, at + 12, 4) != 10 ||
        load_at(file, at + 32, 4) != 0x4A424F4Cu) {
      fail("the index base file is not one stored container per object");
    }
    const std::uint64_t osz = load_at(file, at + 8, 4);
    if (osz < 64) {
      fail("the index base file holds a container of " + std::to_string(osz) + " bytes");
    }
    out.push_back({load_at(file, at + 32 + 24, 8), at, 0});
    at += static_cast<std::size_t>(osz + osz % 4);
  }
  return out;
}

// A type-65 attribute object (§15): flags, time stamp, source and reserved
// zero, the text length at +40, four unspecified bytes at +44, the text
// from +48; then its inner pad, osz mod 4 bytes (§7).
bytes attribute_object(const attribute_text& a) {
  const bytes text = text_bytes(a);
  bytes o(48, std::byte{0});
  put(o, 0, 0x4A424F4Cu, 4);
  put(o, 4, 32, 2);
  put(o, 6, 1, 2);
  put(o, 8, 48 + text.size(), 4);
  put(o, 12, 65, 4);
  put(o, 40, text.size() + a.claimed_extra, 4);
  put(o, 44, 0x5A5A5A5Au, 4);  // not specified
  o.insert(o.end(), text.begin(), text.end());
  o.resize(o.size() + o.size() % 4, std::byte{0});
  return o;
}

enum class final_form { complete, missing };

// `file` (a closed file of blfx's writer with a version field below
// 4010600, so written with no tail: 0x48..0x57 zero) with a
// tail region (the `index` objects, then one type-115 object of object
// version 1; type 115 has no inner pad) and a final region holding
// `attributes` appended, the header's version field, file length,
// uncompressed size and 0x48, 0x50 and 0x54 set as §2 and §15 have them.
// Each region is one stored container, or cut into containers as
// `tail_pieces` and `final_pieces` say (region_of()), each at `level`.
// With final_form::missing the final region is cut off, 0x54 still naming
// it.
bytes with_tail(bytes file, const std::vector<attribute_text>& attributes, final_form form,
                const std::vector<bytes>& index = {}, const std::vector<std::size_t>& tail_pieces = {},
                const std::vector<std::size_t>& final_pieces = {}, int level = 0) {
  bytes final_payload;
  for (const attribute_text& a : attributes) {
    const bytes o = attribute_object(a);
    final_payload.insert(final_payload.end(), o.begin(), o.end());
  }
  bytes tail_payload;
  for (const bytes& o : index) {
    tail_payload.insert(tail_payload.end(), o.begin(), o.end());
  }
  const bytes last = tail_object(1000000);
  tail_payload.insert(tail_payload.end(), last.begin(), last.end());
  std::size_t tail_count = 0;
  std::size_t final_count = 0;
  const bytes tail = region_of(tail_payload, tail_pieces, level, tail_count);
  const bytes final_c = region_of(final_payload, final_pieces, level, final_count);
  const std::uint64_t at = file.size();
  file.insert(file.end(), tail.begin(), tail.end());
  if (form == final_form::complete) {
    file.insert(file.end(), final_c.begin(), final_c.end());
  }
  put(file, 0x08, 5050600, 4);  // a version field from which the tail is used (>= 4010600)
  put(file, 0x10, file.size(), 8);
  put(file, 0x18,
      load_at(file, 0x18, 8) + 32 * (tail_count + final_count) + tail_payload.size() + final_payload.size(), 8);
  put(file, 0x48, at, 8);
  put(file, 0x50, tail.size(), 4);
  put(file, 0x54, final_c.size(), 4);
  return file;
}

// The raw bytes of a well-formed attribute's name (`value` false) or value:
// its units before the first zero unit, or between it and the last unit.
bytes raw_part(const attribute_text& a, bool value) {
  const auto first_zero = static_cast<std::size_t>(
      std::find(a.units.begin(), a.units.end(), std::uint32_t{0}) - a.units.begin());
  attribute_text part = a;
  if (value) {
    part.units.assign(a.units.begin() + static_cast<std::ptrdiff_t>(first_zero + 1), a.units.end() - 1);
  } else {
    part.units.assign(a.units.begin(), a.units.begin() + static_cast<std::ptrdiff_t>(first_zero));
  }
  return text_bytes(part);
}

// The order in which the reader lists `attributes` (§15, blfx/reader.hpp),
// as indices into them: the well-formed ones by their names' UTF-16 code
// units (a 4-byte unit above 0xFFFF as its surrogate pair), one per name,
// the later in the list kept; then the malformed ones in list order. Every
// well-formed text built here has a UTF-16 form.
std::vector<std::size_t> listed_order(const std::vector<attribute_text>& attributes) {
  std::map<std::u16string, std::size_t> by_name;
  std::vector<std::size_t> malformed;
  for (std::size_t i = 0; i < attributes.size(); ++i) {
    const attribute_text& a = attributes[i];
    if (a.malformed) {
      malformed.push_back(i);
      continue;
    }
    std::u16string key;
    for (const std::uint32_t u : a.units) {
      if (u == 0) {
        break;  // the name ends at its terminator
      }
      if (a.width == 4 && u > 0xFFFF) {
        key.push_back(static_cast<char16_t>(0xD800 + ((u - 0x10000) >> 10)));
        key.push_back(static_cast<char16_t>(0xDC00 + ((u - 0x10000) & 0x3FF)));
      } else {
        key.push_back(static_cast<char16_t>(u));
      }
    }
    by_name[key] = i;
  }
  std::vector<std::size_t> out;
  for (const auto& [key, i] : by_name) {
    out.push_back(i);
  }
  out.insert(out.end(), malformed.begin(), malformed.end());
  return out;
}

// Opens `file` and fails unless its tail is what it was built to be: its
// status, the tail container's objects (the `index_objects` and the version-1
// one), whether a seek index was decoded, and each attribute as the reader
// must keep it (§15, blfx/reader.hpp), in listed_order(): a well-formed
// one's width, raw name and value units and their conversions (each
// invalid unit one U+FFFD); a malformed one with width 0, its raw text
// bytes as its name, no value and empty conversions.
void verify_tail(const std::string& name, const bytes& file, const std::vector<attribute_text>& attributes,
                 final_form form, std::size_t index_objects = 0, bool index_decoded = false) {
  auto opened = blfx::reader::open(blfx::make_memory_source(file));
  if (!opened) {
    fail(name + ": open: " + opened.error().message);
  }
  blfx::reader& r = opened.value();
  const blfx::tail_status want =
      form == final_form::complete ? blfx::tail_status::valid : blfx::tail_status::final_container_missing;
  if (r.info().tail != want) {
    fail(name + ": tail status " + std::to_string(static_cast<int>(r.info().tail)));
  }
  const auto kept = r.tail().comment_attributes();
  const std::vector<std::size_t> order = listed_order(attributes);
  const std::size_t count = form == final_form::complete ? order.size() : 0;
  if (kept.size() != count || r.tail().objects().size() != 1 + index_objects) {
    fail(name + ": " + std::to_string(kept.size()) + " attributes, " + std::to_string(r.tail().objects().size()) +
         " tail objects");
  }
  if (r.tail().index_decoded() != index_decoded) {
    fail(name + ": seek index decoded " + std::to_string(r.tail().index_decoded()));
  }
  for (std::size_t i = 0; i < kept.size(); ++i) {
    const attribute_text& a = attributes[order[i]];
    const blfx::comment_attribute& k = kept[i];
    const bool as_built =
        a.malformed ? k.malformed && k.width == 0 && k.name == text_bytes(a) && k.value.empty() &&
                          k.name_utf32().empty() && k.value_utf32().empty()
                    : !k.malformed && k.width == a.width && k.name == raw_part(a, false) &&
                          k.value == raw_part(a, true) && k.name_utf32() == a.name && k.value_utf32() == a.value;
    if (!as_built) {
      fail(name + ": attribute " + std::to_string(i) + " not read as built");
    }
  }
}

// Fails unless the seek index of `file` (verify_tail()'s valid-index file)
// serves every entry: a seek just after entry i's time picks it, validates
// it and keeps the index in use (format-notes §16).
void verify_index(const std::string& name, const bytes& file, std::size_t entries) {
  auto opened = blfx::reader::open(blfx::make_memory_source(file));
  if (!opened) {
    fail(name + ": open: " + opened.error().message);
  }
  blfx::detail::seek_index index;
  index.decode(opened.value().tail().objects());
  if (!index.decoded() || index.size() != entries) {
    fail(name + ": " + std::to_string(index.size()) + " index entries");
  }
  auto source = blfx::make_memory_source(file);
  const blfx::reader_options options;
  const blfx::detail::index_place place{source.get(), 144, load_at(file, 0x48, 8), &options, nullptr};
  for (std::size_t i = 0; i < entries; ++i) {
    auto started = index.start(index.entry(i).timestamp + 1, place);
    if (!started || !started.value() || !index.validated(i) || !index.usable()) {
      fail(name + ": index entry " + std::to_string(i) + " not used");
    }
  }
}

// The attribute files: name, attributes, form.
struct attribute_file {
  std::string name;
  std::vector<attribute_text> attributes;
  final_form form = final_form::complete;
};

std::vector<attribute_file> attribute_files() {
  std::vector<attribute_file> out;
  for (const int width : {2, 4}) {
    // Two short pairs, an empty value, an empty name, both empty (the empty
    // name held twice), a name held twice (the later is listed), and a name
    // with characters above 0xFFFF.
    out.push_back({"attributes_w" + std::to_string(width),
                   {text_of(U"ab", U"cd", width), text_of(U"Name", U"", width), text_of(U"", U"value", width),
                    text_of(U"", U"", width), text_of(U"ab", U"second", width),
                    text_of(U"wide é€\U0001F600", U"v\U0010FFFF", width)},
                   final_form::complete});
  }
  // 2-byte text with an unpaired surrogate in two names that convert to
  // the same name (each invalid unit one U+FFFD), and one at the end of a
  // value.
  {
    attribute_text a;
    a.width = 2;
    a.units = {'x', 0xD800, 'y', 0, 'f', 'i', 'r', 's', 't', 0};
    a.name = U"x�y";
    a.value = U"first";
    attribute_text b;
    b.width = 2;
    b.units = {'x', 0xDC00, 'y', 0, 's', 'e', 'c', 0};
    b.name = U"x�y";
    b.value = U"sec";
    attribute_text c;
    c.width = 2;
    c.units = {'z', 0, 'v', 0xDBFF, 0};
    c.name = U"z";
    c.value = U"v�";
    out.push_back({"attributes_invalid_units", {a, b, c}, final_form::complete});
  }
  // Malformed attributes between good ones: a text length past the
  // object, three terminators, no terminator at the end.
  {
    attribute_text past = text_of(U"ab", U"cd", 2);
    past.claimed_extra = 2;
    past.malformed = true;
    attribute_text three;
    three.width = 2;
    three.units = {'a', 0, 'b', 0, 'c', 0};
    three.malformed = true;
    attribute_text open;
    open.width = 2;
    open.units = {'a', 0, 'b'};
    open.malformed = true;
    out.push_back({"attributes_malformed",
                   {text_of(U"good", U"1", 2), past, three, open, text_of(U"also", U"2", 2)},
                   final_form::complete});
  }
  out.push_back({"attributes_none", {}, final_form::complete});
  out.push_back({"attributes_final_missing", {text_of(U"ab", U"cd", 2)}, final_form::missing});
  return out;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    fail("usage: make_corpus <dir>");
  }
  const fs::path root = argv[1];
  const fs::path reader_dir = root / "fuzz_reader";
  const fs::path decode_dir = root / "fuzz_decode";
  const fs::path cabi_dir = root / "fuzz_cabi";
  const fs::path zlib_dir = root / "fuzz_zlib_container";
  const fs::path writer_dir = root / "fuzz_writer";
  const fs::path cabi_write_dir = root / "fuzz_cabi_write";
  const fs::path work = root / "work";
  for (const auto& d : {reader_dir, decode_dir, cabi_dir, zlib_dir, writer_dir, work}) {
    fs::create_directories(d);
  }
#if BLFX_FUZZ_C_ABI
  fs::create_directories(cabi_write_dir);
#endif

  const std::vector<std::pair<std::string, bytes>> named = all_objects();
  std::vector<bytes> objects;
  for (const auto& [name, o] : named) {
    objects.push_back(o);
  }
  const auto script_list = scripts();

  // fuzz_decode: every object as it is and as its typed struct encodes it,
  // with both option sets.
  std::size_t n = 0;
  for (const bytes& o : objects) {
    for (const std::uint8_t bits : {std::uint8_t{0}, std::uint8_t{3}}) {
      save(decode_dir / ("obj" + std::to_string(n++)), decode_seed(o, bits));
      bytes enc;
      if (typed_encoding(o, blfx::fuzz::decode_options(bits), enc)) {
        save(decode_dir / ("obj" + std::to_string(n++)), decode_seed(enc, bits));
      }
    }
  }

#if BLFX_FUZZ_C_ABI
  // fuzz_decode: a type-118 object whose first text starts with an unpaired
  // surrogate, decoded with 4-byte width asked for: the conversion refuses
  // it and the round trip is made at its own width (fuzz_support.hpp).
  for (const auto& [object_name, o] : named) {
    if (object_name == "type118") {
      bytes bad = o;
      put(bad, 60, 0xD800, 2);  // the first unit of the first text (format-notes §12.1)
      save(decode_dir / "type118_unpaired_surrogate", decode_seed(bad, 1));
    }
  }
#endif

  // The write targets: every object in one script, at several levels,
  // with the other calls between them (fuzz_writer also with 4-byte wide
  // text, the compact CAN FD 64 form, and a version field without a
  // closing tail; fuzz_cabi_write also with a null part pointer); one
  // script per object; and scripts of objects of unknown types.
  {
    namespace wi = blfx::fuzz::write_input;
    for (const std::uint8_t options : std::array<std::uint8_t, 7>{0x00, 0x06, 0x09, 0x16, 0x26, 0x31, 0x46}) {
      save(writer_dir / ("all_typed_" + std::to_string(options)),
           write_seed(options, objects, op(wi::op_typed, 0), true));
      save(writer_dir / ("all_bytes_" + std::to_string(options)),
           write_seed(options, objects, op(wi::op_object_then_flush, 0), options == 0x46));
    }
    for (const auto& [object_name, o] : named) {
      save(writer_dir / (object_name + "_typed"), write_seed(0x06, {o}, op(wi::op_typed, 0), false));
      save(writer_dir / (object_name + "_bytes"), write_seed(0x10, {o}, op(wi::op_object, 0), false));
    }
    // Objects of types no row knows (written as their bytes, as every
    // type without a C structure is), one per script and three in one.
    std::vector<bytes> unknown;
    for (const std::uint32_t type : std::array<std::uint32_t, 4>{0, 9999, 0x10000, 0xFFFFFFFFu}) {
      if (blfx::detail::find_type(type) != nullptr) {
        fail("type " + std::to_string(type) + " is known");
      }
      bytes u(48, std::byte{0});
      put(u, 0, 0x4A424F4Cu, 4);
      put(u, 4, 32, 2);
      put(u, 6, 1, 2);
      put(u, 8, u.size(), 4);
      put(u, 12, type, 4);
      put(u, 16, 2, 4);  // flags: nanoseconds
      put(u, 24, 5000000 + type % 1000, 8);
      put(u, 32, 0x0102030405060708u, 8);
      unknown.push_back(u);
      const std::string name = "unknown_type" + std::to_string(type);
      save(writer_dir / name, write_seed(0x06, {u}, op(wi::op_object, 0), false));
#if BLFX_FUZZ_C_ABI
      save(cabi_write_dir / name, write_seed(0x06, {u}, op(wi::op_object, 0), false));
#endif
    }
    unknown.pop_back();
    save(writer_dir / "unknown_types", write_seed(0x01, unknown, op(wi::op_object_then_flush, 0), false));
#if BLFX_FUZZ_C_ABI
    save(cabi_write_dir / "unknown_types", write_seed(0x01, unknown, op(wi::op_object_then_flush, 0), false));
#endif
#if BLFX_FUZZ_C_ABI
    for (const std::uint8_t options : std::array<std::uint8_t, 3>{0x00, 0x06, 0x09}) {
      save(cabi_write_dir / ("all_" + std::to_string(options)),
           write_seed(options, objects, op(wi::op_object, 0), true));
      save(cabi_write_dir / ("all_flush_" + std::to_string(options)),
           write_seed(options, objects, op(wi::op_object_then_flush, 0), false));
    }
    save(cabi_write_dir / "all_null_part", write_seed(0x06, objects, op(wi::op_object, 1), false));
    for (const auto& [object_name, o] : named) {
      save(cabi_write_dir / object_name, write_seed(0x06, {o}, op(wi::op_object, 0), false));
    }
#endif
  }

  // Whole files: every level; 4-byte wide text with the compact CAN FD 64
  // form; a container per object; and the files with a closing tail and
  // comment attributes, each checked as built.
  std::vector<std::pair<std::string, bytes>> files;
  for (int level = 0; level <= 9; ++level) {
    blfx::writer_options wo;
    wo.compression_level = level;
    const std::string name = "all_level" + std::to_string(level);
    files.emplace_back(name, write_file(work / (name + ".tmp"), objects, wo, true, false));
  }
  {
    blfx::writer_options wo;
    wo.wide_char_width = 4;
    wo.can_fd_form = blfx::fd64_form::compact;
    files.emplace_back("all_w4_compact", write_file(work / "w4.tmp", objects, wo, true, false));
  }
  for (const int level : {0, 6}) {
    blfx::writer_options wo;
    wo.compression_level = level;
    const std::string name = "flushed_level" + std::to_string(level);
    files.emplace_back(name, write_file(work / (name + ".tmp"), objects, wo, false, true));
  }
  {
    // A few objects ahead of the tail: the first three of the list.
    const std::vector<bytes> few(objects.begin(), objects.begin() + std::min<std::ptrdiff_t>(3, std::ssize(objects)));
    for (const int level : {0, 6}) {
      blfx::writer_options wo;
      wo.compression_level = level;
      wo.version_field = 4010599;  // no tail of the writer's own: with_tail() appends one
      const bytes base = write_file(work / "tail_base.tmp", few, wo, false, false);
      for (const attribute_file& af : attribute_files()) {
        const std::string name = af.name + "_level" + std::to_string(level);
        const bytes file = with_tail(base, af.attributes, af.form);
        verify_tail(name, file, af.attributes, af.form);
        files.emplace_back(name, file);
      }
      // Regions of several containers, as the reference library writes
      // them above 131072 bytes (§15), at this level: the tail region (its
      // version-1 object, 60 bytes) in three containers, the first
      // attribute file's final region in six, objects crossing the cuts.
      {
        const std::vector<attribute_file> afs = attribute_files();
        const attribute_file& af = afs.front();
        const std::string name = "regions_level" + std::to_string(level);
        const bytes file = with_tail(base, af.attributes, af.form, {}, {20, 20}, {10, 30, 5, 40, 25}, level);
        verify_tail(name, file, af.attributes, af.form);
        files.emplace_back(name, file);
      }
    }
    // Seek index tails (§15) over the same objects, stored, a container per
    // object: an index naming every object; the same entries out of order;
    // one whose last entry (the one a seek past every time picks) names an
    // offset past the file; and one whose index object is cut 12 bytes
    // short, which is not an index of the layout (kept, not decoded).
    blfx::writer_options wo;
    wo.compression_level = 0;
    wo.version_field = 4010599;  // no tail of the writer's own: with_tail() appends one
    const bytes base = write_file(work / "index_base.tmp", few, wo, false, true);
    const std::vector<index_point> e = entries_of(base);
    if (e.size() != few.size() || e.size() < 2) {
      fail("index base: " + std::to_string(e.size()) + " containers");
    }
    const std::uint64_t last_time = e.back().time;
    std::vector<index_point> shuffled(e.rbegin(), e.rend());
    std::vector<index_point> past = e;
    past.back().container = std::uint64_t{base.size()} * 16;
    const std::vector<attribute_text> one{text_of(U"ab", U"cd", 2)};
    struct index_file {
      std::string name;
      bytes index;
      bool decoded;
    };
    for (const index_file& f : {index_file{"index_valid", index_object(e, last_time), true},
                                index_file{"index_out_of_order", index_object(shuffled, last_time), true},
                                index_file{"index_past_file", index_object(past, last_time), true},
                                index_file{"index_truncated", index_object(e, last_time, 12), false}}) {
      const bytes file = with_tail(base, one, final_form::complete, {f.index});
      verify_tail(f.name, file, one, final_form::complete, 1, f.decoded);
      if (f.name == "index_valid") {
        verify_index(f.name, file, e.size());
      }
      files.emplace_back(f.name, file);
    }
    // The same entries over two index objects: the first holding entry 0,
    // a later one (16-byte prefix) the rest; one list.
    {
      const std::vector<index_point> head(e.begin(), e.begin() + 1);
      const std::vector<index_point> rest(e.begin() + 1, e.end());
      const bytes file = with_tail(base, one, final_form::complete,
                                   {index_object(head, last_time), index_later_object(rest, last_time)});
      verify_tail("index_two_objects", file, one, final_form::complete, 2, true);
      verify_index("index_two_objects", file, e.size());
      files.emplace_back("index_two_objects", file);
    }
  }
  // Comment attributes set through the writer (docs/format-notes.md §15),
  // at 2- and 4-byte width, after three objects: each file must list them
  // as set, one per name (the later value), in name order.
  for (const int width : {2, 4}) {
    blfx::writer_options wo;
    wo.compression_level = 0;
    wo.wide_char_width = width;
    const std::string name = "attributes_written_w" + std::to_string(width);
    auto made = blfx::writer::create(work / (name + ".tmp"), wo);
    if (!made) {
      fail("writer::create: " + made.error().message);
    }
    blfx::writer w = std::move(made).value();
    for (std::size_t i = 0; i < 3 && i < objects.size(); ++i) {
      if (!w.write(blfx::object_view::from_bytes(objects[i]).value())) {
        fail(name + ": write of an object");
      }
    }
    const std::vector<std::pair<std::u16string, std::u16string>> sets = {
        {u"N1", u"V1"}, {u"Name2", u"Value-2"}, {u"\U0001F600x", u"s"}, {u"", u""}, {u"N1", u"again"}};
    for (const auto& [set_name, set_value] : sets) {
      if (!w.set_comment_attribute(set_name, set_value)) {
        fail(name + ": set_comment_attribute");
      }
    }
    if (!w.close()) {
      fail(name + ": close");
    }
    const bytes file = load(work / (name + ".tmp"));
    auto r = blfx::reader::open(blfx::make_memory_source(file));
    if (!r) {
      fail(name + ": not read back");
    }
    const std::vector<std::pair<std::u16string, std::u16string>> listed = {
        {u"", u""}, {u"N1", u"again"}, {u"Name2", u"Value-2"}, {u"\U0001F600x", u"s"}};
    const auto kept = r.value().tail().comment_attributes();
    if (kept.size() != listed.size()) {
      fail(name + ": " + std::to_string(kept.size()) + " attributes");
    }
    for (std::size_t i = 0; i < listed.size(); ++i) {
      if (kept[i].width != width || kept[i].name_utf16() != listed[i].first ||
          kept[i].value_utf16() != listed[i].second) {
        fail(name + ": attribute " + std::to_string(i) + " not read as set");
      }
    }
    files.emplace_back(name, file);
  }
  // Metadata documents (docs/format-notes.md §15): a tail listing a few
  // documents between objects; 125 documents (the list's split form); a
  // document crossing containers at level 6; and a file without a tail
  // whose data starts with type-65 objects of source 2 (the leading run).
  {
    const auto document = [](std::size_t n, std::uint32_t seed) {
      bytes d(n);
      for (std::size_t i = 0; i < n; ++i) {
        d[i] = static_cast<std::byte>('a' + (seed + i) % 26);
      }
      return d;
    };
    const auto with_documents = [&](const std::string& name, int level, std::uint32_t version,
                                    const std::vector<std::size_t>& sizes, bool objects_between) {
      blfx::writer_options wo;
      wo.compression_level = level;
      wo.version_field = version;
      auto made = blfx::writer::create(work / (name + ".tmp"), wo);
      if (!made) {
        fail("writer::create: " + made.error().message);
      }
      blfx::writer w = std::move(made).value();
      for (std::size_t i = 0; i < sizes.size(); ++i) {
        const bytes d = document(sizes[i], static_cast<std::uint32_t>(i));
        if (version >= 4010600) {
          if (!w.write_metadata(std::span<const std::byte>(d), static_cast<std::uint8_t>(i + 1))) {
            fail("write_metadata");
          }
        } else {
          // A chunk written as an object: type 65, source 2, +36 its
          // length and type 1, +40 its length.
          bytes chunk(48 + d.size(), std::byte{0});
          put(chunk, 0, 0x4A424F4C, 4);
          put(chunk, 4, 32, 2);
          put(chunk, 6, 1, 2);
          put(chunk, 8, chunk.size(), 4);
          put(chunk, 12, 65, 4);
          put(chunk, 32, 2, 4);
          put(chunk, 36, d.size() | (std::uint64_t{1} << 24), 4);
          put(chunk, 40, d.size(), 4);
          std::copy(d.begin(), d.end(), chunk.begin() + 48);
          auto view = blfx::object_view::from_bytes(chunk);
          if (!view || !w.write(view.value())) {
            fail("write of a type-65 object");
          }
        }
        if (objects_between && i < objects.size() && !w.write(blfx::object_view::from_bytes(objects[i]).value())) {
          fail("write of an object between documents");
        }
      }
      if (!w.close()) {
        fail("close");
      }
      files.emplace_back(name, load(work / (name + ".tmp")));
    };
    with_documents("metadata_tail", 0, 5050600, {23, 17, 300, 1}, true);
    with_documents("metadata_125", 0, 5050600, std::vector<std::size_t>(125, 9), false);
    with_documents("metadata_crossing", 6, 5050600, {5000, 140000, 40}, true);
    with_documents("metadata_leading_run", 0, 4010599, {12, 30, 7}, false);
  }
  for (const auto& [name, file] : files) {
    save(reader_dir / name, file);
    // fuzz_zlib_container: the containers after the 144-byte header, the
    // payload cap byte asking for 1 MiB.
    bytes region;
    region.push_back(std::byte{3});
    region.insert(region.end(), file.begin() + 144, file.end());
    save(zlib_dir / name, region);
    for (std::size_t i = 0; i < script_list.size(); ++i) {
      save(cabi_dir / (name + "_s" + std::to_string(i)), cabi_seed(script_list[i], file));
    }
  }
  // One file per object, stored and compressed, for the reader and the C
  // interface (each script).
  for (const auto& [object_name, o] : named) {
    const std::vector<bytes> one{o};
    for (const int level : {0, 6}) {
      blfx::writer_options wo;
      wo.compression_level = level;
      const std::string name = object_name + "_level" + std::to_string(level);
      const bytes file = write_file(work / (name + ".tmp"), one, wo, true, false);
      save(reader_dir / name, file);
      for (std::size_t i = 0; i < script_list.size(); ++i) {
        save(cabi_dir / (name + "_s" + std::to_string(i)), cabi_seed(script_list[i], file));
      }
    }
  }
  fs::remove_all(work);
  return 0;
}
