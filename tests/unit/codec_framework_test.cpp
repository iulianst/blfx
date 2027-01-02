// The typed-decode framework (docs/format-notes.md §9, §11), through a
// synthetic typed struct defined here: a version-1 header, then u8 at 32,
// u16 at 34, u32 at 36, u64 at 40, the u32 length of part a at 48 and the
// u16 length of part b at 52, two zero bytes, and the parts from 56. Every
// expected byte image is written out by hand below.
#include "blf_builder.hpp"
#include "failing_sink.hpp"
#include "tail_file.hpp"
#include "writer_helpers.hpp"

#include "format/object_stream.hpp"
#include "types/codec_common.hpp"
#include "types/type_table.hpp"

#include <blfx/endian.hpp>
#include <blfx/file_info.hpp>
#include <blfx/io.hpp>
#include <blfx/object.hpp>
#include <blfx/options.hpp>
#include <blfx/reader.hpp>
#include <blfx/visit.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace {

namespace d = blfx::detail;
using blfx::errc;
using blfx::object_flags;

constexpr std::uint32_t synthetic_number = 200;  // a number blfx has no row for
constexpr d::type_row synthetic_row{synthetic_number, "", 1, 32, 56, 0, 0, false, d::layout_kind::variable, 2, ""};
constexpr std::array<d::variable_part_row, 2> synthetic_parts{{
    {"a", 48, 4, 1, 0, 0},
    {"b", 52, 2, 1, 0, 0},
}};

std::optional<std::span<const std::byte>> as_span(const std::vector<std::byte>& v) {
  return std::span<const std::byte>{v.data(), v.size()};
}

struct synthetic {
  static constexpr blfx::object_type type = static_cast<blfx::object_type>(synthetic_number);
  static constexpr std::uint32_t disk_fixed_size = 56;

  blfx::object_header header;
  std::optional<std::uint8_t> m_u8;    // +32
  std::optional<std::uint16_t> m_u16;  // +34
  std::optional<std::uint32_t> m_u32;  // +36
  std::optional<std::uint64_t> m_u64;  // +40
  std::optional<std::uint32_t> len_a;  // +48
  std::optional<std::uint16_t> len_b;  // +52
  std::optional<std::span<const std::byte>> part_a;
  std::optional<std::span<const std::byte>> part_b;
  std::span<const std::byte> trailing;
  object_flags anomalies = object_flags::none;

  static blfx::result<synthetic> decode(blfx::object_view view) {
    synthetic s;
    auto begun = d::begin_decode(view, synthetic_row, s.header);
    if (!begun) {
      return d::error_result<synthetic>(std::move(begun).error());
    }
    const d::typed_object& t = begun.value();
    s.m_u8 = d::member<std::uint8_t>(t, 32);
    s.m_u16 = d::member<std::uint16_t>(t, 34);
    s.m_u32 = d::member<std::uint32_t>(t, 36);
    s.m_u64 = d::member<std::uint64_t>(t, 40);
    s.len_a = d::member<std::uint32_t>(t, 48);
    s.len_b = d::member<std::uint16_t>(t, 52);
    auto parts = d::take_parts(t, disk_fixed_size, std::span<const d::variable_part_row>{synthetic_parts});
    if (!parts) {
      return d::error_result<synthetic>(std::move(parts).error());
    }
    s.part_a = parts.value().parts[0];
    s.part_b = parts.value().parts[1];
    s.trailing = parts.value().trailing;
    s.anomalies = t.anomalies | parts.value().anomalies;
    return s;
  }

  std::array<std::span<const std::byte>, 2> spans() const {
    return {part_a.value_or(std::span<const std::byte>{}), part_b.value_or(std::span<const std::byte>{})};
  }

  // Byte parts: copied as they are, one length unit per byte.
  std::array<d::part_plan, 2> plans() const {
    const auto p = spans();
    return {d::part_plan{p[0], 1, 1, p[0].size()}, d::part_plan{p[1], 1, 1, p[1].size()}};
  }

  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const {
    const auto p = spans();
    auto widths = d::check_length_widths(synthetic_parts, plans());
    if (!widths) {
      return d::error_result<std::uint64_t>(std::move(widths).error());
    }
    const std::array<std::uint64_t, 3> sizes{p[0].size(), p[1].size(), trailing.size()};
    return d::encoded_object_size(disk_fixed_size, sizes);
  }

  blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options& options) const {
    auto size = encoded_size(options);
    if (!size) {
      return d::error_result<void>(std::move(size).error());
    }
    if (out.size() < size.value()) {
      return d::output_room_error(out.size(), size.value());
    }
    const auto osz = static_cast<std::uint32_t>(size.value());
    const std::span<std::byte> o = out.first(osz);
    d::write_header(o, synthetic_row, synthetic_number, osz, header);
    (void)blfx::store_le<std::uint8_t>(o, 32, m_u8.value_or(0));
    (void)blfx::store_le<std::uint16_t>(o, 34, m_u16.value_or(0));
    (void)blfx::store_le<std::uint32_t>(o, 36, m_u32.value_or(0));
    (void)blfx::store_le<std::uint64_t>(o, 40, m_u64.value_or(0));
    // The struct's own length members; write_parts() must replace them.
    (void)blfx::store_le<std::uint32_t>(o, 48, len_a.value_or(0));
    (void)blfx::store_le<std::uint16_t>(o, 52, len_b.value_or(0));
    const auto p = spans();
    d::write_parts(o, disk_fixed_size, synthetic_parts, plans());
    d::put_bytes(o, std::uint64_t{disk_fixed_size} + p[0].size() + p[1].size(), trailing);
    return {};
  }
};

// A struct for a MOST type (33, header version 2): the header only.
struct most_like {
  static constexpr blfx::object_type type = blfx::object_type::most_pkt2;
  blfx::object_header header;
  object_flags anomalies = object_flags::none;
  static blfx::result<most_like> decode(blfx::object_view view) {
    blfx::object_header header;
    auto begun = d::begin_decode(view, *d::find_type(33), header);
    if (!begun) {
      return d::error_result<most_like>(std::move(begun).error());
    }
    return most_like{header, begun.value().anomalies};
  }
};

void put(std::vector<std::byte>& v, std::size_t at, std::uint64_t value, int width) {
  for (int i = 0; i < width; ++i) {
    v.at(at + static_cast<std::size_t>(i)) = static_cast<std::byte>((value >> (8 * i)) & 0xFF);
  }
}

