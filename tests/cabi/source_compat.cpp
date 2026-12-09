/* Source compatibility of the binlog-compatible C header, in C++.
 *
 * Written as a program for the reference library's C interface would be,
 * spelling every constant, type name, function-like macro and function the
 * header provides so far, the Ex2 callback interfaces included; the
 * structures of the object types are spelled by the layout tests. The
 * target compiles this file only, and is never linked or run: compiling it
 * is the test. Like such a program, it does not define
 * NOMINMAX or WIN32_LEAN_AND_MEAN before the header includes <windows.h>.
 */
#if defined(NOMINMAX) || defined(WIN32_LEAN_AND_MEAN)
#error "the source-compatibility test must compile as a binlog user does"
#endif

#include <blfx/binlog_compat.h>

#include <cstddef>
#include <cstdint>
#include <type_traits>

void blfx_source_compat_cpp();

/* Every integer constant, as a binlog user might collect them. */
extern const unsigned long long blfx_source_compat_cpp_constants[];
const unsigned long long blfx_source_compat_cpp_constants[] = {
    BL_MAJOR_NUMBER,
    BL_MINOR_NUMBER,
    BL_BUILD_NUMBER,
    BL_PATCH_NUMBER,
    GENERIC_READ,
    GENERIC_WRITE,
    GENERIC_EXECUTE,
    GENERIC_ALL,
    BL_FLUSH_STREAM,
    BL_FLUSH_FILE,
    BL_WRITE_OPTION_IMMEDIATE_STREAM_COMMIT,
    BL_OBJ_SIGNATURE,
    BL_OBJ_TYPE_UNKNOWN,
    BL_OBJ_TYPE_CAN_MESSAGE,
    BL_OBJ_TYPE_CAN_ERROR,
    BL_OBJ_TYPE_CAN_OVERLOAD,
    BL_OBJ_TYPE_CAN_STATISTIC,
    BL_OBJ_TYPE_APP_TRIGGER,
    BL_OBJ_TYPE_ENV_INTEGER,
    BL_OBJ_TYPE_ENV_DOUBLE,
    BL_OBJ_TYPE_ENV_STRING,
    BL_OBJ_TYPE_ENV_DATA,
    BL_OBJ_TYPE_LOG_CONTAINER,
    BL_OBJ_TYPE_LIN_MESSAGE,
    BL_OBJ_TYPE_LIN_CRC_ERROR,
    BL_OBJ_TYPE_LIN_DLC_INFO,
    BL_OBJ_TYPE_LIN_RCV_ERROR,
    BL_OBJ_TYPE_LIN_SND_ERROR,
    BL_OBJ_TYPE_LIN_SLV_TIMEOUT,
    BL_OBJ_TYPE_LIN_SCHED_MODCH,
    BL_OBJ_TYPE_LIN_SYN_ERROR,
    BL_OBJ_TYPE_LIN_BAUDRATE,
    BL_OBJ_TYPE_LIN_SLEEP,
    BL_OBJ_TYPE_LIN_WAKEUP,
    BL_OBJ_TYPE_MOST_SPY,
    BL_OBJ_TYPE_MOST_CTRL,
    BL_OBJ_TYPE_MOST_LIGHTLOCK,
    BL_OBJ_TYPE_MOST_STATISTIC,
    BL_OBJ_TYPE_reserved_1,
    BL_OBJ_TYPE_reserved_2,
    BL_OBJ_TYPE_reserved_3,
    BL_OBJ_TYPE_FLEXRAY_DATA,
    BL_OBJ_TYPE_FLEXRAY_SYNC,
    BL_OBJ_TYPE_CAN_DRIVER_ERROR,
    BL_OBJ_TYPE_MOST_PKT,
    BL_OBJ_TYPE_MOST_PKT2,
    BL_OBJ_TYPE_MOST_HWMODE,
    BL_OBJ_TYPE_MOST_REG,
    BL_OBJ_TYPE_MOST_GENREG,
    BL_OBJ_TYPE_MOST_NETSTATE,
    BL_OBJ_TYPE_MOST_DATALOST,
    BL_OBJ_TYPE_MOST_TRIGGER,
    BL_OBJ_TYPE_FLEXRAY_CYCLE,
    BL_OBJ_TYPE_FLEXRAY_MESSAGE,
    BL_OBJ_TYPE_LIN_CHECKSUM_INFO,
    BL_OBJ_TYPE_LIN_SPIKE_EVENT,
    BL_OBJ_TYPE_CAN_DRIVER_SYNC,
    BL_OBJ_TYPE_FLEXRAY_STATUS,
    BL_OBJ_TYPE_GPS_EVENT,
    BL_OBJ_TYPE_FR_ERROR,
    BL_OBJ_TYPE_FR_STATUS,
    BL_OBJ_TYPE_FR_STARTCYCLE,
    BL_OBJ_TYPE_FR_RCVMESSAGE,
    BL_OBJ_TYPE_REALTIMECLOCK,
    BL_OBJ_TYPE_AVAILABLE2,
    BL_OBJ_TYPE_AVAILABLE3,
    BL_OBJ_TYPE_LIN_STATISTIC,
    BL_OBJ_TYPE_J1708_MESSAGE,
    BL_OBJ_TYPE_J1708_VIRTUAL_MSG,
    BL_OBJ_TYPE_LIN_MESSAGE2,
    BL_OBJ_TYPE_LIN_SND_ERROR2,
    BL_OBJ_TYPE_LIN_SYN_ERROR2,
    BL_OBJ_TYPE_LIN_CRC_ERROR2,
    BL_OBJ_TYPE_LIN_RCV_ERROR2,
    BL_OBJ_TYPE_LIN_WAKEUP2,
    BL_OBJ_TYPE_LIN_SPIKE_EVENT2,
    BL_OBJ_TYPE_LIN_LONG_DOM_SIG,
    BL_OBJ_TYPE_APP_TEXT,
    BL_OBJ_TYPE_FR_RCVMESSAGE_EX,
    BL_OBJ_TYPE_MOST_STATISTICEX,
    BL_OBJ_TYPE_MOST_TXLIGHT,
    BL_OBJ_TYPE_MOST_ALLOCTAB,
    BL_OBJ_TYPE_MOST_STRESS,
    BL_OBJ_TYPE_ETHERNET_FRAME,
    BL_OBJ_TYPE_SYS_VARIABLE,
    BL_OBJ_TYPE_CAN_ERROR_EXT,
    BL_OBJ_TYPE_CAN_DRIVER_ERROR_EXT,
    BL_OBJ_TYPE_LIN_LONG_DOM_SIG2,
    BL_OBJ_TYPE_MOST_150_MESSAGE,
    BL_OBJ_TYPE_MOST_150_PKT,
    BL_OBJ_TYPE_MOST_ETHERNET_PKT,
    BL_OBJ_TYPE_MOST_150_MESSAGE_FRAGMENT,
    BL_OBJ_TYPE_MOST_150_PKT_FRAGMENT,
    BL_OBJ_TYPE_MOST_ETHERNET_PKT_FRAGMENT,
    BL_OBJ_TYPE_MOST_SYSTEM_EVENT,
    BL_OBJ_TYPE_MOST_150_ALLOCTAB,
    BL_OBJ_TYPE_MOST_50_MESSAGE,
    BL_OBJ_TYPE_MOST_50_PKT,
    BL_OBJ_TYPE_CAN_MESSAGE2,
    BL_OBJ_TYPE_LIN_UNEXPECTED_WAKEUP,
    BL_OBJ_TYPE_LIN_SHORT_OR_SLOW_RESPONSE,
    BL_OBJ_TYPE_LIN_DISTURBANCE_EVENT,
    BL_OBJ_TYPE_SERIAL_EVENT,
    BL_OBJ_TYPE_OVERRUN_ERROR,
    BL_OBJ_TYPE_EVENT_COMMENT,
    BL_OBJ_TYPE_WLAN_FRAME,
    BL_OBJ_TYPE_WLAN_STATISTIC,
    BL_OBJ_TYPE_MOST_ECL,
    BL_OBJ_TYPE_GLOBAL_MARKER,
    BL_OBJ_TYPE_AFDX_FRAME,
    BL_OBJ_TYPE_AFDX_STATISTIC,
    BL_OBJ_TYPE_KLINE_STATUSEVENT,
    BL_OBJ_TYPE_CAN_FD_MESSAGE,
    BL_OBJ_TYPE_CAN_FD_MESSAGE_64,
    BL_OBJ_TYPE_ETHERNET_RX_ERROR,
    BL_OBJ_TYPE_ETHERNET_STATUS,
    BL_OBJ_TYPE_CAN_FD_ERROR_64,
    BL_OBJ_TYPE_LIN_SHORT_OR_SLOW_RESPONSE2,
    BL_OBJ_TYPE_AFDX_STATUS,
    BL_OBJ_TYPE_AFDX_BUS_STATISTIC,
    BL_OBJ_TYPE_VIDEOSYNC,
    BL_OBJ_TYPE_AFDX_ERROR_EVENT,
    BL_OBJ_TYPE_A429_ERROR,
    BL_OBJ_TYPE_A429_STATUS,
    BL_OBJ_TYPE_A429_BUS_STATISTIC,
    BL_OBJ_TYPE_A429_MESSAGE,
    BL_OBJ_TYPE_ETHERNET_STATISTIC,
    BL_OBJ_TYPE_reserved_4,
    BL_OBJ_TYPE_reserved_5,
    BL_OBJ_TYPE_reserved_6,
    BL_OBJ_TYPE_TEST_STRUCTURE,
    BL_OBJ_TYPE_DIAG_REQUEST_INTERPRETATION,
    BL_OBJ_TYPE_ETHERNET_FRAME_EX,
    BL_OBJ_TYPE_ETHERNET_FRAME_FORWARDED,
    BL_OBJ_TYPE_ETHERNET_ERROR_EX,
    BL_OBJ_TYPE_ETHERNET_ERROR_FORWARDED,
    BL_OBJ_TYPE_FUNCTION_BUS,
    BL_OBJ_TYPE_COMMUNICATION_OBJECT,
    BL_OBJ_TYPE_DATA_LOST_BEGIN,
    BL_OBJ_TYPE_DATA_LOST_END,
    BL_OBJ_TYPE_WATER_MARK_EVENT,
    BL_OBJ_TYPE_TRIGGER_CONDITION,
    BL_OBJ_TYPE_CAN_SETTING_CHANGED,
    BL_OBJ_TYPE_DISTRIBUTED_OBJECT_MEMBER,
    BL_OBJ_TYPE_ATTRIBUTE_EVENT,
    BL_OBJ_TYPE_DISTRIBUTED_OBJECT_CHANGE,
    BL_OBJ_TYPE_ETHERNET_PHY_STATE,
    BL_OBJ_TYPE_MACSEC_STATUS,
    BL_OBJ_TYPE_reserved_7,
    BL_OBJ_TYPE_10BASET1S_STATUS,
    BL_OBJ_TYPE_10BASET1S_STATISTIC,
    BL_OBJ_TYPE_TUNNEL_PROTOCOL_DECODER_EVENT,
    BL_OBJ_TYPE_CAN_XL_CHANNEL_FRAME,
    BL_OBJ_TYPE_CAN_XL_CHANNEL_ERRORFRAME,
    BL_OBJ_TYPE_10BASET1S_CYCLESTATISTIC,
    BL_BUS_TYPE_INVALID,
    BL_BUS_TYPE_CAN,
    BL_BUS_TYPE_LIN,
    BL_BUS_TYPE_MOST,
    BL_BUS_TYPE_FLEXRAY,
    BL_BUS_TYPE_J1708,
    BL_BUS_TYPE_ETHERNET,
    BL_BUS_TYPE_WLAN,
    BL_BUS_TYPE_AFDX,
    BL_BUS_TYPE_KLINE,
    BL_BUS_TYPE_A429,
    BL_OBJ_FLAG_TIME_TEN_MICS,
    BL_OBJ_FLAG_TIME_ONE_NANS,
    BL_OBJ_TIMESTAMPSTATUS_FLAG_ORIG,
    BL_OBJ_TIMESTAMPSTATUS_FLAG_SWHW,
    BL_OBJ_TIMESTAMPSTATUS_FLAG_USER,
    BL_HWSYNC_FLAGS_TX,
    BL_HWSYNC_FLAGS_RX,
    BL_HWSYNC_FLAGS_RX_THIS,
    BL_SERIAL_TYPE_KLINE_EVENT,
    BL_SERIAL_TYPE_DIAG_REQUEST,
    BL_SERIAL_TYPE_SINGLE_BYTE,
    BL_SERIAL_TYPE_COMPACT_BYTES,
    BL_KLINE_TYPE_TOECU,
    BL_KLINE_TYPE_MASK,
    BL_AFDX_ERRORTEXT_LEN,
    BL_A429_ERRORTEXT_LEN,
    BL_TRIGGER_FLAG_SINGLE_TRIGGER,
    BL_TRIGGER_FLAG_LOGGING_START,
    BL_TRIGGER_FLAG_LOGGING_STOP,
    BL_CO_TYPE_UNDEFINED,
    BL_CO_TYPE_SIGNAL,
    BL_CO_TYPE_SERVICE_FUNCTION,
    BL_CO_TYPE_STATE,
    BL_FB_TYPE_UNDEFINED,
    BL_FB_TYPE_SIGNAL,
    BL_FB_TYPE_SERVICE_FUNCTION,
    BL_FB_TYPE_STATE,
    BL_WM_QS_STATUS_NORMAL,
    BL_WM_QS_STATUS_EMERGENCY,
    BL_WM_QS_STATUS_LOST_DATA,
    BL_DL_QI_RT_QUEUE,
    BL_DL_QI_ANLYZ_QUEUE,
    BL_DL_QI_RT_AND_ANLYZ_QUEUE,
    BL_DO_MEMBER_TYPE_INVALID,
    BL_DO_MEMBER_TYPE_DATA,
    BL_DO_MEMBER_TYPE_METHOD,
    BL_DO_MEMBER_TYPE_FIELD,
    BL_DO_MEMBER_TYPE_EVENT,
    BL_DO_MEMBER_TYPE_DOREF_MEMBER,
    BL_DO_MEMBER_TYPE_DOREF_OBJECT,
    BL_DO_MEMBER_TYPE_BINDING_ERROR,
    BL_DO_DETAIL_TYPE_INVALID,
    BL_DO_DETAIL_TYPE_VALUE,
    BL_DO_DETAIL_TYPE_FUNCTION_CALL,
    BL_DO_DETAIL_TYPE_FUNCTION_RETURN,
    BL_DO_DETAIL_TYPE_FUNCTION_DEFAULTS,
    BL_DO_DETAIL_TYPE_SUBSCRIPTION_STATE,
    BL_DO_DETAIL_TYPE_ANNOUNCEMENT_STATE,
    BL_DO_DETAIL_TYPE_REFERENCE_PATH,
    BL_DO_DETAIL_TYPE_BINDING_ERROR,
    LIN_SLEEP_WAS_AWAKE,
    LIN_SLEEP_IS_AWAKE,
    LIN_SLEEP_EXTERNAL,
    BL_SYSVAR_TYPE_DOUBLE,
    BL_SYSVAR_TYPE_LONG,
    BL_SYSVAR_TYPE_STRING,
    BL_SYSVAR_TYPE_DOUBLEARRAY,
    BL_SYSVAR_TYPE_LONGARRAY,
    BL_SYSVAR_TYPE_LONGLONG,
    BL_SYSVAR_TYPE_BYTEARRAY,
    BL_APPTEXT_MEASUREMENTCOMMENT,
    BL_APPTEXT_DBCHANNELINFO,
    BL_APPTEXT_METADATA,
    BL_APPTEXT_ATTACHMENT,
    BL_APPTEXT_TRACELINE,
    APPTEXT_TRACELINE_SOURCE_WRITETOLOG,
    APPTEXT_TRACELINE_SOURCE_TIMER,
    APPTEXT_TRACELINE_SOURCE_WRITETOX,
    APPTEXT_TRACELINE_SOURCE_NODELAYER,
    APPTEXT_TRACELINE_SOURCE_CAPLONBOARD,
    BL_APPID_UNKNOWN,
    BL_APPID_CANALYZER,
    BL_APPID_CANOE,
    BL_APPID_CANSTRESS,
    BL_APPID_CANLOG,
    BL_APPID_CANAPE,
    BL_APPID_CANCASEXLLOG,
    BL_APPID_VLCONFIG,
    BL_APPID_PORSCHELOGGER,
    BL_APPID_CAETECLOGGER,
    BL_APPID_VECTORNETWORKSIMULATOR,
    BL_APPID_IPETRONIKLOGGER,
    BL_APPID_RT_RK,
    BL_APPID_PIKETEC,
    BL_APPID_SPARKS,
    BL_APPID_TOYOTA,
    BL_APPID_GEELY,
    BL_APPID_ESR,
    BL_APPID_VIGEM,
    BL_APPID_X2E,
    BL_APPID_CONTINENTAL,
    BL_APPID_HYUNDAI_KIA,
    BL_APPID_IAV,
    BL_APPID_DAIMLERTRUCK,
    BL_APPID_MINEBEAMITSUMI,
    BL_APPID_MERCEDESBENZ,
    BL_APPID_MONARCH_TRACTOR,
    BL_APPID_TTTECH,
    BL_APPID_DSA,
    BL_APPID_ETAS,
    BL_APPID_ACTBLUE_FRANCE,
    BL_APPID_INSTA_AUTOMATION,
    BL_APPID_FEVSYS,
    BL_APPID_CARIAD,
    BL_APPID_LG_ELECTRONICS,
    BL_APPID_ZF,
    BL_APPID_VITESCO,
    BL_APPID_PMX_ENGINEERING_GMBH,
    BL_APPID_HONDA,
    BL_APPID_PREH,
    BL_COMPRESSION_NONE,
    BL_COMPRESSION_SPEED,
    BL_COMPRESSION_DEFAULT,
    BL_COMPRESSION_MAX,
    BL_OVERRUN_BUSTYPE_CAN,
    BL_OVERRUN_BUSTYPE_LIN,
    BL_OVERRUN_BUSTYPE_MOST,
    BL_OVERRUN_BUSTYPE_FLEXRAY,
    BL_OVERRUN_BUSTYPE_J1708,
    BL_OVERRUN_BUSTYPE_ETHERNET,
    BL_OVERRUN_BUSTYPE_WLAN,
    BL_OVERRUN_BUSTYPE_AFDX,
    BL_TESTSTRUCT_TYPE_TM_TESTMODULE,
    BL_TESTSTRUCT_TYPE_TM_TESTGROUP,
    BL_TESTSTRUCT_TYPE_TM_TESTCASE,
    BL_TESTSTRUCT_TYPE_TESTCONFIGURATION,
    BL_TESTSTRUCT_TYPE_TESTUNIT,
    BL_TESTSTRUCT_TYPE_TESTGROUP,
    BL_TESTSTRUCT_TYPE_TESTFIXTURE,
    BL_TESTSTRUCT_TYPE_TESTSEQUENCE,
    BL_TESTSTRUCT_TYPE_TESTSEQUENCELIST,
    BL_TESTSTRUCT_TYPE_TESTCASE,
    BL_TESTSTRUCT_TYPE_TESTCASELIST,
    BL_TESTSTRUCT_ACTION_BEGIN,
    BL_TESTSTRUCT_ACTION_END,
    BL_TESTSTRUCT_ACTION_ABORT,
    BL_TESTSTRUCT_VERDICT_UNDEFINED,
    BL_TESTSTRUCT_VERDICT_NONE,
    BL_TESTSTRUCT_VERDICT_PASSED,
    BL_TESTSTRUCT_VERDICT_INCONCLUSIVE,
    BL_TESTSTRUCT_VERDICT_FAILED,
    BL_TESTSTRUCT_VERDICT_ERRORINTESTSYSTEM,
    BL_TC_STATUS_UNKNOWN,
    BL_TC_STATUS_START,
    BL_TC_STATUS_STOP,
    BL_TC_STATUS_STARTSTOP,
#if !defined(_WIN32)
    SYSTEMTIME_DEFINED_FOR_LINUX,
#endif
};

