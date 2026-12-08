// Every integer constant of the binlog-compatible C header against the
// value the reference library's own constants were measured to have
// (docs/format-notes.md §17). The expected values are transcribed from the
// measured decimal values, independently of the header, which spells them
// in hexadecimal. One assertion per constant.
#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstdint>
#include <type_traits>

namespace {

struct constant_row {
  const char* name;
  std::uint64_t header_value;
  std::uint64_t expected;
  // The constant's expression is an int (every constant but GENERIC_*,
  // whose types the Types test checks).
  bool int_typed;
};

const constant_row constants[] = {
    // Access modes: the header's own definitions off Windows, the Windows
    // SDK's on Windows; the values agree.
    {"GENERIC_READ", GENERIC_READ, 2147483648u, true},
    {"GENERIC_WRITE", GENERIC_WRITE, 1073741824u, true},
    {"GENERIC_EXECUTE", GENERIC_EXECUTE, 536870912u, true},
    {"GENERIC_ALL", GENERIC_ALL, 268435456u, true},
    // Library version
    {"BL_MAJOR_NUMBER", BL_MAJOR_NUMBER, 5u, std::is_same_v<decltype(BL_MAJOR_NUMBER), int>},
    {"BL_MINOR_NUMBER", BL_MINOR_NUMBER, 5u, std::is_same_v<decltype(BL_MINOR_NUMBER), int>},
    {"BL_BUILD_NUMBER", BL_BUILD_NUMBER, 6u, std::is_same_v<decltype(BL_BUILD_NUMBER), int>},
    {"BL_PATCH_NUMBER", BL_PATCH_NUMBER, 0u, std::is_same_v<decltype(BL_PATCH_NUMBER), int>},
    // API flags
    {"BL_FLUSH_STREAM", BL_FLUSH_STREAM, 1u, std::is_same_v<decltype(BL_FLUSH_STREAM), int>},
    {"BL_FLUSH_FILE", BL_FLUSH_FILE, 2u, std::is_same_v<decltype(BL_FLUSH_FILE), int>},
    {"BL_WRITE_OPTION_IMMEDIATE_STREAM_COMMIT", BL_WRITE_OPTION_IMMEDIATE_STREAM_COMMIT, 1u, std::is_same_v<decltype(BL_WRITE_OPTION_IMMEDIATE_STREAM_COMMIT), int>},
    // Signatures
    {"BL_OBJ_SIGNATURE", BL_OBJ_SIGNATURE, 1245859660u, std::is_same_v<decltype(BL_OBJ_SIGNATURE), int>},
    // Object types
    {"BL_OBJ_TYPE_UNKNOWN", BL_OBJ_TYPE_UNKNOWN, 0u, std::is_same_v<decltype(BL_OBJ_TYPE_UNKNOWN), int>},
    {"BL_OBJ_TYPE_CAN_MESSAGE", BL_OBJ_TYPE_CAN_MESSAGE, 1u, std::is_same_v<decltype(BL_OBJ_TYPE_CAN_MESSAGE), int>},
    {"BL_OBJ_TYPE_CAN_ERROR", BL_OBJ_TYPE_CAN_ERROR, 2u, std::is_same_v<decltype(BL_OBJ_TYPE_CAN_ERROR), int>},
    {"BL_OBJ_TYPE_CAN_OVERLOAD", BL_OBJ_TYPE_CAN_OVERLOAD, 3u, std::is_same_v<decltype(BL_OBJ_TYPE_CAN_OVERLOAD), int>},
    {"BL_OBJ_TYPE_CAN_STATISTIC", BL_OBJ_TYPE_CAN_STATISTIC, 4u, std::is_same_v<decltype(BL_OBJ_TYPE_CAN_STATISTIC), int>},
    {"BL_OBJ_TYPE_APP_TRIGGER", BL_OBJ_TYPE_APP_TRIGGER, 5u, std::is_same_v<decltype(BL_OBJ_TYPE_APP_TRIGGER), int>},
    {"BL_OBJ_TYPE_ENV_INTEGER", BL_OBJ_TYPE_ENV_INTEGER, 6u, std::is_same_v<decltype(BL_OBJ_TYPE_ENV_INTEGER), int>},
    {"BL_OBJ_TYPE_ENV_DOUBLE", BL_OBJ_TYPE_ENV_DOUBLE, 7u, std::is_same_v<decltype(BL_OBJ_TYPE_ENV_DOUBLE), int>},
    {"BL_OBJ_TYPE_ENV_STRING", BL_OBJ_TYPE_ENV_STRING, 8u, std::is_same_v<decltype(BL_OBJ_TYPE_ENV_STRING), int>},
    {"BL_OBJ_TYPE_ENV_DATA", BL_OBJ_TYPE_ENV_DATA, 9u, std::is_same_v<decltype(BL_OBJ_TYPE_ENV_DATA), int>},
    {"BL_OBJ_TYPE_LOG_CONTAINER", BL_OBJ_TYPE_LOG_CONTAINER, 10u, std::is_same_v<decltype(BL_OBJ_TYPE_LOG_CONTAINER), int>},
    {"BL_OBJ_TYPE_LIN_MESSAGE", BL_OBJ_TYPE_LIN_MESSAGE, 11u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_MESSAGE), int>},
    {"BL_OBJ_TYPE_LIN_CRC_ERROR", BL_OBJ_TYPE_LIN_CRC_ERROR, 12u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_CRC_ERROR), int>},
    {"BL_OBJ_TYPE_LIN_DLC_INFO", BL_OBJ_TYPE_LIN_DLC_INFO, 13u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_DLC_INFO), int>},
    {"BL_OBJ_TYPE_LIN_RCV_ERROR", BL_OBJ_TYPE_LIN_RCV_ERROR, 14u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_RCV_ERROR), int>},
    {"BL_OBJ_TYPE_LIN_SND_ERROR", BL_OBJ_TYPE_LIN_SND_ERROR, 15u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_SND_ERROR), int>},
    {"BL_OBJ_TYPE_LIN_SLV_TIMEOUT", BL_OBJ_TYPE_LIN_SLV_TIMEOUT, 16u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_SLV_TIMEOUT), int>},
    {"BL_OBJ_TYPE_LIN_SCHED_MODCH", BL_OBJ_TYPE_LIN_SCHED_MODCH, 17u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_SCHED_MODCH), int>},
    {"BL_OBJ_TYPE_LIN_SYN_ERROR", BL_OBJ_TYPE_LIN_SYN_ERROR, 18u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_SYN_ERROR), int>},
    {"BL_OBJ_TYPE_LIN_BAUDRATE", BL_OBJ_TYPE_LIN_BAUDRATE, 19u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_BAUDRATE), int>},
    {"BL_OBJ_TYPE_LIN_SLEEP", BL_OBJ_TYPE_LIN_SLEEP, 20u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_SLEEP), int>},
    {"BL_OBJ_TYPE_LIN_WAKEUP", BL_OBJ_TYPE_LIN_WAKEUP, 21u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_WAKEUP), int>},
    {"BL_OBJ_TYPE_MOST_SPY", BL_OBJ_TYPE_MOST_SPY, 22u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_SPY), int>},
    {"BL_OBJ_TYPE_MOST_CTRL", BL_OBJ_TYPE_MOST_CTRL, 23u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_CTRL), int>},
    {"BL_OBJ_TYPE_MOST_LIGHTLOCK", BL_OBJ_TYPE_MOST_LIGHTLOCK, 24u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_LIGHTLOCK), int>},
    {"BL_OBJ_TYPE_MOST_STATISTIC", BL_OBJ_TYPE_MOST_STATISTIC, 25u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_STATISTIC), int>},
    {"BL_OBJ_TYPE_reserved_1", BL_OBJ_TYPE_reserved_1, 26u, std::is_same_v<decltype(BL_OBJ_TYPE_reserved_1), int>},
    {"BL_OBJ_TYPE_reserved_2", BL_OBJ_TYPE_reserved_2, 27u, std::is_same_v<decltype(BL_OBJ_TYPE_reserved_2), int>},
    {"BL_OBJ_TYPE_reserved_3", BL_OBJ_TYPE_reserved_3, 28u, std::is_same_v<decltype(BL_OBJ_TYPE_reserved_3), int>},
    {"BL_OBJ_TYPE_FLEXRAY_DATA", BL_OBJ_TYPE_FLEXRAY_DATA, 29u, std::is_same_v<decltype(BL_OBJ_TYPE_FLEXRAY_DATA), int>},
    {"BL_OBJ_TYPE_FLEXRAY_SYNC", BL_OBJ_TYPE_FLEXRAY_SYNC, 30u, std::is_same_v<decltype(BL_OBJ_TYPE_FLEXRAY_SYNC), int>},
    {"BL_OBJ_TYPE_CAN_DRIVER_ERROR", BL_OBJ_TYPE_CAN_DRIVER_ERROR, 31u, std::is_same_v<decltype(BL_OBJ_TYPE_CAN_DRIVER_ERROR), int>},
    {"BL_OBJ_TYPE_MOST_PKT", BL_OBJ_TYPE_MOST_PKT, 32u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_PKT), int>},
    {"BL_OBJ_TYPE_MOST_PKT2", BL_OBJ_TYPE_MOST_PKT2, 33u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_PKT2), int>},
    {"BL_OBJ_TYPE_MOST_HWMODE", BL_OBJ_TYPE_MOST_HWMODE, 34u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_HWMODE), int>},
    {"BL_OBJ_TYPE_MOST_REG", BL_OBJ_TYPE_MOST_REG, 35u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_REG), int>},
    {"BL_OBJ_TYPE_MOST_GENREG", BL_OBJ_TYPE_MOST_GENREG, 36u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_GENREG), int>},
    {"BL_OBJ_TYPE_MOST_NETSTATE", BL_OBJ_TYPE_MOST_NETSTATE, 37u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_NETSTATE), int>},
    {"BL_OBJ_TYPE_MOST_DATALOST", BL_OBJ_TYPE_MOST_DATALOST, 38u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_DATALOST), int>},
    {"BL_OBJ_TYPE_MOST_TRIGGER", BL_OBJ_TYPE_MOST_TRIGGER, 39u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_TRIGGER), int>},
    {"BL_OBJ_TYPE_FLEXRAY_CYCLE", BL_OBJ_TYPE_FLEXRAY_CYCLE, 40u, std::is_same_v<decltype(BL_OBJ_TYPE_FLEXRAY_CYCLE), int>},
    {"BL_OBJ_TYPE_FLEXRAY_MESSAGE", BL_OBJ_TYPE_FLEXRAY_MESSAGE, 41u, std::is_same_v<decltype(BL_OBJ_TYPE_FLEXRAY_MESSAGE), int>},
    {"BL_OBJ_TYPE_LIN_CHECKSUM_INFO", BL_OBJ_TYPE_LIN_CHECKSUM_INFO, 42u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_CHECKSUM_INFO), int>},
    {"BL_OBJ_TYPE_LIN_SPIKE_EVENT", BL_OBJ_TYPE_LIN_SPIKE_EVENT, 43u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_SPIKE_EVENT), int>},
    {"BL_OBJ_TYPE_CAN_DRIVER_SYNC", BL_OBJ_TYPE_CAN_DRIVER_SYNC, 44u, std::is_same_v<decltype(BL_OBJ_TYPE_CAN_DRIVER_SYNC), int>},
    {"BL_OBJ_TYPE_FLEXRAY_STATUS", BL_OBJ_TYPE_FLEXRAY_STATUS, 45u, std::is_same_v<decltype(BL_OBJ_TYPE_FLEXRAY_STATUS), int>},
    {"BL_OBJ_TYPE_GPS_EVENT", BL_OBJ_TYPE_GPS_EVENT, 46u, std::is_same_v<decltype(BL_OBJ_TYPE_GPS_EVENT), int>},
    {"BL_OBJ_TYPE_FR_ERROR", BL_OBJ_TYPE_FR_ERROR, 47u, std::is_same_v<decltype(BL_OBJ_TYPE_FR_ERROR), int>},
    {"BL_OBJ_TYPE_FR_STATUS", BL_OBJ_TYPE_FR_STATUS, 48u, std::is_same_v<decltype(BL_OBJ_TYPE_FR_STATUS), int>},
    {"BL_OBJ_TYPE_FR_STARTCYCLE", BL_OBJ_TYPE_FR_STARTCYCLE, 49u, std::is_same_v<decltype(BL_OBJ_TYPE_FR_STARTCYCLE), int>},
    {"BL_OBJ_TYPE_FR_RCVMESSAGE", BL_OBJ_TYPE_FR_RCVMESSAGE, 50u, std::is_same_v<decltype(BL_OBJ_TYPE_FR_RCVMESSAGE), int>},
    {"BL_OBJ_TYPE_REALTIMECLOCK", BL_OBJ_TYPE_REALTIMECLOCK, 51u, std::is_same_v<decltype(BL_OBJ_TYPE_REALTIMECLOCK), int>},
    {"BL_OBJ_TYPE_AVAILABLE2", BL_OBJ_TYPE_AVAILABLE2, 52u, std::is_same_v<decltype(BL_OBJ_TYPE_AVAILABLE2), int>},
    {"BL_OBJ_TYPE_AVAILABLE3", BL_OBJ_TYPE_AVAILABLE3, 53u, std::is_same_v<decltype(BL_OBJ_TYPE_AVAILABLE3), int>},
    {"BL_OBJ_TYPE_LIN_STATISTIC", BL_OBJ_TYPE_LIN_STATISTIC, 54u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_STATISTIC), int>},
    {"BL_OBJ_TYPE_J1708_MESSAGE", BL_OBJ_TYPE_J1708_MESSAGE, 55u, std::is_same_v<decltype(BL_OBJ_TYPE_J1708_MESSAGE), int>},
    {"BL_OBJ_TYPE_J1708_VIRTUAL_MSG", BL_OBJ_TYPE_J1708_VIRTUAL_MSG, 56u, std::is_same_v<decltype(BL_OBJ_TYPE_J1708_VIRTUAL_MSG), int>},
    {"BL_OBJ_TYPE_LIN_MESSAGE2", BL_OBJ_TYPE_LIN_MESSAGE2, 57u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_MESSAGE2), int>},
    {"BL_OBJ_TYPE_LIN_SND_ERROR2", BL_OBJ_TYPE_LIN_SND_ERROR2, 58u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_SND_ERROR2), int>},
    {"BL_OBJ_TYPE_LIN_SYN_ERROR2", BL_OBJ_TYPE_LIN_SYN_ERROR2, 59u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_SYN_ERROR2), int>},
    {"BL_OBJ_TYPE_LIN_CRC_ERROR2", BL_OBJ_TYPE_LIN_CRC_ERROR2, 60u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_CRC_ERROR2), int>},
    {"BL_OBJ_TYPE_LIN_RCV_ERROR2", BL_OBJ_TYPE_LIN_RCV_ERROR2, 61u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_RCV_ERROR2), int>},
    {"BL_OBJ_TYPE_LIN_WAKEUP2", BL_OBJ_TYPE_LIN_WAKEUP2, 62u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_WAKEUP2), int>},
    {"BL_OBJ_TYPE_LIN_SPIKE_EVENT2", BL_OBJ_TYPE_LIN_SPIKE_EVENT2, 63u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_SPIKE_EVENT2), int>},
    {"BL_OBJ_TYPE_LIN_LONG_DOM_SIG", BL_OBJ_TYPE_LIN_LONG_DOM_SIG, 64u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_LONG_DOM_SIG), int>},
    {"BL_OBJ_TYPE_APP_TEXT", BL_OBJ_TYPE_APP_TEXT, 65u, std::is_same_v<decltype(BL_OBJ_TYPE_APP_TEXT), int>},
    {"BL_OBJ_TYPE_FR_RCVMESSAGE_EX", BL_OBJ_TYPE_FR_RCVMESSAGE_EX, 66u, std::is_same_v<decltype(BL_OBJ_TYPE_FR_RCVMESSAGE_EX), int>},
    {"BL_OBJ_TYPE_MOST_STATISTICEX", BL_OBJ_TYPE_MOST_STATISTICEX, 67u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_STATISTICEX), int>},
    {"BL_OBJ_TYPE_MOST_TXLIGHT", BL_OBJ_TYPE_MOST_TXLIGHT, 68u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_TXLIGHT), int>},
    {"BL_OBJ_TYPE_MOST_ALLOCTAB", BL_OBJ_TYPE_MOST_ALLOCTAB, 69u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_ALLOCTAB), int>},
    {"BL_OBJ_TYPE_MOST_STRESS", BL_OBJ_TYPE_MOST_STRESS, 70u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_STRESS), int>},
    {"BL_OBJ_TYPE_ETHERNET_FRAME", BL_OBJ_TYPE_ETHERNET_FRAME, 71u, std::is_same_v<decltype(BL_OBJ_TYPE_ETHERNET_FRAME), int>},
    {"BL_OBJ_TYPE_SYS_VARIABLE", BL_OBJ_TYPE_SYS_VARIABLE, 72u, std::is_same_v<decltype(BL_OBJ_TYPE_SYS_VARIABLE), int>},
    {"BL_OBJ_TYPE_CAN_ERROR_EXT", BL_OBJ_TYPE_CAN_ERROR_EXT, 73u, std::is_same_v<decltype(BL_OBJ_TYPE_CAN_ERROR_EXT), int>},
    {"BL_OBJ_TYPE_CAN_DRIVER_ERROR_EXT", BL_OBJ_TYPE_CAN_DRIVER_ERROR_EXT, 74u, std::is_same_v<decltype(BL_OBJ_TYPE_CAN_DRIVER_ERROR_EXT), int>},
    {"BL_OBJ_TYPE_LIN_LONG_DOM_SIG2", BL_OBJ_TYPE_LIN_LONG_DOM_SIG2, 75u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_LONG_DOM_SIG2), int>},
    {"BL_OBJ_TYPE_MOST_150_MESSAGE", BL_OBJ_TYPE_MOST_150_MESSAGE, 76u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_150_MESSAGE), int>},
    {"BL_OBJ_TYPE_MOST_150_PKT", BL_OBJ_TYPE_MOST_150_PKT, 77u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_150_PKT), int>},
    {"BL_OBJ_TYPE_MOST_ETHERNET_PKT", BL_OBJ_TYPE_MOST_ETHERNET_PKT, 78u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_ETHERNET_PKT), int>},
    {"BL_OBJ_TYPE_MOST_150_MESSAGE_FRAGMENT", BL_OBJ_TYPE_MOST_150_MESSAGE_FRAGMENT, 79u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_150_MESSAGE_FRAGMENT), int>},
    {"BL_OBJ_TYPE_MOST_150_PKT_FRAGMENT", BL_OBJ_TYPE_MOST_150_PKT_FRAGMENT, 80u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_150_PKT_FRAGMENT), int>},
    {"BL_OBJ_TYPE_MOST_ETHERNET_PKT_FRAGMENT", BL_OBJ_TYPE_MOST_ETHERNET_PKT_FRAGMENT, 81u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_ETHERNET_PKT_FRAGMENT), int>},
    {"BL_OBJ_TYPE_MOST_SYSTEM_EVENT", BL_OBJ_TYPE_MOST_SYSTEM_EVENT, 82u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_SYSTEM_EVENT), int>},
    {"BL_OBJ_TYPE_MOST_150_ALLOCTAB", BL_OBJ_TYPE_MOST_150_ALLOCTAB, 83u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_150_ALLOCTAB), int>},
    {"BL_OBJ_TYPE_MOST_50_MESSAGE", BL_OBJ_TYPE_MOST_50_MESSAGE, 84u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_50_MESSAGE), int>},
    {"BL_OBJ_TYPE_MOST_50_PKT", BL_OBJ_TYPE_MOST_50_PKT, 85u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_50_PKT), int>},
    {"BL_OBJ_TYPE_CAN_MESSAGE2", BL_OBJ_TYPE_CAN_MESSAGE2, 86u, std::is_same_v<decltype(BL_OBJ_TYPE_CAN_MESSAGE2), int>},
    {"BL_OBJ_TYPE_LIN_UNEXPECTED_WAKEUP", BL_OBJ_TYPE_LIN_UNEXPECTED_WAKEUP, 87u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_UNEXPECTED_WAKEUP), int>},
    {"BL_OBJ_TYPE_LIN_SHORT_OR_SLOW_RESPONSE", BL_OBJ_TYPE_LIN_SHORT_OR_SLOW_RESPONSE, 88u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_SHORT_OR_SLOW_RESPONSE), int>},
    {"BL_OBJ_TYPE_LIN_DISTURBANCE_EVENT", BL_OBJ_TYPE_LIN_DISTURBANCE_EVENT, 89u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_DISTURBANCE_EVENT), int>},
    {"BL_OBJ_TYPE_SERIAL_EVENT", BL_OBJ_TYPE_SERIAL_EVENT, 90u, std::is_same_v<decltype(BL_OBJ_TYPE_SERIAL_EVENT), int>},
    {"BL_OBJ_TYPE_OVERRUN_ERROR", BL_OBJ_TYPE_OVERRUN_ERROR, 91u, std::is_same_v<decltype(BL_OBJ_TYPE_OVERRUN_ERROR), int>},
    {"BL_OBJ_TYPE_EVENT_COMMENT", BL_OBJ_TYPE_EVENT_COMMENT, 92u, std::is_same_v<decltype(BL_OBJ_TYPE_EVENT_COMMENT), int>},
    {"BL_OBJ_TYPE_WLAN_FRAME", BL_OBJ_TYPE_WLAN_FRAME, 93u, std::is_same_v<decltype(BL_OBJ_TYPE_WLAN_FRAME), int>},
    {"BL_OBJ_TYPE_WLAN_STATISTIC", BL_OBJ_TYPE_WLAN_STATISTIC, 94u, std::is_same_v<decltype(BL_OBJ_TYPE_WLAN_STATISTIC), int>},
    {"BL_OBJ_TYPE_MOST_ECL", BL_OBJ_TYPE_MOST_ECL, 95u, std::is_same_v<decltype(BL_OBJ_TYPE_MOST_ECL), int>},
    {"BL_OBJ_TYPE_GLOBAL_MARKER", BL_OBJ_TYPE_GLOBAL_MARKER, 96u, std::is_same_v<decltype(BL_OBJ_TYPE_GLOBAL_MARKER), int>},
    {"BL_OBJ_TYPE_AFDX_FRAME", BL_OBJ_TYPE_AFDX_FRAME, 97u, std::is_same_v<decltype(BL_OBJ_TYPE_AFDX_FRAME), int>},
    {"BL_OBJ_TYPE_AFDX_STATISTIC", BL_OBJ_TYPE_AFDX_STATISTIC, 98u, std::is_same_v<decltype(BL_OBJ_TYPE_AFDX_STATISTIC), int>},
    {"BL_OBJ_TYPE_KLINE_STATUSEVENT", BL_OBJ_TYPE_KLINE_STATUSEVENT, 99u, std::is_same_v<decltype(BL_OBJ_TYPE_KLINE_STATUSEVENT), int>},
    {"BL_OBJ_TYPE_CAN_FD_MESSAGE", BL_OBJ_TYPE_CAN_FD_MESSAGE, 100u, std::is_same_v<decltype(BL_OBJ_TYPE_CAN_FD_MESSAGE), int>},
    {"BL_OBJ_TYPE_CAN_FD_MESSAGE_64", BL_OBJ_TYPE_CAN_FD_MESSAGE_64, 101u, std::is_same_v<decltype(BL_OBJ_TYPE_CAN_FD_MESSAGE_64), int>},
    {"BL_OBJ_TYPE_ETHERNET_RX_ERROR", BL_OBJ_TYPE_ETHERNET_RX_ERROR, 102u, std::is_same_v<decltype(BL_OBJ_TYPE_ETHERNET_RX_ERROR), int>},
    {"BL_OBJ_TYPE_ETHERNET_STATUS", BL_OBJ_TYPE_ETHERNET_STATUS, 103u, std::is_same_v<decltype(BL_OBJ_TYPE_ETHERNET_STATUS), int>},
    {"BL_OBJ_TYPE_CAN_FD_ERROR_64", BL_OBJ_TYPE_CAN_FD_ERROR_64, 104u, std::is_same_v<decltype(BL_OBJ_TYPE_CAN_FD_ERROR_64), int>},
    {"BL_OBJ_TYPE_LIN_SHORT_OR_SLOW_RESPONSE2", BL_OBJ_TYPE_LIN_SHORT_OR_SLOW_RESPONSE2, 105u, std::is_same_v<decltype(BL_OBJ_TYPE_LIN_SHORT_OR_SLOW_RESPONSE2), int>},
    {"BL_OBJ_TYPE_AFDX_STATUS", BL_OBJ_TYPE_AFDX_STATUS, 106u, std::is_same_v<decltype(BL_OBJ_TYPE_AFDX_STATUS), int>},
    {"BL_OBJ_TYPE_AFDX_BUS_STATISTIC", BL_OBJ_TYPE_AFDX_BUS_STATISTIC, 107u, std::is_same_v<decltype(BL_OBJ_TYPE_AFDX_BUS_STATISTIC), int>},
    {"BL_OBJ_TYPE_VIDEOSYNC", BL_OBJ_TYPE_VIDEOSYNC, 108u, std::is_same_v<decltype(BL_OBJ_TYPE_VIDEOSYNC), int>},
    {"BL_OBJ_TYPE_AFDX_ERROR_EVENT", BL_OBJ_TYPE_AFDX_ERROR_EVENT, 109u, std::is_same_v<decltype(BL_OBJ_TYPE_AFDX_ERROR_EVENT), int>},
    {"BL_OBJ_TYPE_A429_ERROR", BL_OBJ_TYPE_A429_ERROR, 110u, std::is_same_v<decltype(BL_OBJ_TYPE_A429_ERROR), int>},
    {"BL_OBJ_TYPE_A429_STATUS", BL_OBJ_TYPE_A429_STATUS, 111u, std::is_same_v<decltype(BL_OBJ_TYPE_A429_STATUS), int>},
    {"BL_OBJ_TYPE_A429_BUS_STATISTIC", BL_OBJ_TYPE_A429_BUS_STATISTIC, 112u, std::is_same_v<decltype(BL_OBJ_TYPE_A429_BUS_STATISTIC), int>},
    {"BL_OBJ_TYPE_A429_MESSAGE", BL_OBJ_TYPE_A429_MESSAGE, 113u, std::is_same_v<decltype(BL_OBJ_TYPE_A429_MESSAGE), int>},
    {"BL_OBJ_TYPE_ETHERNET_STATISTIC", BL_OBJ_TYPE_ETHERNET_STATISTIC, 114u, std::is_same_v<decltype(BL_OBJ_TYPE_ETHERNET_STATISTIC), int>},
    {"BL_OBJ_TYPE_reserved_4", BL_OBJ_TYPE_reserved_4, 115u, std::is_same_v<decltype(BL_OBJ_TYPE_reserved_4), int>},
    {"BL_OBJ_TYPE_reserved_5", BL_OBJ_TYPE_reserved_5, 116u, std::is_same_v<decltype(BL_OBJ_TYPE_reserved_5), int>},
    {"BL_OBJ_TYPE_reserved_6", BL_OBJ_TYPE_reserved_6, 117u, std::is_same_v<decltype(BL_OBJ_TYPE_reserved_6), int>},
    {"BL_OBJ_TYPE_TEST_STRUCTURE", BL_OBJ_TYPE_TEST_STRUCTURE, 118u, std::is_same_v<decltype(BL_OBJ_TYPE_TEST_STRUCTURE), int>},
    {"BL_OBJ_TYPE_DIAG_REQUEST_INTERPRETATION", BL_OBJ_TYPE_DIAG_REQUEST_INTERPRETATION, 119u, std::is_same_v<decltype(BL_OBJ_TYPE_DIAG_REQUEST_INTERPRETATION), int>},
    {"BL_OBJ_TYPE_ETHERNET_FRAME_EX", BL_OBJ_TYPE_ETHERNET_FRAME_EX, 120u, std::is_same_v<decltype(BL_OBJ_TYPE_ETHERNET_FRAME_EX), int>},
    {"BL_OBJ_TYPE_ETHERNET_FRAME_FORWARDED", BL_OBJ_TYPE_ETHERNET_FRAME_FORWARDED, 121u, std::is_same_v<decltype(BL_OBJ_TYPE_ETHERNET_FRAME_FORWARDED), int>},
    {"BL_OBJ_TYPE_ETHERNET_ERROR_EX", BL_OBJ_TYPE_ETHERNET_ERROR_EX, 122u, std::is_same_v<decltype(BL_OBJ_TYPE_ETHERNET_ERROR_EX), int>},
    {"BL_OBJ_TYPE_ETHERNET_ERROR_FORWARDED", BL_OBJ_TYPE_ETHERNET_ERROR_FORWARDED, 123u, std::is_same_v<decltype(BL_OBJ_TYPE_ETHERNET_ERROR_FORWARDED), int>},
    {"BL_OBJ_TYPE_FUNCTION_BUS", BL_OBJ_TYPE_FUNCTION_BUS, 124u, std::is_same_v<decltype(BL_OBJ_TYPE_FUNCTION_BUS), int>},
    {"BL_OBJ_TYPE_COMMUNICATION_OBJECT", BL_OBJ_TYPE_COMMUNICATION_OBJECT, 124u, std::is_same_v<decltype(BL_OBJ_TYPE_COMMUNICATION_OBJECT), int>},
    {"BL_OBJ_TYPE_DATA_LOST_BEGIN", BL_OBJ_TYPE_DATA_LOST_BEGIN, 125u, std::is_same_v<decltype(BL_OBJ_TYPE_DATA_LOST_BEGIN), int>},
    {"BL_OBJ_TYPE_DATA_LOST_END", BL_OBJ_TYPE_DATA_LOST_END, 126u, std::is_same_v<decltype(BL_OBJ_TYPE_DATA_LOST_END), int>},
    {"BL_OBJ_TYPE_WATER_MARK_EVENT", BL_OBJ_TYPE_WATER_MARK_EVENT, 127u, std::is_same_v<decltype(BL_OBJ_TYPE_WATER_MARK_EVENT), int>},
    {"BL_OBJ_TYPE_TRIGGER_CONDITION", BL_OBJ_TYPE_TRIGGER_CONDITION, 128u, std::is_same_v<decltype(BL_OBJ_TYPE_TRIGGER_CONDITION), int>},
    {"BL_OBJ_TYPE_CAN_SETTING_CHANGED", BL_OBJ_TYPE_CAN_SETTING_CHANGED, 129u, std::is_same_v<decltype(BL_OBJ_TYPE_CAN_SETTING_CHANGED), int>},
    {"BL_OBJ_TYPE_DISTRIBUTED_OBJECT_MEMBER", BL_OBJ_TYPE_DISTRIBUTED_OBJECT_MEMBER, 130u, std::is_same_v<decltype(BL_OBJ_TYPE_DISTRIBUTED_OBJECT_MEMBER), int>},
    {"BL_OBJ_TYPE_ATTRIBUTE_EVENT", BL_OBJ_TYPE_ATTRIBUTE_EVENT, 131u, std::is_same_v<decltype(BL_OBJ_TYPE_ATTRIBUTE_EVENT), int>},
    {"BL_OBJ_TYPE_DISTRIBUTED_OBJECT_CHANGE", BL_OBJ_TYPE_DISTRIBUTED_OBJECT_CHANGE, 132u, std::is_same_v<decltype(BL_OBJ_TYPE_DISTRIBUTED_OBJECT_CHANGE), int>},
    {"BL_OBJ_TYPE_ETHERNET_PHY_STATE", BL_OBJ_TYPE_ETHERNET_PHY_STATE, 133u, std::is_same_v<decltype(BL_OBJ_TYPE_ETHERNET_PHY_STATE), int>},
    {"BL_OBJ_TYPE_MACSEC_STATUS", BL_OBJ_TYPE_MACSEC_STATUS, 134u, std::is_same_v<decltype(BL_OBJ_TYPE_MACSEC_STATUS), int>},
    {"BL_OBJ_TYPE_reserved_7", BL_OBJ_TYPE_reserved_7, 135u, std::is_same_v<decltype(BL_OBJ_TYPE_reserved_7), int>},
    {"BL_OBJ_TYPE_10BASET1S_STATUS", BL_OBJ_TYPE_10BASET1S_STATUS, 136u, std::is_same_v<decltype(BL_OBJ_TYPE_10BASET1S_STATUS), int>},
    {"BL_OBJ_TYPE_10BASET1S_STATISTIC", BL_OBJ_TYPE_10BASET1S_STATISTIC, 137u, std::is_same_v<decltype(BL_OBJ_TYPE_10BASET1S_STATISTIC), int>},
    {"BL_OBJ_TYPE_TUNNEL_PROTOCOL_DECODER_EVENT", BL_OBJ_TYPE_TUNNEL_PROTOCOL_DECODER_EVENT, 138u, std::is_same_v<decltype(BL_OBJ_TYPE_TUNNEL_PROTOCOL_DECODER_EVENT), int>},
    {"BL_OBJ_TYPE_CAN_XL_CHANNEL_FRAME", BL_OBJ_TYPE_CAN_XL_CHANNEL_FRAME, 139u, std::is_same_v<decltype(BL_OBJ_TYPE_CAN_XL_CHANNEL_FRAME), int>},
    {"BL_OBJ_TYPE_CAN_XL_CHANNEL_ERRORFRAME", BL_OBJ_TYPE_CAN_XL_CHANNEL_ERRORFRAME, 140u, std::is_same_v<decltype(BL_OBJ_TYPE_CAN_XL_CHANNEL_ERRORFRAME), int>},
    {"BL_OBJ_TYPE_10BASET1S_CYCLESTATISTIC", BL_OBJ_TYPE_10BASET1S_CYCLESTATISTIC, 141u, std::is_same_v<decltype(BL_OBJ_TYPE_10BASET1S_CYCLESTATISTIC), int>},
    // Bus types
    {"BL_BUS_TYPE_INVALID", BL_BUS_TYPE_INVALID, 0u, std::is_same_v<decltype(BL_BUS_TYPE_INVALID), int>},
    {"BL_BUS_TYPE_CAN", BL_BUS_TYPE_CAN, 1u, std::is_same_v<decltype(BL_BUS_TYPE_CAN), int>},
    {"BL_BUS_TYPE_LIN", BL_BUS_TYPE_LIN, 5u, std::is_same_v<decltype(BL_BUS_TYPE_LIN), int>},
    {"BL_BUS_TYPE_MOST", BL_BUS_TYPE_MOST, 6u, std::is_same_v<decltype(BL_BUS_TYPE_MOST), int>},
    {"BL_BUS_TYPE_FLEXRAY", BL_BUS_TYPE_FLEXRAY, 7u, std::is_same_v<decltype(BL_BUS_TYPE_FLEXRAY), int>},
    {"BL_BUS_TYPE_J1708", BL_BUS_TYPE_J1708, 9u, std::is_same_v<decltype(BL_BUS_TYPE_J1708), int>},
    {"BL_BUS_TYPE_ETHERNET", BL_BUS_TYPE_ETHERNET, 11u, std::is_same_v<decltype(BL_BUS_TYPE_ETHERNET), int>},
    {"BL_BUS_TYPE_WLAN", BL_BUS_TYPE_WLAN, 13u, std::is_same_v<decltype(BL_BUS_TYPE_WLAN), int>},
    {"BL_BUS_TYPE_AFDX", BL_BUS_TYPE_AFDX, 14u, std::is_same_v<decltype(BL_BUS_TYPE_AFDX), int>},
    {"BL_BUS_TYPE_KLINE", BL_BUS_TYPE_KLINE, 15u, std::is_same_v<decltype(BL_BUS_TYPE_KLINE), int>},
    {"BL_BUS_TYPE_A429", BL_BUS_TYPE_A429, 16u, std::is_same_v<decltype(BL_BUS_TYPE_A429), int>},
    // Object header flags
    {"BL_OBJ_FLAG_TIME_TEN_MICS", BL_OBJ_FLAG_TIME_TEN_MICS, 1u, std::is_same_v<decltype(BL_OBJ_FLAG_TIME_TEN_MICS), int>},
    {"BL_OBJ_FLAG_TIME_ONE_NANS", BL_OBJ_FLAG_TIME_ONE_NANS, 2u, std::is_same_v<decltype(BL_OBJ_FLAG_TIME_ONE_NANS), int>},
    // Timestamp status flags
    {"BL_OBJ_TIMESTAMPSTATUS_FLAG_ORIG", BL_OBJ_TIMESTAMPSTATUS_FLAG_ORIG, 1u, std::is_same_v<decltype(BL_OBJ_TIMESTAMPSTATUS_FLAG_ORIG), int>},
    {"BL_OBJ_TIMESTAMPSTATUS_FLAG_SWHW", BL_OBJ_TIMESTAMPSTATUS_FLAG_SWHW, 2u, std::is_same_v<decltype(BL_OBJ_TIMESTAMPSTATUS_FLAG_SWHW), int>},
    {"BL_OBJ_TIMESTAMPSTATUS_FLAG_USER", BL_OBJ_TIMESTAMPSTATUS_FLAG_USER, 16u, std::is_same_v<decltype(BL_OBJ_TIMESTAMPSTATUS_FLAG_USER), int>},
    // Hardware sync, serial, error text, trigger, object kind and queue constants
    {"BL_HWSYNC_FLAGS_TX", BL_HWSYNC_FLAGS_TX, 1u, std::is_same_v<decltype(BL_HWSYNC_FLAGS_TX), int>},
    {"BL_HWSYNC_FLAGS_RX", BL_HWSYNC_FLAGS_RX, 2u, std::is_same_v<decltype(BL_HWSYNC_FLAGS_RX), int>},
    {"BL_HWSYNC_FLAGS_RX_THIS", BL_HWSYNC_FLAGS_RX_THIS, 4u, std::is_same_v<decltype(BL_HWSYNC_FLAGS_RX_THIS), int>},
    {"BL_SERIAL_TYPE_KLINE_EVENT", BL_SERIAL_TYPE_KLINE_EVENT, 1u, std::is_same_v<decltype(BL_SERIAL_TYPE_KLINE_EVENT), int>},
    {"BL_SERIAL_TYPE_DIAG_REQUEST", BL_SERIAL_TYPE_DIAG_REQUEST, 2u, std::is_same_v<decltype(BL_SERIAL_TYPE_DIAG_REQUEST), int>},
    {"BL_SERIAL_TYPE_SINGLE_BYTE", BL_SERIAL_TYPE_SINGLE_BYTE, 4u, std::is_same_v<decltype(BL_SERIAL_TYPE_SINGLE_BYTE), int>},
    {"BL_SERIAL_TYPE_COMPACT_BYTES", BL_SERIAL_TYPE_COMPACT_BYTES, 8u, std::is_same_v<decltype(BL_SERIAL_TYPE_COMPACT_BYTES), int>},
    {"BL_KLINE_TYPE_TOECU", BL_KLINE_TYPE_TOECU, 32768u, std::is_same_v<decltype(BL_KLINE_TYPE_TOECU), int>},
    {"BL_KLINE_TYPE_MASK", BL_KLINE_TYPE_MASK, 32767u, std::is_same_v<decltype(BL_KLINE_TYPE_MASK), int>},
    {"BL_AFDX_ERRORTEXT_LEN", BL_AFDX_ERRORTEXT_LEN, 512u, std::is_same_v<decltype(BL_AFDX_ERRORTEXT_LEN), int>},
    {"BL_A429_ERRORTEXT_LEN", BL_A429_ERRORTEXT_LEN, 512u, std::is_same_v<decltype(BL_A429_ERRORTEXT_LEN), int>},
    {"BL_TRIGGER_FLAG_SINGLE_TRIGGER", BL_TRIGGER_FLAG_SINGLE_TRIGGER, 0u, std::is_same_v<decltype(BL_TRIGGER_FLAG_SINGLE_TRIGGER), int>},
    {"BL_TRIGGER_FLAG_LOGGING_START", BL_TRIGGER_FLAG_LOGGING_START, 1u, std::is_same_v<decltype(BL_TRIGGER_FLAG_LOGGING_START), int>},
    {"BL_TRIGGER_FLAG_LOGGING_STOP", BL_TRIGGER_FLAG_LOGGING_STOP, 2u, std::is_same_v<decltype(BL_TRIGGER_FLAG_LOGGING_STOP), int>},
    {"BL_CO_TYPE_UNDEFINED", BL_CO_TYPE_UNDEFINED, 0u, std::is_same_v<decltype(BL_CO_TYPE_UNDEFINED), int>},
    {"BL_CO_TYPE_SIGNAL", BL_CO_TYPE_SIGNAL, 1u, std::is_same_v<decltype(BL_CO_TYPE_SIGNAL), int>},
    {"BL_CO_TYPE_SERVICE_FUNCTION", BL_CO_TYPE_SERVICE_FUNCTION, 2u, std::is_same_v<decltype(BL_CO_TYPE_SERVICE_FUNCTION), int>},
    {"BL_CO_TYPE_STATE", BL_CO_TYPE_STATE, 3u, std::is_same_v<decltype(BL_CO_TYPE_STATE), int>},
    {"BL_FB_TYPE_UNDEFINED", BL_FB_TYPE_UNDEFINED, 0u, std::is_same_v<decltype(BL_FB_TYPE_UNDEFINED), int>},
    {"BL_FB_TYPE_SIGNAL", BL_FB_TYPE_SIGNAL, 1u, std::is_same_v<decltype(BL_FB_TYPE_SIGNAL), int>},
    {"BL_FB_TYPE_SERVICE_FUNCTION", BL_FB_TYPE_SERVICE_FUNCTION, 2u, std::is_same_v<decltype(BL_FB_TYPE_SERVICE_FUNCTION), int>},
    {"BL_FB_TYPE_STATE", BL_FB_TYPE_STATE, 3u, std::is_same_v<decltype(BL_FB_TYPE_STATE), int>},
    {"BL_WM_QS_STATUS_NORMAL", BL_WM_QS_STATUS_NORMAL, 0u, std::is_same_v<decltype(BL_WM_QS_STATUS_NORMAL), int>},
    {"BL_WM_QS_STATUS_EMERGENCY", BL_WM_QS_STATUS_EMERGENCY, 1u, std::is_same_v<decltype(BL_WM_QS_STATUS_EMERGENCY), int>},
    {"BL_WM_QS_STATUS_LOST_DATA", BL_WM_QS_STATUS_LOST_DATA, 2u, std::is_same_v<decltype(BL_WM_QS_STATUS_LOST_DATA), int>},
    {"BL_DL_QI_RT_QUEUE", BL_DL_QI_RT_QUEUE, 0u, std::is_same_v<decltype(BL_DL_QI_RT_QUEUE), int>},
    {"BL_DL_QI_ANLYZ_QUEUE", BL_DL_QI_ANLYZ_QUEUE, 1u, std::is_same_v<decltype(BL_DL_QI_ANLYZ_QUEUE), int>},
    {"BL_DL_QI_RT_AND_ANLYZ_QUEUE", BL_DL_QI_RT_AND_ANLYZ_QUEUE, 2u, std::is_same_v<decltype(BL_DL_QI_RT_AND_ANLYZ_QUEUE), int>},
    {"BL_DO_MEMBER_TYPE_INVALID", BL_DO_MEMBER_TYPE_INVALID, 0u, std::is_same_v<decltype(BL_DO_MEMBER_TYPE_INVALID), int>},
    {"BL_DO_MEMBER_TYPE_DATA", BL_DO_MEMBER_TYPE_DATA, 1u, std::is_same_v<decltype(BL_DO_MEMBER_TYPE_DATA), int>},
    {"BL_DO_MEMBER_TYPE_METHOD", BL_DO_MEMBER_TYPE_METHOD, 2u, std::is_same_v<decltype(BL_DO_MEMBER_TYPE_METHOD), int>},
    {"BL_DO_MEMBER_TYPE_FIELD", BL_DO_MEMBER_TYPE_FIELD, 3u, std::is_same_v<decltype(BL_DO_MEMBER_TYPE_FIELD), int>},
    {"BL_DO_MEMBER_TYPE_EVENT", BL_DO_MEMBER_TYPE_EVENT, 4u, std::is_same_v<decltype(BL_DO_MEMBER_TYPE_EVENT), int>},
    {"BL_DO_MEMBER_TYPE_DOREF_MEMBER", BL_DO_MEMBER_TYPE_DOREF_MEMBER, 5u, std::is_same_v<decltype(BL_DO_MEMBER_TYPE_DOREF_MEMBER), int>},
    {"BL_DO_MEMBER_TYPE_DOREF_OBJECT", BL_DO_MEMBER_TYPE_DOREF_OBJECT, 6u, std::is_same_v<decltype(BL_DO_MEMBER_TYPE_DOREF_OBJECT), int>},
    {"BL_DO_MEMBER_TYPE_BINDING_ERROR", BL_DO_MEMBER_TYPE_BINDING_ERROR, 7u, std::is_same_v<decltype(BL_DO_MEMBER_TYPE_BINDING_ERROR), int>},
    {"BL_DO_DETAIL_TYPE_INVALID", BL_DO_DETAIL_TYPE_INVALID, 0u, std::is_same_v<decltype(BL_DO_DETAIL_TYPE_INVALID), int>},
    {"BL_DO_DETAIL_TYPE_VALUE", BL_DO_DETAIL_TYPE_VALUE, 1u, std::is_same_v<decltype(BL_DO_DETAIL_TYPE_VALUE), int>},
    {"BL_DO_DETAIL_TYPE_FUNCTION_CALL", BL_DO_DETAIL_TYPE_FUNCTION_CALL, 2u, std::is_same_v<decltype(BL_DO_DETAIL_TYPE_FUNCTION_CALL), int>},
    {"BL_DO_DETAIL_TYPE_FUNCTION_RETURN", BL_DO_DETAIL_TYPE_FUNCTION_RETURN, 3u, std::is_same_v<decltype(BL_DO_DETAIL_TYPE_FUNCTION_RETURN), int>},
    {"BL_DO_DETAIL_TYPE_FUNCTION_DEFAULTS", BL_DO_DETAIL_TYPE_FUNCTION_DEFAULTS, 4u, std::is_same_v<decltype(BL_DO_DETAIL_TYPE_FUNCTION_DEFAULTS), int>},
    {"BL_DO_DETAIL_TYPE_SUBSCRIPTION_STATE", BL_DO_DETAIL_TYPE_SUBSCRIPTION_STATE, 5u, std::is_same_v<decltype(BL_DO_DETAIL_TYPE_SUBSCRIPTION_STATE), int>},
    {"BL_DO_DETAIL_TYPE_ANNOUNCEMENT_STATE", BL_DO_DETAIL_TYPE_ANNOUNCEMENT_STATE, 6u, std::is_same_v<decltype(BL_DO_DETAIL_TYPE_ANNOUNCEMENT_STATE), int>},
    {"BL_DO_DETAIL_TYPE_REFERENCE_PATH", BL_DO_DETAIL_TYPE_REFERENCE_PATH, 7u, std::is_same_v<decltype(BL_DO_DETAIL_TYPE_REFERENCE_PATH), int>},
    {"BL_DO_DETAIL_TYPE_BINDING_ERROR", BL_DO_DETAIL_TYPE_BINDING_ERROR, 8u, std::is_same_v<decltype(BL_DO_DETAIL_TYPE_BINDING_ERROR), int>},
    // LIN
    {"LIN_SLEEP_WAS_AWAKE", LIN_SLEEP_WAS_AWAKE, 1u, std::is_same_v<decltype(LIN_SLEEP_WAS_AWAKE), int>},
    {"LIN_SLEEP_IS_AWAKE", LIN_SLEEP_IS_AWAKE, 2u, std::is_same_v<decltype(LIN_SLEEP_IS_AWAKE), int>},
    {"LIN_SLEEP_EXTERNAL", LIN_SLEEP_EXTERNAL, 4u, std::is_same_v<decltype(LIN_SLEEP_EXTERNAL), int>},
    // System variable
    {"BL_SYSVAR_TYPE_DOUBLE", BL_SYSVAR_TYPE_DOUBLE, 1u, std::is_same_v<decltype(BL_SYSVAR_TYPE_DOUBLE), int>},
    {"BL_SYSVAR_TYPE_LONG", BL_SYSVAR_TYPE_LONG, 2u, std::is_same_v<decltype(BL_SYSVAR_TYPE_LONG), int>},
    {"BL_SYSVAR_TYPE_STRING", BL_SYSVAR_TYPE_STRING, 3u, std::is_same_v<decltype(BL_SYSVAR_TYPE_STRING), int>},
    {"BL_SYSVAR_TYPE_DOUBLEARRAY", BL_SYSVAR_TYPE_DOUBLEARRAY, 4u, std::is_same_v<decltype(BL_SYSVAR_TYPE_DOUBLEARRAY), int>},
    {"BL_SYSVAR_TYPE_LONGARRAY", BL_SYSVAR_TYPE_LONGARRAY, 5u, std::is_same_v<decltype(BL_SYSVAR_TYPE_LONGARRAY), int>},
    {"BL_SYSVAR_TYPE_LONGLONG", BL_SYSVAR_TYPE_LONGLONG, 6u, std::is_same_v<decltype(BL_SYSVAR_TYPE_LONGLONG), int>},
    {"BL_SYSVAR_TYPE_BYTEARRAY", BL_SYSVAR_TYPE_BYTEARRAY, 7u, std::is_same_v<decltype(BL_SYSVAR_TYPE_BYTEARRAY), int>},
    // App text
    {"BL_APPTEXT_MEASUREMENTCOMMENT", BL_APPTEXT_MEASUREMENTCOMMENT, 0u, std::is_same_v<decltype(BL_APPTEXT_MEASUREMENTCOMMENT), int>},
    {"BL_APPTEXT_DBCHANNELINFO", BL_APPTEXT_DBCHANNELINFO, 1u, std::is_same_v<decltype(BL_APPTEXT_DBCHANNELINFO), int>},
    {"BL_APPTEXT_METADATA", BL_APPTEXT_METADATA, 2u, std::is_same_v<decltype(BL_APPTEXT_METADATA), int>},
    {"BL_APPTEXT_ATTACHMENT", BL_APPTEXT_ATTACHMENT, 3u, std::is_same_v<decltype(BL_APPTEXT_ATTACHMENT), int>},
    {"BL_APPTEXT_TRACELINE", BL_APPTEXT_TRACELINE, 4u, std::is_same_v<decltype(BL_APPTEXT_TRACELINE), int>},
    {"APPTEXT_TRACELINE_SOURCE_WRITETOLOG", APPTEXT_TRACELINE_SOURCE_WRITETOLOG, 0u, std::is_same_v<decltype(APPTEXT_TRACELINE_SOURCE_WRITETOLOG), int>},
    {"APPTEXT_TRACELINE_SOURCE_TIMER", APPTEXT_TRACELINE_SOURCE_TIMER, 1u, std::is_same_v<decltype(APPTEXT_TRACELINE_SOURCE_TIMER), int>},
    {"APPTEXT_TRACELINE_SOURCE_WRITETOX", APPTEXT_TRACELINE_SOURCE_WRITETOX, 2u, std::is_same_v<decltype(APPTEXT_TRACELINE_SOURCE_WRITETOX), int>},
    {"APPTEXT_TRACELINE_SOURCE_NODELAYER", APPTEXT_TRACELINE_SOURCE_NODELAYER, 3u, std::is_same_v<decltype(APPTEXT_TRACELINE_SOURCE_NODELAYER), int>},
    {"APPTEXT_TRACELINE_SOURCE_CAPLONBOARD", APPTEXT_TRACELINE_SOURCE_CAPLONBOARD, 4u, std::is_same_v<decltype(APPTEXT_TRACELINE_SOURCE_CAPLONBOARD), int>},
    // Application ids
    {"BL_APPID_UNKNOWN", BL_APPID_UNKNOWN, 0u, std::is_same_v<decltype(BL_APPID_UNKNOWN), int>},
    {"BL_APPID_CANALYZER", BL_APPID_CANALYZER, 1u, std::is_same_v<decltype(BL_APPID_CANALYZER), int>},
    {"BL_APPID_CANOE", BL_APPID_CANOE, 2u, std::is_same_v<decltype(BL_APPID_CANOE), int>},
    {"BL_APPID_CANSTRESS", BL_APPID_CANSTRESS, 3u, std::is_same_v<decltype(BL_APPID_CANSTRESS), int>},
    {"BL_APPID_CANLOG", BL_APPID_CANLOG, 4u, std::is_same_v<decltype(BL_APPID_CANLOG), int>},
    {"BL_APPID_CANAPE", BL_APPID_CANAPE, 5u, std::is_same_v<decltype(BL_APPID_CANAPE), int>},
    {"BL_APPID_CANCASEXLLOG", BL_APPID_CANCASEXLLOG, 6u, std::is_same_v<decltype(BL_APPID_CANCASEXLLOG), int>},
    {"BL_APPID_VLCONFIG", BL_APPID_VLCONFIG, 7u, std::is_same_v<decltype(BL_APPID_VLCONFIG), int>},
    {"BL_APPID_PORSCHELOGGER", BL_APPID_PORSCHELOGGER, 200u, std::is_same_v<decltype(BL_APPID_PORSCHELOGGER), int>},
    {"BL_APPID_CAETECLOGGER", BL_APPID_CAETECLOGGER, 201u, std::is_same_v<decltype(BL_APPID_CAETECLOGGER), int>},
    {"BL_APPID_VECTORNETWORKSIMULATOR", BL_APPID_VECTORNETWORKSIMULATOR, 202u, std::is_same_v<decltype(BL_APPID_VECTORNETWORKSIMULATOR), int>},
    {"BL_APPID_IPETRONIKLOGGER", BL_APPID_IPETRONIKLOGGER, 203u, std::is_same_v<decltype(BL_APPID_IPETRONIKLOGGER), int>},
    {"BL_APPID_RT_RK", BL_APPID_RT_RK, 204u, std::is_same_v<decltype(BL_APPID_RT_RK), int>},
    {"BL_APPID_PIKETEC", BL_APPID_PIKETEC, 205u, std::is_same_v<decltype(BL_APPID_PIKETEC), int>},
    {"BL_APPID_SPARKS", BL_APPID_SPARKS, 206u, std::is_same_v<decltype(BL_APPID_SPARKS), int>},
    {"BL_APPID_TOYOTA", BL_APPID_TOYOTA, 207u, std::is_same_v<decltype(BL_APPID_TOYOTA), int>},
    {"BL_APPID_GEELY", BL_APPID_GEELY, 208u, std::is_same_v<decltype(BL_APPID_GEELY), int>},
    {"BL_APPID_ESR", BL_APPID_ESR, 209u, std::is_same_v<decltype(BL_APPID_ESR), int>},
    {"BL_APPID_VIGEM", BL_APPID_VIGEM, 210u, std::is_same_v<decltype(BL_APPID_VIGEM), int>},
    {"BL_APPID_X2E", BL_APPID_X2E, 211u, std::is_same_v<decltype(BL_APPID_X2E), int>},
    {"BL_APPID_CONTINENTAL", BL_APPID_CONTINENTAL, 212u, std::is_same_v<decltype(BL_APPID_CONTINENTAL), int>},
    {"BL_APPID_HYUNDAI_KIA", BL_APPID_HYUNDAI_KIA, 213u, std::is_same_v<decltype(BL_APPID_HYUNDAI_KIA), int>},
    {"BL_APPID_IAV", BL_APPID_IAV, 214u, std::is_same_v<decltype(BL_APPID_IAV), int>},
    {"BL_APPID_DAIMLERTRUCK", BL_APPID_DAIMLERTRUCK, 215u, std::is_same_v<decltype(BL_APPID_DAIMLERTRUCK), int>},
    {"BL_APPID_MINEBEAMITSUMI", BL_APPID_MINEBEAMITSUMI, 216u, std::is_same_v<decltype(BL_APPID_MINEBEAMITSUMI), int>},
    {"BL_APPID_MERCEDESBENZ", BL_APPID_MERCEDESBENZ, 217u, std::is_same_v<decltype(BL_APPID_MERCEDESBENZ), int>},
    {"BL_APPID_MONARCH_TRACTOR", BL_APPID_MONARCH_TRACTOR, 218u, std::is_same_v<decltype(BL_APPID_MONARCH_TRACTOR), int>},
    {"BL_APPID_TTTECH", BL_APPID_TTTECH, 219u, std::is_same_v<decltype(BL_APPID_TTTECH), int>},
    {"BL_APPID_DSA", BL_APPID_DSA, 220u, std::is_same_v<decltype(BL_APPID_DSA), int>},
    {"BL_APPID_ETAS", BL_APPID_ETAS, 221u, std::is_same_v<decltype(BL_APPID_ETAS), int>},
    {"BL_APPID_ACTBLUE_FRANCE", BL_APPID_ACTBLUE_FRANCE, 222u, std::is_same_v<decltype(BL_APPID_ACTBLUE_FRANCE), int>},
    {"BL_APPID_INSTA_AUTOMATION", BL_APPID_INSTA_AUTOMATION, 223u, std::is_same_v<decltype(BL_APPID_INSTA_AUTOMATION), int>},
    {"BL_APPID_FEVSYS", BL_APPID_FEVSYS, 224u, std::is_same_v<decltype(BL_APPID_FEVSYS), int>},
    {"BL_APPID_CARIAD", BL_APPID_CARIAD, 225u, std::is_same_v<decltype(BL_APPID_CARIAD), int>},
    {"BL_APPID_LG_ELECTRONICS", BL_APPID_LG_ELECTRONICS, 226u, std::is_same_v<decltype(BL_APPID_LG_ELECTRONICS), int>},
    {"BL_APPID_ZF", BL_APPID_ZF, 227u, std::is_same_v<decltype(BL_APPID_ZF), int>},
    {"BL_APPID_VITESCO", BL_APPID_VITESCO, 228u, std::is_same_v<decltype(BL_APPID_VITESCO), int>},
    {"BL_APPID_PMX_ENGINEERING_GMBH", BL_APPID_PMX_ENGINEERING_GMBH, 229u, std::is_same_v<decltype(BL_APPID_PMX_ENGINEERING_GMBH), int>},
    {"BL_APPID_HONDA", BL_APPID_HONDA, 230u, std::is_same_v<decltype(BL_APPID_HONDA), int>},
    {"BL_APPID_PREH", BL_APPID_PREH, 231u, std::is_same_v<decltype(BL_APPID_PREH), int>},
    // Compression levels
    {"BL_COMPRESSION_NONE", BL_COMPRESSION_NONE, 0u, std::is_same_v<decltype(BL_COMPRESSION_NONE), int>},
    {"BL_COMPRESSION_SPEED", BL_COMPRESSION_SPEED, 1u, std::is_same_v<decltype(BL_COMPRESSION_SPEED), int>},
    {"BL_COMPRESSION_DEFAULT", BL_COMPRESSION_DEFAULT, 6u, std::is_same_v<decltype(BL_COMPRESSION_DEFAULT), int>},
    {"BL_COMPRESSION_MAX", BL_COMPRESSION_MAX, 9u, std::is_same_v<decltype(BL_COMPRESSION_MAX), int>},
    // Driver overrun
    {"BL_OVERRUN_BUSTYPE_CAN", BL_OVERRUN_BUSTYPE_CAN, 1u, std::is_same_v<decltype(BL_OVERRUN_BUSTYPE_CAN), int>},
    {"BL_OVERRUN_BUSTYPE_LIN", BL_OVERRUN_BUSTYPE_LIN, 5u, std::is_same_v<decltype(BL_OVERRUN_BUSTYPE_LIN), int>},
    {"BL_OVERRUN_BUSTYPE_MOST", BL_OVERRUN_BUSTYPE_MOST, 6u, std::is_same_v<decltype(BL_OVERRUN_BUSTYPE_MOST), int>},
    {"BL_OVERRUN_BUSTYPE_FLEXRAY", BL_OVERRUN_BUSTYPE_FLEXRAY, 7u, std::is_same_v<decltype(BL_OVERRUN_BUSTYPE_FLEXRAY), int>},
    {"BL_OVERRUN_BUSTYPE_J1708", BL_OVERRUN_BUSTYPE_J1708, 9u, std::is_same_v<decltype(BL_OVERRUN_BUSTYPE_J1708), int>},
    {"BL_OVERRUN_BUSTYPE_ETHERNET", BL_OVERRUN_BUSTYPE_ETHERNET, 10u, std::is_same_v<decltype(BL_OVERRUN_BUSTYPE_ETHERNET), int>},
    {"BL_OVERRUN_BUSTYPE_WLAN", BL_OVERRUN_BUSTYPE_WLAN, 13u, std::is_same_v<decltype(BL_OVERRUN_BUSTYPE_WLAN), int>},
    {"BL_OVERRUN_BUSTYPE_AFDX", BL_OVERRUN_BUSTYPE_AFDX, 14u, std::is_same_v<decltype(BL_OVERRUN_BUSTYPE_AFDX), int>},
    // Test structure
    {"BL_TESTSTRUCT_TYPE_TM_TESTMODULE", BL_TESTSTRUCT_TYPE_TM_TESTMODULE, 1u, std::is_same_v<decltype(BL_TESTSTRUCT_TYPE_TM_TESTMODULE), int>},
    {"BL_TESTSTRUCT_TYPE_TM_TESTGROUP", BL_TESTSTRUCT_TYPE_TM_TESTGROUP, 2u, std::is_same_v<decltype(BL_TESTSTRUCT_TYPE_TM_TESTGROUP), int>},
    {"BL_TESTSTRUCT_TYPE_TM_TESTCASE", BL_TESTSTRUCT_TYPE_TM_TESTCASE, 3u, std::is_same_v<decltype(BL_TESTSTRUCT_TYPE_TM_TESTCASE), int>},
    {"BL_TESTSTRUCT_TYPE_TESTCONFIGURATION", BL_TESTSTRUCT_TYPE_TESTCONFIGURATION, 8u, std::is_same_v<decltype(BL_TESTSTRUCT_TYPE_TESTCONFIGURATION), int>},
    {"BL_TESTSTRUCT_TYPE_TESTUNIT", BL_TESTSTRUCT_TYPE_TESTUNIT, 9u, std::is_same_v<decltype(BL_TESTSTRUCT_TYPE_TESTUNIT), int>},
    {"BL_TESTSTRUCT_TYPE_TESTGROUP", BL_TESTSTRUCT_TYPE_TESTGROUP, 10u, std::is_same_v<decltype(BL_TESTSTRUCT_TYPE_TESTGROUP), int>},
    {"BL_TESTSTRUCT_TYPE_TESTFIXTURE", BL_TESTSTRUCT_TYPE_TESTFIXTURE, 11u, std::is_same_v<decltype(BL_TESTSTRUCT_TYPE_TESTFIXTURE), int>},
    {"BL_TESTSTRUCT_TYPE_TESTSEQUENCE", BL_TESTSTRUCT_TYPE_TESTSEQUENCE, 12u, std::is_same_v<decltype(BL_TESTSTRUCT_TYPE_TESTSEQUENCE), int>},
    {"BL_TESTSTRUCT_TYPE_TESTSEQUENCELIST", BL_TESTSTRUCT_TYPE_TESTSEQUENCELIST, 13u, std::is_same_v<decltype(BL_TESTSTRUCT_TYPE_TESTSEQUENCELIST), int>},
    {"BL_TESTSTRUCT_TYPE_TESTCASE", BL_TESTSTRUCT_TYPE_TESTCASE, 14u, std::is_same_v<decltype(BL_TESTSTRUCT_TYPE_TESTCASE), int>},
    {"BL_TESTSTRUCT_TYPE_TESTCASELIST", BL_TESTSTRUCT_TYPE_TESTCASELIST, 15u, std::is_same_v<decltype(BL_TESTSTRUCT_TYPE_TESTCASELIST), int>},
    {"BL_TESTSTRUCT_ACTION_BEGIN", BL_TESTSTRUCT_ACTION_BEGIN, 1u, std::is_same_v<decltype(BL_TESTSTRUCT_ACTION_BEGIN), int>},
    {"BL_TESTSTRUCT_ACTION_END", BL_TESTSTRUCT_ACTION_END, 2u, std::is_same_v<decltype(BL_TESTSTRUCT_ACTION_END), int>},
    {"BL_TESTSTRUCT_ACTION_ABORT", BL_TESTSTRUCT_ACTION_ABORT, 3u, std::is_same_v<decltype(BL_TESTSTRUCT_ACTION_ABORT), int>},
    {"BL_TESTSTRUCT_VERDICT_UNDEFINED", BL_TESTSTRUCT_VERDICT_UNDEFINED, 0u, std::is_same_v<decltype(BL_TESTSTRUCT_VERDICT_UNDEFINED), int>},
    {"BL_TESTSTRUCT_VERDICT_NONE", BL_TESTSTRUCT_VERDICT_NONE, 1u, std::is_same_v<decltype(BL_TESTSTRUCT_VERDICT_NONE), int>},
    {"BL_TESTSTRUCT_VERDICT_PASSED", BL_TESTSTRUCT_VERDICT_PASSED, 2u, std::is_same_v<decltype(BL_TESTSTRUCT_VERDICT_PASSED), int>},
    {"BL_TESTSTRUCT_VERDICT_INCONCLUSIVE", BL_TESTSTRUCT_VERDICT_INCONCLUSIVE, 3u, std::is_same_v<decltype(BL_TESTSTRUCT_VERDICT_INCONCLUSIVE), int>},
    {"BL_TESTSTRUCT_VERDICT_FAILED", BL_TESTSTRUCT_VERDICT_FAILED, 4u, std::is_same_v<decltype(BL_TESTSTRUCT_VERDICT_FAILED), int>},
    {"BL_TESTSTRUCT_VERDICT_ERRORINTESTSYSTEM", BL_TESTSTRUCT_VERDICT_ERRORINTESTSYSTEM, 5u, std::is_same_v<decltype(BL_TESTSTRUCT_VERDICT_ERRORINTESTSYSTEM), int>},
    // Trigger condition
    {"BL_TC_STATUS_UNKNOWN", BL_TC_STATUS_UNKNOWN, 0u, std::is_same_v<decltype(BL_TC_STATUS_UNKNOWN), int>},
    {"BL_TC_STATUS_START", BL_TC_STATUS_START, 1u, std::is_same_v<decltype(BL_TC_STATUS_START), int>},
    {"BL_TC_STATUS_STOP", BL_TC_STATUS_STOP, 2u, std::is_same_v<decltype(BL_TC_STATUS_STOP), int>},
    {"BL_TC_STATUS_STARTSTOP", BL_TC_STATUS_STARTSTOP, 3u, std::is_same_v<decltype(BL_TC_STATUS_STARTSTOP), int>},
};

}  // namespace

