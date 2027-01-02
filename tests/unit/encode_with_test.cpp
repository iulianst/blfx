// encode_with() on the typed structs (blfx/objects/*.hpp) and its detection
// by writer::write (blfx/writer.hpp, detail::encodable_with): one
// size-and-encode call through an output_provider (blfx/options.hpp) gives
// the bytes encoded_size() and encode_to() give, asks for them once, and
// refuses a span of any other size without writing; the writer calls it
// instead of the two calls for a type that has it, and keeps the two calls
// for a type that has none, another return type, or takes the provider by
// value. Public API only, but for the checks of how the writer placed an
// object (BLFX_TEST_INTERNAL: a static blfx).
#if BLFX_TEST_INTERNAL
#include "api/writer_access.hpp"
#endif
#include "blf_builder.hpp"
#include "expected_images.hpp"
#include "failing_sink.hpp"
#include "object_read.hpp"
#include "writer_helpers.hpp"

#include <blfx/config.hpp>
#include <blfx/object.hpp>
#include <blfx/objects/can.hpp>
#include <blfx/objects/ethernet.hpp>
#include <blfx/objects/flexray.hpp>
#include <blfx/objects/general.hpp>
#include <blfx/objects/lin.hpp>
#include <blfx/options.hpp>
#include <blfx/visit.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using blfx::encode_options;
using blfx::errc;
using blfx::fd64_form;
using blfx::output_provider;
using blfx::detail::type_list;
using blfx::detail::typed_structs;

template <class... Ts>
constexpr std::size_t count_of(type_list<Ts...>) {
  return sizeof...(Ts);
}
static_assert(count_of(typed_structs{}) == 111);

// 2. Every blfx typed struct is detected as encoding in one call.
template <class... Ts>
constexpr bool all_encodable_with(type_list<Ts...>) {
  return (blfx::detail::encodable_with<Ts> && ...);
}
static_assert(all_encodable_with(typed_structs{}));

// A caller-built provider over its own buffer: each request is counted and
// answered with a buffer of `give(size)` bytes of 0xA5 (the size asked for
// unless a test says otherwise).
struct buffer_provider {
  std::vector<std::byte> buffer;
  int calls = 0;
  std::uint64_t asked = 0;
  std::int64_t delta = 0;     // the span given holds size + delta bytes
  bool give_empty = false;    // an empty span instead
  bool null_data = false;     // a span of the size asked for, without data
  bool fail = false;          // errc::io_error instead of a span

  static blfx::result<std::span<std::byte>> request(void* context, std::uint64_t size) {
    auto& p = *static_cast<buffer_provider*>(context);
    ++p.calls;
    p.asked = size;
    if (p.fail) {
      return blfx::detail::error_result<std::span<std::byte>>(
          blfx::error{errc::io_error, 0, 0, 0, false, "the caller's provider failed"});
    }
    const auto n = static_cast<std::size_t>(static_cast<std::int64_t>(size) + p.delta);
    p.buffer.assign(n + 8, std::byte{0xA5});  // 8 guard bytes past the span
    if (p.give_empty) {
      return std::span<std::byte>{};
    }
    if (p.null_data) {
      return std::span<std::byte>{static_cast<std::byte*>(nullptr), n};
    }
    return std::span<std::byte>{p.buffer.data(), n};
  }
};

// encode_with() against encoded_size() + encode_to() for one struct and one
// set of options: the same bytes (each output first filled with a different
// byte, so every byte is written), one request of exactly the size; a
// struct encoded_size() refuses is refused the same way, without a request.
template <class T>
void expect_equivalent(const T& s, const encode_options& o) {
  buffer_provider p;
  const output_provider output{&p, &buffer_provider::request};
  const auto size = s.encoded_size(o);
  const auto with = s.encode_with(o, output);
  if (!size) {
    ASSERT_FALSE(with.has_value());
    EXPECT_EQ(with.error().code, size.error().code);
    EXPECT_EQ(with.error().message, size.error().message);
    EXPECT_EQ(p.calls, 0);
    return;
  }
  ASSERT_TRUE(with.has_value()) << with.error().message;
  std::vector<std::byte> two_calls(static_cast<std::size_t>(size.value()), std::byte{0x5A});
  const auto to = s.encode_to(two_calls, o);
  ASSERT_TRUE(to.has_value()) << to.error().message;
  EXPECT_EQ(p.calls, 1);
  EXPECT_EQ(p.asked, size.value());
  ASSERT_EQ(p.buffer.size(), two_calls.size() + 8);
  EXPECT_TRUE(std::equal(two_calls.begin(), two_calls.end(), p.buffer.begin()));
  EXPECT_TRUE(std::all_of(p.buffer.end() - 8, p.buffer.end(), [](std::byte b) { return b == std::byte{0xA5}; }));
}

std::vector<encode_options> option_sets() {
  std::vector<encode_options> v;
  for (const int width : {2, 4}) {
    for (const fd64_form form : {fd64_form::full, fd64_form::compact}) {
      encode_options o;
      o.wide_char_width = width;
      o.can_fd_form = form;
      v.push_back(o);
    }
  }
  return v;
}

// Objects to decode: for every struct a pattern object of its fixed size
// under each header version, the variable-length structs' hand-made images,
// and CAN FD 64 objects with 8 data bytes, without and with an extension
// block.
std::vector<std::vector<std::byte>> candidate_objects() {
  namespace img = blfx_expected_images;
  std::vector<std::vector<std::byte>> v;
  const auto add_fixed = [&v]<class... Ts>(type_list<Ts...>) {
    (
        [&v] {
          for (const int version : {1, 2, 3}) {
            blfx::test::object_options oo;
            oo.header_version = static_cast<std::uint16_t>(version);
            oo.header_size = static_cast<std::uint16_t>(version == 2 ? 40 : 32);
            const std::uint32_t size = std::max<std::uint32_t>(Ts::disk_fixed_size, oo.header_size);
            v.push_back(blfx::test::make_object(static_cast<std::uint32_t>(Ts::type), size, 7, oo));
          }
        }(),
        ...);
  };
  add_fixed(typed_structs{});
  for (const std::uint32_t n : {6u, 7u, 8u, 9u}) {
    v.push_back(img::environment_variable_bytes(n));
  }
  v.push_back(img::app_text_bytes());
  v.push_back(img::system_variable_bytes());
  v.push_back(img::event_comment_bytes());
  v.push_back(img::wlan_frame_bytes());
  v.push_back(img::global_marker_bytes());
  v.push_back(img::afdx_frame_bytes());
  v.push_back(img::trigger_condition_bytes());
  v.push_back(img::can_xl_channel_frame_bytes());
  v.push_back(img::can_xl_channel_error_frame_bytes());
  v.push_back(img::test_structure_bytes());
  v.push_back(img::ethernet_frame_bytes());
  v.push_back(img::ethernet_rx_error_bytes());
  for (const std::uint32_t n : {120u, 121u, 122u, 123u}) {
    v.push_back(img::frame_ex_bytes(n));
  }
  v.push_back(img::most_pkt_bytes());
  v.push_back(img::most_pkt2_bytes());
  v.push_back(img::most_alloc_tab_bytes());
  v.push_back(img::most150_message_bytes());
  v.push_back(img::most150_pkt_bytes());
  v.push_back(img::most_ethernet_pkt_bytes());
  v.push_back(img::most150_message_fragment_bytes());
  v.push_back(img::most150_pkt_fragment_bytes());
  v.push_back(img::most_ethernet_pkt_fragment_bytes());
  v.push_back(img::most150_alloc_tab_bytes());
  v.push_back(img::most50_message_bytes());
  v.push_back(img::most50_pkt_bytes());
  v.push_back(img::diag_request_interpretation_bytes());
  // CAN FD 64 (format-notes §13): the fixed part, then 8 data bytes; the DLC
  // and the valid data bytes say 8; no extension block (offset 0).
  for (const std::uint32_t type : {101u, 104u}) {
    const std::uint32_t fixed = type == 101 ? 72 : 76;
    auto o = blfx::test::make_object(type, fixed + 8, 9);
    o[33] = std::byte{8};  // DLC
    o[34] = std::byte{8};  // valid data bytes
    o[type == 101 ? 67 : 42] = std::byte{0};  // extension data offset
    v.push_back(std::move(o));
  }
  return v;
}