// The composers and extractors are integer constant expressions: an
// enumerator takes them.
enum {
  blfx_sc_dir = CAN_MSG_DIR(0x88),
  blfx_sc_rtr = CAN_MSG_RTR(0x80),
  blfx_sc_wu = CAN_MSG_WU(0x40),
  blfx_sc_nerr = CAN_MSG_NERR(0x20),
  blfx_sc_can = CAN_MSG_FLAGS(1, 1),
  blfx_sc_can_ext = CAN_MSG_FLAGS_EXT(1, 1, 1, 1),
  blfx_sc_edl = CAN_FD_MSG_EDL(1),
  blfx_sc_brs = CAN_FD_MSG_BRS(2),
  blfx_sc_esi = CAN_FD_MSG_ESI(4),
  blfx_sc_fd = CAN_FD_MSG_FLAGS(1, 1, 1),
  blfx_sc_db_version = APPTEXT_DBCHANNELINFO_VERSION(0x010B0302),
  blfx_sc_db_channel = APPTEXT_DBCHANNELINFO_CHANNEL(0x010B0302),
  blfx_sc_db_bustype = APPTEXT_DBCHANNELINFO_BUSTYPE(0x010B0302),
  blfx_sc_db_canfd = APPTEXT_DBCHANNELINFO_CANFD(0x010B0302),
  blfx_sc_db = APPTEXT_DBCHANNELINFO_FLAGS(2, 0x0B, 3, 1),
  blfx_sc_tl_source = APPTEXT_TRACELINE_SOURCE(0x31),
  blfx_sc_tl_show = APPTEXT_TRACELINE_SHOWINTRACE(0x31),
  blfx_sc_tl_text = APPTEXT_TRACELINE_TEXTONLY(0x31),
  blfx_sc_tl = APPTEXT_TRACELINE_FLAGS(1, 1, 1)
};

