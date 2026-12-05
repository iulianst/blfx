/* blfx's binlog-compatible C interface.
 *
 * A program written against the reference library's C interface compiles
 * against this header unchanged: it defines the same identifiers (constants,
 * type names, structures and their members, function-like macros and
 * functions) with the same values, layouts and results. The identifiers and
 * values were taken over as identifiers only, and the macros' results were
 * measured on test inputs; every declaration and macro body here is blfx's
 * own (docs/format-notes.md section 17).
 *
 * The header is valid C99 and C++. The functions have C linkage and return 1
 * on success and 0 on failure; the create functions return
 * BLINVALID_HANDLE_VALUE on failure. Their parameter types, constness
 * included, and the macros' result types are those of the reference
 * interface (docs/format-notes.md section 17).
 *
 * On Windows the header includes <windows.h>, which supplies SYSTEMTIME and
 * the GENERIC_* access bits, and it defines neither WIN32_LEAN_AND_MEAN nor
 * NOMINMAX: the includer decides those. Elsewhere the header defines both
 * itself, with the same values and layout.
 */
#ifndef BLFX_BINLOG_COMPAT_H
#define BLFX_BINLOG_COMPAT_H

#include <blfx/export.hpp>

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32)
#include <windows.h>
#endif

/* Calling conventions. Empty on 64-bit Windows and Linux, which have one
 * convention each. The 32-bit Windows conventions (the functions as
 * __stdcall, the seek progress callback as __cdecl) are not in place yet, so
 * the header refuses that target rather than declare a mismatched interface. */
#if defined(_WIN32) && !defined(_WIN64)
#error "blfx: the C interface does not support 32-bit Windows yet; configure with BLFX_WITH_C_ABI=OFF"
#endif
#define BLFX_CALL
#define BLFX_CALLBACK_CALL

/* Casts the macros below use: static_cast in C++, a plain cast in C. Both
 * keep the macros usable in constant expressions. */
#ifdef __cplusplus
#define BLFX_INT_CAST_(type, value) (static_cast<type>(value))
#else
#define BLFX_INT_CAST_(type, value) ((type)(value))
#endif
#define BLFX_U32_(value) BLFX_INT_CAST_(uint32_t, (value))
#define BLFX_U8_(value) BLFX_INT_CAST_(uint8_t, (value))

/* ------------------------------------------------------------------------ */
/* Type names                                                               */
/* ------------------------------------------------------------------------ */

/* Macros, not typedefs, so const BL_LPSTR is a pointer to const char.
 * BL_PLONGLONG is the platform's int64_t*: long* on Linux, long long* on
 * Windows. */
#define BLHANDLE void*
#define BL_LPBYTE uint8_t*
#define BL_LPSTR char*
#define BL_LPWSTR wchar_t*
#define BL_PLONGLONG int64_t*

/* The handle every create function returns on failure: all bits set. */
#ifdef __cplusplus
#define BLINVALID_HANDLE_VALUE (reinterpret_cast<BLHANDLE>(static_cast<intptr_t>(-1)))
#else
#define BLINVALID_HANDLE_VALUE ((BLHANDLE)(intptr_t)-1)
#endif

#if !defined(_WIN32)
/* Access modes of the create functions (the Windows generic access bits),
 * of type long here; on Windows the SDK defines them. */
#ifndef GENERIC_READ
#define GENERIC_READ 0x80000000L
#endif
#ifndef GENERIC_WRITE
#define GENERIC_WRITE 0x40000000L
#endif
#ifndef GENERIC_EXECUTE
#define GENERIC_EXECUTE 0x20000000L
#endif
#ifndef GENERIC_ALL
#define GENERIC_ALL 0x10000000L
#endif

/* A calendar date and time: eight unsigned short (uint16_t) members (year,
 * month, day of week counted from 0 = Sunday, day, hour, minute, second,
 * millisecond), 16 bytes, alignment 2, with the Windows type's member
 * names. */
#ifndef SYSTEMTIME_DEFINED_FOR_LINUX
#define SYSTEMTIME_DEFINED_FOR_LINUX 1
typedef struct _SYSTEMTIME {
  uint16_t wYear;
  uint16_t wMonth;
  uint16_t wDayOfWeek;
  uint16_t wDay;
  uint16_t wHour;
  uint16_t wMinute;
  uint16_t wSecond;
  uint16_t wMilliseconds;
} SYSTEMTIME, *PSYSTEMTIME, *LPSYSTEMTIME;
#endif
#endif /* !_WIN32 */

/* ------------------------------------------------------------------------ */
/* Integer constants (each an int)                                          */
/* ------------------------------------------------------------------------ */

/* The library version the reference library reports. */
#define BL_MAJOR_NUMBER                         0x5
#define BL_MINOR_NUMBER                         0x5
#define BL_BUILD_NUMBER                         0x6
#define BL_PATCH_NUMBER                         0x0

/* Flags of BLFlushFileBuffers and BLSetWriteOptions. */
#define BL_FLUSH_STREAM                         0x1
#define BL_FLUSH_FILE                           0x2
#define BL_WRITE_OPTION_IMMEDIATE_STREAM_COMMIT 0x1