// 1. Every typed struct, as built (T{}) and as decoded from every candidate
// object of its type, under every set of options: encode_with() gives the
// bytes encoded_size() + encode_to() give, with one request of exactly
// that size. Each struct is checked on at least one decoded object.
template <class T>
void check_struct(const std::vector<std::vector<std::byte>>& objects, std::vector<std::string>& unchecked) {
  SCOPED_TRACE("type " + std::to_string(static_cast<std::uint32_t>(T::type)));
  int decoded = 0;
  for (const encode_options& o : option_sets()) {
    expect_equivalent(T{}, o);
    for (const auto& bytes : objects) {
      const auto view = blfx::object_view::from_bytes(bytes);
      if (!view) {
        ADD_FAILURE() << "a candidate object is not an object";
        continue;
      }
      auto s = T::decode(view.value());
      if (!s) {
        continue;
      }
      ++decoded;
      expect_equivalent(s.value(), o);
      if constexpr (requires { s.value().ext_frame_data; }) {
        auto with_block = s.value();
        with_block.ext_frame_data = blfx::can_fd_ext_frame_data{0x11223344u, 0x55667788u};
        expect_equivalent(with_block, o);
      }
    }
  }
  if (decoded == 0) {
    unchecked.push_back(std::to_string(static_cast<std::uint32_t>(T::type)));
  }
}

template <class... Ts>
void check_structs(type_list<Ts...>, const std::vector<std::vector<std::byte>>& objects,
                   std::vector<std::string>& unchecked) {
  (check_struct<Ts>(objects, unchecked), ...);
}

TEST(EncodeWith, GivesTheTwoCallBytesForEveryStruct) {
  const auto objects = candidate_objects();
  std::vector<std::string> unchecked;
  check_structs(typed_structs{}, objects, unchecked);
  EXPECT_TRUE(unchecked.empty()) << "no decoded object of type " << ::testing::PrintToString(unchecked);
}

// A caller's type with both forms; each counts its calls.
struct counted_both {
  int* to_calls = nullptr;
  int* with_calls = nullptr;
  blfx::result<std::uint64_t> encoded_size(const encode_options&) const { return std::uint64_t{56}; }
  blfx::result<void> encode_to(std::span<std::byte> out, const encode_options&) const {
    ++*to_calls;
    const auto o = blfx::test::make_object(86, 56, 1);
    std::copy(o.begin(), o.end(), out.begin());
    return {};
  }
  blfx::result<void> encode_with(const encode_options&, const output_provider& output) const {
    ++*with_calls;
    auto out = output.request(56);
    if (!out) {
      return blfx::test::failed(out.error());
    }
    const auto o = blfx::test::make_object(86, 56, 1);
    std::copy(o.begin(), o.end(), out.value().begin());
    return {};
  }
};
static_assert(blfx::detail::encodable_with<counted_both>);

// The fallback types: no encode_with, one returning int, one taking the
// provider by value (it cannot be copied).
struct counted_to_only {
  int* to_calls = nullptr;
  blfx::result<std::uint64_t> encoded_size(const encode_options&) const { return std::uint64_t{56}; }
  blfx::result<void> encode_to(std::span<std::byte> out, const encode_options&) const {
    ++*to_calls;
    const auto o = blfx::test::make_object(86, 56, 1);
    std::copy(o.begin(), o.end(), out.begin());
    return {};
  }
};
struct with_returning_int : counted_to_only {
  int encode_with(const encode_options&, const output_provider&) const { return 0; }
};
struct with_by_value : counted_to_only {
  blfx::result<void> encode_with(const encode_options&, output_provider) const { return {}; }
};
static_assert(blfx::detail::encodable_object<counted_to_only>);
static_assert(!blfx::detail::encodable_with<counted_to_only>);
static_assert(!blfx::detail::encodable_with<with_returning_int>);
static_assert(!blfx::detail::encodable_with<with_by_value>);
static_assert(!std::is_copy_constructible_v<output_provider> && !std::is_move_constructible_v<output_provider>);
static_assert(!std::is_copy_assignable_v<output_provider> && !std::is_move_assignable_v<output_provider>);

// 2. The writer calls encode_with() once for a type that has it, and never
// its encode_to(); the file holds the object.
TEST(EncodeWith, WriterCallsEncodeWithWhenPresent) {
  int to_calls = 0;
  int with_calls = 0;
  auto s = blfx::test::make_sink_writer();
  const auto r = s->write(counted_both{&to_calls, &with_calls});
  ASSERT_TRUE(r.has_value()) << r.error().message;
  EXPECT_EQ(with_calls, 1);
  EXPECT_EQ(to_calls, 0);
  ASSERT_TRUE(s->close().has_value());
  const auto out = blfx::test::read_all(s.bytes());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.objects(), 1u);
  EXPECT_EQ(out.events[0].bytes, blfx::test::make_object(86, 56, 1));
}

// 3. The writer falls back to encoded_size() + encode_to() for the three
// types encodable_with does not accept.
TEST(EncodeWith, WriterFallsBackToEncodeTo) {
  int calls = 0;
  auto s = blfx::test::make_sink_writer();
  ASSERT_TRUE(s->write(counted_to_only{&calls}).has_value());
  EXPECT_EQ(calls, 1);
  with_returning_int a;
  a.to_calls = &calls;
  ASSERT_TRUE(s->write(a).has_value());
  EXPECT_EQ(calls, 2);
  with_by_value b;
  b.to_calls = &calls;
  ASSERT_TRUE(s->write(b).has_value());
  EXPECT_EQ(calls, 3);
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(blfx::test::read_all(s.bytes()).objects(), 3u);
}

// A CAN message as the encode_with() tests' struct: 56 bytes (type 86).
blfx::can_message2 sample_can() {
  blfx::can_message2 m;
  m.channel = 1;
  m.flags = 0;
  m.dlc = 8;
  m.id = 0x123;
  m.data = std::array<std::byte, 8>{std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4},
                                   std::byte{5}, std::byte{6}, std::byte{7}, std::byte{8}};
  m.frame_length = 100;
  m.bit_count = 111;
  m.reserved1 = 0;
  m.reserved2 = 0;
  return m;
}

// 10. Spans of the wrong size from a caller-built provider, for a
// fixed-size, a variable-length and a CAN FD 64 struct (the three codec
// forms): one byte short and empty are errc::invalid_argument with nothing
// written (the short buffer still all 0xA5); one byte long is refused too;
// a span of the size asked for without data is refused; a null function is
// errc::invalid_argument without a call; a provider's error is returned
// unchanged.
template <class T>
void expect_wrong_spans_refused(const T& m) {
  const encode_options o;
  const auto size = m.encoded_size(o);
  ASSERT_TRUE(size.has_value());
  const auto all_a5 = [](const buffer_provider& p) {
    return std::all_of(p.buffer.begin(), p.buffer.end(), [](std::byte b) { return b == std::byte{0xA5}; });
  };
  {
    SCOPED_TRACE("size - 1");
    buffer_provider p;
    p.delta = -1;
    const output_provider output{&p, &buffer_provider::request};
    const auto r = m.encode_with(o, output);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, errc::invalid_argument);
    EXPECT_EQ(p.calls, 1);
    EXPECT_EQ(p.asked, size.value());
    EXPECT_TRUE(all_a5(p));
  }
  {
    SCOPED_TRACE("empty");
    buffer_provider p;
    p.give_empty = true;
    const output_provider output{&p, &buffer_provider::request};
    const auto r = m.encode_with(o, output);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, errc::invalid_argument);
    EXPECT_EQ(p.calls, 1);
  }
  {
    SCOPED_TRACE("size + 1");
    buffer_provider p;
    p.delta = 1;
    const output_provider output{&p, &buffer_provider::request};
    const auto r = m.encode_with(o, output);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, errc::invalid_argument);
    EXPECT_TRUE(all_a5(p));
  }
  {
    SCOPED_TRACE("no data");
    buffer_provider p;
    p.null_data = true;
    const output_provider output{&p, &buffer_provider::request};
    const auto r = m.encode_with(o, output);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, errc::invalid_argument);
    EXPECT_EQ(p.calls, 1);
  }
  {
    SCOPED_TRACE("null function");
    const output_provider output{nullptr, nullptr};
    const auto direct = output.request(size.value());
    ASSERT_FALSE(direct.has_value());
    EXPECT_EQ(direct.error().code, errc::invalid_argument);
    const auto r = m.encode_with(o, output);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, errc::invalid_argument);
  }
  {
    SCOPED_TRACE("provider error");
    buffer_provider p;
    p.fail = true;
    const output_provider output{&p, &buffer_provider::request};
    const auto r = m.encode_with(o, output);
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, errc::io_error);
    EXPECT_EQ(r.error().message, "the caller's provider failed");
    EXPECT_EQ(p.calls, 1);
  }
}