namespace {

int blfx_sc_progress(void* argument, float progress) {
  (void)argument;
  return progress > 2.0f;
}

// A metadata callback as a binlog user writes one.
int blfx_sc_metadata(const char* data, uint32_t length, uint8_t type, void* context) {
  (void)data;
  (void)type;
  (void)context;
  return length > 0;
}

// The Ex2 callbacks as a binlog user implements them (C++ only).
class blfx_sc_messages : public IBLCallback {
public:
  void OutputMessage(BLMessageType type, BLMessageLevel level, const char* text) override {
    last = type == eAskStop && level == eError && text != nullptr;
  }
  bool last = false;
};

class blfx_sc_events : public IBLCallback2 {
public:
  void OutputMessage(IBLCallback::BLMessageType, IBLCallback::BLMessageLevel, const char*) override {}
  void SignalEvent(BLHANDLE handle, IBLCallback2::BLEvent event) override {
    connected = handle != nullptr && event == eStreamConnected;
  }
  bool connected = false;
};

}  // namespace

// The convention every function has on 32-bit Windows; none elsewhere.
#if defined(_WIN32) && !defined(_WIN64)
#define BLFX_SC_STDCALL __stdcall
#else
#define BLFX_SC_STDCALL
#endif

// The handle type is exactly void* (a binlog user may spell either).
static_assert(std::is_same<BLHANDLE, void*>::value, "BLHANDLE");
static_assert(std::is_same<decltype(&BLCloseHandle), int (BLFX_SC_STDCALL*)(void*)>::value, "BLCloseHandle");