/* The signature every object starts with: "LOBJ" read as a little-endian u32. */
#define BL_OBJ_SIGNATURE                        0x4A424F4C

/* Object type numbers (the u32 at +12 of every object; docs/format-notes.md section 10).
   Type 124 has two names. */
#define BL_OBJ_TYPE_UNKNOWN                     0x0
#define BL_OBJ_TYPE_CAN_MESSAGE                 0x1
#define BL_OBJ_TYPE_CAN_ERROR                   0x2
#define BL_OBJ_TYPE_CAN_OVERLOAD                0x3
#define BL_OBJ_TYPE_CAN_STATISTIC               0x4
#define BL_OBJ_TYPE_APP_TRIGGER                 0x5
#define BL_OBJ_TYPE_ENV_INTEGER                 0x6
#define BL_OBJ_TYPE_ENV_DOUBLE                  0x7
#define BL_OBJ_TYPE_ENV_STRING                  0x8
#define BL_OBJ_TYPE_ENV_DATA                    0x9
#define BL_OBJ_TYPE_LOG_CONTAINER               0xA
#define BL_OBJ_TYPE_LIN_MESSAGE                 0xB
#define BL_OBJ_TYPE_LIN_CRC_ERROR               0xC
#define BL_OBJ_TYPE_LIN_DLC_INFO                0xD
#define BL_OBJ_TYPE_LIN_RCV_ERROR               0xE
#define BL_OBJ_TYPE_LIN_SND_ERROR               0xF
#define BL_OBJ_TYPE_LIN_SLV_TIMEOUT             0x10
#define BL_OBJ_TYPE_LIN_SCHED_MODCH             0x11
#define BL_OBJ_TYPE_LIN_SYN_ERROR               0x12
#define BL_OBJ_TYPE_LIN_BAUDRATE                0x13
#define BL_OBJ_TYPE_LIN_SLEEP                   0x14
#define BL_OBJ_TYPE_LIN_WAKEUP                  0x15
#define BL_OBJ_TYPE_MOST_SPY                    0x16
#define BL_OBJ_TYPE_MOST_CTRL                   0x17
#define BL_OBJ_TYPE_MOST_LIGHTLOCK              0x18
#define BL_OBJ_TYPE_MOST_STATISTIC              0x19
#define BL_OBJ_TYPE_reserved_1                  0x1A
#define BL_OBJ_TYPE_reserved_2                  0x1B
#define BL_OBJ_TYPE_reserved_3                  0x1C
#define BL_OBJ_TYPE_FLEXRAY_DATA                0x1D
#define BL_OBJ_TYPE_FLEXRAY_SYNC                0x1E
#define BL_OBJ_TYPE_CAN_DRIVER_ERROR            0x1F
#define BL_OBJ_TYPE_MOST_PKT                    0x20
#define BL_OBJ_TYPE_MOST_PKT2                   0x21
#define BL_OBJ_TYPE_MOST_HWMODE                 0x22
#define BL_OBJ_TYPE_MOST_REG                    0x23
#define BL_OBJ_TYPE_MOST_GENREG                 0x24
#define BL_OBJ_TYPE_MOST_NETSTATE               0x25
#define BL_OBJ_TYPE_MOST_DATALOST               0x26
#define BL_OBJ_TYPE_MOST_TRIGGER                0x27
#define BL_OBJ_TYPE_FLEXRAY_CYCLE               0x28
#define BL_OBJ_TYPE_FLEXRAY_MESSAGE             0x29
#define BL_OBJ_TYPE_LIN_CHECKSUM_INFO           0x2A
#define BL_OBJ_TYPE_LIN_SPIKE_EVENT             0x2B
#define BL_OBJ_TYPE_CAN_DRIVER_SYNC             0x2C
#define BL_OBJ_TYPE_FLEXRAY_STATUS              0x2D
#define BL_OBJ_TYPE_GPS_EVENT                   0x2E
#define BL_OBJ_TYPE_FR_ERROR                    0x2F
#define BL_OBJ_TYPE_FR_STATUS                   0x30
#define BL_OBJ_TYPE_FR_STARTCYCLE               0x31
#define BL_OBJ_TYPE_FR_RCVMESSAGE               0x32
#define BL_OBJ_TYPE_REALTIMECLOCK               0x33
#define BL_OBJ_TYPE_AVAILABLE2                  0x34
#define BL_OBJ_TYPE_AVAILABLE3                  0x35
#define BL_OBJ_TYPE_LIN_STATISTIC               0x36
#define BL_OBJ_TYPE_J1708_MESSAGE               0x37
#define BL_OBJ_TYPE_J1708_VIRTUAL_MSG           0x38
#define BL_OBJ_TYPE_LIN_MESSAGE2                0x39
#define BL_OBJ_TYPE_LIN_SND_ERROR2              0x3A
#define BL_OBJ_TYPE_LIN_SYN_ERROR2              0x3B
#define BL_OBJ_TYPE_LIN_CRC_ERROR2              0x3C
#define BL_OBJ_TYPE_LIN_RCV_ERROR2              0x3D
#define BL_OBJ_TYPE_LIN_WAKEUP2                 0x3E
#define BL_OBJ_TYPE_LIN_SPIKE_EVENT2            0x3F
#define BL_OBJ_TYPE_LIN_LONG_DOM_SIG            0x40
#define BL_OBJ_TYPE_APP_TEXT                    0x41
#define BL_OBJ_TYPE_FR_RCVMESSAGE_EX            0x42
#define BL_OBJ_TYPE_MOST_STATISTICEX            0x43
#define BL_OBJ_TYPE_MOST_TXLIGHT                0x44
#define BL_OBJ_TYPE_MOST_ALLOCTAB               0x45
#define BL_OBJ_TYPE_MOST_STRESS                 0x46
#define BL_OBJ_TYPE_ETHERNET_FRAME              0x47
#define BL_OBJ_TYPE_SYS_VARIABLE                0x48
#define BL_OBJ_TYPE_CAN_ERROR_EXT               0x49
#define BL_OBJ_TYPE_CAN_DRIVER_ERROR_EXT        0x4A
#define BL_OBJ_TYPE_LIN_LONG_DOM_SIG2           0x4B
#define BL_OBJ_TYPE_MOST_150_MESSAGE            0x4C
#define BL_OBJ_TYPE_MOST_150_PKT                0x4D
#define BL_OBJ_TYPE_MOST_ETHERNET_PKT           0x4E
#define BL_OBJ_TYPE_MOST_150_MESSAGE_FRAGMENT   0x4F
#define BL_OBJ_TYPE_MOST_150_PKT_FRAGMENT       0x50
#define BL_OBJ_TYPE_MOST_ETHERNET_PKT_FRAGMENT  0x51
#define BL_OBJ_TYPE_MOST_SYSTEM_EVENT           0x52
#define BL_OBJ_TYPE_MOST_150_ALLOCTAB           0x53
#define BL_OBJ_TYPE_MOST_50_MESSAGE             0x54
#define BL_OBJ_TYPE_MOST_50_PKT                 0x55
#define BL_OBJ_TYPE_CAN_MESSAGE2                0x56
#define BL_OBJ_TYPE_LIN_UNEXPECTED_WAKEUP       0x57
#define BL_OBJ_TYPE_LIN_SHORT_OR_SLOW_RESPONSE  0x58
#define BL_OBJ_TYPE_LIN_DISTURBANCE_EVENT       0x59
#define BL_OBJ_TYPE_SERIAL_EVENT                0x5A
#define BL_OBJ_TYPE_OVERRUN_ERROR               0x5B
#define BL_OBJ_TYPE_EVENT_COMMENT               0x5C
#define BL_OBJ_TYPE_WLAN_FRAME                  0x5D
#define BL_OBJ_TYPE_WLAN_STATISTIC              0x5E
#define BL_OBJ_TYPE_MOST_ECL                    0x5F
#define BL_OBJ_TYPE_GLOBAL_MARKER               0x60
#define BL_OBJ_TYPE_AFDX_FRAME                  0x61
#define BL_OBJ_TYPE_AFDX_STATISTIC              0x62
#define BL_OBJ_TYPE_KLINE_STATUSEVENT           0x63
#define BL_OBJ_TYPE_CAN_FD_MESSAGE              0x64
#define BL_OBJ_TYPE_CAN_FD_MESSAGE_64           0x65
#define BL_OBJ_TYPE_ETHERNET_RX_ERROR           0x66
#define BL_OBJ_TYPE_ETHERNET_STATUS             0x67
#define BL_OBJ_TYPE_CAN_FD_ERROR_64             0x68
#define BL_OBJ_TYPE_LIN_SHORT_OR_SLOW_RESPONSE2 0x69
#define BL_OBJ_TYPE_AFDX_STATUS                 0x6A
#define BL_OBJ_TYPE_AFDX_BUS_STATISTIC          0x6B
#define BL_OBJ_TYPE_reserved_4                  0x6C
#define BL_OBJ_TYPE_AFDX_ERROR_EVENT            0x6D
#define BL_OBJ_TYPE_A429_ERROR                  0x6E
#define BL_OBJ_TYPE_A429_STATUS                 0x6F
#define BL_OBJ_TYPE_A429_BUS_STATISTIC          0x70
#define BL_OBJ_TYPE_A429_MESSAGE                0x71
#define BL_OBJ_TYPE_ETHERNET_STATISTIC          0x72
#define BL_OBJ_TYPE_reserved_5                  0x73
#define BL_OBJ_TYPE_reserved_6                  0x74
#define BL_OBJ_TYPE_reserved_7                  0x75
#define BL_OBJ_TYPE_TEST_STRUCTURE              0x76
#define BL_OBJ_TYPE_DIAG_REQUEST_INTERPRETATION 0x77
#define BL_OBJ_TYPE_ETHERNET_FRAME_EX           0x78
#define BL_OBJ_TYPE_ETHERNET_FRAME_FORWARDED    0x79
#define BL_OBJ_TYPE_ETHERNET_ERROR_EX           0x7A
#define BL_OBJ_TYPE_ETHERNET_ERROR_FORWARDED    0x7B
#define BL_OBJ_TYPE_FUNCTION_BUS                0x7C
#define BL_OBJ_TYPE_COMMUNICATION_OBJECT        0x7C
#define BL_OBJ_TYPE_DATA_LOST_BEGIN             0x7D
#define BL_OBJ_TYPE_DATA_LOST_END               0x7E
#define BL_OBJ_TYPE_WATER_MARK_EVENT            0x7F
#define BL_OBJ_TYPE_TRIGGER_CONDITION           0x80
#define BL_OBJ_TYPE_CAN_SETTING_CHANGED         0x81
#define BL_OBJ_TYPE_DISTRIBUTED_OBJECT_MEMBER   0x82
#define BL_OBJ_TYPE_ATTRIBUTE_EVENT             0x83
#define BL_OBJ_TYPE_DISTRIBUTED_OBJECT_CHANGE   0x84
#define BL_OBJ_TYPE_ETHERNET_PHY_STATE          0x85