TEST(CabiConstants, EveryValue) {
  for (const constant_row& row : constants) {
    EXPECT_EQ(row.header_value, row.expected) << row.name;
    EXPECT_TRUE(row.int_typed) << row.name;
  }
#if !defined(_WIN32)
  EXPECT_EQ(SYSTEMTIME_DEFINED_FOR_LINUX, 1);
#endif
}

// The invalid handle is the pointer with every bit set, on every target.
TEST(CabiConstants, InvalidHandleAllOnes) {
  EXPECT_EQ(reinterpret_cast<std::uintptr_t>(BLINVALID_HANDLE_VALUE), UINTPTR_MAX);
  EXPECT_EQ(sizeof(BLINVALID_HANDLE_VALUE), sizeof(void*));
}

// The types of the constants that are not int: GENERIC_* are long off
// Windows (the header's own, 8 bytes on 64-bit Linux); on Windows they come
// from the Windows SDK, GENERIC_READ unsigned long and the other three long.
// The invalid handle is a void*. The section-A constants are int (EveryValue).
TEST(CabiConstants, Types) {
#if defined(_WIN32)
  static_assert(std::is_same_v<decltype(GENERIC_READ), unsigned long>);
#else
  static_assert(std::is_same_v<decltype(GENERIC_READ), long>);
  static_assert(std::is_same_v<decltype(SYSTEMTIME_DEFINED_FOR_LINUX), int>);
#endif
  static_assert(std::is_same_v<decltype(GENERIC_WRITE), long>);
  static_assert(std::is_same_v<decltype(GENERIC_EXECUTE), long>);
  static_assert(std::is_same_v<decltype(GENERIC_ALL), long>);
  static_assert(std::is_same_v<decltype(BLINVALID_HANDLE_VALUE), void*>);
  // Not an lvalue and not an enumerator: a prvalue int.
  static_assert(std::is_same_v<decltype((BL_OBJ_TYPE_CAN_MESSAGE)), int>);
  EXPECT_EQ(sizeof(GENERIC_READ), sizeof(long));
}
