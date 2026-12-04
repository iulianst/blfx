// Hostile valid data bytes and extension data offsets of the CAN FD 64
// objects, types 101 (CAN_and_General §3.4) and 104 (§3.7), through the
// public API (docs/format-notes.md §13). Both members are file fields: the
// data is at most 64 bytes and is cut at the object's end, the extension
// block is read only when its 8 bytes lie inside the object, and an object
// shorter than its fixed part uses neither member. Nothing is allocated
// from either (the data is a view into the object). Every test runs for
// both types; each names the field it attacks.
#include <blfx/object.hpp>
#include <blfx/objects/can.hpp>
#include <blfx/visit.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace {

using blfx::errc;
using blfx::fd64_form;
using blfx::object_flags;

struct message_case {
  using type = blfx::can_fd_message64;
  static constexpr std::uint32_t number = 101;
  static constexpr std::size_t fixed = 72;
  static constexpr std::size_t valid_at = 34;
  static constexpr std::size_t offset_at = 67;
};

struct error_frame_case {
  using type = blfx::can_fd_error_frame64;
  static constexpr std::uint32_t number = 104;
  static constexpr std::size_t fixed = 76;
  static constexpr std::size_t valid_at = 34;
  static constexpr std::size_t offset_at = 42;
};

void put(std::vector<std::byte>& v, std::size_t at, std::uint64_t value, std::size_t width) {
  for (std::size_t i = 0; i < width; ++i) {
    v.at(at + i) = static_cast<std::byte>((value >> (8 * i)) & 0xFF);
  }
}

// Byte i of an object: its own index, so a slice read from the wrong place
// shows.
constexpr std::byte fill(std::size_t i) { return static_cast<std::byte>((i * 7 + 3) & 0xFF); }

// An object of `osz` bytes of type C::number: its header, every byte after
// it fill(i), then the valid data bytes and offset members (when the object
// holds them).
template <class C>
std::vector<std::byte> object(std::size_t osz, std::size_t valid, std::size_t offset) {
  std::vector<std::byte> v(osz);
  for (std::size_t i = 0; i < osz; ++i) {
    v[i] = fill(i);
  }
  put(v, 0, 0x4A424F4C, 4);
  put(v, 4, 32, 2);
  put(v, 6, 1, 2);
  put(v, 8, osz, 4);
  put(v, 12, C::number, 4);
  if (C::valid_at < osz) {
    put(v, C::valid_at, valid, 1);
  }
  if (C::offset_at < osz) {
    put(v, C::offset_at, offset, 1);
  }
  return v;
}

template <class C>
typename C::type decode_ok(const std::vector<std::byte>& bytes) {
  auto view = blfx::object_view::from_bytes(bytes);
  if (!view) {
    throw std::runtime_error(view.error().message);
  }
  auto d = blfx::decode<typename C::type>(view.value());
  if (!d) {
    throw std::runtime_error(d.error().message);
  }
  return std::move(d).value();
}

std::vector<std::byte> slice(const std::vector<std::byte>& v, std::size_t at, std::size_t n) {
  return {v.begin() + static_cast<std::ptrdiff_t>(at), v.begin() + static_cast<std::ptrdiff_t>(at + n)};
}

std::optional<blfx::can_fd_ext_frame_data> block_at(const std::vector<std::byte>& v, std::size_t at) {
  auto u32 = [&v](std::size_t a) {
    std::uint32_t x = 0;
    for (std::size_t i = 0; i < 4; ++i) {
      x |= std::uint32_t{std::to_integer<std::uint8_t>(v.at(a + i))} << (8 * i);
    }
    return x;
  };
  return blfx::can_fd_ext_frame_data{u32(at), u32(at + 4)};
}

template <class T>
std::vector<std::byte> data_of(const T& s) {
  if (!s.data) {
    throw std::runtime_error("no data");
  }
  return {s.data->begin(), s.data->end()};
}