/* Bus types. */
#define BL_BUS_TYPE_INVALID                     0x0
#define BL_BUS_TYPE_CAN                         0x1
#define BL_BUS_TYPE_LIN                         0x5
#define BL_BUS_TYPE_MOST                        0x6
#define BL_BUS_TYPE_FLEXRAY                     0x7
#define BL_BUS_TYPE_J1708                       0x9
#define BL_BUS_TYPE_ETHERNET                    0xB
#define BL_BUS_TYPE_WLAN                        0xD
#define BL_BUS_TYPE_AFDX                        0xE
#define BL_BUS_TYPE_KLINE                       0xF
#define BL_BUS_TYPE_A429                        0x10

/* Timestamp units of the object flags (CAN_and_General section 3.1.4). */
#define BL_OBJ_FLAG_TIME_TEN_MICS               0x1
#define BL_OBJ_FLAG_TIME_ONE_NANS               0x2

/* Bits of the version-2 header's timestamp status. */
#define BL_OBJ_TIMESTAMPSTATUS_FLAG_ORIG        0x1
#define BL_OBJ_TIMESTAMPSTATUS_FLAG_SWHW        0x2
#define BL_OBJ_TIMESTAMPSTATUS_FLAG_USER        0x10

/* Hardware sync flags, serial and K-Line types, AFDX and A429 error text
   lengths, trigger flags, communication object, function bus and distributed
   object types, watermark queue states and data-lost queue ids. */
