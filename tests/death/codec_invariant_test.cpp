// Layout rows the typed-decode framework refuses as internal errors
// (docs/format-notes.md §11): a variable part's length member must be 2 or 4
// bytes wide, lie inside the fixed part, and count units of at least one
// byte. A row breaking that is a bug in blfx's own tables, not a property
// of the file, so the framework aborts rather than report corrupt_object;
// it checks the rows before it looks at the object, so even an object
// shorter than its fixed part aborts. Likewise a typed struct whose type has
// no row in the type table. Built on Linux (gtest death tests) against a
// static blfx.
#include "blf_builder.hpp"

#include "types/codec_common.hpp"

#include <blfx/object.hpp>
#include <blfx/object_type.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace {

namespace d = blfx::detail;

constexpr d::type_row row{200, "", 1, 32, 56, 0, 0, false, d::layout_kind::variable, 1, ""};

// Decodes a type-200 object of `osz` bytes (length member 0 wherever it
// lies) with the one part row `part`.
void decode_with(const d::variable_part_row& part, std::uint32_t osz) {
  const std::vector<std::byte> bytes = blfx::test::make_object(200, osz, 3);
  std::vector<std::byte> o = bytes;
  for (std::size_t i = 32; i < o.size() && i < 56; ++i) {
    o[i] = std::byte{0};
  }
  auto view = blfx::object_view::from_bytes(o);
  blfx::object_header header;
  auto t = d::begin_decode(view.value(), row, header);
  const std::array<d::variable_part_row, 1> rows{part};
  (void)d::take_parts(t.value(), 56, std::span<const d::variable_part_row>{rows});
}

// The same through the wide-text take (type 118's).
void decode_wide_with(const d::variable_part_row& part, std::uint32_t osz) {
  const std::vector<std::byte> bytes = blfx::test::make_object(200, osz, 3);
  std::vector<std::byte> o = bytes;
  for (std::size_t i = 32; i < o.size() && i < 56; ++i) {
    o[i] = std::byte{0};
  }
  auto view = blfx::object_view::from_bytes(o);
  blfx::object_header header;
  auto t = d::begin_decode(view.value(), row, header);
  const std::array<d::variable_part_row, 1> rows{part};
  (void)d::take_wide_parts(t.value(), 56, std::span<const d::variable_part_row>{rows});
}

// Checks and writes one part of 4 bytes with the row `part`.
void encode_with(const d::variable_part_row& part, bool write) {
  const std::array<d::variable_part_row, 1> rows{part};
  const std::array<std::byte, 4> data{};
  const std::array<d::part_plan, 1> parts{d::part_plan{std::span<const std::byte>{data}, 1, 1, data.size()}};
  if (write) {
    std::vector<std::byte> out(64);
    d::write_parts(out, 56, rows, parts);
  } else {
    (void)d::check_length_widths(rows, parts);
  }
}

constexpr d::variable_part_row unit_zero{"p", 48, 4, 0, 0, 0};
constexpr d::variable_part_row width_three{"p", 48, 3, 1, 0, 0};
constexpr d::variable_part_row width_eight{"p", 48, 8, 1, 0, 0};
constexpr d::variable_part_row past_fixed_part{"p", 54, 4, 1, 0, 0};  // 54..57, the fixed part ends at 56
constexpr d::variable_part_row good{"p", 52, 4, 1, 0, 0};

}  // namespace

TEST(CodecInvariantDeathTest, UnitZero) {
  EXPECT_DEATH(decode_with(unit_zero, 64), "internal error");
  EXPECT_DEATH(decode_with(unit_zero, 40), "internal error");  // shorter than the fixed part
  EXPECT_DEATH(decode_wide_with(unit_zero, 64), "internal error");
  EXPECT_DEATH(decode_wide_with(unit_zero, 40), "internal error");
  EXPECT_DEATH(encode_with(unit_zero, false), "internal error");
  EXPECT_DEATH(encode_with(unit_zero, true), "internal error");
}

TEST(CodecInvariantDeathTest, LengthWidthNotTwoOrFour) {
  for (const auto& r : {width_three, width_eight}) {
    EXPECT_DEATH(decode_with(r, 64), "internal error");
    EXPECT_DEATH(decode_with(r, 40), "internal error");
    EXPECT_DEATH(decode_wide_with(r, 64), "internal error");
    EXPECT_DEATH(encode_with(r, false), "internal error");
    EXPECT_DEATH(encode_with(r, true), "internal error");
  }
}

TEST(CodecInvariantDeathTest, LengthMemberOutsideFixedPart) {
  EXPECT_DEATH(decode_with(past_fixed_part, 64), "internal error");
  EXPECT_DEATH(decode_with(past_fixed_part, 40), "internal error");
  EXPECT_DEATH(decode_wide_with(past_fixed_part, 64), "internal error");
  EXPECT_DEATH(decode_wide_with(past_fixed_part, 40), "internal error");
}

// The type-table row of a typed struct's type: a type blfx has no row for
// (300) is an internal error; a typed type (129) has its row.
TEST(CodecInvariantDeathTest, TypedTypeWithoutTableRow) {
  EXPECT_DEATH((void)d::typed_row_of(static_cast<blfx::object_type>(300)), "internal error");
  EXPECT_EQ(d::typed_row_of(blfx::object_type::can_settings_changed).number, 129u);
}

// A valid row decodes and encodes without dying.
TEST(CodecInvariant, ValidRowPasses) {
  decode_with(good, 64);
  decode_with(good, 40);
  decode_wide_with(good, 64);
  decode_wide_with(good, 40);
  encode_with(good, false);
  encode_with(good, true);
}
