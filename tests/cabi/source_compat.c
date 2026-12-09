/* Source compatibility of the binlog-compatible C header, in C (C99).
 *
 * Written as a program for the reference library's C interface would be,
 * spelling every constant, type name, function-like macro and function the
 * header provides so far; the structures of the object types are spelled by
 * the layout tests. The target compiles this file only, and is never linked
 * or run: compiling it is the test. Like such a program, it does not define
 * NOMINMAX or WIN32_LEAN_AND_MEAN before the header includes <windows.h>.
 */
#if defined(NOMINMAX) || defined(WIN32_LEAN_AND_MEAN)
#error "the source-compatibility test must compile as a binlog user does"
#endif

#include <blfx/binlog_compat.h>

/* On 32-bit Windows every function is __stdcall; the seek's progress
 * callback keeps the default (C) convention, written with no keyword
 * (docs/format-notes.md section 20). */
#if defined(_WIN32) && !defined(_WIN64)
#define BLFX_SC_STDCALL __stdcall
#else
#define BLFX_SC_STDCALL
#endif

#include <stddef.h>
#include <stdint.h>

void blfx_source_compat_c(void);
int blfx_source_compat_c_type_switch(unsigned int type);

/* Every integer constant, as a binlog user might collect them. */
const unsigned long long blfx_source_compat_c_constants[] = {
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

/* The composers and extractors are integer constant expressions: an
 * enumerator takes them. */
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

/* The macros' C expansions, checked at compile time with the vectors of the
 * C++ tests (macro_results_test.cpp): an array of negative size stops the
 * compile when a check is false. Values, widths and signedness: the CAN, CAN
 * FD and app text extractors and the CAN composers give an unsigned char,
 * which promotes to int, so 0 - 1 is negative; the two app text composers
 * give an unsigned int, where 0 - 1 wraps; BLHasExtFrameData gives an int in
 * C (a bool in C++). */
#define BLFX_SC_CHECK(name, condition) typedef char blfx_sc_check_##name[(condition) ? 1 : -1]

BLFX_SC_CHECK(can_dir, CAN_MSG_DIR(0x00) == 0 && CAN_MSG_DIR(0x88) == 8 && CAN_MSG_DIR(0xFF) == 15 &&
                           CAN_MSG_DIR(0x12345678u) == 8);
BLFX_SC_CHECK(can_bits, CAN_MSG_RTR(0x80) == 1 && CAN_MSG_RTR(0x7F) == 0 && CAN_MSG_WU(0x40) == 1 &&
                            CAN_MSG_WU(0xBF) == 0 && CAN_MSG_NERR(0x20) == 1 && CAN_MSG_NERR(0xDF) == 0 &&
                            CAN_MSG_RTR(0xFFFFFFFFu) == 1 && CAN_MSG_WU(0x5A) == 1 &&
                            CAN_MSG_NERR(0xA5) == 1 && CAN_MSG_NERR(0x5A) == 0);
BLFX_SC_CHECK(can_flags, CAN_MSG_FLAGS(0, 0) == 0x00 && CAN_MSG_FLAGS(1, 1) == 0x81 &&
                             CAN_MSG_FLAGS(0xF, 0) == 0x0F && CAN_MSG_FLAGS(0x10, 0) == 0x00 &&
                             CAN_MSG_FLAGS(0x100, 0) == 0x00 && CAN_MSG_FLAGS(0, 2) == 0x00 &&
                             CAN_MSG_FLAGS(0, 3) == 0x80 && CAN_MSG_FLAGS(0, 0x10) == 0x00 &&
                             CAN_MSG_FLAGS(0, 0x100) == 0x00);
BLFX_SC_CHECK(can_flags_ext,
              CAN_MSG_FLAGS_EXT(1, 1, 1, 1) == 0xE1 && CAN_MSG_FLAGS_EXT(0xFF, 0xFF, 0xFF, 0xFF) == 0xEF &&
                  CAN_MSG_FLAGS_EXT(0, 0, 1, 0) == 0x40 && CAN_MSG_FLAGS_EXT(0, 0, 0, 1) == 0x20 &&
                  CAN_MSG_FLAGS_EXT(0, 2, 0, 0) == 0x00 && CAN_MSG_FLAGS_EXT(0, 3, 0, 0) == 0x80 &&
                  CAN_MSG_FLAGS_EXT(0, 0, 2, 0) == 0x00 && CAN_MSG_FLAGS_EXT(0, 0, 3, 0) == 0x40 &&
                  CAN_MSG_FLAGS_EXT(0, 0, 0, 2) == 0x00 && CAN_MSG_FLAGS_EXT(0, 0, 0, 3) == 0x20);
BLFX_SC_CHECK(can_fd_bits, CAN_FD_MSG_EDL(0x01) == 1 && CAN_FD_MSG_EDL(0xFE) == 0 &&
                               CAN_FD_MSG_BRS(0x02) == 1 && CAN_FD_MSG_BRS(0xFD) == 0 &&
                               CAN_FD_MSG_ESI(0x04) == 1 && CAN_FD_MSG_ESI(0xFB) == 0 &&
                               CAN_FD_MSG_ESI(0x5A) == 0 && CAN_FD_MSG_BRS(0x5A) == 1);
BLFX_SC_CHECK(can_fd_flags,
              CAN_FD_MSG_FLAGS(0, 0, 0) == 0 && CAN_FD_MSG_FLAGS(1, 0, 0) == 1 &&
                  CAN_FD_MSG_FLAGS(0, 1, 0) == 2 && CAN_FD_MSG_FLAGS(1, 1, 0) == 3 &&
                  CAN_FD_MSG_FLAGS(0, 0, 1) == 4 && CAN_FD_MSG_FLAGS(1, 0, 1) == 5 &&
                  CAN_FD_MSG_FLAGS(0, 1, 1) == 6 && CAN_FD_MSG_FLAGS(1, 1, 1) == 7 &&
                  CAN_FD_MSG_FLAGS(2, 0, 0) == 0 && CAN_FD_MSG_FLAGS(3, 0, 0) == 1 &&
                  CAN_FD_MSG_FLAGS(0, 2, 0) == 0 && CAN_FD_MSG_FLAGS(0, 3, 0) == 2 &&
                  CAN_FD_MSG_FLAGS(0, 0, 2) == 0 && CAN_FD_MSG_FLAGS(0, 0, 3) == 4);
BLFX_SC_CHECK(db_parts, APPTEXT_DBCHANNELINFO_VERSION(0x12345678u) == 0x78 &&
                            APPTEXT_DBCHANNELINFO_CHANNEL(0x12345678u) == 0x56 &&
                            APPTEXT_DBCHANNELINFO_BUSTYPE(0x12345678u) == 0x34 &&
                            APPTEXT_DBCHANNELINFO_CANFD(0x12345678u) == 0 &&
                            APPTEXT_DBCHANNELINFO_CANFD(0x01000000u) == 1 &&
                            APPTEXT_DBCHANNELINFO_CANFD(0xFFFFFFFFu) == 1 &&
                            APPTEXT_DBCHANNELINFO_CANFD(0xFEFFFFFFu) == 0);
BLFX_SC_CHECK(db_extracted, APPTEXT_DBCHANNELINFO_VERSION(0x01020304u) == 4 &&
                                APPTEXT_DBCHANNELINFO_CHANNEL(0x01020304u) == 3 &&
                                APPTEXT_DBCHANNELINFO_BUSTYPE(0x01020304u) == 2 &&
                                APPTEXT_DBCHANNELINFO_CANFD(0x01020304u) == 1);
BLFX_SC_CHECK(trace_extracted, APPTEXT_TRACELINE_SOURCE(0x3Fu) == 0xF &&
                                   APPTEXT_TRACELINE_SHOWINTRACE(0x3Fu) == 1 &&
                                   APPTEXT_TRACELINE_TEXTONLY(0x3Fu) == 1);
BLFX_SC_CHECK(db_flags, APPTEXT_DBCHANNELINFO_FLAGS(2, 0x0B, 3, 1) == 0x010B0302u &&
                            APPTEXT_DBCHANNELINFO_FLAGS(0, 1, 0, 0) == 0x00010000u &&
                            APPTEXT_DBCHANNELINFO_FLAGS(0, 0, 1, 0) == 0x00000100u &&
                            APPTEXT_DBCHANNELINFO_FLAGS(0x100, 0x100, 0x100, 0) == 0u &&
                            APPTEXT_DBCHANNELINFO_FLAGS(0, 0, 0, 2) == 0u &&
                            APPTEXT_DBCHANNELINFO_FLAGS(0, 0, 0, 3) == 0x01000000u &&
                            APPTEXT_DBCHANNELINFO_FLAGS(0xFF, 0xFF, 0xFF, 0xFF) == 0x01FFFFFFu);
BLFX_SC_CHECK(trace, APPTEXT_TRACELINE_SOURCE(0x5A) == 0xA && APPTEXT_TRACELINE_SHOWINTRACE(0x10) == 1 &&
                         APPTEXT_TRACELINE_SHOWINTRACE(0xEF) == 0 && APPTEXT_TRACELINE_TEXTONLY(0x20) == 1 &&
                         APPTEXT_TRACELINE_TEXTONLY(0xDF) == 0 && APPTEXT_TRACELINE_FLAGS(1, 1, 1) == 0x31u &&
                         APPTEXT_TRACELINE_FLAGS(3, 1, 0) == 0x13u &&
                         APPTEXT_TRACELINE_FLAGS(0x10, 0, 0) == 0u && APPTEXT_TRACELINE_FLAGS(0, 2, 0) == 0u &&
                         APPTEXT_TRACELINE_FLAGS(0, 3, 0) == 0x10u && APPTEXT_TRACELINE_FLAGS(0, 0, 2) == 0u &&
                         APPTEXT_TRACELINE_FLAGS(0, 0, 3) == 0x20u);
BLFX_SC_CHECK(width_one_byte,
              sizeof(CAN_MSG_DIR(0)) == 1 && sizeof(CAN_MSG_RTR(0)) == 1 && sizeof(CAN_MSG_WU(0)) == 1 &&
                  sizeof(CAN_MSG_NERR(0)) == 1 && sizeof(CAN_MSG_FLAGS(0, 0)) == 1 &&
                  sizeof(CAN_MSG_FLAGS_EXT(0, 0, 0, 0)) == 1 && sizeof(CAN_FD_MSG_EDL(0)) == 1 &&
                  sizeof(CAN_FD_MSG_BRS(0)) == 1 && sizeof(CAN_FD_MSG_ESI(0)) == 1 &&
                  sizeof(CAN_FD_MSG_FLAGS(0, 0, 0)) == 1 && sizeof(APPTEXT_DBCHANNELINFO_VERSION(0)) == 1 &&
                  sizeof(APPTEXT_DBCHANNELINFO_CHANNEL(0)) == 1 &&
                  sizeof(APPTEXT_DBCHANNELINFO_BUSTYPE(0)) == 1 &&
                  sizeof(APPTEXT_DBCHANNELINFO_CANFD(0)) == 1 && sizeof(APPTEXT_TRACELINE_SOURCE(0)) == 1 &&
                  sizeof(APPTEXT_TRACELINE_SHOWINTRACE(0)) == 1 && sizeof(APPTEXT_TRACELINE_TEXTONLY(0)) == 1);
BLFX_SC_CHECK(width_four_bytes,
              sizeof(APPTEXT_DBCHANNELINFO_FLAGS(0, 0, 0, 0)) == 4 && sizeof(APPTEXT_TRACELINE_FLAGS(0, 0, 0)) == 4);
BLFX_SC_CHECK(promoted_to_int,
              CAN_MSG_DIR(0) - 1 < 0 && CAN_MSG_RTR(0) - 1 < 0 && CAN_MSG_FLAGS_EXT(0, 0, 0, 0) - 1 < 0 &&
                  CAN_FD_MSG_ESI(0) - 1 < 0 && CAN_FD_MSG_FLAGS(0, 0, 0) - 1 < 0 &&
                  APPTEXT_DBCHANNELINFO_VERSION(0) - 1 < 0 && APPTEXT_DBCHANNELINFO_CHANNEL(0) - 1 < 0 &&
                  APPTEXT_DBCHANNELINFO_BUSTYPE(0) - 1 < 0 && APPTEXT_DBCHANNELINFO_CANFD(0) - 1 < 0 &&
                  APPTEXT_TRACELINE_SOURCE(0) - 1 < 0 && APPTEXT_TRACELINE_SHOWINTRACE(0) - 1 < 0 &&
                  APPTEXT_TRACELINE_TEXTONLY(0) - 1 < 0);
BLFX_SC_CHECK(composers_unsigned,
              APPTEXT_DBCHANNELINFO_FLAGS(0, 0, 0, 0) - 1 > 0 && APPTEXT_TRACELINE_FLAGS(0, 0, 0) - 1 > 0);
/* Not evaluated: sizeof only. */
BLFX_SC_CHECK(has_ext_int, sizeof(BLHasExtFrameData((const VBLCANFDMessage64*)0)) == sizeof(int));
/* The constants are int (0 - 1 is negative, the sizes are an int's). */
BLFX_SC_CHECK(constants_int, sizeof(BL_OBJ_SIGNATURE) == sizeof(int) && BL_OBJ_TYPE_UNKNOWN - 1 < 0 &&
                                 sizeof(BL_KLINE_TYPE_TOECU) == sizeof(int) && BL_TC_STATUS_UNKNOWN - 1 < 0);
/* The type names' pointee sizes, unevaluated. */
BLFX_SC_CHECK(type_names, sizeof(BLHANDLE) == sizeof(void*) && sizeof(*(BL_LPBYTE)0) == 1 &&
                              sizeof(*(BL_LPSTR)0) == 1 && sizeof(*(BL_LPWSTR)0) == sizeof(wchar_t) &&
                              sizeof(*(BL_PLONGLONG)0) == 8 && sizeof(SYSTEMTIME) == 16);

static int blfx_sc_progress(void* argument, float progress) {
  (void)argument;
  return progress > 2.0f;
}

/* A metadata callback as a binlog user writes one. */
static int blfx_sc_metadata(const char* data, uint32_t length, uint8_t type, void* context) {
  (void)data;
  (void)type;
  (void)context;
  return length > 0;
}

/* A switch over object type names, as a binlog user writes one: no two of
 * these names share a value (a duplicate case is a compile error), since the
 * reserved names carry binlog 5.9.2's numbers (5.5.6 gave reserved_4 108,
 * VIDEOSYNC's number). */
int blfx_source_compat_c_type_switch(unsigned int type) {
  switch (type) {
  case BL_OBJ_TYPE_VIDEOSYNC:
  case BL_OBJ_TYPE_reserved_4:
  case BL_OBJ_TYPE_reserved_5:
  case BL_OBJ_TYPE_reserved_6:
  case BL_OBJ_TYPE_reserved_7:
  case BL_OBJ_TYPE_ETHERNET_STATISTIC:
  case BL_OBJ_TYPE_TEST_STRUCTURE:
  case BL_OBJ_TYPE_MACSEC_STATUS:
  case BL_OBJ_TYPE_10BASET1S_STATUS:
    return 1;
  default:
    return 0;
  }
}

void blfx_source_compat_c(void) {
  BLHANDLE handle = BLCreateFile("a.blf", GENERIC_READ);
  BLHANDLE wide = BLCreateFileW(L"a.blf", GENERIC_WRITE);
  BLHANDLE ex = BLCreateFileEx("a.blf", GENERIC_READ, NULL, NULL);
  BLHANDLE ex_wide = BLCreateFileExW(L"a.blf", GENERIC_READ, NULL, NULL);
  BL_LPBYTE bytes = NULL;
  BL_LPSTR text = NULL;
  BL_LPWSTR wide_text = NULL;
  BL_PLONGLONG longlong = NULL;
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
  VBLFileStatisticsEx statistics_ex_zero = {0};
  struct VBLObjectHeaderBase_t* base_tag = &base;
  struct VBLObjectHeader_t* header_tag = &header;
  struct VBLObjectHeader2_t* header2_tag = &header2;
  struct VBLVarObjectHeader_t* var_header_tag = &var_header;
  struct VBLFileStatistics_t* statistics_tag = &statistics;
  struct VBLFileStatisticsEx_t* statistics_ex_tag = &statistics_ex;
  /* The CAN XL parts' structure tags are file-scope names in C. */
  VBLCANXLChannelFrame xl_frame;
  VBLCANXLChannelErrorFrame xl_error;
  struct VBLCANXLBitTimingDataStatic_t* xl_static = &xl_frame.mStatic;
  struct VBLCANXLBitTimingDataDynamic_t* xl_dynamic = &xl_frame.mDynamic;
  struct VBLCANXLChannelErrorFrameStatic_t* xl_error_static = &xl_error.mStatic;
  struct VBLCANXLChannelErrorFrameDynamic_t* xl_error_dynamic = &xl_error.mDynamic;
  struct VBLCANXLBitTimingData_t* xl_timing = &xl_frame.mStatic.mArbitrationData;
  VBLCANFDMessage64 fd64;
  VBLCANFDExtFrameData* ext = NULL;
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
  base.mHeaderSize = (uint16_t)sizeof(header);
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
  statistics.mStatisticsSize = (uint32_t)sizeof(statistics);
  statistics.mApplicationID = BL_APPID_CANOE;
  statistics.mApplicationMajor = 1;
  statistics.mApplicationMinor = 2;
  statistics.mApplicationBuild = 3;
  statistics.mFileSize = 0;
  statistics.mUncompressedFileSize = 0;
  statistics.mObjectCount = 0;
  statistics.mObjectsRead = 0;
  statistics_ex.mStatisticsSize = (uint32_t)sizeof(statistics_ex);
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
  ok += BLSeekTime(handle, timestamp, NULL, blfx_sc_progress, 100);
  ok += BLEnumMetadata(handle, blfx_sc_metadata, NULL);
  ok += BLGetFileStatistics(handle, &statistics);
  ok += BLGetFileStatisticsEx(handle, &statistics_ex);
  ok += BLGetNumCommentAttributes(handle, &count);
  size = (uint32_t)sizeof(name);
  ok += BLGetCommentAttributeName(handle, 0, name, &size);
  ok += BLGetCommentAttributeString(handle, L"name", name, &size);
  ok += BLCloseHandle(ex);
  ok += BLCloseHandle(ex_wide);
  ok += BLCloseHandle(wide);
  ok += BLCloseHandle(handle);
  {
    /* Each function's exact type, spelled with <stdint.h> names: a pointer
     * of another parameter or return type does not take the function's
     * address (GCC and Clang; MSVC's C mode does not check pointer
     * parameters this way, the C++ file pins the same types there). */
    BLHANDLE (BLFX_SC_STDCALL *fn_create)(const char*, uint32_t) = BLCreateFile;
    BLHANDLE (BLFX_SC_STDCALL *fn_create_w)(const wchar_t*, uint32_t) = BLCreateFileW;
    BLHANDLE (BLFX_SC_STDCALL *fn_create_ex)(const char*, uint32_t, const char*, const char*) = BLCreateFileEx;
    BLHANDLE (BLFX_SC_STDCALL *fn_create_ex_w)(const wchar_t*, uint32_t, const wchar_t*, const wchar_t*) = BLCreateFileExW;
    int (BLFX_SC_STDCALL *fn_close)(void*) = BLCloseHandle;
    int (BLFX_SC_STDCALL *fn_write)(void*, VBLObjectHeaderBase*) = BLWriteObject;
    int (BLFX_SC_STDCALL *fn_peek)(void*, VBLObjectHeaderBase*) = BLPeekObject;
    int (BLFX_SC_STDCALL *fn_skip)(void*, VBLObjectHeaderBase*) = BLSkipObject;
    int (BLFX_SC_STDCALL *fn_read)(void*, VBLObjectHeaderBase*) = BLReadObject;
    int (BLFX_SC_STDCALL *fn_read_secure)(void*, VBLObjectHeaderBase*, size_t) = BLReadObjectSecure;
    int (BLFX_SC_STDCALL *fn_free_object)(void*, VBLObjectHeaderBase*) = BLFreeObject;
    int (BLFX_SC_STDCALL *fn_seek)(void*, uint64_t, void*, int (*)(void*, float), uint16_t) = BLSeekTime;
    int (BLFX_SC_STDCALL *fn_application)(void*, uint8_t, uint8_t, uint8_t, uint8_t) = BLSetApplication;
    int (BLFX_SC_STDCALL *fn_write_options)(void*, uint32_t, uint32_t) = BLSetWriteOptions;
    int (BLFX_SC_STDCALL *fn_start_time)(void*, SYSTEMTIME*) = BLSetMeasurementStartTime;
    int (BLFX_SC_STDCALL *fn_start_time_2)(void*, SYSTEMTIME*, uint32_t, uint8_t, int16_t, uint8_t) =
        BLSetMeasurementStartTime2;
    int (BLFX_SC_STDCALL *fn_statistics)(void*, VBLFileStatistics*) = BLGetFileStatistics;
    int (BLFX_SC_STDCALL *fn_statistics_ex)(void*, VBLFileStatisticsEx*) = BLGetFileStatisticsEx;
    int (BLFX_SC_STDCALL *fn_flush)(void*, uint32_t) = BLFlushFileBuffers;
    int (BLFX_SC_STDCALL *fn_set_attribute)(void*, const wchar_t*, const wchar_t*) = BLSetCommentAttributeString;
    int (BLFX_SC_STDCALL *fn_write_metadata)(void*, const char*, uint32_t, uint8_t) = BLWriteMetadata;
    int (BLFX_SC_STDCALL *fn_attribute_count)(void*, uint32_t*) = BLGetNumCommentAttributes;
    int (BLFX_SC_STDCALL *fn_attribute_name)(void*, uint32_t, wchar_t*, uint32_t*) = BLGetCommentAttributeName;
    int (BLFX_SC_STDCALL *fn_attribute_string)(void*, const wchar_t*, wchar_t*, uint32_t*) = BLGetCommentAttributeString;
    int (BLFX_SC_STDCALL *fn_peek_timestamp)(void*, const VBLObjectHeaderBase*, uint64_t*) = BLPeekTimestamp;
    int (BLFX_SC_STDCALL *fn_enum_metadata)(void*, int (*)(const char*, uint32_t, uint8_t, void*), void*) =
        BLEnumMetadata;
    (void)fn_create;
    (void)fn_create_w;
    (void)fn_create_ex;
    (void)fn_create_ex_w;
    (void)fn_close;
    (void)fn_write;
    (void)fn_peek;
    (void)fn_skip;
    (void)fn_read;
    (void)fn_read_secure;
    (void)fn_free_object;
    (void)fn_seek;
    (void)fn_application;
    (void)fn_write_options;
    (void)fn_start_time;
    (void)fn_start_time_2;
    (void)fn_statistics;
    (void)fn_statistics_ex;
    (void)fn_flush;
    (void)fn_set_attribute;
    (void)fn_write_metadata;
    (void)fn_attribute_count;
    (void)fn_attribute_name;
    (void)fn_attribute_string;
    (void)fn_peek_timestamp;
    (void)fn_enum_metadata;
  }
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