#define BL_HWSYNC_FLAGS_TX                      0x1
#define BL_HWSYNC_FLAGS_RX                      0x2
#define BL_HWSYNC_FLAGS_RX_THIS                 0x4
#define BL_SERIAL_TYPE_KLINE_EVENT              0x1
#define BL_SERIAL_TYPE_DIAG_REQUEST             0x2
#define BL_SERIAL_TYPE_SINGLE_BYTE              0x4
#define BL_SERIAL_TYPE_COMPACT_BYTES            0x8
#define BL_KLINE_TYPE_TOECU                     0x8000
#define BL_KLINE_TYPE_MASK                      0x7FFF
#define BL_AFDX_ERRORTEXT_LEN                   0x200
#define BL_A429_ERRORTEXT_LEN                   0x200
#define BL_TRIGGER_FLAG_SINGLE_TRIGGER          0x0
#define BL_TRIGGER_FLAG_LOGGING_START           0x1
#define BL_TRIGGER_FLAG_LOGGING_STOP            0x2
#define BL_CO_TYPE_UNDEFINED                    0x0
#define BL_CO_TYPE_SIGNAL                       0x1
#define BL_CO_TYPE_SERVICE_FUNCTION             0x2
#define BL_CO_TYPE_STATE                        0x3
#define BL_FB_TYPE_UNDEFINED                    0x0
#define BL_FB_TYPE_SIGNAL                       0x1
#define BL_FB_TYPE_SERVICE_FUNCTION             0x2
#define BL_FB_TYPE_STATE                        0x3
#define BL_WM_QS_STATUS_NORMAL                  0x0
#define BL_WM_QS_STATUS_EMERGENCY               0x1
#define BL_WM_QS_STATUS_LOST_DATA               0x2
#define BL_DL_QI_RT_QUEUE                       0x0
#define BL_DL_QI_ANLYZ_QUEUE                    0x1
#define BL_DL_QI_RT_AND_ANLYZ_QUEUE             0x2
#define BL_DO_MEMBER_TYPE_INVALID               0x0
#define BL_DO_MEMBER_TYPE_DATA                  0x1
#define BL_DO_MEMBER_TYPE_METHOD                0x2
#define BL_DO_MEMBER_TYPE_FIELD                 0x3
#define BL_DO_MEMBER_TYPE_EVENT                 0x4
#define BL_DO_MEMBER_TYPE_DOREF_MEMBER          0x5
#define BL_DO_MEMBER_TYPE_DOREF_OBJECT          0x6
#define BL_DO_MEMBER_TYPE_BINDING_ERROR         0x7
#define BL_DO_DETAIL_TYPE_INVALID               0x0
#define BL_DO_DETAIL_TYPE_VALUE                 0x1
#define BL_DO_DETAIL_TYPE_FUNCTION_CALL         0x2
#define BL_DO_DETAIL_TYPE_FUNCTION_RETURN       0x3
#define BL_DO_DETAIL_TYPE_FUNCTION_DEFAULTS     0x4
#define BL_DO_DETAIL_TYPE_SUBSCRIPTION_STATE    0x5
#define BL_DO_DETAIL_TYPE_ANNOUNCEMENT_STATE    0x6
#define BL_DO_DETAIL_TYPE_REFERENCE_PATH        0x7
#define BL_DO_DETAIL_TYPE_BINDING_ERROR         0x8