// The synthetic object written out by hand: header (flags 2, client index
// 0x1234, object version 0x5678, timestamp 0x1122334455), members 0xA1,
// 0xB2B3, 0xC4C5C6C7, 0xD8D9DADBDCDDDEDF, lengths `la` and `lb`, then
// `bytes_a` and `bytes_b` bytes of parts A0.. and B0.., then `extra`
// trailing bytes E0..; the whole cut to `cut` bytes when given (the size
// field still says the cut size).
std::vector<std::byte> hand_image(std::uint32_t la, std::uint16_t lb, std::size_t bytes_a, std::size_t bytes_b,
                                  std::size_t extra = 0, std::optional<std::size_t> cut = std::nullopt) {
  std::vector<std::byte> v(56 + bytes_a + bytes_b + extra, std::byte{0});
  v[0] = std::byte{'L'};
  v[1] = std::byte{'O'};
  v[2] = std::byte{'B'};
  v[3] = std::byte{'J'};
  put(v, 4, 32, 2);
  put(v, 6, 1, 2);
  put(v, 12, synthetic_number, 4);
  put(v, 16, 2, 4);
  put(v, 20, 0x1234, 2);
  put(v, 22, 0x5678, 2);
  put(v, 24, 0x1122334455, 8);
  put(v, 32, 0xA1, 1);
  put(v, 34, 0xB2B3, 2);
  put(v, 36, 0xC4C5C6C7, 4);
  put(v, 40, 0xD8D9DADBDCDDDEDF, 8);
  put(v, 48, la, 4);
  put(v, 52, lb, 2);
  std::size_t at = 56;
  for (std::size_t i = 0; i < bytes_a; ++i) {
    v[at++] = static_cast<std::byte>(0xA0 + i);
  }
  for (std::size_t i = 0; i < bytes_b; ++i) {
    v[at++] = static_cast<std::byte>(0xB0 + i);
  }
  for (std::size_t i = 0; i < extra; ++i) {
    v[at++] = static_cast<std::byte>(0xE0 + i);
  }
  if (cut) {
    v.resize(*cut);
  }
  put(v, 8, v.size(), 4);
  return v;
}

std::vector<std::byte> bytes_of(std::span<const std::byte> s) { return {s.begin(), s.end()}; }
std::vector<std::byte> seq(std::uint8_t first, std::size_t n) {
  std::vector<std::byte> v(n);
  for (std::size_t i = 0; i < n; ++i) {
    v[i] = static_cast<std::byte>(first + i);
  }
  return v;
}

blfx::object_view view_of(const std::vector<std::byte>& bytes) {
  auto v = blfx::object_view::from_bytes(bytes);
  if (!v) {
    throw std::runtime_error(v.error().message);
  }
  return v.value();
}

std::vector<std::byte> encode(const synthetic& s) {
  auto size = s.encoded_size({});
  EXPECT_TRUE(size.has_value());
  std::vector<std::byte> out(static_cast<std::size_t>(size.value_or(0)));
  auto r = s.encode_to(out, {});
  EXPECT_TRUE(r.has_value());
  return out;
}

}  // namespace

// The whole object: every member and both parts, as written by hand.
TEST(CodecFramework, DecodeHandImage) {
  const auto image = hand_image(3, 5, 3, 5);
  ASSERT_EQ(image.size(), 64u);
  auto s = blfx::decode<synthetic>(view_of(image));
  ASSERT_TRUE(s.has_value()) << s.error().message;
  const synthetic& v = s.value();
  EXPECT_EQ(v.header.flags, 2u);
  EXPECT_EQ(v.header.client_index_or_static_size, 0x1234u);
  EXPECT_EQ(v.header.object_version, 0x5678u);
  EXPECT_EQ(v.header.timestamp, 0x1122334455u);
  EXPECT_EQ(v.m_u8, std::optional<std::uint8_t>{0xA1});
  EXPECT_EQ(v.m_u16, std::optional<std::uint16_t>{0xB2B3});
  EXPECT_EQ(v.m_u32, std::optional<std::uint32_t>{0xC4C5C6C7u});
  EXPECT_EQ(v.m_u64, std::optional<std::uint64_t>{0xD8D9DADBDCDDDEDFu});
  EXPECT_EQ(v.len_a, std::optional<std::uint32_t>{3});
  EXPECT_EQ(v.len_b, std::optional<std::uint16_t>{5});
  ASSERT_TRUE(v.part_a && v.part_b);
  EXPECT_EQ(bytes_of(*v.part_a), seq(0xA0, 3));
  EXPECT_EQ(bytes_of(*v.part_b), seq(0xB0, 5));
  EXPECT_TRUE(v.trailing.empty());
  EXPECT_EQ(v.anomalies, object_flags::none);
  // Canonical input re-encodes byte for byte.
  EXPECT_EQ(encode(v), image);
}

// A member that straddles osz is absent; the ones before it are present.
// osz 44: the u64 at 40..47 straddles it.
TEST(CodecFramework, MemberStraddlingOszAbsent) {
  for (const std::size_t osz : {44u, 47u}) {
    SCOPED_TRACE(osz);
    const auto image = hand_image(3, 5, 3, 5, 0, osz);
    auto s = blfx::decode<synthetic>(view_of(image));
    ASSERT_TRUE(s.has_value()) << s.error().message;
    EXPECT_EQ(s.value().m_u8, std::optional<std::uint8_t>{0xA1});
    EXPECT_EQ(s.value().m_u16, std::optional<std::uint16_t>{0xB2B3});
    EXPECT_EQ(s.value().m_u32, std::optional<std::uint32_t>{0xC4C5C6C7u});
    EXPECT_EQ(s.value().m_u64, std::nullopt);
    EXPECT_EQ(s.value().len_a, std::nullopt);
    EXPECT_EQ(s.value().len_b, std::nullopt);
  }
  // osz 48 holds the u64 exactly.
  const auto image48 = hand_image(3, 5, 3, 5, 0, 48);
  auto s = blfx::decode<synthetic>(view_of(image48));
  ASSERT_TRUE(s.has_value());
  EXPECT_EQ(s.value().m_u64, std::optional<std::uint64_t>{0xD8D9DADBDCDDDEDFu});
  EXPECT_EQ(s.value().len_a, std::nullopt);
}

// Bytes past the last part are trailing and are written back.
TEST(CodecFramework, TrailingKeptAndReEncoded) {
  const auto image = hand_image(3, 2, 3, 2, 4);
  ASSERT_EQ(image.size(), 65u);
  auto s = blfx::decode<synthetic>(view_of(image));
  ASSERT_TRUE(s.has_value()) << s.error().message;
  EXPECT_EQ(bytes_of(s.value().trailing), seq(0xE0, 4));
  EXPECT_EQ(encode(s.value()), image);
}

