// Writing objects through the C interface (docs/format-notes.md §11, §18):
// BLWriteObject takes the caller's object in its in-memory form. A
// variable-length object's structure holds pointers to its parts; blfx
// rebuilds the disk form from its members (the 32-bit fixed part with zero
// gaps and pointer slots, the parts back to back) and computes the object
// size itself, whatever the structure's size field says. Every other object
// is written as exactly its size field's bytes, and no byte past them is
// read. Every type is refused with a bad signature, a size below 16, and as
// a log container (type 10).
//
// Each converted type is filled with the distinct values of the typed
// codecs' tests (expected_images.hpp), its gap, pointer-slot and padding
// bytes 0xEE, written, read back with the C++ reader and compared with the
// hand-written image.
#include "cabi_files.hpp"
#include "expected_images.hpp"
#include "writer_helpers.hpp"

#include <blfx/binlog_compat.h>
#include <blfx/reader.hpp>
#include <blfx/visit.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace {

using blfx::test::narrow;
using blfx::test::scratch_dir;
using blfx_variable_checks::part_bytes;
namespace img = blfx_expected_images;

constexpr uint32_t write_mode = 0x40000000u;
constexpr uint32_t read_mode = 0x80000000u;

std::vector<std::byte> bytes_of(const void* p, std::size_t n) {
  std::vector<std::byte> v(n);
  std::memcpy(v.data(), p, n);
  return v;
}

// Every object of the file at `p`, as bytes, read with blfx's C++ reader.
std::vector<std::vector<std::byte>> objects_of(const std::filesystem::path& p) {
  auto r = blfx::reader::open(p);
  if (!r) {
    ADD_FAILURE() << r.error().message;
    return {};
  }
  std::vector<std::vector<std::byte>> out;
  for (;;) {
    auto next = r.value().next();
    if (!next) {
      ADD_FAILURE() << next.error().message;
      return out;
    }
    if (!next.value()) {
      return out;
    }
    const auto b = next.value()->bytes();
    out.emplace_back(b.begin(), b.end());
  }
}

// A CAN message (type 86, 56 bytes) at `ns` nanoseconds, the sentinel the
// tests write after a refused object: a file holding only it shows that
// nothing else was written.
VBLCANMessage2 can_message(std::uint64_t ns) {
  VBLCANMessage2 m;
  std::memset(&m, 0, sizeof m);
  m.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
  m.mHeader.mBase.mHeaderSize = 32;
  m.mHeader.mBase.mHeaderVersion = 1;
  m.mHeader.mBase.mObjectSize = sizeof m;
  m.mHeader.mBase.mObjectType = BL_OBJ_TYPE_CAN_MESSAGE2;
  m.mHeader.mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS;
  m.mHeader.mObjectTimeStamp = ns;
  m.mID = 0x333;
  return m;
}

// A write handle on a fresh file in `dir`.
class write_file {
public:
  explicit write_file(const scratch_dir& dir, const char* name = "w.blf") : path_(dir / name) {
    handle_ = BLCreateFile(narrow(path_).c_str(), write_mode);
    EXPECT_NE(handle_, BLINVALID_HANDLE_VALUE);
  }
  write_file(const write_file&) = delete;
  write_file& operator=(const write_file&) = delete;
  ~write_file() {
    if (open_) {
      BLCloseHandle(handle_);
    }
  }

  template <class S>
  int write(S& object) {
    return BLWriteObject(handle_, reinterpret_cast<VBLObjectHeaderBase*>(&object));
  }
  int write_raw(void* object) { return BLWriteObject(handle_, static_cast<VBLObjectHeaderBase*>(object)); }
  void write_sentinel() {
    auto m = can_message(1000000);
    EXPECT_EQ(write(m), 1);
  }
  // Closes the file and returns its objects.
  std::vector<std::vector<std::byte>> close() {
    EXPECT_EQ(BLCloseHandle(handle_), 1);
    open_ = false;
    return objects_of(path_);
  }
  BLHANDLE handle() const noexcept { return handle_; }
  const std::filesystem::path& path() const noexcept { return path_; }

private:
  std::filesystem::path path_;
  BLHANDLE handle_ = BLINVALID_HANDLE_VALUE;
  bool open_ = true;
};

std::vector<std::byte> sentinel_bytes() {
  const auto m = can_message(1000000);
  return bytes_of(&m, sizeof m);
}

// ---------------------------------------------------------------------------
// A structure in the in-memory form holding the values of image description
// I (expected_images.hpp): every byte 0xEE first (gaps, pointer bytes and
// tail padding included), then the header and each member as the image
// holds them (a variable-length structure's members before its first
// pointer sit at their disk offsets), the size field a value the write must
// not use, a member the writer sets itself (the Ethernet structure length)
// 99 and type 128's static size 0x5A5A, and each pointer member, at the
// given offsets, pointing at its part. For a wide-text type the parts are
// held as wchar_t units in `wide` (each 2-byte unit of the image a
// character of the BMP).
template <class S, class I>
S structure_of(std::uint32_t number, const std::vector<std::size_t>& pointers, const part_bytes& parts,
               std::vector<std::vector<wchar_t>>& wide) {
  const auto image = blfx_variable_checks::var_image<I>(parts, {}, number);
  S s;
  auto* const b = reinterpret_cast<unsigned char*>(&s);
  std::memset(b, 0xEE, sizeof s);
  const std::size_t header = blfx_variable_checks::header_size_of<I>();
  std::memcpy(b, image.data(), header);
  for (const auto& m : I::members()) {
    if (m.written >= 0) {
      std::memset(b + m.offset, 0, m.width);
      b[m.offset] = 99;
    } else {
      std::memcpy(b + m.offset, image.data() + m.offset, m.width);
    }
  }
  const std::uint32_t not_the_size = static_cast<std::uint32_t>(sizeof s) + 1000u;
  std::memcpy(b + 8, &not_the_size, 4);
  if (number == 128 || number == 139 || number == 140) {  // the version-3 types' static size
    b[20] = 0x5A;
    b[21] = 0x5A;
  }
  EXPECT_EQ(pointers.size(), parts.size());
  wide.assign(parts.size(), {});
  for (std::size_t j = 0; j < pointers.size(); ++j) {
    const void* p = parts[j].data();
    if (blfx_variable_checks::unit_of<I>() == 2) {
      for (std::size_t i = 0; i + 1 < parts[j].size(); i += 2) {
        wide[j].push_back(static_cast<wchar_t>(std::to_integer<unsigned>(parts[j][i]) |
                                               (std::to_integer<unsigned>(parts[j][i + 1]) << 8)));
      }
      p = wide[j].data();
    }
    std::memcpy(b + pointers[j], &p, sizeof p);
  }
  return s;
}

// Writes the structure for image I under `number` and checks that the file
// holds exactly the hand image.
template <class S, class I>
void expect_image(std::uint32_t number, const std::vector<std::size_t>& pointers) {
  SCOPED_TRACE("type " + std::to_string(number));
  scratch_dir dir;
  const auto parts = blfx_variable_checks::default_parts<I>();
  std::vector<std::vector<wchar_t>> wide;
  S s = structure_of<S, I>(number, pointers, parts, wide);
  const S before = s;
  {
    write_file f(dir);
    EXPECT_EQ(f.write(s), 1);
    const auto objects = f.close();
    ASSERT_EQ(objects.size(), 1u);
    EXPECT_EQ(objects[0], img::image_of<I>(number));
  }
  EXPECT_EQ(std::memcmp(&s, &before, sizeof s), 0);  // the caller's structure is not changed
}

#define BLFX_PTR(S, m) offsetof(S, m)

}  // namespace

// ---------------------------------------------------------------------------
// The converted types, each against its hand image (format-notes §11).

TEST(CabiWrite, EnvironmentVariableMatchesImage) {
  for (const std::uint32_t n : {6u, 7u, 8u, 9u}) {
    expect_image<VBLEnvironmentVariable, img::environment_variable_image>(
        n, {BLFX_PTR(VBLEnvironmentVariable, mName), BLFX_PTR(VBLEnvironmentVariable, mData)});
  }
}

TEST(CabiWrite, AppTextMatchesImage) {
  expect_image<VBLAppText, img::app_text_image>(65, {BLFX_PTR(VBLAppText, mText)});
}

TEST(CabiWrite, SystemVariableMatchesImage) {
  expect_image<VBLSystemVariable, img::system_variable_image>(
      72, {BLFX_PTR(VBLSystemVariable, mName), BLFX_PTR(VBLSystemVariable, mData)});
}

TEST(CabiWrite, EventCommentMatchesImage) {
  expect_image<VBLEventComment, img::event_comment_image>(92, {BLFX_PTR(VBLEventComment, mText)});
}

TEST(CabiWrite, WlanFrameMatchesImage) {
  expect_image<VBLWlanFrame, img::wlan_frame_image>(93, {BLFX_PTR(VBLWlanFrame, mFrameData)});
}

TEST(CabiWrite, GlobalMarkerMatchesImage) {
  expect_image<VBLGlobalMarker, img::global_marker_image>(
      96, {BLFX_PTR(VBLGlobalMarker, mGroupName), BLFX_PTR(VBLGlobalMarker, mMarkerName),
           BLFX_PTR(VBLGlobalMarker, mDescription)});
}

TEST(CabiWrite, AfdxFrameMatchesImage) {
  expect_image<VBLAfdxFrame, img::afdx_frame_image>(97, {BLFX_PTR(VBLAfdxFrame, mPayLoad)});
}

// The static size at +20 is written as 12 whatever the caller put there
// (0x5A5A here; format-notes §12.1, §18).
TEST(CabiWrite, TriggerConditionMatchesImage) {
  expect_image<VBLTriggerCondition, img::trigger_condition_image>(
      128, {BLFX_PTR(VBLTriggerCondition, mDynamic.mTriggerBlockName),
            BLFX_PTR(VBLTriggerCondition, mDynamic.mTriggerCondition)});
}

// Types 139 and 140 (CAN_and_General §3.39, §3.40): the static size at +20
// written as 104 / 112 whatever the caller put there (0x5A5A here), the
// static part's gaps (0xEE in the caller's structure) as zero.
TEST(CabiWrite, CanXlFrameMatchesImage) {
  expect_image<VBLCANXLChannelFrame, img::can_xl_channel_frame_image>(
      139, {BLFX_PTR(VBLCANXLChannelFrame, mDynamic.mData)});
}

TEST(CabiWrite, CanXlErrorFrameMatchesImage) {
  expect_image<VBLCANXLChannelErrorFrame, img::can_xl_channel_error_frame_image>(
      140, {BLFX_PTR(VBLCANXLChannelErrorFrame, mDynamic.mData)});
}

// The static size the caller holds at +20 (0, 12 and 0xFFFF) is never
// written: the file holds 104 / 112.
TEST(CabiWrite, CanXlStaticSizeAlwaysFromTheType) {
  for (const std::uint16_t held : {std::uint16_t{0}, std::uint16_t{12}, std::uint16_t{0xFFFF}}) {
    SCOPED_TRACE(held);
    scratch_dir dir;
    write_file f(dir);
    std::vector<std::vector<wchar_t>> wide;
    const part_bytes parts = blfx_variable_checks::default_parts<img::can_xl_channel_frame_image>();
    auto frame = structure_of<VBLCANXLChannelFrame, img::can_xl_channel_frame_image>(
        139, {BLFX_PTR(VBLCANXLChannelFrame, mDynamic.mData)}, parts, wide);
    std::memcpy(reinterpret_cast<unsigned char*>(&frame) + 20, &held, 2);
    EXPECT_EQ(f.write(frame), 1);
    auto error = structure_of<VBLCANXLChannelErrorFrame, img::can_xl_channel_error_frame_image>(
        140, {BLFX_PTR(VBLCANXLChannelErrorFrame, mDynamic.mData)}, parts, wide);
    std::memcpy(reinterpret_cast<unsigned char*>(&error) + 20, &held, 2);
    EXPECT_EQ(f.write(error), 1);
    const auto objects = f.close();
    ASSERT_EQ(objects.size(), 2u);
    EXPECT_EQ(blfx::test::le(objects[0], 20, 2), 104u);
    EXPECT_EQ(blfx::test::le(objects[1], 20, 2), 112u);
    EXPECT_EQ(objects[0], img::can_xl_channel_frame_bytes());
    EXPECT_EQ(objects[1], img::can_xl_channel_error_frame_bytes());
  }
}