/* LIN sleep mode event flags. */
#define LIN_SLEEP_WAS_AWAKE                     0x1
#define LIN_SLEEP_IS_AWAKE                      0x2
#define LIN_SLEEP_EXTERNAL                      0x4

/* System variable types. */
#define BL_SYSVAR_TYPE_DOUBLE                   0x1
#define BL_SYSVAR_TYPE_LONG                     0x2
#define BL_SYSVAR_TYPE_STRING                   0x3
#define BL_SYSVAR_TYPE_DOUBLEARRAY              0x4
#define BL_SYSVAR_TYPE_LONGARRAY                0x5
#define BL_SYSVAR_TYPE_LONGLONG                 0x6
#define BL_SYSVAR_TYPE_BYTEARRAY                0x7

/* App text sources, and the trace line sources of their flags. */
#define BL_APPTEXT_MEASUREMENTCOMMENT           0x0
#define BL_APPTEXT_DBCHANNELINFO                0x1
#define BL_APPTEXT_METADATA                     0x2
#define BL_APPTEXT_ATTACHMENT                   0x3
#define BL_APPTEXT_TRACELINE                    0x4
#define APPTEXT_TRACELINE_SOURCE_WRITETOLOG     0x0
#define APPTEXT_TRACELINE_SOURCE_TIMER          0x1
#define APPTEXT_TRACELINE_SOURCE_WRITETOX       0x2
#define APPTEXT_TRACELINE_SOURCE_NODELAYER      0x3
#define APPTEXT_TRACELINE_SOURCE_CAPLONBOARD    0x4

/* Application ids. */
#define BL_APPID_UNKNOWN                        0x0
#define BL_APPID_CANALYZER                      0x1
#define BL_APPID_CANOE                          0x2
#define BL_APPID_CANSTRESS                      0x3
#define BL_APPID_CANLOG                         0x4
#define BL_APPID_CANAPE                         0x5
#define BL_APPID_CANCASEXLLOG                   0x6
#define BL_APPID_VLCONFIG                       0x7
#define BL_APPID_PORSCHELOGGER                  0xC8
#define BL_APPID_CAETECLOGGER                   0xC9
#define BL_APPID_VECTORNETWORKSIMULATOR         0xCA
#define BL_APPID_IPETRONIKLOGGER                0xCB
#define BL_APPID_RT_RK                          0xCC
#define BL_APPID_PIKETEC                        0xCD
#define BL_APPID_SPARKS                         0xCE
#define BL_APPID_TOYOTA                         0xCF
#define BL_APPID_GEELY                          0xD0
#define BL_APPID_ESR                            0xD1
#define BL_APPID_VIGEM                          0xD2

/* Compression levels of BLSetWriteOptions. */
#define BL_COMPRESSION_NONE                     0x0
#define BL_COMPRESSION_SPEED                    0x1
#define BL_COMPRESSION_DEFAULT                  0x6
#define BL_COMPRESSION_MAX                      0x9

/* Bus types of driver overrun objects. */
#define BL_OVERRUN_BUSTYPE_CAN                  0x1
#define BL_OVERRUN_BUSTYPE_LIN                  0x5
#define BL_OVERRUN_BUSTYPE_MOST                 0x6
#define BL_OVERRUN_BUSTYPE_FLEXRAY              0x7
#define BL_OVERRUN_BUSTYPE_J1708                0x9
#define BL_OVERRUN_BUSTYPE_ETHERNET             0xA
#define BL_OVERRUN_BUSTYPE_WLAN                 0xD
#define BL_OVERRUN_BUSTYPE_AFDX                 0xE

/* Test structure types, actions and verdicts. */
#define BL_TESTSTRUCT_TYPE_TM_TESTMODULE        0x1
#define BL_TESTSTRUCT_TYPE_TM_TESTGROUP         0x2
#define BL_TESTSTRUCT_TYPE_TM_TESTCASE          0x3
#define BL_TESTSTRUCT_TYPE_TESTCONFIGURATION    0x8
#define BL_TESTSTRUCT_TYPE_TESTUNIT             0x9
#define BL_TESTSTRUCT_TYPE_TESTGROUP            0xA
#define BL_TESTSTRUCT_TYPE_TESTFIXTURE          0xB
#define BL_TESTSTRUCT_TYPE_TESTSEQUENCE         0xC
#define BL_TESTSTRUCT_TYPE_TESTSEQUENCELIST     0xD
#define BL_TESTSTRUCT_TYPE_TESTCASE             0xE
#define BL_TESTSTRUCT_TYPE_TESTCASELIST         0xF
#define BL_TESTSTRUCT_ACTION_BEGIN              0x1
#define BL_TESTSTRUCT_ACTION_END                0x2
#define BL_TESTSTRUCT_ACTION_ABORT              0x3
#define BL_TESTSTRUCT_VERDICT_UNDEFINED         0x0
#define BL_TESTSTRUCT_VERDICT_NONE              0x1
#define BL_TESTSTRUCT_VERDICT_PASSED            0x2
#define BL_TESTSTRUCT_VERDICT_INCONCLUSIVE      0x3
#define BL_TESTSTRUCT_VERDICT_FAILED            0x4
#define BL_TESTSTRUCT_VERDICT_ERRORINTESTSYSTEM 0x5

