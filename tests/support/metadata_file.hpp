// Synthetic files holding metadata documents, for the enumeration tests
// (tests only; docs/format-notes.md §12.1, §15), built by the hand
// assembler, so every place an entry names is worked by hand: document
// chunks as the reference library writes them (or with any field changed),
// data containers holding them, and a closing tail whose version-1
// type-115 objects list the entries a test gives. Public API only.
#ifndef BLFX_TESTS_SUPPORT_METADATA_FILE_HPP
#define BLFX_TESTS_SUPPORT_METADATA_FILE_HPP

#include "blf_builder.hpp"

#include <blfx/error.hpp>
#include <blfx/io.hpp>
#include <blfx/metadata.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace blfx::test {

using byte_vector = std::vector<std::byte>;

inline void put_le(byte_vector& b, std::size_t at, std::uint64_t v, int width) {
  for (int i = 0; i < width; ++i) {
    b[at + static_cast<std::size_t>(i)] = static_cast<std::byte>((v >> (8 * i)) & 0xFF);
  }
}

// The fields of a document chunk a test may change.
struct chunk_fields {
  std::uint32_t source = 2;              // +32
  std::optional<std::uint32_t> info;     // +36 instead of the bytes from this chunk on | type << 24
  std::optional<std::uint32_t> length;   // +40 instead of the text's length
  std::size_t extra = 0;                 // zero bytes after the text, inside the object
  std::uint32_t object_type = 65;        // +12
};

// A document chunk (CAN_and_General §3.21; docs/format-notes.md §12.1): a
// type-65 object with header version 1, flags 0, timestamp 0, source +32,
// +36 = `remaining` | type << 24, +40 the text's length, +44 zero, the text
// from +48. Its size is 48 + the text's bytes + `extra`.
inline byte_vector chunk(std::span<const std::byte> text, std::uint8_t type, std::uint32_t remaining,
                         const chunk_fields& f = {}) {
  object_options o;
  o.flags = 0;
  o.timestamp = 0;
  byte_vector obj = make_object(f.object_type, static_cast<std::uint32_t>(48 + text.size() + f.extra), 1, o);
  std::fill(obj.begin() + 32, obj.end(), std::byte{0});
  put_le(obj, 32, f.source, 4);
  put_le(obj, 36, f.info.value_or((remaining & 0x00FFFFFFu) | (std::uint32_t{type} << 24)), 4);
  put_le(obj, 40, f.length.value_or(static_cast<std::uint32_t>(text.size())), 4);
  std::copy(text.begin(), text.end(), obj.begin() + 48);
  return obj;
}

// The chunks the reference library writes for a document: at most 2048
// bytes each, +36 the bytes from that chunk on.
inline std::vector<byte_vector> document_chunks(std::span<const std::byte> doc, std::uint8_t type) {
  std::vector<byte_vector> out;
  std::size_t at = 0;
  do {
    const std::size_t n = std::min<std::size_t>(2048, doc.size() - at);
    out.push_back(chunk(doc.subspan(at, n), type, static_cast<std::uint32_t>(doc.size() - at)));
    at += n;
  } while (at < doc.size());
  return out;
}

// n bytes of a document (no 0x4C byte, so no "LOBJ" in it by chance).
inline byte_vector doc_text(std::size_t n, std::uint32_t seed = 1) { return pattern(n, seed); }

// Objects appended one after the other, each followed by its pad (a
// type-65 object: osz mod 4 zero bytes; any other type here: none).
class object_run {
public:
  // Appends `object`; returns its offset in the run.
  std::size_t add(const byte_vector& object) {
    const std::size_t at = bytes_.size();
    const std::uint32_t type = static_cast<std::uint32_t>(read_le(object, 12, 4));
    append(bytes_, object, type == 65 ? object.size() % 4 : 0);
    return at;
  }
  // Appends a document's chunks; returns the first one's offset.
  std::size_t add_document(std::span<const std::byte> doc, std::uint8_t type) {
    const std::size_t at = bytes_.size();
    for (const byte_vector& c : document_chunks(doc, type)) {
      add(c);
    }
    return at;
  }
  const byte_vector& bytes() const noexcept { return bytes_; }
  std::size_t size() const noexcept { return bytes_.size(); }

private:
  byte_vector bytes_;
};