// A null data pointer with a data length above 0 is refused and nothing is
// written; with a length of 0 the fixed part alone is written.
TEST(CabiWrite, CanXlNullDataNonZeroLength) {
  scratch_dir dir;
  write_file f(dir);
  std::vector<std::vector<wchar_t>> wide;
  const part_bytes parts = blfx_variable_checks::default_parts<img::can_xl_channel_frame_image>();
  auto frame = structure_of<VBLCANXLChannelFrame, img::can_xl_channel_frame_image>(
      139, {BLFX_PTR(VBLCANXLChannelFrame, mDynamic.mData)}, parts, wide);
  frame.mDynamic.mData = nullptr;
  EXPECT_EQ(f.write(frame), 0);
  auto error = structure_of<VBLCANXLChannelErrorFrame, img::can_xl_channel_error_frame_image>(
      140, {BLFX_PTR(VBLCANXLChannelErrorFrame, mDynamic.mData)}, parts, wide);
  error.mDynamic.mData = nullptr;
  EXPECT_EQ(f.write(error), 0);
  f.write_sentinel();
  frame.mStatic.mDataLength = 0;
  EXPECT_EQ(f.write(frame), 1);
  error.mStatic.mDataLength = 0;
  EXPECT_EQ(f.write(error), 1);
  const auto objects = f.close();
  ASSERT_EQ(objects.size(), 3u);
  EXPECT_EQ(objects[0], sentinel_bytes());
  EXPECT_EQ(objects[1].size(), 136u);  // the fixed part alone
  EXPECT_EQ(objects[2].size(), 144u);
  EXPECT_EQ(blfx::test::le(objects[1], 52, 2), 0u);
  EXPECT_EQ(blfx::test::le(objects[2], 60, 2), 0u);
}

// 3, 5 and 7 characters of the BMP: the same units at the disk width 2.
TEST(CabiWrite, TestStructureMatchesImage) {
  expect_image<VBLTestStructure, img::test_structure_image>(
      118, {BLFX_PTR(VBLTestStructure, mExecutingObjectName), BLFX_PTR(VBLTestStructure, mName),
            BLFX_PTR(VBLTestStructure, mText)});
}

TEST(CabiWrite, DiagRequestInterpretationMatchesImage) {
  expect_image<VBLDiagRequestInterpretation, img::diag_request_interpretation_image>(
      119, {BLFX_PTR(VBLDiagRequestInterpretation, mEcuQualifier),
            BLFX_PTR(VBLDiagRequestInterpretation, mVariantQualifier),
            BLFX_PTR(VBLDiagRequestInterpretation, mServiceQualifier)});
}

TEST(CabiWrite, EthernetFrameMatchesImage) {
  expect_image<VBLEthernetFrame, img::ethernet_frame_image>(71, {BLFX_PTR(VBLEthernetFrame, mPayLoad)});
}

// Type 102 keeps the caller's structure length (format-notes §12.2).
TEST(CabiWrite, EthernetRxErrorMatchesImage) {
  expect_image<VBLEthernetRxError, img::ethernet_rx_error_image>(102, {BLFX_PTR(VBLEthernetRxError, mFrameData)});
}

// Types 120 to 123: the structure length is written as 30 (the caller's 99
// is not used; format-notes §12.2).
TEST(CabiWrite, EthernetFrameExFamilyMatchesImage) {
  expect_image<VBLEthernetFrameEx, img::frame_ex_image<120>>(120, {BLFX_PTR(VBLEthernetFrameEx, mFrameData)});
  expect_image<VBLEthernetFrameForwarded, img::frame_ex_image<121>>(121,
                                                                     {BLFX_PTR(VBLEthernetFrameForwarded, mFrameData)});
  expect_image<VBLEthernetErrorEx, img::frame_ex_image<122>>(122, {BLFX_PTR(VBLEthernetErrorEx, mFrameData)});
  expect_image<VBLEthernetErrorForwarded, img::frame_ex_image<123>>(123,
                                                                     {BLFX_PTR(VBLEthernetErrorForwarded, mFrameData)});
}

TEST(CabiWrite, MostPacketMatchesImage) {
  expect_image<VBLMOSTPkt, img::most_pkt_image>(32, {BLFX_PTR(VBLMOSTPkt, mPktData)});
}

TEST(CabiWrite, MostVariableTypesMatchImages) {
  expect_image<VBLMOSTPkt2, img::most_pkt2_image>(33, {BLFX_PTR(VBLMOSTPkt2, mPktData)});
  expect_image<VBLMOSTAllocTab, img::most_alloc_tab_image>(69, {BLFX_PTR(VBLMOSTAllocTab, mTableData)});
  expect_image<VBLMOST150Message, img::most150_message_image>(76, {BLFX_PTR(VBLMOST150Message, mMsg)});
  expect_image<VBLMOST150Pkt, img::most150_pkt_image>(77, {BLFX_PTR(VBLMOST150Pkt, mPktData)});
  expect_image<VBLMOSTEthernetPkt, img::most_ethernet_pkt_image>(78, {BLFX_PTR(VBLMOSTEthernetPkt, mPktData)});
  expect_image<VBLMOST150MessageFragment, img::most150_message_fragment_image>(
      79, {BLFX_PTR(VBLMOST150MessageFragment, mFirstData)});
  expect_image<VBLMOST150PktFragment, img::most150_pkt_fragment_image>(80,
                                                                        {BLFX_PTR(VBLMOST150PktFragment, mFirstData)});
  expect_image<VBLMOSTEthernetPktFragment, img::most_ethernet_pkt_fragment_image>(
      81, {BLFX_PTR(VBLMOSTEthernetPktFragment, mFirstData)});
  expect_image<VBLMOST150AllocTab, img::most150_alloc_tab_image>(83, {BLFX_PTR(VBLMOST150AllocTab, mTableData)});
  expect_image<VBLMOST50Message, img::most50_message_image>(84, {BLFX_PTR(VBLMOST50Message, mMsg)});
  expect_image<VBLMOST50Pkt, img::most50_pkt_image>(85, {BLFX_PTR(VBLMOST50Pkt, mPktData)});
}

namespace {

// An environment variable (type 8) with the image's values and `name` and
// `data` as its parts, the lengths as given.
VBLEnvironmentVariable env_var(const void* name, std::uint32_t name_length, const void* data,
                               std::uint32_t data_length) {
  const part_bytes parts = blfx_variable_checks::default_parts<img::environment_variable_image>();
  std::vector<std::vector<wchar_t>> wide;
  auto s = structure_of<VBLEnvironmentVariable, img::environment_variable_image>(
      8, {BLFX_PTR(VBLEnvironmentVariable, mName), BLFX_PTR(VBLEnvironmentVariable, mData)}, parts, wide);
  s.mName = static_cast<char*>(const_cast<void*>(name));
  s.mNameLength = name_length;
  s.mData = static_cast<uint8_t*>(const_cast<void*>(data));
  s.mDataLength = data_length;
  return s;
}

}  // namespace

// ---------------------------------------------------------------------------
// The caller's size field is not used for a converted type: the reference
// library takes one value only (the disk size for 71, 78, 83, 92, 102, 120
// to 123 and 128, writing a malformed object for 102, 120 to 123 and 128
// when it differs; the structure's size plus the parts' bytes for the
// others); blfx writes the well-formed object whatever it says
// (format-notes §18).
TEST(CabiWrite, CallerSizeIgnoredForVariableTypes) {
  const std::uint32_t sizes[] = {16, 69, 72, 0x7FFFFFFFu, 0xFFFFFFFFu};
  for (const std::uint32_t size : sizes) {
    SCOPED_TRACE(size);
    scratch_dir dir;
    write_file f(dir);
    const part_bytes parts = blfx_variable_checks::default_parts<img::frame_ex_image<120>>();
    std::vector<std::vector<wchar_t>> wide;
    auto ex = structure_of<VBLEthernetFrameEx, img::frame_ex_image<120>>(
        120, {BLFX_PTR(VBLEthernetFrameEx, mFrameData)}, parts, wide);
    ex.mHeader.mBase.mObjectSize = size;
    EXPECT_EQ(f.write(ex), 1);
    auto rx = structure_of<VBLEthernetRxError, img::ethernet_rx_error_image>(
        102, {BLFX_PTR(VBLEthernetRxError, mFrameData)}, parts, wide);
    rx.mHeader.mBase.mObjectSize = size;
    EXPECT_EQ(f.write(rx), 1);
    const auto tparts = blfx_variable_checks::default_parts<img::trigger_condition_image>();
    auto tc = structure_of<VBLTriggerCondition, img::trigger_condition_image>(
        128,
        {BLFX_PTR(VBLTriggerCondition, mDynamic.mTriggerBlockName),
         BLFX_PTR(VBLTriggerCondition, mDynamic.mTriggerCondition)},
        tparts, wide);
    tc.mHeader.mBase.mObjectSize = size;
    EXPECT_EQ(f.write(tc), 1);
    auto ev = env_var("abc", 3, "defgh", 5);
    ev.mHeader.mBase.mObjectSize = size;
    EXPECT_EQ(f.write(ev), 1);
    const auto objects = f.close();
    ASSERT_EQ(objects.size(), 4u);
    EXPECT_EQ(objects[0], img::frame_ex_bytes(120));
    EXPECT_EQ(objects[1], img::ethernet_rx_error_bytes());
    EXPECT_EQ(objects[2], img::trigger_condition_bytes());
    EXPECT_EQ(objects[3].size(), 56u);  // 48 + 3 + 5
  }
}

// A part whose pointer is null is refused unless its length is 0.
TEST(CabiWrite, NullPointerNonZeroLength) {
  scratch_dir dir;
  write_file f(dir);
  auto a = env_var(nullptr, 3, "defgh", 5);
  EXPECT_EQ(f.write(a), 0);
  auto b = env_var("abc", 3, nullptr, 1);
  EXPECT_EQ(f.write(b), 0);
  f.write_sentinel();
  auto c = env_var(nullptr, 0, nullptr, 0);
  EXPECT_EQ(f.write(c), 1);
  const auto objects = f.close();
  ASSERT_EQ(objects.size(), 2u);
  EXPECT_EQ(objects[0], sentinel_bytes());
  EXPECT_EQ(objects[1].size(), 48u);  // the fixed part alone
  EXPECT_EQ(blfx::test::le(objects[1], 32, 4), 0u);
  EXPECT_EQ(blfx::test::le(objects[1], 36, 4), 0u);
}

// Lengths whose sum, with the fixed part, passes 2^32 - 1: refused, nothing
// read from the parts (each points at 3 bytes) and nothing written. The
// sum is formed in 64 bits: 0x80000000 + 0x80000000 is 0 in 32 bits.
TEST(CabiWrite, LengthsOverflowOsz) {
  scratch_dir dir;
  write_file f(dir);
  static const char three[3] = {'a', 'b', 'c'};
  auto wrap = env_var(three, 0x80000000u, three, 0x80000000u);
  EXPECT_EQ(f.write(wrap), 0);
  auto all = env_var(three, 0xFFFFFFFFu, three, 0xFFFFFFFFu);
  EXPECT_EQ(f.write(all), 0);
  // Three lengths: 72 + 3 * 0x55555555 = 2^32 + 71.
  VBLGlobalMarker gm;
  std::memset(&gm, 0, sizeof gm);
  gm.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
  gm.mHeader.mBase.mHeaderSize = 32;
  gm.mHeader.mBase.mHeaderVersion = 1;
  gm.mHeader.mBase.mObjectSize = sizeof gm;
  gm.mHeader.mBase.mObjectType = BL_OBJ_TYPE_GLOBAL_MARKER;
  gm.mGroupName = const_cast<char*>(three);
  gm.mMarkerName = const_cast<char*>(three);
  gm.mDescription = const_cast<char*>(three);
  gm.mGroupNameLength = gm.mMarkerNameLength = gm.mDescriptionLength = 0x55555555u;
  EXPECT_EQ(f.write(gm), 0);
  f.write_sentinel();
  const auto objects = f.close();
  ASSERT_EQ(objects.size(), 1u);
  EXPECT_EQ(objects[0], sentinel_bytes());
}

