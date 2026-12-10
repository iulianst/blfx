// blfx's hostile inputs as labelled files (tests only): see hostile_corpus.hpp.
//
// Layouts used by many rows (every container stored unless a row says
// otherwise; every CAN message is a clean type-86 object of 56 bytes, so no
// typed decode flags it unless the row asks):
//   three containers: c1 [A 1 ms][B 2 ms], c2 [C 3 ms][D 4 ms], c3 [E 5 ms];
//     the rows damage c2. Strict mode delivers A and B and stops at c2;
//     recovery mode reports c2 once and goes on with E.
//   one container: [A 1 ms][X][S 3 ms][T 4 ms]; the rows damage object X.
//   tail_file.hpp's standard file: 5 data objects, a tail container of two
//     type-115 objects, a final container of the attributes "AB"="C" and
//     "N1"="X1". A refused claim reads all 9 objects as data.
//   seek_file.hpp's indexed file: 200 CAN messages in 1000-byte containers,
//     object 0 at 10 s and object i at (i + 1) ms, an index of 4 entries
//     (objects 0, 50, 100, 150 at their own times); a seek to 120.5 ms lands
//     on object 120 through the index and on object 0 by the exact scan.
#include "hostile_corpus.hpp"

#include "blf_builder.hpp"
#include "metadata_file.hpp"
#include "seek_file.hpp"
#include "tail_file.hpp"
#include "writer_helpers.hpp"

#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/system_time.hpp>
#include <blfx/writer.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <initializer_list>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace blfx::test::hostile {

namespace {

using bytes = std::vector<std::byte>;

constexpr std::uint64_t ms = 1000000;
constexpr std::uint32_t mib = 1u << 20;

// A CAN message (CAN_and_General sec. 3.2; type 86 of 56 bytes, or type 1 of 48)
// at `ns` nanoseconds (flags 2), channel 1, the given DLC and identifier,
// data bytes 0x10..0x17, every other byte zero. The identifier holds no
// 0x4C byte, so no "LOBJ" appears in it.
bytes can(std::uint64_t ns, std::uint8_t dlc = 8, std::uint32_t id = 0x123, std::uint32_t type = 86) {
  object_options o;
  o.timestamp = ns;
  bytes v = make_object(type, type == 1 ? 48 : 56, 1, o);
  std::fill(v.begin() + 32, v.end(), std::byte{0});
  put_le(v, 32, 1, 2);
  put_le(v, 35, dlc, 1);
  put_le(v, 36, id, 4);
  for (std::size_t i = 0; i < 8; ++i) {
    v[40 + i] = static_cast<std::byte>(0x10 + i);
  }
  return v;
}

bytes join(std::initializer_list<bytes> objects) {
  bytes out;
  for (const bytes& o : objects) {
    append(out, o);
  }
  return out;
}

// The three-container layout, c2 written with `middle`.
bytes three_containers(const container_options& middle = {}) {
  blf_builder b;
  b.container(join({can(1 * ms), can(2 * ms)}));
  b.container(join({can(3 * ms), can(4 * ms)}), middle);
  b.container(join({can(5 * ms)}));
  return b.bytes();
}

// The three-container layout with c2 given as raw data (method 2: a zlib
// stream) declaring `declared` bytes.
bytes three_with_zlib_data(bytes data, std::uint32_t declared) {
  container_options o;
  o.method = std::uint16_t{2};
  o.declared_length = declared;
  o.data = std::move(data);
  return three_containers(o);
}

// c2's payload, as the three-container layout holds it.
bytes middle_payload() { return join({can(3 * ms), can(4 * ms)}); }

// The one-container layout around `x`.
bytes around(const bytes& x) {
  blf_builder b;
  b.container(join({can(1 * ms), x, can(3 * ms), can(4 * ms)}));
  return b.bytes();
}

// A test structure (type 118, CAN_and_General sec. 3.34; docs/format-notes.md
// sec. 14): header version 1, flags 2, 2 ms, zero members, the three lengths at
// +48, +52, +56 (those that fit in osz), then `text` from +60 (as far as osz
// reaches).
bytes test_structure(std::size_t osz, std::uint32_t l1, std::uint32_t l2, std::uint32_t l3,
                     const bytes& text = {}) {
  object_options o;
  o.timestamp = 2 * ms;
  bytes v = make_object(118, static_cast<std::uint32_t>(osz), 1, o);
  std::fill(v.begin() + 32, v.end(), std::byte{0});
  const std::uint32_t lengths[] = {l1, l2, l3};
  for (std::size_t j = 0; j < 3; ++j) {
    if (48 + 4 * j + 4 <= osz) {
      put_le(v, 48 + 4 * j, lengths[j], 4);
    }
  }
  for (std::size_t i = 0; i < text.size() && 60 + i < osz; ++i) {
    v[60 + i] = text[i];
  }
  return v;
}

// An application text (type 65, CAN_and_General sec. 3.21) of `osz` bytes,
// source 0, +40 = `length`, text bytes 'a' from +48.
bytes app_text(std::uint32_t osz, std::uint32_t length) {
  object_options o;
  o.timestamp = 2 * ms;
  bytes v = make_object(65, osz, 1, o);
  std::fill(v.begin() + 32, v.end(), std::byte{0});
  put_le(v, 40, length, 4);
  std::fill(v.begin() + 48, v.end(), std::byte{'a'});
  return v;
}

// A variable-length object of type `type` and `osz` bytes (header version 1,
// flags 2, 2 ms), every byte after the header 'a' except the given 4-byte
// length members (offset, value).
bytes variable_object(std::uint32_t type, std::uint32_t osz,
                      std::initializer_list<std::pair<std::size_t, std::uint32_t>> lengths) {
  object_options o;
  o.timestamp = 2 * ms;
  bytes v = make_object(type, osz, 1, o);
  std::fill(v.begin() + 32, v.end(), std::byte{'a'});
  for (const auto& [at, value] : lengths) {
    put_le(v, at, value, 4);
  }
  return v;
}

// The first `n` bytes of `file`.
bytes cut(bytes file, std::size_t n) {
  file.resize(n);
  return file;
}

std::string cxx(int objects, int flagged, const std::string& errors, const std::string& tail = "none",
                const std::string& extra = {}) {
  std::string s = "open=ok;objects=" + std::to_string(objects) + ";flagged=" + std::to_string(flagged) +
                  ";errors=" + errors + ";tail=" + tail;
  return extra.empty() ? s : s + ";" + extra;
}

std::string c_api(int objects, int failed_reads = 0, int failed_skips = 0, const std::string& extra = {}) {
  std::string s = "create=ok;objects=" + std::to_string(objects) + ";failed_reads=" + std::to_string(failed_reads) +
                  ";failed_skips=" + std::to_string(failed_skips);
  return extra.empty() ? s : s + ";" + extra;
}

// An object whose size lies within the cap but runs past the stream: its
// header frames, so the C peek announces it; its read fails and leaves the
// stream at its end, so the skip fails too (format-notes sec. 18, peeking
// and skipping; tests/hostile/cabi_read_hostile_test.cpp).
std::string past_stream_note() {
  return "the class rule expects a C peek of 0 there; format-notes sec. 18 announces an object whose header "
         "frames, then its read and skip fail at the stream's end";
}

// A refused tail claim: its status is flagged, and the tail and final
// regions' objects are read as data after the data region's objects
// (format-notes sec. 15: a refused claim drops nothing).
std::string refused_claim_note() {
  return "the class rule keeps the data unchanged; format-notes sec. 15 reads a refused claim's tail and final "
         "objects as data, nothing dropped";
}

// A seek index entry that fails its checks: entries are checked when a seek
// picks them, so the claim stands (format-notes sec. 16).
std::string lazy_entry_note() {
  return "the class rule flags the tail status; format-notes sec. 16 checks an entry only when a seek picks it, "
         "so the claim stands (valid)";
}

struct row_list {
  std::vector<corpus_row> rows;