/* Trigger condition states. */
#define BL_TC_STATUS_UNKNOWN                    0x0
#define BL_TC_STATUS_START                      0x1
#define BL_TC_STATUS_STOP                       0x2
#define BL_TC_STATUS_STARTSTOP                  0x3

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------------ */
/* Object headers (CAN_and_General sections 3.1.3 to 3.1.6)                 */
/* ------------------------------------------------------------------------ */

/* The 16 bytes every object starts with. 16 bytes, alignment 4. */
typedef struct VBLObjectHeaderBase_t {
  uint32_t mSignature;     /* +0, BL_OBJ_SIGNATURE */
  uint16_t mHeaderSize;    /* +4 */
  uint16_t mHeaderVersion; /* +6 */
  uint32_t mObjectSize;    /* +8 */
  uint32_t mObjectType;    /* +12, a BL_OBJ_TYPE_* number */
} VBLObjectHeaderBase;

/* Header version 1. 32 bytes, alignment 8. */
typedef struct VBLObjectHeader_t {
  VBLObjectHeaderBase mBase; /* +0 */
  uint32_t mObjectFlags;     /* +16, BL_OBJ_FLAG_TIME_* */
  uint16_t mClientIndex;     /* +20 */
  uint16_t mObjectVersion;   /* +22 */
  uint64_t mObjectTimeStamp; /* +24 */
} VBLObjectHeader;

/* Header version 2. 40 bytes, alignment 8. */
typedef struct VBLObjectHeader2_t {
  VBLObjectHeaderBase mBase;   /* +0 */
  uint32_t mObjectFlags;       /* +16 */
  uint8_t mTimeStampStatus;    /* +20, BL_OBJ_TIMESTAMPSTATUS_FLAG_* */
  uint8_t mReserved1;          /* +21 */
  uint16_t mObjectVersion;     /* +22 */
  uint64_t mObjectTimeStamp;   /* +24 */
  uint64_t mOriginalTimeStamp; /* +32 */
} VBLObjectHeader2;

/* Header version 3. 32 bytes, alignment 8. */
typedef struct VBLVarObjectHeader_t {
  VBLObjectHeaderBase mBase;  /* +0 */
  uint32_t mObjectFlags;      /* +16 */
  uint16_t mObjectStaticSize; /* +20 */
  uint16_t mObjectVersion;    /* +22 */
  uint64_t mObjectTimeStamp;  /* +24 */
} VBLVarObjectHeader;

/* The CAN FD extended bit timing block BLExtFrameDataPtr points to
 * (CAN_and_General section 3.4); its members are declared with the CAN
 * structures. */
typedef struct VBLCANFDExtFrameData_t VBLCANFDExtFrameData;

/* ------------------------------------------------------------------------ */
/* File statistics (docs/format-notes.md section 17)                        */
/* ------------------------------------------------------------------------ */

/* Filled by BLGetFileStatistics. The caller sets mStatisticsSize first.
 * 32 bytes, alignment 8. */
typedef struct VBLFileStatistics_t {
  uint32_t mStatisticsSize;       /* +0 */
  uint8_t mApplicationID;         /* +4, BL_APPID_* */
  uint8_t mApplicationMajor;      /* +5 */
  uint8_t mApplicationMinor;      /* +6 */
  uint8_t mApplicationBuild;      /* +7 */
  uint64_t mFileSize;             /* +8 */
  uint64_t mUncompressedFileSize; /* +16 */
  uint32_t mObjectCount;          /* +24 */
  uint32_t mObjectsRead;          /* +28 */
} VBLFileStatistics;

/* Filled by BLGetFileStatisticsEx: the same 32 bytes, the two times, and 72
 * reserved bytes. 136 bytes, alignment 8. */
typedef struct VBLFileStatisticsEx_t {
  uint32_t mStatisticsSize;          /* +0 */
  uint8_t mApplicationID;            /* +4 */
  uint8_t mApplicationMajor;         /* +5 */
  uint8_t mApplicationMinor;         /* +6 */
  uint8_t mApplicationBuild;         /* +7 */
  uint64_t mFileSize;                /* +8 */
  uint64_t mUncompressedFileSize;    /* +16 */
  uint32_t mObjectCount;             /* +24 */
  uint32_t mObjectsRead;             /* +28 */
  SYSTEMTIME mMeasurementStartTime;  /* +32 */
  SYSTEMTIME mLastObjectTime;        /* +48 */
  uint32_t mReserved[18];            /* +64 */
} VBLFileStatisticsEx;

/* ------------------------------------------------------------------------ */
/* Function-like macros (docs/format-notes.md section 17)                   */
/* ------------------------------------------------------------------------ */