// A length above the largest object blfx's reader takes (64 MiB) is refused
// before a part byte is read or anything is allocated: each part here is 3
// bytes, so a read of its length would leave the buffer (ASan legs).
TEST(CabiWrite, HugeLengthMemberRefusedBeforeReading) {
  scratch_dir dir;
  write_file f(dir);
  auto three = std::make_unique<char[]>(3);
  std::memcpy(three.get(), "abc", 3);
  auto big = env_var(three.get(), 3, three.get(), (64u << 20) - 48u - 3u + 1u);  // one byte past 64 MiB
  EXPECT_EQ(f.write(big), 0);
  auto huge = env_var(three.get(), 3, three.get(), 0xFFFFFFFFu);
  EXPECT_EQ(f.write(huge), 0);
  f.write_sentinel();
  const auto objects = f.close();
  ASSERT_EQ(objects.size(), 1u);
  EXPECT_EQ(objects[0], sentinel_bytes());
}

// A fixed-size or unknown type whose size field is above the largest object
// blfx's reader takes (64 MiB) is refused before a byte past its base
// header is read: the buffer holds 56 bytes (ASan legs).
TEST(CabiWrite, SizeFieldAboveCapRefusedBeforeReading) {
  scratch_dir dir;
  write_file f(dir);
  for (const std::uint32_t type : {std::uint32_t{BL_OBJ_TYPE_CAN_MESSAGE2}, 200u}) {
    for (const std::uint32_t size : {(64u << 20) + 1u, 0xFFFFFFFFu}) {
      auto buffer = std::make_unique<unsigned char[]>(56);
      const std::uint32_t base[4] = {BL_OBJ_SIGNATURE, 32u | (1u << 16), size, type};
      std::memcpy(buffer.get(), base, sizeof base);
      EXPECT_EQ(f.write_raw(buffer.get()), 0) << type << " " << size;
    }
  }
  f.write_sentinel();
  const auto objects = f.close();
  ASSERT_EQ(objects.size(), 1u);
  EXPECT_EQ(objects[0], sentinel_bytes());
}

// ---------------------------------------------------------------------------
// What a converted type reads of the caller's memory (format-notes §18):
// its members that are not pointers, and a part's pointer slot only when
// its length is not 0. Each converted type with every length 0 is
// written from a heap buffer of exactly its disk size (its size field that
// size, as a reference caller passes it), shorter than the structure where
// the 64-bit pointer slots end past the disk fixed part (all but 71, 78, 83
// and 92): the ASan legs report any read past the buffer. Its pointer slots
// hold a pointer that is not null, so the zero slots on disk are the
// writer's.

namespace {

template <class S, class I>
void expect_empty_from_exact_buffer(std::uint32_t number, const std::vector<std::size_t>& pointers) {
  SCOPED_TRACE("type " + std::to_string(number));
  static const unsigned char unused = 0x5A;
  const void* const not_null = &unused;
  const part_bytes empty(blfx_variable_checks::default_parts<I>().size());
  std::vector<std::vector<wchar_t>> wide;
  S s = structure_of<S, I>(number, pointers, empty, wide);
  auto* const b = reinterpret_cast<unsigned char*>(&s);
  for (const std::size_t p : pointers) {
    std::memcpy(b + p, &not_null, sizeof not_null);
  }
  const auto want = blfx_variable_checks::var_image<I>(empty, {}, number);
  ASSERT_LE(want.size(), sizeof s);
  const std::uint32_t disk_size = static_cast<std::uint32_t>(want.size());
  std::memcpy(b + 8, &disk_size, 4);
  auto buffer = std::make_unique<unsigned char[]>(want.size());
  std::memcpy(buffer.get(), b, want.size());
  scratch_dir dir;
  write_file f(dir);
  EXPECT_EQ(f.write_raw(buffer.get()), 1);
  const auto objects = f.close();
  ASSERT_EQ(objects.size(), 1u);
  EXPECT_EQ(objects[0], want);
}

// Each type by number, one test each (so an ASan report names its type).
void empty_from_exact_buffer(std::uint32_t n) {
  switch (n) {
    case 6:
    case 7:
    case 8:
    case 9:
      expect_empty_from_exact_buffer<VBLEnvironmentVariable, img::environment_variable_image>(
          n, {BLFX_PTR(VBLEnvironmentVariable, mName), BLFX_PTR(VBLEnvironmentVariable, mData)});
      return;
    case 32:
      expect_empty_from_exact_buffer<VBLMOSTPkt, img::most_pkt_image>(32, {BLFX_PTR(VBLMOSTPkt, mPktData)});
      return;
    case 33:
      expect_empty_from_exact_buffer<VBLMOSTPkt2, img::most_pkt2_image>(33, {BLFX_PTR(VBLMOSTPkt2, mPktData)});
      return;
    case 65:
      expect_empty_from_exact_buffer<VBLAppText, img::app_text_image>(65, {BLFX_PTR(VBLAppText, mText)});
      return;
    case 69:
      expect_empty_from_exact_buffer<VBLMOSTAllocTab, img::most_alloc_tab_image>(
          69, {BLFX_PTR(VBLMOSTAllocTab, mTableData)});
      return;
    case 71:
      expect_empty_from_exact_buffer<VBLEthernetFrame, img::ethernet_frame_image>(
          71, {BLFX_PTR(VBLEthernetFrame, mPayLoad)});
      return;
    case 72:
      expect_empty_from_exact_buffer<VBLSystemVariable, img::system_variable_image>(
          72, {BLFX_PTR(VBLSystemVariable, mName), BLFX_PTR(VBLSystemVariable, mData)});
      return;
    case 76:
      expect_empty_from_exact_buffer<VBLMOST150Message, img::most150_message_image>(
          76, {BLFX_PTR(VBLMOST150Message, mMsg)});
      return;
    case 77:
      expect_empty_from_exact_buffer<VBLMOST150Pkt, img::most150_pkt_image>(77, {BLFX_PTR(VBLMOST150Pkt, mPktData)});
      return;
    case 78:
      expect_empty_from_exact_buffer<VBLMOSTEthernetPkt, img::most_ethernet_pkt_image>(
          78, {BLFX_PTR(VBLMOSTEthernetPkt, mPktData)});
      return;
    case 79:
      expect_empty_from_exact_buffer<VBLMOST150MessageFragment, img::most150_message_fragment_image>(
          79, {BLFX_PTR(VBLMOST150MessageFragment, mFirstData)});
      return;
    case 80:
      expect_empty_from_exact_buffer<VBLMOST150PktFragment, img::most150_pkt_fragment_image>(
          80, {BLFX_PTR(VBLMOST150PktFragment, mFirstData)});
      return;
    case 81:
      expect_empty_from_exact_buffer<VBLMOSTEthernetPktFragment, img::most_ethernet_pkt_fragment_image>(
          81, {BLFX_PTR(VBLMOSTEthernetPktFragment, mFirstData)});
      return;
    case 83:
      expect_empty_from_exact_buffer<VBLMOST150AllocTab, img::most150_alloc_tab_image>(
          83, {BLFX_PTR(VBLMOST150AllocTab, mTableData)});
      return;
    case 84:
      expect_empty_from_exact_buffer<VBLMOST50Message, img::most50_message_image>(84,
                                                                                  {BLFX_PTR(VBLMOST50Message, mMsg)});
      return;
    case 85:
      expect_empty_from_exact_buffer<VBLMOST50Pkt, img::most50_pkt_image>(85, {BLFX_PTR(VBLMOST50Pkt, mPktData)});
      return;
    case 92:
      expect_empty_from_exact_buffer<VBLEventComment, img::event_comment_image>(92, {BLFX_PTR(VBLEventComment, mText)});
      return;
    case 93:
      expect_empty_from_exact_buffer<VBLWlanFrame, img::wlan_frame_image>(93, {BLFX_PTR(VBLWlanFrame, mFrameData)});
      return;
    case 96:
      expect_empty_from_exact_buffer<VBLGlobalMarker, img::global_marker_image>(
          96, {BLFX_PTR(VBLGlobalMarker, mGroupName), BLFX_PTR(VBLGlobalMarker, mMarkerName),
               BLFX_PTR(VBLGlobalMarker, mDescription)});
      return;
    case 97:
      expect_empty_from_exact_buffer<VBLAfdxFrame, img::afdx_frame_image>(97, {BLFX_PTR(VBLAfdxFrame, mPayLoad)});
      return;
    case 102:
      expect_empty_from_exact_buffer<VBLEthernetRxError, img::ethernet_rx_error_image>(
          102, {BLFX_PTR(VBLEthernetRxError, mFrameData)});
      return;
    case 118:
      expect_empty_from_exact_buffer<VBLTestStructure, img::test_structure_image>(
          118, {BLFX_PTR(VBLTestStructure, mExecutingObjectName), BLFX_PTR(VBLTestStructure, mName),
                BLFX_PTR(VBLTestStructure, mText)});
      return;
    case 119:
      expect_empty_from_exact_buffer<VBLDiagRequestInterpretation, img::diag_request_interpretation_image>(
          119, {BLFX_PTR(VBLDiagRequestInterpretation, mEcuQualifier),
                BLFX_PTR(VBLDiagRequestInterpretation, mVariantQualifier),
                BLFX_PTR(VBLDiagRequestInterpretation, mServiceQualifier)});
      return;
    case 120:
      expect_empty_from_exact_buffer<VBLEthernetFrameEx, img::frame_ex_image<120>>(
          120, {BLFX_PTR(VBLEthernetFrameEx, mFrameData)});
      return;
    case 121:
      expect_empty_from_exact_buffer<VBLEthernetFrameForwarded, img::frame_ex_image<121>>(
          121, {BLFX_PTR(VBLEthernetFrameForwarded, mFrameData)});
      return;
    case 122:
      expect_empty_from_exact_buffer<VBLEthernetErrorEx, img::frame_ex_image<122>>(
          122, {BLFX_PTR(VBLEthernetErrorEx, mFrameData)});
      return;
    case 123:
      expect_empty_from_exact_buffer<VBLEthernetErrorForwarded, img::frame_ex_image<123>>(
          123, {BLFX_PTR(VBLEthernetErrorForwarded, mFrameData)});
      return;
    case 128:
      expect_empty_from_exact_buffer<VBLTriggerCondition, img::trigger_condition_image>(
          128, {BLFX_PTR(VBLTriggerCondition, mDynamic.mTriggerBlockName),
                BLFX_PTR(VBLTriggerCondition, mDynamic.mTriggerCondition)});
      return;
    default:
      FAIL() << "no structure for type " << n;
  }
}

}  // namespace

class CabiWriteEmpty : public testing::TestWithParam<std::uint32_t> {};

TEST_P(CabiWriteEmpty, FromExactDiskSizeBuffer) { empty_from_exact_buffer(GetParam()); }

INSTANTIATE_TEST_SUITE_P(ConvertedTypes, CabiWriteEmpty,
                         testing::Values(6u, 7u, 8u, 9u, 32u, 33u, 65u, 69u, 71u, 72u, 76u, 77u, 78u, 79u, 80u, 81u,
                                         83u, 84u, 85u, 92u, 93u, 96u, 97u, 102u, 118u, 119u, 120u, 121u, 122u, 123u,
                                         128u),
                         [](const testing::TestParamInfo<std::uint32_t>& type) {
                           return "type_" + std::to_string(type.param);
                         });

// A two-part type with its first part non-empty and its last part empty,
// from a heap buffer that ends where the empty part's 64-bit pointer slot
// starts (the non-empty part's slot inside it, the size field the disk
// size): written as the image, and the ASan legs report any read of the
// empty part's slot. Types 8, 72 and 128 (the two-part types whose last
// part's slot is the structure's last member).

namespace {

template <class S, class I>
void expect_mixed_from_short_buffer(std::uint32_t number, const std::vector<std::size_t>& pointers) {
  SCOPED_TRACE("type " + std::to_string(number));
  ASSERT_EQ(pointers.size(), 2u);
  part_bytes parts = blfx_variable_checks::default_parts<I>();
  ASSERT_EQ(parts.size(), 2u);
  ASSERT_FALSE(parts[0].empty());
  parts[1].clear();
  std::vector<std::vector<wchar_t>> wide;
  S s = structure_of<S, I>(number, pointers, parts, wide);
  auto* const b = reinterpret_cast<unsigned char*>(&s);
  const auto want = blfx_variable_checks::var_image<I>(parts, {}, number);
  const std::uint32_t disk_size = static_cast<std::uint32_t>(want.size());
  std::memcpy(b + 8, &disk_size, 4);
  const std::size_t owned = pointers[1];  // up to the empty part's slot
  ASSERT_GE(owned, pointers[0] + sizeof(void*));
  auto buffer = std::make_unique<unsigned char[]>(owned);
  std::memcpy(buffer.get(), b, owned);
  scratch_dir dir;
  write_file f(dir);
  EXPECT_EQ(f.write_raw(buffer.get()), 1);
  const auto objects = f.close();
  ASSERT_EQ(objects.size(), 1u);
  EXPECT_EQ(objects[0], want);
}

}  // namespace

