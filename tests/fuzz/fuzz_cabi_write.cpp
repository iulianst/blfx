// fuzz_cabi_write: the input (fuzz_support.hpp's write layout) is a script
// of C interface calls on a write handle over a memory sink, registered as
// BLCreateFile registers one over a file (docs/format-notes.md §18):
// BLWriteObject, BLFlushFileBuffers, BLSetWriteOptions, BLSetApplication,
// BLSetMeasurementStartTime and BLSetMeasurementStartTime2,
// BLSetCommentAttributeString and BLWriteMetadata. The options byte's low
// 4 bits are the first BLSetWriteOptions level (a level above 9 acts as 9).
//
// An object of a type whose C structure holds pointers (memory_form.hpp) is
// given in that structure: the input object is read as its disk form, each
// member that is not a pointer copied to its place, each variable part
// copied into an allocation of exactly its size (wide text of type 118
// widened from 2-byte units to wchar_t) and named by its pointer slot, its
// length cut to the bytes the object holds; with the record's argument bit
// 0 the first part that is not empty is named by a null pointer instead,
// which must be refused. Every other object is given as its bytes, in an
// allocation of exactly its size.
//
// At most 4096 attribute sets and 4096 documents are tried per input, so
// the closing tail never nears the 16 MiB at which they are refused.
//
// It asserts, with __builtin_trap() so that libFuzzer reports the input:
// - the setters and flushes return 1; an object of a type no row knows,
//   with the signature and clear of the time offset rule
//   (fuzz_support.hpp), is accepted; a null part pointer is refused; an
//   attribute is refused exactly for a surrogate unit, a document exactly
//   when empty;
// then, the handle closed and the file read back from memory, through the
// C++ reader and through a read handle:
// - BLCloseHandle returns 1 (a memory sink never fails);
// - the file opens, strictly, its closing tail claim is `valid`, and the
//   header's object count is the number of objects accepted (each metadata
//   document's chunks included);
// - a strict read returns exactly the accepted objects, in order, and ends
//   cleanly: one given as its bytes comes back byte for byte, a converted
//   one with its type, a metadata chunk as a type-65 object;
// - on a read handle each accepted object is announced (BLPeekObject) with
//   its type, then read back (BLReadObjectSecure): one given as its bytes,
//   at its own size, byte for byte; a converted one at its structure's
//   size, every member that is not a pointer or a length as given (but the
//   size field, and the members the conversion writes itself: +20 of a
//   version-3 type, +32 of types 120 to 123), every length as given, and
//   each part that is not empty the bytes given; its parts then freed
//   (BLFreeObject 1); a metadata chunk is skipped (BLSkipObject 1); then
//   no object is left;
// - the metadata documents and comment attributes read back are the ones
//   accepted (attributes one per name, the last value, in order of the
//   names' UTF-16 units, at 2-byte width); the documents not compared when
//   none was written and the first object is a type-65 object the caller
//   wrote, which a leading run reads as documents (metadata.hpp).
#include "cabi/handles.hpp"
#include "cabi/memory_form.hpp"
#include "types/type_table.hpp"

#include "fuzz_support.hpp"

#include <blfx/binlog_compat.h>
#include <blfx/file_info.hpp>
#include <blfx/io.hpp>
#include <blfx/metadata.hpp>
#include <blfx/reader.hpp>
#include <blfx/writer.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {

using blfx::fuzz::check;
using blfx::detail::cabi::handle_entry;
using blfx::detail::cabi::memory_layout;
namespace wi = blfx::fuzz::write_input;

// A sink writing into a memory_sink the caller keeps, so that the bytes
// outlive the writer the handle's close destroys.
class forwarding_sink final : public blfx::byte_sink {
public:
  explicit forwarding_sink(blfx::memory_sink& to) : to_(to) {}
  blfx::result<void> write(std::span<const std::byte> b) override { return to_.write(b); }
  blfx::result<void> write_at(std::uint64_t at, std::span<const std::byte> b) override { return to_.write_at(at, b); }
  blfx::result<void> flush() override { return to_.flush(); }
  blfx::result<void> truncate(std::uint64_t n) override { return to_.truncate(n); }
  std::uint64_t size() const noexcept override { return to_.size(); }

private:
  blfx::memory_sink& to_;
};

constexpr std::size_t metadata_chunk = 2048;
// The most attribute sets, and the most documents, one input tries: 4096
// attributes of at most 15 units a text, and 4096 entries of 16 bytes, cost
// the tail about 2 MiB at most.
constexpr std::size_t max_tail_calls = 4096;

