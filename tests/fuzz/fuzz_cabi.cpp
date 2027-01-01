// fuzz_cabi: a script of C interface calls on a read handle over a memory
// source (docs/format-notes.md §16, §18). The input is one byte n, n script
// bytes, then the file. Each script byte is one call (its low 3 bits) with
// an argument (its high 5 bits): peek, peek the timestamp, read with a size
// from a table (small sizes, the object's size and the structure's, each
// plus or minus one, and others), skip, free an earlier read's structure or
// a copy of it, seek (with a progress callback that calls back into the
// handle), read with a header that names no announced object, and, with
// the last code, either the file statistics (both calls, at stated sizes
// from a table) or the comment attributes (the count, each name by index
// and each value by name, at buffer sizes from a table and with no buffer).
//
// The target links a static blfx and looks at the handle's read state and
// its reader's kept tail through blfx's internal header, as the internal
// tests do. It asserts, with __builtin_trap() so that libFuzzer reports the
// input:
// - every buffer the interface writes is followed by 64 guard bytes, and
//   no call writes one of them (no byte past the size the caller states:
//   a read's `size`, a statistics structure's own size field, an attribute
//   call's size in bytes);
// - a call that returns 0 writes no byte of the caller's buffer; the
//   statistics calls write nothing at or past the smaller of the stated
//   size and their structure's size; the skip, the free and the timestamp
//   peek never write the header or structure they are given;
// - after a read of a type whose structure holds pointers, each pointer
//   slot within `size` names the empty-part sentinel when its length is 0
//   (is null instead for types 139 and 140, whose empty part reads as
//   null), and otherwise a part inside the one block this read registered, with
//   exactly the bytes its length names; the parts lie in the block in their
//   order, the first at its start and each at the next multiple of 8 after
//   the previous one's end, and the block ends where the last part ends; a
//   slot `size` cuts holds zeros within `size`;
// - a read of any other type registers no block;
// - a header that names no announced object is refused;
// - every sized read, of any type and size, whatever its outcome, records
//   its buffer's address with the size it was given, one record per
//   distinct address read into (a later read there replaces it);
// - a free returns 0 and reads nothing when a read recorded at that
//   address (refused ones included) was given fewer than 16 bytes; else
//   it returns 1 for a type without pointers, and otherwise exactly
//   when a slot it may read (every slot of the type, or those within the
//   size of the read recorded at that address) names a registered block or
//   the sentinel, or is null in type 139 or 140 when a read is recorded at
//   that address; it frees exactly the blocks those slots name;
// - the statistics calls return 1 for a stated size of 4 or more and 0
//   below, and never write their size field;
// - the attribute calls (the count each time, the texts once for each list
//   of attributes the kept tail holds) follow §18's size rules: with a buffer and a size
//   at least the bytes needed (the text and its terminator, in wchar_t),
//   the text the reader's kept tail holds is written with its terminator,
//   nothing after it, and the size set to those bytes; with a smaller size
//   or no buffer, nothing written, 0 returned and the size set to the bytes
//   needed; an index past the last attribute, and an unknown name, return
//   0 with the size 0, or with the size unchanged when no buffer is given;
// - the kept tail lists its attributes by name (§15): the names' UTF-16
//   keys strictly ascending, then every attribute without one;
// - an attributes call with arg bit 4 first sets one attribute from a
//   table on the read handle (names the tail files hold, the empty name,
//   one above U+FFFF, units with no UTF-16 form): 0 for a null name or
//   value and for a unit with no UTF-16 form, else 1; the handle then
//   lists the tail's attributes merged with its own by key (its own
//   standing in for the tail's of the same name), then the tail's without
//   a key, and the getters follow the size rules above over that list;
// - when the session made such sets, they are made again on a write handle
//   over a memory sink: the same results; its getters list exactly the
//   sets made (one per name, the last value, in key order) under the same
//   rules; and the file it writes lists the same attributes when read back;
// - the close succeeds and leaves no block and no read record behind. The
//   session holds the handle's entry, so a block the close did not free is
//   still owned by it and the leak checker would not report it: only the
//   check that the block set is empty catches that.
#include "cabi/handles.hpp"
#include "cabi/memory_form.hpp"
#include "types/type_table.hpp"
#include "types/wide.hpp"

#include "fuzz_support.hpp"

#include <blfx/binlog_compat.h>
#include <blfx/io.hpp>
#include <blfx/reader.hpp>
#include <blfx/writer.hpp>

#include <sanitizer/allocator_interface.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace {

using blfx::fuzz::check;
using blfx::detail::cabi::handle_entry;
using blfx::detail::cabi::memory_layout;

constexpr std::size_t guard = 64;
constexpr unsigned char guard_byte = 0xA5;
constexpr std::size_t max_size = std::size_t{1} << 22;