TEST(CabiWrite, MixedPartsFromBufferEndingAtEmptySlot) {
  expect_mixed_from_short_buffer<VBLEnvironmentVariable, img::environment_variable_image>(
      8, {BLFX_PTR(VBLEnvironmentVariable, mName), BLFX_PTR(VBLEnvironmentVariable, mData)});
  expect_mixed_from_short_buffer<VBLSystemVariable, img::system_variable_image>(
      72, {BLFX_PTR(VBLSystemVariable, mName), BLFX_PTR(VBLSystemVariable, mData)});
  expect_mixed_from_short_buffer<VBLTriggerCondition, img::trigger_condition_image>(
      128, {BLFX_PTR(VBLTriggerCondition, mDynamic.mTriggerBlockName),
            BLFX_PTR(VBLTriggerCondition, mDynamic.mTriggerCondition)});
}

// A part may point into the structure itself: its bytes are read as they
// are, the structure is not changed, and the object is built apart from it.
TEST(CabiWrite, PartPointingIntoTheStructure) {
  scratch_dir dir;
  write_file f(dir);
  auto s = env_var(nullptr, 0, nullptr, 0);
  s.mName = reinterpret_cast<char*>(&s);  // its own first 16 bytes
  s.mNameLength = 16;
  s.mData = reinterpret_cast<uint8_t*>(&s.mNameLength);
  s.mDataLength = 8;  // its own two length members
  const auto before = bytes_of(&s, sizeof s);
  EXPECT_EQ(f.write(s), 1);
  EXPECT_EQ(bytes_of(&s, sizeof s), before);
  const auto objects = f.close();
  ASSERT_EQ(objects.size(), 1u);
  ASSERT_EQ(objects[0].size(), 48u + 16u + 8u);
  EXPECT_TRUE(std::equal(before.begin(), before.begin() + 16, objects[0].begin() + 48));
  EXPECT_TRUE(std::equal(before.begin() + 32, before.begin() + 40, objects[0].begin() + 64));
}

// A converted object's header is written as given, apart from its size:
// here a header size field of 48 and a client index of 0x1234 on an
// environment variable, and a version-2 MOST object's reserved byte +21.
TEST(CabiWrite, ConvertedHeaderAsGiven) {
  scratch_dir dir;
  write_file f(dir);
  auto s = env_var("abc", 3, "defgh", 5);
  s.mHeader.mBase.mHeaderSize = 48;
  s.mHeader.mClientIndex = 0x1234;
  EXPECT_EQ(f.write(s), 1);
  const part_bytes parts = blfx_variable_checks::default_parts<img::most_pkt2_image>();
  std::vector<std::vector<wchar_t>> wide;
  auto m = structure_of<VBLMOSTPkt2, img::most_pkt2_image>(33, {BLFX_PTR(VBLMOSTPkt2, mPktData)}, parts, wide);
  m.mHeader.mReserved1 = 0x77;
  EXPECT_EQ(f.write(m), 1);
  const auto objects = f.close();
  ASSERT_EQ(objects.size(), 2u);
  const auto want_env = bytes_of(&s, 32);
  EXPECT_TRUE(std::equal(want_env.begin(), want_env.begin() + 8, objects[0].begin()));    // to the size
  EXPECT_TRUE(std::equal(want_env.begin() + 12, want_env.end(), objects[0].begin() + 12));  // after it
  EXPECT_EQ(blfx::test::le(objects[0], 4, 2), 48u);
  EXPECT_EQ(blfx::test::le(objects[0], 8, 4), 56u);
  auto want_most = img::most_pkt2_bytes();
  want_most[21] = std::byte{0x77};
  EXPECT_EQ(objects[1], want_most);
}

// ---------------------------------------------------------------------------
// The checks every type gets (format-notes §18).

TEST(CabiWrite, Type10Refused) {
  scratch_dir dir;
  write_file f(dir);
  std::array<unsigned char, 32> c{};
  const std::uint32_t base[4] = {BL_OBJ_SIGNATURE, 16u | (1u << 16), 32u, BL_OBJ_TYPE_LOG_CONTAINER};
  std::memcpy(c.data(), base, sizeof base);
  EXPECT_EQ(f.write_raw(c.data()), 0);
  f.write_sentinel();
  const auto objects = f.close();
  ASSERT_EQ(objects.size(), 1u);
  EXPECT_EQ(objects[0], sentinel_bytes());
}

// An object of 32 bytes or more whose exact time offset reaches 2^63 ns
// (format-notes §3 step 2, §8; the cases and their worked values:
// time_offset_cases() in writer_helpers.hpp) returns 0 and writes nothing,
// the handle still usable (the sentinel after it is written); every other
// case returns 1 and is written. The same for a converted (variable-length)
// type, the environment variable, built from its members.
TEST(CabiWrite, TimeOffsetReaching2To63Refused) {
  for (const auto& c : blfx::test::time_offset_cases()) {
    SCOPED_TRACE(::testing::Message() << c.flags << " " << c.raw);
    scratch_dir dir;
    write_file f(dir);
    auto m = can_message(0);
    m.mHeader.mObjectFlags = c.flags;
    m.mHeader.mObjectTimeStamp = c.raw;
    EXPECT_EQ(f.write(m), c.refused ? 0 : 1);
    auto e = env_var("abc", 3, "defgh", 5);
    e.mHeader.mObjectFlags = c.flags;
    e.mHeader.mObjectTimeStamp = c.raw;
    EXPECT_EQ(f.write(e), c.refused ? 0 : 1);
    f.write_sentinel();
    const auto objects = f.close();
    ASSERT_EQ(objects.size(), c.refused ? 1u : 3u);
    if (!c.refused) {
      EXPECT_EQ(objects[0], bytes_of(&m, sizeof m));
      EXPECT_EQ(blfx::test::read_le(objects[1], 16, 4), c.flags);
      EXPECT_EQ(blfx::test::read_le(objects[1], 24, 8), c.raw);
    }
    EXPECT_EQ(objects.back(), sentinel_bytes());
  }
}

TEST(CabiWrite, SizeBelow16) {
  scratch_dir dir;
  write_file f(dir);
  for (const std::uint32_t size : {0u, 1u, 15u}) {
    auto m = can_message(1);
    m.mHeader.mBase.mObjectSize = size;
    EXPECT_EQ(f.write(m), 0) << size;
    auto e = env_var("abc", 3, "defgh", 5);
    e.mHeader.mBase.mObjectSize = size;
    EXPECT_EQ(f.write(e), 0) << size;
  }
  f.write_sentinel();
  const auto objects = f.close();
  ASSERT_EQ(objects.size(), 1u);
  EXPECT_EQ(objects[0], sentinel_bytes());
}

// A bad signature is refused for a fixed-size, an opaque and every
// converted type.
TEST(CabiWrite, BadSignatureRefusedForEveryType) {
  scratch_dir dir;
  write_file f(dir);
  auto m = can_message(1);
  m.mHeader.mBase.mSignature = 0x12345678u;
  EXPECT_EQ(f.write(m), 0);
  const std::uint32_t converted[] = {6,  7,  8,  9,  32, 33, 65, 69, 71,  72,  76,  77,  78,  79,  80, 81,
                                     83, 84, 85, 92, 93, 96, 97, 102, 118, 119, 120, 121, 122, 123, 128};
  for (const std::uint32_t n : converted) {
    // A buffer as large as any of their structures, all zero: lengths 0.
    std::array<std::uint64_t, 16> s{};
    const std::uint32_t base[4] = {0x4A424F4Du, 32u | (1u << 16), 128u, n};  // "MOBJ"
    std::memcpy(s.data(), base, sizeof base);
    EXPECT_EQ(f.write_raw(s.data()), 0) << n;
    // The same object with the signature is written.
    s[0] = std::uint64_t{BL_OBJ_SIGNATURE} | (std::uint64_t{32u | (1u << 16)} << 32);
    EXPECT_EQ(f.write_raw(s.data()), 1) << n;
  }
  auto opaque = can_message(1);
  opaque.mHeader.mBase.mObjectType = 200;
  opaque.mHeader.mBase.mSignature = 0;
  EXPECT_EQ(f.write(opaque), 0);
  const auto objects = f.close();
  EXPECT_EQ(objects.size(), std::size(converted));
}

// A fixed-size object is written as its size field's bytes, as given: tail
// padding, a short or long object and an unknown type alike.
TEST(CabiWrite, FixedVerbatim) {
  scratch_dir dir;
  write_file f(dir);
  VBLCANErrorFrame ef;
  std::memset(&ef, 0xEE, sizeof ef);  // 36..39 tail padding
  ef.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
  ef.mHeader.mBase.mHeaderSize = 32;
  ef.mHeader.mBase.mHeaderVersion = 1;
  ef.mHeader.mBase.mObjectSize = sizeof ef;
  ef.mHeader.mBase.mObjectType = BL_OBJ_TYPE_CAN_ERROR;
  // Flags 0xEEEEEEEE take bit 1 (ns): a timestamp below 2^63 ns is written.
  ef.mHeader.mObjectTimeStamp = 0x00EEEEEEEEEEEEEEull;
  EXPECT_EQ(f.write(ef), 1);
  std::array<unsigned char, 64> big{};
  for (std::size_t i = 0; i < big.size(); ++i) {
    big[i] = static_cast<unsigned char>(0x40 + i);
  }
  const std::uint32_t short86[4] = {BL_OBJ_SIGNATURE, 32u | (1u << 16), 40u, BL_OBJ_TYPE_CAN_MESSAGE2};
  std::memcpy(big.data(), short86, sizeof short86);
  EXPECT_EQ(f.write_raw(big.data()), 1);
  const std::uint32_t long86[4] = {BL_OBJ_SIGNATURE, 32u | (1u << 16), 57u, BL_OBJ_TYPE_CAN_MESSAGE2};
  std::memcpy(big.data(), long86, sizeof long86);
  EXPECT_EQ(f.write_raw(big.data()), 1);
  const std::uint32_t unknown[4] = {BL_OBJ_SIGNATURE, 32u | (1u << 16), 45u, 200u};
  std::memcpy(big.data(), unknown, sizeof unknown);
  EXPECT_EQ(f.write_raw(big.data()), 1);
  const auto objects = f.close();
  ASSERT_EQ(objects.size(), 4u);
  EXPECT_EQ(objects[0], bytes_of(&ef, sizeof ef));
  std::memcpy(big.data(), short86, sizeof short86);
  EXPECT_EQ(objects[1], bytes_of(big.data(), 40));
  std::memcpy(big.data(), long86, sizeof long86);
  EXPECT_EQ(objects[2], bytes_of(big.data(), 57));
  std::memcpy(big.data(), unknown, sizeof unknown);
  EXPECT_EQ(objects[3], bytes_of(big.data(), 45));
}

// A structure of type `type` with every byte 0xEE (its gaps and tail
// padding included), then a version-1 header of its own size.
template <class S>
S filled_fixed(std::uint32_t type) {
  S s;
  std::memset(&s, 0xEE, sizeof s);
  s.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
  s.mHeader.mBase.mHeaderSize = 32;
  s.mHeader.mBase.mHeaderVersion = 1;
  s.mHeader.mBase.mObjectSize = sizeof s;
  s.mHeader.mBase.mObjectType = type;
  s.mHeader.mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS;
  s.mHeader.mClientIndex = 0;
  s.mHeader.mObjectVersion = 0;
  s.mHeader.mObjectTimeStamp = 2000000;
  return s;
}

// The decode of `bytes` into T, which must succeed.
template <class T>
T decoded(const std::vector<std::byte>& bytes) {
  auto v = blfx::object_view::from_bytes(bytes);
  EXPECT_TRUE(v.has_value());
  auto d = blfx::decode<T>(v.value());
  EXPECT_TRUE(d.has_value());
  return d.has_value() ? d.value() : T{};
}