// A decoded struct of type T from `bytes` (which outlive it).
template <class T>
T decoded(const std::vector<std::byte>& bytes) {
  const auto view = blfx::object_view::from_bytes(bytes);
  if (!view) {
    throw std::runtime_error("not an object");
  }
  auto s = T::decode(view.value());
  if (!s) {
    throw std::runtime_error("not decoded: " + s.error().message);
  }
  return s.value();
}

// A CAN FD 64 object (type 101) with 8 data bytes and no extension block.
std::vector<std::byte> fd64_bytes() {
  auto o = blfx::test::make_object(101, 72 + 8, 9);
  o[33] = std::byte{8};
  o[34] = std::byte{8};
  o[67] = std::byte{0};
  return o;
}

TEST(EncodeWith, WrongSpansAreRefused) {
  {
    SCOPED_TRACE("fixed");
    expect_wrong_spans_refused(sample_can());
  }
  {
    SCOPED_TRACE("variable");
    const auto bytes = blfx_expected_images::app_text_bytes();
    expect_wrong_spans_refused(decoded<blfx::app_text>(bytes));
  }
  {
    SCOPED_TRACE("CAN FD 64");
    const auto bytes = fd64_bytes();
    expect_wrong_spans_refused(decoded<blfx::can_fd_message64>(bytes));
  }
}

// The struct's spans as planned are what is encoded: a provider that points
// the struct's `trailing` at 4096 other bytes during the request (a caller
// breaking options.hpp's rule) gets the bytes of the struct as it was when
// encode_with() planned, and nothing is written past the span.
template <class T>
struct retargeting_provider {
  T* target = nullptr;
  std::vector<std::byte> other = std::vector<std::byte>(4096, std::byte{0x77});
  std::vector<std::byte> buffer;
  static blfx::result<std::span<std::byte>> request(void* context, std::uint64_t size) {
    auto& p = *static_cast<retargeting_provider*>(context);
    p.target->trailing = p.other;
    p.buffer.assign(static_cast<std::size_t>(size), std::byte{0xA5});
    return std::span<std::byte>{p.buffer};
  }
};

template <class T>
void expect_planned_spans_encoded(T m) {
  const encode_options o;
  const auto size = m.encoded_size(o);
  ASSERT_TRUE(size.has_value());
  std::vector<std::byte> two_calls(static_cast<std::size_t>(size.value()));
  ASSERT_TRUE(m.encode_to(two_calls, o).has_value());
  retargeting_provider<T> p;
  p.target = &m;
  const output_provider output{&p, &retargeting_provider<T>::request};
  const auto r = m.encode_with(o, output);
  ASSERT_TRUE(r.has_value()) << r.error().message;
  EXPECT_EQ(m.trailing.size(), 4096u);  // the provider did change it
  EXPECT_EQ(p.buffer, two_calls);
}

TEST(EncodeWith, SpansChangedByTheProviderAreNotFollowed) {
  {
    SCOPED_TRACE("fixed");
    expect_planned_spans_encoded(sample_can());
  }
  {
    SCOPED_TRACE("variable");
    const auto bytes = blfx_expected_images::app_text_bytes();
    expect_planned_spans_encoded(decoded<blfx::app_text>(bytes));
  }
  {
    SCOPED_TRACE("CAN FD 64");
    const auto bytes = fd64_bytes();
    expect_planned_spans_encoded(decoded<blfx::can_fd_message64>(bytes));
  }
}

// A type deriving from a blfx struct, with an encoded_size() and encode_to()
// of its own: the encode_with it inherits encodes the base struct, so the
// writer must not use it (encodable_with requires encode_with beside the
// type's own encode_to). The object written is the type's own, built here
// by hand.
struct derived_can : blfx::can_message2 {
  int* to_calls = nullptr;
  blfx::result<std::uint64_t> encoded_size(const encode_options&) const { return std::uint64_t{56}; }
  blfx::result<void> encode_to(std::span<std::byte> out, const encode_options&) const {
    ++*to_calls;
    const auto o = blfx::test::make_object(86, 56, 5);
    std::copy(o.begin(), o.end(), out.begin());
    return {};
  }
};
static_assert(!blfx::detail::encodable_with<derived_can>);

// The same-class rule over the three calls (declarations only: the concept
// reads them unevaluated).
using can_result = blfx::result<void>;
using size_result = blfx::result<std::uint64_t>;
// All three declared again: encode_with is the type's own.
struct redeclares_all : blfx::can_message2 {
  size_result encoded_size(const encode_options&) const;
  can_result encode_to(std::span<std::byte>, const encode_options&) const;
  can_result encode_with(const encode_options&, const output_provider&) const;
};
static_assert(blfx::detail::encodable_with<redeclares_all>);
// encode_to and encode_with again, encoded_size the base's.
struct redeclares_two : blfx::can_message2 {
  can_result encode_to(std::span<std::byte>, const encode_options&) const;
  can_result encode_with(const encode_options&, const output_provider&) const;
};
static_assert(!blfx::detail::encodable_with<redeclares_two>);
// Only encode_with again.
struct only_encode_with : blfx::can_message2 {
  can_result encode_with(const encode_options&, const output_provider&) const;
};
static_assert(!blfx::detail::encodable_with<only_encode_with>);
// The base's encode_with brought in beside the type's own two calls.
struct using_encode_with : blfx::can_message2 {
  using blfx::can_message2::encode_with;
  size_result encoded_size(const encode_options&) const;
  can_result encode_to(std::span<std::byte>, const encode_options&) const;
};
static_assert(!blfx::detail::encodable_with<using_encode_with>);
// encode_to overloaded: no one encode_to to compare with.
struct overloaded_encode_to : blfx::can_message2 {
  size_result encoded_size(const encode_options&) const;
  can_result encode_to(std::span<std::byte>, const encode_options&) const;
  can_result encode_to(std::span<std::byte>, const encode_options&, int) const;
  can_result encode_with(const encode_options&, const output_provider&) const;
};
static_assert(!blfx::detail::encodable_with<overloaded_encode_to>);
// encoded_size static: still an encodable_object, but not one function of
// the class's own.
struct static_encoded_size : blfx::can_message2 {
  static size_result encoded_size(const encode_options&);
  can_result encode_to(std::span<std::byte>, const encode_options&) const;
  can_result encode_with(const encode_options&, const output_provider&) const;
};
static_assert(blfx::detail::encodable_object<static_encoded_size>);
static_assert(!blfx::detail::encodable_with<static_encoded_size>);
// encoded_size a template.
struct template_encoded_size : blfx::can_message2 {
  template <class O>
  size_result encoded_size(const O&) const;
  can_result encode_to(std::span<std::byte>, const encode_options&) const;
  can_result encode_with(const encode_options&, const output_provider&) const;
};
static_assert(!blfx::detail::encodable_with<template_encoded_size>);
// encoded_size overloaded.
struct overloaded_encoded_size : blfx::can_message2 {
  size_result encoded_size(const encode_options&) const;
  size_result encoded_size(const encode_options&, int) const;
  can_result encode_to(std::span<std::byte>, const encode_options&) const;
  can_result encode_with(const encode_options&, const output_provider&) const;
};
static_assert(!blfx::detail::encodable_with<overloaded_encoded_size>);
// The base's encoded_size brought in beside the type's own two calls.
struct using_encoded_size : blfx::can_message2 {
  using blfx::can_message2::encoded_size;
  can_result encode_to(std::span<std::byte>, const encode_options&) const;
  can_result encode_with(const encode_options&, const output_provider&) const;
};
static_assert(!blfx::detail::encodable_with<using_encoded_size>);
// Two bases each with an encoded_size: the name is ambiguous.
struct all_three_base {
  size_result encoded_size(const encode_options&) const;
  can_result encode_to(std::span<std::byte>, const encode_options&) const;
  can_result encode_with(const encode_options&, const output_provider&) const;
};
struct size_only_base {
  size_result encoded_size(const encode_options&) const;
};
struct two_encoded_size_bases : all_three_base, size_only_base {};
static_assert(!blfx::detail::encodable_object<two_encoded_size_bases>);
static_assert(!blfx::detail::encodable_with<two_encoded_size_bases>);