// A valid data bytes member of 200 in an object that holds 200 bytes after
// its fixed part: the data is the first 64 of them, the object is flagged
// exceeds_documented_max (not data_truncated), and the rest is trailing.
template <class C>
void valid_data_bytes_200() {
  const std::size_t osz = C::fixed + 200 + 8;
  const auto in = object<C>(osz, 200, 0);
  const auto s = decode_ok<C>(in);
  EXPECT_EQ(data_of(s), slice(in, C::fixed, 64));
  EXPECT_EQ(s.anomalies, object_flags::exceeds_documented_max);
  EXPECT_FALSE(s.ext_frame_data.has_value());
  EXPECT_EQ(s.trailing.size(), osz - C::fixed - 64);
  EXPECT_EQ(s.valid_data_bytes, std::optional<std::uint8_t>{200});
}

TEST(CanFd64Hostile, ValidDataBytes200Uses64) {
  valid_data_bytes_200<message_case>();
  valid_data_bytes_200<error_frame_case>();
}

// 64 valid data bytes in an object only 8 bytes longer than its fixed part
// (101: 80 bytes): the data is those 8 bytes, flagged data_truncated, no
// trailing bytes. Every cut from the fixed part on gives the bytes there.
template <class C>
void valid_data_bytes_past_end() {
  for (std::size_t held = 0; held <= 64; ++held) {
    const std::size_t osz = C::fixed + held;
    const auto in = object<C>(osz, 64, 0);
    const auto s = decode_ok<C>(in);
    EXPECT_EQ(data_of(s), slice(in, C::fixed, held)) << held;
    EXPECT_EQ(s.anomalies, held < 64 ? object_flags::data_truncated : object_flags::none) << held;
    EXPECT_TRUE(s.trailing.empty()) << held;
  }
}

TEST(CanFd64Hostile, ValidDataBytesPastObjectEndTruncated) {
  valid_data_bytes_past_end<message_case>();
  valid_data_bytes_past_end<error_frame_case>();
}

// An offset of 255 in a 144-byte object, and the offsets 1 to 7 bytes too
// far for the block to fit: no block, nothing flagged. The offset that
// leaves exactly 8 bytes gives the block.
template <class C>
void ext_offset_past_end() {
  {
    const auto in = object<C>(144, 8, 255);
    const auto s = decode_ok<C>(in);
    EXPECT_FALSE(s.ext_frame_data.has_value());
    EXPECT_EQ(s.anomalies, object_flags::none);
  }
  for (std::size_t osz : {C::fixed + 8 + 8, std::size_t{144}, std::size_t{255}, std::size_t{262}}) {
    for (std::size_t past = 1; past <= 7; ++past) {
      const std::size_t offset = osz - 8 + past;
      if (offset > 255) {
        continue;
      }
      const auto in = object<C>(osz, 8, offset);
      const auto s = decode_ok<C>(in);
      EXPECT_FALSE(s.ext_frame_data.has_value()) << osz << " " << offset;
      EXPECT_EQ(s.trailing.size(), osz - C::fixed - 8) << osz << " " << offset;
    }
    if (osz - 8 <= 255) {
      const auto in = object<C>(osz, 8, osz - 8);
      const auto s = decode_ok<C>(in);
      EXPECT_EQ(s.ext_frame_data, block_at(in, osz - 8)) << osz;
      EXPECT_TRUE(s.trailing.empty()) << osz;
    }
  }
}

TEST(CanFd64Hostile, ExtDataOffsetPastObjectEndAbsent) {
  ext_offset_past_end<message_case>();
  ext_offset_past_end<error_frame_case>();
}

