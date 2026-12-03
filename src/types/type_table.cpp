// The object type table (docs/format-notes.md §7, §9, §10, §11).
//
// Header: version 1 and 32 bytes, except the MOST objects that carry
// version 2 (40 bytes) and type 128 with version 3 (CAN_and_General §3.1.4
// to §3.1.6). Disk fixed size: a fixed-size object's whole size, which is
// its 64-bit structure with tail padding; for a variable-length object the
// offset where the variable parts start, which is the 32-bit structure, or
// that structure up to its first pointer member (format-notes §11). The
// structure sizes are those of the C interface (format-notes §17). Evidence
// classes: W, R, L, C (format-notes §1, §10).
#include "type_table.hpp"

#include <blfx/object_type.hpp>

#include <algorithm>
#include <array>

namespace blfx::detail {

namespace {

constexpr type_row fixed(std::uint32_t n, std::string_view name, std::uint32_t size, std::string_view ev) {
  return type_row{n, name, 1, 32, size, size, size, false, layout_kind::fixed, 0, ev};
}
// A fixed-size MOST object with the version-2 header.
constexpr type_row fixed2(std::uint32_t n, std::string_view name, std::uint32_t size, std::string_view ev) {
  return type_row{n, name, 2, 40, size, size, size, false, layout_kind::fixed, 0, ev};
}
constexpr type_row variable(std::uint32_t n, std::string_view name, std::uint16_t version, std::uint32_t start,
                            std::uint32_t mem64, std::uint32_t mem32, bool padded, std::uint8_t parts,
                            std::string_view ev) {
  return type_row{n,     name,   version, static_cast<std::uint16_t>(version == 2 ? 40 : 32),
                  start, mem64,  mem32,   padded,
                  layout_kind::variable, parts, ev};
}
constexpr type_row no_layout(std::uint32_t n, std::string_view name, std::uint32_t disk, std::uint32_t mem64,
                             std::uint32_t mem32, bool padded, std::uint8_t parts, std::string_view ev) {
  return type_row{n, name, 1, 32, disk, mem64, mem32, padded, layout_kind::no_layout, parts, ev};
}

constexpr bool P = true;   // padded
constexpr bool U = false;  // unpadded

// clang-format off
constexpr std::array rows{
  fixed(1, "VBLCANMessage", 48, "C"),
  fixed(2, "VBLCANErrorFrame", 40, "C"),
  fixed(3, "VBLCANOverloadFrame", 40, "C"),
  fixed(4, "VBLCANDriverStatistic", 64, "C, L"),
  fixed(5, "VBLAppTrigger", 56, "C"),
  variable(6, "VBLEnvironmentVariable", 1, 48, 56, 48, P, 2, "W, R"),
  variable(7, "VBLEnvironmentVariable", 1, 48, 56, 48, P, 2, "W, R"),
  variable(8, "VBLEnvironmentVariable", 1, 48, 56, 48, P, 2, "W, R"),
  variable(9, "VBLEnvironmentVariable", 1, 48, 56, 48, P, 2, "W, R"),
  type_row{10, "", 1, 16, 32, 0, 0, U, layout_kind::container, 0, "W, L"},
  fixed(11, "VBLLINMessage", 56, "C"),
  fixed(12, "VBLLINCRCError", 56, "C"),
  fixed(13, "VBLLINDLCInfo", 40, "C"),
  fixed(14, "VBLLINReceiveError", 48, "C"),
  fixed(15, "VBLLINSendError", 40, "C"),
  fixed(16, "VBLLINSlaveTimeout", 40, "C"),
  fixed(17, "VBLLINSchedulerModeChange", 40, "C"),
  fixed(18, "VBLLINSyncError", 48, "C"),
  fixed(19, "VBLLINBaudrateEvent", 40, "C"),
  fixed(20, "VBLLINSleepModeEvent", 40, "C"),
  fixed(21, "VBLLINWakeupEvent", 40, "C"),
  fixed(22, "VBLMOSTSpy", 72, "C"),
  fixed(23, "VBLMOSTCtrl", 72, "C"),
  fixed(24, "VBLMOSTLightLock", 40, "C"),
  fixed(25, "VBLMOSTStatistic", 48, "C"),
  no_layout(29, "VBLFLEXRAYData", 56, 56, 56, U, 0, "C"),
  no_layout(30, "VBLFLEXRAYSync", 56, 56, 56, U, 0, "C"),
  fixed(31, "VBLCANDriverError", 40, "C, L"),
  no_layout(32, "VBLMOSTPkt", 64, 72, 64, P, 1, "W, R"),
  variable(33, "VBLMOSTPkt2", 2, 72, 80, 72, P, 1, "W, R"),
  fixed2(34, "VBLMOSTHWMode", 48, "C"),
  fixed2(35, "VBLMOSTReg", 72, "C"),
  fixed2(36, "VBLMOSTGenReg", 64, "C"),
  fixed2(37, "VBLMOSTNetState", 48, "C"),
  fixed2(38, "VBLMOSTDataLost", 72, "C"),
  fixed2(39, "VBLMOSTTrigger", 56, "C"),
  fixed(40, "VBLFLEXRAYV6StartCycleEvent", 56, "C"),
  fixed(41, "VBLFLEXRAYV6Message", 128, "C"),
  fixed(42, "VBLLINChecksumInfo", 40, "C"),
  fixed(43, "VBLLINSpikeEvent", 40, "C"),
  fixed(44, "VBLCANDriverHwSync", 40, "C"),
  no_layout(45, "VBLFLEXRAYStatusEvent", 80, 80, 80, U, 0, "C"),
  fixed(46, "VBLGPSEvent", 80, "C"),
  fixed(47, "VBLFLEXRAYVFrError", 72, "C"),
  fixed(48, "VBLFLEXRAYVFrStatus", 104, "C"),
  fixed(49, "VBLFLEXRAYVFrStartCycle", 96, "C"),
  fixed(50, "VBLFLEXRAYVFrReceiveMsg", 336, "C"),
  fixed(54, "VBLLINStatisticEvent", 72, "C"),
  fixed(57, "VBLLINMessage2", 184, "C"),
  fixed(58, "VBLLINSendError2", 104, "C"),
  fixed(59, "VBLLINSyncError2", 72, "C"),
  fixed(60, "VBLLINCRCError2", 184, "C"),
  fixed(61, "VBLLINReceiveError2", 184, "C"),
  fixed(62, "VBLLINWakeupEvent2", 56, "C"),
  fixed(63, "VBLLINSpikeEvent2", 56, "C"),
  fixed(64, "VBLLINLongDomSignalEvent", 56, "C"),
  variable(65, "VBLAppText", 1, 48, 56, 48, P, 1, "W, R, L"),
  fixed(66, "VBLFLEXRAYVFrReceiveMsgEx", 376, "C"),
  fixed2(67, "VBLMOSTStatisticEx", 56, "C"),
  fixed2(68, "VBLMOSTTxLight", 48, "C"),
  variable(69, "VBLMOSTAllocTab", 2, 48, 56, 48, P, 1, "W, R"),
  fixed2(70, "VBLMOSTStress", 48, "C"),
  variable(71, "VBLEthernetFrame", 1, 64, 64, 64, P, 1, "W, R, L"),
  variable(72, "VBLSystemVariable", 1, 64, 72, 64, P, 2, "W, R, L"),
  fixed(73, "VBLCANErrorFrameExt", 64, "C"),
  fixed(74, "VBLCANDriverErrorExt", 64, "C"),
  fixed(75, "VBLLINLongDomSignalEvent2", 64, "C"),
  variable(76, "VBLMOST150Message", 2, 72, 80, 72, P, 1, "W, R"),
  variable(77, "VBLMOST150Pkt", 2, 72, 80, 72, P, 1, "W, R"),
  variable(78, "VBLMOSTEthernetPkt", 2, 88, 88, 88, P, 1, "W, R"),
  variable(79, "VBLMOST150MessageFragment", 2, 80, 88, 80, P, 1, "W, R"),
  variable(80, "VBLMOST150PktFragment", 2, 80, 88, 80, P, 1, "W, R"),
  variable(81, "VBLMOSTEthernetPktFragment", 2, 88, 96, 88, P, 1, "W, R"),
  fixed2(82, "VBLMOSTSystemEvent", 56, "C"),
  variable(83, "VBLMOST150AllocTab", 2, 56, 56, 56, P, 1, "W, R"),
  variable(84, "VBLMOST50Message", 2, 72, 80, 72, P, 1, "W, R"),
  variable(85, "VBLMOST50Pkt", 2, 72, 80, 72, P, 1, "W, R"),
  fixed(86, "VBLCANMessage2", 56, "C"),
  fixed(87, "VBLLINUnexpectedWakeup", 64, "C"),
  fixed(88, "VBLLINShortOrSlowResponse", 160, "C"),
  fixed(89, "VBLLINDisturbanceEvent", 56, "C"),
  // Outside the documents: a serial event known only by its padding.
  type_row{90, "", 0, 0, 0, 0, 0, P, layout_kind::undocumented, 0, ""},
  variable(92, "VBLEventComment", 1, 48, 48, 48, P, 1, "W, R"),
  variable(93, "VBLWlanFrame", 1, 48, 56, 48, P, 1, "W, R"),
  fixed(94, "VBLWlanStatistic", 64, "C"),
  fixed2(95, "VBLMOSTEcl", 48, "C"),
  variable(96, "VBLGlobalMarker", 1, 72, 88, 72, P, 3, "W, R"),
  variable(97, "VBLAfdxFrame", 1, 72, 80, 72, P, 1, "W, R"),
  fixed(98, "VBLAfdxStatistic", 88, "C"),
  no_layout(100, "VBLCANFDMessage", 120, 120, 120, U, 0, "C"),
  type_row{101, "VBLCANFDMessage64", 1, 32, 72, 144, 144, U, layout_kind::can_fd64, 2, "C, L"},
  variable(102, "VBLEthernetRxError", 1, 52, 64, 56, P, 1, "W, R"),
  fixed(103, "VBLEthernetStatus", 56, "C, L"),
  type_row{104, "VBLCANFDErrorFrame64", 1, 32, 76, 152, 152, U, layout_kind::can_fd64, 2, "C, L"},
  fixed(105, "VBLLINShortOrSlowResponse2", 176, "C"),
  fixed(106, "VBLAfdxStatus", 72, "C"),
  fixed(107, "VBLAfdxBusStatistic", 96, "C"),
  fixed(109, "VBLAfdxErrorEvent", 1064, "C"),
  fixed(110, "VBLA429ErrorEvent", 1072, "C"),
  fixed(111, "VBLA429Status", 56, "C"),
  fixed(112, "VBLA429BusStatistic", 584, "C"),
  fixed(113, "VBLA429Message", 88, "C"),
  fixed(114, "VBLEthernetStatistic", 104, "C, L"),
  type_row{115, "", 1, 32, 0, 0, 0, U, layout_kind::tail_index, 0, "library, L"},
  variable(118, "VBLTestStructure", 1, 60, 88, 72, U, 3, "W, R"),
  variable(119, "VBLDiagRequestInterpretation", 1, 56, 80, 72, U, 3, "W, R, L"),
  variable(120, "VBLEthernetFrameEx", 1, 64, 72, 72, U, 1, "W, R, L"),
  variable(121, "VBLEthernetFrameForwarded", 1, 64, 72, 72, U, 1, "W, R"),
  variable(122, "VBLEthernetErrorEx", 1, 64, 72, 72, U, 1, "W, R"),
  variable(123, "VBLEthernetErrorForwarded", 1, 64, 72, 72, U, 1, "W, R"),
  fixed(125, "VBLDataLostBegin", 40, "C, L"),
  fixed(126, "VBLDataLostEnd", 56, "C, L"),
  fixed(127, "VBLWaterMarkEvent", 40, "C, L"),
  variable(128, "VBLTriggerCondition", 3, 44, 64, 56, U, 2, "W, R"),
  fixed(129, "VBLCANSettingsChanged", 48, "C"),
  fixed(133, "VBLEthernetPhyState", 40, "C, L"),
};
// clang-format on

constexpr bool sorted_and_unique() {
  for (std::size_t i = 1; i < rows.size(); ++i) {
    if (rows[i - 1].number >= rows[i].number) {
      return false;
    }
  }
  return true;
}
static_assert(sorted_and_unique(), "type rows must be sorted by number, each number once");

}  // namespace

std::span<const type_row> type_rows() noexcept { return rows; }

const type_row* find_type(std::uint32_t number) noexcept {
  const auto it = std::lower_bound(rows.begin(), rows.end(), number,
                                   [](const type_row& r, std::uint32_t n) { return r.number < n; });
  return it != rows.end() && it->number == number ? &*it : nullptr;
}

object_flags header_version_flags(std::uint32_t number, std::uint16_t header_version) noexcept {
  const type_row* row = find_type(number);
  if (row == nullptr || row->header_version == 0 || row->header_version == header_version) {
    return object_flags::none;
  }
  return object_flags::header_mismatch;
}

}  // namespace blfx::detail

namespace blfx {

std::string_view name(object_type type) noexcept {
  const detail::type_row* row = detail::find_type(static_cast<std::uint32_t>(type));
  return row != nullptr ? row->pdf_name : std::string_view{};
}

}  // namespace blfx
