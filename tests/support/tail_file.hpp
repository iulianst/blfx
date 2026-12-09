// Synthetic closed BLF files with a closing tail, for the tail tests (tests
// only; docs/format-notes.md §15). Built by the hand assembler, never by
// blfx's writer, which writes no tail. The tail and final regions may be
// cut into several containers (tail_file_options::tail_region,
// final_region); the standard file below has one container each.
//
// The standard file, every container stored (level 0), so each offset below
// is worked by hand:
//   0x000  header, 144 bytes, version field 5050600
//   0x090  data container A (144): three CAN messages (type 86, 56 bytes),
//          payload 168, osz 200, no pad; ends at 344
//   0x158  data container B (344): two CAN messages, payload 112, osz 144,
//          no pad; ends at 488
//   0x1E8  tail container (488): a type-115 object of 56 bytes (object
//          version 0) and one of 60 bytes (object version 1), unpadded,
//          payload 116, osz 148, no pad; ends at 636. 0x50 = 148
//   0x27C  final container (636): two comment attributes (type 65, padded
//          by osz mod 4): "N1" = "X1" in UTF-16 (text 12 bytes, osz 60, no
//          pad) and "AB" = "C" in UTF-16 (text 10 bytes, osz 58, 2 pad
//          bytes); payload 120, osz 152, no pad; ends at 788. 0x54 = 152
//   file size 788; 0x48 = 488; 0x10 = 788
#ifndef BLFX_TESTS_SUPPORT_TAIL_FILE_HPP
#define BLFX_TESTS_SUPPORT_TAIL_FILE_HPP

#include "blf_builder.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace blfx::test {

// The little-endian bytes of a UTF-16 or UTF-32 text.
inline std::vector<std::byte> utf16_bytes(std::u16string_view s) {
  std::vector<std::byte> out;
  for (const char16_t c : s) {
    out.push_back(static_cast<std::byte>(c & 0xFF));
    out.push_back(static_cast<std::byte>((c >> 8) & 0xFF));
  }
  return out;
}

inline std::vector<std::byte> utf32_bytes(std::u32string_view s) {
  std::vector<std::byte> out;
  for (const char32_t c : s) {
    for (int i = 0; i < 4; ++i) {
      out.push_back(static_cast<std::byte>((static_cast<std::uint32_t>(c) >> (8 * i)) & 0xFF));
    }
  }
  return out;
}

// A comment attribute as the reference library stores it: a type-65
// object with header version 1, flags 0, timestamp 0, source 0 (+32),
// reserved 0 (+36), the text length (+40, the text's byte count unless
// given), four unspecified bytes (+44: B9 55 00 00), then the text from +48.
// Its size is 48 + the text's bytes.
inline std::vector<std::byte> attribute_object(std::span<const std::byte> text,
                                               std::optional<std::uint32_t> text_length = std::nullopt) {
  object_options o;
  o.flags = 0;
  o.timestamp = 0;
  auto obj = make_object(65, static_cast<std::uint32_t>(48 + text.size()), 1, o);
  const std::uint32_t len = text_length.value_or(static_cast<std::uint32_t>(text.size()));
  for (std::size_t i = 32; i < 48; ++i) {
    obj[i] = std::byte{0};
  }
  for (int i = 0; i < 4; ++i) {
    obj[40 + static_cast<std::size_t>(i)] = static_cast<std::byte>((len >> (8 * i)) & 0xFF);
  }
  obj[44] = std::byte{0xB9};
  obj[45] = std::byte{0x55};
  for (std::size_t i = 0; i < text.size(); ++i) {
    obj[48 + i] = text[i];
  }
  return obj;
}

struct tail_file_options {
  std::optional<std::vector<std::byte>> tail_payload;   // instead of the two type-115 objects
  container_options tail_container;
  // The tail region cut into several containers as given (instead of the
  // one tail container; tail_container is then not used).
  std::optional<region_options> tail_region;
  bool with_final = true;                                // false: no final container (0x54 = 0)
  std::optional<std::vector<std::byte>> final_payload;  // instead of the two attributes
  container_options final_container;
  std::optional<region_options> final_region;  // as tail_region, for the final region
  // An object put at the end of data container B (with no pad: callers
  // pass an unpadded type), shifting every offset after it.
  std::vector<std::byte> extra_data_object;
};

struct tail_file {
  std::vector<std::vector<std::byte>> data;        // the objects in the data containers, in order
  std::vector<std::vector<std::byte>> tail;        // the tail container's objects
  std::vector<std::vector<std::byte>> attributes;  // the final container's objects
  blf_builder builder;

  explicit tail_file(const tail_file_options& o = {}) {
    for (std::uint32_t i = 0; i < 5; ++i) {
      object_options oo;
      oo.timestamp = (i + 1) * 1000000ull;
      data.push_back(make_object(86, 56, i + 1, oo));
    }
    std::vector<std::byte> a;
    std::vector<std::byte> b;
    for (int i = 0; i < 3; ++i) {
      append(a, data[static_cast<std::size_t>(i)]);
    }
    append(b, data[3]);
    append(b, data[4]);
    if (!o.extra_data_object.empty()) {
      data.push_back(o.extra_data_object);
      append(b, o.extra_data_object);
    }
    builder.container(a);
    builder.container(b);

    object_options t;
    t.object_version = 0;
    tail.push_back(make_object(115, 56, 7, t));
    t.object_version = 1;
    tail.push_back(make_object(115, 60, 8, t));
    std::vector<std::byte> tp;
    append(tp, tail[0]);
    append(tp, tail[1]);
    if (o.tail_region) {
      builder.add_tail_region(o.tail_payload ? *o.tail_payload : tp, *o.tail_region);
    } else {
      builder.add_tail_container(o.tail_payload ? *o.tail_payload : tp, o.tail_container);
    }

    if (o.with_final) {
      attributes.push_back(attribute_object(utf16_bytes(std::u16string_view(u"N1\0X1\0", 6))));
      attributes.push_back(attribute_object(utf16_bytes(std::u16string_view(u"AB\0C\0", 5))));
      std::vector<std::byte> fp;
      append(fp, attributes[0]);     // osz 60: no pad
      append(fp, attributes[1], 2);  // osz 58: 2 pad bytes
      if (o.final_region) {
        builder.add_final_region(o.final_payload ? *o.final_payload : fp, *o.final_region);
      } else {
        builder.add_final_container(o.final_payload ? *o.final_payload : fp, o.final_container);
      }
    }
    builder.set_tail_pointers();
  }

  const std::vector<std::byte>& bytes() const noexcept { return builder.bytes(); }
};

}  // namespace blfx::test

#endif