// Only encoded_size overridden: the base's encode_with would write the base
// struct at the base's size. The two calls are used instead: the base's
// encode_to writes its own object, whose size field is the base's, into the
// 80 bytes the type asks for, so the object check refuses the write
// (errc::invalid_object) and nothing is written.
struct sized_only_can : blfx::can_message2 {
  size_result encoded_size(const encode_options&) const { return std::uint64_t{80}; }
};
static_assert(!blfx::detail::encodable_with<sized_only_can>);

TEST(EncodeWith, OverriddenEncodedSizeAloneIsNotBypassed) {
  sized_only_can d;
  static_cast<blfx::can_message2&>(d) = sample_can();
  auto s = blfx::test::make_sink_writer();
  const auto r = s->write(d);
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_object);
  EXPECT_NE(r.error().message.find("differs from the 80 bytes given"), std::string::npos) << r.error().message;
  ASSERT_TRUE(s->close().has_value());
  const auto out = blfx::test::read_all(s.bytes());
  ASSERT_TRUE(out.ended);
  EXPECT_EQ(out.objects(), 0u);
}

TEST(EncodeWith, InheritedEncodeWithIsNotUsed) {
  int to_calls = 0;
  derived_can d;
  static_cast<blfx::can_message2&>(d) = sample_can();
  d.to_calls = &to_calls;
  auto s = blfx::test::make_sink_writer();
  ASSERT_TRUE(s->write(d).has_value());
  EXPECT_EQ(to_calls, 1);
  ASSERT_TRUE(s->close().has_value());
  const auto out = blfx::test::read_all(s.bytes());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.objects(), 1u);
  EXPECT_EQ(out.events[0].bytes, blfx::test::make_object(86, 56, 5));
}

// 13. An exception from the provider's function leaves encode_with()
// unchanged.
TEST(EncodeWith, ProviderExceptionPropagates) {
  struct thrown {};
  const auto m = sample_can();
  const output_provider output{nullptr, [](void*, std::uint64_t) -> blfx::result<std::span<std::byte>> {
                                 throw thrown{};
                               }};
  EXPECT_THROW((void)m.encode_with(encode_options{}, output), thrown);
}

// A provider can be built as a constant expression and passed as an
// lvalue made by guaranteed elision.
TEST(EncodeWith, ProviderBuiltByElision) {
  buffer_provider p;
  output_provider output = output_provider{&p, &buffer_provider::request};
  const auto m = sample_can();
  ASSERT_TRUE(m.encode_with(encode_options{}, output).has_value());
  EXPECT_EQ(p.calls, 1);
  static constexpr output_provider constant{nullptr, nullptr};
  EXPECT_FALSE(constant.request(16).has_value());
}

// ---------------------------------------------------------------------------
// blfx's own structs take the room in the writer's container without the
// writer zeroing it (src/api/writer_output.hpp). Builds with
// BLFX_DEBUG_VIEWS never offer that room, so these cases are meant for
// builds without it; each checks which way its objects went.

// What a struct's encode_with() built straight in the writer's container:
// the object's size, 0 when it went through the provider's function, and
// `expected` itself where that cannot be seen (a shared blfx).
std::size_t built_in_container(const output_provider& output, [[maybe_unused]] std::size_t expected) {
#if BLFX_TEST_INTERNAL
  return blfx::detail::writer_access::built_in_container(output);
#else
  (void)output;
  return expected;
#endif
}

// The size built_in_container() gives for an object of `size` bytes that
// fits the room offered: BLFX_DEBUG_VIEWS builds offer none.
constexpr std::size_t in_container(std::size_t size) { return BLFX_DEBUG_VIEWS ? 0 : size; }

// A blfx struct written through the writer's provider, checking that it is
// built in the container when `fits`, and by the provider's function if not.
template <class T>
struct placed_object {
  const T* object = nullptr;
  std::size_t size = 0;
  bool fits = true;
  blfx::result<std::uint64_t> encoded_size(const encode_options& o) const { return object->encoded_size(o); }
  blfx::result<void> encode_to(std::span<std::byte> out, const encode_options& o) const {
    return object->encode_to(out, o);
  }
  blfx::result<void> encode_with(const encode_options& o, const output_provider& output) const {
    auto r = object->encode_with(o, output);
    const std::size_t expected = fits ? in_container(size) : 0;
    EXPECT_EQ(built_in_container(output, expected), expected);
    return r;
  }
};

// The bytes encode_to() gives, into a zeroed buffer; empty when it refuses.
template <class T>
std::vector<std::byte> encoded(const T& s, const encode_options& o) {
  const auto size = s.encoded_size(o);
  if (!size) {
    return {};
  }
  std::vector<std::byte> v(static_cast<std::size_t>(size.value()));
  if (!s.encode_to(v, o)) {
    ADD_FAILURE() << "encode_to() refused a struct encoded_size() took";
  }
  return v;
}

// A caller's type that is the bytes it holds: its write also grows the
// writer's own buffer to its size, without which the room is not offered.
struct image_object {
  std::vector<std::byte> image;
  blfx::result<std::uint64_t> encoded_size(const encode_options&) const { return std::uint64_t{image.size()}; }
  blfx::result<void> encode_to(std::span<std::byte> out, const encode_options&) const {
    std::copy(image.begin(), image.end(), out.begin());
    return {};
  }
};

// A level-0 writer whose container is empty but whose buffer holds 0xFF from
// offset 32 on, and which offers its room for objects of up to 130000 bytes.
blfx::test::sink_writer writer_over_ff(const encode_options& o) {
  blfx::writer_options wo;
  wo.compression_level = 0;
  wo.wide_char_width = o.wide_char_width;
  wo.can_fd_form = o.can_fd_form;
  auto s = blfx::test::make_sink_writer(wo);
  auto ff = blfx::test::make_object(86, 130000, 1);
  std::fill(ff.begin() + 32, ff.end(), std::byte{0xFF});
  EXPECT_TRUE(s->write(image_object{ff}).has_value());
  EXPECT_TRUE(s->flush(blfx::flush_mode::container).has_value());
  return s;
}

