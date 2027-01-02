// Why an encode refuses a struct, in words: the code and the whole message
// of every refusal the variable-length and the CAN FD 64 codecs make
// themselves, each with the value it names. The object tests check the
// codes where the rules are; here each message is pinned once.
#include <blfx/objects/can.hpp>
#include <blfx/objects/ethernet.hpp>
#include <blfx/objects/general.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace {

using blfx::errc;

void expect_error(const blfx::result<void>& r, errc code, const std::string& message) {
  ASSERT_FALSE(r.has_value()) << message;
  EXPECT_EQ(r.error().code, code) << message;
  EXPECT_EQ(r.error().message, message);
}

template <class S>
void expect_refused(const S& s, const blfx::encode_options& o, errc code, const std::string& message) {
  const auto size = s.encoded_size(o);
  ASSERT_FALSE(size.has_value()) << message;
  EXPECT_EQ(size.error().code, code) << message;
  EXPECT_EQ(size.error().message, message);
  std::vector<std::byte> out(4096, std::byte{0xEE});
  const auto before = out;
  expect_error(s.encode_to(out, o), code, message);
  EXPECT_EQ(out, before) << message;
}

TEST(EncodeRefusal, CanFd64) {
  std::array<std::byte, 80> bytes{};
  const blfx::encode_options o;
  blfx::encode_options odd;
  odd.can_fd_form = static_cast<blfx::fd64_form>(-7);
  expect_refused(blfx::can_fd_message64{}, odd, errc::invalid_argument, "unknown CAN FD 64 form -7");

  blfx::can_fd_message64 s;
  s.data = std::span<const std::byte>(bytes).first(65);
  expect_refused(s, o, errc::invalid_object,
                 "CAN FD 64 data of 65 bytes: the valid data bytes member allows at most 64");

  blfx::can_fd_message64 cut;
  cut.anomalies = blfx::object_flags::fixed_part_short;
  cut.data = std::span<const std::byte>(bytes).first(3);
  expect_refused(cut, o, errc::invalid_object,
                 "a CAN FD 64 struct flagged fixed_part_short holds data, a data gap or an extension block (clear the "
                 "flag to write them)");

  std::vector<std::byte> out(144);
  s.data = std::span<const std::byte>(out).subspan(100, 8);
  expect_error(s.encode_to(out, o), errc::invalid_argument,
               "the CAN FD 64 data lies in the output buffer (only the trailing bytes may)");
  s.data = std::span<const std::byte>(bytes).first(60);
  s.data_gap = std::span<const std::byte>(out).subspan(100, 4);
  s.ext_frame_data.emplace();
  expect_error(s.encode_to(out, o), errc::invalid_argument,
               "the CAN FD 64 data gap lies in the output buffer and the full form writes it back (only the trailing "
               "bytes may lie there)");
  expect_error(s.encode_to(std::span<std::byte>(out).first(143), o), errc::invalid_argument,
               "the output holds 143 bytes, the object 144");
}

TEST(EncodeRefusal, VariableLength) {
  std::vector<std::byte> bytes(70000);
  const blfx::encode_options o;
  blfx::ethernet_frame_ex s;
  s.kind = static_cast<blfx::object_type>(4000000000u);
  expect_refused(s, o, errc::invalid_object,
                 "the struct's kind 4000000000 is not one of the type numbers it is written as");

  blfx::ethernet_frame_ex cut;
  cut.anomalies = blfx::object_flags::fixed_part_short;
  cut.frame_data = std::span<const std::byte>(bytes).first(3);
  expect_refused(cut, o, errc::invalid_object,
                 "a struct flagged fixed_part_short holds a variable part (clear the flag to write its fixed part and "
                 "parts)");

  blfx::ethernet_frame_ex full;
  full.frame_data = std::span<const std::byte>(bytes);
  const auto size = full.encoded_size(o);
  ASSERT_FALSE(size.has_value());
  EXPECT_EQ(size.error().code, errc::invalid_object);
  EXPECT_NE(size.error().message.find(" of 70000 units does not fit its 2-byte length member"), std::string::npos)
      << size.error().message;

  std::vector<std::byte> out(64 + 20);
  full.frame_data = std::span<const std::byte>(out).first(20);
  expect_error(full.encode_to(out, o), errc::invalid_argument,
               "a variable part lies in the output buffer (only the trailing bytes may)");
  full.frame_data = std::span<const std::byte>(bytes).first(20);
  expect_error(full.encode_to(std::span<std::byte>(out).first(83), o), errc::invalid_argument,
               "the output holds 83 bytes, the object 84");
}

TEST(EncodeRefusal, WideText) {
  blfx::test_structure s;
  s.name = blfx::wide_text(u"a");
  blfx::encode_options odd;
  odd.wide_char_width = -3;
  expect_refused(s, odd, errc::invalid_argument, "wide character width -3 is not 2 or 4");

  blfx::encode_options narrow;
  narrow.wide_char_width = 2;
  std::array<std::byte, 3> extra{};
  s.trailing = extra;
  expect_refused(s, narrow, errc::invalid_object,
                 "an object of wide-text parts cannot hold trailing bytes after them: its width is read from its size");

  s.trailing = {};
  const char16_t alone[] = {0xD800, 0};
  s.name = blfx::wide_text(std::u16string_view(alone, 1));
  blfx::encode_options wide;
  wide.wide_char_width = 4;
  const auto size = s.encoded_size(wide);
  ASSERT_FALSE(size.has_value());
  EXPECT_EQ(size.error().code, errc::invalid_object);
  EXPECT_TRUE(size.error().message.starts_with("wide text part ")) << size.error().message;
  EXPECT_TRUE(size.error().message.ends_with(" holds an unpaired surrogate or a value that is no character, and cannot "
                                             "be converted from 2 to 4 bytes per character"))
      << size.error().message;
}

// The span a provider gives, through encode_with().
blfx::result<std::span<std::byte>> give(void* context, std::uint64_t) {
  return *static_cast<std::span<std::byte>*>(context);
}

TEST(EncodeRefusal, ProviderSpan) {
  std::vector<std::byte> out(200);
  std::span<std::byte> given(out);
  const blfx::output_provider provider(&given, &give);
  expect_error(blfx::can_fd_message64{}.encode_with({}, provider), errc::invalid_argument,
               "the output provider gave 200 bytes for an object of 144 (exactly that many are needed)");
}

}  // namespace