std::uint64_t load_le(const unsigned char* p, std::size_t width) {
  std::uint64_t v = 0;
  std::memcpy(&v, p, width);  // little-endian host (the build refuses others)
  return v;
}

// An object given to BLWriteObject in its C structure: the structure and
// the parts its pointers name, each in an allocation of exactly its size.
struct converted {
  const memory_layout* layout = nullptr;
  std::unique_ptr<unsigned char[]> image;                       // layout->mem64_size bytes
  std::vector<std::unique_ptr<unsigned char[]>> parts;          // one per part
  std::vector<std::uint32_t> lengths;                           // per part, in its units
  std::vector<std::size_t> part_bytes;                          // per part, in memory
};

// One object the writer accepted, as the reads must return it.
struct expected_object {
  enum class kind { bytes, converted, metadata_chunk } how = kind::bytes;
  std::uint32_t type = 0;
  std::vector<std::byte> bytes;  // kind::bytes: the object's bytes
  converted given;               // kind::converted: the structure given
};

struct expected_document {
  std::vector<std::byte> data;
  std::uint8_t type = 0;
};

bool is_length_row(const memory_layout& layout, std::size_t index) {
  for (std::size_t j = 0; j < layout.parts.size(); ++j) {
    if (layout.length_rows[j] == index) {
      return true;
    }
  }
  return false;
}

// Whether byte `at` of a converted structure is one the conversion writes
// itself rather than copying it from the structure.
bool written_by_conversion(const memory_layout& layout, std::size_t at) {
  return (at >= 8 && at < 12) || (layout.static_size != 0 && at >= 20 && at < 22) ||
         (layout.struct_length_30 && at >= 32 && at < 34);
}

// The structure of `o` (its disk form) for `layout`; with `null_part`, the
// first part that is not empty named by a null pointer.
converted structure_of(const memory_layout& layout, const std::vector<std::byte>& o, bool null_part) {
  converted c;
  c.layout = &layout;
  c.image.reset(new unsigned char[layout.mem64_size]());
  const auto* disk = reinterpret_cast<const unsigned char*>(o.data());
  const std::size_t n = o.size();
  for (const blfx::detail::member_row& r : layout.members) {
    if (r.kind == blfx::detail::member_kind::pointer || r.disk_offset >= n) {
      continue;
    }
    // Not a pointer: at the same offset in the structure and on disk.
    const std::size_t count = std::min<std::size_t>(r.size, n - r.disk_offset);
    std::memcpy(c.image.get() + r.mem64_offset, disk + r.disk_offset, count);
  }
  std::size_t at = layout.start;
  bool nulled = false;
  for (std::size_t j = 0; j < layout.parts.size(); ++j) {
    const blfx::detail::member_row& len = layout.members[layout.length_rows[j]];
    const std::size_t disk_unit = layout.wide_text ? 2 : layout.parts[j].unit;
    const std::size_t memory_unit = layout.wide_text ? sizeof(wchar_t) : layout.parts[j].unit;
    const std::size_t room = at < n ? (n - at) / disk_unit : 0;
    const std::uint64_t stated = load_le(c.image.get() + len.mem64_offset, len.size);
    const auto units = static_cast<std::uint32_t>(std::min<std::uint64_t>(stated, room));
    std::memcpy(c.image.get() + len.mem64_offset, &units, len.size);  // fits: at most the member's value
    const std::size_t bytes = units * memory_unit;
    std::unique_ptr<unsigned char[]> part(new unsigned char[bytes == 0 ? 1 : bytes]);
    if (layout.wide_text) {
      for (std::size_t u = 0; u < units; ++u) {
        const auto unit = static_cast<wchar_t>(load_le(disk + at + 2 * u, 2));
        std::memcpy(part.get() + u * sizeof(wchar_t), &unit, sizeof unit);
      }
    } else if (bytes != 0) {
      std::memcpy(part.get(), disk + at, bytes);
    }
    at += units * disk_unit;
    const void* pointer = part.get();
    if (null_part && !nulled && units != 0) {
      pointer = nullptr;
      nulled = true;
    }
    std::memcpy(c.image.get() + layout.parts[j].pointer_mem64_offset, &pointer, sizeof pointer);
    c.parts.push_back(std::move(part));
    c.lengths.push_back(units);
    c.part_bytes.push_back(bytes);
  }
  return c;
}

class session {
public:
  session(BLHANDLE handle, std::uint8_t options_byte) : h_(handle) {
    check(BLSetWriteOptions(h_, options_byte & 0x0Fu, 0) == 1);
  }