template <class T>
void check_over_ff(const std::vector<std::vector<std::byte>>& objects) {
  SCOPED_TRACE("type " + std::to_string(static_cast<std::uint32_t>(T::type)));
  for (const encode_options& o : option_sets()) {
    auto s = writer_over_ff(o);
    std::vector<std::vector<std::byte>> expected;
    std::uint64_t placed = 0;
    const auto add = [&](const T& one) {
      const auto bytes = encoded(one, o);
      if (bytes.empty()) {
        return;
      }
      placed += bytes.size() + 3;
      ASSERT_LT(placed, 130000u) << "the objects leave the 0xFF bytes";
      const auto r = s->write(placed_object<T>{&one, bytes.size()});
      ASSERT_TRUE(r.has_value()) << r.error().message;
      expected.push_back(bytes);
    };
    for (const auto& bytes : objects) {
      const auto view = blfx::object_view::from_bytes(bytes);
      ASSERT_TRUE(view.has_value());
      auto d = T::decode(view.value());
      if (!d) {
        continue;
      }
      T one = d.value();
      add(one);
      if constexpr (requires { one.ext_frame_data; }) {
        one.ext_frame_data = blfx::can_fd_ext_frame_data{0x11223344u, 0x55667788u};
        add(one);
        static const std::vector<std::byte> gap(64, std::byte{0x77});  // outlives `one`
        one.data_gap = std::span<const std::byte>(gap).first(one.data ? 64 - one.data->size() : 64);
        add(one);
        one.data.reset();
        add(one);
      }
      if constexpr (requires { one.trailing; }) {
        static constexpr std::array<std::byte, 5> tail{std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4},
                                                       std::byte{5}};
        one.trailing = tail;
        add(one);
      }
    }
    add(T{});
    ASSERT_TRUE(s->close().has_value());
    const auto out = blfx::test::read_all(s.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.objects(), expected.size() + 1);
    for (std::size_t i = 0; i < expected.size(); ++i) {
      EXPECT_EQ(out.events[i + 1].bytes, expected[i]) << i;
    }
  }
}

template <class... Ts>
void check_all_over_ff(type_list<Ts...>, const std::vector<std::vector<std::byte>>& objects) {
  (check_over_ff<Ts>(objects), ...);
}

// 14. Every struct written in place over an earlier container's 0xFF bytes
// gives the bytes encode_to() gives into zeros: none of the old bytes is
// left in a gap, an absent member or the end padding.
TEST(EncodeWith, NoOldContainerByteReachesTheFile) {
  check_all_over_ff(typed_structs{}, candidate_objects());
}

// Writes an Ethernet frame (type 71) through the writer's provider and
// reports success whatever that gave; `again` asks the provider once more.
struct swallowing {
  const blfx::ethernet_frame* frame = nullptr;
  errc* seen = nullptr;
  bool again = false;
  std::size_t size = 64;  // the object's, built in the container
  blfx::result<std::uint64_t> encoded_size(const encode_options&) const { return std::uint64_t{0}; }
  blfx::result<void> encode_to(std::span<std::byte>, const encode_options&) const { return {}; }
  blfx::result<void> encode_with(const encode_options& o, const output_provider& output) const {
    const auto r = frame->encode_with(o, output);
    if (!r) {
      *seen = r.error().code;
    }
    EXPECT_EQ(built_in_container(output, in_container(size)), in_container(size));
    if (again) {
      (void)output.request(48);
    }
    return {};
  }
};

// Notes where its span starts, then fails: nothing is placed. The first
// object of every later container starts there too.
struct noting {
  std::uintptr_t* at = nullptr;
  blfx::result<std::uint64_t> encoded_size(const encode_options&) const { return std::uint64_t{64}; }
  blfx::result<void> encode_to(std::span<std::byte> out, const encode_options&) const {
    *at = reinterpret_cast<std::uintptr_t>(out.data());
    return blfx::test::failed(blfx::error{errc::invalid_argument, 0, 0, 0, false, "noted"});
  }
};

// 15. A blfx struct refused after it took the room leaves it zeroed: a
// caller's type that hides the refusal writes nothing, even where the bytes
// of an earlier object of the same size lie.
TEST(EncodeWith, RefusedEncodeLeavesNoOldObject) {
#if BLFX_DEBUG_VIEWS
  GTEST_SKIP() << "the room is an allocation of its own, gone after each write";
#else
  blfx::writer_options wo;
  wo.compression_level = 0;
  auto s = blfx::test::make_sink_writer(wo);
  blfx::ethernet_frame frame;
  const std::vector<std::byte> payload(10, std::byte{0x44});
  frame.payload = std::span<const std::byte>(payload);
  std::uintptr_t at = 0;
  ASSERT_FALSE(s->write(noting{&at}).has_value());
  ASSERT_TRUE(s->write(image_object{encoded(frame, encode_options{})}).has_value());  // 74 bytes, at offset 0
  ASSERT_TRUE(s->flush(blfx::flush_mode::container).has_value());
  // A payload inside the object's own bytes: refused before a byte of it is
  // read or the output written.
  frame.payload = std::span<const std::byte>(reinterpret_cast<const std::byte*>(at) + 40, 10);
  errc seen{};
  const auto r = s->write(swallowing{&frame, &seen, false, 74});
  EXPECT_EQ(seen, errc::invalid_argument);
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_object);
  EXPECT_EQ(s->statistics().object_count, 1u);
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(blfx::test::read_all(s.bytes()).objects(), 1u);
#endif
}

// 16. A second request after a blfx struct took the room is refused, and
// the write with it.
TEST(EncodeWith, RequestAfterAStructsIsRefused) {
  auto s = writer_over_ff(encode_options{});
  blfx::ethernet_frame frame;
  errc seen{};
  const auto r = s->write(swallowing{&frame, &seen, true});
  EXPECT_EQ(seen, errc{});
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, errc::invalid_state);
  EXPECT_EQ(s->statistics().object_count, 1u);
  ASSERT_TRUE(s->write(swallowing{&frame, &seen}).has_value());  // the struct alone is written
  EXPECT_EQ(s->statistics().object_count, 2u);
}

// Asks for each size in turn, hides every refusal, and fills the first
// output it is given with a writable object; then returns an error if it
// `fails`.
struct asking {
  std::vector<std::uint64_t> sizes;
  bool fails = false;
  blfx::result<std::uint64_t> encoded_size(const encode_options&) const { return std::uint64_t{100}; }
  blfx::result<void> encode_to(std::span<std::byte>, const encode_options&) const { return {}; }
  blfx::result<void> encode_with(const encode_options&, const output_provider& output) const {
    bool built = false;
    for (const std::uint64_t size : sizes) {
      auto out = output.request(size);
      if (out && !built) {
        const auto object = blfx::test::make_object(86, static_cast<std::uint32_t>(size), 3);
        EXPECT_EQ(out.value().size(), object.size());
        std::copy(object.begin(), object.end(), out.value().begin());
        built = true;
      }
    }
    return fails ? blfx::test::failed(blfx::error{errc::not_supported, 0, 0, 0, false, "its own"}) : blfx::result<void>{};
  }
};

// 16a. What a caller's requests came to decides the write, whatever its
// encode_with returns: the first size refused, else a second request, else
// no request at all, is the write's error and nothing is placed; an error it
// returns itself comes first, whatever it has built; one granted
// request is written, in the room left or past the container's end, by a
// writer whose own buffer is smaller or larger than it.
TEST(EncodeWith, RequestsHiddenByTheTypeDecideTheWrite) {
  const std::string again = "encode_with asked for its output more than once";
  const std::string below = "an object needs at least 16 bytes, got 8";
  constexpr std::uint64_t above = (std::uint64_t{64} << 20) + 1;
  struct one {
    std::vector<std::uint64_t> sizes;
    errc code;  // errc{}: written
    std::string message;
    bool fails = false;
  };
  const one cases[] = {
      {{100}, errc{}, ""},
      {{5000}, errc{}, ""},
      {{131072}, errc{}, ""},
      {{131072 * 2 + 1}, errc{}, ""},
      {{100, 100}, errc::invalid_state, again},
      {{100, 8}, errc::invalid_state, again},
      {{100, above}, errc::invalid_state, again},
      {{8}, errc::invalid_object, below},
      {{8, 100}, errc::invalid_object, below},
      {{8, 100, 100}, errc::invalid_object, below},
      {{above, 8}, errc::invalid_argument, ""},
      {{}, errc::invalid_object, "encode_with returned without an output granted to it"},
      {{100}, errc::not_supported, "its own", true},
      {{131072}, errc::not_supported, "its own", true},
      {{100, 100}, errc::not_supported, "its own", true},
  };
  for (const std::uint32_t earlier : {48u, 3000u}) {
    for (std::size_t i = 0; i < std::size(cases); ++i) {
      const one& c = cases[i];
      SCOPED_TRACE(::testing::Message() << "case " << i << " after " << earlier);
      blfx::writer_options wo;
      wo.compression_level = 0;
      auto s = blfx::test::make_sink_writer(wo);
      const auto first = blfx::test::make_object(86, earlier, 1);
      ASSERT_TRUE(s->write(image_object{first}).has_value());
      const auto r = s->write(asking{c.sizes, c.fails});
      const bool written = c.code == errc{};
      ASSERT_EQ(r.has_value(), written);
      if (!written) {
        EXPECT_EQ(r.error().code, c.code);
        if (!c.message.empty()) {
          EXPECT_EQ(r.error().message, c.message);
        }
      }
      ASSERT_TRUE(s->close().has_value());
      std::vector<std::byte> stream = first;
      if (written) {
        blfx::test::append(stream, blfx::test::make_object(86, static_cast<std::uint32_t>(c.sizes[0]), 3));
      }
      const auto walked = blfx::test::walk_file(blfx::test::data_region(s.bytes()));
      ASSERT_TRUE(walked.clean) << walked.problem;
      EXPECT_EQ(walked.stream, stream);
    }
  }
}