// A caller's buffer of `size` bytes followed by the guard bytes, in an
// allocation of exactly that many bytes.
class guarded {
public:
  explicit guarded(std::size_t size) : size_(size), bytes_(new unsigned char[size + guard]) {
    std::memset(bytes_.get(), guard_byte, size + guard);
  }
  unsigned char* data() { return bytes_.get(); }
  const unsigned char* data() const { return bytes_.get(); }
  std::size_t size() const { return size_; }
  VBLObjectHeaderBase* object() { return reinterpret_cast<VBLObjectHeaderBase*>(bytes_.get()); }
  // Puts the first min(16, size) bytes of `header`.
  void put_header(const std::array<unsigned char, 16>& header) {
    std::memcpy(bytes_.get(), header.data(), std::min<std::size_t>(16, size_));
  }
  std::vector<unsigned char> snapshot() const { return {bytes_.get(), bytes_.get() + size_ + guard}; }
  bool same_as(const std::vector<unsigned char>& s) const {
    return std::memcmp(bytes_.get(), s.data(), size_ + guard) == 0;
  }
  // Whether the bytes from `from` on, the guard included, are as in `s`.
  bool same_from(const std::vector<unsigned char>& s, std::size_t from) const {
    return from >= size_ + guard || std::memcmp(bytes_.get() + from, s.data() + from, size_ + guard - from) == 0;
  }
  bool guard_intact() const {
    for (std::size_t i = size_; i < size_ + guard; ++i) {
      if (bytes_[i] != guard_byte) {
        return false;
      }
    }
    return true;
  }

private:
  std::size_t size_;
  std::unique_ptr<unsigned char[]> bytes_;
};

struct read_done {
  std::unique_ptr<guarded> buffer;
  std::uint32_t type = 0;
};

std::uint64_t load_le(const unsigned char* p, std::size_t width) {
  std::uint64_t v = 0;
  std::memcpy(&v, p, width);  // little-endian host (the build refuses others)
  return v;
}

std::uint64_t align8(std::uint64_t n) { return (n + 7) & ~std::uint64_t{7}; }

std::set<std::uintptr_t> block_keys(handle_entry& e) {
  const std::lock_guard<std::mutex> lock(e.mutex);
  std::set<std::uintptr_t> keys;
  for (const auto& b : e.reading->blocks) {
    keys.insert(b.first);
  }
  return keys;
}

// The checks after a read that returned 1 into `buf` (`size` bytes) of an
// object of type `type`; `fresh` are the blocks the read registered.
void check_read(std::uint32_t type, const guarded& buf, const std::set<std::uintptr_t>& fresh) {
  const memory_layout* layout = blfx::detail::cabi::find_memory_layout(type);
  if (layout == nullptr) {
    check(fresh.empty());
    return;
  }
  check(fresh.size() <= 1);
  const std::uintptr_t block = fresh.empty() ? 0 : *fresh.begin();
  const std::size_t block_size = block == 0 ? 0 : __sanitizer_get_allocated_size(reinterpret_cast<const void*>(block));
  const std::uintptr_t sentinel = reinterpret_cast<std::uintptr_t>(blfx::detail::cabi::empty_part_sentinel());
  const std::size_t size = buf.size();
  const std::size_t unit = layout->wide_text ? sizeof(wchar_t) : 1;
  // The parts in the block (memory_form.hpp): the first at its start, each
  // next one at the next multiple of 8 after the previous one's end, and
  // the block ending where the last one ends.
  bool first_in_block = true;
  std::uint64_t parts_end = 0;
  for (std::size_t j = 0; j < layout->parts.size(); ++j) {
    const std::uint32_t slot = blfx::detail::cabi::slot_offset(*layout, j);
    if (!blfx::detail::cabi::slot_within(*layout, j, size)) {
      // A slot the size cuts: zeros up to the size.
      for (std::size_t i = slot; i < size; ++i) {
        check(buf.data()[i] == 0);
      }
      continue;
    }
    std::uintptr_t ptr = 0;
    std::memcpy(&ptr, buf.data() + slot, sizeof ptr);
    const blfx::detail::member_row& len = layout->members[layout->length_rows[j]];
    // Every length member lies before its part's pointer slot, so a slot
    // within the size has its length within it too.
    check(std::uint64_t{len.mem64_offset} + len.size <= size);
    const std::uint64_t units = load_le(buf.data() + len.mem64_offset, len.size);
    const std::uint64_t bytes = units * unit;
    if (units == 0) {
      check(ptr == (layout->empty_part_null ? 0 : sentinel));
      continue;
    }
    const std::uint64_t at = first_in_block ? 0 : align8(parts_end);
    check(block != 0 && ptr == block + at && bytes <= block_size && at <= block_size - bytes);
    parts_end = at + bytes;
    first_in_block = false;
  }
  // The block holds the parts and nothing more; no part, no block.
  check(block == 0 ? first_in_block : (!first_in_block && parts_end == block_size));
}

