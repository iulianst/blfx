// The CAN XL objects (types 139 and 140; CAN_and_General §3.39, §3.40, 2026
// edition) through the public API, with the shared checks of
// variable_object_checks.hpp: typed encode against byte images written by
// hand (expected_images.hpp) from the measured offsets
// (docs/format-notes.md §11, §12.1), decode of those images, short objects
// cut at every member boundary, byte identity around the fixed part's end,
// visit() dispatch and round trips through the writer and the reader. Then
// the per-type rules: the static size the version-3 header carries, the
// data length's 2-byte member, the documented maximum, the data span lying
// in the output, and type 139's relations between its flags, DLC and data
// length (object.hpp, frame_inconsistent), each anomaly set compared whole.
#include "expected_images.hpp"
#include "variable_object_checks.hpp"

#include <blfx/objects/can.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <vector>

namespace {

using namespace blfx_variable_checks;
using blfx_fixed_checks::pat;

std::span<const std::byte> span_of(const std::vector<std::byte>& v) { return {v.data(), v.size()}; }

// Member k's 16 pattern bytes as a bit timing block.
blfx::can_xl_bit_timing_data timing(unsigned k) {
  return blfx::can_xl_bit_timing_data{pat<std::uint64_t>(k, 0), pat<std::uint64_t>(k, 8)};
}

struct can_xl_frame_case : blfx_expected_images::can_xl_channel_frame_image {
  using type = blfx::can_xl_channel_frame;
  // The image's patterns make a CAN frame (flags 0x2B2A2928: bits 4, 12 and
  // 22 clear) with DLC 0x8180, above 15: flagged, no table check.
  static constexpr object_flags image_flags = object_flags::exceeds_documented_max;
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<can_xl_frame_case>();
    s.channel = pat<std::uint8_t>(1);
    s.tx_count = pat<std::uint8_t>(2);
    s.dir = pat<std::uint8_t>(3);
    s.frame_length = pat<std::uint32_t>(4);
    s.bit_count = pat<std::uint16_t>(5);
    s.id = pat<std::uint32_t>(6);
    s.sdt = pat<std::uint8_t>(7);
    s.dlc = pat<std::uint16_t>(8);
    s.data_length = static_cast<std::uint16_t>(p[0].size());
    s.sbc = pat<std::uint16_t>(10);
    s.pcrc = pat<std::uint16_t>(11);
    s.vcid = pat<std::uint8_t>(12);
    s.af = pat<std::uint32_t>(13);
    s.stuff_count = pat<std::uint8_t>(14);
    s.fcrc = pat<std::uint32_t>(15);
    s.time_offset_brs_ns = pat<std::uint32_t>(16);
    s.time_offset_crc_del_ns = pat<std::uint32_t>(17);
    s.flags = pat<std::uint32_t>(18);
    s.reserved = pat<std::uint32_t>(19);
    s.arbitration_data = timing(20);
    s.fd_phase_data = timing(21);
    s.xl_phase_data = timing(22);
    s.data = span_of(p[0]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.tx_count, s.dir, s.frame_length, s.bit_count, s.id, s.sdt, s.dlc, s.data_length,
                    s.sbc, s.pcrc, s.vcid, s.af, s.stuff_count, s.fcrc, s.time_offset_brs_ns,
                    s.time_offset_crc_del_ns, s.flags, s.reserved, s.arbitration_data, s.fd_phase_data,
                    s.xl_phase_data);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.data_length);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.data);
  }
};