/* The flags byte of the CAN message objects (CAN_and_General section 3.2.1):
 * direction in bits 0-3, error frame not sent (NERR) in bit 5, wake-up in
 * bit 6, remote frame (RTR) in bit 7. Each result is an unsigned char
 * (uint8_t); a one-bit argument counts by its bit 0 only. */
#define CAN_MSG_DIR(f) BLFX_INT_CAST_(uint8_t, BLFX_U32_(f) & 0xFu)
#define CAN_MSG_RTR(f) BLFX_INT_CAST_(uint8_t, (BLFX_U32_(f) >> 7) & 1u)
#define CAN_MSG_WU(f) BLFX_INT_CAST_(uint8_t, (BLFX_U32_(f) >> 6) & 1u)
#define CAN_MSG_NERR(f) BLFX_INT_CAST_(uint8_t, (BLFX_U32_(f) >> 5) & 1u)
#define CAN_MSG_FLAGS(dir, rtr) \
  BLFX_INT_CAST_(uint8_t, (BLFX_U32_(dir) & 0xFu) | ((BLFX_U32_(rtr) & 1u) << 7))
#define CAN_MSG_FLAGS_EXT(dir, rtr, wu, nerr)                                   \
  BLFX_INT_CAST_(uint8_t, (BLFX_U32_(dir) & 0xFu) | ((BLFX_U32_(rtr) & 1u) << 7) | \
                              ((BLFX_U32_(wu) & 1u) << 6) | ((BLFX_U32_(nerr) & 1u) << 5))

/* CAN FD flag bits: EDL in bit 0, BRS in bit 1, ESI in bit 2. Each result is
 * an unsigned char. */
#define CAN_FD_MSG_EDL(f) BLFX_INT_CAST_(uint8_t, BLFX_U32_(f) & 1u)
#define CAN_FD_MSG_BRS(f) BLFX_INT_CAST_(uint8_t, (BLFX_U32_(f) >> 1) & 1u)
#define CAN_FD_MSG_ESI(f) BLFX_INT_CAST_(uint8_t, (BLFX_U32_(f) >> 2) & 1u)
#define CAN_FD_MSG_FLAGS(edl, brs, esi)                                    \
  BLFX_INT_CAST_(uint8_t, (BLFX_U32_(edl) & 1u) | ((BLFX_U32_(brs) & 1u) << 1) | \
                              ((BLFX_U32_(esi) & 1u) << 2))

/* The u32 flags of an app text object of source BL_APPTEXT_DBCHANNELINFO
 * (CAN_and_General section 3.21): version in bits 0-7, channel in bits 8-15,
 * bus type in bits 16-23, CAN FD in bit 24. The composer takes the bus type
 * second and the channel third. The extractors give an unsigned char, the
 * composer an unsigned int (uint32_t on every supported target, so the
 * bitwise result needs no outer cast). */
#define APPTEXT_DBCHANNELINFO_VERSION(f) BLFX_U8_(BLFX_U32_(f) & 0xFFu)
#define APPTEXT_DBCHANNELINFO_CHANNEL(f) BLFX_U8_((BLFX_U32_(f) >> 8) & 0xFFu)
#define APPTEXT_DBCHANNELINFO_BUSTYPE(f) BLFX_U8_((BLFX_U32_(f) >> 16) & 0xFFu)
#define APPTEXT_DBCHANNELINFO_CANFD(f) BLFX_U8_((BLFX_U32_(f) >> 24) & 1u)
#define APPTEXT_DBCHANNELINFO_FLAGS(version, bustype, channel, canfd)  \
  ((BLFX_U32_(version) & 0xFFu) | ((BLFX_U32_(channel) & 0xFFu) << 8) | \
   ((BLFX_U32_(bustype) & 0xFFu) << 16) | ((BLFX_U32_(canfd) & 1u) << 24))

/* The u32 flags of an app text object of source BL_APPTEXT_TRACELINE: source
 * (APPTEXT_TRACELINE_SOURCE_*) in bits 0-3, show in trace in bit 4, text
 * only in bit 5. The extractors give an unsigned char, the composer an
 * unsigned int. */
#define APPTEXT_TRACELINE_SOURCE(f) BLFX_U8_(BLFX_U32_(f) & 0xFu)
#define APPTEXT_TRACELINE_SHOWINTRACE(f) BLFX_U8_((BLFX_U32_(f) >> 4) & 1u)
#define APPTEXT_TRACELINE_TEXTONLY(f) BLFX_U8_((BLFX_U32_(f) >> 5) & 1u)
#define APPTEXT_TRACELINE_FLAGS(source, showInTrace, textOnly)        \
  ((BLFX_U32_(source) & 0xFu) | ((BLFX_U32_(showInTrace) & 1u) << 4) | \
   ((BLFX_U32_(textOnly) & 1u) << 5))