// Each function's exact type: return type, parameter types and constness as
// the reference interface's function types have them (docs/format-notes.md
// §17). The u32 parameters are unsigned int on every target, the buffer size
// is size_t and the seek time and the peeked timestamp are uint64_t. On
// 32-bit Windows every function is __stdcall and the seek's progress
// callback has the default (C) convention, spelled here as a program for the
// reference library spells it, with no keyword (docs/format-notes.md §20;
// BLFX_SC_STDCALL above).
static_assert(std::is_same<decltype(&BLCreateFile), void* (BLFX_SC_STDCALL*)(const char*, unsigned int)>::value, "");
static_assert(std::is_same<decltype(&BLCreateFileW), void* (BLFX_SC_STDCALL*)(const wchar_t*, unsigned int)>::value, "");
static_assert(std::is_same<decltype(&BLCreateFileEx),
                           void* (BLFX_SC_STDCALL*)(const char*, unsigned int, const char*, const char*)>::value,
              "");
static_assert(std::is_same<decltype(&BLCreateFileExW),
                           void* (BLFX_SC_STDCALL*)(const wchar_t*, unsigned int, const wchar_t*, const wchar_t*)>::value,
              "");
static_assert(std::is_same<decltype(&BLWriteObject), int (BLFX_SC_STDCALL*)(void*, VBLObjectHeaderBase*)>::value, "");
static_assert(std::is_same<decltype(&BLPeekObject), int (BLFX_SC_STDCALL*)(void*, VBLObjectHeaderBase*)>::value, "");
static_assert(std::is_same<decltype(&BLSkipObject), int (BLFX_SC_STDCALL*)(void*, VBLObjectHeaderBase*)>::value, "");
static_assert(std::is_same<decltype(&BLReadObject), int (BLFX_SC_STDCALL*)(void*, VBLObjectHeaderBase*)>::value, "");
static_assert(std::is_same<decltype(&BLReadObjectSecure),
                           int (BLFX_SC_STDCALL*)(void*, VBLObjectHeaderBase*, std::size_t)>::value,
              "");