struct can_xl_error_frame_case : blfx_expected_images::can_xl_channel_error_frame_image {
  using type = blfx::can_xl_channel_error_frame;
  static type value(const part_bytes& p) {
    type s;
    s.header = header_value<can_xl_error_frame_case>();
    s.channel = pat<std::uint8_t>(1);
    s.validity_flags = pat<std::uint32_t>(2);
    s.error_code = pat<std::uint16_t>(3);
    s.error_position = pat<std::uint16_t>(4);
    s.message_flags = pat<std::uint32_t>(5);
    s.frame_length = pat<std::uint32_t>(6);
    s.id = pat<std::uint32_t>(7);
    s.ads = pat<std::uint8_t>(8);
    s.sdt = pat<std::uint8_t>(9);
    s.dlc = pat<std::uint16_t>(10);
    s.data_length = static_cast<std::uint16_t>(p[0].size());
    s.sbc = pat<std::uint16_t>(12);
    s.pcrc = pat<std::uint16_t>(13);
    s.vcid = pat<std::uint8_t>(14);
    s.af = pat<std::uint32_t>(15);
    s.fcrc = pat<std::uint32_t>(16);
    s.fcp = pat<std::uint8_t>(17);
    s.das = pat<std::uint8_t>(18);
    s.time_offset_arb2data_ns = pat<std::uint32_t>(19);
    s.time_offset_data2arb_ns = pat<std::uint32_t>(20);
    s.reserved = pat<std::uint32_t>(21);
    s.arbitration_data = timing(22);
    s.fd_phase_data = timing(23);
    s.xl_phase_data = timing(24);
    s.data = span_of(p[0]);
    return s;
  }
  template <class S>
  static auto tie(S& s) {
    return std::tie(s.channel, s.validity_flags, s.error_code, s.error_position, s.message_flags, s.frame_length,
                    s.id, s.ads, s.sdt, s.dlc, s.data_length, s.sbc, s.pcrc, s.vcid, s.af, s.fcrc, s.fcp, s.das,
                    s.time_offset_arb2data_ns, s.time_offset_data2arb_ns, s.reserved, s.arbitration_data,
                    s.fd_phase_data, s.xl_phase_data);
  }
  template <class S>
  static auto lengths(S& s) {
    return std::tie(s.data_length);
  }
  template <class S>
  static auto parts(S& s) {
    return std::tie(s.data);
  }
};

}  // namespace

BLFX_VARIABLE_TESTS(CanXlFrame, can_xl_frame_case)
BLFX_VARIABLE_TESTS(CanXlErrorFrame, can_xl_error_frame_case)
BLFX_VARIABLE_GAP_TEST(CanXlFrame, can_xl_frame_case)
BLFX_VARIABLE_GAP_TEST(CanXlErrorFrame, can_xl_error_frame_case)

namespace {

using blfx::object_flags;
constexpr object_flags clean = object_flags::none;
constexpr object_flags excess = object_flags::exceeds_documented_max;
constexpr object_flags inconsistent = object_flags::frame_inconsistent;

constexpr std::uint32_t remote = 1u << 4;
constexpr std::uint32_t fdf = 1u << 12;
constexpr std::uint32_t xlf = 1u << 22;

// A type-139 object with these flags and DLC and `length` data bytes (its
// data length member written from them), encoded and decoded: the decode's
// anomalies.
object_flags frame_flags(std::uint32_t flags, std::uint16_t dlc, std::size_t length) {
  auto s = can_xl_frame_case::value(make_parts({0}));
  const std::vector<std::byte> data(length, std::byte{0x5A});
  s.flags = flags;
  s.dlc = dlc;
  s.data_length = static_cast<std::uint16_t>(length);
  s.data = span_of(data);
  const auto bytes = encode(s);
  const auto d = decode_ok<blfx::can_xl_channel_frame>(bytes);
  EXPECT_EQ(d.data_length, std::optional<std::uint16_t>{static_cast<std::uint16_t>(length)});
  return d.anomalies;
}

// The same for type 140, its message flags in place of the flags.
object_flags error_frame_flags(std::uint32_t message_flags, std::uint16_t dlc, std::size_t length) {
  auto s = can_xl_error_frame_case::value(make_parts({0}));
  const std::vector<std::byte> data(length, std::byte{0x5A});
  s.message_flags = message_flags;
  s.dlc = dlc;
  s.data = span_of(data);
  return decode_ok<blfx::can_xl_channel_error_frame>(encode(s)).anomalies;
}

}  // namespace

// ---------------------------------------------------------------------------
// Type 139's relations (CAN_and_General §3.39): "For CAN-XL Frame valid
// payload length is always mDLC+1"; the DLC table for CAN and CAN FD
// frames; "The value is 0, if the message was an CAN remote frame"; the
// remote bit "only CAN"; the data's maximum 2048.