// The fixed-size structures of the 2026 editions (CAN_and_General §3.41,
// §3.42; Ethernet §3.10 to §3.13) are written as their bytes, gaps and tail
// padding as given: each object read back is the structure, each member at
// its measured offset (docs/format-notes.md §12.1, §12.2), and the C++
// decode of the same bytes gives the members' values.
TEST(CabiWrite, Fixed2026StructuresAsDiskForm) {
  scratch_dir dir;
  write_file f(dir);
  auto vs = filled_fixed<VBLVideoSync>(BL_OBJ_TYPE_VIDEOSYNC);
  vs.mFrameNumber = 0x8877665544332211u;
  auto ms = filled_fixed<VBLMacsecStatus>(BL_OBJ_TYPE_MACSEC_STATUS);
  ms.mChannel = 0x0102;
  ms.mFlags = 0xFFE5;
  ms.mLinkStatus = 10;
  for (int i = 0; i < 6; ++i) {
    ms.mAddr[i] = static_cast<uint8_t>(0xA0 + i);
  }
  ms.mPort = 0x0304;
  ms.mAN = 0x05;
  ms.mHardwareChannel = 0x06;
  auto st = filled_fixed<VBL10BaseT1SStatus>(BL_OBJ_TYPE_10BASET1S_STATUS);
  st.mChannel = 0x1112;
  st.mStatusField = 0xFE01;
  st.mHardwareChannel = 0x13;
  auto sc = filled_fixed<VBL10BaseT1SStatistic>(BL_OBJ_TYPE_10BASET1S_STATISTIC);
  sc.mChannel = 0x2122;
  sc.mRemoteJabberCount = 0x23242526u;
  sc.mCorruptedTransmitCount = 0x27282930u;
  sc.mHardwareChannel = 0x1234;
  auto tp = filled_fixed<VBLTunnelProtocolDecoderEvent>(BL_OBJ_TYPE_TUNNEL_PROTOCOL_DECODER_EVENT);
  tp.mDecoderType = 0x31323334u;
  tp.mEventType = 0x35363738u;
  tp.mDeviceId = 0x39404142u;
  tp.mStreamId = 0x43444546u;
  tp.mInterfaceId = 0x47484950u;
  auto cy = filled_fixed<VBL10BaseT1SCycleStatistic>(BL_OBJ_TYPE_10BASET1S_CYCLESTATISTIC);
  cy.mChannel = 0x5152;
  cy.mCycleCounter = 0x5354555657585960u;
  cy.mObservedEmptyCycles = 0x6162;
  cy.mObservedCycles = 0x6364;
  cy.mCurrShortestCycleTime = 0x65666768u;
  cy.mCurrLongestCycleTime = 0x69707172u;
  cy.mFlags = 0xFFFFFFFFu;
  cy.mHardwareChannel = 0x7374;
  EXPECT_EQ(f.write(vs), 1);
  EXPECT_EQ(f.write(ms), 1);
  EXPECT_EQ(f.write(st), 1);
  EXPECT_EQ(f.write(sc), 1);
  EXPECT_EQ(f.write(tp), 1);
  EXPECT_EQ(f.write(cy), 1);
  const auto objects = f.close();
  ASSERT_EQ(objects.size(), 6u);
  using blfx::test::le;

  ASSERT_EQ(objects[0], bytes_of(&vs, 40));
  EXPECT_EQ(le(objects[0], 32, 8), 0x8877665544332211u);
  EXPECT_EQ(decoded<blfx::video_sync>(objects[0]).frame_number, std::optional<std::uint64_t>{0x8877665544332211u});

  ASSERT_EQ(objects[1], bytes_of(&ms, 48));
  EXPECT_EQ(le(objects[1], 32, 2), 0x0102u);
  EXPECT_EQ(le(objects[1], 34, 2), 0xFFE5u);
  EXPECT_EQ(le(objects[1], 36, 1), 10u);
  EXPECT_EQ(le(objects[1], 37, 6), 0xA5A4A3A2A1A0u);
  EXPECT_EQ(le(objects[1], 43, 1), 0xEEu);  // the alignment gap, as given
  EXPECT_EQ(le(objects[1], 44, 2), 0x0304u);
  EXPECT_EQ(le(objects[1], 46, 1), 0x05u);
  EXPECT_EQ(le(objects[1], 47, 1), 0x06u);
  const auto m = decoded<blfx::macsec_status>(objects[1]);
  EXPECT_EQ(m.channel, std::optional<std::uint16_t>{0x0102});
  EXPECT_EQ(m.flags, std::optional<std::uint16_t>{0xFFE5});
  EXPECT_EQ(m.link_status, std::optional<std::uint8_t>{10});
  ASSERT_TRUE(m.addr.has_value());
  EXPECT_EQ((*m.addr)[0], std::byte{0xA0});
  EXPECT_EQ((*m.addr)[5], std::byte{0xA5});
  EXPECT_EQ(m.port, std::optional<std::uint16_t>{0x0304});
  EXPECT_EQ(m.an, std::optional<std::uint8_t>{0x05});
  EXPECT_EQ(m.hardware_channel, std::optional<std::uint8_t>{0x06});

  ASSERT_EQ(objects[2], bytes_of(&st, 40));
  EXPECT_EQ(le(objects[2], 32, 2), 0x1112u);
  EXPECT_EQ(le(objects[2], 34, 2), 0xFE01u);
  EXPECT_EQ(le(objects[2], 36, 1), 0x13u);
  const auto s = decoded<blfx::ten_base_t1s_status>(objects[2]);
  EXPECT_EQ(s.status_field, std::optional<std::uint16_t>{0xFE01});
  EXPECT_EQ(s.hardware_channel, std::optional<std::uint8_t>{0x13});
  EXPECT_EQ(s.trailing.size(), 3u);

  ASSERT_EQ(objects[3], bytes_of(&sc, 48));
  EXPECT_EQ(le(objects[3], 32, 2), 0x2122u);
  EXPECT_EQ(le(objects[3], 36, 4), 0x23242526u);
  EXPECT_EQ(le(objects[3], 40, 4), 0x27282930u);
  EXPECT_EQ(le(objects[3], 44, 2), 0x1234u);
  const auto c = decoded<blfx::ten_base_t1s_statistic>(objects[3]);
  EXPECT_EQ(c.remote_jabber_count, std::optional<std::uint32_t>{0x23242526u});
  EXPECT_EQ(c.corrupted_transmit_count, std::optional<std::uint32_t>{0x27282930u});
  EXPECT_EQ(c.hardware_channel, std::optional<std::uint16_t>{0x1234});

  ASSERT_EQ(objects[4], bytes_of(&tp, 56));
  EXPECT_EQ(le(objects[4], 32, 4), 0x31323334u);
  EXPECT_EQ(le(objects[4], 48, 4), 0x47484950u);
  const auto t = decoded<blfx::tunnel_protocol_decoder_event>(objects[4]);
  EXPECT_EQ(t.decoder_type, std::optional<std::uint32_t>{0x31323334u});
  EXPECT_EQ(t.event_type, std::optional<std::uint32_t>{0x35363738u});
  EXPECT_EQ(t.device_id, std::optional<std::uint32_t>{0x39404142u});
  EXPECT_EQ(t.stream_id, std::optional<std::uint32_t>{0x43444546u});
  EXPECT_EQ(t.interface_id, std::optional<std::uint32_t>{0x47484950u});

  ASSERT_EQ(objects[5], bytes_of(&cy, 72));
  EXPECT_EQ(le(objects[5], 32, 2), 0x5152u);
  EXPECT_EQ(le(objects[5], 40, 8), 0x5354555657585960u);
  EXPECT_EQ(le(objects[5], 48, 2), 0x6162u);
  EXPECT_EQ(le(objects[5], 50, 2), 0x6364u);
  EXPECT_EQ(le(objects[5], 52, 4), 0x65666768u);
  EXPECT_EQ(le(objects[5], 56, 4), 0x69707172u);
  EXPECT_EQ(le(objects[5], 60, 4), 0xFFFFFFFFu);
  EXPECT_EQ(le(objects[5], 64, 2), 0x7374u);
  const auto y = decoded<blfx::ten_base_t1s_cycle_statistic>(objects[5]);
  EXPECT_EQ(y.cycle_counter, std::optional<std::uint64_t>{0x5354555657585960u});
  EXPECT_EQ(y.observed_empty_cycles, std::optional<std::uint16_t>{0x6162});
  EXPECT_EQ(y.observed_cycles, std::optional<std::uint16_t>{0x6364});
  EXPECT_EQ(y.curr_shortest_cycle_time, std::optional<std::uint32_t>{0x65666768u});
  EXPECT_EQ(y.curr_longest_cycle_time, std::optional<std::uint32_t>{0x69707172u});
  EXPECT_EQ(y.flags, std::optional<std::uint32_t>{0xFFFFFFFFu});
  EXPECT_EQ(y.hardware_channel, std::optional<std::uint16_t>{0x7374});
}

// The CAN FD 64 objects are written as the caller's bytes, whatever form
// they hold: the full structure, or a compact object of 88 bytes passed in
// a buffer of exactly that size (format-notes §13).
TEST(CabiWrite, CanFd64AsGiven) {
  scratch_dir dir;
  write_file f(dir);
  VBLCANFDMessage64 full;
  std::memset(&full, 0x5C, sizeof full);
  full.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
  full.mHeader.mBase.mHeaderSize = 32;
  full.mHeader.mBase.mHeaderVersion = 1;
  full.mHeader.mBase.mObjectSize = sizeof full;
  full.mHeader.mBase.mObjectType = BL_OBJ_TYPE_CAN_FD_MESSAGE_64;
  full.mValidDataBytes = 8;
  full.mExtDataOffset = 136;
  EXPECT_EQ(f.write(full), 1);
  auto compact = std::make_unique<unsigned char[]>(88);
  std::memcpy(compact.get(), &full, 80);
  const std::uint32_t size88 = 88;
  std::memcpy(compact.get() + 8, &size88, 4);
  compact[offsetof(VBLCANFDMessage64, mExtDataOffset)] = 80;  // a byte
  std::memset(compact.get() + 80, 0x7E, 8);  // the extension block at 80
  EXPECT_EQ(f.write_raw(compact.get()), 1);
  VBLCANFDErrorFrame64 err;
  std::memset(&err, 0x6D, sizeof err);
  err.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
  err.mHeader.mBase.mHeaderSize = 32;
  err.mHeader.mBase.mHeaderVersion = 1;
  err.mHeader.mBase.mObjectSize = sizeof err;
  err.mHeader.mBase.mObjectType = BL_OBJ_TYPE_CAN_FD_ERROR_64;
  // Flags 0x6D6D6D6D take bit 0 (10 us): a timestamp whose offset stays
  // below 2^63 ns is written.
  err.mHeader.mObjectTimeStamp = 0x0000006D6D6D6D6Dull;
  EXPECT_EQ(f.write(err), 1);
  const auto objects = f.close();
  ASSERT_EQ(objects.size(), 3u);
  EXPECT_EQ(objects[0], bytes_of(&full, sizeof full));
  EXPECT_EQ(objects[1], bytes_of(compact.get(), 88));
  EXPECT_EQ(objects[2], bytes_of(&err, sizeof err));
}

// ---------------------------------------------------------------------------
// Type 118's text (format-notes §14, §18): the caller's wchar_t units, 4
// bytes on Linux and 2 on Windows, written at the disk width 2; each length
// counts the units written.

namespace {

// A test structure with the image's members and the given texts (wchar_t
// units; lengths their unit counts).
VBLTestStructure test_structure(std::vector<wchar_t>& a, std::vector<wchar_t>& b, std::vector<wchar_t>& c) {
  const part_bytes parts = blfx_variable_checks::default_parts<img::test_structure_image>();
  std::vector<std::vector<wchar_t>> wide;
  auto s = structure_of<VBLTestStructure, img::test_structure_image>(
      118,
      {BLFX_PTR(VBLTestStructure, mExecutingObjectName), BLFX_PTR(VBLTestStructure, mName),
       BLFX_PTR(VBLTestStructure, mText)},
      parts, wide);
  s.mExecutingObjectName = a.data();
  s.mExecutingObjectNameLength = static_cast<uint32_t>(a.size());
  s.mName = b.data();
  s.mNameLength = static_cast<uint32_t>(b.size());
  s.mText = c.data();
  s.mTextLength = static_cast<uint32_t>(c.size());
  return s;
}

std::vector<std::byte> le16(std::initializer_list<unsigned> units) {
  std::vector<std::byte> v;
  for (const unsigned u : units) {
    v.push_back(static_cast<std::byte>(u & 0xFF));
    v.push_back(static_cast<std::byte>((u >> 8) & 0xFF));
  }
  return v;
}

}  // namespace