static_assert(std::is_same<decltype(&BLFreeObject), int (BLFX_SC_STDCALL*)(void*, VBLObjectHeaderBase*)>::value, "");
static_assert(std::is_same<decltype(&BLSeekTime),
                           int (BLFX_SC_STDCALL*)(void*, std::uint64_t, void*, int (*)(void*, float), unsigned short)>::value,
              "");
static_assert(std::is_same<decltype(&BLEnumMetadata),
                           int (BLFX_SC_STDCALL*)(void*, BLEnumMetadataCallback, void*)>::value,
              "");
static_assert(std::is_same<BLEnumMetadataCallback, int (*)(const char*, unsigned int, unsigned char, void*)>::value,
              "");
static_assert(std::is_same<decltype(&BLSetApplication),
                           int (BLFX_SC_STDCALL*)(void*, unsigned char, unsigned char, unsigned char, unsigned char)>::value,
              "");
static_assert(std::is_same<decltype(&BLSetWriteOptions), int (BLFX_SC_STDCALL*)(void*, unsigned int, unsigned int)>::value,
              "");
static_assert(std::is_same<decltype(&BLSetMeasurementStartTime), int (BLFX_SC_STDCALL*)(void*, SYSTEMTIME*)>::value, "");
static_assert(std::is_same<decltype(&BLSetMeasurementStartTime2),
                           int (BLFX_SC_STDCALL*)(void*, SYSTEMTIME*, unsigned int, unsigned char, short,
                                                  unsigned char)>::value,
              "");
static_assert(std::is_same<decltype(&BLGetFileStatistics), int (BLFX_SC_STDCALL*)(void*, VBLFileStatistics*)>::value, "");
static_assert(std::is_same<decltype(&BLGetFileStatisticsEx), int (BLFX_SC_STDCALL*)(void*, VBLFileStatisticsEx*)>::value,
              "");
