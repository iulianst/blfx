// fuzz_writer: the input (fuzz_support.hpp's write layout) is a script of
// writer calls on a writer over a memory sink: objects written as their
// bytes (write(object_view)) or through their typed struct (write(T), the
// struct's encode_with), container and file flushes, compression levels,
// the header values, comment attributes and metadata documents. The
// options byte gives the writer's options: the compression level (its low
// 4 bits, modulo 10), 4-byte wide text (bit 4), the compact CAN FD 64 form
// (bit 5), and a version field below 4010600 (bit 6: no closing tail).
//
// It asserts, with __builtin_trap() so that libFuzzer reports the input:
// - every flush, compression level, application and start time call
//   succeeds (an attribute or metadata document may be refused: only an
//   accepted one is expected back); an object of a type no row knows, with
//   the signature and clear of the time offset rule (fuzz_support.hpp), is
//   accepted; a typed write is accepted whenever the struct's encode_to()
//   makes an object clear of that rule;
// then, the writer closed and the file read back from memory:
// - the close succeeds (a memory sink never fails);
// - the file opens, strictly, and its closing tail claim is `valid` (none
//   when the version field is below 4010600);
// - the header's object count, and the writer's statistics after the
//   close, are the number of objects the writer accepted (each metadata
//   document's chunks included);
// - a strict read returns exactly the accepted objects, in order, and ends
//   cleanly: an object written as its bytes comes back byte for byte, a
//   typed write as the struct's own encode_to() makes it with the writer's
//   options, and a metadata chunk as a type-65 object;
// - the metadata documents read back are the ones accepted, in order,
//   byte for byte, with their type bytes (not compared when none was
//   written and the first object is a type-65 object the caller wrote,
//   which a leading run reads as documents, metadata.hpp);
// - the comment attributes read back are the ones accepted, one per name
//   (the last value), in order of the names' UTF-16 units: at 2-byte width
//   the units as given, at 4-byte width the same text.
#include "types/type_table.hpp"

#include "fuzz_support.hpp"

#include <blfx/file_info.hpp>
#include <blfx/io.hpp>
#include <blfx/metadata.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>
#include <blfx/visit.hpp>
#include <blfx/writer.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using blfx::fuzz::check;
namespace wi = blfx::fuzz::write_input;

// A sink writing into a memory_sink the caller keeps, so that the bytes
// outlive the writer.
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

// One object the writer accepted, as a strict read must return it.
struct expected_object {
  std::vector<std::byte> bytes;  // its bytes; empty for a metadata chunk
  bool metadata_chunk = false;   // a type-65 chunk of a metadata document
};

struct expected_document {
  std::vector<std::byte> data;
  std::uint8_t type = 0;
};

constexpr std::size_t metadata_chunk = 2048;
// The largest typed encoding asked for: a decode of an object of at most
// write_max_object bytes encodes to at most twice that (texts from 2 to 4
// bytes a unit).
constexpr std::uint64_t max_encoded = wi::write_max_object * 4;

class session {
public:
  explicit session(std::uint8_t options_byte) {
    options_.compression_level = (options_byte & 0x0F) % 10;
    options_.wide_char_width = (options_byte & 0x10) != 0 ? 4 : 2;
    options_.can_fd_form = (options_byte & 0x20) != 0 ? blfx::fd64_form::compact : blfx::fd64_form::full;
    if ((options_byte & 0x40) != 0) {
      options_.version_field = 4010599;
    }
    encode_.wide_char_width = options_.wide_char_width;
    encode_.can_fd_form = options_.can_fd_form;
    auto made = blfx::writer::create(std::make_unique<forwarding_sink>(bytes_), options_);
    check(made.has_value());
    writer_.emplace(std::move(made).value());
  }