// osz between the header and the fixed part's end (52: the u32 length of
// part a is there, the u16 length of part b is not): every part absent,
// fixed_part_short, and no error from the lengths.
TEST(CodecFramework, FixedPartShortNoLengthUsed) {
  for (const std::size_t osz : {32u, 52u, 55u}) {
    SCOPED_TRACE(osz);
    const auto image = hand_image(3, 5, 3, 5, 0, osz);
    auto s = blfx::decode<synthetic>(view_of(image));
    ASSERT_TRUE(s.has_value()) << s.error().message;
    EXPECT_TRUE(blfx::has(s.value().anomalies, object_flags::fixed_part_short));
    EXPECT_EQ(s.value().part_a, std::nullopt);
    EXPECT_EQ(s.value().part_b, std::nullopt);
    EXPECT_TRUE(s.value().trailing.empty());
  }
  // At 56 the fixed part is whole: both lengths must then be 0 to fit.
  const auto image56 = hand_image(0, 0, 0, 0);
  auto whole = blfx::decode<synthetic>(view_of(image56));
  ASSERT_TRUE(whole.has_value());
  EXPECT_FALSE(blfx::has(whole.value().anomalies, object_flags::fixed_part_short));
  ASSERT_TRUE(whole.value().part_a.has_value());
  EXPECT_TRUE(whole.value().part_a->empty());
}

// The byte-length form (used where a type computes its own part sizes):
// an object shorter than its fixed part gives every part absent and
// fixed_part_short, whatever lengths are passed, and no error.
TEST(CodecFramework, FixedPartShortByteLengths) {
  const auto image = hand_image(3, 5, 3, 5, 0, 52);
  const auto view = view_of(image);
  blfx::object_header header;
  auto t = d::begin_decode(view, synthetic_row, header);
  ASSERT_TRUE(t.has_value()) << t.error().message;
  const std::array<std::uint64_t, 2> lengths{3, 5};
  auto p = d::take_parts(t.value(), 56, std::span<const std::uint64_t>{lengths});
  ASSERT_TRUE(p.has_value()) << p.error().message;
  EXPECT_TRUE(blfx::has(p.value().anomalies, object_flags::fixed_part_short));
  EXPECT_EQ(p.value().parts[0], std::nullopt);
  EXPECT_EQ(p.value().parts[1], std::nullopt);
}

// The encoder writes each length member from its span, never from the
// struct's length member.
TEST(CodecFramework, EncodeSpansWin) {
  synthetic s;
  s.header.flags = 2;
  s.header.client_index_or_static_size = 0x1234;
  s.header.object_version = 0x5678;
  s.header.timestamp = 0x1122334455;
  s.m_u8 = 0xA1;
  s.m_u16 = 0xB2B3;
  s.m_u32 = 0xC4C5C6C7;
  s.m_u64 = 0xD8D9DADBDCDDDEDF;
  s.len_a = 99;
  s.len_b = 7;
  const auto a = seq(0xA0, 3);
  const auto b = seq(0xB0, 5);
  s.part_a = as_span(a);
  s.part_b = as_span(b);
  EXPECT_EQ(encode(s), hand_image(3, 5, 3, 5));
}

// A part whose size does not fit its length member's width is refused:
// part b's member is 16 bits, so 65535 bytes fit and 65536 do not.
TEST(CodecFramework, LengthWidthOverflow) {
  synthetic s;
  std::vector<std::byte> big(65536, std::byte{0x42});
  s.part_b = std::span<const std::byte>{big.data(), 65535};
  auto ok = s.encoded_size({});
  ASSERT_TRUE(ok.has_value()) << ok.error().message;
  EXPECT_EQ(ok.value(), 56u + 65535u);
  s.part_b = as_span(big);
  auto refused = s.encoded_size({});
  ASSERT_FALSE(refused.has_value());
  EXPECT_EQ(refused.error().code, errc::invalid_object);
}

// The size function sums in 64 bits and refuses an object above 2^32 - 1
// bytes; exactly 2^32 - 1 is accepted. (Sizes as values: no such span is
// built.)
TEST(CodecFramework, ObjectAboveUint32Max) {
  const std::array<std::uint64_t, 2> over{0xFFFFFFFFu, 0};
  auto r = d::encoded_object_size(48, over);
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_object);
  const std::array<std::uint64_t, 2> exact{0xFFFFFFFFu - 48, 0};
  auto e = d::encoded_object_size(48, exact);
  ASSERT_TRUE(e.has_value()) << e.error().message;
  EXPECT_EQ(e.value(), 0xFFFFFFFFu);
  const std::array<std::uint64_t, 2> wrap{0xFFFFFFFFFFFFFFFFu, 0xFFFFFFFFFFFFFFFFu};
  EXPECT_FALSE(d::encoded_object_size(48, wrap).has_value());
}

// writer::write(const T&) encodes the struct and writes it; the reader
// returns the hand image, which decodes back.
TEST(CodecFramework, TypedWriteRoundTrip) {
  const auto image = hand_image(3, 5, 3, 5);  // the decoded spans point into it
  auto decoded = blfx::decode<synthetic>(view_of(image));
  ASSERT_TRUE(decoded.has_value());
  auto sw = blfx::test::make_sink_writer();
  for (int i = 0; i < 2; ++i) {
    auto w = sw->write(decoded.value());
    ASSERT_TRUE(w.has_value()) << w.error().message;
  }
  ASSERT_TRUE(sw->close().has_value());
  auto r = blfx::reader::open(blfx::make_memory_source(sw.bytes()));
  ASSERT_TRUE(r.has_value()) << r.error().message;
  for (int i = 0; i < 2; ++i) {
    auto n = r.value().next();
    ASSERT_TRUE(n.has_value() && n.value().has_value());
    EXPECT_EQ(bytes_of(n.value()->bytes()), image);
  }
  auto end = r.value().next();
  ASSERT_TRUE(end.has_value());
  EXPECT_FALSE(end.value().has_value());
}

// A struct whose encoded size passes the writer's object cap, counting the
// calls made to it.
struct huge_struct {
  static constexpr blfx::object_type type = static_cast<blfx::object_type>(201);
  mutable int sizes = 0;
  mutable int encodes = 0;
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const {
    ++sizes;
    return std::uint64_t{(64u << 20) + 1};
  }
  blfx::result<void> encode_to(std::span<std::byte>, const blfx::encode_options&) const {
    ++encodes;
    return {};
  }
};