// 17. Around a container's end: an object that leaves 1 to 5 bytes free, or
// none, or reaches past the end, typed and as a view, with and without an
// inner pad. The container is written by the call that fills it and by no
// call before, and the stream is every object with its pad.
TEST(EncodeWith, ObjectsAroundTheContainersEnd) {
  for (const bool typed : {true, false}) {
    for (const std::uint32_t text : {0u, 1u, 2u, 3u}) {       // type 65 is padded with size mod 4 zeros
      for (std::int64_t left = -3; left <= 5; ++left) {
        SCOPED_TRACE(::testing::Message() << typed << ' ' << text << ' ' << left);
        auto s = writer_over_ff(encode_options{});
        blfx::app_text t;
        const std::string chars(text, 'x');
        t.text = std::as_bytes(std::span(chars));
        const auto object = encoded(t, encode_options{});
        const std::uint32_t pad = static_cast<std::uint32_t>(object.size() % 4);
        const auto filler = blfx::test::make_object(
            86, static_cast<std::uint32_t>(131072 - static_cast<std::int64_t>(object.size()) - pad - left), 3);
        ASSERT_TRUE(blfx::test::write_bytes(*s, filler).has_value());
        const auto before = s.bytes().size();
        const placed_object<blfx::app_text> in_place{&t, object.size(), static_cast<std::int64_t>(pad) + left >= 0};
        const auto r = typed ? s->write(in_place) : blfx::test::write_bytes(*s, object);
        ASSERT_TRUE(r.has_value());
        EXPECT_EQ(s.bytes().size() - before, left <= 0 ? 32u + 131072u : 0u);
        EXPECT_EQ(s->statistics().object_count, 3u);
        ASSERT_TRUE(typed ? s->write(t).has_value() : blfx::test::write_bytes(*s, object).has_value());
        ASSERT_TRUE(s->close().has_value());
        const auto walked = blfx::test::walk_file(blfx::test::data_region(s.bytes()));
        ASSERT_TRUE(walked.clean) << walked.problem;
        std::vector<std::byte> expected = filler;
        for (int i = 0; i < 2; ++i) {
          expected.insert(expected.end(), object.begin(), object.end());
          expected.insert(expected.end(), pad, std::byte{0});
        }
        ASSERT_GE(walked.containers.size(), 3u);
        EXPECT_EQ(walked.containers[1].payload.size(), 131072u);
        std::vector<std::byte> stream;
        for (std::size_t i = 1; i < walked.containers.size(); ++i) {
          stream.insert(stream.end(), walked.containers[i].payload.begin(), walked.containers[i].payload.end());
        }
        EXPECT_EQ(stream, expected);
      }
    }
  }
}

// A caller's context laid out as the writer's own (src/api/writer_output.hpp),
// where a struct's encode would read the room to take.
struct caller_output {
  std::byte* at = nullptr;
  std::size_t limit = 0;
  std::size_t used = 0;
  bool dirty = false;
  blfx::result<std::span<std::byte>> (*give)(caller_output& self, std::uint64_t size) = nullptr;
  int calls = 0;
};

blfx::result<std::span<std::byte>> give_caller_output(caller_output& self, std::uint64_t size) {
  ++self.calls;
  return std::span<std::byte>{self.at, static_cast<std::size_t>(size)};
}

}  // namespace

// Forwards as the function of the writer's provider does, in the same code.
// Not in the unnamed namespace: MSVC's linker did not fold the function there.
namespace encode_with_test {
blfx::result<std::span<std::byte>> request_caller_output(void* context, std::uint64_t size);
}
blfx::result<std::span<std::byte>> encode_with_test::request_caller_output(void* context, std::uint64_t size) {
  caller_output& self = *static_cast<caller_output*>(context);
  return self.give(self, size);
}

namespace {

// 18. A caller's provider is asked through its function also when that
// function compiles to the code of the writer's own: a linker that folds
// equal functions into one (MSVC's /OPT:ICF, on in a Release build) must not
// make the caller's context pass for the writer's.
TEST(EncodeWith, CallersFunctionEqualToTheWritersIsCalled) {
  std::vector<std::byte> buffer(64);
  caller_output context{buffer.data(), 1000000, 0, false, &give_caller_output, 0};
  const output_provider output(&context, &encode_with_test::request_caller_output);
  const blfx::can_message message;
  const auto r = message.encode_with(encode_options{}, output);
  ASSERT_TRUE(r.has_value()) << r.error().message;
  EXPECT_EQ(context.calls, 1);
  EXPECT_EQ(context.used, 0u);
  EXPECT_FALSE(context.dirty);
}

#if BLFX_TEST_INTERNAL
// 19. The call code compiled against blfx 0.3's headers makes for a typed
// write gives what write(const T&) gives, in the options passed to it, and
// keeps the writer's state checks.
TEST(EncodeWith, WriteOfOlderHeaders) {
  using blfx::detail::writer_access;
  auto s = writer_over_ff(encode_options{});
  blfx::can_fd_message64 m;
  const std::vector<std::byte> data(12, std::byte{0x5A});
  m.data = std::span<const std::byte>(data);
  encode_options compact;
  compact.can_fd_form = fd64_form::compact;  // not the writer's own form
  const auto full = encoded(m, encode_options{});
  const auto small = encoded(m, compact);
  ASSERT_NE(full.size(), small.size());
  const auto own = writer_access::typed_write_options(*s);
  ASSERT_TRUE(own.has_value());
  ASSERT_TRUE(writer_access::write_typed_with(*s, own.value(), placed_object<blfx::can_fd_message64>{&m, full.size()})
                  .has_value());
  ASSERT_TRUE(writer_access::write_typed_with(*s, compact, m).has_value());
  ASSERT_TRUE(s->write(m).has_value());
  ASSERT_TRUE(s->close().has_value());
  const auto closed = writer_access::write_typed_with(*s, own.value(), m);
  ASSERT_FALSE(closed.has_value());
  EXPECT_EQ(closed.error().code, errc::invalid_state);
  const auto out = blfx::test::read_all(s.bytes());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.objects(), 4u);
  EXPECT_EQ(out.events[1].bytes, full);
  EXPECT_EQ(out.events[2].bytes, small);
  EXPECT_EQ(out.events[3].bytes, full);
}
#endif

// ---------------------------------------------------------------------------
// The types logs are full of have a second encode, for a whole structure
// built in the writer's room in one pass (encode_fixed_hot_with() in
// src/types/codec_fixed.hpp, encode_fd64_hot_with() in codec_canfd64.cpp).
// encode_to() never takes it, so its bytes are what these tests expect.