  void add(std::string id, std::string cls, std::string ruling, std::string source, std::string c, std::string strict,
           std::string recover, std::function<bytes()> make, std::string note = {}) {
    rows.push_back(corpus_row{std::move(id), std::move(cls), std::move(ruling), std::move(source), std::move(c),
                              std::move(strict), std::move(recover), std::move(note), std::move(make)});
  }
  // A row whose strict and recovery outcomes are the same.
  void same(std::string id, std::string cls, std::string ruling, std::string source, std::string c,
            const std::string& both, std::function<bytes()> make, std::string note = {}) {
    add(std::move(id), std::move(cls), std::move(ruling), std::move(source), std::move(c), both, both,
        std::move(make), std::move(note));
  }
};

// ---- file header unreadable -------------------------------------------

void file_header_rows(row_list& r) {
  const std::string cls = "file_header_unreadable";
  const std::string rule = "errc not_blf/bad_header (blfx/error.hpp); format-notes sec. 2, sec. 5";
  r.same("fh_not_logg", cls, rule, "FileHeaderHostile.NotLogg", "create=fails", "open=not_blf", [] {
    bytes f = three_containers();
    f[3] = std::byte{'X'};
    return f;
  });
  r.same("fh_shorter_than_144", cls, rule, "FileHeaderHostile.ShorterThan144", "create=fails", "open=not_blf",
         [] { return cut(three_containers(), 100); });
  r.same("fh_empty_file", cls, rule, "FileHeaderHostile.ShorterThan144", "create=fails", "open=not_blf",
         [] { return bytes{}; });
  r.same("fh_header_length_128", cls, rule, "FileHeaderHostile.HeaderLength128", "create=fails", "open=bad_header",
         [] {
           bytes f = three_containers();
           put_le(f, 4, 128, 4);
           return f;
         });
  r.same("fh_header_length_past_end", cls, rule, "FileHeaderHostile.HeaderLengthAboveFileSize", "create=fails",
         "open=bad_header", [] {
           bytes f = three_containers();
           put_le(f, 4, f.size() + 1, 4);
           return f;
         });
}

// ---- containers -------------------------------------------------------

void container_rows(row_list& r) {
  const std::string cls = "container_damaged";
  const std::string rule = "format-notes sec. 4, sec. 5 (strict stops; recovery skips the container and reports it); "
                           "README difference 8";
  // c2 refused: strict A, B; recovery A, B, the error, E.
  const auto damaged = [&](std::string id, std::string source, const std::string& code, std::function<bytes()> make,
                           std::string note = {}) {
    r.add(std::move(id), cls, rule, std::move(source), c_api(2), cxx(2, 0, code), cxx(3, 0, code), std::move(make),
          std::move(note));
  };
  damaged("ct_method_3", "ContainerHostile.UnknownMethod", "unsupported_compression", [] {
    container_options o;
    o.method = std::uint16_t{3};
    return three_containers(o);
  });
  damaged("ct_method_ffff", "ContainerHostile.UnknownMethod", "unsupported_compression", [] {
    container_options o;
    o.method = std::uint16_t{0xFFFF};
    return three_containers(o);
  });
  damaged("ct_method_2_on_stored_bytes", "ContainerHostile.Method2OnStoredBytes", "corrupt_container", [] {
    container_options o;
    o.method = std::uint16_t{2};
    return three_containers(o);
  });
  damaged("ct_zlib_byte_flipped", "ContainerHostile.FlippedZlibBytes", "corrupt_container", [] {
    const bytes payload = middle_payload();
    bytes stream = zlib_compress(payload, 6);
    stream[stream.size() / 2] ^= std::byte{0xFF};
    return three_with_zlib_data(stream, static_cast<std::uint32_t>(payload.size()));
  });
  damaged("ct_zlib_adler_flipped", "ContainerHostile.FlippedZlibBytes", "corrupt_container", [] {
    const bytes payload = middle_payload();
    bytes stream = zlib_compress(payload, 6);
    stream.back() ^= std::byte{0xFF};
    return three_with_zlib_data(stream, static_cast<std::uint32_t>(payload.size()));
  });
  damaged("ct_zlib_declared_longer", "ContainerHostile.DeclaredLengthWrong", "corrupt_container", [] {
    const bytes payload = middle_payload();
    return three_with_zlib_data(zlib_compress(payload, 6), static_cast<std::uint32_t>(payload.size() + 100));
  });
  damaged("ct_zlib_nonzero_after_stream", "ContainerHostile.NonZeroAfterStreamEnd", "corrupt_container", [] {
    const bytes payload = middle_payload();
    bytes stream = zlib_compress(payload, 6);
    stream.push_back(std::byte{0});
    stream.push_back(std::byte{1});
    return three_with_zlib_data(stream, static_cast<std::uint32_t>(payload.size()));
  });
  damaged("ct_bad_signature", "ContainerRecovery.CorruptHeaderSkipsToNext", "corrupt_container", [] {
    container_options o;
    o.signature = "LOBX";
    return three_containers(o);
  });
  damaged("ct_type_11", "ContainerRecovery.CorruptHeaderSkipsToNext", "corrupt_container", [] {
    container_options o;
    o.type = 11;
    return three_containers(o);
  });
  damaged("ct_header_size_32", "ContainerRecovery.CorruptHeaderSkipsToNext", "corrupt_container", [] {
    container_options o;
    o.header_size = std::uint16_t{32};
    return three_containers(o);
  });
  damaged("ct_osz_20", "ContainerHostile.OszBelow32", "corrupt_container", [] {
    container_options o;
    o.object_size = 20;
    return three_containers(o);
  });
  // A size past the file's end with a container after it: strict mode reads a
  // cut file, recovery mode searches on (format-notes sec. 5).
  r.add("ct_osz_past_file_end", cls, rule, "ContainerRecovery.OszBeyondDataEndThenGood", c_api(2),
        cxx(2, 0, "truncated"), cxx(3, 0, "corrupt_container"), [] {
          container_options o;
          o.object_size = 0x7FFFFFFF;
          return three_containers(o);
        });
  // A stored payload whose length field is wrong: read, its objects flagged
  // container_length_mismatch (format-notes sec. 4, sec. 5; blfx/object.hpp).
  r.same("ct_stored_length_field_wrong", cls, "format-notes sec. 5 (stored length field wrong: read, flagged)",
         "ContainerHostile.Method0OnZlibBytes", c_api(5), cxx(5, 2, "none", "none", "flags=container_length_mismatch"),
         [] {
           container_options o;
           o.declared_length = 1000;
           return three_containers(o);
         },
         "the class rule makes damaged sizes errors; format-notes sec. 5 reads a stored container whose length "
         "field is wrong and flags its objects");
}

// ---- object framing ---------------------------------------------------

void object_rows(row_list& r) {
  const std::string cls = "object_framing";
  const std::string rule = "format-notes sec. 5, sec. 6 (refused as corrupt; recovery searches on from the next byte)";
  // X refused: strict A; recovery A, the error, S, T.
  const auto refused = [&](std::string id, std::string source, std::function<bytes()> make) {
    r.add(std::move(id), cls, rule, std::move(source), c_api(1), cxx(1, 0, "corrupt_object"),
          cxx(3, 0, "corrupt_object"), std::move(make));
  };
  for (const std::uint32_t osz : {0u, 8u, 15u}) {
    refused("ob_osz_" + std::to_string(osz), "ObjectHostile.Osz" + std::to_string(osz), [osz] {
      bytes x = can(2 * ms);
      put_le(x, 8, osz, 4);
      return around(x);
    });
  }
  refused("ob_bad_signature", "ObjectHostile.BadSignature", [] {
    bytes x = can(2 * ms);
    x[3] = std::byte{'X'};
    return around(x);
  });
  // A size of 52 on a 56-byte object: handed out with 52 bytes (shorter
  // than its type's 56-byte fixed part: fixed_part_short), the next frame 4
  // bytes early refused (format-notes sec. 5).
  r.add("ob_osz_52_on_56", cls, rule, "ObjectHostile.Osz52On56ByteObject", c_api(2), cxx(2, 1, "corrupt_object"),
        cxx(4, 1, "corrupt_object"), [] {
          bytes x = can(2 * ms);
          put_le(x, 8, 52, 4);
          return around(x);
        });
  // A size of 60: X takes S's first 4 bytes (kept as trailing), the next
  // frame is refused; recovery finds T.
  r.add("ob_osz_60_on_56", cls, rule, "ObjectHostile.Osz60On56ByteObject", c_api(2), cxx(2, 0, "corrupt_object"),
        cxx(3, 0, "corrupt_object"), [] {
          bytes x = can(2 * ms);
          put_le(x, 8, 60, 4);
          return around(x);
        });
  // A size within the cap that runs past the stream: strict reads a cut
  // file; recovery searches inside it and finds S (format-notes sec. 5).
  r.add("ob_osz_200000_past_stream", cls, rule, "ObjectHostile.Osz200000", c_api(1, 1, 1), cxx(1, 0, "truncated"),
        cxx(3, 0, "corrupt_object"), [] {
          bytes x = can(2 * ms);
          put_le(x, 8, 200000, 4);
          return around(x);
        },
        past_stream_note());
  // A type-10 object inside the stream is an ordinary object (README
  // difference 2; format-notes sec. 5).
  r.same("ob_type_10_in_stream", cls, "README difference 2; format-notes sec. 5", "ObjectHostile.TypeChangedTo200",
         c_api(4), cxx(4, 0, "none"), [] {
           bytes x = can(2 * ms);
           put_le(x, 12, 10, 4);
           return around(x);
         });
  // Header version 7: ignored for framing (format-notes sec. 5, sec. 6), flagged
  // header_mismatch (blfx/object.hpp).
  r.same("ob_header_version_7", cls, "format-notes sec. 5, sec. 6 (header size and version ignored for framing)",
         "ObjectHostile.HeaderSizeAndVersionIgnoredForFraming", c_api(4), cxx(4, 1, "none", "none", "flags=header_mismatch"),
         [] {
           bytes x = can(2 * ms);
           put_le(x, 6, 7, 2);
           return around(x);
         },
         "the class rule makes header version/size framing errors; format-notes sec. 5, sec. 6 ignore them for framing");
}

// ---- caps and bombs ---------------------------------------------------

void cap_rows(row_list& r) {
  {
    const std::string cls = "object_size_cap";
    const std::string rule = "blfx/options.hpp max_object_size (64 MiB); format-notes sec. 5 (refused before anything is sized from it)";
    for (const std::uint32_t osz : {64 * mib + 1, 0x7FFFFFFFu, 0xFFFFFFFFu}) {
      std::ostringstream id;
      id << "cap_object_osz_0x" << std::hex << osz;
      r.add(id.str(), cls, rule, "ObjectHostile.OszAboveCap", c_api(1), cxx(1, 0, "corrupt_object"),
            cxx(3, 0, "corrupt_object"), [osz] {
              bytes x = can(2 * ms);
              put_le(x, 8, osz, 4);
              return around(x);
            });
    }
    // Exactly at the cap: within it, so a cut file in strict mode.
    r.add("cap_object_osz_at_cap_past_stream", cls, rule + "; at the cap: a cut file", "ObjectHostile.OszAboveCap",
          c_api(1, 1, 1), cxx(1, 0, "truncated"), cxx(3, 0, "corrupt_object"), [] {
            bytes x = can(2 * ms);
            put_le(x, 8, 64 * mib, 4);
            return around(x);
          },
          past_stream_note());
  }
  {
    const std::string cls = "container_payload_cap";
    const std::string rule = "blfx/options.hpp max_container_payload (16 MiB); format-notes sec. 4";
    // A zlib container whose stream really holds 16 MiB + 1 bytes.
    r.add("cap_container_declared_16mib_plus_1", cls, rule, "ContainerHostile.DeclaredLengthAboveCap", c_api(2),
          cxx(2, 0, "corrupt_container"), cxx(3, 0, "corrupt_container"), [] {
            container_options o;
            o.data = zlib_compress(bytes(16 * mib + 1), 9);
            o.method = std::uint16_t{2};
            o.declared_length = 16 * mib + 1;
            return three_containers(o);
          });
    r.add("cap_container_declared_0xffffffff", cls, rule, "ContainerHostile.DeclaredLengthWrong", c_api(2),
          cxx(2, 0, "corrupt_container"), cxx(3, 0, "corrupt_container"),
          [] { return three_with_zlib_data(zlib_compress(middle_payload(), 6), 0xFFFFFFFFu); });
    // At the cap exactly: one object of 16 MiB (type 200, no typed form)
    // in a zlib container declaring 16 MiB: read.
    r.same("cap_container_at_cap", "well_formed", rule + "; at the cap: read", "ContainerHostile.StoredPayloadAboveCap",
           c_api(4), cxx(4, 0, "none"), [] {
             container_options o;
             o.level = 9;
             blf_builder b;
             b.container(join({can(1 * ms), can(2 * ms)}));
             b.container(make_object(200, 16 * mib, 1), o);
             b.container(join({can(5 * ms)}));
             return b.bytes();
           });
  }
  {
    const std::string cls = "decompression_bomb";
    const std::string rule = "format-notes sec. 4 (a stream must inflate to exactly its declared length)";
    r.add("bomb_declared_4096_inflates_4mib", cls, rule, "ContainerHostile.DeclaredLengthWrong", c_api(2),
          cxx(2, 0, "corrupt_container"), cxx(3, 0, "corrupt_container"),
          [] { return three_with_zlib_data(zlib_compress(bytes(4 * mib), 9), 4096); });
    r.add("bomb_declared_16mib_inflates_64mib", cls, rule, "ContainerHostile.DeclaredLengthWrong", c_api(2),
          cxx(2, 0, "corrupt_container"), cxx(3, 0, "corrupt_container"),
          [] { return three_with_zlib_data(zlib_compress(bytes(64 * mib), 9), 16 * mib); });
    r.add("bomb_declared_short_by_one", cls, rule, "ContainerHostile.DeclaredLengthWrong", c_api(2),
          cxx(2, 0, "corrupt_container"), cxx(3, 0, "corrupt_container"), [] {
            const bytes payload = middle_payload();
            return three_with_zlib_data(zlib_compress(payload, 6), static_cast<std::uint32_t>(payload.size() - 1));
          });
    // The tail container inflates past its declared length: the claim is
    // refused (bad_tail_container) and the file read as data, the tail
    // container then refused as a damaged container (format-notes sec. 15).
    r.add("bomb_tail_container", cls, rule + "; format-notes sec. 15 (a refused claim reads the whole file)",
          "TailHostile.TailZlibInflatesPastDeclaredLength", c_api(5), cxx(5, 0, "corrupt_container",
          "bad_tail_container"), cxx(7, 0, "corrupt_container", "bad_tail_container"), [] {
            const tail_file plain;
            bytes stream = join({plain.tail[0], plain.tail[1]});
            const auto declared = static_cast<std::uint32_t>(stream.size());
            stream.resize(stream.size() + mib);
            tail_file_options o;
            o.tail_container.method = std::uint16_t{2};
            o.tail_container.declared_length = declared;
            o.tail_container.data = zlib_compress(stream, 9);
            return tail_file(o).bytes();
          },
          refused_claim_note());
  }
}

// ---- variable lengths, maxima, wide units -----------------------------

void variable_rows(row_list& r) {
  {
    const std::string cls = "variable_length";
    const std::string rule = "README difference 13 (C: read 0, object pending, skip works); "
                             "blfx/visit.hpp (C++: typed decode refused or flagged)";
    // Strict and recovery: A, X, S and T delivered, X flagged; C: X read 0, skipped.
    const auto malformed = [&](std::string id, std::string source, std::function<bytes()> make) {
      r.same(std::move(id), cls, rule, std::move(source), c_api(3, 1, 0), cxx(4, 1, "none"), std::move(make));
    };
    malformed("var_118_fixed_part_short_40", "WideHostile.Osz32to59FixedPartShort",
              [] { return around(test_structure(40, 0, 0, 0)); });
    malformed("var_118_lengths_past_object", "WideHostile.NeitherWidthFits",
              [] { return around(test_structure(80, 10, 10, 10)); });
    malformed("var_118_lengths_all_ones", "WideHostile.LengthMembersAllOnes",
              [] { return around(test_structure(60, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu)); });
    malformed("var_118_product_wraps", "WideHostile.ProductOverflow",
              [] { return around(test_structure(60, 0x80000000u, 0, 0)); });
    malformed("var_118_neither_width_fits", "WideHostile.NeitherWidthFits",
              [] { return around(test_structure(63, 1, 0, 0)); });
    malformed("var_65_length_past_object", "CabiReadPtrHostile (type 65, README difference 13)",
              [] { return around(app_text(60, 20)); });
    // Environment variable (type 9; name and data lengths at +32, +36),
    // system variable (72; +48, +52) and event comment (92; +36): lengths
    // reaching past the object (format-notes sec. 12.1).
    malformed("var_9_lengths_past_object", "EnvVarHostile.LengthMembersSumPast4GiB",
              [] { return around(variable_object(9, 64, {{32, 10}, {36, 10}})); });
    malformed("var_72_lengths_past_object", "SysVarHostile.LengthMembersSumPast4GiB",
              [] { return around(variable_object(72, 80, {{48, 10}, {52, 10}})); });
    malformed("var_92_length_past_object", "objects_general_var_hostile_test (event comment)",
              [] { return around(variable_object(92, 56, {{36, 20}})); });
  }
  {
    const std::string cls = "over_maximum";
    const std::string rule = "blfx/object.hpp exceeds_documented_max (accepted and flagged; C accepts)";
    for (const std::uint8_t dlc : {std::uint8_t{9}, std::uint8_t{15}, std::uint8_t{255}}) {
      r.same("om_can86_dlc_" + std::to_string(dlc), cls, rule, "CAN DLC follow-up (objects_can_test)", c_api(4),
             cxx(4, 1, "none"), [dlc] { return around(can(2 * ms, dlc)); });
    }
    r.same("om_can1_dlc_15", cls, rule, "CAN DLC follow-up (objects_can_test)", c_api(4), cxx(4, 1, "none"),
           [] { return around(can(2 * ms, 15, 0x123, 1)); });
  }
  {
    const std::string cls = "invalid_wide_units";
    const std::string rule = "format-notes sec. 14, sec. 18 (U+FFFD per invalid unit when widths are converted)";
    // Width 2: an unpaired high surrogate as the name (one unit), "A" as the
    // text: 60 + 2 x 2 = 64 bytes.
    r.same("wide_utf16_unpaired_surrogate", cls, rule, "WideHostile / wide_text_test", c_api(4, 0, 0, "wide=q31@2"),
           cxx(4, 0, "none", "none", "wide=fffd"), [] {
             const bytes text = utf16_bytes(std::u16string_view(u"\xD800" u"A", 2));
             return around(test_structure(64, 0, 1, 1, text));
           });
    // Width 4: 0x110000 (above U+10FFFF) as the name, "A" as the text: 60 +
    // 4 x 2 = 68 bytes.
    r.same("wide_utf32_above_10ffff", cls, rule, "WideHostile / wide_text_test", c_api(4, 0, 0, "wide=q31@4"),
           cxx(4, 0, "none", "none", "wide=fffd"), [] {
             const bytes text = utf32_bytes(std::u32string_view(U"\U0010FFFF" U"A", 2));
             bytes v = test_structure(68, 0, 1, 1, text);
             put_le(v, 60, 0x110000, 4);
             return around(v);
           });
    // Width 4: a surrogate value as a unit.
    r.same("wide_utf32_surrogate_unit", cls, rule, "WideHostile / wide_text_test", c_api(4, 0, 0, "wide=q31@4"),
           cxx(4, 0, "none", "none", "wide=fffd"), [] {
             const bytes text = utf32_bytes(std::u32string_view(U"BA", 2));
             bytes v = test_structure(68, 0, 1, 1, text);
             put_le(v, 60, 0xDC00, 4);
             return around(v);
           });
  }
}

// ---- truncation ---------------------------------------------------------

void truncation_rows(row_list& r) {
  {
    const std::string cls = "truncated_or_unclosed";
    const std::string rule = "README difference 1; format-notes sec. 5 (every object before the cut container, then truncated)";
    // The three-container layout: header 144, c1 at 144 (osz 144), c2 at 288 (osz 144), c3 at 432 (osz 88),
    // 520 bytes in all.
    r.same("tr_cut_inside_last_container", cls, rule, "ContainerHostile.CutAtEveryLength", c_api(4),
           cxx(4, 0, "truncated"), [] { return cut(three_containers(), 432 + 50); });
    r.same("tr_cut_inside_middle_container", cls, rule, "ContainerHostile.CutAtEveryLength", c_api(2),
           cxx(2, 0, "truncated"), [] { return cut(three_containers(), 288 + 76); });
    r.same("tr_cut_inside_container_header", cls, rule, "ContainerHostile.CutAtEveryLength", c_api(4),
           cxx(4, 0, "truncated"), [] { return cut(three_containers(), 432 + 20); });
    r.same("tr_cut_inside_zlib_container", cls, rule, "ContainerHostile.CutAtEveryLength", c_api(2),
           cxx(2, 0, "truncated"), [] {
             container_options o;
             o.level = 6;
             const bytes f = three_containers(o);
             return cut(f, 288 + 40);
           });
    // Never closed, the last container's pad missing (format-notes sec. 5):
    // every object read, no error. c3 is a zlib container given zero bytes
    // after its stream so that its size is 2 mod 4, with no pad.
    r.same("tr_unclosed_last_pad_missing", cls, "format-notes sec. 5 (missing pad bytes accepted at the file's end)",
           "ContainerHostile.CutAtEveryLength", c_api(5), cxx(5, 0, "none"), [] {
             blf_builder b;
             b.container(join({can(1 * ms), can(2 * ms)}));
             b.container(join({can(3 * ms), can(4 * ms)}));
             const bytes payload = join({can(5 * ms)});
             const std::size_t stream = zlib_compress(payload, 6).size();
             container_options o;
             o.level = 6;
             o.after_data.assign((2 + 8 - (32 + stream) % 4) % 4, std::byte{0});
             o.pad = 0;
             b.container(payload, o);
             return b.bytes();
           });
  }
  {
    const std::string cls = "truncated_at_container_boundary";
    // An unclosed file (0x10 = 0, no tail) cut after c2: a normal end.
    r.same("tb_unclosed_cut_after_c2", cls, "README difference 1; format-notes sec. 5 (a cut at a container boundary is a normal end)",
           "ContainerHostile.CutAtEveryLength", c_api(4), cxx(4, 0, "none"),
           [] { return cut(three_containers(), 432); });
    // A closed file (0x10 the full size, a tail claimed at 0x48) cut after
    // its second data container: the claim lies outside the file, which the
    // tail check reports (offset_out_of_range, format-notes sec. 15 check 3),
    // and the data is read to its end with no error.
    r.same("tb_closed_cut_before_tail", cls,
           "format-notes sec. 15 check 3 (offset_out_of_range is the report); chosen unattended",
           "TailHostile.TailRemovedHeaderUnchanged", c_api(5), cxx(5, 0, "none", "offset_out_of_range"),
           [] {
             const tail_file f;
             return cut(f.bytes(), 488);
           },
           "chosen unattended: the class rule's truncation report where the tail says more follows is the tail "
           "status offset_out_of_range (format-notes sec. 15 check 3); next() reports no error");
  }
}

// ---- the closing tail and the seek index --------------------------------

std::string standard_attrs() { return "attrs=AB:C|N1:X1"; }

void tail_rows(row_list& r) {
  const std::string cls = "tail_damaged";
  const std::string rule = "format-notes sec. 15 (a refused claim reads the whole file, nothing dropped); "
                           "blfx/file_info.hpp tail_status";
  r.same("tail_standard_valid", "well_formed", "format-notes sec. 15", "TailHostile (tail_file.hpp's standard file)",
         c_api(5, 0, 0, "attr_count=2;" + standard_attrs()), cxx(5, 0, "none", "valid", standard_attrs()),
         [] { return tail_file().bytes(); });
  // The claim refused: data (5), the tail's type-115 objects (2) and the
  // attributes (2) read as data; no attribute listed.
  const auto refused = [&](std::string id, std::string source, const std::string& status, int objects,
                           std::function<bytes()> make) {
    r.same(std::move(id), cls, rule, std::move(source), c_api(objects, 0, 0, "attr_count=0"),
           cxx(objects, 0, "none", status, "attrs=-"), std::move(make), refused_claim_note());
  };
  refused("tail_offset_mid_container", "TailHostile.TailOffsetMidContainerNotABoundary", "not_a_boundary", 9, [] {
    tail_file f;
    f.builder.put_u64(0x48, 488 + 8);
    return f.bytes();
  });
  refused("tail_offset_past_file", "TailHostile.TailOffsetBeyondFileEnd", "offset_out_of_range", 9, [] {
    tail_file f;
    f.builder.put_u64(0x48, 788 + 100);
    return f.bytes();
  });
  refused("tail_offset_below_header", "TailHostile.TailOffsetBelowHeaderLength", "offset_out_of_range", 9, [] {
    tail_file f;
    f.builder.put_u64(0x48, 100);
    return f.bytes();
  });
  refused("tail_version_field_4010599", "TailHostile.VersionFieldBelowThreshold", "version_too_old", 9, [] {
    tail_file f;
    f.builder.put_u32(0x08, 4010599);
    return f.bytes();
  });
  refused("tail_container_holds_can", "TailHostile.TailContainerHoldsOtherType", "bad_tail_container", 8, [] {
    tail_file_options o;
    o.tail_payload = can(6 * ms);
    return tail_file(o).bytes();
  });
  refused("tail_final_holds_can", "TailHostile.FinalContainerHoldsOtherType", "bad_final_container", 8, [] {
    tail_file_options o;
    o.final_payload = can(6 * ms);
    return tail_file(o).bytes();
  });
  refused("tail_sizes_mismatch", "TailHostile.SizesMatchNeitherCase", "size_mismatch", 9, [] {
    tail_file f;
    f.builder.put_u32(0x54, 152 + 4);
    return f.bytes();
  });

  // The seek index (format-notes sec. 16; README difference 18). Object i is
  // at (i + 1) ms, object 0 at 10 s: the exact scan for 120.5 ms lands on
  // object 0 (10 s); a start at entry 2 (object 100), the entry before the
  // first entry at or after the target, lands on object 120 (121 ms).
  const std::string seek_rule = "format-notes sec. 16 (an entry failing its checks is never used; one that passes "
                                "is followed as written); README difference 18";
  const auto indexed = [](const std::function<void(std::vector<index_point>&, const indexed_file&)>& edit) {
    std::vector<bytes> data;
    for (std::size_t i = 0; i < 200; ++i) {
      data.push_back(can(i == 0 ? 10000 * ms : (i + 1) * ms));
    }
    indexed_file f(std::move(data), 1000, 0);
    std::vector<index_point> entries;
    for (std::size_t i = 0; i < 200; i += 50) {
      entries.push_back(f.point(i, (i + 1) * ms));
    }
    if (edit) {
      edit(entries, f);
    }
    f.close({index_object(entries), tail_v1_object()});
    return f.bytes();
  };
  const std::string exact = "seek_exact=ns:10000000000";
  const auto lands = [](const char* ns) { return std::string("seek=ns:") + ns; };
  r.same("seek_index_honest", "well_formed", seek_rule, "SeekHostile.BaseFileUsesIndex",
         c_api(200, 0, 0, lands("121000000")), cxx(200, 0, "none", "valid", lands("121000000") + ";" + exact),
         [indexed] { return indexed({}); });
  // Entry 2 refused by its checks: the seek scans from the first object.
  r.same("seek_entry_outside_file", cls, seek_rule, "SeekHostile.IndexEntriesOutsideFile",
         c_api(200, 0, 0, lands("10000000000")), cxx(200, 0, "none", "valid", lands("10000000000") + ";" + exact),
         [indexed] {
           return indexed([](std::vector<index_point>& e, const indexed_file&) { e[2].container_offset = 0; });
         },
         lazy_entry_note());
  r.same("seek_entry_at_non_boundary", cls, seek_rule, "SeekHostile.AtNonBoundaries",
         c_api(200, 0, 0, lands("10000000000")), cxx(200, 0, "none", "valid", lands("10000000000") + ";" + exact),
         [indexed] {
           return indexed([](std::vector<index_point>& e, const indexed_file&) { e[2].container_offset += 1; });
         },
         lazy_entry_note());
  r.same("seek_entry_past_payload", cls, seek_rule, "SeekHostile.ObjectOffsetBeyondPayload",
         c_api(200, 0, 0, lands("10000000000")), cxx(200, 0, "none", "valid", lands("10000000000") + ";" + exact),
         [indexed] {
           return indexed([](std::vector<index_point>& e, const indexed_file&) { e[2].object_offset = 4096; });
         },
         lazy_entry_note());
  // Entry 2 names object 130 (131 ms): it passes its checks and is followed.
  r.same("seek_entry_names_other_object", cls, seek_rule, "SeekHostile.ReadableWrongObjectIsFollowed",
         c_api(200, 0, 0, lands("131000000")), cxx(200, 0, "none", "valid", lands("131000000") + ";" + exact),
         [indexed] {
           return indexed([](std::vector<index_point>& e, const indexed_file& f) {
             e[2].container_offset = f.container_of.at(130);
             e[2].object_offset = f.offset_in.at(130);
           });
         },
         "the class rule seeks a damaged index as a scan; format-notes sec. 16 and reader.hpp follow an entry that "
         "passes its checks as written, so one naming another readable object lands there");
}

// ---- closing tails blfx writes, regions, attributes (format-notes sec. 15) ------

bytes written(const std::function<void(writer&)>& calls, int level = 0) {
  writer_options o;
  o.compression_level = level;
  o.measurement_start = system_time{2026, 12, 4, 10, 9, 8, 7, 6};
  sink_writer w = make_sink_writer(o);
  calls(*w);
  if (!w->close()) {
    throw std::runtime_error("hostile corpus: a writer row failed to close");
  }
  return w.bytes();
}

void write_object(writer& w, const bytes& object) {
  auto v = object_view::from_bytes(object);
  if (!v || !w.write(v.value())) {
    throw std::runtime_error("hostile corpus: a writer row failed to write an object");
  }
}

void set_attribute(writer& w, std::u16string_view name, std::u16string_view value) {
  if (!w.set_comment_attribute(name, value)) {
    throw std::runtime_error("hostile corpus: a writer row failed to set an attribute");
  }
}

void write_document(writer& w, const bytes& doc, std::uint8_t type) {
  if (!w.write_metadata(std::span<const std::byte>(doc), type)) {
    throw std::runtime_error("hostile corpus: a writer row failed to write a document");
  }
}

// An attribute object (tail_file.hpp's attribute_object) of `name` and
// `value` in 2-byte units, or 4-byte units when `wide4`.
bytes attribute(std::u16string_view name, std::u16string_view value, bool wide4 = false) {
  std::u16string t(name);
  t.push_back(u'\0');
  t.append(value);
  t.push_back(u'\0');
  if (!wide4) {
    return attribute_object(utf16_bytes(t));
  }
  return attribute_object(utf32_bytes(std::u32string(t.begin(), t.end())));
}

// tail_file's standard file with `attributes` as its final container (each
// padded by osz mod 4).
bytes with_final(const std::vector<bytes>& attributes) {
  bytes payload;
  for (const bytes& a : attributes) {
    append(payload, a, a.size() % 4);
  }
  tail_file_options o;
  o.final_payload = payload;
  return tail_file(o).bytes();
}

void written_rows(row_list& r) {
  const std::string cls = "well_formed";
  // Attributes as blfx writes them: one object per name, the last value
  // set wins, listed by the names' UTF-16 code units (format-notes sec. 15),
  // an empty name and value included.
  {
    const std::string attrs = "attrs=:|Alpha:a2|Mid:m|N1:V1|Name2:Value-2|Zeta:z|b:";
    r.same("t4_written_attributes", cls, "format-notes sec. 15 (one per name, last wins, sorted by UTF-16 units)",
           "writer_attributes_test", c_api(3, 0, 0, "attr_count=7;" + attrs), cxx(3, 0, "none", "valid", attrs), [] {
             return written([](writer& w) {
               write_object(w, can(1 * ms));
               set_attribute(w, u"Zeta", u"z");
               set_attribute(w, u"Alpha", u"a1");
               set_attribute(w, u"Mid", u"m");
               write_object(w, can(2 * ms));
               set_attribute(w, u"Alpha", u"a2");
               set_attribute(w, u"N1", u"V1");
               set_attribute(w, u"Name2", u"Value-2");
               set_attribute(w, u"b", u"");
               set_attribute(w, u"", u"");
               write_object(w, can(3 * ms));
             });
           });
  }
  {
    const std::string attrs = "attrs=1:1v|A:Av|Ab:Abv|B:Bv|_:_v|a:av|ab:abv|b:bv";
    r.same("t4_written_attribute_order", cls, "format-notes sec. 15 (names b B a A _ 1 ab Ab)",
           "writer_attributes_test", c_api(1, 0, 0, "attr_count=8;" + attrs), cxx(1, 0, "none", "valid", attrs), [] {
             return written([](writer& w) {
               write_object(w, can(1 * ms));
               for (const std::u16string_view n : {u"b", u"B", u"a", u"A", u"_", u"1", u"ab", u"Ab"}) {
                 set_attribute(w, n, std::u16string(n) + u"v");
               }
             });
           });
  }
  // Documents as blfx writes them (format-notes sec. 15): the tail's
  // version-1 list names each; the chunks (1 + 1 + 3) are data objects.
  r.same("t4_written_documents", cls, "format-notes sec. 15", "writer_tail_test / metadata_write_test",
         c_api(7, 0, 0, "docs=23:1|17:129|5000:2"),
         cxx(7, 0, "none", "valid", "docs=23:1|17:129|5000:2;doc_error=none"), [] {
           return written([](writer& w) {
             write_object(w, can(1 * ms));
             write_document(w, doc_text(23, 1), 1);
             write_document(w, doc_text(17, 2), 0x81);
             write_document(w, doc_text(5000, 3), 2);
             write_object(w, can(2 * ms));
           });
         });
  // 125 documents: the split version-1 form (124 + 1; format-notes sec. 15).
  r.same("t4_written_125_documents", cls, "format-notes sec. 15 (split form, 124 + 125-entry objects)", "metadata_write_test",
         c_api(126, 0, 0, "doc_count=125"), cxx(126, 0, "none", "valid", "doc_count=125;doc_error=none"), [] {
           return written([](writer& w) {
             write_object(w, can(1 * ms));
             for (std::uint32_t i = 0; i < 125; ++i) {
               write_document(w, doc_text(8, i + 1), 1);
             }
           });
         });
  // Attributes and documents at level 6 (blfx's zlib: bytes differ between
  // zlib and zlib-ng builds; the outcome does not).
  r.same("t4_written_level_6", cls, "format-notes sec. 15 (bytes depend on blfx's zlib)",
         "writer_tail_test",
         c_api(3, 0, 0, "attr_count=2;attrs=N1:V1|Name2:Value-2;docs=23:1"),
         cxx(3, 0, "none", "valid", "attrs=N1:V1|Name2:Value-2;docs=23:1;doc_error=none"),
         [] {
           return written(
               [](writer& w) {
                 write_object(w, can(1 * ms));
                 write_document(w, doc_text(23, 1), 1);
                 write_object(w, can(2 * ms));
                 set_attribute(w, u"Name2", u"Value-2");
                 set_attribute(w, u"N1", u"V1");
               },
               6);
         });

  // Regions of several containers (format-notes sec. 15).
  const std::string region_rule = "format-notes sec. 15 (each region walked strictly; a walk that does not land is "
                                  "refused and the file read as data)";
  r.same("t4_multi_container_regions", cls, region_rule, "TailHostile (regions of several containers)",
         c_api(5, 0, 0, "attr_count=2;" + standard_attrs()), cxx(5, 0, "none", "valid", standard_attrs()), [] {
           tail_file_options o;
           region_options t;
           t.pieces = {40, 40};  // 40, 40, 36
           o.tail_region = t;
           region_options f;
           f.pieces = {50, 1};  // 50, 1, 69
           f.levels = {0, 6, 0};
           o.final_region = f;
           return tail_file(o).bytes();
         });
  const auto region_refused = [&](std::string id, std::string source, const std::string& status,
                                  std::function<bytes()> make) {
    r.same(std::move(id), "tail_damaged", region_rule, std::move(source), c_api(9, 0, 0, "attr_count=0"),
           cxx(9, 0, "none", status, "attrs=-"), std::move(make), refused_claim_note());
  };
  region_refused("t4_region_missing_pad", "TailHostile.RegionMissingPad", "bad_tail_container", [] {
    tail_file_options o;
    region_options t;
    t.pieces = {41};  // osz 73: one pad byte, left out
    t.unpadded = 0;
    o.tail_region = t;
    return tail_file(o).bytes();
  });
  region_refused("t4_region_trailing_zeros", "TailHostile.RegionTrailingZeros", "bad_final_container", [] {
    tail_file_options o;
    region_options f;
    f.trailing_zeros = 8;
    o.final_region = f;
    return tail_file(o).bytes();
  });
  region_refused("t4_region_last_pad_missing", "TailHostile.RegionLastPadMissing", "bad_final_container", [] {
    tail_file_options o;
    region_options f;
    f.pieces = {61};  // 61 (osz 93, padded), 59 (osz 91, its pad left out)
    f.unpadded = 1;
    o.final_region = f;
    return tail_file(o).bytes();
  });
  // 0x50 = 0, the file cut at 0x48: refused, the data read (format-notes sec. 15).
  r.same("t4_empty_tail_region", "tail_damaged", region_rule, "TailHostile.EmptyTailRegion",
         c_api(5, 0, 0, "attr_count=0"), cxx(5, 0, "none", "bad_tail_container", "attrs=-"), [] {
           tail_file f;
           f.builder.set_tail_pointers(488, 0, 0);
           f.builder.put_u64(0x10, 488);
           return cut(f.bytes(), 488);
         });
}

void attribute_rows(row_list& r) {
  const std::string cls = "comment_attributes";
  const std::string rule = "format-notes sec. 15 (sorted by UTF-16 units, the later of one name wins, malformed last)";
  r.same("attr_reversed_order", cls, rule, "attribute_order_test / format-notes sec. 15",
         c_api(5, 0, 0, "attr_count=3;attrs=Alpha:1|Mid:2|Zeta:3"),
         cxx(5, 0, "none", "valid", "attrs=Alpha:1|Mid:2|Zeta:3"),
         [] { return with_final({attribute(u"Zeta", u"3"), attribute(u"Mid", u"2"), attribute(u"Alpha", u"1")}); });
  r.same("attr_duplicate_later_wins", cls, rule, "format-notes sec. 15 (two objects of one name)",
         c_api(5, 0, 0, "attr_count=2;attrs=AB:C|N1:Y2"), cxx(5, 0, "none", "valid", "attrs=AB:C|N1:Y2"), [] {
           return with_final({attribute(u"N1", u"X1"), attribute(u"AB", u"C"), attribute(u"N1", u"Y2")});
         });
  r.same("attr_mixed_widths_one_key", cls, rule + "; a 4-byte name compared as its UTF-16 form",
         "format-notes sec. 15 (widths 2 and 4 mixed)", c_api(5, 0, 0, "attr_count=1;attrs=N1:B"),
         cxx(5, 0, "none", "valid", "attrs=N1:B"),
         [] { return with_final({attribute(u"N1", u"A"), attribute(u"N1", u"B", true)}); });
  // A text without its terminators is malformed: listed after the others
  // (blfx/reader.hpp comment_attribute).
  r.same("attr_malformed_listed_last", cls, rule, "TailHostile.AttributeWithoutTerminators",
         c_api(5, 0, 0, "attr_count=2"), cxx(5, 0, "none", "valid", "attrs=AB:C|#malformed"), [] {
           return with_final({attribute_object(utf16_bytes(u"ZZ")), attribute(u"AB", u"C")});
         });
}

// ---- metadata documents (format-notes sec. 15) ---------------------------

void metadata_rows(row_list& r) {
  const std::string cls = "metadata";
  // The entry checks (format-notes sec. 15): each hostile entry delivers nothing,
  // the good one its document each time it is named.
  r.same("meta_entry_checks", cls, "format-notes sec. 15 (checks 1, 3, 4, 5, 6; duplicates delivered twice)",
         "MetadataHostile.EntryChecks", c_api(5, 0, 0, "docs=20:1|20:1"),
         cxx(5, 0, "none", "valid", "docs=20:1|20:1;doc_error=none"), [] {
           const bytes g = doc_text(20, 1);
           const bytes t20 = doc_text(20, 4);
           object_run c1;
           const std::size_t at_g = c1.add_document(g, 1);
           chunk_fields source0;
           source0.source = 0;
           const std::size_t at_source0 = c1.add(chunk(t20, 1, 20, source0));
           chunk_fields zero;
           zero.length = 0;
           zero.info = 0u | (1u << 24);
           const std::size_t at_zero = c1.add(chunk(t20, 1, 20, zero));
           c1.add(can(2 * ms));
           metadata_file f;
           f.add(join({can(1 * ms)}));
           const std::uint64_t k1 = f.add(c1.bytes());
           const auto u = [](std::size_t v) { return static_cast<std::uint32_t>(v); };
           f.close(std::vector<entry_place>{{100, 0},
                                            {k1, u(at_g + 4)},
                                            {k1, u(at_source0)},
                                            {k1, u(at_zero)},
                                            {k1, u(c1.size() + 1)},
                                            {k1, u(at_g)},
                                            {k1, u(at_g)}});
           return f.bytes();
         });
  // A chain whose second chunk is a CAN object: not delivered; the next
  // document still is (format-notes sec. 15).
  r.same("meta_chain_second_chunk_can", cls, "format-notes sec. 15 (a next object failing the checks: not delivered)",
         "MetadataHostile.ChainBrokenByOtherObject", c_api(4, 0, 0, "docs=30:2"),
         cxx(4, 0, "none", "valid", "docs=30:2;doc_error=none"), [] {
           const bytes d = doc_text(3000, 5);
           object_run c1;
           const std::size_t at_d = c1.add(document_chunks(d, 1).front());
           c1.add(can(2 * ms));
           const std::size_t at_g = c1.add_document(doc_text(30, 6), 2);
           c1.add(can(3 * ms));
           metadata_file f;
           const std::uint64_t k1 = f.add(c1.bytes());
           f.close(std::vector<entry_place>{{k1, static_cast<std::uint32_t>(at_d)},
                                            {k1, static_cast<std::uint32_t>(at_g)}});
           return f.bytes();
         });
  // Chunks whose type bytes differ: delivered with the last chunk's type,
  // flagged malformed in C++ (C has no flag; format-notes sec. 15).
  r.add("meta_chain_types_differ", cls, "format-notes sec. 15 (delivered with the last type; C++ flags malformed)",
        "MetadataHostile.ChainBounds", c_api(2, 0, 0, "docs=3000:2"),
        cxx(2, 0, "none", "valid", "docs=3000:2!;doc_error=none"),
        cxx(2, 0, "none", "valid", "docs=3000:2!;doc_error=none"), [] {
          const bytes d = doc_text(3000, 7);
          auto chunks = document_chunks(d, 1);
          put_le(chunks[1], 39, 2, 1);  // +36's type byte of the second chunk
          object_run c1;
          const std::size_t at = c1.add(chunks[0]);
          c1.add(chunks[1]);
          metadata_file f;
          const std::uint64_t k1 = f.add(c1.bytes());
          f.close(std::vector<entry_place>{{k1, static_cast<std::uint32_t>(at)}});
          return f.bytes();
        });
  // The first version-1 object's @14 claims one entry more than it holds:
  // n = min(claimed, room) (format-notes sec. 15).
  r.same("meta_v1_count_above_room", cls, "format-notes sec. 15 (n = min(claimed, room))",
         "MetadataHostile.VersionOneCount", c_api(2, 0, 0, "docs=12:1"),
         cxx(2, 0, "none", "valid", "docs=12:1;doc_error=none"), [] {
           object_run c1;
           c1.add(can(1 * ms));
           const std::size_t at = c1.add_document(doc_text(12, 8), 1);
           metadata_file f;
           const std::uint64_t k1 = f.add(c1.bytes());
           const entry_place e[] = {{k1, static_cast<std::uint32_t>(at)}};
           bytes t;
           append(t, empty_index_object());
           append(t, list_object(e, true, static_cast<std::uint16_t>(12 + 16 * 2)));
           f.close_with(t);
           return f.bytes();
         });
  // @14 claims none: an empty list, so leading-run mode; the data starts
  // with a CAN message, so nothing is delivered (format-notes sec. 15).
  r.same("meta_v1_count_zero_leading_can", cls, "format-notes sec. 15 (leading-run mode)",
         "MetadataHostile.VersionOneCount", c_api(2, 0, 0, "docs=-"), cxx(2, 0, "none", "valid", "docs=-;doc_error=none"),
         [] {
           object_run c1;
           c1.add(can(1 * ms));
           const std::size_t at = c1.add_document(doc_text(12, 8), 1);
           metadata_file f;
           const std::uint64_t k1 = f.add(c1.bytes());
           const entry_place e[] = {{k1, static_cast<std::uint32_t>(at)}};
           bytes t;
           append(t, empty_index_object());
           append(t, list_object(e, true, std::uint16_t{12}));
           f.close_with(t);
           return f.bytes();
         });
  // No tail: the leading run of type-65 objects; source 2 starts a
  // document, another source is skipped, the first other type stops it
  // (format-notes sec. 15).
  r.same("meta_leading_run_no_tail", cls, "format-notes sec. 15 (leading-run mode)", "MetadataHostile (leading-run rows)",
         c_api(5, 0, 0, "docs=10:1|11:2"), cxx(5, 0, "none", "none", "docs=10:1|11:2;doc_error=none"), [] {
           object_run c1;
           c1.add_document(doc_text(10, 9), 1);
           chunk_fields source0;
           source0.source = 0;
           c1.add(chunk(doc_text(9, 10), 1, 9, source0));
           c1.add_document(doc_text(11, 11), 2);
           c1.add(can(1 * ms));
           c1.add_document(doc_text(12, 12), 3);
           metadata_file f;
           f.add(c1.bytes());
           return f.bytes();
         });
  // End-of-container entries (format-notes sec. 15):
  // [10 CAN][flush][doc 10 B][CAN]: (A, 560) is used, (A, 561) refused.
  r.same("meta_end_of_container_entry", cls, "format-notes sec. 15 (equal is an end-of-container entry)",
         "MetadataHostile (end-of-container document file)", c_api(12, 0, 0, "docs=10:1"),
         cxx(12, 0, "none", "valid", "docs=10:1;doc_error=none"), [] {
           object_run a;
           for (std::uint64_t i = 0; i < 10; ++i) {
             a.add(can((i + 1) * ms));
           }
           object_run b;
           b.add_document(doc_text(10, 13), 1);
           b.add(can(11 * ms));
           metadata_file f;
           const std::uint64_t ka = f.add(a.bytes());
           f.add(b.bytes());
           f.close(std::vector<entry_place>{{ka, 561}, {ka, 560}});
           return f.bytes();
         });
  // A damaged container between two documents: each entry is framed on its
  // own, both delivered; the data read stops (strict) or skips (recovery).
  r.add("meta_damaged_container_between", cls, "format-notes sec. 15 (entries framed on their own); format-notes sec. 5",
        "MetadataHostile.DamageMidFile", c_api(1, 0, 0, "docs=10:1|11:2"),
        cxx(1, 0, "unsupported_compression", "valid", "docs=10:1|11:2;doc_error=none"),
        cxx(2, 0, "unsupported_compression", "valid", "docs=10:1|11:2;doc_error=none"), [] {
          object_run c1;
          const std::size_t at_a = c1.add_document(doc_text(10, 14), 1);
          object_run c3;
          const std::size_t at_b = c3.add_document(doc_text(11, 15), 2);
          metadata_file f;
          const std::uint64_t k1 = f.add(c1.bytes());
          container_options bad;
          bad.method = std::uint16_t{3};
          f.add(join({can(2 * ms)}), bad);
          const std::uint64_t k3 = f.add(c3.bytes());
          f.close(std::vector<entry_place>{{k1, static_cast<std::uint32_t>(at_a)},
                                           {k3, static_cast<std::uint32_t>(at_b)}});
          return f.bytes();
        });
}

row_list build() {
  row_list r;
  r.same("ctl_three_containers", "well_formed", "format-notes sec. 4 to sec. 7", "the layout the container rows damage",
         c_api(5), cxx(5, 0, "none"), [] { return three_containers(); });
  r.same("ctl_one_container", "well_formed", "format-notes sec. 4 to sec. 7", "the layout the object rows damage", c_api(4),
         cxx(4, 0, "none"), [] { return around(can(2 * ms)); });
  file_header_rows(r);
  container_rows(r);
  object_rows(r);
  cap_rows(r);
  variable_rows(r);
  truncation_rows(r);
  tail_rows(r);
  written_rows(r);
  attribute_rows(r);
  metadata_rows(r);
  return r;
}

std::vector<std::string> split(const std::string& line, char sep) {
  std::vector<std::string> out;
  std::string cur;
  for (const char c : line) {
    if (c == sep) {
      out.push_back(cur);
      cur.clear();
    } else {
      cur.push_back(c);
    }
  }
  out.push_back(cur);
  return out;
}

void check_field(const std::string& id, const std::string& value) {
  for (const char c : value) {
    if (c == '\t' || c == '\n' || c == '\r' || static_cast<unsigned char>(c) >= 0x80) {
      throw std::runtime_error("hostile corpus: row " + id + " holds a tab, a line end or a non-ASCII byte");
    }
  }
}

}  // namespace