static_assert(std::is_same<decltype(&BLFlushFileBuffers), int (BLFX_SC_STDCALL*)(void*, unsigned int)>::value, "");
static_assert(std::is_same<decltype(&BLSetCommentAttributeString),
                           int (BLFX_SC_STDCALL*)(void*, const wchar_t*, const wchar_t*)>::value,
              "");
static_assert(std::is_same<decltype(&BLWriteMetadata),
                           int (BLFX_SC_STDCALL*)(void*, const char*, unsigned int, unsigned char)>::value,
              "");
static_assert(std::is_same<decltype(&BLGetNumCommentAttributes), int (BLFX_SC_STDCALL*)(void*, unsigned int*)>::value, "");
static_assert(std::is_same<decltype(&BLGetCommentAttributeName),
                           int (BLFX_SC_STDCALL*)(void*, unsigned int, wchar_t*, unsigned int*)>::value,
              "");
static_assert(std::is_same<decltype(&BLGetCommentAttributeString),
                           int (BLFX_SC_STDCALL*)(void*, const wchar_t*, wchar_t*, unsigned int*)>::value,
              "");
static_assert(std::is_same<decltype(&BLPeekTimestamp),
                           int (BLFX_SC_STDCALL*)(void*, const VBLObjectHeaderBase*, std::uint64_t*)>::value,
              "");
static_assert(std::is_same<decltype(&BLCreateFileEx2),
                           void* (BLFX_SC_STDCALL*)(const char*, unsigned int, const char*, const char*, IBLCallback*)>::value,
              "");
static_assert(std::is_same<decltype(&BLCreateFileEx2W),
                           void* (BLFX_SC_STDCALL*)(const wchar_t*, unsigned int, const wchar_t*, const wchar_t*, IBLCallback*)>::value,
              "");
static_assert(std::is_same<decltype(&BLCreateFileEx3W),
                           void* (BLFX_SC_STDCALL*)(const wchar_t*, unsigned int, const wchar_t*, void*, const wchar_t*,
                                                    IBLCallback*)>::value,
              "");

// The function list a 32-bit Windows blfx DLL's exports are made from
// (generated from cmake/cabi_exports.cmake) against the functions the
// header declares (read from the header's text by tests/CMakeLists.txt):
// each name of either is a function, neither names one twice, they hold the
// same names, and those are the 27 above (docs/format-notes.md §20).
#define BLFX_CABI_FUNCTION(name) static_assert(std::is_function<decltype(name)>::value, #name);
#include "blfx_cabi_functions.inc"
#undef BLFX_CABI_FUNCTION
#define BLFX_CABI_DECLARED(name) static_assert(std::is_function<decltype(name)>::value, #name);
#include "blfx_cabi_declared.inc"
#undef BLFX_CABI_DECLARED

namespace blfx_sc_function_list {
#define BLFX_CABI_FUNCTION(name) #name,
constexpr const char* exported[] = {
#include "blfx_cabi_functions.inc"
};
#undef BLFX_CABI_FUNCTION
#define BLFX_CABI_DECLARED(name) #name,
constexpr const char* declared[] = {
#include "blfx_cabi_declared.inc"
};
#undef BLFX_CABI_DECLARED

constexpr bool same_name(const char* a, const char* b) {
  while (*a != '\0' && *a == *b) {
    ++a;
    ++b;
  }
  return *a == *b;
}

template <std::size_t N>
constexpr bool holds(const char* const (&list)[N], const char* name) {
  for (std::size_t i = 0; i < N; ++i) {
    if (same_name(list[i], name)) {
      return true;
    }
  }
  return false;
}

template <std::size_t N, std::size_t M>
constexpr bool holds_all(const char* const (&list)[N], const char* const (&names)[M]) {
  for (std::size_t i = 0; i < M; ++i) {
    if (!holds(list, names[i])) {
      return false;
    }
  }
  return true;
}

template <std::size_t N>
constexpr bool distinct(const char* const (&list)[N]) {
  for (std::size_t i = 0; i < N; ++i) {
    for (std::size_t j = i + 1; j < N; ++j) {
      if (same_name(list[i], list[j])) {
        return false;
      }
    }
  }
  return true;
}

static_assert(distinct(exported), "the function list names no function twice");
static_assert(distinct(declared), "the header declares no function twice");
static_assert(holds_all(exported, declared), "the function list names every function the header declares");
static_assert(holds_all(declared, exported), "the function list names only functions the header declares");
static_assert(sizeof(declared) / sizeof(declared[0]) == 29, "the header declares the 29 functions");
}  // namespace blfx_sc_function_list

// The type names: macros (so const X qualifies the pointee) naming these
// types; BL_PLONGLONG is the platform's int64_t*, long* on Linux and
// long long* on Windows.
#if !defined(BLHANDLE) || !defined(BL_LPBYTE) || !defined(BL_LPSTR) || !defined(BL_LPWSTR) || \
    !defined(BL_PLONGLONG)
#error "the type names are macros"
#endif
static_assert(std::is_same<BL_LPBYTE, unsigned char*>::value, "BL_LPBYTE");
static_assert(std::is_same<BL_LPSTR, char*>::value, "BL_LPSTR");
static_assert(std::is_same<BL_LPWSTR, wchar_t*>::value, "BL_LPWSTR");
// BL_WCHAR, the test structure's text type, is wchar_t unless a program
// defines it first.
#if !defined(BL_WCHAR)
#error "BL_WCHAR is a macro"
#endif
static_assert(std::is_same<BL_WCHAR, wchar_t>::value, "BL_WCHAR");
static_assert(std::is_same<BL_PLONGLONG, std::int64_t*>::value, "BL_PLONGLONG");
#if defined(_WIN32)
static_assert(std::is_same<BL_PLONGLONG, long long*>::value, "BL_PLONGLONG");
#else
static_assert(std::is_same<BL_PLONGLONG, long*>::value, "BL_PLONGLONG");
#endif
static_assert(std::is_same<const BL_PLONGLONG, const std::int64_t*>::value, "const BL_PLONGLONG");
static_assert(std::is_same<const BL_LPSTR, const char*>::value, "const BL_LPSTR");
static_assert(std::is_same<decltype(BLINVALID_HANDLE_VALUE), void*>::value, "BLINVALID_HANDLE_VALUE");