/* The extended bit timing block of a CAN FD 64 object (types 101 and 104,
 * CAN_and_General sections 3.4 and 3.7; docs/format-notes.md section 13).
 * BLHasExtFrameData(p) is true (1) when the extended data offset is not zero
 * and the object is long enough to hold the 8-byte block there, else false
 * (0): a bool in C++ and an int in C, the type of the && it is.
 * BLExtFrameDataPtr(p) is the object's address plus that offset, unchecked
 * (test BLHasExtFrameData first), as a VBLCANFDExtFrameData*. It is that
 * non-const pointer for a const object too, in C and C++ alike: a C macro
 * cannot carry the const through, and the address goes through uintptr_t,
 * so no cast drops a qualifier (-Wcast-qual stays quiet); do not write
 * through it into a const object.
 * Both macros evaluate p more than once (BLHasExtFrameData up to three
 * times, BLExtFrameDataPtr twice): pass an expression without side
 * effects, such as a pointer variable. */
#define BLHasExtFrameData(p)                                    \
  ((p)->mExtDataOffset != 0 &&                                 \
   BLFX_INT_CAST_(uint64_t, (p)->mHeader.mBase.mObjectSize) >= \
       BLFX_INT_CAST_(uint64_t, (p)->mExtDataOffset) + 8u)
#ifdef __cplusplus
#define BLExtFrameDataPtr(p)                                       \
  (reinterpret_cast<VBLCANFDExtFrameData*>(reinterpret_cast<uintptr_t>(p) + \
                                           static_cast<uintptr_t>((p)->mExtDataOffset)))
#else
#define BLExtFrameDataPtr(p) \
  ((VBLCANFDExtFrameData*)((uintptr_t)(p) + (uintptr_t)(p)->mExtDataOffset))
#endif

/* ------------------------------------------------------------------------ */
/* Functions                                                                */
/* ------------------------------------------------------------------------ */

/* Opening and closing. The access mode is GENERIC_READ or GENERIC_WRITE.
 * uint32_t is unsigned int on every supported target. Only names, strings
 * and BLPeekTimestamp's header are const, as in the reference interface. */
BLFX_API BLHANDLE BLFX_CALL BLCreateFile(const char* fileName, uint32_t access);
BLFX_API BLHANDLE BLFX_CALL BLCreateFileW(const wchar_t* fileName, uint32_t access);
BLFX_API BLHANDLE BLFX_CALL BLCreateFileEx(const char* fileName, uint32_t access,
                                           const char* provider, const char* host);
BLFX_API BLHANDLE BLFX_CALL BLCreateFileExW(const wchar_t* fileName, uint32_t access,
                                            const wchar_t* provider, const wchar_t* host);
BLFX_API int BLFX_CALL BLCloseHandle(BLHANDLE handle);

/* Writing. */
BLFX_API int BLFX_CALL BLSetApplication(BLHANDLE handle, uint8_t applicationId, uint8_t major,
                                        uint8_t minor, uint8_t build);
BLFX_API int BLFX_CALL BLSetWriteOptions(BLHANDLE handle, uint32_t compressionLevel,
                                         uint32_t flags);
BLFX_API int BLFX_CALL BLSetMeasurementStartTime(BLHANDLE handle, SYSTEMTIME* startTime);
BLFX_API int BLFX_CALL BLWriteObject(BLHANDLE handle, VBLObjectHeaderBase* object);
BLFX_API int BLFX_CALL BLFlushFileBuffers(BLHANDLE handle, uint32_t flags);
BLFX_API int BLFX_CALL BLSetCommentAttributeString(BLHANDLE handle, const wchar_t* name,
                                                   const wchar_t* value);

/* Reading. */
BLFX_API int BLFX_CALL BLPeekObject(BLHANDLE handle, VBLObjectHeaderBase* base);
BLFX_API int BLFX_CALL BLPeekTimestamp(BLHANDLE handle, const VBLObjectHeaderBase* base,
                                       uint64_t* timestampNs);
BLFX_API int BLFX_CALL BLSkipObject(BLHANDLE handle, VBLObjectHeaderBase* base);
BLFX_API int BLFX_CALL BLReadObjectSecure(BLHANDLE handle, VBLObjectHeaderBase* object,
                                          size_t size);
BLFX_API int BLFX_CALL BLReadObject(BLHANDLE handle, VBLObjectHeaderBase* object);
BLFX_API int BLFX_CALL BLFreeObject(BLHANDLE handle, VBLObjectHeaderBase* object);
BLFX_API int BLFX_CALL BLSeekTime(BLHANDLE handle, uint64_t timestampNs, void* argument,
                                  int(BLFX_CALLBACK_CALL* callback)(void*, float),
                                  uint16_t periodMs);

/* Statistics and comment attributes. */
BLFX_API int BLFX_CALL BLGetFileStatistics(BLHANDLE handle, VBLFileStatistics* statistics);
BLFX_API int BLFX_CALL BLGetFileStatisticsEx(BLHANDLE handle, VBLFileStatisticsEx* statistics);
BLFX_API int BLFX_CALL BLGetNumCommentAttributes(BLHANDLE handle, uint32_t* count);
BLFX_API int BLFX_CALL BLGetCommentAttributeName(BLHANDLE handle, uint32_t index,
                                                 wchar_t* name, uint32_t* sizeInBytes);
BLFX_API int BLFX_CALL BLGetCommentAttributeString(BLHANDLE handle, const wchar_t* name,
                                                   wchar_t* value, uint32_t* sizeInBytes);

#ifdef __cplusplus
}
#endif

#endif /* BLFX_BINLOG_COMPAT_H */