struct seek_context {
  BLHANDLE handle = nullptr;
  int answer = 1;
  int calls = 0;
};

int progress(void* argument, float) {
  auto* c = static_cast<seek_context*>(argument);
  ++c->calls;
  // A call back into the handle being sought fails and writes nothing.
  guarded base(16);
  const auto before = base.snapshot();
  check(BLPeekObject(c->handle, base.object()) == 0);
  check(base.same_as(before));
  return c->calls > 1000 ? 0 : c->answer;
}

// The platform's wchar_t text of an attribute's name or value, converted as
// the reader's helpers convert it (each invalid unit one U+FFFD; empty for
// a malformed attribute).
template <class S>
std::wstring to_wide(const S& s) {
  return {s.begin(), s.end()};
}
std::wstring wide_name(const blfx::comment_attribute& a) {
  if constexpr (sizeof(wchar_t) == 4) {
    return to_wide(a.name_utf32());
  } else {
    return to_wide(a.name_utf16());
  }
}
std::wstring wide_value(const blfx::comment_attribute& a) {
  if constexpr (sizeof(wchar_t) == 4) {
    return to_wide(a.value_utf32());
  } else {
    return to_wide(a.value_utf16());
  }
}

struct expected_attribute {
  std::wstring name, value;
  bool malformed = false;

  bool operator==(const expected_attribute&) const = default;
};

// The attribute sets the session makes: (name, value) in the platform's
// wchar_t, from these code points (each a wchar_t; units above 0xFFFF only
// where wchar_t is 4 bytes).
std::wstring wide_of(std::initializer_list<std::uint32_t> units) {
  std::wstring out;
  for (const std::uint32_t u : units) {
    out.push_back(static_cast<wchar_t>(u));
  }
  return out;
}
std::vector<std::pair<std::wstring, std::wstring>> set_table() {
  std::vector<std::pair<std::wstring, std::wstring>> t = {
      {L"N1", L"Z"},      {L"AB", L""},        {L"", L"e"},          {L"ab", L"second"},
      {L"K", L"k"},       {wide_of({0xE000}), L"p"}, {L"N1", L"again"}, {L"cd", wide_of({0xD800})},
  };
  if constexpr (sizeof(wchar_t) == 4) {
    t.emplace_back(wide_of({0x1F600, 'x'}), L"s");
    t.emplace_back(wide_of({0x110000}), L"v");
    t.emplace_back(wide_of({'q', 0xDFFF}), L"v");
  } else {
    t.emplace_back(wide_of({0xD83D, 0xDE00, 'x'}), L"s");
    t.emplace_back(wide_of({0xDBFF}), L"v");
  }
  return t;
}

// `text` as UTF-16 code units, as the setter converts it: empty when a unit
// has no UTF-16 form (only where wchar_t is 4 bytes; a 2-byte wchar_t is
// copied as it is).
std::optional<std::u16string> utf16_of(const std::wstring& text) {
  std::u16string out;
  for (const wchar_t c : text) {
    const auto u = static_cast<std::uint32_t>(c);
    if constexpr (sizeof(wchar_t) == 4) {
      if ((u >= 0xD800 && u <= 0xDFFF) || u > 0x10FFFF) {
        return std::nullopt;
      }
      if (u > 0xFFFF) {
        out.push_back(static_cast<char16_t>(0xD800 + ((u - 0x10000) >> 10)));
        out.push_back(static_cast<char16_t>(0xDC00 + ((u - 0x10000) & 0x3FF)));
        continue;
      }
    }
    out.push_back(static_cast<char16_t>(u));
  }
  return out;
}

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

// The attribute a set of (name, value) stores, text at width 2, as the
// getters list it.
expected_attribute stored_attribute(const std::u16string& name, const std::u16string& value) {
  blfx::comment_attribute a;
  a.width = 2;
  const auto n = std::as_bytes(std::span<const char16_t>(name.data(), name.size()));
  const auto v = std::as_bytes(std::span<const char16_t>(value.data(), value.size()));
  a.name.assign(n.begin(), n.end());
  a.value.assign(v.begin(), v.end());
  return {wide_name(a), wide_value(a), false};
}

class session {
public:
  session(BLHANDLE h, handle_entry* entry) : h_(h), entry_(entry) {}