// An offset of 40, inside the fixed part: the block is read from 40 (bytes
// that are also members), flagged ext_overlaps. An offset inside the
// header (8) likewise. Offset 0 means no block, whatever the bytes at the
// structure's own place hold.
template <class C>
void ext_offset_inside() {
  for (std::size_t offset : {std::size_t{40}, std::size_t{8}, C::fixed, C::fixed + 7}) {
    const auto in = object<C>(144, 8, offset);
    const auto s = decode_ok<C>(in);
    EXPECT_EQ(s.ext_frame_data, block_at(in, offset)) << offset;
    EXPECT_EQ(s.anomalies, object_flags::ext_overlaps) << offset;
    EXPECT_EQ(s.trailing.size(), 144 - std::max(C::fixed + 8, offset + 8)) << offset;
  }
  {
    // At the data's end exactly: no overlap.
    const auto in = object<C>(144, 8, C::fixed + 8);
    const auto s = decode_ok<C>(in);
    EXPECT_EQ(s.ext_frame_data, block_at(in, C::fixed + 8));
    EXPECT_EQ(s.anomalies, object_flags::none);
  }
  {
    // The overlap is judged against at most 64 data bytes: 200 valid data
    // bytes and the block right after 64 do not overlap.
    const std::size_t offset = C::fixed + 64;
    const auto in = object<C>(offset + 8, 200, offset);
    const auto s = decode_ok<C>(in);
    EXPECT_EQ(s.ext_frame_data, block_at(in, offset));
    EXPECT_EQ(s.anomalies, object_flags::exceeds_documented_max);
  }
  const auto zero_in = object<C>(160, 8, 0);
  const auto zero = decode_ok<C>(zero_in);
  EXPECT_FALSE(zero.ext_frame_data.has_value());
  EXPECT_EQ(zero.anomalies, object_flags::none);
  EXPECT_EQ(zero.trailing.size(), 160 - C::fixed - 8);
}

TEST(CanFd64Hostile, ExtDataOffsetInsideFixedPartOverlaps) {
  ext_offset_inside<message_case>();
  ext_offset_inside<error_frame_case>();
}

// Objects of 32 bytes up to one byte short of the fixed part, with 64
// valid data bytes and an offset of 40 (inside every one from 48 bytes on)
// where the object holds those members: no data, no block, fixed_part_short.
template <class C>
void object_size_inside_fixed_part() {
  for (std::size_t osz = 32; osz < C::fixed; ++osz) {
    const auto in = object<C>(osz, 64, 40);
    const auto s = decode_ok<C>(in);
    EXPECT_FALSE(s.data.has_value()) << osz;
    EXPECT_FALSE(s.ext_frame_data.has_value()) << osz;
    EXPECT_EQ(s.anomalies, object_flags::fixed_part_short) << osz;
  }
}

TEST(CanFd64Hostile, ObjectSizeInsideFixedPartUsesNeitherMember) {
  object_size_inside_fixed_part<message_case>();
  object_size_inside_fixed_part<error_frame_case>();
}

// Every object size from 32 to 300 bytes against valid data bytes and
// offsets around every bound: the decode never fails, the data is
// [fixed, fixed + min(valid, 64)) cut at the object's end, the block is
// present exactly when its offset is not 0 and its 8 bytes lie inside the
// object, the data gap lies between the data's end and a block after it,
// and the trailing bytes run from the later of the two ends. Run
// under ASan, so a read past the object's bytes shows.
template <class C>
void every_size_and_offset() {
  for (std::size_t osz = 32; osz <= 300; ++osz) {
    for (std::size_t valid : std::initializer_list<std::size_t>{0, 1, 8, 63, 64, 65, 200, 255}) {
      for (std::size_t offset : {std::size_t{0}, std::size_t{1}, std::size_t{31}, std::size_t{40}, C::fixed - 1,
                                 C::fixed, C::fixed + 8, std::size_t{136}, std::size_t{140}, osz - 8, osz - 7,
                                 std::size_t{255}}) {
        if (offset > 255) {
          continue;
        }
        const auto in = object<C>(osz, valid, offset);
        // Exactly osz bytes on the heap, so ASan sees a read past them.
        auto view = blfx::object_view::from_bytes(in);
        ASSERT_TRUE(view.has_value());
        auto d = blfx::decode<typename C::type>(view.value());
        ASSERT_TRUE(d.has_value()) << osz << " " << valid << " " << offset;
        const auto& s = d.value();
        if (osz < C::fixed) {
          EXPECT_FALSE(s.data.has_value());
          EXPECT_FALSE(s.ext_frame_data.has_value());
          continue;
        }
        const std::size_t named = std::min<std::size_t>(valid, 64);
        const std::size_t held = std::min(named, osz - C::fixed);
        EXPECT_EQ(data_of(s), slice(in, C::fixed, held)) << osz << " " << valid << " " << offset;
        const bool block = offset != 0 && offset + 8 <= osz;
        EXPECT_EQ(s.ext_frame_data.has_value(), block) << osz << " " << valid << " " << offset;
        std::size_t end = C::fixed + held;
        if (block) {
          EXPECT_EQ(s.ext_frame_data, block_at(in, offset));
          end = std::max(end, offset + 8);
        }
        EXPECT_EQ(s.trailing.size(), osz - end) << osz << " " << valid << " " << offset;
        object_flags want = object_flags::none;
        if (valid > 64) {
          want = want | object_flags::exceeds_documented_max;
        }
        if (held < named) {
          want = want | object_flags::data_truncated;
        }
        if (block && offset < C::fixed + named) {
          want = want | object_flags::ext_overlaps;
        }
        // The data gap: from the data's end up to a block starting after it;
        // flagged when it holds a non-zero byte and the block is not at the
        // fixed part + 64 (the one place the full form writes it back).
        const bool gap = block && offset > C::fixed + held;
        EXPECT_EQ(s.data_gap.has_value(), gap) << osz << " " << valid << " " << offset;
        if (gap) {
          const auto g = slice(in, C::fixed + held, offset - C::fixed - held);
          EXPECT_EQ(std::vector<std::byte>(s.data_gap->begin(), s.data_gap->end()), g);
          if (offset != C::fixed + 64 &&
              std::any_of(g.begin(), g.end(), [](std::byte b) { return b != std::byte{0}; })) {
            want = want | object_flags::data_gap_dropped;
          }
        }
        EXPECT_EQ(s.anomalies, want) << osz << " " << valid << " " << offset;
      }
    }
  }
}