// Writes each object over an earlier container's 0xFF bytes and compares the
// file's objects with encode_to()'s bytes. An object encoded_size() refuses
// must be refused by the write with the same error, and leave nothing.
template <class T>
void check_written_over_ff(const std::vector<T>& objects, const encode_options& o) {
  auto s = writer_over_ff(o);
  std::vector<std::vector<std::byte>> expected;
  std::uint64_t placed = 0;
  for (std::size_t i = 0; i < objects.size(); ++i) {
    SCOPED_TRACE(::testing::Message() << "type " << static_cast<std::uint32_t>(T::type) << " object " << i);
    const T& one = objects[i];
    if (const auto size = one.encoded_size(o); !size) {
      const auto refused = s->write(one);
      ASSERT_FALSE(refused.has_value());
      EXPECT_EQ(refused.error().code, size.error().code);
      EXPECT_EQ(refused.error().message, size.error().message);
      continue;
    }
    expected.push_back(encoded(one, o));
    placed += expected.back().size();
    ASSERT_LT(placed, 130000u) << "the objects leave the 0xFF bytes";
    const auto r = s->write(placed_object<T>{&one, expected.back().size()});
    ASSERT_TRUE(r.has_value()) << r.error().message;
  }
  ASSERT_TRUE(s->close().has_value());
  const auto out = blfx::test::read_all(s.bytes());
  ASSERT_TRUE(out.ended);
  ASSERT_EQ(out.objects(), expected.size() + 1);
  for (std::size_t i = 0; i < expected.size(); ++i) {
    EXPECT_EQ(out.events[i + 1].bytes, expected[i]) << i;
  }
}

// A struct with every member present: decoded from a whole object whose
// header values are all set.
template <class T>
T whole_struct(std::uint32_t size) {
  blfx::test::object_options h;
  h.flags = 2;
  h.client_index = 0x1234;
  h.object_version = 0x5678;
  h.timestamp = 0x0102030405060708u;
  static std::vector<std::vector<std::byte>> kept;  // what the structs' spans point into
  kept.push_back(blfx::test::make_object(static_cast<std::uint32_t>(T::type), size, 9, h));
  auto view = blfx::object_view::from_bytes(kept.back());
  EXPECT_TRUE(view.has_value());
  auto d = T::decode(view.value());
  EXPECT_TRUE(d.has_value());
  T s = d.value();
  s.trailing = {};
  EXPECT_EQ(s.anomalies & blfx::object_flags::fixed_part_short, blfx::object_flags::none);
  return s;
}

// `whole`, then it with each member named absent, alone and with every one
// after it, then with trailing bytes, and as a struct of a short object.
template <class T, class... Members>
std::vector<T> with_members_absent(const T& whole, Members... members) {
  std::vector<T> all{whole};
  (
      [&] {
        EXPECT_TRUE((whole.*members).has_value());
        T one = whole;
        (one.*members).reset();
        all.push_back(one);
      }(),
      ...);
  T fewer = whole;
  (((fewer.*members).reset(), all.push_back(fewer)), ...);
  static constexpr std::array<std::byte, 3> tail{std::byte{1}, std::byte{2}, std::byte{3}};
  T longer = whole;
  longer.trailing = tail;
  all.push_back(longer);
  T flagged = whole;
  flagged.anomalies = flagged.anomalies | blfx::object_flags::fixed_part_short;
  all.push_back(flagged);
  all.push_back(whole);
  return all;
}

// 20. Every member, header value and gap of those types, with members
// present and absent.
TEST(EncodeWith, MembersAbsentOneByOne) {
  const encode_options o;
  using m1 = blfx::can_message;
  check_written_over_ff(
      with_members_absent(whole_struct<m1>(48), &m1::channel, &m1::flags, &m1::dlc, &m1::id, &m1::data), o);
  using m86 = blfx::can_message2;
  check_written_over_ff(with_members_absent(whole_struct<m86>(56), &m86::channel, &m86::flags, &m86::dlc, &m86::id,
                                            &m86::data, &m86::frame_length, &m86::bit_count, &m86::reserved1,
                                            &m86::reserved2),
                        o);
  using m11 = blfx::lin_message;
  check_written_over_ff(with_members_absent(whole_struct<m11>(56), &m11::channel, &m11::id, &m11::dlc, &m11::data,
                                            &m11::fsm_id, &m11::fsm_state, &m11::header_time, &m11::full_time,
                                            &m11::crc, &m11::dir, &m11::reserved),
                        o);
  using m57 = blfx::lin_message2;
  check_written_over_ff(
      with_members_absent(whole_struct<m57>(m57::disk_fixed_size), &m57::lin_timestamp_event, &m57::data, &m57::crc,
                          &m57::early_stopbit_offset_response),
      o);
  using m50 = blfx::flexray_vfr_receive_msg;
  check_written_over_ff(with_members_absent(whole_struct<m50>(m50::disk_fixed_size), &m50::channel, &m50::dir,
                                            &m50::cycle, &m50::data_bytes),
                        o);
  using m66 = blfx::flexray_vfr_receive_msg_ex;
  check_written_over_ff(with_members_absent(whole_struct<m66>(m66::disk_fixed_size), &m66::channel, &m66::dir,
                                            &m66::cycle, &m66::reserved, &m66::data_bytes),
                        o);
  using fd = blfx::can_fd_message64;
  fd message = whole_struct<fd>(144);
  message.ext_frame_data.reset();
  static const std::vector<std::byte> data(64, std::byte{0xA7});
  message.data = std::span<const std::byte>(data);
  fd with_block = message;
  with_block.ext_frame_data = blfx::can_fd_ext_frame_data{0x11223344u, 0x55667788u};
  for (const encode_options& form : option_sets()) {
    for (const fd& m : {message, with_block}) {
      check_written_over_ff(
          with_members_absent(m, &fd::channel, &fd::dlc, &fd::valid_data_bytes, &fd::tx_count, &fd::id,
                              &fd::frame_length, &fd::flags, &fd::btr_cfg_arb, &fd::btr_cfg_data,
                              &fd::time_offset_brs_ns, &fd::time_offset_crc_del_ns, &fd::bit_count, &fd::dir,
                              &fd::ext_data_offset, &fd::crc, &fd::data),
          form);
    }
  }
}

// 21. A CAN FD 64 message with every data count, 65 refused, whatever its
// own count, DLC and offset members say, with and without a data gap, an
// extension block and trailing bytes, in both forms; the gap also beside the
// block, where the full form writes one that fills the rest of the 64 bytes.
TEST(EncodeWith, CanFdDataCounts) {
  std::vector<std::byte> data(65);
  for (std::size_t i = 0; i < data.size(); ++i) {
    data[i] = static_cast<std::byte>(i + 1);
  }
  const std::vector<std::byte> gap(64, std::byte{0x77});
  const std::vector<std::byte> tail(8, std::byte{0x99});
  for (const encode_options& o : option_sets()) {
    for (int extra = 0; extra < 7; ++extra) {
      SCOPED_TRACE(extra);
      std::vector<blfx::can_fd_message64> all;
      for (std::size_t n = 0; n <= 65; ++n) {
        blfx::can_fd_message64 m = whole_struct<blfx::can_fd_message64>(144);
        m.data = std::span<const std::byte>(data).first(n);
        m.valid_data_bytes = std::uint8_t{200};
        m.ext_data_offset = std::uint8_t{136};
        m.dlc = std::uint8_t{3};
        m.ext_frame_data.reset();
        if (extra == 1 && n <= 64) {
          m.data_gap = std::span<const std::byte>(gap).first(64 - n);
        } else if (extra == 2) {
          m.ext_frame_data = blfx::can_fd_ext_frame_data{0x11223344u, 0x55667788u};
        } else if (extra == 3) {
          m.trailing = tail;
        } else if (extra > 3) {
          m.ext_frame_data = blfx::can_fd_ext_frame_data{0x11223344u, 0x55667788u};
          if (extra == 6) {
            m.trailing = tail;
          } else if (n <= 64) {
            m.data_gap = std::span<const std::byte>(gap).first(extra == 4 ? 64 - n : n / 2);
          }
        }
        all.push_back(m);
      }
      check_written_over_ff(all, o);
    }
  }
}