  void run(const std::uint8_t* script, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) {
      const unsigned op = script[i] & 7u;
      const unsigned arg = script[i] >> 3;
      switch (op) {
        case 0: peek(); break;
        case 1: peek_timestamp(arg); break;
        case 2: read(size_for(arg), false); break;
        case 3: skip(arg); break;
        case 4: free(arg); break;
        case 5: seek(arg); break;
        case 6: read(size_for(arg), true); break;
        default:
          if ((arg & 8u) != 0) {
            enumerate_metadata(arg);
          } else if ((arg & 16u) != 0) {
            if ((arg & 4u) != 0) {
              set_attribute(arg);
            }
            attributes();
          } else {
            statistics();
          }
          break;
      }
    }
  }

  // BLEnumMetadata: 1 on a read handle; each copy holds a NUL after the
  // document; the callback stops after (arg & 7) + 1 documents; a pending
  // peek stays pending.
  void enumerate_metadata(unsigned arg) {
    bool pending = false;
    {
      const std::lock_guard<std::mutex> lock(entry_->mutex);
      pending = entry_->reading->pending.has_value();
    }
    unsigned left = (arg & 7u) + 1;
    check(BLEnumMetadata(h_, &session::on_document, &left) == 1);
    const std::lock_guard<std::mutex> lock(entry_->mutex);
    check(entry_->reading->pending.has_value() == pending);
  }
  static int BLFX_CALLBACK_CALL on_document(const char* data, uint32_t length, uint8_t, void* context) {
    check(data != nullptr && data[length] == '\0');
    blfx::fuzz::touch(std::span<const std::byte>(reinterpret_cast<const std::byte*>(data), length));
    unsigned& left = *static_cast<unsigned*>(context);
    return --left != 0 ? 1 : 0;
  }

  void close() {
    check(BLCloseHandle(h_) == 1);
    {
      const std::lock_guard<std::mutex> lock(entry_->mutex);
      check(entry_->handle.load() == 0);
      check(!entry_->reading.has_value());  // its blocks and records with it
      check(!entry_->read.has_value());
      check(entry_->own_attributes.empty());
    }
    if (!sets_made_.empty()) {
      write_handle_sets();
    }
  }