// The writer's state is checked before the struct is asked anything: a
// closed writer refuses without calling encoded_size(). An open one asks
// the size, then refuses it at the cap before anything is encoded or
// allocated for it.
TEST(CodecFramework, TypedWriteChecksStateAndCapFirst) {
  auto closed = blfx::test::make_sink_writer();
  ASSERT_TRUE(closed->close().has_value());
  huge_struct c;
  auto refused = closed->write(c);
  ASSERT_FALSE(refused.has_value());
  EXPECT_EQ(refused.error().code, errc::invalid_state);
  EXPECT_EQ(c.sizes, 0);
  EXPECT_EQ(c.encodes, 0);

  auto sw = blfx::test::make_sink_writer();
  huge_struct h;
  auto r = sw->write(h);
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_argument);
  EXPECT_EQ(h.sizes, 1);
  EXPECT_EQ(h.encodes, 0);
  ASSERT_TRUE(sw->close().has_value());
}

// A struct that encodes a whole, valid object (`image`) and then reports a
// failure, or throws from encoded_size() or encode_to().
struct failing_encode {
  enum class how { error_after_encoding, throw_in_size, throw_in_encode };
  static constexpr blfx::object_type type = static_cast<blfx::object_type>(synthetic_number);
  const std::vector<std::byte>* image = nullptr;
  how mode = how::error_after_encoding;
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const {
    if (mode == how::throw_in_size) {
      throw std::runtime_error("encoded_size");
    }
    return std::uint64_t{image->size()};
  }
  blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options&) const {
    std::copy(image->begin(), image->end(), out.begin());
    if (mode == how::throw_in_encode) {
      throw std::runtime_error("encode_to");
    }
    return d::error_result<void>(blfx::error{errc::invalid_object, 0, 0, 0, false, "refused after encoding"});
  }
};

// The objects a closed writer's bytes hold, in order.
std::vector<std::vector<std::byte>> read_all(const std::vector<std::byte>& file) {
  std::vector<std::vector<std::byte>> out;
  auto r = blfx::reader::open(blfx::make_memory_source(file));
  EXPECT_TRUE(r.has_value());
  if (!r) {
    return out;
  }
  for (;;) {
    auto n = r.value().next();
    EXPECT_TRUE(n.has_value());
    if (!n || !n.value()) {
      return out;
    }
    out.push_back(bytes_of(n.value()->bytes()));
  }
}

// A typed write whose encode fails writes nothing and leaves the writer as
// it was: the next write succeeds, and the file holds only the objects
// that were written.
TEST(CodecFramework, TypedWriteEncodeFailureLeavesWriterUsable) {
  const auto bad = hand_image(1, 1, 1, 1);
  const auto good = hand_image(3, 5, 3, 5);
  auto decoded = blfx::decode<synthetic>(view_of(good));
  ASSERT_TRUE(decoded.has_value());
  auto sw = blfx::test::make_sink_writer();
  ASSERT_TRUE(sw->write(decoded.value()).has_value());
  failing_encode f{&bad, failing_encode::how::error_after_encoding};
  auto r = sw->write(f);
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_object);
  ASSERT_TRUE(sw->write(decoded.value()).has_value());
  ASSERT_TRUE(sw->close().has_value());
  const auto objects = read_all(sw.bytes());
  ASSERT_EQ(objects.size(), 2u);
  EXPECT_EQ(objects[0], good);
  EXPECT_EQ(objects[1], good);
}

// An exception from encoded_size() or encode_to() reaches the caller and
// leaves the writer usable, with nothing of that struct written.
TEST(CodecFramework, TypedWriteThrowLeavesWriterUsable) {
  const auto bad = hand_image(1, 1, 1, 1);
  const auto good = hand_image(3, 5, 3, 5);
  auto decoded = blfx::decode<synthetic>(view_of(good));
  ASSERT_TRUE(decoded.has_value());
  for (const auto mode : {failing_encode::how::throw_in_size, failing_encode::how::throw_in_encode}) {
    SCOPED_TRACE(static_cast<int>(mode));
    auto sw = blfx::test::make_sink_writer();
    ASSERT_TRUE(sw->write(decoded.value()).has_value());
    failing_encode f{&bad, mode};
    EXPECT_THROW((void)sw->write(f), std::runtime_error);
    auto next = sw->write(decoded.value());
    ASSERT_TRUE(next.has_value()) << next.error().message;
    ASSERT_TRUE(sw->close().has_value());
    const auto objects = read_all(sw.bytes());
    ASSERT_EQ(objects.size(), 2u);
    EXPECT_EQ(objects[0], good);
    EXPECT_EQ(objects[1], good);
  }
}

// A version-2 object: the original timestamp is decoded.
TEST(Header, V2OriginalTimestamp) {
  blfx::test::object_options o;
  o.header_version = 2;
  o.header_size = 40;
  o.flags = 1;
  o.timestamp = 7;
  o.original_timestamp = 0x0102030405060708u;
  const auto bytes = blfx::test::make_object(33, 48, 1, o);
  const auto view = view_of(bytes);
  EXPECT_EQ(view.header().original_timestamp, std::optional<std::uint64_t>{0x0102030405060708u});
  EXPECT_EQ(view.header().timestamp_ns(), std::optional<std::uint64_t>{70000});
  auto m = blfx::decode<most_like>(view);
  ASSERT_TRUE(m.has_value()) << m.error().message;
  EXPECT_EQ(m.value().header.original_timestamp, std::optional<std::uint64_t>{0x0102030405060708u});
  EXPECT_EQ(m.value().anomalies, object_flags::none);
}

// A MOST-type object (40-byte header) whose header version field says 1:
// the typed decode reads the 40-byte header anyway (+20 the timestamp
// status, +32 the original timestamp) and flags header_mismatch; the
// field is reported as it is.
TEST(Header, MismatchFlagged) {
  std::vector<std::byte> bytes = blfx::test::make_object(33, 48, 1, blfx::test::object_options{});
  put(bytes, 16, 2, 4);
  put(bytes, 20, 0x0305, 2);  // version 1: client index 0x0305; version 2: status 0x05, reserved 0x03
  put(bytes, 24, 0x10, 8);
  put(bytes, 32, 0x2122232425262728u, 8);
  const auto view = view_of(bytes);
  EXPECT_EQ(view.header().original_timestamp, std::nullopt);  // the view: the object's own version
  EXPECT_TRUE(blfx::has(view.anomalies(), object_flags::header_mismatch));
  auto m = blfx::decode<most_like>(view);
  ASSERT_TRUE(m.has_value()) << m.error().message;
  EXPECT_TRUE(blfx::has(m.value().anomalies, object_flags::header_mismatch));
  EXPECT_EQ(m.value().header.header_version, 1u);
  EXPECT_EQ(m.value().header.timestamp_status, 0x05u);
  EXPECT_EQ(m.value().header.original_timestamp, std::optional<std::uint64_t>{0x2122232425262728u});
  EXPECT_EQ(m.value().header.timestamp, 0x10u);
}