TEST(CanFd64Hostile, EverySizeValidDataBytesAndExtDataOffset) {
  every_size_and_offset<message_case>();
  every_size_and_offset<error_frame_case>();
}

// Data of 65 bytes, one more than the valid data bytes member allows:
// invalid_object in both forms, from encoded_size() and encode_to(), and
// nothing is written. 64 bytes are written.
template <class C>
void data_span_above_64() {
  std::vector<std::byte> d(65, std::byte{0x42});
  typename C::type s;
  s.data = std::span<const std::byte>(d);
  for (fd64_form f : {fd64_form::full, fd64_form::compact}) {
    blfx::encode_options o;
    o.can_fd_form = f;
    auto size = s.encoded_size(o);
    ASSERT_FALSE(size.has_value());
    EXPECT_EQ(size.error().code, errc::invalid_object);
    std::vector<std::byte> out(400, std::byte{0xEE});
    const auto before = out;
    auto e = s.encode_to(out, o);
    ASSERT_FALSE(e.has_value());
    EXPECT_EQ(e.error().code, errc::invalid_object);
    EXPECT_EQ(out, before);
    s.data = std::span<const std::byte>(d).first(64);
    EXPECT_TRUE(s.encoded_size(o).has_value());
    s.data = std::span<const std::byte>(d);
  }
}

TEST(CanFd64Hostile, DataSpanAbove64Refused) {
  data_span_above_64<message_case>();
  data_span_above_64<error_frame_case>();
}

// visit() hands every hostile object above to the visitor typed (none of
// these fail a decode); one shorter than the header goes opaque, flagged.
TEST(CanFd64Hostile, ObjectShorterThanHeaderOpaque) {
  for (std::uint32_t type : {101u, 104u}) {
    std::vector<std::byte> in(24, std::byte{0});
    put(in, 0, 0x4A424F4C, 4);
    put(in, 4, 32, 2);
    put(in, 6, 1, 2);
    put(in, 8, 24, 4);
    put(in, 12, type, 4);
    auto view = blfx::object_view::from_bytes(in);
    ASSERT_TRUE(view.has_value());
    const auto flags = blfx::visit(view.value(), [](const auto& x) -> object_flags {
      if constexpr (std::is_same_v<std::decay_t<decltype(x)>, blfx::object_view>) {
        return x.anomalies();
      } else {
        return object_flags::none;
      }
    });
    EXPECT_TRUE(blfx::has(flags, object_flags::typed_unavailable)) << type;
    EXPECT_TRUE(blfx::has(flags, object_flags::typed_decode_failed)) << type;
  }
}

}  // namespace