  void run(wi::cursor& in) {
    while (in.left() != 0) {
      const std::uint8_t control = in.byte();
      const unsigned arg = control >> 3u;
      switch (control & 7u) {
        case wi::op_object:
        case wi::op_typed:
        case wi::op_object_then_flush: {
          const std::vector<std::byte> o = in.object();
          if (o.empty()) {
            return;
          }
          write_object(o, (arg & 1u) != 0);
          if ((control & 7u) == wi::op_object_then_flush) {
            check(BLFlushFileBuffers(h_, BL_FLUSH_STREAM) == 1);
          }
          break;
        }
        case wi::op_flush:
          check(BLFlushFileBuffers(h_, arg) == 1);
          break;
        case wi::op_level:
          check(BLSetWriteOptions(h_, arg, arg) == 1);
          break;
        case wi::op_header:
          header(in, arg);
          break;
        case wi::op_attribute:
          attribute(in);
          break;
        case wi::op_metadata:
          metadata(in);
          break;
        default:
          break;
      }
    }
  }

  // Closes the handle and checks the file it wrote.
  void finish(const blfx::memory_sink& bytes) {
    check(BLCloseHandle(h_) == 1);
    std::vector<std::byte> file(bytes.bytes().begin(), bytes.bytes().end());
    read_back_cpp(file);
    read_back_c(std::move(file));
  }

private:
  void write_object(const std::vector<std::byte>& o, bool null_part) {
    const auto type = static_cast<std::uint32_t>(load_le(reinterpret_cast<const unsigned char*>(o.data()) + 12, 4));
    if (const memory_layout* layout = blfx::detail::cabi::find_memory_layout(type)) {
      converted c = structure_of(*layout, o, null_part);
      const bool has_null =
          null_part && std::any_of(c.lengths.begin(), c.lengths.end(), [](std::uint32_t u) { return u != 0; });
      const int r = BLWriteObject(h_, reinterpret_cast<VBLObjectHeaderBase*>(c.image.get()));
      if (has_null) {
        check(r == 0);
        return;
      }
      if (r == 1) {
        expected_object e;
        e.how = expected_object::kind::converted;
        e.type = type;
        e.given = std::move(c);
        caller_object(type);
        objects_.push_back(std::move(e));
      }
      return;
    }
    // Its bytes, in an allocation of exactly their size.
    std::unique_ptr<unsigned char[]> copy(new unsigned char[o.size()]);
    std::memcpy(copy.get(), o.data(), o.size());
    const int r = BLWriteObject(h_, reinterpret_cast<VBLObjectHeaderBase*>(copy.get()));
    check(r == 1 || !wi::must_accept_unknown(o, blfx::detail::find_type(type) != nullptr));
    if (r == 1) {
      expected_object e;
      e.type = type;
      e.bytes = o;
      caller_object(type);
      objects_.push_back(std::move(e));
    }
  }

  // Notes an object the caller wrote (before it is listed in objects_).
  void caller_object(std::uint32_t type) {
    if (objects_.empty()) {
      first_caller_65_ = type == 65;
    }
  }

  static SYSTEMTIME time_of(wi::cursor& in) {
    SYSTEMTIME t{};
    for (std::uint16_t* f :
         {&t.wYear, &t.wMonth, &t.wDayOfWeek, &t.wDay, &t.wHour, &t.wMinute, &t.wSecond, &t.wMilliseconds}) {
      *f = static_cast<std::uint16_t>(in.number(2));
    }
    return t;
  }

  void header(wi::cursor& in, unsigned arg) {
    switch (arg & 3u) {
      case 0: {
        const auto a = in.take(4);
        std::uint8_t v[4] = {};
        std::memcpy(v, a.data(), a.size());
        check(BLSetApplication(h_, v[0], v[1], v[2], v[3]) == 1);
        break;
      }
      case 1: {
        SYSTEMTIME t = time_of(in);
        check(BLSetMeasurementStartTime(h_, &t) == 1);
        break;
      }
      case 2: {
        SYSTEMTIME t = time_of(in);
        const auto ns = static_cast<std::uint32_t>(in.number(4));
        const std::uint8_t zone = in.byte();
        const auto offset = static_cast<std::int16_t>(static_cast<std::uint16_t>(in.number(2)));
        check(BLSetMeasurementStartTime2(h_, &t, ns, zone & 1u, offset, (zone >> 1) & 1u) == 1);
        break;
      }
      default:
        check(BLSetWriteOptions(h_, arg >> 2u, 0) == 1);
        break;
    }
  }