TEST(CanXlFrameRelations, XlDataLengthIsDlcPlusOne) {
  EXPECT_EQ(frame_flags(xlf, 4, 5), clean);
  EXPECT_EQ(frame_flags(xlf, 4, 6), inconsistent);
  EXPECT_EQ(frame_flags(xlf, 4, 4), inconsistent);
  EXPECT_EQ(frame_flags(xlf, 0, 1), clean);
  EXPECT_EQ(frame_flags(xlf, 0, 0), inconsistent);
  EXPECT_EQ(frame_flags(xlf, 2047, 2048), clean);
  // FDF beside XLF changes nothing: XLF selects the XL rule.
  EXPECT_EQ(frame_flags(xlf | fdf, 4, 5), clean);
}

// DLC + 1 computed without wrapping: DLC 0xFFFF asks for 65536 bytes, which
// a data length of 0 is not; the DLC is above 2047 too.
TEST(CanXlFrameRelations, XlDlcPlusOneDoesNotWrap) {
  EXPECT_EQ(frame_flags(xlf, 0xFFFF, 0), inconsistent | excess);
}

// DLC 2048 with 2049 data bytes: DLC + 1 holds; the DLC is above 2047 and
// the data above 2048, one flag.
TEST(CanXlFrameRelations, XlAboveTheMaximum) {
  EXPECT_EQ(frame_flags(xlf, 2048, 2049), excess);
  EXPECT_EQ(frame_flags(xlf, 2048, 2048), excess | inconsistent);
  // Data above 2048 bytes is flagged on its own, where the DLC is within
  // its limit.
  EXPECT_EQ(frame_flags(xlf, 2047, 2049), excess | inconsistent);
  EXPECT_EQ(frame_flags(0, 8, 2049), excess | inconsistent);
}

TEST(CanXlFrameRelations, CanTable) {
  for (std::uint16_t dlc = 0; dlc <= 8; ++dlc) {
    SCOPED_TRACE(dlc);
    EXPECT_EQ(frame_flags(0, dlc, dlc), clean);
    EXPECT_EQ(frame_flags(fdf, dlc, dlc), clean);
  }
  EXPECT_EQ(frame_flags(0, 5, 4), inconsistent);
  EXPECT_EQ(frame_flags(0, 5, 6), inconsistent);
  for (std::uint16_t dlc = 9; dlc <= 15; ++dlc) {
    SCOPED_TRACE(dlc);
    EXPECT_EQ(frame_flags(0, dlc, 8), clean);
    EXPECT_EQ(frame_flags(0, dlc, 12), inconsistent);
  }
}

TEST(CanXlFrameRelations, CanFdTable) {
  const std::size_t lengths[] = {12, 16, 20, 24, 32, 48, 64};  // DLC 9 to 15
  for (std::uint16_t dlc = 9; dlc <= 15; ++dlc) {
    SCOPED_TRACE(dlc);
    const std::size_t want = lengths[dlc - 9];
    EXPECT_EQ(frame_flags(fdf, dlc, want), clean);
    EXPECT_EQ(frame_flags(fdf, dlc, 8), inconsistent);
    EXPECT_EQ(frame_flags(fdf, dlc, want + 1), inconsistent);
  }
}

// A DLC above 15 has no table length: flagged above the maximum only.
TEST(CanXlFrameRelations, DlcOutsideTheTable) {
  for (const std::size_t length : {std::size_t{0}, std::size_t{8}, std::size_t{16}, std::size_t{64}}) {
    SCOPED_TRACE(length);
    EXPECT_EQ(frame_flags(0, 16, length), excess);
    EXPECT_EQ(frame_flags(fdf, 16, length), excess);
  }
}