// A version-1 type (86) whose object says version 2 and is 36 bytes long:
// the typed layer decodes its 32-byte header (flags, timestamp) and flags
// header_mismatch, and that header has a timestamp, as an object of 32
// bytes or more with header version 1, 2 or 3 does.
TEST(Header, MismatchV1TypeVersion2Field) {
  blfx::test::object_options o;
  o.header_version = 2;
  o.header_size = 40;
  o.flags = 2;
  o.timestamp = 77;
  const auto bytes = blfx::test::make_object(86, 36, 1, o);
  const auto view = view_of(bytes);
  EXPECT_EQ(view.header().timestamp_ns(), std::optional<std::uint64_t>{77});
  blfx::object_header header;
  auto t = d::begin_decode(view, *d::find_type(86), header);
  ASSERT_TRUE(t.has_value()) << t.error().message;
  EXPECT_TRUE(blfx::has(t.value().anomalies, object_flags::header_mismatch));
  EXPECT_EQ(header.header_version, 2u);
  EXPECT_EQ(header.flags, 2u);
  EXPECT_EQ(header.timestamp, 77u);
  EXPECT_EQ(header.timestamp_ns(), std::optional<std::uint64_t>{77});
}

// A typed decode of an object whose header version field is unknown (7):
// the type's header is decoded anyway, the members are present, the object
// is flagged header_mismatch, and the field is reported as it is (so the
// header has no timestamp in nanoseconds).
TEST(Header, UnknownVersionFieldTypedDecode) {
  auto image = hand_image(3, 5, 3, 5);
  put(image, 6, 7, 2);
  auto s = blfx::decode<synthetic>(view_of(image));
  ASSERT_TRUE(s.has_value()) << s.error().message;
  const synthetic& v = s.value();
  EXPECT_TRUE(blfx::has(v.anomalies, object_flags::header_mismatch));
  EXPECT_EQ(v.header.header_version, 7u);
  EXPECT_EQ(v.header.flags, 2u);
  EXPECT_EQ(v.header.client_index_or_static_size, 0x1234u);
  EXPECT_EQ(v.header.object_version, 0x5678u);
  EXPECT_EQ(v.header.timestamp, 0x1122334455u);
  EXPECT_EQ(v.header.timestamp_ns(), std::nullopt);
  EXPECT_EQ(v.m_u8, std::optional<std::uint8_t>{0xA1});
  EXPECT_EQ(v.m_u64, std::optional<std::uint64_t>{0xD8D9DADBDCDDDEDFu});
  ASSERT_TRUE(v.part_a && v.part_b);
  EXPECT_EQ(bytes_of(*v.part_b), seq(0xB0, 5));
}

// An opaque object with a header version other than 1, 2 or 3: base header
// only, body from +16, no timestamp.
TEST(Header, OpaqueUnknownVersionBaseOnly) {
  blfx::test::object_options o;
  o.header_version = 0;
  std::vector<std::byte> bytes = blfx::test::make_object(86, 56, 1, o);
  put(bytes, 16, 2, 4);
  put(bytes, 24, 0x99, 8);
  const auto view = view_of(bytes);
  EXPECT_EQ(view.header().header_version, 0u);
  EXPECT_EQ(view.header().flags, 0u);
  EXPECT_EQ(view.header().timestamp, 0u);
  EXPECT_EQ(view.body().size(), 40u);
  EXPECT_EQ(view.header().timestamp_ns(), std::nullopt);
}

// A MOST-type object of 36 bytes, below its 40-byte header: no typed form.
// decode<T> fails; visit passes the object on opaque, flagged
// typed_unavailable and typed_decode_failed. At 40 bytes the typed struct
// is passed.
TEST(Header, TypedUnavailableBelowHeaderSize) {
  blfx::test::object_options o;
  o.header_version = 2;
  o.header_size = 40;
  const auto short_bytes = blfx::test::make_object(33, 36, 1, o);
  const auto short_view = view_of(short_bytes);
  auto m = blfx::decode<most_like>(short_view);
  ASSERT_FALSE(m.has_value());
  EXPECT_EQ(m.error().code, errc::corrupt_object);
  struct seen {
    bool typed = false;
    object_flags flags = object_flags::none;
  };
  const auto visitor = [](const auto& x) {
    seen s;
    if constexpr (std::is_same_v<std::decay_t<decltype(x)>, blfx::object_view>) {
      s.flags = x.anomalies();
    } else {
      s.typed = true;
    }
    return s;
  };
  const seen a = d::visit_as<most_like>(short_view, visitor);
  EXPECT_FALSE(a.typed);
  EXPECT_TRUE(blfx::has(a.flags, object_flags::typed_unavailable));
  EXPECT_TRUE(blfx::has(a.flags, object_flags::typed_decode_failed));
  const auto whole = blfx::test::make_object(33, 40, 1, o);
  const seen b = d::visit_as<most_like>(view_of(whole), visitor);
  EXPECT_TRUE(b.typed);
}

// visit() calls the visitor with the object_view itself for a type without
// a typed struct; visit_as with a matching struct calls it typed.
TEST(Visit, OpaqueCallsWithView) {
  const auto bytes = hand_image(3, 5, 3, 5);
  const auto view = view_of(bytes);
  bool called = false;
  blfx::visit(view, [&](const auto& x) {
    if constexpr (std::is_same_v<std::decay_t<decltype(x)>, blfx::object_view>) {
      called = true;
      EXPECT_EQ(x.bytes().data(), view.bytes().data());
      EXPECT_EQ(x.bytes().size(), 64u);
      EXPECT_EQ(x.anomalies(), object_flags::none);
    }
  });
  EXPECT_TRUE(called);
  const std::uint8_t got = d::visit_as<most_like, synthetic>(view, [](const auto& x) -> std::uint8_t {
    if constexpr (std::is_same_v<std::decay_t<decltype(x)>, synthetic>) {
      return x.m_u8.value_or(0);
    } else {
      return 0;
    }
  });
  EXPECT_EQ(got, 0xA1);
}