  void attribute(wi::cursor& in) {
    const std::uint8_t lengths = in.byte();
    std::vector<std::uint16_t> name_units = in.units(lengths & 0x0Fu);
    std::vector<std::uint16_t> value_units = in.units(lengths >> 4u);
    if (++attribute_calls_ > max_tail_calls) {
      return;
    }
    // The C call takes terminated text: each ends at its first zero unit.
    name_units.erase(std::find(name_units.begin(), name_units.end(), 0), name_units.end());
    value_units.erase(std::find(value_units.begin(), value_units.end(), 0), value_units.end());
    const std::wstring name(name_units.begin(), name_units.end());
    const std::wstring value(value_units.begin(), value_units.end());
    // A unit that is a surrogate has no UTF-16 form as one wchar_t of 4
    // bytes: refused (binlog_compat.h).
    const auto valid = [](const std::vector<std::uint16_t>& u) {
      return sizeof(wchar_t) == 2 ||
             std::none_of(u.begin(), u.end(), [](std::uint16_t x) { return x >= 0xD800 && x <= 0xDFFF; });
    };
    const int r = BLSetCommentAttributeString(h_, name.c_str(), value.c_str());
    check(r == (valid(name_units) && valid(value_units) ? 1 : 0));
    if (r == 1) {
      attributes_[std::u16string(name_units.begin(), name_units.end())] =
          std::u16string(value_units.begin(), value_units.end());
    }
  }

  void metadata(wi::cursor& in) {
    const auto length = static_cast<std::size_t>(in.number(2));
    const std::uint8_t type = in.byte();
    const auto s = in.take(length);
    if (++document_calls_ > max_tail_calls) {
      return;
    }
    std::unique_ptr<char[]> data(new char[s.empty() ? 1 : s.size()]);
    if (!s.empty()) {
      std::memcpy(data.get(), s.data(), s.size());
    }
    const int r = BLWriteMetadata(h_, data.get(), static_cast<std::uint32_t>(s.size()), type);
    check(r == (s.empty() ? 0 : 1));
    if (r == 1) {
      for (std::size_t at = 0; at < s.size(); at += metadata_chunk) {
        expected_object e;
        e.how = expected_object::kind::metadata_chunk;
        e.type = 65;
        objects_.push_back(std::move(e));
      }
      std::vector<std::byte> doc(s.size());
      std::memcpy(doc.data(), s.data(), s.size());
      documents_.push_back({std::move(doc), type});
    }
  }

  void read_back_cpp(const std::vector<std::byte>& file) {
    // The documents, as in fuzz_writer: not compared only in a leading run
    // (none written) that starts at an object of type 65 the caller wrote.
    if (!(documents_.empty() && first_caller_65_)) {
      auto source = blfx::make_memory_source(file);
      std::vector<expected_document> got;
      const auto listed = blfx::for_each_metadata(*source, [&](const blfx::metadata_document& d) {
        check(d.anomalies == blfx::object_flags::none);
        got.push_back({std::vector<std::byte>(d.data.begin(), d.data.end()), d.type});
        return true;
      });
      check(listed.has_value());
      check(got.size() == documents_.size());
      for (std::size_t i = 0; i < got.size(); ++i) {
        check(got[i].type == documents_[i].type && got[i].data == documents_[i].data);
      }
    }
    auto opened = blfx::reader::open(blfx::make_memory_source(file));
    check(opened.has_value());
    blfx::reader r = std::move(opened).value();
    check(r.info().tail == blfx::tail_status::valid);
    check(r.info().object_count == objects_.size());
    const auto& listed = r.tail().comment_attributes();
    check(listed.size() == attributes_.size());
    std::size_t k = 0;
    for (const auto& [name, value] : attributes_) {
      const blfx::comment_attribute& a = listed[k++];
      check(!a.malformed && a.width == 2);
      check(a.name.size() == name.size() * 2 && a.value.size() == value.size() * 2);
      check(name.empty() || std::memcmp(a.name.data(), name.data(), a.name.size()) == 0);
      check(value.empty() || std::memcmp(a.value.data(), value.data(), a.value.size()) == 0);
    }
    std::size_t i = 0;
    for (;;) {
      auto next = r.next();
      check(next.has_value());
      if (!next.value()) {
        break;
      }
      check(i < objects_.size());
      const blfx::object_view& v = *next.value();
      const expected_object& want = objects_[i++];
      check(v.type() == want.type);
      if (want.how == expected_object::kind::bytes) {
        const std::span<const std::byte> got = v.bytes();
        check(got.size() == want.bytes.size() && std::memcmp(got.data(), want.bytes.data(), got.size()) == 0);
      }
    }
    check(i == objects_.size());
  }