// The remote bit is read first: length 0 whatever the DLC, no table, no XL
// rule; FDF or XLF beside it is inconsistent; its DLC limit is 15.
TEST(CanXlFrameRelations, RemoteFrames) {
  EXPECT_EQ(frame_flags(remote, 9, 0), clean);
  EXPECT_EQ(frame_flags(remote, 0, 0), clean);
  EXPECT_EQ(frame_flags(remote, 9, 1), inconsistent);
  EXPECT_EQ(frame_flags(remote, 3, 3), inconsistent);
  EXPECT_EQ(frame_flags(remote | fdf, 0, 0), inconsistent);
  EXPECT_EQ(frame_flags(remote | xlf, 100, 0), inconsistent | excess);
  EXPECT_EQ(frame_flags(remote, 16, 0), excess);
}

// Bits other than 4, 12 and 22 do not select a rule.
TEST(CanXlFrameRelations, OtherBitsIgnored) {
  const std::uint32_t others = ~(remote | fdf | xlf);
  EXPECT_EQ(frame_flags(others, 9, 8), clean);
  EXPECT_EQ(frame_flags(others | xlf, 9, 10), clean);
}

// The relations are checked only when the flags, the DLC and the data
// length are all present: the default image (DLC 0x8180 on a CAN frame)
// cut inside its flags reads as short only; cut after them, flagged too.
TEST(CanXlFrameRelations, OnlyWhenFlagsDlcAndLengthPresent) {
  const auto full = var_image<can_xl_frame_case>(default_parts<can_xl_frame_case>());
  const auto cut_in_flags = std::vector<std::byte>(full.begin(), full.begin() + 82);
  auto a = cut_in_flags;
  put(a, 8, a.size(), 4);
  EXPECT_EQ(decode_ok<blfx::can_xl_channel_frame>(a).anomalies, object_flags::fixed_part_short);
  auto b = std::vector<std::byte>(full.begin(), full.begin() + 84);
  put(b, 8, b.size(), 4);
  EXPECT_EQ(decode_ok<blfx::can_xl_channel_frame>(b).anomalies, object_flags::fixed_part_short | excess);
}

// Type 140 checks no relation (its data length "depends on error position",
// §3.40): its CAN XL bit is mMessageFlags bit 6, and neither it nor any
// other bit makes a DLC and data length disagree; only the maximum counts.
TEST(CanXlErrorFrame, NoRelationChecked) {
  for (const std::uint32_t flags : {0u, 1u << 6, 1u << 22, 1u << 4, 0xFFFFFFFFu}) {
    SCOPED_TRACE(flags);
    EXPECT_EQ(error_frame_flags(flags, 4, 0), clean);
    EXPECT_EQ(error_frame_flags(flags, 0xFFFF, 7), clean);
    EXPECT_EQ(error_frame_flags(flags, 2, 2048), clean);
  }
  EXPECT_EQ(error_frame_flags(1u << 6, 2048, 2049), excess);
}

// ---------------------------------------------------------------------------
// The version-3 header's static size (CAN_and_General §3.1.4): written as
// 104 (139) and 112 (140) whatever the struct holds, decoded as found.

TEST(CanXlFrame, StaticSizeWritten104) {
  const auto parts = make_parts({5});
  for (const std::uint16_t held : {std::uint16_t{0}, std::uint16_t{12}, std::uint16_t{0xFFFF}}) {
    SCOPED_TRACE(held);
    auto s = can_xl_frame_case::value(parts);
    s.header.client_index_or_static_size = held;
    const auto bytes = encode(s);
    EXPECT_EQ(bytes, var_image<can_xl_frame_case>(parts));
    EXPECT_EQ(std::to_integer<int>(bytes[6]), 3);  // header version 3
    EXPECT_EQ(std::to_integer<int>(bytes[20]), 104);
    EXPECT_EQ(std::to_integer<int>(bytes[21]), 0);
  }
}

TEST(CanXlErrorFrame, StaticSizeWritten112) {
  const auto parts = make_parts({5});
  for (const std::uint16_t held : {std::uint16_t{0}, std::uint16_t{12}, std::uint16_t{0xFFFF}}) {
    SCOPED_TRACE(held);
    auto s = can_xl_error_frame_case::value(parts);
    s.header.client_index_or_static_size = held;
    const auto bytes = encode(s);
    EXPECT_EQ(bytes, var_image<can_xl_error_frame_case>(parts));
    EXPECT_EQ(std::to_integer<int>(bytes[20]), 112);
    EXPECT_EQ(std::to_integer<int>(bytes[21]), 0);
  }
}