// A typed decode that fails on its variable parts' lengths (56 + 5 + 4 past
// osz 64): decode<T> reports corrupt_object, and visit passes the object on
// opaque, flagged typed_decode_failed (not typed_unavailable: the object
// holds its header).
TEST(Visit, CorruptLengthsFlagged) {
  auto image = hand_image(4, 4, 4, 4);
  put(image, 48, 5, 4);
  const auto view = view_of(image);
  auto s = blfx::decode<synthetic>(view);
  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().code, errc::corrupt_object);
  bool typed = false;
  object_flags flags = object_flags::none;
  std::size_t size = 0;
  d::visit_as<synthetic>(view, [&](const auto& x) {
    if constexpr (std::is_same_v<std::decay_t<decltype(x)>, blfx::object_view>) {
      flags = x.anomalies();
      size = x.bytes().size();
    } else {
      typed = true;
    }
  });
  EXPECT_FALSE(typed);
  EXPECT_EQ(size, 64u);
  EXPECT_TRUE(blfx::has(flags, object_flags::typed_decode_failed));
  EXPECT_FALSE(blfx::has(flags, object_flags::typed_unavailable));
  // The same object with lengths that fit is passed typed, unflagged.
  const auto fits = hand_image(4, 4, 4, 4);
  d::visit_as<synthetic>(view_of(fits), [&](const auto& x) {
    if constexpr (std::is_same_v<std::decay_t<decltype(x)>, synthetic>) {
      typed = true;
    }
  });
  EXPECT_TRUE(typed);
}

// visit returns the visitor's result by value, even when the visitor
// returns a reference into the typed struct (a temporary of visit's).
TEST(Visit, ReturnsByValue) {
  const auto image = hand_image(3, 5, 3, 5);
  const auto view = view_of(image);
  static std::optional<std::uint8_t> none;
  const auto by_ref = [](const auto& x) -> const std::optional<std::uint8_t>& {
    if constexpr (std::is_same_v<std::decay_t<decltype(x)>, synthetic>) {
      return x.m_u8;
    } else {
      return none;
    }
  };
  using returned = decltype(d::visit_as<synthetic>(view, by_ref));
  static_assert(std::is_same_v<returned, std::optional<std::uint8_t>>);
  static_assert(std::is_same_v<decltype(blfx::visit(view, by_ref)), std::optional<std::uint8_t>>);
  EXPECT_EQ(d::visit_as<synthetic>(view, by_ref), std::optional<std::uint8_t>{0xA1});
}

// decode<T> of an object of another type fails with invalid_argument.
TEST(Decode, WrongTypeError) {
  const auto can = blfx::test::make_object(86, 56);
  auto s = blfx::decode<synthetic>(view_of(can));
  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().code, errc::invalid_argument);
}

// A typed decode's header, whichever way its view was made. Each view's own
// header comes from its object's version field; the typed layer must still
// give the header decoded as the type's version says (format-notes §9). Every
// producer of views is checked: the reader's next() on a stored container,
// a compressed one and objects split across containers (copied out of the
// stream), the closing tail's objects (tail() and next() with
// return_tail_objects), object_view::from_bytes and an owned object's view.
// The C interface reads through the reader's next().
namespace {

// Types 86 (header version 1) and 33 (header version 2), with their own
// version, the other one, and an unknown 7, from the type's header size up;
// type 128 (header version 3) with its own version and with version 1. A
// version-3 field decodes the same fields as version 1, so it adds no
// field-difference case (it is still flagged header_mismatch on a
// version-1 type).
struct header_case {
  std::uint32_t type;
  std::uint32_t size;  // a multiple of 4: no pad after it in a container
  std::uint16_t version;
};
constexpr std::array<header_case, 11> header_cases{{
    {86, 32, 1},
    {86, 56, 1},
    {86, 40, 2},
    {86, 48, 2},
    {86, 56, 7},
    {33, 40, 2},
    {33, 48, 2},
    {33, 48, 1},
    {33, 48, 7},
    {128, 48, 3},
    {128, 48, 1},
}};

// Every header field non-zero and distinct, so that no field matches by
// default: +16 flags, +20 client index (version 2: timestamp status 0x05),
// +22 object version, +24 timestamp, +32 original timestamp (version 2).
std::vector<std::byte> header_case_object(std::uint32_t type, std::uint32_t size, std::uint16_t version,
                                          std::uint32_t seed) {
  blfx::test::object_options o;
  o.header_version = version;
  o.header_size = version == 2 ? 40 : 32;
  o.flags = 0x0A0B0C0Du;
  o.client_index = 0x0305;
  o.object_version = 0x0607;
  o.timestamp = 0x1112131415161718u;
  o.original_timestamp = 0x2122232425262728u;
  return blfx::test::make_object(type, size, seed, o);
}

std::vector<std::vector<std::byte>> header_case_objects() {
  std::vector<std::vector<std::byte>> out;
  std::uint32_t seed = 1;
  for (const header_case& c : header_cases) {
    out.push_back(header_case_object(c.type, c.size, c.version, seed++));
  }
  return out;
}

void expect_same_header(const blfx::object_header& got, const blfx::object_header& want) {
  EXPECT_EQ(got.signature, want.signature);
  EXPECT_EQ(got.header_size, want.header_size);
  EXPECT_EQ(got.header_version, want.header_version);
  EXPECT_EQ(got.object_size, want.object_size);
  EXPECT_EQ(got.object_type_raw, want.object_type_raw);
  EXPECT_EQ(got.flags, want.flags);
  EXPECT_EQ(got.client_index_or_static_size, want.client_index_or_static_size);
  EXPECT_EQ(got.timestamp_status, want.timestamp_status);
  EXPECT_EQ(got.object_version, want.object_version);
  EXPECT_EQ(got.timestamp, want.timestamp);
  EXPECT_EQ(got.original_timestamp, want.original_timestamp);
}

// A header with every field set to a value no decode in these tests gives,
// so that a field a decode leaves unwritten shows.
blfx::object_header dirty_header() {
  blfx::object_header h;
  h.signature = 0xEEEEEEEEu;
  h.header_size = 0xEEEE;
  h.header_version = 0xEEEE;
  h.object_size = 0xEEEEEEEEu;
  h.object_type_raw = 0xEEEEEEEEu;
  h.flags = 0xEEEEEEEEu;
  h.client_index_or_static_size = 0xEEEE;
  h.timestamp_status = 0xEE;
  h.object_version = 0xEEEE;
  h.timestamp = 0xEEEEEEEEEEEEEEEEu;
  h.original_timestamp = 0xEEEEEEEEEEEEEEEEu;
  return h;
}

// The view's own header, body and anomalies are those decoded from its
// bytes as the object's own version field says (osz = the view's size), as
// every producer of views makes them; the files and objects these tests use
// carry no stream anomaly, so the anomalies are the header version's only.
void expect_view_header(const blfx::object_view& view) {
  const std::span<const std::byte> bytes = view.bytes();
  SCOPED_TRACE("view of type " + std::to_string(view.type()) + ", " + std::to_string(bytes.size()) + " bytes");
  const d::decoded_header want = d::decode_common_header(bytes, static_cast<std::uint32_t>(bytes.size()));
  expect_same_header(view.header(), want.header);
  EXPECT_EQ(bytes.size() - view.body().size(), std::min(want.body_offset, bytes.size()));
  EXPECT_EQ(view.anomalies(), d::header_version_flags(want.header.object_type_raw, want.header.header_version));
}

// begin_decode's header for `view` equals, field by field, the header
// decoded from the view's bytes as its type's header version says, written
// over whatever the struct's header held. The view's own header is checked
// too (expect_view_header).
void expect_type_header(const blfx::object_view& view) {
  expect_view_header(view);
  const d::type_row* row = d::find_type(view.type());
  ASSERT_NE(row, nullptr);
  const std::span<const std::byte> bytes = view.bytes();
  SCOPED_TRACE("type " + std::to_string(view.type()) + ", " + std::to_string(bytes.size()) + " bytes, version " +
               std::to_string(view.header().header_version));
  blfx::object_header got = dirty_header();
  auto t = d::begin_decode(view, *row, got);
  ASSERT_TRUE(t.has_value()) << t.error().message;
  const blfx::object_header want =
      d::decode_header_as(bytes, static_cast<std::uint32_t>(bytes.size()), row->header_version).header;
  expect_same_header(got, want);
  // The view itself still reports the object's own version's header.
  EXPECT_EQ(view.header().header_version, want.header_version);
}

// Every view next() returns, each checked as it is returned and again
// through an owned copy; returns how many there were.
std::size_t expect_type_headers_read(blfx::reader& r) {
  std::size_t n = 0;
  for (;;) {
    auto v = r.next();
    EXPECT_TRUE(v.has_value());
    if (!v.has_value() || !v.value().has_value()) {
      return n;
    }
    ++n;
    expect_type_header(*v.value());
    const blfx::object owned{*v.value()};
    expect_type_header(owned.view());
  }
}

blfx::reader open_or_fail(const std::vector<std::byte>& file, blfx::reader_options o = {}) {
  auto r = blfx::reader::open(blfx::make_memory_source(file), o);
  if (!r) {
    throw std::runtime_error(r.error().message);
  }
  return std::move(r).value();
}

}  // namespace