// A CAN message (type 86, 56 bytes) with a version-1 header.
inline byte_vector can_object(std::uint64_t timestamp_ns = 1000000, std::uint32_t seed = 3) {
  object_options o;
  o.timestamp = timestamp_ns;  // flags 2: ns
  return make_object(86, 56, seed, o);
}

// An entry of the version-1 list.
struct entry_place {
  std::uint64_t container = 0;
  std::uint32_t offset = 0;
};

// One version-1 type-115 object: the first form (28-byte prefix, @14 = 12 +
// 16n, @16 = 12, @20 = `total`, @24 = 16) or the later form (16-byte
// prefix, @14 = 16n), then the entries (u64 container, u32 offset, 4 zero
// bytes), then `trailing` zero bytes. `count_field` replaces @14.
inline byte_vector list_object(std::span<const entry_place> entries, bool first,
                               std::optional<std::uint16_t> count_field = std::nullopt, std::size_t trailing = 0,
                               std::uint32_t total = 0) {
  const std::size_t base = first ? 60 : 48;
  object_options o;
  o.flags = 0;
  o.timestamp = 0;
  o.object_version = 1;
  byte_vector obj = make_object(115, static_cast<std::uint32_t>(base + 16 * entries.size() + trailing), 1, o);
  std::fill(obj.begin() + 32, obj.end(), std::byte{0});
  if (first) {
    put_le(obj, 46, count_field.value_or(static_cast<std::uint16_t>(12 + 16 * entries.size())), 2);
    put_le(obj, 48, 12, 2);
    put_le(obj, 52, total, 4);
    put_le(obj, 56, 16, 4);
  } else {
    put_le(obj, 46, count_field.value_or(static_cast<std::uint16_t>(16 * entries.size())), 2);
  }
  for (std::size_t i = 0; i < entries.size(); ++i) {
    put_le(obj, base + 16 * i, entries[i].container, 8);
    put_le(obj, base + 16 * i + 8, entries[i].offset, 4);
  }
  return obj;
}

// The version-1 objects of a list, as the reference library writes them:
// the first with at most 124 entries, every later one with at most 125.
inline byte_vector list_objects(std::span<const entry_place> entries) {
  byte_vector out;
  std::size_t done = 0;
  bool first = true;
  while (first || done < entries.size()) {
    const std::size_t most = first ? 124 : 125;
    const std::size_t n = std::min(most, entries.size() - done);
    append(out, list_object(entries.subspan(done, n), first, std::nullopt, 0,
                            static_cast<std::uint32_t>(entries.size())));
    done += n;
    first = false;
  }
  return out;
}

// The first version-0 type-115 object of a seek index with no entry (56
// bytes): the tail's objects start with it.
inline byte_vector empty_index_object() {
  object_options o;
  o.flags = 0;
  o.timestamp = 0;
  o.object_version = 0;
  byte_vector obj = make_object(115, 56, 2, o);
  std::fill(obj.begin() + 32, obj.end(), std::byte{0});
  put_le(obj, 46, 8, 2);
  put_le(obj, 48, 8, 2);
  put_le(obj, 50, 24, 2);
  put_le(obj, 52, 1000, 4);
  return obj;
}

// A synthetic file: data containers added one by one, then a closing tail
// (an empty seek index and the version-1 list) or none.
struct metadata_file {
  blf_builder b;
  std::vector<std::uint64_t> containers;