  void run(wi::cursor& in) {
    while (in.left() != 0) {
      const std::uint8_t control = in.byte();
      const unsigned arg = control >> 3u;
      switch (control & 7u) {
        case wi::op_object:
        case wi::op_object_then_flush: {
          const std::vector<std::byte> o = in.object();
          if (o.empty()) {
            return;
          }
          write_bytes(o);
          if ((control & 7u) == wi::op_object_then_flush) {
            check(w().flush(blfx::flush_mode::container).has_value());
          }
          break;
        }
        case wi::op_typed: {
          const std::vector<std::byte> o = in.object();
          if (o.empty()) {
            return;
          }
          if (!write_typed(o)) {
            write_bytes(o);
          }
          break;
        }
        case wi::op_flush:
          check(w().flush(static_cast<blfx::flush_mode>(arg & 3u)).has_value());
          break;
        case wi::op_level:
          check(w().set_compression_level(static_cast<int>(arg)).has_value());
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

  // Closes the writer and checks the file it wrote.
  void finish() {
    check(w().close().has_value());
    const blfx::file_info stats = w().statistics();
    check(stats.closed);
    check(stats.object_count == objects_.size());
    std::vector<std::byte> file(bytes_.bytes().begin(), bytes_.bytes().end());
    writer_.reset();
    read_back(std::move(file));
  }

private:
  blfx::writer& w() { return *writer_; }

  void write_bytes(const std::vector<std::byte>& o) {
    auto view = blfx::object_view::from_bytes(o);
    if (!view) {
      return;  // not an object (its signature, say): nothing to write
    }
    const std::uint32_t type = view.value().type();
    const bool written = w().write(view.value()).has_value();
    check(written || !wi::must_accept_unknown(o, blfx::detail::find_type(type) != nullptr));
    if (written) {
      caller_object(type);
      objects_.push_back({o, false});
    }
  }

  // Writes the typed struct `o` decodes to; false when it decodes to none.
  bool write_typed(const std::vector<std::byte>& o) {
    auto view = blfx::object_view::from_bytes(o);
    if (!view) {
      return false;
    }
    bool typed = false;
    blfx::visit(view.value(), [&](const auto& v) {
      using V = std::remove_cvref_t<decltype(v)>;
      if constexpr (!std::is_same_v<V, blfx::object_view>) {
        typed = true;
        // What the writer must write: the struct's own encoding with the
        // writer's options (writer.hpp: the bytes written are the same).
        std::vector<std::byte> want;
        bool encoded = false;
        const auto size = v.encoded_size(encode_);
        if (size && size.value() <= max_encoded) {
          want.assign(static_cast<std::size_t>(size.value()), std::byte{0});
          encoded = v.encode_to(want, encode_).has_value();
        }
        if (size && size.value() > max_encoded) {
          return;  // never asked of a decode of a bounded object
        }
        // An encoding encode_to() makes must be written, unless the time
        // offset rule may refuse it.
        const bool written = w().write(v).has_value();
        check(written || !encoded || !wi::clear_of_time_rule(want));
        if (written) {
          check(encoded);
          caller_object(view.value().type());
          objects_.push_back({std::move(want), false});
        }
      }
    });
    return typed;
  }

  // Notes an object the caller wrote (before it is listed in objects_).
  void caller_object(std::uint32_t type) {
    if (objects_.empty()) {
      first_caller_65_ = type == 65;
    }
  }

  void header(wi::cursor& in, unsigned arg) {
    switch (arg & 3u) {
      case 0: {
        const auto a = in.take(4);
        std::uint8_t v[4] = {};
        std::memcpy(v, a.data(), a.size());
        check(w().set_application(v[0], v[1], v[2], v[3]).has_value());
        break;
      }
      case 1:
        check(w().set_measurement_start(time_of(in)).has_value());
        break;
      case 2: {
        const blfx::system_time t = time_of(in);
        const auto ns = static_cast<std::uint32_t>(in.number(4));
        const std::uint8_t zone = in.byte();
        const auto offset = static_cast<std::int16_t>(static_cast<std::uint16_t>(in.number(2)));
        std::optional<blfx::time_zone_info> z;
        if ((zone & 1u) != 0) {
          z = blfx::time_zone_info{offset, (zone & 2u) != 0};
        }
        check(w().set_measurement_start(t, ns, z).has_value());
        break;
      }
      default:
        check(w().set_compression_level(static_cast<int>(arg >> 2u)).has_value());
        break;
    }
  }

  static blfx::system_time time_of(wi::cursor& in) {
    blfx::system_time t{};
    for (std::uint16_t* f : {&t.year, &t.month, &t.day_of_week, &t.day, &t.hour, &t.minute, &t.second,
                             &t.millisecond}) {
      *f = static_cast<std::uint16_t>(in.number(2));
    }
    return t;
  }

  void attribute(wi::cursor& in) {
    const std::uint8_t lengths = in.byte();
    const std::vector<std::uint16_t> name_units = in.units(lengths & 0x0Fu);
    const std::vector<std::uint16_t> value_units = in.units(lengths >> 4u);
    const std::u16string name(name_units.begin(), name_units.end());
    const std::u16string value(value_units.begin(), value_units.end());
    if (w().set_comment_attribute(name, value)) {
      attributes_[name] = value;
    }
  }

  void metadata(wi::cursor& in) {
    const auto length = static_cast<std::size_t>(in.number(2));
    const std::uint8_t type = in.byte();
    const auto s = in.take(length);
    std::vector<std::byte> data(s.size());
    if (!data.empty()) {
      std::memcpy(data.data(), s.data(), s.size());
    }
    if (w().write_metadata(std::span<const std::byte>(data), type)) {
      check(!data.empty());
      for (std::size_t at = 0; at < data.size(); at += metadata_chunk) {
        objects_.push_back({{}, true});
      }
      documents_.push_back({std::move(data), type});
    }
  }

  void read_back(std::vector<std::byte> file) {
    const bool tail = options_.version_field >= 4010600;
    // The metadata documents, through their own source over the same bytes.
    // With none written the enumeration reads a leading run (metadata.hpp):
    // documents only when the first object is type 65, here one the caller
    // wrote, whose documents are not modelled. Otherwise the entries (or an
    // empty run) give exactly the documents written: a chain the writer
    // wrote ends at its last chunk (+36 equal to +40), so an object after
    // it joins none.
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
    auto opened = blfx::reader::open(blfx::make_memory_source(std::move(file)));
    check(opened.has_value());
    blfx::reader r = std::move(opened).value();
    check(r.info().tail == (tail ? blfx::tail_status::valid : blfx::tail_status::none));
    check(r.info().object_count == objects_.size());
    // The comment attributes, one per name in order of the names' units.
    const auto& listed = r.tail().comment_attributes();
    check(listed.size() == attributes_.size());
    std::size_t k = 0;
    for (const auto& [name, value] : attributes_) {
      const blfx::comment_attribute& a = listed[k++];
      check(!a.malformed && a.width == options_.wide_char_width);
      if (a.width == 2) {
        check(a.name.size() == name.size() * 2 && a.value.size() == value.size() * 2);
        check(name.empty() || std::memcmp(a.name.data(), name.data(), a.name.size()) == 0);
        check(value.empty() || std::memcmp(a.value.data(), value.data(), a.value.size()) == 0);
      } else {
        check(a.name_utf16() == name && a.value_utf16() == value);
      }
    }
    // Every accepted object, in order, then a clean end.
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
      if (want.metadata_chunk) {
        check(v.type() == 65);
      } else {
        const std::span<const std::byte> got = v.bytes();
        check(got.size() == want.bytes.size() && std::memcmp(got.data(), want.bytes.data(), got.size()) == 0);
      }
    }
    check(i == objects_.size());
  }

  blfx::writer_options options_;
  blfx::encode_options encode_;
  blfx::memory_sink bytes_;
  std::optional<blfx::writer> writer_;
  std::vector<expected_object> objects_;
  std::vector<expected_document> documents_;
  std::map<std::u16string, std::u16string> attributes_;
  bool first_caller_65_ = false;  // the first object accepted is the caller's, of type 65
};

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  if (size < 1) {
    return 0;
  }
  wi::cursor in(data + 1, size - 1);
  session s(data[0]);
  s.run(in);
  s.finish();
  return 0;
}