// "AB", U+1F600 and an empty text: on disk 2, 2 and 0 units of 2 bytes
// (the non-BMP character one wchar_t on Linux, a surrogate pair on
// Windows), so the object is 60 + 8 bytes.
TEST(CabiWrite, TestStructureWcharToWidth2) {
  scratch_dir dir;
  write_file f(dir);
  std::vector<wchar_t> a{L'A', L'B'};
  std::vector<wchar_t> b;
  if constexpr (sizeof(wchar_t) == 4) {
    b = {static_cast<wchar_t>(0x1F600)};
  } else {
    b = {static_cast<wchar_t>(0xD83D), static_cast<wchar_t>(0xDE00)};
  }
  std::vector<wchar_t> c;
  auto s = test_structure(a, b, c);
  EXPECT_EQ(f.write(s), 1);
  const auto objects = f.close();
  ASSERT_EQ(objects.size(), 1u);
  const part_bytes want_parts{le16({0x41, 0x42}), le16({0xD83D, 0xDE00}), {}};
  EXPECT_EQ(objects[0], blfx_variable_checks::var_image<img::test_structure_image>(want_parts));
  EXPECT_EQ(blfx::test::le(objects[0], 52, 4), 2u);  // U+1F600: two units on disk
}

// Text the writer cannot convert is refused when the widths differ
// (Linux: 4-byte wchar_t, disk width 2); at equal widths (Windows) the
// units are copied as they are, invalid ones included.
TEST(CabiWrite, TestStructureInvalidUnits) {
  scratch_dir dir;
  write_file f(dir);
  std::vector<wchar_t> empty;
  if constexpr (sizeof(wchar_t) == 4) {
    std::vector<wchar_t> above{static_cast<wchar_t>(0x110000)};
    auto s = test_structure(empty, empty, above);
    EXPECT_EQ(f.write(s), 0);
    std::vector<wchar_t> lone{static_cast<wchar_t>(0xD800), L'A'};
    auto t = test_structure(empty, empty, lone);
    EXPECT_EQ(f.write(t), 0);
    f.write_sentinel();
    const auto objects = f.close();
    ASSERT_EQ(objects.size(), 1u);
    EXPECT_EQ(objects[0], sentinel_bytes());
  } else {
    std::vector<wchar_t> lone{static_cast<wchar_t>(0xD800), L'A'};
    auto s = test_structure(empty, empty, lone);
    EXPECT_EQ(f.write(s), 1);
    const auto objects = f.close();
    ASSERT_EQ(objects.size(), 1u);
    const part_bytes want_parts{{}, {}, le16({0xD800, 0x41})};
    EXPECT_EQ(objects[0], blfx_variable_checks::var_image<img::test_structure_image>(want_parts));
  }
}

// A text length whose object could not fit is refused before the text is
// read: 0x2000001 units are at least 60 + 2 x 0x2000001 bytes on disk,
// past the 64 MiB the reader takes, and 0x80000001 units at least
// 2^32 + 62, past 2^32 - 1 (formed in 64 bits: in 32 bits it wraps to 62).
// Each points at 3 heap units. Where the widths differ (Linux) the lower
// bound is checked before the text is scanned for conversion, so the ASan
// legs report any read past the 3 units; where they are equal (Windows)
// the copied size, 2 bytes a unit, is past the same limits.
TEST(CabiWrite, TestStructureHugeTextLengthRefused) {
  scratch_dir dir;
  write_file f(dir);
  auto three = std::make_unique<wchar_t[]>(3);
  three[0] = L'a';
  three[1] = L'b';
  three[2] = L'c';
  std::vector<wchar_t> empty;
  for (const std::uint32_t length : {0x2000001u, 0x80000001u}) {
    SCOPED_TRACE(length);
    auto s = test_structure(empty, empty, empty);
    s.mText = three.get();
    s.mTextLength = length;
    EXPECT_EQ(f.write(s), 0);
  }
  f.write_sentinel();
  const auto objects = f.close();
  ASSERT_EQ(objects.size(), 1u);
  EXPECT_EQ(objects[0], sentinel_bytes());
}

// A text whose pointer is null is refused unless its length is 0, as for
// every other part (format-notes §18): nothing is read through it and
// nothing written. A null text of length 0 is an empty text.
TEST(CabiWrite, TestStructureNullTextNonZeroLength) {
  scratch_dir dir;
  write_file f(dir);
  std::vector<wchar_t> a{L'A'};
  std::vector<wchar_t> empty;
  auto s = test_structure(a, empty, empty);
  s.mText = nullptr;
  s.mTextLength = 3;
  EXPECT_EQ(f.write(s), 0);
  auto t = test_structure(a, empty, empty);
  t.mName = nullptr;
  t.mNameLength = 1;
  EXPECT_EQ(f.write(t), 0);
  auto v = test_structure(empty, empty, empty);
  v.mExecutingObjectName = nullptr;
  v.mExecutingObjectNameLength = 2;
  EXPECT_EQ(f.write(v), 0);
  f.write_sentinel();
  auto u = test_structure(a, empty, empty);
  u.mName = nullptr;
  u.mNameLength = 0;
  u.mText = nullptr;
  u.mTextLength = 0;
  EXPECT_EQ(f.write(u), 1);
  const auto objects = f.close();
  ASSERT_EQ(objects.size(), 2u);
  EXPECT_EQ(objects[0], sentinel_bytes());
  const part_bytes want_parts{le16({0x41}), {}, {}};
  EXPECT_EQ(objects[1], blfx_variable_checks::var_image<img::test_structure_image>(want_parts));
}

// ---------------------------------------------------------------------------
// No byte past the object's size is read: a last object shorter than 32
// bytes adds nothing to the header's last object time, not even the
// start's nanoseconds, and gives 0 at 0x5C (format-notes §3, §18). Start 2021-03-09 13:14:15.678, a 1.5-ms object, then a 16-byte (or
// 24-byte) last object passed as the start of a 64-byte buffer whose bytes
// past it hold flags 2 at +16 and the timestamp 999999999 at +24 (the
// 24-byte object holds the flags itself): the time stays 13:14:15.678. The
// 16-byte object is also written from a heap buffer of exactly 16 bytes
// (ASan legs: any read past it is reported).

namespace {

std::array<std::uint16_t, 8> last_object_time_of(const std::filesystem::path& p) {
  const auto bytes = blfx::test::file_bytes(p);
  std::array<std::uint16_t, 8> t{};
  for (std::size_t i = 0; i < 8; ++i) {
    t[i] = static_cast<std::uint16_t>(blfx::test::le(bytes, 0x38 + 2 * i, 2));
  }
  return t;
}

std::array<std::uint16_t, 8> write_short_last(std::uint32_t size, bool exact_buffer) {
  scratch_dir dir;
  write_file f(dir);
  SYSTEMTIME start{};
  start.wYear = 2021;
  start.wMonth = 3;
  start.wDayOfWeek = 2;
  start.wDay = 9;
  start.wHour = 13;
  start.wMinute = 14;
  start.wSecond = 15;
  start.wMilliseconds = 678;
  EXPECT_EQ(BLSetMeasurementStartTime(f.handle(), &start), 1);
  auto first = can_message(1500000);
  EXPECT_EQ(f.write(first), 1);
  const std::size_t buffer_size = exact_buffer ? size : 64;
  auto buffer = std::make_unique<unsigned char[]>(buffer_size);
  std::memset(buffer.get(), 0, buffer_size);
  const std::uint32_t base[4] = {BL_OBJ_SIGNATURE, 32u | (1u << 16), size, 200u};
  std::memcpy(buffer.get(), base, sizeof base);
  if (!exact_buffer) {
    const std::uint32_t flags = BL_OBJ_FLAG_TIME_ONE_NANS;
    const std::uint64_t ts = 999999999u;
    std::memcpy(buffer.get() + 16, &flags, sizeof flags);
    std::memcpy(buffer.get() + 24, &ts, sizeof ts);
  }
  EXPECT_EQ(f.write_raw(buffer.get()), 1);
  const auto objects = f.close();
  EXPECT_EQ(objects.size(), 2u);
  if (objects.size() == 2) {
    EXPECT_EQ(objects[1], bytes_of(buffer.get(), size));
  }
  return last_object_time_of(f.path());
}

}  // namespace

TEST(CabiWrite, ShortLastObjectReadsNothingPast) {
  const std::array<std::uint16_t, 8> want{2021, 3, 2, 9, 13, 14, 15, 678};
  EXPECT_EQ(write_short_last(16, false), want);
  EXPECT_EQ(write_short_last(24, false), want);
  EXPECT_EQ(write_short_last(16, true), want);
}

// ---------------------------------------------------------------------------
// Handles and pointers.

TEST(CabiWrite, NullObjectAndWrongHandles) {
  scratch_dir dir;
  write_file f(dir);
  EXPECT_EQ(BLWriteObject(f.handle(), nullptr), 0);
  auto m = can_message(1);
  EXPECT_EQ(BLWriteObject(BLINVALID_HANDLE_VALUE, &m.mHeader.mBase), 0);
  EXPECT_EQ(BLWriteObject(nullptr, &m.mHeader.mBase), 0);
  f.write_sentinel();
  f.close();
  BLHANDLE r = BLCreateFile(narrow(f.path()).c_str(), read_mode);
  ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLWriteObject(r, &m.mHeader.mBase), 0);
  EXPECT_EQ(BLCloseHandle(r), 1);
  BLHANDLE closed = r;
  EXPECT_EQ(BLWriteObject(closed, &m.mHeader.mBase), 0);
}

// One handle, a type-65 object with 40 bytes of text, then a smaller
// type-96 object: the second is written at its own size (the disk form is
// built straight into the writer's span of its own size, the current
// container or the fallback buffer that kept the first object's longer
// bytes) and exactly as a fresh handle writes it (docs/format-notes.md §18).
TEST(CabiWrite, SmallerObjectAfterALargerOneWrittenAsAlone) {
  char text[40];
  std::memset(text, 'T', sizeof text);
  VBLAppText first;
  std::memset(&first, 0, sizeof first);
  first.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
  first.mHeader.mBase.mHeaderSize = 32;
  first.mHeader.mBase.mHeaderVersion = 1;
  first.mHeader.mBase.mObjectSize = sizeof first;
  first.mHeader.mBase.mObjectType = BL_OBJ_TYPE_APP_TEXT;
  first.mHeader.mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS;
  first.mText = text;
  first.mTextLength = sizeof text;

  char group[1] = {'g'};
  char marker[2] = {'m', 'k'};
  char description[1] = {'d'};
  VBLGlobalMarker second;
  std::memset(&second, 0, sizeof second);
  second.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
  second.mHeader.mBase.mHeaderSize = 32;
  second.mHeader.mBase.mHeaderVersion = 1;
  second.mHeader.mBase.mObjectSize = sizeof second;
  second.mHeader.mBase.mObjectType = BL_OBJ_TYPE_GLOBAL_MARKER;
  second.mHeader.mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS;
  second.mHeader.mObjectTimeStamp = 5;
  second.mForegroundColor = 0x01020304u;
  second.mGroupName = group;
  second.mGroupNameLength = 1;
  second.mMarkerName = marker;
  second.mMarkerNameLength = 2;
  second.mDescription = description;
  second.mDescriptionLength = 1;

  scratch_dir dir;
  std::vector<std::vector<std::byte>> alone;
  {
    write_file f(dir, "alone.blf");
    EXPECT_EQ(f.write(second), 1);
    alone = f.close();
  }
  ASSERT_EQ(alone.size(), 1u);
  EXPECT_EQ(alone[0].size(), 72u + 4u);  // type 96's fixed part and its parts

  write_file f(dir, "after.blf");
  EXPECT_EQ(f.write(first), 1);
  EXPECT_EQ(f.write(second), 1);
  const auto objects = f.close();
  ASSERT_EQ(objects.size(), 2u);
  EXPECT_EQ(objects[0].size(), 48u + sizeof text);
  EXPECT_EQ(objects[1], alone[0]);
}

// ---------------------------------------------------------------------------
// BLSetMeasurementStartTime2 (BINLOG manual §2.20; docs/format-notes.md §2,
// §3, §18). Expected bytes worked by hand from format-notes §2 and §3.