  // Appends a data container holding `payload` at `level` (0 stored);
  // returns its offset.
  std::uint64_t add(std::span<const std::byte> payload, int level = 0) {
    container_options c;
    c.level = level;
    containers.push_back(b.container(payload, c));
    return containers.back();
  }
  std::uint64_t add(std::span<const std::byte> payload, const container_options& c) {
    containers.push_back(b.container(payload, c));
    return containers.back();
  }
  // The closing tail: an empty seek index, then the version-1 objects as
  // the reference library writes them for `entries` (or `tail_objects`
  // instead), in one stored tail container; no final region.
  void close(std::span<const entry_place> entries) {
    byte_vector t;
    append(t, empty_index_object());
    const byte_vector l = list_objects(entries);
    t.insert(t.end(), l.begin(), l.end());
    close_with(t);
  }
  void close_with(std::span<const std::byte> tail_objects) {
    b.add_tail_container(tail_objects);
    b.set_tail_pointers();
  }
  const byte_vector& bytes() const noexcept { return b.bytes(); }
};

// One document an enumeration delivered.
struct delivered {
  byte_vector data;
  std::uint8_t type = 0;
  object_flags anomalies = object_flags::none;
};

struct enumerated {
  std::vector<delivered> documents;
  std::optional<error> failure;  // the call's error, if any
};

// for_each_metadata over a memory copy of `file`, every document kept.
inline enumerated enumerate(const byte_vector& file, const reader_options& options = {}) {
  enumerated e;
  auto source = make_memory_source(file);
  auto r = for_each_metadata(
      *source,
      [&](const metadata_document& d) {
        e.documents.push_back(delivered{byte_vector(d.data.begin(), d.data.end()), d.type, d.anomalies});
        return true;
      },
      options);
  if (!r) {
    e.failure = r.error();
  }
  return e;
}

// A source over a copy of a file that logs every read (offset and size)
// and can fail chosen reads with a chosen error.
class logging_source final : public byte_source {
public:
  explicit logging_source(byte_vector file) : file_(std::move(file)) {}
  std::uint64_t size() const noexcept override { return file_.size(); }
  result<void> read_at(std::uint64_t offset, std::span<std::byte> out) override {
    reads.push_back(read{offset, out.size()});
    if (fail_when && fail_when(offset, out.size())) {
      ++failed;
      error e = failure;
      e.file_offset = offset;
#if BLFX_RESULT_IS_STD_EXPECTED
      return std::unexpected<error>(std::move(e));
#else
      return e;
#endif
    }
    if (offset > file_.size() || out.size() > file_.size() - offset) {
      error e{errc::truncated, offset, 0, 0, false, "read past the test file"};
#if BLFX_RESULT_IS_STD_EXPECTED
      return std::unexpected<error>(std::move(e));
#else
      return e;
#endif
    }
    std::copy_n(file_.begin() + static_cast<std::ptrdiff_t>(offset), out.size(), out.begin());
    return {};
  }

  struct read {
    std::uint64_t offset;
    std::size_t size;
  };
  std::vector<read> reads;
  // Reads for which this returns true fail with `failure` (its offset set
  // to the read's).
  std::function<bool(std::uint64_t, std::size_t)> fail_when;
  error failure{errc::io_error, 0, 0, 0, false, "the test source failed this read"};
  std::uint64_t failed = 0;

  // How many reads of exactly `size` bytes started at `offset`.
  std::size_t count(std::uint64_t offset, std::size_t size) const {
    std::size_t n = 0;
    for (const read& r : reads) {
      n += r.offset == offset && r.size == size ? 1 : 0;
    }
    return n;
  }
  // "offset+size" of every read, in order.
  std::string log() const {
    std::string out;
    for (const read& r : reads) {
      out += std::to_string(r.offset) + "+" + std::to_string(r.size) + " ";
    }
    return out;
  }
  std::uint64_t bytes_read() const {
    std::uint64_t n = 0;
    for (const read& r : reads) {
      n += r.size;
    }
    return n;
  }

private:
  byte_vector file_;
};

inline std::string describe(const enumerated& e) {
  std::string s = std::to_string(e.documents.size()) + " documents";
  for (const delivered& d : e.documents) {
    s += " [" + std::to_string(d.data.size()) + " bytes, type " + std::to_string(d.type) + "]";
  }
  if (e.failure) {
    s += "; error " + std::to_string(static_cast<int>(e.failure->code)) + ": " + e.failure->message;
  }
  return s;
}

}  // namespace blfx::test

#endif