const std::vector<std::string>& defect_classes() {
  static const std::vector<std::string> classes{"file_header_unreadable",
                                                "container_damaged",
                                                "object_framing",
                                                "object_size_cap",
                                                "container_payload_cap",
                                                "decompression_bomb",
                                                "variable_length",
                                                "over_maximum",
                                                "invalid_wide_units",
                                                "truncated_or_unclosed",
                                                "truncated_at_container_boundary",
                                                "tail_damaged",
                                                "well_formed",
                                                "metadata",
                                                "comment_attributes"};
  return classes;
}

const std::vector<corpus_row>& rows() {
  static const std::vector<corpus_row> all = build().rows;
  return all;
}

std::size_t write_corpus(const std::filesystem::path& dir, const std::function<bool(const corpus_row&)>& select) {
  std::filesystem::create_directories(dir);
  std::ostringstream manifest;
  manifest << "id\tfile\tdefect_class\tc\tstrict\trecover\truling\tsource\tnote\n";
  std::set<std::string> ids;
  std::size_t count = 0;
  for (const corpus_row& row : rows()) {
    if (!ids.insert(row.id).second) {
      throw std::runtime_error("hostile corpus: row id " + row.id + " given twice");
    }
    if (select && !select(row)) {
      continue;
    }
    ++count;
    const std::string file = row.id + ".blf";
    for (const std::string* f : {&row.id, &row.defect_class, &row.c, &row.strict, &row.recover, &row.ruling,
                                 &row.source, &row.note}) {
      check_field(row.id, *f);
    }
    const bytes b = row.make();
    std::ofstream out(dir / file, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
    out.close();
    if (!out) {
      throw std::runtime_error("hostile corpus: cannot write " + (dir / file).string());
    }
    manifest << row.id << '\t' << file << '\t' << row.defect_class << '\t' << row.c << '\t' << row.strict << '\t'
             << row.recover << '\t' << row.ruling << '\t' << row.source << '\t' << row.note << '\n';
  }
  std::ofstream out(dir / "manifest.tsv", std::ios::binary | std::ios::trunc);
  const std::string text = manifest.str();
  out.write(text.data(), static_cast<std::streamsize>(text.size()));
  out.close();
  if (!out) {
    throw std::runtime_error("hostile corpus: cannot write " + (dir / "manifest.tsv").string());
  }
  return count;
}

std::vector<manifest_row> read_manifest(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);
  if (!in) {
    throw std::runtime_error("hostile corpus: cannot read " + file.string());
  }
  std::vector<manifest_row> out;
  std::string line;
  bool header = true;
  while (std::getline(in, line)) {
    const auto f = split(line, '\t');
    if (f.size() != 9) {
      throw std::runtime_error("hostile corpus: a manifest line has " + std::to_string(f.size()) + " fields");
    }
    if (header) {
      header = false;
      continue;
    }
    out.push_back(manifest_row{f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8]});
  }
  return out;
}

std::map<std::string, std::string> parse_outcome(std::string_view tokens) {
  std::map<std::string, std::string> out;
  for (const std::string& t : split(std::string(tokens), ';')) {
    const auto eq = t.find('=');
    if (eq == std::string::npos || eq == 0) {
      throw std::runtime_error("hostile corpus: outcome token without a key: " + t);
    }
    if (!out.emplace(t.substr(0, eq), t.substr(eq + 1)).second) {
      throw std::runtime_error("hostile corpus: outcome key given twice: " + t);
    }
  }
  return out;
}

}  // namespace blfx::test::hostile