namespace {

SYSTEMTIME start_2021() {
  SYSTEMTIME t{};
  t.wYear = 2021;
  t.wMonth = 3;
  t.wDayOfWeek = 2;
  t.wDay = 9;
  t.wHour = 13;
  t.wMinute = 14;
  t.wSecond = 15;
  t.wMilliseconds = 678;
  return t;
}

// The closed file's header bytes that start time 2 writes.
struct start_time_2_header {
  std::uint64_t b24_27 = 0, ns58 = 0, ns5c = 0;
  std::array<std::uint16_t, 8> start{}, last{};
};

start_time_2_header header_of(const std::filesystem::path& p) {
  const auto bytes = blfx::test::file_bytes(p);
  start_time_2_header h;
  h.b24_27 = blfx::test::le(bytes, 0x24, 4);
  h.ns58 = blfx::test::le(bytes, 0x58, 4);
  h.ns5c = blfx::test::le(bytes, 0x5C, 4);
  for (std::size_t i = 0; i < 8; ++i) {
    h.start[i] = static_cast<std::uint16_t>(blfx::test::le(bytes, 0x28 + 2 * i, 2));
    h.last[i] = static_cast<std::uint16_t>(blfx::test::le(bytes, 0x38 + 2 * i, 2));
  }
  return h;
}

// A file with BLSetMeasurementStartTime2(start, ns, valid, offset, dst) and
// a CAN message at 1 ms.
start_time_2_header write_start_time_2(SYSTEMTIME start, std::uint32_t ns, std::uint8_t valid, std::int16_t offset,
                                       std::uint8_t dst, bool with_object = true) {
  scratch_dir dir;
  write_file f(dir);
  EXPECT_EQ(BLSetMeasurementStartTime2(f.handle(), &start, ns, valid, offset, dst), 1);
  if (with_object) {
    auto m = can_message(1000000);
    EXPECT_EQ(f.write(m), 1);
  }
  f.close();
  return header_of(f.path());
}

}  // namespace

// The observed case: 0x24..0x27 00 03 78 00, 0x58 123456789, 0x38 .802 (the
// nanoseconds added: .678 + 123.456789 ms + 1 ms), 0x5C 456789.
TEST(CabiWrite, StartTime2ObservedCase) {
  const auto h = write_start_time_2(start_2021(), 123456789, 1, 120, 1);
  EXPECT_EQ(h.b24_27, 0x00780300u);
  EXPECT_EQ(h.ns58, 123456789u);
  EXPECT_EQ(h.ns5c, 456789u);
  EXPECT_EQ(h.start, (std::array<std::uint16_t, 8>{2021, 3, 2, 9, 13, 14, 15, 678}));
  EXPECT_EQ(h.last, (std::array<std::uint16_t, 8>{2021, 3, 2, 9, 13, 14, 15, 802}));
}

// Any non-zero flag byte counts as 1, for both flags; with the time zone
// not valid, neither daylight saving nor the offset is written.
TEST(CabiWrite, StartTime2FlagBytes) {
  for (const std::uint8_t valid : {std::uint8_t{1}, std::uint8_t{2}, std::uint8_t{0x80}, std::uint8_t{0xFF}}) {
    SCOPED_TRACE(static_cast<unsigned>(valid));
    EXPECT_EQ(write_start_time_2(start_2021(), 0, valid, 120, 0).b24_27, 0x00780100u);
    EXPECT_EQ(write_start_time_2(start_2021(), 0, valid, 120, 1).b24_27, 0x00780300u);
  }
  for (const std::uint8_t dst : {std::uint8_t{2}, std::uint8_t{0xFF}}) {
    SCOPED_TRACE(static_cast<unsigned>(dst));
    EXPECT_EQ(write_start_time_2(start_2021(), 0, 1, 120, dst).b24_27, 0x00780300u);
  }
  EXPECT_EQ(write_start_time_2(start_2021(), 0, 0, 120, 1).b24_27, 0u);
  EXPECT_EQ(write_start_time_2(start_2021(), 0, 0, -60, 0xFF).b24_27, 0u);
}

// The offset is stored as given, unclamped, and read back at statistics +70.
TEST(CabiWrite, StartTime2OffsetExtremes) {
  for (const std::int16_t offset : {std::int16_t{-32768}, std::int16_t{-1441}, std::int16_t{-1440}, std::int16_t{1440},
                                    std::int16_t{1441}, std::int16_t{32767}}) {
    SCOPED_TRACE(offset);
    scratch_dir dir;
    write_file f(dir);
    SYSTEMTIME t = start_2021();
    ASSERT_EQ(BLSetMeasurementStartTime2(f.handle(), &t, 0, 1, offset, 0), 1);
    f.close();
    EXPECT_EQ(header_of(f.path()).b24_27,
              (static_cast<std::uint64_t>(static_cast<std::uint16_t>(offset)) << 16) | 0x0100u);
    BLHANDLE r = BLCreateFile(narrow(f.path()).c_str(), read_mode);
    ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
    VBLFileStatisticsEx x;
    std::memset(&x, 0xCC, sizeof x);
    x.mStatisticsSize = sizeof x;
    EXPECT_EQ(BLGetFileStatisticsEx(r, &x), 1);
    EXPECT_EQ(x.mTimezoneInfoValid, 1);
    EXPECT_EQ(x.mIsDST, 0);
    EXPECT_EQ(x.mUTCOffset, offset);
    EXPECT_EQ(BLCloseHandle(r), 1);
  }
}

// The nanoseconds are written as given beyond 999999 and move 0x38.
TEST(CabiWrite, StartTime2NanosecondExtremes) {
  const auto a = write_start_time_2(start_2021(), 0x7FFFFFFFu, 1, 120, 0);
  EXPECT_EQ(a.ns58, 0x7FFFFFFFu);
  EXPECT_EQ(a.ns5c, 483647u);
  EXPECT_EQ(a.last, (std::array<std::uint16_t, 8>{2021, 3, 2, 9, 13, 14, 17, 826}));
  const auto b = write_start_time_2(start_2021(), 0xFFFFFFFFu, 1, 120, 0);
  EXPECT_EQ(b.ns58, 0xFFFFFFFFu);
  EXPECT_EQ(b.ns5c, 967295u);
  EXPECT_EQ(b.last, (std::array<std::uint16_t, 8>{2021, 3, 2, 9, 13, 14, 19, 973}));
}

// A null start returns 0 and stores nothing; a read handle returns 0 and
// leaves its file as it was; an invalid start (month 13, year 1600) is
// accepted and stored as given, with 0x38 and 0x5C zero.
TEST(CabiWrite, StartTime2RefusedAndInvalid) {
  scratch_dir dir;
  {
    write_file f(dir, "null.blf");
    EXPECT_EQ(BLSetMeasurementStartTime2(f.handle(), nullptr, 123456789, 1, 120, 1), 0);
    auto m = can_message(1000000);
    EXPECT_EQ(f.write(m), 1);
    f.close();
    const auto h = header_of(f.path());
    EXPECT_EQ(h.b24_27, 0u);
    EXPECT_EQ(h.ns58, 0u);
    EXPECT_EQ(h.ns5c, 0u);
    EXPECT_EQ(h.start, (std::array<std::uint16_t, 8>{}));
    EXPECT_EQ(h.last, (std::array<std::uint16_t, 8>{}));
    const auto before = blfx::test::file_bytes(f.path());
    BLHANDLE r = BLCreateFile(narrow(f.path()).c_str(), read_mode);
    ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
    SYSTEMTIME t = start_2021();
    EXPECT_EQ(BLSetMeasurementStartTime2(r, &t, 123456789, 1, 120, 1), 0);
    EXPECT_EQ(BLCloseHandle(r), 1);
    EXPECT_EQ(blfx::test::file_bytes(f.path()), before);
  }
  SYSTEMTIME month_13 = start_2021();
  month_13.wMonth = 13;
  SYSTEMTIME year_1600 = start_2021();
  year_1600.wYear = 1600;
  for (const SYSTEMTIME& bad : {month_13, year_1600}) {
    SCOPED_TRACE(bad.wYear);
    const auto h = write_start_time_2(bad, 123456789, 1, 120, 1);
    EXPECT_EQ(h.start, (std::array<std::uint16_t, 8>{bad.wYear, bad.wMonth, 2, 9, 13, 14, 15, 678}));
    EXPECT_EQ(h.b24_27, 0x00780300u);
    EXPECT_EQ(h.ns58, 123456789u);
    EXPECT_EQ(h.last, (std::array<std::uint16_t, 8>{}));
    EXPECT_EQ(h.ns5c, 0u);
  }
}

// The later call wins whole: BLSetMeasurementStartTime after it clears the
// nanoseconds and the time zone, it after BLSetMeasurementStartTime sets
// them, a call after objects applies at close, and a second call replaces
// the first.
TEST(CabiWrite, StartTime2LaterCallWins) {
  scratch_dir dir;
  SYSTEMTIME t2 = start_2021();
  SYSTEMTIME old{};
  old.wYear = 2021;
  old.wMonth = 3;
  old.wDayOfWeek = 2;
  old.wDay = 9;
  old.wHour = 9;
  old.wMinute = 8;
  old.wSecond = 15;
  old.wMilliseconds = 7;
  {
    write_file f(dir, "new_then_old.blf");
    ASSERT_EQ(BLSetMeasurementStartTime2(f.handle(), &t2, 123456789, 1, 120, 1), 1);
    ASSERT_EQ(BLSetMeasurementStartTime(f.handle(), &old), 1);
    auto m = can_message(1000000);
    EXPECT_EQ(f.write(m), 1);
    f.close();
    const auto h = header_of(f.path());
    EXPECT_EQ(h.b24_27, 0u);
    EXPECT_EQ(h.ns58, 0u);
    EXPECT_EQ(h.ns5c, 0u);
    EXPECT_EQ(h.last, (std::array<std::uint16_t, 8>{2021, 3, 2, 9, 9, 8, 15, 8}));
  }
  {
    write_file f(dir, "old_then_new.blf");
    ASSERT_EQ(BLSetMeasurementStartTime(f.handle(), &old), 1);
    ASSERT_EQ(BLSetMeasurementStartTime2(f.handle(), &t2, 123456789, 1, 120, 1), 1);
    auto m = can_message(1000000);
    EXPECT_EQ(f.write(m), 1);
    f.close();
    const auto h = header_of(f.path());
    EXPECT_EQ(h.b24_27, 0x00780300u);
    EXPECT_EQ(h.ns5c, 456789u);
    EXPECT_EQ(h.last, (std::array<std::uint16_t, 8>{2021, 3, 2, 9, 13, 14, 15, 802}));
  }
  {
    write_file f(dir, "after_objects.blf");
    auto m1 = can_message(1000000);
    EXPECT_EQ(f.write(m1), 1);
    ASSERT_EQ(BLSetMeasurementStartTime2(f.handle(), &t2, 123456789, 1, 120, 1), 1);
    auto m2 = can_message(2000000);
    EXPECT_EQ(f.write(m2), 1);
    f.close();
    const auto h = header_of(f.path());
    EXPECT_EQ(h.b24_27, 0x00780300u);
    EXPECT_EQ(h.ns58, 123456789u);
    EXPECT_EQ(h.ns5c, 456789u);
    EXPECT_EQ(h.last, (std::array<std::uint16_t, 8>{2021, 3, 2, 9, 13, 14, 15, 803}));
  }
  {
    write_file f(dir, "twice.blf");
    SYSTEMTIME second = old;
    ASSERT_EQ(BLSetMeasurementStartTime2(f.handle(), &t2, 111, 1, 60, 0), 1);
    ASSERT_EQ(BLSetMeasurementStartTime2(f.handle(), &second, 222, 1, -60, 1), 1);
    f.close();
    const auto h = header_of(f.path());
    EXPECT_EQ(h.b24_27, 0xFFC40300u);
    EXPECT_EQ(h.ns58, 222u);
    EXPECT_EQ(h.start, (std::array<std::uint16_t, 8>{2021, 3, 2, 9, 9, 8, 15, 7}));
  }
}

// No object written: 0x38 is the start alone (the nanoseconds not added),
// 0x5C 0, 0x58 as given (format-notes §3).
TEST(CabiWrite, StartTime2NoObject) {
  const auto h = write_start_time_2(start_2021(), 123456789, 1, 120, 1, false);
  EXPECT_EQ(h.last, (std::array<std::uint16_t, 8>{2021, 3, 2, 9, 13, 14, 15, 678}));
  EXPECT_EQ(h.ns58, 123456789u);
  EXPECT_EQ(h.ns5c, 0u);
}