// 22. CAN FD 64 data lying in the very room the object is built in is
// refused before a byte of it is read, one byte of it there is enough, and
// data right before or after the room is not in it.
TEST(EncodeWith, CanFdDataInTheRoomIsRefused) {
#if BLFX_DEBUG_VIEWS
  GTEST_SKIP() << "the room is an allocation of its own, gone after each write";
#else
  const std::optional<blfx::can_fd_ext_frame_data> blocks[] = {std::nullopt, blfx::can_fd_ext_frame_data{1, 2}};
  for (const encode_options& o : option_sets()) {
    for (const auto& block : blocks) {
      for (const std::size_t n : {std::size_t{16}, std::size_t{64}}) {
        SCOPED_TRACE(::testing::Message() << "form " << static_cast<int>(o.can_fd_form) << " block "
                                          << block.has_value() << " data " << n);
        auto s = writer_over_ff(o);
        std::uintptr_t at = 0;
        ASSERT_FALSE(s->write(noting{&at}).has_value());
        const auto* const room = reinterpret_cast<const std::byte*>(at);
        std::uint64_t count = s->statistics().object_count;
        blfx::can_fd_message64 m;
        m.ext_frame_data = block;
        const auto size = m.disk_fixed_size + (o.can_fd_form == blfx::fd64_form::full ? 72 : n + 8);
        for (const std::ptrdiff_t from : {-15, -1, 0, 72, static_cast<int>(size) - 16, static_cast<int>(size) - 1}) {
          SCOPED_TRACE(from);
          m.data = std::span<const std::byte>(room + from, n);
          const auto r = s->write(m);
          ASSERT_FALSE(r.has_value());
          EXPECT_EQ(r.error().code, errc::invalid_argument);
          EXPECT_EQ(r.error().message, "the CAN FD 64 data lies in the output buffer (only the trailing bytes may)");
          EXPECT_EQ(s->statistics().object_count, count);
        }
        // Free room after it, and the container's header before it.
        for (const std::ptrdiff_t from : {static_cast<int>(size), -16}) {
          if (from < 0 && n > 16) {
            continue;  // the header holds no 64 bytes
          }
          SCOPED_TRACE(from);
          m.data = std::span<const std::byte>(room + from, n);
          ASSERT_TRUE(s->write(m).has_value());
          EXPECT_EQ(s->statistics().object_count, ++count);
          ASSERT_TRUE(s->flush(blfx::flush_mode::container).has_value());  // the next one starts at `room` again
        }
        ASSERT_TRUE(s->close().has_value());
      }
    }
  }
#endif
}

// Writes a message with a form of its own instead of the writer's.
struct with_form {
  const blfx::can_fd_message64* object = nullptr;
  fd64_form form = fd64_form::full;
  blfx::result<std::uint64_t> encoded_size(const encode_options&) const { return std::uint64_t{144}; }
  blfx::result<void> encode_to(std::span<std::byte> out, const encode_options& o) const {
    return object->encode_to(out, o);
  }
  blfx::result<void> encode_with(encode_options o, const output_provider& output) const {
    o.can_fd_form = form;
    return object->encode_with(o, output);
  }
};

// A form that is neither is refused, for a full frame too, whose size would
// be the same in both.
TEST(EncodeWith, CanFdUnknownFormIsRefused) {
  const std::vector<std::byte> data(64, std::byte{0xA7});
  auto s = writer_over_ff(encode_options{});
  const std::uint64_t count = s->statistics().object_count;
  for (const std::size_t n : {std::size_t{0}, std::size_t{16}, std::size_t{64}}) {
    for (const bool block : {false, true}) {
      SCOPED_TRACE(::testing::Message() << "data " << n << " block " << block);
      blfx::can_fd_message64 m;
      m.data = std::span<const std::byte>(data).first(n);
      if (block) {
        m.ext_frame_data.emplace();
      }
      const auto r = s->write(with_form{&m, static_cast<fd64_form>(7)});
      ASSERT_FALSE(r.has_value());
      EXPECT_EQ(r.error().code, errc::invalid_argument);
      EXPECT_EQ(r.error().message, "unknown CAN FD 64 form 7");
      EXPECT_EQ(s->statistics().object_count, count);
    }
  }
}

// 23. Those types around a container's end: the object built in the room
// when it fits, its last byte the container's last included, and elsewhere
// one byte further on.
template <class T>
void check_around_the_end(const T& object) {
  const auto bytes = encoded(object, encode_options{});
  for (std::int64_t left = -3; left <= 3; ++left) {
    SCOPED_TRACE(::testing::Message() << "type " << static_cast<std::uint32_t>(T::type) << " left " << left);
    auto s = writer_over_ff(encode_options{});
    const auto filler = blfx::test::make_object(
        86, static_cast<std::uint32_t>(131072 - static_cast<std::int64_t>(bytes.size()) - left), 3);
    ASSERT_TRUE(blfx::test::write_bytes(*s, filler).has_value());
    const auto before = s.bytes().size();
    ASSERT_TRUE(s->write(placed_object<T>{&object, bytes.size(), left >= 0}).has_value());
    EXPECT_EQ(s.bytes().size() - before, left <= 0 ? 32u + 131072u : 0u);
    ASSERT_TRUE(s->write(object).has_value());
    EXPECT_EQ(s->statistics().object_count, 4u);
    ASSERT_TRUE(s->close().has_value());
    const auto out = blfx::test::read_all(s.bytes());
    ASSERT_TRUE(out.ended);
    ASSERT_EQ(out.objects(), 4u);
    EXPECT_EQ(out.events[1].bytes, filler);
    EXPECT_EQ(out.events[2].bytes, bytes);
    EXPECT_EQ(out.events[3].bytes, bytes);
  }
}

TEST(EncodeWith, WholeStructuresAroundTheContainersEnd) {
  check_around_the_end(whole_struct<blfx::can_message>(48));
  blfx::can_fd_message64 m = whole_struct<blfx::can_fd_message64>(144);
  m.ext_frame_data.reset();
  const std::vector<std::byte> data(64, std::byte{0xA7});
  m.data = std::span<const std::byte>(data);
  check_around_the_end(m);
  m.ext_frame_data = blfx::can_fd_ext_frame_data{0x11223344u, 0x55667788u};
  check_around_the_end(m);
}

// A typed write on a writer moved from is refused as any other write is.
TEST(EncodeWith, MovedFromWriterRefusesATypedWrite) {
  blfx::test::sink_writer s = blfx::test::make_sink_writer();
  const blfx::writer moved_to = std::move(*s);
  const auto typed = s->write(blfx::can_message{});
  ASSERT_FALSE(typed.has_value());
  EXPECT_EQ(typed.error().code, errc::invalid_state);
  EXPECT_EQ(typed.error().message, "the writer was moved from");
}

// Asks the provider itself `before` or after the struct does.
template <class T>
struct asking_around {
  const T* object = nullptr;
  bool before = false;
  blfx::result<std::uint64_t> encoded_size(const encode_options& o) const { return object->encoded_size(o); }
  blfx::result<void> encode_to(std::span<std::byte> out, const encode_options& o) const {
    return object->encode_to(out, o);
  }
  blfx::result<void> encode_with(const encode_options& o, const output_provider& output) const {
    if (before) {
      EXPECT_TRUE(output.request(48).has_value());
    }
    auto r = object->encode_with(o, output);
    EXPECT_EQ(r.has_value(), !before);
    if (!before) {
      EXPECT_FALSE(output.request(48).has_value());
    }
    return {};
  }
};

// 24. Such a struct's request counts as the write's one request: a second
// one, before or after it, refuses the write.
template <class T>
void check_one_request(const T& object) {
  auto s = writer_over_ff(encode_options{});
  for (const bool before : {false, true}) {
    SCOPED_TRACE(before);
    const auto r = s->write(asking_around<T>{&object, before});
    ASSERT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, errc::invalid_state);
    EXPECT_EQ(r.error().message, "encode_with asked for its output more than once");
    EXPECT_EQ(s->statistics().object_count, 1u);
  }
  ASSERT_TRUE(s->close().has_value());
  EXPECT_EQ(blfx::test::read_all(s.bytes()).objects(), 1u);
}

TEST(EncodeWith, WholeStructuresTakeTheOneRequest) {
  check_one_request(whole_struct<blfx::can_message>(48));
  blfx::can_fd_message64 m;
  const std::vector<std::byte> data(64, std::byte{0xA7});
  m.data = std::span<const std::byte>(data);
  check_one_request(m);
}

}  // namespace