// ---------------------------------------------------------------------------
// The data: its length member is 2 bytes, so a span above 65535 bytes is
// refused and nothing is written; 2049 to 65535 bytes are written as they
// are (a decode flags them); the data span wins over data_length.

TEST(CanXlFrame, DataSpanWinsOverDataLength) {
  const auto parts = make_parts({3});
  auto s = can_xl_frame_case::value(parts);
  s.data_length = 7;
  const auto d = decode_ok<blfx::can_xl_channel_frame>(encode(s));
  EXPECT_EQ(d.data_length, std::optional<std::uint16_t>{3});
  ASSERT_TRUE(d.data.has_value());
  EXPECT_EQ(d.data->size(), 3u);
}

template <class S, class Case>
void check_data_widths() {
  for (const std::size_t n : {std::size_t{2049}, std::size_t{65535}}) {
    SCOPED_TRACE(n);
    const std::vector<std::byte> data(n, std::byte{0x33});
    auto s = Case::value(make_parts({0}));
    s.data = span_of(data);
    const auto bytes = encode(s);
    EXPECT_EQ(bytes.size(), S::disk_fixed_size + n);
    const auto d = decode_ok<S>(bytes);
    EXPECT_TRUE(blfx::has(d.anomalies, excess));
    ASSERT_TRUE(d.data.has_value());
    EXPECT_EQ(d.data->size(), n);
  }
  const std::vector<std::byte> data(65536, std::byte{0x33});
  auto s = Case::value(make_parts({0}));
  s.data = span_of(data);
  const auto size = s.encoded_size(blfx::encode_options{});
  ASSERT_FALSE(size.has_value());
  EXPECT_EQ(size.error().code, blfx::errc::invalid_object);
  std::vector<std::byte> out(S::disk_fixed_size + 65536, std::byte{0xEE});
  const auto e = s.encode_to(out, blfx::encode_options{});
  ASSERT_FALSE(e.has_value());
  EXPECT_EQ(e.error().code, blfx::errc::invalid_object);
  EXPECT_EQ(out, std::vector<std::byte>(out.size(), std::byte{0xEE}));
}

TEST(CanXlFrame, DataWidths) { check_data_widths<blfx::can_xl_channel_frame, can_xl_frame_case>(); }
TEST(CanXlErrorFrame, DataWidths) { check_data_widths<blfx::can_xl_channel_error_frame, can_xl_error_frame_case>(); }

// A data span lying in the output is invalid_argument, refused before
// anything is written; trailing bytes may lie there (format-notes §11).
template <class S, class Case>
void check_in_place() {
  const auto parts = make_parts({5});
  const std::vector<std::byte> tail{std::byte{0x61}, std::byte{0x62}, std::byte{0x63}};
  const auto image = var_image<Case>(parts, tail);
  {
    std::vector<std::byte> buffer = image;
    auto s = decode_ok<S>(buffer);  // data and trailing are views into `buffer`
    const auto before = buffer;
    const auto e = s.encode_to(buffer, blfx::encode_options{});
    ASSERT_FALSE(e.has_value());
    EXPECT_EQ(e.error().code, blfx::errc::invalid_argument);
    EXPECT_EQ(buffer, before);
  }
  {
    std::vector<std::byte> buffer = image;
    auto s = decode_ok<S>(buffer);
    const std::vector<std::byte> data(parts[0]);
    s.data = span_of(data);  // only the trailing bytes lie in the output
    ASSERT_TRUE(s.encode_to(buffer, blfx::encode_options{}).has_value());
    EXPECT_EQ(buffer, image);
  }
}

TEST(CanXlFrame, InPlace) { check_in_place<blfx::can_xl_channel_frame, can_xl_frame_case>(); }
TEST(CanXlErrorFrame, InPlace) { check_in_place<blfx::can_xl_channel_error_frame, can_xl_error_frame_case>(); }