// BLCloseHandle writes the closing tail (docs/format-notes.md §8, §15, §18):
// 1500 CAN messages through BLWriteObject give the same data stream and the
// same tail payload (one index entry, ordinal 1000, in the first container)
// as blfx's writer gives for the same objects, and the reader takes the
// tail claim.
TEST(CabiWrite, CloseHandleWritesTail) {
  scratch_dir dir;
  const auto path = dir / "c.blf";
  BLHANDLE h = BLCreateFile(narrow(path).c_str(), write_mode);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  auto cpp = blfx::test::make_sink_writer();
  for (std::uint64_t i = 0; i < 1500; ++i) {
    VBLCANMessage2 m = can_message(1000 * (i + 1));
    ASSERT_EQ(BLWriteObject(h, &m.mHeader.mBase), 1);
    ASSERT_TRUE(blfx::test::write_bytes(*cpp, bytes_of(&m, sizeof m)).has_value());
  }
  ASSERT_EQ(BLCloseHandle(h), 1);
  ASSERT_TRUE(cpp->close().has_value());
  const auto c_file = blfx::test::file_bytes(path);
  const auto& cpp_file = cpp.bytes();
  const auto c_data = blfx::test::walk_file(blfx::test::data_region(c_file));
  const auto cpp_data = blfx::test::walk_file(blfx::test::data_region(cpp_file));
  ASSERT_TRUE(c_data.clean) << c_data.problem;
  ASSERT_TRUE(cpp_data.clean) << cpp_data.problem;
  EXPECT_EQ(c_data.stream, cpp_data.stream);
  const auto tail_payload = [](const std::vector<std::byte>& f) {
    std::vector<std::byte> padded(144);
    const auto parts = blfx::test::closed_parts(f);
    padded.insert(padded.end(), parts.tail.begin(), parts.tail.end());
    return blfx::test::walk_file(padded);
  };
  const auto c_tail = tail_payload(c_file);
  const auto cpp_tail = tail_payload(cpp_file);
  ASSERT_TRUE(c_tail.clean) << c_tail.problem;
  ASSERT_EQ(c_tail.containers.size(), 1u);
  EXPECT_EQ(c_tail.stream, cpp_tail.stream);
  EXPECT_EQ(c_tail.stream.size(), 80u + 60u);  // one entry
  EXPECT_EQ(blfx::test::read_le(c_file, 0x20, 4), 1500u);
  auto r = blfx::reader::open(path);
  ASSERT_TRUE(r.has_value());
  EXPECT_EQ(r.value().info().tail, blfx::tail_status::valid);
  EXPECT_TRUE(r.value().tail().index_decoded());
}

// BLWriteMetadata (BINLOG manual §2.29; docs/format-notes.md §12.1, §18):
// a null data pointer, a length of 0 or of 2^24, a read handle, a closed or
// an invalid handle return 0 and write nothing; types 0x00, 0x04, 0x7F,
// 0x81 and 0xFF are accepted, before and after objects, each document in
// chunks of type-65 objects of source 2 with the type in +36's top byte,
// listed in the closing tail.
TEST(CabiWrite, MetadataCalls) {
  scratch_dir dir;
  write_file f(dir);
  const std::string text(3000, 'm');
  EXPECT_EQ(BLWriteMetadata(f.handle(), nullptr, 10, 1), 0);
  EXPECT_EQ(BLWriteMetadata(f.handle(), text.data(), 0, 1), 0);
  EXPECT_EQ(BLWriteMetadata(f.handle(), text.data(), 1u << 24, 1), 0);
  EXPECT_EQ(BLWriteMetadata(BLINVALID_HANDLE_VALUE, text.data(), 10, 1), 0);
  EXPECT_EQ(BLWriteMetadata(nullptr, text.data(), 10, 1), 0);
  const std::uint8_t types[] = {0x00, 0x04, 0x7F, 0x81, 0xFF};
  EXPECT_EQ(BLWriteMetadata(f.handle(), text.data(), 3000, types[0]), 1);  // before any object
  f.write_sentinel();
  for (std::size_t i = 1; i < std::size(types); ++i) {
    EXPECT_EQ(BLWriteMetadata(f.handle(), text.data(), static_cast<uint32_t>(10 * i), types[i]), 1) << i;
  }
  const auto objects = f.close();
  // 3000 bytes: two chunks; then the sentinel; then one chunk each.
  ASSERT_EQ(objects.size(), 7u);
  EXPECT_EQ(objects[2], sentinel_bytes());
  const std::size_t first_of[] = {0, 3, 4, 5, 6};
  for (std::size_t i = 0; i < std::size(types); ++i) {
    SCOPED_TRACE(i);
    const auto& o = objects[first_of[i]];
    ASSERT_GE(o.size(), 48u);
    EXPECT_EQ(blfx::test::read_le(o, 12, 4), 65u);
    EXPECT_EQ(blfx::test::read_le(o, 32, 4), 2u);
    const std::uint64_t length = i == 0 ? 3000 : 10 * i;
    EXPECT_EQ(blfx::test::read_le(o, 36, 4), length | (std::uint64_t{types[i]} << 24));
  }
  const auto file = blfx::test::file_bytes(f.path());
  EXPECT_EQ(blfx::test::read_le(file, 0x20, 4), 7u);
  const auto parts = blfx::test::closed_parts(file);
  std::vector<std::byte> padded(144);
  padded.insert(padded.end(), parts.tail.begin(), parts.tail.end());
  const auto tail = blfx::test::walk_file(padded);
  ASSERT_TRUE(tail.clean) << tail.problem;
  // The 56-byte index object, then the version-1 object listing 5 documents.
  ASSERT_EQ(tail.stream.size(), 56u + 60u + 5u * 16u);
  EXPECT_EQ(blfx::test::read_le(tail.stream, 56 + 32 + 20, 4), 5u);

  BLHANDLE r = BLCreateFile(narrow(f.path()).c_str(), read_mode);
  ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLWriteMetadata(r, text.data(), 10, 1), 0);
  EXPECT_EQ(BLCloseHandle(r), 1);
  EXPECT_EQ(BLWriteMetadata(r, text.data(), 10, 1), 0);
  EXPECT_EQ(BLWriteMetadata(f.handle(), text.data(), 10, 1), 0);  // closed
  EXPECT_EQ(blfx::test::file_bytes(f.path()), file);
}

// ---------------------------------------------------------------------------
// The writer's setters after the first object (docs/format-notes.md §2, §8,
// §15, §18): each is accepted (1) and its value reaches the closed file.

namespace {

// The compression method (+16) of each data container (type 10) of the
// closed file `f`, walked by hand at the top level up to its closing tail
// (0x48, when set); a container is followed by object size mod 4 pad
// bytes (docs/format-notes.md §4, §15).
std::vector<std::uint64_t> data_container_methods(const std::vector<std::byte>& f) {
  std::vector<std::uint64_t> methods;
  std::size_t pos = 144;
  const std::uint64_t tail = blfx::test::le(f, 0x48, 8);
  const std::size_t end = tail != 0 && tail <= f.size() ? static_cast<std::size_t>(tail) : f.size();
  while (pos + 32 <= end) {
    const auto osz = static_cast<std::size_t>(blfx::test::le(f, pos + 8, 4));
    if (osz < 32) {
      break;
    }
    if (blfx::test::le(f, pos + 12, 4) == 10) {
      methods.push_back(blfx::test::le(f, pos + 16, 2));
    }
    pos += osz + osz % 4;
  }
  return methods;
}

}  // namespace

// The application values and both start-time calls after an object: 1, and
// at close the header holds them (application id 0x0C, major 0x0E, minor
// 0x0F, build 0x24; the start time at 0x28; with start time 2 its
// nanoseconds at 0x58, the time zone flags at 0x25, valid and daylight
// saving: 3, the UTC offset at 0x26), the object written as given.
TEST(CabiWrite, HeaderSettersAfterTheFirstWrite) {
  scratch_dir dir;
  SYSTEMTIME t{2021, 3, 2, 9, 13, 14, 15, 678};
  const std::uint64_t time[8] = {2021, 3, 2, 9, 13, 14, 15, 678};
  {
    write_file f(dir, "app.blf");
    f.write_sentinel();
    EXPECT_EQ(BLSetApplication(f.handle(), 5, 1, 2, 3), 1);
    EXPECT_EQ(BLSetMeasurementStartTime(f.handle(), &t), 1);
    const auto objects = f.close();
    ASSERT_EQ(objects.size(), 1u);
    EXPECT_EQ(objects[0], sentinel_bytes());
    const auto h = blfx::test::file_bytes(f.path());
    ASSERT_GE(h.size(), 144u);
    EXPECT_EQ(blfx::test::le(h, 0x0C, 1), 5u);
    EXPECT_EQ(blfx::test::le(h, 0x0E, 1), 1u);
    EXPECT_EQ(blfx::test::le(h, 0x0F, 1), 2u);
    EXPECT_EQ(blfx::test::le(h, 0x24, 1), 3u);
    EXPECT_EQ(blfx::test::le(h, 0x20, 4), 1u);
    for (std::size_t i = 0; i < 8; ++i) {
      EXPECT_EQ(blfx::test::le(h, 0x28 + 2 * i, 2), time[i]) << "start time field " << i;
    }
  }
  {
    write_file f(dir, "start2.blf");
    f.write_sentinel();
    EXPECT_EQ(BLSetMeasurementStartTime2(f.handle(), &t, 456789, 1, 120, 1), 1);
    const auto objects = f.close();
    ASSERT_EQ(objects.size(), 1u);
    const auto h = blfx::test::file_bytes(f.path());
    ASSERT_GE(h.size(), 144u);
    for (std::size_t i = 0; i < 8; ++i) {
      EXPECT_EQ(blfx::test::le(h, 0x28 + 2 * i, 2), time[i]) << "start time field " << i;
    }
    EXPECT_EQ(blfx::test::le(h, 0x58, 4), 456789u);
    EXPECT_EQ(blfx::test::le(h, 0x25, 1), 3u);
    EXPECT_EQ(blfx::test::le(h, 0x26, 2), 120u);
  }
}

// A level set after an object applies to every container written from then
// on, the one already holding that object included (docs/format-notes.md
// §8): level 0, an object, level 6, close: one zlib container (method 2).
// Level 0, an object, a flush closing the container (bit 0), level 6, an
// object, close: stored, then zlib. Level 6, an object, level 0, close:
// stored. The header's level byte (0x0D) is the last level set.
TEST(CabiWrite, LevelSetAfterTheFirstWrite) {
  struct row {
    const char* name;
    std::uint32_t first, then;
    bool flush_between;
    std::vector<std::uint64_t> methods;
  };
  const row rows[] = {{"0 then 6", 0, 6, false, {2}},
                      {"0, flush, then 6", 0, 6, true, {0, 2}},
                      {"6 then 0", 6, 0, false, {0}}};
  for (const row& c : rows) {
    SCOPED_TRACE(c.name);
    scratch_dir dir;
    write_file f(dir);
    ASSERT_EQ(BLSetWriteOptions(f.handle(), c.first, 0), 1);
    f.write_sentinel();
    if (c.flush_between) {
      ASSERT_EQ(BLFlushFileBuffers(f.handle(), 1), 1);
    }
    EXPECT_EQ(BLSetWriteOptions(f.handle(), c.then, 0), 1);
    if (c.flush_between) {
      f.write_sentinel();
    }
    const auto objects = f.close();
    EXPECT_EQ(objects.size(), c.flush_between ? 2u : 1u);
    const auto file = blfx::test::file_bytes(f.path());
    EXPECT_EQ(data_container_methods(file), c.methods);
    EXPECT_EQ(blfx::test::le(file, 0x0D, 1), c.then);
  }
}

// A comment attribute set after an object: 1, written at close
// (docs/format-notes.md §15, §18), and read back by name.
TEST(CabiWrite, AttributeSetAfterTheFirstWrite) {
  scratch_dir dir;
  write_file f(dir);
  f.write_sentinel();
  EXPECT_EQ(BLSetCommentAttributeString(f.handle(), L"late", L"v"), 1);
  const auto objects = f.close();
  ASSERT_EQ(objects.size(), 1u);
  EXPECT_EQ(objects[0], sentinel_bytes());
  BLHANDLE r = BLCreateFile(narrow(f.path()).c_str(), read_mode);
  ASSERT_NE(r, BLINVALID_HANDLE_VALUE);
  wchar_t value[4] = {L'?', L'?', L'?', L'?'};
  uint32_t size = sizeof value;
  ASSERT_EQ(BLGetCommentAttributeString(r, L"late", value, &size), 1);
  EXPECT_EQ(size, 2 * sizeof(wchar_t));
  EXPECT_EQ(std::wstring(value, 2), std::wstring(L"v", 2));  // the text and its terminator
  EXPECT_EQ(BLCloseHandle(r), 1);
}