// The system time: eight unsigned short members, the pointer names the
// structure's pointer.
static_assert(std::is_same<decltype(SYSTEMTIME{}.wYear), unsigned short>::value, "wYear");
static_assert(std::is_same<decltype(SYSTEMTIME{}.wMilliseconds), unsigned short>::value, "wMilliseconds");
static_assert(std::is_same<PSYSTEMTIME, SYSTEMTIME*>::value, "PSYSTEMTIME");
static_assert(std::is_same<LPSYSTEMTIME, SYSTEMTIME*>::value, "LPSYSTEMTIME");

void blfx_source_compat_cpp() {
  BLHANDLE handle = BLCreateFile("a.blf", GENERIC_READ);
  BLHANDLE wide = BLCreateFileW(L"a.blf", GENERIC_WRITE);
  BLHANDLE ex = BLCreateFileEx("a.blf", GENERIC_READ, nullptr, nullptr);
  BLHANDLE ex_wide = BLCreateFileExW(L"a.blf", GENERIC_READ, nullptr, nullptr);
  blfx_sc_messages messages;
  blfx_sc_events events;
  BLHANDLE ex2 = BLCreateFileEx2("a.blf", GENERIC_READ, nullptr, nullptr, &messages);
  BLHANDLE ex2_events = BLCreateFileEx2("a.blf", GENERIC_READ, "", "", &events);
  BLHANDLE ex2_wide = BLCreateFileEx2W(L"a.blf", GENERIC_WRITE, nullptr, nullptr, nullptr);
  BLHANDLE ex3_wide = BLCreateFileEx3W(L"a.blf", GENERIC_READ, nullptr, nullptr, nullptr, &events);
  BL_LPBYTE bytes = nullptr;
  BL_LPSTR text = nullptr;
  BL_LPWSTR wide_text = nullptr;
  BL_PLONGLONG longlong = nullptr;
  SYSTEMTIME start;
  PSYSTEMTIME start_p = &start;
  LPSYSTEMTIME start_lp = &start;
  struct _SYSTEMTIME* start_tag = &start;
  VBLObjectHeaderBase base;
  VBLObjectHeader header;
  VBLObjectHeader2 header2;
  VBLVarObjectHeader var_header;
  VBLFileStatistics statistics;
  VBLFileStatisticsEx statistics_ex;
  VBLFileStatisticsEx statistics_ex_zero = {};
  struct VBLObjectHeaderBase_t* base_tag = &base;
  struct VBLObjectHeader_t* header_tag = &header;
  struct VBLObjectHeader2_t* header2_tag = &header2;
  struct VBLVarObjectHeader_t* var_header_tag = &var_header;
  struct VBLFileStatistics_t* statistics_tag = &statistics;
  struct VBLFileStatisticsEx_t* statistics_ex_tag = &statistics_ex;
  // The CAN XL parts' structure tags are members of the outer structure in C++.
  VBLCANXLChannelFrame xl_frame{};
  VBLCANXLChannelErrorFrame xl_error{};
  VBLCANXLChannelFrame_t::VBLCANXLBitTimingDataStatic_t* xl_static = &xl_frame.mStatic;
  VBLCANXLChannelFrame_t::VBLCANXLBitTimingDataDynamic_t* xl_dynamic = &xl_frame.mDynamic;
  VBLCANXLChannelErrorFrame_t::VBLCANXLChannelErrorFrameStatic_t* xl_error_static = &xl_error.mStatic;
  VBLCANXLChannelErrorFrame_t::VBLCANXLChannelErrorFrameDynamic_t* xl_error_dynamic = &xl_error.mDynamic;
  struct VBLCANXLBitTimingData_t* xl_timing = &xl_frame.mStatic.mArbitrationData;
  VBLCANFDMessage64 fd64;
  VBLCANFDExtFrameData* ext = nullptr;
  uint64_t timestamp = 0;
  uint32_t count = 0;
  uint32_t size = 0;
  wchar_t name[32];
  int ok = 0;
  uint8_t flags = CAN_MSG_FLAGS_EXT(CAN_MSG_DIR(1), CAN_MSG_RTR(0), CAN_MSG_WU(0), CAN_MSG_NERR(0));
  uint8_t fd_flags = CAN_FD_MSG_FLAGS(CAN_FD_MSG_EDL(1), CAN_FD_MSG_BRS(1), CAN_FD_MSG_ESI(0));
  uint32_t db = APPTEXT_DBCHANNELINFO_FLAGS(1, BL_BUS_TYPE_CAN, 2, 0);
  uint32_t trace = APPTEXT_TRACELINE_FLAGS(APPTEXT_TRACELINE_SOURCE_TIMER, 1, 0);

  start.wYear = 2021;
  start.wMonth = 3;
  start.wDayOfWeek = 2;
  start.wDay = 9;
  start.wHour = 13;
  start.wMinute = 14;
  start.wSecond = 15;
  start.wMilliseconds = 678;
  base.mSignature = BL_OBJ_SIGNATURE;
  base.mHeaderSize = static_cast<uint16_t>(sizeof(header));
  base.mHeaderVersion = 1;
  base.mObjectSize = 48;
  base.mObjectType = BL_OBJ_TYPE_CAN_MESSAGE;
  header.mBase = base;
  header.mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS;
  header.mClientIndex = 0;
  header.mObjectVersion = 0;
  header.mObjectTimeStamp = 0;
  header2.mBase = base;
  header2.mObjectFlags = BL_OBJ_FLAG_TIME_TEN_MICS;
  header2.mTimeStampStatus = BL_OBJ_TIMESTAMPSTATUS_FLAG_ORIG;
  header2.mReserved1 = 0;
  header2.mObjectVersion = 0;
  header2.mObjectTimeStamp = 0;
  header2.mOriginalTimeStamp = 0;
  var_header.mBase = base;
  var_header.mObjectFlags = 0;
  var_header.mObjectStaticSize = 0;
  var_header.mObjectVersion = 0;
  var_header.mObjectTimeStamp = 0;
  statistics.mStatisticsSize = static_cast<uint32_t>(sizeof(statistics));
  statistics.mApplicationID = BL_APPID_CANOE;
  statistics.mApplicationMajor = 1;
  statistics.mApplicationMinor = 2;
  statistics.mApplicationBuild = 3;
  statistics.mFileSize = 0;
  statistics.mUncompressedFileSize = 0;
  statistics.mObjectCount = 0;
  statistics.mObjectsRead = 0;
  statistics_ex.mStatisticsSize = static_cast<uint32_t>(sizeof(statistics_ex));
  statistics_ex.mApplicationID = 0;
  statistics_ex.mApplicationMajor = 0;
  statistics_ex.mApplicationMinor = 0;
  statistics_ex.mApplicationBuild = 0;
  statistics_ex.mFileSize = 0;
  statistics_ex.mUncompressedFileSize = 0;
  statistics_ex.mObjectCount = 0;
  statistics_ex.mObjectsRead = 0;
  statistics_ex.mMeasurementStartTime = start;
  statistics_ex.mLastObjectTime = *start_p;
  statistics_ex.mReserved[0] = 0;
  statistics_ex.mMeasurementStartTimeNs = 0;
  statistics_ex.mTimezoneInfoValid = 0;
  statistics_ex.mIsDST = 0;
  statistics_ex.mUTCOffset = 0;
  statistics_ex.mLastObjectTimeNs = 0;
  fd64.mHeader = header;
  fd64.mExtDataOffset = 76;
  if (BLHasExtFrameData(&fd64)) {
    ext = BLExtFrameDataPtr(&fd64);
    fd64.mExtFrameData.mBTRExtArb = BLExtFrameDataPtr(&fd64)->mBTRExtArb;
  }

  if (handle == BLINVALID_HANDLE_VALUE) {
    return;
  }
  ok += BLSetApplication(wide, BL_APPID_CANOE, 1, 2, 3);
  ok += BLSetWriteOptions(wide, BL_COMPRESSION_DEFAULT, BL_WRITE_OPTION_IMMEDIATE_STREAM_COMMIT);
  ok += BLSetMeasurementStartTime(wide, start_lp);
  ok += BLSetMeasurementStartTime2(wide, start_lp, 123456789u, 1, -60, 0);
  ok += BLWriteObject(wide, &base);
  ok += BLFlushFileBuffers(wide, BL_FLUSH_STREAM | BL_FLUSH_FILE);
  ok += BLSetCommentAttributeString(wide, L"name", L"value");
  ok += BLWriteMetadata(wide, "<doc/>", 6u, 0x01);
  ok += BLPeekObject(handle, &header.mBase);
  ok += BLPeekTimestamp(handle, &header.mBase, &timestamp);
  ok += BLSkipObject(handle, &header.mBase);
  ok += BLReadObjectSecure(handle, &header.mBase, sizeof(header));
  ok += BLReadObject(handle, &header.mBase);
  ok += BLFreeObject(handle, &header.mBase);
  ok += BLSeekTime(handle, timestamp, nullptr, blfx_sc_progress, 100);
  ok += BLEnumMetadata(handle, blfx_sc_metadata, nullptr);
  ok += BLGetFileStatistics(handle, &statistics);
  ok += BLGetFileStatisticsEx(handle, &statistics_ex);
  ok += BLGetNumCommentAttributes(handle, &count);
  size = static_cast<uint32_t>(sizeof(name));
  ok += BLGetCommentAttributeName(handle, 0, name, &size);
  ok += BLGetCommentAttributeString(handle, L"name", name, &size);
  ok += BLCloseHandle(ex);
  ok += BLCloseHandle(ex_wide);
  ok += BLCloseHandle(ex2);
  ok += BLCloseHandle(ex2_events);
  ok += BLCloseHandle(ex2_wide);
  ok += BLCloseHandle(ex3_wide);
  ok += messages.last ? 1 : 0;
  ok += events.connected ? 1 : 0;
  ok += BLCloseHandle(wide);
  ok += BLCloseHandle(handle);
  (void)ok;
  (void)bytes;
  (void)text;
  (void)wide_text;
  (void)longlong;
  (void)start_tag;
  (void)base_tag;
  (void)header_tag;
  (void)header2_tag;
  (void)var_header_tag;
  (void)statistics_tag;
  (void)statistics_ex_tag;
  (void)xl_static;
  (void)xl_dynamic;
  (void)xl_error_static;
  (void)xl_error_dynamic;
  (void)xl_timing;
  (void)statistics_ex_zero;
  (void)ext;
  (void)flags;
  (void)fd_flags;
  (void)db;
  (void)trace;
}