  void read_back_c(std::vector<std::byte> file) {
    BLHANDLE h = open_memory(std::move(file));
    check(h != nullptr);
    for (const expected_object& want : objects_) {
      const std::size_t size = want.how == expected_object::kind::converted ? want.given.layout->mem64_size
                               : want.how == expected_object::kind::bytes ? want.bytes.size()
                                                                          : 16;
      std::unique_ptr<unsigned char[]> buf(new unsigned char[size]());
      auto* object = reinterpret_cast<VBLObjectHeaderBase*>(buf.get());
      check(BLPeekObject(h, object) == 1);
      check(load_le(buf.get() + 12, 4) == want.type);
      if (want.how == expected_object::kind::metadata_chunk) {
        check(BLSkipObject(h, object) == 1);
        continue;
      }
      check(BLReadObjectSecure(h, object, size) == 1);
      if (want.how == expected_object::kind::bytes) {
        check(std::memcmp(buf.get(), want.bytes.data(), size) == 0);
        continue;
      }
      const converted& c = want.given;
      const memory_layout& layout = *c.layout;
      for (std::size_t m = 0; m < layout.members.size(); ++m) {
        const blfx::detail::member_row& r = layout.members[m];
        if (r.kind == blfx::detail::member_kind::pointer || is_length_row(layout, m)) {
          continue;
        }
        for (std::size_t b = r.mem64_offset; b < r.mem64_offset + r.size; ++b) {
          check(written_by_conversion(layout, b) || buf[b] == c.image[b]);
        }
      }
      for (std::size_t j = 0; j < layout.parts.size(); ++j) {
        const blfx::detail::member_row& len = layout.members[layout.length_rows[j]];
        check(load_le(buf.get() + len.mem64_offset, len.size) == c.lengths[j]);
        if (c.lengths[j] == 0) {
          continue;
        }
        const unsigned char* part = nullptr;
        std::memcpy(&part, buf.get() + layout.parts[j].pointer_mem64_offset, sizeof part);
        check(part != nullptr && std::memcmp(part, c.parts[j].get(), c.part_bytes[j]) == 0);
      }
      check(BLFreeObject(h, object) == 1);
    }
    std::array<unsigned char, 16> header{};
    check(BLPeekObject(h, reinterpret_cast<VBLObjectHeaderBase*>(header.data())) == 0);
    check(BLCloseHandle(h) == 1);
  }

  // Registers a read handle over `bytes`, as BLCreateFile registers one
  // over a file. Null when the reader refuses the file.
  static BLHANDLE open_memory(std::vector<std::byte> bytes) {
    auto& registry = blfx::detail::cabi::registry();
    const auto value = registry.take_value();
    check(value.has_value());
    registry.reserve(*value);
    auto opened = blfx::reader::open(blfx::make_memory_source(std::move(bytes)));
    if (!opened) {
      registry.release(*value);
      return nullptr;
    }
    auto entry = std::make_shared<handle_entry>();
    entry->read.emplace(std::move(opened).value());
    check(registry.commit(*value, std::move(entry)));
    return reinterpret_cast<BLHANDLE>(*value);
  }

  BLHANDLE h_;
  std::vector<expected_object> objects_;
  std::vector<expected_document> documents_;
  std::map<std::u16string, std::u16string> attributes_;
  bool first_caller_65_ = false;  // the first object accepted is the caller's, of type 65
  // Attribute sets and documents tried; past max_tail_calls each, none is
  // tried, so the tail's cost stays far below the 16 MiB at which the
  // writer refuses one (format-notes §12.1, writer.hpp).
  std::size_t attribute_calls_ = 0;
  std::size_t document_calls_ = 0;
};

// Registers a write handle over a forwarding sink into `bytes`, as
// BLCreateFile registers one over a file (its default writer options).
BLHANDLE create_memory(blfx::memory_sink& bytes) {
  auto& registry = blfx::detail::cabi::registry();
  const auto value = registry.take_value();
  check(value.has_value());
  registry.reserve(*value);
  auto made = blfx::writer::create(std::make_unique<forwarding_sink>(bytes), blfx::writer_options{});
  check(made.has_value());
  auto entry = std::make_shared<handle_entry>();
  entry->write.emplace(std::move(made).value());
  check(registry.commit(*value, std::move(entry)));
  return reinterpret_cast<BLHANDLE>(*value);
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  if (size < 1) {
    return 0;
  }
  wi::cursor in(data + 1, size - 1);
  blfx::memory_sink bytes;
  session s(create_memory(bytes), data[0]);
  s.run(in);
  s.finish(bytes);
  return 0;
}