private:
  void peek() {
    guarded base(16);
    const auto before = base.snapshot();
    const int r = BLPeekObject(h_, base.object());
    check(base.guard_intact());
    if (r == 0) {
      check(base.same_as(before));
      return;
    }
    std::memcpy(header_.data(), base.data(), 16);
    std::memcpy(&osz_, base.data() + 8, 4);
    std::memcpy(&type_, base.data() + 12, 4);
  }

  void peek_timestamp(unsigned arg) {
    guarded base(16);
    if ((arg & 1u) == 0) {
      base.put_header(header_);
    }
    guarded out(8);
    const auto base_before = base.snapshot();
    const auto out_before = out.snapshot();
    const int r = BLPeekTimestamp(h_, base.object(), reinterpret_cast<std::uint64_t*>(out.data()));
    check(base.same_as(base_before));  // never written
    check(out.guard_intact());
    if (r == 0) {
      check(out.same_as(out_before));
    } else {
      std::memcpy(&last_time_, out.data(), 8);
    }
  }

  std::size_t size_for(unsigned arg) const {
    const std::size_t osz = osz_ == 0 ? 64 : osz_;
    const blfx::detail::type_row* row = blfx::detail::find_type(type_);
    const std::size_t mem = row != nullptr && row->mem64_size != 0 ? row->mem64_size : osz;
    static constexpr std::array<std::size_t, 21> fixed = {0,  1,  8,  15, 16, 20,  24,  28,  32,  40,  48,
                                                           56, 64, 72, 80, 88, 96, 104, 112, 128, 144};
    std::size_t s = 0;
    if (arg < fixed.size()) {
      s = fixed[arg];
    } else {
      switch (arg) {
        case 21: s = osz - 1; break;
        case 22: s = osz; break;
        case 23: s = osz + 1; break;
        case 24: s = mem - 1; break;
        case 25: s = mem; break;
        case 26: s = mem + 1; break;
        case 27: s = mem + 64; break;
        case 28: s = 2 * osz; break;
        case 29: s = 256; break;
        case 30: s = 1024; break;
        default: s = osz + 4096; break;
      }
    }
    return std::min(s, max_size);
  }

  void read(std::size_t size, bool wrong_header) {
    auto buf = std::make_unique<guarded>(size);
    std::array<unsigned char, 16> header = header_;
    if (wrong_header) {
      // No announced object is named: a zeroed header, or another type.
      if (size % 2 == 0) {
        header.fill(0);
      } else {
        const std::uint32_t other = type_ + 1;
        std::memcpy(header.data() + 12, &other, 4);
      }
    }
    buf->put_header(header);
    const auto before = buf->snapshot();
    const auto blocks_before = block_keys(*entry_);
    const int r = BLReadObjectSecure(h_, buf->object(), size);
    check(buf->guard_intact());
    const auto blocks_after = block_keys(*entry_);
    // Every sized read, of any type, refused or not, records its address
    // with the size it was given; one record per distinct address, each the
    // latest size given there (§18): every record the model holds is
    // checked, so an older size of an address never comes back.
    records_[reinterpret_cast<std::uintptr_t>(buf->data())] = size;
    {
      const std::lock_guard<std::mutex> lock(entry_->mutex);
      for (const auto& [address, recorded] : records_) {
        const auto record = entry_->reading->record_of(address);
        check(record.has_value() && *record == recorded);
      }
      check(entry_->reading->record_count() == records_.size());
    }
    if (wrong_header) {
      check(r == 0);
    }
    if (r == 0) {
      check(buf->same_as(before));
      check(blocks_after == blocks_before);
      return;
    }
    std::set<std::uintptr_t> fresh;
    std::set_difference(blocks_after.begin(), blocks_after.end(), blocks_before.begin(), blocks_before.end(),
                        std::inserter(fresh, fresh.begin()));
    check_read(type_, *buf, fresh);
    reads_.push_back(read_done{std::move(buf), type_});
    if (reads_.size() > 8) {
      reads_.erase(reads_.begin());
    }
  }

  void skip(unsigned arg) {
    guarded base(16);
    if ((arg & 1u) == 0) {
      base.put_header(header_);
    } else {
      std::memset(base.data(), 0, 16);
    }
    const auto before = base.snapshot();
    (void)BLSkipObject(h_, base.object());
    check(base.same_as(before));  // never written
  }

  // A free of `structure`, checked against the outcome §18 gives from the
  // handle's read records and blocks as they are before the call.
  void free_and_check(guarded& structure) {
    const unsigned char* object = structure.data();
    int expected = 1;
    std::set<std::uintptr_t> blocks_before;
    std::set<std::uintptr_t> freed;
    {
      const std::lock_guard<std::mutex> lock(entry_->mutex);
      for (const auto& b : entry_->reading->blocks) {
        blocks_before.insert(b.first);
      }
      // A read recorded at this address limits the slots to its size (it
      // may be an earlier, dropped buffer's record, a refused read's
      // included: the address decides); below 16 bytes nothing is read.
      std::optional<std::size_t> limit;
      if (const auto found = records_.find(reinterpret_cast<std::uintptr_t>(object)); found != records_.end()) {
        limit = found->second;
      }
      check(entry_->reading->record_of(reinterpret_cast<std::uintptr_t>(object)) == limit);
      std::uint32_t type = 0;
      if (limit && *limit < 16) {
        expected = 0;
      } else {
        std::memcpy(&type, object + 12, 4);
      }
      if (const memory_layout* layout =
              limit && *limit < 16 ? nullptr : blfx::detail::cabi::find_memory_layout(type)) {
        const auto sentinel = reinterpret_cast<std::uintptr_t>(blfx::detail::cabi::empty_part_sentinel());
        expected = 0;
        for (std::size_t j = 0; j < layout->parts.size(); ++j) {
          if (limit && !blfx::detail::cabi::slot_within(*layout, j, *limit)) {
            continue;
          }
          const std::uint32_t slot = blfx::detail::cabi::slot_offset(*layout, j);
          check(std::size_t{slot} + sizeof(std::uintptr_t) <= structure.size());
          std::uintptr_t ptr = 0;
          std::memcpy(&ptr, object + slot, sizeof ptr);
          if (ptr == sentinel) {
            expected = 1;
          } else if (ptr == 0 && layout->empty_part_null && limit) {
            expected = 1;
          } else if (blocks_before.count(ptr) != 0) {
            expected = 1;
            freed.insert(ptr);
          }
        }
      }
    }
    const auto before = structure.snapshot();
    const int r = BLFreeObject(h_, structure.object());
    check(structure.same_as(before));  // never written
    check(r == expected);
    std::set<std::uintptr_t> left;
    std::set_difference(blocks_before.begin(), blocks_before.end(), freed.begin(), freed.end(),
                        std::inserter(left, left.begin()));
    check(block_keys(*entry_) == left);
  }

  void free(unsigned arg) {
    if (reads_.empty()) {
      return;
    }
    read_done& d = reads_[arg % reads_.size()];
    if ((arg & 16u) == 0) {
      free_and_check(*d.buffer);
      return;
    }
    // A copy of the structure, as large as the type's structure at least
    // (unless a read was recorded at its address, every slot of the type is
    // read). Every read that returned 1 had a buffer of 16 bytes or more.
    const blfx::detail::type_row* row = blfx::detail::find_type(d.type);
    const std::size_t mem = row != nullptr ? row->mem64_size : 0;
    guarded copy(std::max<std::size_t>({d.buffer->size(), mem, 16}));
    std::memset(copy.data(), 0, copy.size());
    std::memcpy(copy.data(), d.buffer->data(), d.buffer->size());
    free_and_check(copy);
  }

  void seek(unsigned arg) {
    static constexpr std::array<std::uint64_t, 4> fixed = {0, 1, UINT64_MAX, std::uint64_t{1} << 63};
    std::uint64_t target = 0;
    switch (arg & 7u) {
      case 0: case 1: case 2: case 3: target = fixed[arg & 3u]; break;
      case 4: target = last_time_; break;
      case 5: target = last_time_ + 1; break;
      case 6: target = last_time_ - 1; break;
      default: target = std::uint64_t{arg} * 1000000u; break;
    }
    seek_context c;
    c.handle = h_;
    c.answer = (arg & 8u) != 0 ? 0 : 1;
    if ((arg & 16u) != 0) {
      (void)BLSeekTime(h_, target, nullptr, nullptr, 0);
    } else {
      (void)BLSeekTime(h_, target, &c, progress, 0);
    }
  }

  // Both statistics calls at every stated size of the table, in a buffer of
  // that size (4 bytes at least: the size field is read first) followed by
  // the guard: a stated size of 4 or more returns 1 on this open handle and
  // below 4 returns 0 (§18); nothing is written at or past the smaller of
  // the stated size and the call's own structure size (32, 136), the size
  // field (bytes 0..3) never, nothing at all on a 0.
  void statistics() {
    static constexpr std::array<std::uint32_t, 21> sizes = {0,  1,  3,  4,  5,  31, 32,  33,  39,  40, 41,
                                                             64, 68, 70, 72, 76, 77, 135, 136, 137, 200};
    for (const bool ex : {false, true}) {
      const std::size_t own = ex ? sizeof(VBLFileStatisticsEx) : sizeof(VBLFileStatistics);
      for (const std::uint32_t stated : sizes) {
        guarded out(std::max<std::size_t>(stated, 4));
        std::memcpy(out.data(), &stated, 4);
        const auto before = out.snapshot();
        const int r = ex ? BLGetFileStatisticsEx(h_, reinterpret_cast<VBLFileStatisticsEx*>(out.data()))
                         : BLGetFileStatistics(h_, reinterpret_cast<VBLFileStatistics*>(out.data()));
        check(out.guard_intact());
        check(r == (stated >= 4 ? 1 : 0));
        if (r == 0) {
          check(out.same_as(before));
        } else {
          check(std::memcmp(out.data(), before.data(), 4) == 0);
          check(out.same_from(before, std::min<std::size_t>(stated, own)));
        }
      }
    }
  }

  // The attributes the reader's kept tail holds now, in the listed order,
  // which must be the name order (format-notes §15): the keyed ones
  // (blfx::detail::attribute_key of the raw name at its width) strictly
  // ascending, so one per name, and every one without a key (malformed, or
  // a width-4 name with no UTF-16 form) after them.
  // Then merged with the attributes set on the handle (own_, by key): an
  // own one stands in for the tail's of the same key; the tail's without a
  // key follow.
  std::vector<expected_attribute> kept_attributes() {
    const std::lock_guard<std::mutex> lock(entry_->mutex);
    std::vector<std::pair<std::u16string, expected_attribute>> keyed;
    std::vector<expected_attribute> unkeyed;
    std::optional<std::u16string> previous;
    for (const blfx::comment_attribute& a : entry_->read->tail().comment_attributes()) {
      const std::optional<std::u16string> key =
          a.malformed ? std::nullopt : blfx::detail::attribute_key(a.name, a.width);
      if (!key) {
        unkeyed.push_back({wide_name(a), wide_value(a), a.malformed});
      } else {
        check(unkeyed.empty());
        check(!previous || *previous < *key);
        previous = key;
        keyed.emplace_back(*key, expected_attribute{wide_name(a), wide_value(a), a.malformed});
      }
    }
    std::vector<expected_attribute> out;
    auto own = own_.begin();
    for (const auto& [key, a] : keyed) {
      for (; own != own_.end() && own->first < key; ++own) {
        out.push_back(own->second);
      }
      if (own != own_.end() && own->first == key) {
        out.push_back(own->second);
        ++own;
      } else {
        out.push_back(a);
      }
    }
    for (; own != own_.end(); ++own) {
      out.push_back(own->second);
    }
    out.insert(out.end(), unkeyed.begin(), unkeyed.end());
    return out;
  }

  // One set from set_table() on the read handle (the entry chosen by `arg`
  // and the sets made so far): 1, and kept by key, unless a unit has no
  // UTF-16 form (0). A null name or value: 0.
  void set_attribute(unsigned arg) {
    const auto table = set_table();
    const auto& [name, value] = table[((arg & 3u) + 3 * sets_made_.size()) % table.size()];
    check(BLSetCommentAttributeString(h_, nullptr, value.c_str()) == 0);
    check(BLSetCommentAttributeString(h_, name.c_str(), nullptr) == 0);
    const std::optional<std::u16string> n = utf16_of(name);
    const std::optional<std::u16string> v = utf16_of(value);
    const int r = BLSetCommentAttributeString(h_, name.c_str(), value.c_str());
    check(r == (n && v ? 1 : 0));
    if (r == 1) {
      own_[*n] = stored_attribute(*n, *v);
    }
    sets_made_.emplace_back(name, value);
  }

  // The sets made, made again on a write handle over a memory sink (as
  // BLCreateFile registers one over a file): the same results; its getters
  // list own_ (one per name, the last value, in key order); the file it
  // writes lists the same when read back.
  void write_handle_sets() {
    auto& registry = blfx::detail::cabi::registry();
    const auto value = registry.take_value();
    check(value.has_value());
    handle_entry& entry = registry.reserve(*value);
    blfx::memory_sink bytes;
    auto made = blfx::writer::create(std::make_unique<forwarding_sink>(bytes), blfx::writer_options{});
    check(made.has_value());
    entry.write.emplace(std::move(made).value());
    check(registry.commit(*value));
    const auto w = reinterpret_cast<BLHANDLE>(*value);
    for (const auto& [name, text] : sets_made_) {
      const bool valid = utf16_of(name).has_value() && utf16_of(text).has_value();
      check(BLSetCommentAttributeString(w, name.c_str(), text.c_str()) == (valid ? 1 : 0));
    }
    std::vector<expected_attribute> listed;
    for (const auto& entry_pair : own_) {
      listed.push_back(entry_pair.second);
    }
    check_attribute_calls(w, listed);
    check(BLCloseHandle(w) == 1);
    auto r = blfx::reader::open(blfx::make_memory_source(bytes.bytes()));
    check(r.has_value());
    std::vector<expected_attribute> back;
    for (const blfx::comment_attribute& a : r.value().tail().comment_attributes()) {
      back.push_back({wide_name(a), wide_value(a), a.malformed});
    }
    check(back == listed);
  }

  // One attribute call, `call(buffer or null, size pointer)`, at each size
  // of the table and with no buffer. `text`: the text it must give; with
  // none, the call must return 0 and write nothing, and the size must then
  // hold `size_after_none` when a buffer is given, and stay as it was with
  // no buffer or when that holds no value.
  template <class Call>
  void text_call(Call call, const std::optional<std::wstring>& text, std::optional<std::uint32_t> size_after_none) {
    const std::uint64_t needed = text ? (text->size() + 1) * sizeof(wchar_t) : 0;
    // The last entry is the call with no buffer; its stated size is never
    // 0, so a call that sets the size to 0 there shows.
    const std::array<std::uint64_t, 9> sizes = {0,           1,           needed - 1, needed, needed + 1,
                                                needed + 3, needed + 64, 4096,       needed + 1};
    for (std::size_t k = 0; k < sizes.size(); ++k) {
      const std::uint64_t stated = sizes[k];
      if (stated > max_size) {
        continue;
      }
      const bool no_buffer = k == sizes.size() - 1;
      guarded buf(static_cast<std::size_t>(stated));
      guarded size(4);
      const auto stated32 = static_cast<std::uint32_t>(stated);
      std::memcpy(size.data(), &stated32, 4);
      const auto buf_before = buf.snapshot();
      const auto size_before = size.snapshot();
      wchar_t* const out = no_buffer ? nullptr : reinterpret_cast<wchar_t*>(buf.data());
      const int r = call(out, reinterpret_cast<std::uint32_t*>(size.data()));
      check(buf.guard_intact() && size.guard_intact());
      std::uint32_t size_now = 0;
      std::memcpy(&size_now, size.data(), 4);
      if (!text) {
        check(r == 0 && buf.same_as(buf_before));
        check(size_after_none && !no_buffer ? size_now == *size_after_none : size.same_as(size_before));
        continue;
      }
      check(size_now == needed);
      if (no_buffer || stated < needed) {
        check(r == 0 && buf.same_as(buf_before));
        continue;
      }
      check(r == 1);
      std::wstring with_terminator = *text;
      with_terminator.push_back(L'\0');
      check(std::memcmp(buf.data(), with_terminator.data(), needed) == 0);
      check(buf.same_from(buf_before, needed));
    }
    // No size pointer: 0, nothing written.
    guarded buf(64);
    const auto buf_before = buf.snapshot();
    check(call(reinterpret_cast<wchar_t*>(buf.data()), nullptr) == 0);
    check(buf.same_as(buf_before));
  }

  void attributes() {
    const std::vector<expected_attribute> kept = kept_attributes();
    // The calls below read only the kept tail and the handle's own sets:
    // they are made in full once for each list of attributes these give (it
    // changes only when a read refutes the claim or a set is made), and the
    // count alone otherwise.
    if (attributes_checked_ && kept == last_checked_) {
      check_count(h_, kept);
      return;
    }
    attributes_checked_ = true;
    last_checked_ = kept;
    check_attribute_calls(h_, kept);
  }

  // The count on `h`: 1, and the number of attributes `kept` lists.
  void check_count(BLHANDLE h, const std::vector<expected_attribute>& kept) {
    guarded count(4);
    check(BLGetNumCommentAttributes(h, reinterpret_cast<std::uint32_t*>(count.data())) == 1);
    check(count.guard_intact());
    std::uint32_t n = 0;
    std::memcpy(&n, count.data(), 4);
    check(n == kept.size());
  }

  // Every attribute call on `h` against `kept`, the list it must give.
  void check_attribute_calls(BLHANDLE h, const std::vector<expected_attribute>& kept) {
    check_count(h, kept);
    const auto n = static_cast<std::uint32_t>(kept.size());

    // Names by index, in the listed order (a malformed attribute's is
    // empty), and indices past the last.
    std::vector<std::uint32_t> indices;
    for (std::uint32_t i = 0; i < n && i < 8; ++i) {
      indices.push_back(i);
    }
    indices.insert(indices.end(), {n, n + 1, UINT32_MAX});
    for (const std::uint32_t i : indices) {
      const auto call = [&](wchar_t* out, std::uint32_t* bytes) { return BLGetCommentAttributeName(h, i, out, bytes); };
      if (i < n) {
        text_call(call, kept[i].name, std::nullopt);
      } else {
        text_call(call, std::nullopt, 0u);
      }
    }

    // Values by name: each name held (the first in the listed order with it
    // answers: names that differ only in invalid units convert alike; a
    // malformed attribute is never found), the empty name and a name no
    // attribute holds.
    std::vector<std::wstring> names;
    for (std::size_t i = 0; i < kept.size() && names.size() < 8; ++i) {
      if (!kept[i].malformed) {
        names.push_back(kept[i].name);
      }
    }
    names.push_back(L"");
    names.push_back(L"\x7F" L"no such name");
    for (const std::wstring& name : names) {
      std::optional<std::wstring> value;
      for (const expected_attribute& a : kept) {
        if (!a.malformed && a.name == name) {
          value = a.value;
          break;
        }
      }
      const auto call = [&](wchar_t* out, std::uint32_t* bytes) {
        return BLGetCommentAttributeString(h, name.c_str(), out, bytes);
      };
      text_call(call, value, 0u);
    }
    // No name: 0, nothing changed.
    guarded size(4);
    const auto size_before = size.snapshot();
    check(BLGetCommentAttributeString(h, nullptr, nullptr, reinterpret_cast<std::uint32_t*>(size.data())) == 0);
    check(size.same_as(size_before));
  }

  BLHANDLE h_;
  handle_entry* entry_;
  std::array<unsigned char, 16> header_{};
  std::uint32_t osz_ = 0;
  std::uint32_t type_ = 0;
  std::uint64_t last_time_ = 0;
  std::vector<read_done> reads_;
  // Every buffer address a sized read was given on this handle, with the
  // size the latest such read was given (the model of the read records).
  std::map<std::uintptr_t, std::size_t> records_;
  bool attributes_checked_ = false;
  std::vector<expected_attribute> last_checked_;
  // The attributes set on the read handle, by key, and every set made.
  std::map<std::u16string, expected_attribute> own_;
  std::vector<std::pair<std::wstring, std::wstring>> sets_made_;
};