// object_view::from_bytes and an owned object's view.
TEST(TypedHeader, FromBytesAndOwnedObject) {
  for (const auto& bytes : header_case_objects()) {
    const auto view = view_of(bytes);
    expect_type_header(view);
    const blfx::object owned{view};
    expect_type_header(owned.view());
  }
}

// The reader's next(): one stored container, one compressed container, and
// the same stream split into containers of 50, 70 and 33 bytes (and the
// rest), so that objects straddle containers and are copied out.
TEST(TypedHeader, ReaderStoredCompressedAndSplit) {
  std::vector<std::byte> stream;
  for (const auto& bytes : header_case_objects()) {
    blfx::test::append(stream, bytes);
  }
  blfx::test::container_options compressed;
  compressed.level = 6;
  blfx::test::blf_builder stored_file;
  stored_file.container(stream);
  blfx::test::blf_builder compressed_file;
  compressed_file.container(stream, compressed);
  blfx::test::blf_builder split_file;
  split_file.split(stream, {50, 70, 33});
  for (const auto* file : {&stored_file, &compressed_file, &split_file}) {
    blfx::reader r = open_or_fail(file->bytes());
    EXPECT_EQ(expect_type_headers_read(r), header_cases.size());
  }
}

// The closing tail's objects: type-115 objects of header versions 1, 2 and
// 7 in the tail container, checked in tail() and as next() returns them
// with return_tail_objects (after the data objects and before the final
// container's comment attributes).
TEST(TypedHeader, TailObjects) {
  blfx::test::tail_file_options o;
  std::vector<std::byte> payload;
  std::uint32_t seed = 20;
  for (const std::uint16_t version : {std::uint16_t{1}, std::uint16_t{2}, std::uint16_t{7}}) {
    blfx::test::append(payload, header_case_object(115, 56, version, seed++));
  }
  o.tail_payload = payload;
  const blfx::test::tail_file f{o};
  blfx::reader plain = open_or_fail(f.bytes());
  ASSERT_EQ(plain.info().tail, blfx::tail_status::valid);
  ASSERT_EQ(plain.tail().objects().size(), 3u);
  for (const blfx::object& t : plain.tail().objects()) {
    expect_type_header(t.view());
  }
  blfx::reader_options ro;
  ro.return_tail_objects = true;
  blfx::reader returning = open_or_fail(f.bytes(), ro);
  ASSERT_EQ(returning.info().tail, blfx::tail_status::valid);
  // Five data objects, three tail objects, two comment attributes.
  EXPECT_EQ(expect_type_headers_read(returning), 10u);
}

// Objects too short for a typed form still get their own header decoded
// into the view: the base header alone (16 to 28 bytes, or an unknown
// version), and a version-2 header without its original timestamp (32 to
// 39 bytes, body from +16). Checked through object_view::from_bytes, an
// owned object, and next() on a stored, a compressed and a split container.
TEST(ViewHeader, ShortObjectsEveryProducer) {
  struct view_case {
    std::uint32_t type;
    std::uint32_t size;  // a multiple of 4: no pad after it in a container
    std::uint16_t version;
  };
  constexpr std::array<view_case, 7> cases{{
      {86, 16, 1},
      {86, 20, 1},
      {86, 28, 1},
      {33, 36, 2},
      {86, 36, 2},
      {33, 32, 2},
      {86, 32, 7},
  }};
  std::vector<std::byte> stream;
  std::uint32_t seed = 40;
  for (const view_case& c : cases) {
    const auto bytes = header_case_object(c.type, c.size, c.version, seed++);
    const auto view = view_of(bytes);
    expect_view_header(view);
    const blfx::object owned{view};
    expect_view_header(owned.view());
    blfx::test::append(stream, bytes);
  }
  blfx::test::container_options compressed;
  compressed.level = 6;
  blfx::test::blf_builder stored_file;
  stored_file.container(stream);
  blfx::test::blf_builder compressed_file;
  compressed_file.container(stream, compressed);
  blfx::test::blf_builder split_file;
  split_file.split(stream, {10, 30, 7});
  for (const auto* file : {&stored_file, &compressed_file, &split_file}) {
    blfx::reader r = open_or_fail(file->bytes());
    std::size_t n = 0;
    for (;;) {
      auto v = r.next();
      ASSERT_TRUE(v.has_value()) << v.error().message;
      if (!v.value().has_value()) {
        break;
      }
      ++n;
      expect_view_header(*v.value());
      const blfx::object owned{*v.value()};
      expect_view_header(owned.view());
    }
    EXPECT_EQ(n, cases.size());
  }
}