// Registers a read handle over `bytes`, as BLCreateFile registers one over
// a file. Null when the reader refuses the file.
BLHANDLE open_memory(std::vector<std::byte> bytes) {
  auto& registry = blfx::detail::cabi::registry();
  const auto value = registry.take_value();
  if (!value) {
    return nullptr;
  }
  handle_entry& entry = registry.reserve(*value);
  auto opened = blfx::reader::open(blfx::make_memory_source(std::move(bytes)));
  if (!opened) {
    registry.release(*value);
    return nullptr;
  }
  entry.reading.emplace();
  entry.read.emplace(std::move(opened).value());
  check(registry.commit(*value));
  return reinterpret_cast<BLHANDLE>(*value);
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  if (size < 1) {
    return 0;
  }
  const std::size_t n = std::min<std::size_t>(data[0], size - 1);
  const std::uint8_t* script = data + 1;
  std::vector<std::byte> file(size - 1 - n);
  for (std::size_t i = 0; i < file.size(); ++i) {
    file[i] = static_cast<std::byte>(data[1 + n + i]);
  }
  BLHANDLE h = open_memory(std::move(file));
  if (h == nullptr) {
    return 0;
  }
  handle_entry* const entry = blfx::detail::cabi::registry().find(h);
  check(entry != nullptr);
  session s(h, entry);
  s.run(script, n);
  s.close();
  return 0;
}