// The in-place decode assigns every field of the header it writes into:
// decoded into a header holding other values, it gives the same header and
// body offset as a decode into a fresh one, for a base header only, an
// unknown version, a version-2 header with and without its original
// timestamp, and versions 1 and 3, each as the object's own version and as
// another type's version.
TEST(HeaderInto, OverwritesEveryField) {
  struct into_case {
    std::uint32_t size;
    std::uint16_t version;
  };
  constexpr std::array<into_case, 11> cases{{
      {16, 1},
      {28, 1},
      {56, 7},
      {36, 2},
      {48, 2},
      {32, 1},
      {48, 3},
      {31, 1},
      {39, 2},
      {40, 2},
      {33, 3},
  }};
  std::uint32_t seed = 60;
  for (const into_case& c : cases) {
    const auto bytes = header_case_object(86, c.size, c.version, seed++);
    const std::span<const std::byte> span{bytes.data(), bytes.size()};
    SCOPED_TRACE(std::to_string(c.size) + " bytes, version " + std::to_string(c.version));
    blfx::object_header h = dirty_header();
    const std::size_t body = d::decode_common_header_into(h, span, c.size);
    const d::decoded_header want = d::decode_common_header(span, c.size);
    expect_same_header(h, want.header);
    EXPECT_EQ(body, want.body_offset);
    for (const std::uint16_t as : {std::uint16_t{1}, std::uint16_t{2}, std::uint16_t{3}, std::uint16_t{7}}) {
      blfx::object_header g = dirty_header();
      const std::size_t as_body = d::decode_header_into(g, span, c.size, as);
      const d::decoded_header as_want = d::decode_header_as(span, c.size, as);
      expect_same_header(g, as_want.header);
      EXPECT_EQ(as_body, as_want.body_offset);
    }
  }
}

// The boundaries of the in-place decode, worked from format-notes §9: a
// version-1 header needs 32 bytes (31: base header only, body from +16), a
// version-2 one 32 bytes for its first part and 40 for its original
// timestamp; a span shorter than the object's size decodes only what it
// holds (here, the base header). Each decoded over a header holding other
// values.
TEST(HeaderInto, Boundaries) {
  const auto v1_31 = header_case_object(86, 31, 1, 70);
  const auto v1_32 = header_case_object(86, 32, 1, 71);
  const auto v2_39 = header_case_object(33, 39, 2, 72);
  const auto v2_40 = header_case_object(33, 40, 2, 73);
  blfx::object_header h = dirty_header();
  EXPECT_EQ(d::decode_common_header_into(h, v1_31, 31), 16u);
  EXPECT_EQ(h.object_size, 31u);
  EXPECT_EQ(h.flags, 0u);
  EXPECT_EQ(h.timestamp, 0u);
  EXPECT_EQ(h.original_timestamp, std::nullopt);
  h = dirty_header();
  EXPECT_EQ(d::decode_common_header_into(h, v1_32, 32), 32u);
  EXPECT_EQ(h.flags, 0x0A0B0C0Du);
  EXPECT_EQ(h.client_index_or_static_size, 0x0305u);
  EXPECT_EQ(h.timestamp_status, 0u);
  EXPECT_EQ(h.object_version, 0x0607u);
  EXPECT_EQ(h.timestamp, 0x1112131415161718u);
  EXPECT_EQ(h.original_timestamp, std::nullopt);
  h = dirty_header();
  EXPECT_EQ(d::decode_common_header_into(h, v2_39, 39), 16u);
  EXPECT_EQ(h.flags, 0x0A0B0C0Du);
  EXPECT_EQ(h.client_index_or_static_size, 0u);
  EXPECT_EQ(h.timestamp_status, 0x05u);
  EXPECT_EQ(h.timestamp, 0x1112131415161718u);
  EXPECT_EQ(h.original_timestamp, std::nullopt);
  h = dirty_header();
  EXPECT_EQ(d::decode_common_header_into(h, v2_40, 40), 40u);
  EXPECT_EQ(h.original_timestamp, std::optional<std::uint64_t>{0x2122232425262728u});
  // A 56-byte version-1 object of which only 20 bytes are given: the base
  // header only, every other field cleared.
  const auto whole = header_case_object(86, 56, 1, 74);
  h = dirty_header();
  EXPECT_EQ(d::decode_common_header_into(h, std::span<const std::byte>{whole.data(), 20}, 56), 16u);
  EXPECT_EQ(h.signature, 0x4A424F4Cu);
  EXPECT_EQ(h.object_size, 56u);
  EXPECT_EQ(h.object_type_raw, 86u);
  EXPECT_EQ(h.flags, 0u);
  EXPECT_EQ(h.client_index_or_static_size, 0u);
  EXPECT_EQ(h.timestamp_status, 0u);
  EXPECT_EQ(h.object_version, 0u);
  EXPECT_EQ(h.timestamp, 0u);
  EXPECT_EQ(h.original_timestamp, std::nullopt);
}

// begin_decode writes the struct's header only on success: a view of
// another type and one shorter than its type's header leave it as it was.
TEST(TypedHeader, ErrorLeavesHeaderUntouched) {
  const auto bytes = header_case_object(86, 56, 1, 80);
  const auto view = view_of(bytes);
  blfx::object_header h = dirty_header();
  auto wrong = d::begin_decode(view, *d::find_type(33), h);
  ASSERT_FALSE(wrong.has_value());
  EXPECT_EQ(wrong.error().code, errc::invalid_argument);
  expect_same_header(h, dirty_header());
  const auto short_bytes = header_case_object(33, 36, 2, 81);
  const auto short_view = view_of(short_bytes);
  auto too_short = d::begin_decode(short_view, *d::find_type(33), h);
  ASSERT_FALSE(too_short.has_value());
  EXPECT_EQ(too_short.error().code, errc::corrupt_object);
  expect_same_header(h, dirty_header());
}
