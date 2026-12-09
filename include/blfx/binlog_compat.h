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
 * The header is valid C99 and C++ for GCC, Clang and MSVC; the statistics
 * structure's anonymous union and structure (VBLFileStatisticsEx) are
 * marked as an extension for GCC and Clang and have MSVC's warning 4201
 * turned off around them. The functions have C linkage and return 1 on
 * success and 0 on failure, with these exceptions (docs/format-notes.md
 * section 18): the create functions return a handle, or
 * BLINVALID_HANDLE_VALUE on failure; BLReadObject always returns 0;
 * BLFreeObject returns 0 when it released nothing, which is
 * not an error; BLEnumMetadata returns 1 on a read handle with a callback
 * also when it stopped at a damaged or unreadable part of the file (but 0
 * when memory could not be allocated); and
 * BLCloseHandle returns 0 when the writer's close failed
 * or was interrupted, the handle being closed all the same (an
 * interrupted close may still have finished the file). Three create
 * functions, BLCreateFileEx2, BLCreateFileEx2W and BLCreateFileEx3W, are
 * declared in C++ only, since they take a C++ callback interface
 * (docs/format-notes.md section 19). Their parameter
 * types, constness included, and the macros' result types are those of the
 * reference interface (docs/format-notes.md section 17).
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

/* Calling conventions and exports. 64-bit Windows and Linux have one
 * calling convention each, so both convention macros are empty there. On
 * 32-bit Windows (an experimental target, docs/format-notes.md section 20)
 * the functions are __stdcall and the seek's progress callback is called
 * with the C convention, spelled out so that a program built with another
 * default convention still declares it so.
 *
 * BLFX_C_API exports or imports the functions as BLFX_API does, except
 * while a 32-bit Windows blfx DLL is built: there a dllexport exports a
 * __stdcall function under its decorated name (_Name@N), so the functions
 * are not marked and a module-definition file alone exports them, by their
 * plain names. */
#if defined(_WIN32) && !defined(_WIN64)
#define BLFX_CALL __stdcall
#define BLFX_CALLBACK_CALL __cdecl
#if defined(blfx_EXPORTS)
#define BLFX_C_API
#else
#define BLFX_C_API BLFX_API
#endif
#else
#define BLFX_CALL
#define BLFX_CALLBACK_CALL
#define BLFX_C_API BLFX_API
#endif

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
#define BL_PLONGLONG int64_t*

/* BL_WCHAR is the character type of the test structure's texts
 * (VBLTestStructure) and BL_LPWSTR points to it. A program may define it
 * before it includes this header; undefined, it is wchar_t.
 * - Linux: blfx's interface takes the texts as 4-byte wchar_t units, so
 *   BL_LPWSTR and the texts stay wchar_t*, and the header fails to compile
 *   unless both BL_WCHAR and wchar_t are 4 bytes (a 2-byte BL_WCHAR, or a
 *   2-byte wchar_t as with -fshort-wchar): a program built for 2-byte
 *   units would hand blfx a buffer half the size blfx reads.
 * - Windows: a 2-byte BL_WCHAR (char16_t, say) is the texts' and
 *   BL_LPWSTR's character type, with the same units and layout as
 *   wchar_t; a BL_WCHAR of another width fails to compile here.
 * The check is a typedef of a negative-size array, valid C99 and C++
 * (docs/format-notes.md section 17). Cygwin (no _WIN32, a 2-byte wchar_t)
 * is out of scope: it takes the Linux branch and fails to compile. */
#ifndef BL_WCHAR
#define BL_WCHAR wchar_t
#endif
#if defined(_WIN32)
typedef char blfx_bl_wchar_width_check[sizeof(BL_WCHAR) == 2 ? 1 : -1];
#define BL_LPWSTR BL_WCHAR*
#else
typedef char blfx_bl_wchar_width_check[sizeof(BL_WCHAR) == 4 && sizeof(wchar_t) == 4 ? 1 : -1];
#define BL_LPWSTR wchar_t*
#endif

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
#define BL_OBJ_TYPE_VIDEOSYNC                   0x6C
#define BL_OBJ_TYPE_AFDX_ERROR_EVENT            0x6D
#define BL_OBJ_TYPE_A429_ERROR                  0x6E
#define BL_OBJ_TYPE_A429_STATUS                 0x6F
#define BL_OBJ_TYPE_A429_BUS_STATISTIC          0x70
#define BL_OBJ_TYPE_A429_MESSAGE                0x71
#define BL_OBJ_TYPE_ETHERNET_STATISTIC          0x72
#define BL_OBJ_TYPE_reserved_4                  0x73
#define BL_OBJ_TYPE_reserved_5                  0x74
#define BL_OBJ_TYPE_reserved_6                  0x75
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
#define BL_OBJ_TYPE_MACSEC_STATUS               0x86
#define BL_OBJ_TYPE_reserved_7                  0x87
#define BL_OBJ_TYPE_10BASET1S_STATUS            0x88
#define BL_OBJ_TYPE_10BASET1S_STATISTIC         0x89
#define BL_OBJ_TYPE_TUNNEL_PROTOCOL_DECODER_EVENT 0x8A
#define BL_OBJ_TYPE_CAN_XL_CHANNEL_FRAME        0x8B
#define BL_OBJ_TYPE_CAN_XL_CHANNEL_ERRORFRAME   0x8C
#define BL_OBJ_TYPE_10BASET1S_CYCLESTATISTIC    0x8D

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
#define BL_APPID_X2E                            0xD3
#define BL_APPID_CONTINENTAL                    0xD4
#define BL_APPID_HYUNDAI_KIA                    0xD5
#define BL_APPID_IAV                            0xD6
#define BL_APPID_DAIMLERTRUCK                   0xD7
#define BL_APPID_MINEBEAMITSUMI                 0xD8
#define BL_APPID_MERCEDESBENZ                   0xD9
#define BL_APPID_MONARCH_TRACTOR                0xDA
#define BL_APPID_TTTECH                         0xDB
#define BL_APPID_DSA                            0xDC
#define BL_APPID_ETAS                           0xDD
#define BL_APPID_ACTBLUE_FRANCE                 0xDE
#define BL_APPID_INSTA_AUTOMATION               0xDF
#define BL_APPID_FEVSYS                         0xE0
#define BL_APPID_CARIAD                         0xE1
#define BL_APPID_LG_ELECTRONICS                 0xE2
#define BL_APPID_ZF                             0xE3
#define BL_APPID_VITESCO                        0xE4
#define BL_APPID_PMX_ENGINEERING_GMBH           0xE5
#define BL_APPID_HONDA                          0xE6
#define BL_APPID_PREH                           0xE7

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
 * (CAN_and_General section 3.4); the structure is completed under its tag
 * with the CAN structures below. */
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
 * bytes from +64 under two spellings (docs/format-notes.md sections 17 and
 * 18): binlog 5.5.6's mReserved[18], and binlog 5.9.2's start-time
 * nanoseconds, time zone, last-object-time nanoseconds and 60 reserved
 * bytes (blfx_reserved_tail; binlog 5.9.2 names that array mReserved). The
 * array is the union's first member, so {0} zeroes all 72 bytes. 136 bytes,
 * alignment 8. */
#if defined(__GNUC__) || defined(__clang__)
#define BLFX_ANON __extension__
#else
#define BLFX_ANON
#endif
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4201) /* nameless struct/union */
#endif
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
  BLFX_ANON union {
    uint32_t mReserved[18]; /* +64, binlog 5.5.6's spelling of the 72 bytes */
    BLFX_ANON struct {
      uint32_t mMeasurementStartTimeNs; /* +64, header 0x58 */
      uint8_t mTimezoneInfoValid;       /* +68, header 0x25 bit 0 */
      uint8_t mIsDST;                   /* +69, header 0x25 bit 1 when bit 0 is set */
      int16_t mUTCOffset;               /* +70, header 0x26 when bit 0 is set: minutes east of UTC */
      uint32_t mLastObjectTimeNs;       /* +72, header 0x5C */
      uint32_t blfx_reserved_tail[15];  /* +76, zero */
    };
  };
} VBLFileStatisticsEx;
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
#undef BLFX_ANON

/* ------------------------------------------------------------------------ */
/* CAN and general object structures (CAN_and_General sections 3.2 to 3.42; */
/* docs/format-notes.md sections 12.1, 12.7, 13 and 17)                     */
/* ------------------------------------------------------------------------ */

/* Every structure below has its members in the reference interface's order
 * and spelling, reserved members included, at the offsets its compiler gave
 * them: natural alignment reproduces every one, so no packing is used. The
 * comments give each member's offset on 64-bit Windows and Linux. A pointer
 * member carries a variable part of the object in memory; on disk the part
 * follows the fixed part instead (docs/format-notes.md section 11). */

/* The CAN FD extended bit timings: arbitration phase, then data phase
 * (CAN_and_General section 3.4, the text after the member table). 8 bytes,
 * alignment 4. */
struct VBLCANFDExtFrameData_t {
  uint32_t mBTRExtArb;  /* +0 */
  uint32_t mBTRExtData; /* +4 */
};

/* Type 1, CAN message (CAN_and_General section 3.2.1). 48 bytes. */
typedef struct VBLCANMessage_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint8_t mFlags;          /* +34, CAN_MSG_* */
  uint8_t mDLC;            /* +35 */
  uint32_t mID;            /* +36 */
  uint8_t mData[8];        /* +40 */
} VBLCANMessage;

/* Type 86, CAN message 2 (CAN_and_General section 3.3). 56 bytes. */
typedef struct VBLCANMessage2_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint8_t mFlags;          /* +34 */
  uint8_t mDLC;            /* +35 */
  uint32_t mID;            /* +36 */
  uint8_t mData[8];        /* +40 */
  uint32_t mFrameLength;   /* +48 */
  uint8_t mBitCount;       /* +52 */
  uint8_t mReserved1;      /* +53 */
  uint16_t mReserved2;     /* +54 */
} VBLCANMessage2;

/* Type 100, CAN FD message: no document describes it; members by position
 * (docs/format-notes.md section 12.7). 120 bytes, 116..119 tail padding. */
typedef struct VBLCANFDMessage_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint8_t mFlags;          /* +34 */
  uint8_t mDLC;            /* +35 */
  uint32_t mID;            /* +36 */
  uint32_t mFrameLength;   /* +40 */
  uint8_t mArbBitCount;    /* +44 */
  uint8_t mCANFDFlags;     /* +45 */
  uint8_t mValidDataBytes; /* +46 */
  uint8_t mReserved1;      /* +47 */
  uint32_t mReserved2;     /* +48 */
  uint8_t mData[64];       /* +52 */
} VBLCANFDMessage;

/* Type 101, CAN FD 64 message (CAN_and_General section 3.4). On disk the data
 * is only as long as mValidDataBytes, and the extension block lies where
 * mExtDataOffset points (docs/format-notes.md section 13). 144 bytes. */
typedef struct VBLCANFDMessage64_t {
  VBLObjectHeader mHeader;            /* +0 */
  uint8_t mChannel;                   /* +32 */
  uint8_t mDLC;                       /* +33 */
  uint8_t mValidDataBytes;            /* +34 */
  uint8_t mTxCount;                   /* +35 */
  uint32_t mID;                       /* +36 */
  uint32_t mFrameLength;              /* +40 */
  uint32_t mFlags;                    /* +44 */
  uint32_t mBtrCfgArb;                /* +48 */
  uint32_t mBtrCfgData;               /* +52 */
  uint32_t mTimeOffsetBrsNs;          /* +56 */
  uint32_t mTimeOffsetCrcDelNs;       /* +60 */
  uint16_t mBitCount;                 /* +64 */
  uint8_t mDir;                       /* +66 */
  uint8_t mExtDataOffset;             /* +67 */
  uint32_t mCRC;                      /* +68 */
  uint8_t mData[64];                  /* +72 */
  VBLCANFDExtFrameData mExtFrameData; /* +136 */
} VBLCANFDMessage64;

/* Type 2, CAN error frame (CAN_and_General section 3.5). 40 bytes, 36..39
 * tail padding. */
typedef struct VBLCANErrorFrame_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint16_t mLength;        /* +34 */
} VBLCANErrorFrame;

/* Type 73, CAN error frame, extended (CAN_and_General section 3.6). 64
 * bytes. */
typedef struct VBLCANErrorFrameExt_t {
  VBLObjectHeader mHeader;   /* +0 */
  uint16_t mChannel;         /* +32 */
  uint16_t mLength;          /* +34 */
  uint32_t mFlags;           /* +36 */
  uint8_t mECC;              /* +40 */
  uint8_t mPosition;         /* +41 */
  uint8_t mDLC;              /* +42 */
  uint8_t mReserved1;        /* +43 */
  uint32_t mFrameLengthInNS; /* +44 */
  uint32_t mID;              /* +48 */
  uint16_t mFlagsExt;        /* +52 */
  uint16_t mReserved2;       /* +54 */
  uint8_t mData[8];          /* +56 */
} VBLCANErrorFrameExt;

/* Type 104, CAN FD 64 error frame (CAN_and_General section 3.7); data and
 * extension block as in type 101. 152 bytes, 148..151 tail padding. */
typedef struct VBLCANFDErrorFrame64_t {
  VBLObjectHeader mHeader;            /* +0 */
  uint8_t mChannel;                   /* +32 */
  uint8_t mDLC;                       /* +33 */
  uint8_t mValidDataBytes;            /* +34 */
  uint8_t mECC;                       /* +35 */
  uint16_t mFlags;                    /* +36 */
  uint16_t mErrorCodeExt;             /* +38 */
  uint16_t mExtFlags;                 /* +40 */
  uint8_t mExtDataOffset;             /* +42 */
  uint8_t reserved1;                  /* +43 */
  uint32_t mID;                       /* +44 */
  uint32_t mFrameLength;              /* +48 */
  uint32_t mBtrCfgArb;                /* +52 */
  uint32_t mBtrCfgData;               /* +56 */
  uint32_t mTimeOffsetBrsNs;          /* +60 */
  uint32_t mTimeOffsetCrcDelNs;       /* +64 */
  uint32_t mCRC;                      /* +68 */
  uint16_t mErrorPosition;            /* +72 */
  uint16_t mReserved2;                /* +74 */
  uint8_t mData[64];                  /* +76 */
  VBLCANFDExtFrameData mExtFrameData; /* +140 */
} VBLCANFDErrorFrame64;

/* Type 3, CAN overload frame (CAN_and_General section 3.8). 40 bytes, 36..39
 * tail padding. */
typedef struct VBLCANOverloadFrame_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint16_t mDummy;         /* +34 */
} VBLCANOverloadFrame;

/* Type 4, CAN driver statistic (CAN_and_General section 3.9). 64 bytes,
 * 60..63 tail padding. */
typedef struct VBLCANDriverStatistic_t {
  VBLObjectHeader mHeader;        /* +0 */
  uint16_t mChannel;              /* +32 */
  uint16_t mBusLoad;              /* +34 */
  uint32_t mStandardDataFrames;   /* +36 */
  uint32_t mExtendedDataFrames;   /* +40 */
  uint32_t mStandardRemoteFrames; /* +44 */
  uint32_t mExtendedRemoteFrames; /* +48 */
  uint32_t mErrorFrames;          /* +52 */
  uint32_t mOverloadFrames;       /* +56 */
} VBLCANDriverStatistic;

/* Type 31, CAN driver error (CAN_and_General section 3.10). 40 bytes. */
typedef struct VBLCANDriverError_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint8_t mTXErrors;       /* +34 */
  uint8_t mRXErrors;       /* +35 */
  uint32_t mErrorCode;     /* +36 */
} VBLCANDriverError;

/* Type 74, CAN driver error, extended (CAN_and_General section 3.11). 64
 * bytes. */
typedef struct VBLCANDriverErrorExt_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint8_t mTXErrors;       /* +34 */
  uint8_t mRXErrors;       /* +35 */
  uint32_t mErrorCode;     /* +36 */
  uint32_t mFlags;         /* +40 */
  uint8_t mState;          /* +44 */
  uint8_t mReserved1;      /* +45 */
  uint16_t mReserved2;     /* +46 */
  uint32_t mReserved3[4];  /* +48 */
} VBLCANDriverErrorExt;

/* Type 44, CAN driver hardware sync (CAN_and_General section 3.12). 40
 * bytes, 36..39 tail padding. */
typedef struct VBLCANDriverHwSync_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint8_t mFlags;          /* +34, BL_HWSYNC_FLAGS_* */
  uint8_t mDummy;          /* +35 */
} VBLCANDriverHwSync;

/* Type 129, CAN settings changed (CAN_and_General section 3.13): the new bit
 * timings in the extended bit timing block. 48 bytes, 35 an alignment gap,
 * 44..47 tail padding. */
typedef struct VBLCANSettingsChanged_t {
  VBLObjectHeader mHeader;          /* +0 */
  uint16_t mChannel;                /* +32 */
  uint8_t mChangedType;             /* +34 */
  VBLCANFDExtFrameData mBitTimings; /* +36 */
} VBLCANSettingsChanged;

/* Types 6 to 9, environment variable (CAN_and_General section 3.14): the
 * name (mNameLength bytes) and the value (mDataLength bytes). 56 bytes. */
typedef struct VBLEnvironmentVariable_t {
  VBLObjectHeader mHeader; /* +0 */
  uint32_t mNameLength;    /* +32 */
  uint32_t mDataLength;    /* +36 */
  char* mName;             /* +40 */
  uint8_t* mData;          /* +48 */
} VBLEnvironmentVariable;

/* Type 72, system variable (CAN_and_General section 3.15). 72 bytes. */
typedef struct VBLSystemVariable_t {
  VBLObjectHeader mHeader;  /* +0 */
  uint32_t mType;           /* +32, BL_SYSVAR_TYPE_* */
  uint32_t mRepresentation; /* +36 */
  uint32_t mReserved[2];    /* +40 */
  uint32_t mNameLength;     /* +48 */
  uint32_t mDataLength;     /* +52 */
  char* mName;              /* +56 */
  uint8_t* mData;           /* +64 */
} VBLSystemVariable;

/* Type 46, GPS event (CAN_and_General section 3.16). 80 bytes. */
typedef struct VBLGPSEvent_t {
  VBLObjectHeader mHeader; /* +0 */
  uint32_t mFlags;         /* +32 */
  uint16_t mChannel;       /* +36 */
  uint16_t mReserved;      /* +38 */
  double mLatitude;        /* +40 */
  double mLongitude;       /* +48 */
  double mAltitude;        /* +56 */
  double mSpeed;           /* +64 */
  double mCourse;          /* +72 */
} VBLGPSEvent;

/* Type 93, WLAN frame (CAN_and_General section 3.17): mFrameLength bytes of
 * frame data. 56 bytes, 44..47 an alignment gap. */
typedef struct VBLWlanFrame_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint16_t mFlags;         /* +34 */
  uint8_t mDir;            /* +36 */
  uint8_t mRadioChannel;   /* +37 */
  int16_t mSignalStrength; /* +38 */
  uint16_t mSignalQuality; /* +40 */
  uint16_t mFrameLength;   /* +42 */
  uint8_t* mFrameData;     /* +48 */
} VBLWlanFrame;

/* Type 94, WLAN statistic (CAN_and_General section 3.18). 64 bytes, 60..63
 * tail padding. */
typedef struct VBLWlanStatistic_t {
  VBLObjectHeader mHeader;  /* +0 */
  uint16_t mChannel;        /* +32 */
  uint16_t mFlags;          /* +34 */
  uint32_t mRxPacketCount;  /* +36 */
  uint32_t mRxByteCount;    /* +40 */
  uint32_t mTxPacketCount;  /* +44 */
  uint32_t mTxByteCount;    /* +48 */
  uint32_t mCollisionCount; /* +52 */
  uint32_t mErrorCount;     /* +56 */
} VBLWlanStatistic;

/* Type 128, trigger condition (CAN_and_General section 3.19), with the
 * version-3 header: a static part with the state and the two text lengths,
 * and a dynamic part with the two texts. Each part is a member of a
 * structure type of its own; the reference interface names those two types,
 * but their names are not known here, so they are declared without a tag
 * (docs/format-notes.md section 17). 64 bytes, 44..47 an alignment gap. */
typedef struct VBLTriggerCondition_t {
  VBLVarObjectHeader mHeader;         /* +0 */
  struct {
    uint32_t mState;                  /* +32, BL_TC_STATUS_* */
    uint32_t mTriggerBlockNameLength; /* +36 */
    uint32_t mTriggerConditionLength; /* +40 */
  } mStatic;                          /* +32, 12 bytes */
  struct {
    char* mTriggerBlockName;          /* +48 */
    char* mTriggerCondition;          /* +56 */
  } mDynamic;                         /* +48, 16 bytes */
} VBLTriggerCondition;

/* The bit timing of one CAN XL phase (CAN_and_General sections 3.39 and
 * 3.40, 2026 edition). 16 bytes, no gap. */
typedef struct VBLCANXLBitTimingData_t {
  uint64_t mBitTimingConfiguration;  /* +0, TSEG1, TSEG2, SJW */
  uint64_t mHardwareChannelSettings; /* +8, prescaler, quartz MHz */
} VBLCANXLBitTimingData;

/* Type 139, CAN XL channel frame (CAN_and_General section 3.39, 2026
 * edition), with the version-3 header: a static part and a dynamic part
 * holding mDataLength data bytes. Each part is a member of a structure type
 * of its own, tagged as the reference interface tags it (in C++ the tags
 * are members of the outer structure). 144 bytes, also on 32-bit Windows
 * (unverified: a 4-byte pointer, then 4 bytes of tail padding); gaps in the
 * static part at 35, 42..43, 49, 59 and 65..67. */
typedef struct VBLCANXLChannelFrame_t {
  VBLVarObjectHeader mHeader;             /* +0 */
  struct VBLCANXLBitTimingDataStatic_t {
    uint8_t mChannel;                     /* +32 */
    uint8_t mTxCount;                     /* +33 */
    uint8_t mDir;                         /* +34 */
    uint32_t mFrameLength;                /* +36 */
    uint16_t mBitCount;                   /* +40 */
    uint32_t mID;                         /* +44 */
    uint8_t mSDT;                         /* +48 */
    uint16_t mDLC;                        /* +50 */
    uint16_t mDataLength;                 /* +52 */
    uint16_t mSBC;                        /* +54 */
    uint16_t mPCRC;                       /* +56 */
    uint8_t mVCID;                        /* +58 */
    uint32_t mAF;                         /* +60 */
    uint8_t mStuffCount;                  /* +64 */
    uint32_t mFCRC;                       /* +68 */
    uint32_t mTimeOffsetBrsNs;            /* +72 */
    uint32_t mTimeOffsetCrcDelNs;         /* +76 */
    uint32_t mFlags;                      /* +80 */
    uint32_t mReserved;                   /* +84 */
    VBLCANXLBitTimingData mArbitrationData; /* +88 */
    VBLCANXLBitTimingData mFDPhaseData;   /* +104 */
    VBLCANXLBitTimingData mXLPhaseData;   /* +120 */
  } mStatic;                              /* +32, 104 bytes */
  struct VBLCANXLBitTimingDataDynamic_t {
    char* mData;                          /* +136 */
  } mDynamic;                             /* +136, 8 bytes */
} VBLCANXLChannelFrame;

/* Type 140, CAN XL channel error frame (CAN_and_General section 3.40, 2026
 * edition), with the version-3 header, as type 139. 152 bytes, also on
 * 32-bit Windows (unverified); gaps in the static part at 33..35, 67,
 * 78..79 and 92..95. */
typedef struct VBLCANXLChannelErrorFrame_t {
  VBLVarObjectHeader mHeader;             /* +0 */
  struct VBLCANXLChannelErrorFrameStatic_t {
    uint8_t mChannel;                     /* +32 */
    uint32_t mValidityFlags;              /* +36 */
    uint16_t mErrorCode;                  /* +40 */
    uint16_t mErrorPosition;              /* +42 */
    uint32_t mMessageFlags;               /* +44 */
    uint32_t mFrameLength;                /* +48 */
    uint32_t mID;                         /* +52 */
    uint8_t mADS;                         /* +56 */
    uint8_t mSDT;                         /* +57 */
    uint16_t mDLC;                        /* +58 */
    uint16_t mDataLength;                 /* +60 */
    uint16_t mSBC;                        /* +62 */
    uint16_t mPCRC;                       /* +64 */
    uint8_t mVCID;                        /* +66 */
    uint32_t mAF;                         /* +68 */
    uint32_t mFCRC;                       /* +72 */
    uint8_t mFCP;                         /* +76 */
    uint8_t mDAS;                         /* +77 */
    uint32_t mTimeOffsetArb2DataNs;       /* +80 */
    uint32_t mTimeOffsetData2ArbNs;       /* +84 */
    uint32_t mReserved;                   /* +88 */
    VBLCANXLBitTimingData mArbitrationData; /* +96 */
    VBLCANXLBitTimingData mFDPhaseData;   /* +112 */
    VBLCANXLBitTimingData mXLPhaseData;   /* +128 */
  } mStatic;                              /* +32, 112 bytes */
  struct VBLCANXLChannelErrorFrameDynamic_t {
    char* mData;                          /* +144 */
  } mDynamic;                             /* +144, 8 bytes */
} VBLCANXLChannelErrorFrame;

/* Type 5, application trigger (CAN_and_General section 3.20); the two
 * trigger times are 8 bytes wide (docs/format-notes.md section 12.1). 56
 * bytes. */
typedef struct VBLAppTrigger_t {
  VBLObjectHeader mHeader;   /* +0 */
  uint64_t mPreTriggerTime;  /* +32 */
  uint64_t mPostTriggerTime; /* +40 */
  uint16_t mChannel;         /* +48 */
  uint16_t mFlags;           /* +50, BL_TRIGGER_FLAG_* */
  uint32_t mAppSecific2;     /* +52 */
} VBLAppTrigger;

/* Type 65, app text (CAN_and_General section 3.21): mTextLength bytes of
 * text. 56 bytes, 44..47 an alignment gap. */
typedef struct VBLAppText_t {
  VBLObjectHeader mHeader; /* +0 */
  uint32_t mSource;        /* +32, BL_APPTEXT_* */
  uint32_t mReserved;      /* +36, APPTEXT_* flags */
  uint32_t mTextLength;    /* +40 */
  char* mText;             /* +48 */
} VBLAppText;

/* Type 92, event comment (CAN_and_General section 3.22). 48 bytes. */
typedef struct VBLEventComment_t {
  VBLObjectHeader mHeader;      /* +0 */
  uint32_t mCommentedEventType; /* +32 */
  uint32_t mTextLength;         /* +36 */
  char* mText;                  /* +40 */
} VBLEventComment;

/* Type 96, global marker (CAN_and_General section 3.23): three texts. 88
 * bytes, 45..47 and 60..63 alignment gaps. */
typedef struct VBLGlobalMarker_t {
  VBLObjectHeader mHeader;      /* +0 */
  uint32_t mCommentedEventType; /* +32 */
  uint32_t mForegroundColor;    /* +36 */
  uint32_t mBackgroundColor;    /* +40 */
  uint8_t mIsRelocatable;       /* +44 */
  uint32_t mGroupNameLength;    /* +48 */
  uint32_t mMarkerNameLength;   /* +52 */
  uint32_t mDescriptionLength;  /* +56 */
  char* mGroupName;             /* +64 */
  char* mMarkerName;            /* +72 */
  char* mDescription;           /* +80 */
} VBLGlobalMarker;

/* Type 97, AFDX frame (CAN_and_General section 3.24): mPayLoadLength bytes
 * of payload. 80 bytes; 55, 58..59 and 66..71 alignment gaps. */
typedef struct VBLAfdxFrame_t {
  VBLObjectHeader mHeader;        /* +0 */
  uint8_t mSourceAddress[6];      /* +32 */
  uint16_t mChannel;              /* +38 */
  uint8_t mDestinationAddress[6]; /* +40 */
  uint16_t mDir;                  /* +46 */
  uint16_t mType;                 /* +48 */
  uint16_t mTPID;                 /* +50 */
  uint16_t mTCI;                  /* +52 */
  uint8_t mEthChannel;            /* +54 */
  uint16_t mAfdxFlags;            /* +56 */
  uint32_t mBAGusec;              /* +60 */
  uint16_t mPayLoadLength;        /* +64 */
  uint8_t* mPayLoad;              /* +72 */
} VBLAfdxFrame;

/* Type 98, AFDX statistic (CAN_and_General section 3.25). 88 bytes. */
typedef struct VBLAfdxStatistic_t {
  VBLObjectHeader mHeader;                   /* +0 */
  uint16_t mChannel;                         /* +32 */
  uint16_t mFlags;                           /* +34 */
  uint32_t mRxPacketCount;                   /* +36 */
  uint32_t mRxByteCount;                     /* +40 */
  uint32_t mTxPacketCount;                   /* +44 */
  uint32_t mTxByteCount;                     /* +48 */
  uint32_t mCollisionCount;                  /* +52 */
  uint32_t mErrorCount;                      /* +56 */
  uint32_t mStatDroppedRedundantPacketCount; /* +60 */
  uint32_t mStatRedundantErrorPacketCount;   /* +64 */
  uint32_t mStatIntegrityErrorPacketCount;   /* +68 */
  uint32_t mStatAvrgPeriodMsec;              /* +72 */
  uint32_t mStatAvrgJitterMysec;             /* +76 */
  uint32_t mVLId;                            /* +80 */
  uint32_t mStatDuration;                    /* +84 */
} VBLAfdxStatistic;

/* Type 107, AFDX bus statistic (CAN_and_General section 3.26). 96 bytes,
 * 90..95 tail padding. */
typedef struct VBLAfdxBusStatistic_t {
  VBLObjectHeader mHeader;          /* +0 */
  uint16_t mChannel;                /* +32 */
  uint16_t mFlags;                  /* +34 */
  uint32_t mStatDuration;           /* +36 */
  uint32_t mStatRxPacketCountHW;    /* +40 */
  uint32_t mStatTxPacketCountHW;    /* +44 */
  uint32_t mStatRxErrorCountHW;     /* +48 */
  uint32_t mStatTxErrorCountHW;     /* +52 */
  uint32_t mStatRxBytesHW;          /* +56 */
  uint32_t mStatTxBytesHW;          /* +60 */
  uint32_t mStatRxPacketCount;      /* +64 */
  uint32_t mStatTxPacketCount;      /* +68 */
  uint32_t mStatDroppedPacketCount; /* +72 */
  uint32_t mStatInvalidPacketCount; /* +76 */
  uint32_t mStatLostPacketCount;    /* +80 */
  uint8_t mLine;                    /* +84 */
  uint8_t mLinkStatus;              /* +85 */
  uint16_t mLinkSpeed;              /* +86 */
  uint16_t mLinkLost;               /* +88 */
} VBLAfdxBusStatistic;

/* The status of one AFDX line, held twice by type 106 (CAN_and_General
 * section 3.27). 16 bytes, alignment 4, 10..11 an alignment gap. */
typedef struct VBLAfdxLineStatus_t {
  uint16_t mFlags;      /* +0 */
  uint8_t mLinkStatus;  /* +2 */
  uint8_t mEthernetPhy; /* +3 */
  uint8_t mDuplex;      /* +4 */
  uint8_t mMdi;         /* +5 */
  uint8_t mConnector;   /* +6 */
  uint8_t mClockMode;   /* +7 */
  uint8_t mPairs;       /* +8 */
  uint8_t mReserved;    /* +9 */
  uint32_t mBitrate;    /* +12 */
} VBLAfdxLineStatus;

/* Type 106, AFDX status (CAN_and_General section 3.28). 72 bytes, 34..35 an
 * alignment gap, 68..71 tail padding. */
typedef struct VBLAfdxStatus_t {
  VBLObjectHeader mHeader;    /* +0 */
  uint16_t mChannel;          /* +32 */
  VBLAfdxLineStatus mStatusA; /* +36 */
  VBLAfdxLineStatus mStatusB; /* +52 */
} VBLAfdxStatus;

/* Type 109, AFDX error event (CAN_and_General section 3.29): two texts of
 * BL_AFDX_ERRORTEXT_LEN characters. 1064 bytes. */
typedef struct VBLAfdxErrorEvent_t {
  VBLObjectHeader mHeader;     /* +0 */
  uint16_t mChannel;           /* +32 */
  uint16_t mErrorLevel;        /* +34 */
  uint32_t mSourceIdentifier;  /* +36 */
  char mErrorText[512];        /* +40 */
  char mErrorAttributes[512];  /* +552 */
} VBLAfdxErrorEvent;

/* Type 113, A429 message (CAN_and_General section 3.30), with a reserved
 * byte the document does not list and the frame gap 8 bytes wide
 * (docs/format-notes.md section 12.1). 88 bytes; 50..55 and 70..71
 * alignment gaps, 84..87 tail padding. */
typedef struct VBLA429Message_t {
  VBLObjectHeader mHeader;    /* +0 */
  uint8_t mA429Data[4];       /* +32 */
  uint16_t mChannel;          /* +36 */
  uint8_t mDir;               /* +38 */
  uint8_t mReserved;          /* +39 */
  uint32_t mBitrate;          /* +40 */
  int32_t mErrReason;         /* +44 */
  uint16_t mErrPosition;      /* +48 */
  uint64_t mFrameGap;         /* +56 */
  uint32_t mFrameLength;      /* +64 */
  uint16_t mMsgCtrl;          /* +68 */
  uint32_t mCycleTime;        /* +72 */
  uint32_t mError;            /* +76 */
  uint32_t mBitLenOfLastBit;  /* +80 */
} VBLA429Message;

/* Type 110, A429 error event (CAN_and_General section 3.31; the interface
 * names the structure VBLA429Error): two texts of BL_A429_ERRORTEXT_LEN
 * characters. 1072 bytes, 1068..1071 tail padding. */
typedef struct VBLA429Error_t {
  VBLObjectHeader mHeader;     /* +0 */
  uint16_t mChannel;           /* +32 */
  uint16_t mErrorType;         /* +34 */
  uint32_t mSourceIdentifier;  /* +36 */
  uint32_t mErrReason;         /* +40 */
  char mErrorText[512];        /* +44 */
  char mErrorAttributes[512];  /* +556 */
} VBLA429Error;

/* Type 111, A429 status (CAN_and_General section 3.32). 56 bytes; 35 and
 * 38..39 alignment gaps. */
typedef struct VBLA429Status_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint8_t mDir;            /* +34 */
  uint16_t mParity;        /* +36 */
  uint32_t mMinGap;        /* +40 */
  uint32_t mBitrate;       /* +44 */
  uint32_t mMinBitrate;    /* +48 */
  uint32_t mMaxBitrate;    /* +52 */
} VBLA429Status;

/* Type 112, A429 bus statistic (CAN_and_General section 3.33). 584 bytes; 35
 * an alignment gap. */
typedef struct VBLA429BusStatistic_t {
  VBLObjectHeader mHeader;     /* +0 */
  uint16_t mChannel;           /* +32 */
  uint8_t mDir;                /* +34 */
  uint32_t mBusLoad;           /* +36 */
  uint32_t mDataTotal;         /* +40 */
  uint32_t mErrorTotal;        /* +44 */
  uint32_t mBitrate;           /* +48 */
  uint16_t mParityErrors;      /* +52 */
  uint16_t mBitrateErrors;     /* +54 */
  uint16_t mGapErrors;         /* +56 */
  uint16_t mLineErrors;        /* +58 */
  uint16_t mFormatErrors;      /* +60 */
  uint16_t mDutyFactorErrors;  /* +62 */
  uint16_t mWordLenErrors;     /* +64 */
  uint16_t mCodingErrors;      /* +66 */
  uint16_t mIdleErrors;        /* +68 */
  uint16_t mLevelErrors;       /* +70 */
  uint16_t mLabelCount[256];   /* +72 */
} VBLA429BusStatistic;

/* Type 118, test structure (CAN_and_General section 3.34): three texts of
 * wide characters, the lengths counting characters (docs/format-notes.md
 * section 14); each text is a BL_LPWSTR (above). 88 bytes, 38..39 and
 * 60..63 alignment gaps. */
typedef struct VBLTestStructure_t {
  VBLObjectHeader mHeader;             /* +0 */
  uint32_t mExecutingObjectIdentity;   /* +32 */
  uint16_t mType;                      /* +36, BL_TESTSTRUCT_TYPE_* */
  uint32_t mUniqueNo;                  /* +40 */
  uint16_t mAction;                    /* +44, BL_TESTSTRUCT_ACTION_* */
  uint16_t mResult;                    /* +46, BL_TESTSTRUCT_VERDICT_* */
  uint32_t mExecutingObjectNameLength; /* +48 */
  uint32_t mNameLength;                /* +52 */
  uint32_t mTextLength;                /* +56 */
  BL_LPWSTR mExecutingObjectName;      /* +64 */
  BL_LPWSTR mName;                     /* +72 */
  BL_LPWSTR mText;                     /* +80 */
} VBLTestStructure;

/* Type 125, data lost begin (CAN_and_General section 3.35). 40 bytes, 36..39
 * tail padding. */
typedef struct VBLDataLostBegin_t {
  VBLObjectHeader mHeader;   /* +0 */
  uint32_t mQueueIdentifier; /* +32, BL_DL_QI_* */
} VBLDataLostBegin;

/* Type 126, data lost end (CAN_and_General section 3.36); the first lost
 * object's time stamp is 8 bytes wide (docs/format-notes.md section 12.1).
 * 56 bytes, 36..39 an alignment gap, 52..55 tail padding. */
typedef struct VBLDataLostEnd_t {
  VBLObjectHeader mHeader;            /* +0 */
  uint32_t mQueueIdentifier;          /* +32 */
  uint64_t mFirstObjectLostTimeStamp; /* +40 */
  uint32_t mNumberOfLostEvents;       /* +48 */
} VBLDataLostEnd;

/* Type 127, water mark event (CAN_and_General section 3.37). 40 bytes,
 * 36..39 tail padding. */
typedef struct VBLWaterMarkEvent_t {
  VBLObjectHeader mHeader; /* +0 */
  uint32_t mQueueState;    /* +32, BL_WM_QS_STATUS_* */
} VBLWaterMarkEvent;

/* Type 138, tunnel protocol decoder event (CAN_and_General section 3.41,
 * 2026 edition). 56 bytes, 52..55 tail padding. */
typedef struct VBLTunnelProtocolDecoderEvent_t {
  VBLObjectHeader mHeader; /* +0 */
  uint32_t mDecoderType;   /* +32 */
  uint32_t mEventType;     /* +36 */
  uint32_t mDeviceId;      /* +40 */
  uint32_t mStreamId;      /* +44 */
  uint32_t mInterfaceId;   /* +48 */
} VBLTunnelProtocolDecoderEvent;

/* Type 108, video sync (CAN_and_General section 3.42, 2026 edition): a video
 * frame number for the time stamp in the header. 40 bytes. */
typedef struct VBLVideoSync_t {
  VBLObjectHeader mHeader; /* +0 */
  uint64_t mFrameNumber;   /* +32 */
} VBLVideoSync;

/* ------------------------------------------------------------------------ */
/* Ethernet object structures (Ethernet sections 3.1 to 3.13;              */
/* docs/format-notes.md sections 12.2 and 17)                               */
/* ------------------------------------------------------------------------ */

/* Type 71, Ethernet frame (Ethernet section 3.1): mPayLoadLength bytes of
 * payload. 64 bytes. */
typedef struct VBLEthernetFrame_t {
  VBLObjectHeader mHeader;        /* +0 */
  uint8_t mSourceAddress[6];      /* +32 */
  uint16_t mChannel;              /* +38 */
  uint8_t mDestinationAddress[6]; /* +40 */
  uint16_t mDir;                  /* +46 */
  uint16_t mType;                 /* +48 */
  uint16_t mTPID;                 /* +50 */
  uint16_t mTCI;                  /* +52 */
  uint16_t mPayLoadLength;        /* +54 */
  uint8_t* mPayLoad;              /* +56 */
} VBLEthernetFrame;

/* Type 103, Ethernet status (Ethernet section 3.2). 56 bytes. */
typedef struct VBLEthernetStatus_t {
  VBLObjectHeader mHeader;  /* +0 */
  uint16_t mChannel;        /* +32 */
  uint16_t mFlags;          /* +34 */
  uint8_t mLinkStatus;      /* +36 */
  uint8_t mEthernetPhy;     /* +37 */
  uint8_t mDuplex;          /* +38 */
  uint8_t mMdi;             /* +39 */
  uint8_t mConnector;       /* +40 */
  uint8_t mClockMode;       /* +41 */
  uint8_t mPairs;           /* +42 */
  uint8_t mHardwareChannel; /* +43 */
  uint32_t mBitrate;        /* +44 */
  uint64_t mLinkUpDuration; /* +48 */
} VBLEthernetStatus;

/* Type 133, Ethernet PHY state (Ethernet section 3.3). 40 bytes, 39 tail
 * padding. */
typedef struct VBLEthernetPhyState_t {
  VBLObjectHeader mHeader;  /* +0 */
  uint16_t mChannel;        /* +32 */
  uint16_t mFlags;          /* +34 */
  uint8_t mPhyState;        /* +36 */
  uint8_t mPhyEvent;        /* +37 */
  uint8_t mHardwareChannel; /* +38 */
} VBLEthernetPhyState;

/* Type 114, Ethernet statistic (Ethernet section 3.4; the interface spells
 * the Tx byte counter mXmitBytes_HW). 104 bytes; 34..39 an alignment gap,
 * 100..103 tail padding. */
typedef struct VBLEthernetStatistic_t {
  VBLObjectHeader mHeader;   /* +0 */
  uint16_t mChannel;         /* +32 */
  uint64_t mRcvOk_HW;        /* +40 */
  uint64_t mXmitOk_HW;       /* +48 */
  uint64_t mRcvError_HW;     /* +56 */
  uint64_t mXmitError_HW;    /* +64 */
  uint64_t mRcvBytes_HW;     /* +72 */
  uint64_t mXmitBytes_HW;    /* +80 */
  uint64_t mRcvNoBuffer_HW;  /* +88 */
  int16_t mSQI;              /* +96, signed */
  uint16_t mHardwareChannel; /* +98 */
} VBLEthernetStatistic;

/* Type 102, Ethernet Rx error (Ethernet section 3.5): mFrameDataLength bytes
 * of frame data, and a reserved member at 46 the document does not list
 * (docs/format-notes.md section 12.2). 64 bytes, 52..55 an alignment gap. */
typedef struct VBLEthernetRxError_t {
  VBLObjectHeader mHeader;   /* +0 */
  uint16_t mStructLength;    /* +32 */
  uint16_t mChannel;         /* +34 */
  uint16_t mDir;             /* +36 */
  uint16_t mHardwareChannel; /* +38 */
  uint32_t mFcs;             /* +40 */
  uint16_t mFrameDataLength; /* +44 */
  uint16_t mReserved2;       /* +46 */
  uint32_t mError;           /* +48 */
  uint8_t* mFrameData;       /* +56 */
} VBLEthernetRxError;

/* Type 120, Ethernet frame ex (Ethernet section 3.6): mFrameLength bytes of
 * frame data. 72 bytes. */
typedef struct VBLEthernetFrameEx_t {
  VBLObjectHeader mHeader;   /* +0 */
  uint16_t mStructLength;    /* +32 */
  uint16_t mFlags;           /* +34 */
  uint16_t mChannel;         /* +36 */
  uint16_t mHardwareChannel; /* +38 */
  uint64_t mFrameDuration;   /* +40 */
  uint32_t mFrameChecksum;   /* +48 */
  uint16_t mDir;             /* +52 */
  uint16_t mFrameLength;     /* +54 */
  uint32_t mFrameHandle;     /* +56 */
  uint32_t mReserved;        /* +60 */
  uint8_t* mFrameData;       /* +64 */
} VBLEthernetFrameEx;

/* Type 121, Ethernet frame forwarded (Ethernet section 3.7): the same
 * structure type as type 120's. */
typedef VBLEthernetFrameEx VBLEthernetFrameForwarded;

/* Type 122, Ethernet error ex (Ethernet section 3.8): as type 120, the
 * error code at 60 in place of the reserved member. 72 bytes. */
typedef struct VBLEthernetErrorEx_t {
  VBLObjectHeader mHeader;   /* +0 */
  uint16_t mStructLength;    /* +32 */
  uint16_t mFlags;           /* +34 */
  uint16_t mChannel;         /* +36 */
  uint16_t mHardwareChannel; /* +38 */
  uint64_t mFrameDuration;   /* +40 */
  uint32_t mFrameChecksum;   /* +48 */
  uint16_t mDir;             /* +52 */
  uint16_t mFrameLength;     /* +54 */
  uint32_t mFrameHandle;     /* +56 */
  uint32_t mError;           /* +60 */
  uint8_t* mFrameData;       /* +64 */
} VBLEthernetErrorEx;

/* Type 123, Ethernet error forwarded (Ethernet section 3.9): the same
 * structure type as type 122's. */
typedef VBLEthernetErrorEx VBLEthernetErrorForwarded;

/* Type 134, MACsec status (Ethernet section 3.10, 2026 edition). 48 bytes,
 * 43 an alignment gap. */
typedef struct VBLMacsecStatus_t {
  VBLObjectHeader mHeader;  /* +0 */
  uint16_t mChannel;        /* +32 */
  uint16_t mFlags;          /* +34 */
  uint8_t mLinkStatus;      /* +36 */
  uint8_t mAddr[6];         /* +37 */
  uint16_t mPort;           /* +44 */
  uint8_t mAN;              /* +46 */
  uint8_t mHardwareChannel; /* +47 */
} VBLMacsecStatus;

/* Type 136, 10BASE-T1S status (Ethernet section 3.11, 2026 edition). 40
 * bytes, 37..39 tail padding. */
typedef struct VBL10BaseT1SStatus_t {
  VBLObjectHeader mHeader;  /* +0 */
  uint16_t mChannel;        /* +32 */
  uint16_t mStatusField;    /* +34 */
  uint8_t mHardwareChannel; /* +36 */
} VBL10BaseT1SStatus;

/* Type 137, 10BASE-T1S statistic (Ethernet section 3.12, 2026 edition); the
 * hardware channel is 2 bytes wide (docs/format-notes.md section 12.2). 48
 * bytes, 34..35 an alignment gap, 46..47 tail padding. */
typedef struct VBL10BaseT1SStatistic_t {
  VBLObjectHeader mHeader;          /* +0 */
  uint16_t mChannel;                /* +32 */
  uint32_t mRemoteJabberCount;      /* +36 */
  uint32_t mCorruptedTransmitCount; /* +40 */
  uint16_t mHardwareChannel;        /* +44 */
} VBL10BaseT1SStatistic;

/* Type 141, 10BASE-T1S cycle statistic (Ethernet section 3.13, 2026
 * edition). 72 bytes, 34..39 an alignment gap, 66..71 tail padding. */
typedef struct VBL10BaseT1SCycleStatistic_t {
  VBLObjectHeader mHeader;         /* +0 */
  uint16_t mChannel;               /* +32 */
  uint64_t mCycleCounter;          /* +40 */
  uint16_t mObservedEmptyCycles;   /* +48 */
  uint16_t mObservedCycles;        /* +50 */
  uint32_t mCurrShortestCycleTime; /* +52 */
  uint32_t mCurrLongestCycleTime;  /* +56 */
  uint32_t mFlags;                 /* +60 */
  uint16_t mHardwareChannel;       /* +64 */
} VBL10BaseT1SCycleStatistic;

/* ------------------------------------------------------------------------ */
/* FlexRay object structures (FlexRay sections 3.4 to 3.11;                 */
/* docs/format-notes.md sections 12.3, 12.7 and 17)                         */
/* ------------------------------------------------------------------------ */

/* Type 29, FlexRay data: an obsolete type without a member table (FlexRay
 * section 3.4); members by position (docs/format-notes.md section 12.7). 56
 * bytes. */
typedef struct VBLFLEXRAYData_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint8_t mMUX;            /* +34 */
  uint8_t mLen;            /* +35 */
  uint16_t mMessageID;     /* +36 */
  uint16_t mCRC;           /* +38 */
  uint8_t mDir;            /* +40 */
  uint8_t mDummy1;         /* +41 */
  uint16_t mDummy2;        /* +42 */
  uint8_t mDataBytes[12];  /* +44 */
} VBLFLEXRAYData;

/* Type 30, FlexRay sync: an obsolete type without a member table (FlexRay
 * section 3.4); members by position (docs/format-notes.md section 12.7). 56
 * bytes. */
typedef struct VBLFLEXRAYSync_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint8_t mMUX;            /* +34 */
  uint8_t mLen;            /* +35 */
  uint16_t mMessageID;     /* +36 */
  uint16_t mCRC;           /* +38 */
  uint8_t mDir;            /* +40 */
  uint8_t mDummy1;         /* +41 */
  uint16_t mDummy2;        /* +42 */
  uint8_t mDataBytes[11];  /* +44 */
  uint8_t mCycle;          /* +55 */
} VBLFLEXRAYSync;

/* Type 45, FlexRay status event: an obsolete type without a member table
 * (FlexRay section 3.4); members by position (docs/format-notes.md section
 * 12.7). 80 bytes, 76..79 tail padding. */
typedef struct VBLFLEXRAYStatusEvent_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint16_t mVersion;       /* +34 */
  uint16_t mStatusType;    /* +36 */
  uint16_t mInfoMask1;     /* +38 */
  uint16_t mInfoMask2;     /* +40 */
  uint16_t mInfoMask3;     /* +42 */
  uint16_t mReserved[16];  /* +44 */
} VBLFLEXRAYStatusEvent;

/* Type 40, FlexRay V6 start cycle event (FlexRay section 3.5). 56 bytes. */
typedef struct VBLFLEXRAYV6StartCycleEvent_t {
  VBLObjectHeader mHeader;    /* +0 */
  uint16_t mChannel;          /* +32 */
  uint8_t mDir;               /* +34 */
  uint8_t mLowTime;           /* +35 */
  uint32_t mFPGATick;         /* +36 */
  uint32_t mFPGATickOverflow; /* +40 */
  uint32_t mClientIndex;      /* +44 */
  uint32_t mClusterTime;      /* +48 */
  uint8_t mDataBytes[2];      /* +52 */
  uint16_t mReserved;         /* +54 */
} VBLFLEXRAYV6StartCycleEvent;

/* Type 41, FlexRay V6 message (FlexRay section 3.6). 128 bytes. */
typedef struct VBLFLEXRAYV6Message_t {
  VBLObjectHeader mHeader;    /* +0 */
  uint16_t mChannel;          /* +32 */
  uint8_t mDir;               /* +34 */
  uint8_t mLowTime;           /* +35 */
  uint32_t mFPGATick;         /* +36 */
  uint32_t mFPGATickOverflow; /* +40 */
  uint32_t mClientIndex;      /* +44 */
  uint32_t mClusterTime;      /* +48 */
  uint16_t mFrameId;          /* +52 */
  uint16_t mHeaderCRC;        /* +54 */
  uint16_t mFrameState;       /* +56 */
  uint8_t mLength;            /* +58 */
  uint8_t mCycle;             /* +59 */
  uint8_t mHeaderBitMask;     /* +60 */
  uint8_t mReserved1;         /* +61 */
  uint16_t mReserved2;        /* +62 */
  uint8_t mDataBytes[64];     /* +64 */
} VBLFLEXRAYV6Message;

/* Type 50, FlexRay VFr receive message (FlexRay section 3.7); direction and
 * cycle are one byte wide here. 336 bytes; 39 and 59 alignment gaps,
 * 330..335 tail padding. */
typedef struct VBLFLEXRAYVFrReceiveMsg_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint16_t mVersion;       /* +34 */
  uint16_t mChannelMask;   /* +36 */
  uint8_t mDir;            /* +38 */
  uint32_t mClientIndex;   /* +40 */
  uint32_t mClusterNo;     /* +44 */
  uint16_t mFrameId;       /* +48 */
  uint16_t mHeaderCRC1;    /* +50 */
  uint16_t mHeaderCRC2;    /* +52 */
  uint16_t mByteCount;     /* +54 */
  uint16_t mDataCount;     /* +56 */
  uint8_t mCycle;          /* +58 */
  uint32_t mTag;           /* +60 */
  uint32_t mData;          /* +64 */
  uint32_t mFrameFlags;    /* +68 */
  uint32_t mAppParameter;  /* +72 */
  uint8_t mDataBytes[254]; /* +76 */
} VBLFLEXRAYVFrReceiveMsg;

/* Type 66, FlexRay VFr receive message ex (FlexRay section 3.8); direction
 * and cycle are two bytes wide here. 376 bytes, 370..375 tail padding. */
typedef struct VBLFLEXRAYVFrReceiveMsgEx_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint16_t mVersion;       /* +34 */
  uint16_t mChannelMask;   /* +36 */
  uint16_t mDir;           /* +38 */
  uint32_t mClientIndex;   /* +40 */
  uint32_t mClusterNo;     /* +44 */
  uint16_t mFrameId;       /* +48 */
  uint16_t mHeaderCRC1;    /* +50 */
  uint16_t mHeaderCRC2;    /* +52 */
  uint16_t mByteCount;     /* +54 */
  uint16_t mDataCount;     /* +56 */
  uint16_t mCycle;         /* +58 */
  uint32_t mTag;           /* +60 */
  uint32_t mData;          /* +64 */
  uint32_t mFrameFlags;    /* +68 */
  uint32_t mAppParameter;  /* +72 */
  uint32_t mFrameCRC;      /* +76 */
  uint32_t mFrameLengthNS; /* +80 */
  uint16_t mFrameId1;      /* +84 */
  uint16_t mPDUOffset;     /* +86 */
  uint16_t mBlfLogMask;    /* +88 */
  uint16_t mReservedW;     /* +90 */
  uint32_t mReserved[6];   /* +92 */
  uint8_t mDataBytes[254]; /* +116 */
} VBLFLEXRAYVFrReceiveMsgEx;

/* Type 49, FlexRay VFr start cycle (FlexRay section 3.9). 96 bytes; 62..63
 * an alignment gap, 90..95 tail padding. */
typedef struct VBLFLEXRAYVFrStartCycle_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint16_t mVersion;       /* +34 */
  uint16_t mChannelMask;   /* +36 */
  uint8_t mDir;            /* +38 */
  uint8_t mCycle;          /* +39 */
  uint32_t mClientIndex;   /* +40 */
  uint32_t mClusterNo;     /* +44 */
  uint16_t mNmSize;        /* +48 */
  uint8_t mDataBytes[12];  /* +50 */
  uint32_t mTag;           /* +64 */
  uint32_t mData[5];       /* +68 */
  uint16_t mReserved;      /* +88 */
} VBLFLEXRAYVFrStartCycle;

/* Type 48, FlexRay VFr status (FlexRay section 3.10); the reserved member is
 * one array of sixteen 2-byte values (docs/format-notes.md section 12.3).
 * 104 bytes; 39 an alignment gap, 100..103 tail padding. */
typedef struct VBLFLEXRAYVFrStatus_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint16_t mVersion;       /* +34 */
  uint16_t mChannelMask;   /* +36 */
  uint8_t mCycle;          /* +38 */
  uint32_t mClientIndex;   /* +40 */
  uint32_t mClusterNo;     /* +44 */
  uint32_t mWus;           /* +48 */
  uint32_t mCcSyncState;   /* +52 */
  uint32_t mTag;           /* +56 */
  uint32_t mData[2];       /* +60 */
  uint16_t mReserved[16];  /* +68 */
} VBLFLEXRAYVFrStatus;

/* Type 47, FlexRay VFr error (FlexRay section 3.11). 72 bytes; 39 an
 * alignment gap, 70..71 tail padding. */
typedef struct VBLFLEXRAYVFrError_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint16_t mVersion;       /* +34 */
  uint16_t mChannelMask;   /* +36 */
  uint8_t mCycle;          /* +38 */
  uint32_t mClientIndex;   /* +40 */
  uint32_t mClusterNo;     /* +44 */
  uint32_t mTag;           /* +48 */
  uint32_t mData[4];       /* +52 */
  uint16_t mReserved;      /* +68 */
} VBLFLEXRAYVFrError;

/* ------------------------------------------------------------------------ */
/* LIN object structures (LIN sections 3.1.4 to 3.20; docs/format-notes.md   */
/* sections 12.4 and 17)                                                     */
/* ------------------------------------------------------------------------ */

/* The common LIN bus event (LIN section 3.1.4): held by types 62 to 64, 75
 * and 87, and at the start of the synch field event. 16 bytes, no gap. */
typedef struct VBLLINBusEvent_t {
  uint64_t mSOF;           /* +0 */
  uint32_t mEventBaudrate; /* +8 */
  uint16_t mChannel;       /* +12 */
  uint8_t mReserved[2];    /* +14 */
} VBLLINBusEvent;

/* The LIN synch field event (LIN section 3.1.5): held by type 59, and at
 * the start of the message descriptor. 32 bytes, no gap. */
typedef struct VBLLINSynchFieldEvent_t {
  VBLLINBusEvent mLinBusEvent; /* +0 */
  uint64_t mSynchBreakLength;  /* +16 */
  uint64_t mSynchDelLength;    /* +24 */
} VBLLINSynchFieldEvent;

/* The LIN message descriptor (LIN section 3.1.6): held by type 58, and at
 * the start of the databyte timestamp event. 40 bytes, no gap. */
typedef struct VBLLINMessageDescriptor_t {
  VBLLINSynchFieldEvent mLinSynchFieldEvent; /* +0 */
  uint16_t mSupplierID;                      /* +32 */
  uint16_t mMessageID;                       /* +34 */
  uint8_t mNAD;                              /* +36 */
  uint8_t mID;                               /* +37 */
  uint8_t mDLC;                              /* +38 */
  uint8_t mChecksumModel;                    /* +39 */
} VBLLINMessageDescriptor;

/* The LIN databyte timestamp event (LIN section 3.1.7): held by types 57,
 * 60, 61, 88 and 105; nine timestamps, index 0 the last header byte and 1
 * to 8 the data bytes (docs/format-notes.md section 12.4). 112 bytes, no
 * gap. */
typedef struct VBLLINDatabyteTimestampEvent_t {
  VBLLINMessageDescriptor mLinMsgDescrEvent; /* +0 */
  uint64_t mDatabyteTimestamps[9];           /* +40 */
} VBLLINDatabyteTimestampEvent;

/* Type 11, LIN message (LIN section 3.2.1). 56 bytes, 52..55 tail padding. */
typedef struct VBLLINMessage_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint8_t mID;             /* +34 */
  uint8_t mDLC;            /* +35 */
  uint8_t mData[8];        /* +36 */
  uint8_t mFSMId;          /* +44 */
  uint8_t mFSMState;       /* +45 */
  uint8_t mHeaderTime;     /* +46 */
  uint8_t mFullTime;       /* +47 */
  uint16_t mCRC;           /* +48 */
  uint8_t mDir;            /* +50 */
  uint8_t mReserved;       /* +51 */
} VBLLINMessage;

/* Type 12, LIN CRC error (LIN section 3.2.2): the layout of type 11, a
 * structure type of its own. 56 bytes, 52..55 tail padding. */
typedef struct VBLLINCRCError_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint8_t mID;             /* +34 */
  uint8_t mDLC;            /* +35 */
  uint8_t mData[8];        /* +36 */
  uint8_t mFSMId;          /* +44 */
  uint8_t mFSMState;       /* +45 */
  uint8_t mHeaderTime;     /* +46 */
  uint8_t mFullTime;       /* +47 */
  uint16_t mCRC;           /* +48 */
  uint8_t mDir;            /* +50 */
  uint8_t mReserved;       /* +51 */
} VBLLINCRCError;

/* Type 14, LIN receive error (LIN section 3.2.3). 48 bytes, 44..47 tail
 * padding. */
typedef struct VBLLINReceiveError_t {
  VBLObjectHeader mHeader;            /* +0 */
  uint16_t mChannel;                  /* +32 */
  uint8_t mID;                        /* +34 */
  uint8_t mDLC;                       /* +35 */
  uint8_t mFSMId;                     /* +36 */
  uint8_t mFSMState;                  /* +37 */
  uint8_t mHeaderTime;                /* +38 */
  uint8_t mFullTime;                  /* +39 */
  uint8_t mStateReason;               /* +40 */
  uint8_t mOffendingByte;             /* +41 */
  uint8_t mShortError;                /* +42 */
  uint8_t mTimeoutDuringDlcDetection; /* +43 */
} VBLLINReceiveError;

/* Type 15, LIN send error (LIN section 3.2.4). 40 bytes, no gap. */
typedef struct VBLLINSendError_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint8_t mID;             /* +34 */
  uint8_t mDLC;            /* +35 */
  uint8_t mFSMId;          /* +36 */
  uint8_t mFSMState;       /* +37 */
  uint8_t mHeaderTime;     /* +38 */
  uint8_t mFullTime;       /* +39 */
} VBLLINSendError;

/* Type 18, LIN sync error (LIN section 3.2.5). 48 bytes, 44..47 tail padding. */
typedef struct VBLLINSyncError_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint16_t mDummy;         /* +34 */
  uint16_t mTimeDiff[4];   /* +36 */
} VBLLINSyncError;

/* Type 21, LIN wake-up event (LIN section 3.2.6). 40 bytes, 36..39 tail
 * padding. */
typedef struct VBLLINWakeupEvent_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint8_t mSignal;         /* +34 */
  uint8_t mExternal;       /* +35 */
} VBLLINWakeupEvent;

/* Type 43, LIN spike event (LIN section 3.2.7). 40 bytes, 34..35 an
 * alignment gap. */
typedef struct VBLLINSpikeEvent_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint32_t mWidth;         /* +36 */
} VBLLINSpikeEvent;

/* Type 64, LIN long dominant signal event (LIN section 3.2.8). 56 bytes,
 * 52..55 tail padding. */
typedef struct VBLLINLongDomSignalEvent_t {
  VBLObjectHeader mHeader;     /* +0 */
  VBLLINBusEvent mLinBusEvent; /* +32 */
  uint8_t mType;               /* +48 */
  uint8_t mReserved[3];        /* +49 */
} VBLLINLongDomSignalEvent;

/* Type 54, LIN statistic event (LIN section 3.2.9). 72 bytes; 34..39 an
 * alignment gap, 68..71 tail padding. */
typedef struct VBLLINStatisticEvent_t {
  VBLObjectHeader mHeader;    /* +0 */
  uint16_t mChannel;          /* +32 */
  double mBusLoad;            /* +40 */
  uint32_t mBurstsTotal;      /* +48 */
  uint32_t mBurstsOverrun;    /* +52 */
  uint32_t mFramesSent;       /* +56 */
  uint32_t mFramesReceived;   /* +60 */
  uint32_t mFramesUnanswered; /* +64 */
} VBLLINStatisticEvent;

/* Type 57, LIN message 2 (LIN section 3.3): the newest of its three
 * versions, each older one a byte prefix of it (docs/format-notes.md
 * section 12.4). 184 bytes, no gap. */
typedef struct VBLLINMessage2_t {
  VBLObjectHeader mHeader;                         /* +0 */
  VBLLINDatabyteTimestampEvent mLinTimestampEvent; /* +32 */
  uint8_t mData[8];                                /* +144 */
  uint16_t mCRC;                                   /* +152 */
  uint8_t mDir;                                    /* +154 */
  uint8_t mSimulated;                              /* +155 */
  uint8_t mIsETF;                                  /* +156 */
  uint8_t mETFAssocIndex;                          /* +157 */
  uint8_t mETFAssocETFId;                          /* +158 */
  uint8_t mFSMId;                                  /* +159 */
  uint8_t mFSMState;                               /* +160 */
  uint8_t mReserved[3];                            /* +161 */
  uint32_t mRespBaudrate;                          /* +164 */
  double mExactHeaderBaudrate;                     /* +168 */
  uint32_t mEarlyStopbitOffset;                    /* +176 */
  uint32_t mEarlyStopbitOffsetResponse;            /* +180 */
} VBLLINMessage2;

/* Type 60, LIN CRC error 2 (LIN section 3.4): the newest of its three
 * versions; the second reserved member, which the document also calls
 * mReserved, is mReserved2. 184 bytes, no gap. */
typedef struct VBLLINCRCError2_t {
  VBLObjectHeader mHeader;                         /* +0 */
  VBLLINDatabyteTimestampEvent mLinTimestampEvent; /* +32 */
  uint8_t mData[8];                                /* +144 */
  uint16_t mCRC;                                   /* +152 */
  uint8_t mDir;                                    /* +154 */
  uint8_t mFSMId;                                  /* +155 */
  uint8_t mFSMState;                               /* +156 */
  uint8_t mSimulated;                              /* +157 */
  uint8_t mReserved[2];                            /* +158 */
  uint32_t mRespBaudrate;                          /* +160 */
  uint8_t mReserved2[4];                           /* +164 */
  double mExactHeaderBaudrate;                     /* +168 */
  uint32_t mEarlyStopbitOffset;                    /* +176 */
  uint32_t mEarlyStopbitOffsetResponse;            /* +180 */
} VBLLINCRCError2;

/* Type 61, LIN receive error 2 (LIN section 3.5): the newest of its three
 * versions. 184 bytes, no gap. */
typedef struct VBLLINReceiveError2_t {
  VBLObjectHeader mHeader;                         /* +0 */
  VBLLINDatabyteTimestampEvent mLinTimestampEvent; /* +32 */
  uint8_t mData[8];                                /* +144 */
  uint8_t mFSMId;                                  /* +152 */
  uint8_t mFSMState;                               /* +153 */
  uint8_t mStateReason;                            /* +154 */
  uint8_t mOffendingByte;                          /* +155 */
  uint8_t mShortError;                             /* +156 */
  uint8_t mTimeoutDuringDlcDetection;              /* +157 */
  uint8_t mIsETF;                                  /* +158 */
  uint8_t mHasDatabytes;                           /* +159 */
  uint32_t mRespBaudrate;                          /* +160 */
  uint8_t mReserved[4];                            /* +164 */
  double mExactHeaderBaudrate;                     /* +168 */
  uint32_t mEarlyStopbitOffset;                    /* +176 */
  uint32_t mEarlyStopbitOffsetResponse;            /* +180 */
} VBLLINReceiveError2;

/* Type 58, LIN send error 2 (LIN section 3.6): the newest of its two
 * versions; the second reserved member, which the document also calls
 * mReserved, is mReserved2. 104 bytes, 100..103 tail padding. */
typedef struct VBLLINSendError2_t {
  VBLObjectHeader mHeader;                   /* +0 */
  VBLLINMessageDescriptor mLinMsgDescrEvent; /* +32 */
  uint64_t mEOH;                             /* +72 */
  uint8_t mIsETF;                            /* +80 */
  uint8_t mFSMId;                            /* +81 */
  uint8_t mFSMState;                         /* +82 */
  uint8_t mReserved;                         /* +83 */
  uint8_t mReserved2[4];                     /* +84 */
  double mExactHeaderBaudrate;               /* +88 */
  uint32_t mEarlyStopbitOffset;              /* +96 */
} VBLLINSendError2;

/* Type 59, LIN sync error 2 (LIN section 3.7). 72 bytes, no gap. */
typedef struct VBLLINSyncError2_t {
  VBLObjectHeader mHeader;                   /* +0 */
  VBLLINSynchFieldEvent mLinSynchFieldEvent; /* +32 */
  uint16_t mTimeDiff[4];                     /* +64 */
} VBLLINSyncError2;

/* Type 62, LIN wake-up event 2 (LIN section 3.8). 56 bytes, 52..55 tail
 * padding. */
typedef struct VBLLINWakeupEvent2_t {
  VBLObjectHeader mHeader;     /* +0 */
  VBLLINBusEvent mLinBusEvent; /* +32 */
  uint8_t mLengthInfo;         /* +48 */
  uint8_t mSignal;             /* +49 */
  uint8_t mExternal;           /* +50 */
  uint8_t mReserved;           /* +51 */
} VBLLINWakeupEvent2;

/* Type 63, LIN spike event 2 (LIN section 3.9). 56 bytes, no gap. */
typedef struct VBLLINSpikeEvent2_t {
  VBLObjectHeader mHeader;     /* +0 */
  VBLLINBusEvent mLinBusEvent; /* +32 */
  uint32_t mWidth;             /* +48 */
  uint8_t mInternal;           /* +52 */
  uint8_t mReserved[3];        /* +53 */
} VBLLINSpikeEvent2;

/* Type 75, LIN long dominant signal event 2 (LIN section 3.10). 64 bytes,
 * no gap. */
typedef struct VBLLINLongDomSignalEvent2_t {
  VBLObjectHeader mHeader;     /* +0 */
  VBLLINBusEvent mLinBusEvent; /* +32 */
  uint8_t mType;               /* +48 */
  uint8_t mReserved[7];        /* +49 */
  uint64_t mLength;            /* +56 */
} VBLLINLongDomSignalEvent2;

/* Type 13, LIN DLC info (LIN section 3.11). 40 bytes, 36..39 tail padding. */
typedef struct VBLLINDLCInfo_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint8_t mID;             /* +34 */
  uint8_t mDLC;            /* +35 */
} VBLLINDLCInfo;

/* Type 42, LIN checksum info (LIN section 3.12). 40 bytes, 36..39 tail
 * padding. */
typedef struct VBLLINChecksumInfo_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint8_t mID;             /* +34 */
  uint8_t mChecksumModel;  /* +35 */
} VBLLINChecksumInfo;

/* Type 16, LIN slave timeout (LIN section 3.13). 40 bytes, no gap. */
typedef struct VBLLINSlaveTimeout_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint8_t mSlaveID;        /* +34 */
  uint8_t mStateID;        /* +35 */
  uint32_t mFollowStateID; /* +36 */
} VBLLINSlaveTimeout;

/* Type 17, LIN scheduler mode change (LIN section 3.14): all three
 * versions in one structure; the object version says which members an
 * object holds (docs/format-notes.md section 12.4). 40 bytes, 39 tail
 * padding. */
typedef struct VBLLINSchedulerModeChange_t {
  VBLObjectHeader mHeader;        /* +0 */
  uint16_t mChannel;              /* +32 */
  uint8_t mOldMode;               /* +34 */
  uint8_t mNewMode;               /* +35 */
  uint8_t mOldSlot;               /* +36 */
  uint8_t mNewSlot;               /* +37 */
  uint8_t mFirstEventAfterWakeUp; /* +38 */
} VBLLINSchedulerModeChange;

/* Type 19, LIN baud rate event (LIN section 3.15): a signed baud rate. 40
 * bytes, no gap. */
typedef struct VBLLINBaudrateEvent_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint16_t mDummy;         /* +34 */
  int32_t mBaudrate;       /* +36 */
} VBLLINBaudrateEvent;

/* Type 20, LIN sleep mode event (LIN section 3.16). 40 bytes, 36..39 tail
 * padding. */
typedef struct VBLLINSleepModeEvent_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint8_t mReason;         /* +34 */
  uint8_t mFlags;          /* +35 */
} VBLLINSleepModeEvent;

/* Type 87, LIN unexpected wake-up (LIN section 3.17). 64 bytes, no gap. */
typedef struct VBLLINUnexpectedWakeup_t {
  VBLObjectHeader mHeader;     /* +0 */
  VBLLINBusEvent mLinBusEvent; /* +32 */
  uint64_t mWidth;             /* +48 */
  uint8_t mSignal;             /* +56 */
  uint8_t mReserved[7];        /* +57 */
} VBLLINUnexpectedWakeup;

/* Type 88, LIN short or slow response (LIN section 3.18; the document
 * spells the response byte count mNumberOrRespBytes). 160 bytes, no gap. */
typedef struct VBLLINShortOrSlowResponse_t {
  VBLObjectHeader mHeader;                         /* +0 */
  VBLLINDatabyteTimestampEvent mLinTimestampEvent; /* +32 */
  uint32_t mNumberOfRespBytes;                     /* +144 */
  uint8_t mRespBytes[9];                           /* +148 */
  uint8_t mSlowResponse;                           /* +157 */
  uint8_t mInterruptedByBreak;                     /* +158 */
  uint8_t mReserved[1];                            /* +159 */
} VBLLINShortOrSlowResponse;

/* Type 89, LIN disturbance event (LIN section 3.19). 56 bytes, no gap. */
typedef struct VBLLINDisturbanceEvent_t {
  VBLObjectHeader mHeader;                    /* +0 */
  uint16_t mChannel;                          /* +32 */
  uint8_t mID;                                /* +34 */
  uint8_t mDisturbingFrameID;                 /* +35 */
  uint32_t mDisturbanceType;                  /* +36 */
  uint32_t mByteIndex;                        /* +40 */
  uint32_t mBitIndex;                         /* +44 */
  uint32_t mBitOffsetInSixteenthBits;         /* +48 */
  uint32_t mDisturbanceLengthInSixteenthBits; /* +52 */
} VBLLINDisturbanceEvent;

/* Type 105, LIN short or slow response 2 (LIN section 3.20): type 88's
 * members, then two more. 176 bytes, 172..175 tail padding. */
typedef struct VBLLINShortOrSlowResponse2_t {
  VBLObjectHeader mHeader;                         /* +0 */
  VBLLINDatabyteTimestampEvent mLinTimestampEvent; /* +32 */
  uint32_t mNumberOfRespBytes;                     /* +144 */
  uint8_t mRespBytes[9];                           /* +148 */
  uint8_t mSlowResponse;                           /* +157 */
  uint8_t mInterruptedByBreak;                     /* +158 */
  uint8_t mReserved[1];                            /* +159 */
  double mExactHeaderBaudrate;                     /* +160 */
  uint32_t mEarlyStopbitOffset;                    /* +168 */
} VBLLINShortOrSlowResponse2;

/* ------------------------------------------------------------------------ */
/* MOST object structures (MOST sections 3.2 to 3.28; docs/format-notes.md  */
/* sections 12.5, 12.7 and 17)                                              */
/* ------------------------------------------------------------------------ */

/* The mDummy members are reserved members the document does not list; they
 * are real members of the measured structures, and several move documented
 * members away from a natural reading of the document's tables
 * (docs/format-notes.md section 12.5). Types 22 to 25 and 32 start with the
 * version-1 header, the others with the version-2 header. */

/* Type 22, MOST spy (MOST section 3.2). 72 bytes, no gap. */
typedef struct VBLMOSTSpy_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint8_t mDir;            /* +34 */
  uint8_t mDummy1;         /* +35 */
  uint32_t mSourceAdr;     /* +36 */
  uint32_t mDestAdr;       /* +40 */
  uint8_t mMsg[17];        /* +44 */
  uint8_t mDummy2;         /* +61 */
  uint16_t mRTyp;          /* +62 */
  uint8_t mRTypAdr;        /* +64 */
  uint8_t mState;          /* +65 */
  uint8_t mDummy3;         /* +66 */
  uint8_t mAckNack;        /* +67 */
  uint32_t mCRC;           /* +68 */
} VBLMOSTSpy;

/* Type 23, MOST control (MOST section 3.3): type 22's members without the
 * CRC; the third reserved member is spelled mDummy3H. 72 bytes, 68..71 tail
 * padding. */
typedef struct VBLMOSTCtrl_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint8_t mDir;            /* +34 */
  uint8_t mDummy1;         /* +35 */
  uint32_t mSourceAdr;     /* +36 */
  uint32_t mDestAdr;       /* +40 */
  uint8_t mMsg[17];        /* +44 */
  uint8_t mDummy2;         /* +61 */
  uint16_t mRTyp;          /* +62 */
  uint8_t mRTypAdr;        /* +64 */
  uint8_t mState;          /* +65 */
  uint8_t mDummy3H;        /* +66 */
  uint8_t mAckNack;        /* +67 */
} VBLMOSTCtrl;

/* Type 24, MOST light lock (MOST section 3.4). 40 bytes, 36..39 tail
 * padding. */
typedef struct VBLMOSTLightLock_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  int16_t mState;          /* +34, signed */
} VBLMOSTLightLock;

/* Type 25, MOST statistic (MOST section 3.5). 48 bytes, no gap. */
typedef struct VBLMOSTStatistic_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint16_t mPktCnt;        /* +34 */
  int32_t mFrmCnt;         /* +36, signed */
  int32_t mLightCnt;       /* +40, signed */
  int32_t mBufferLevel;    /* +44, signed */
} VBLMOSTStatistic;

/* Type 32, MOST packet: a type without a member table (MOST section 3.6);
 * members by position, mPktDataLength bytes of packet data
 * (docs/format-notes.md section 12.7). 72 bytes; 47, 53..55 and 60..63
 * alignment gaps. */
typedef struct VBLMOSTPkt_t {
  VBLObjectHeader mHeader; /* +0 */
  uint16_t mChannel;       /* +32 */
  uint8_t mDir;            /* +34 */
  uint8_t mDummy1;         /* +35 */
  uint32_t mSourceAdr;     /* +36 */
  uint32_t mDestAdr;       /* +40 */
  uint8_t mArbitration;    /* +44 */
  uint8_t mTimeRes;        /* +45 */
  uint8_t mQuadsToFollow;  /* +46 */
  uint16_t mCRC;           /* +48 */
  uint8_t mPriority;       /* +50 */
  uint8_t mTransferType;   /* +51 */
  uint8_t mState;          /* +52 */
  uint32_t mPktDataLength; /* +56 */
  uint8_t* mPktData;       /* +64 */
} VBLMOSTPkt;

/* Type 33, MOST packet 2 (MOST section 3.7): mPktDataLength bytes of packet
 * data. 80 bytes; 55, 61..63 and 68..71 alignment gaps. */
typedef struct VBLMOSTPkt2_t {
  VBLObjectHeader2 mHeader; /* +0 */
  uint16_t mChannel;        /* +40 */
  uint8_t mDir;             /* +42 */
  uint8_t mDummy1;          /* +43 */
  uint32_t mSourceAdr;      /* +44 */
  uint32_t mDestAdr;        /* +48 */
  uint8_t mArbitration;     /* +52 */
  uint8_t mTimeRes;         /* +53 */
  uint8_t mQuadsToFollow;   /* +54 */
  uint16_t mCRC;            /* +56 */
  uint8_t mPriority;        /* +58 */
  uint8_t mTransferType;    /* +59 */
  uint8_t mState;           /* +60 */
  uint32_t mPktDataLength;  /* +64 */
  uint8_t* mPktData;        /* +72 */
} VBLMOSTPkt2;

/* Type 34, MOST HW mode (MOST section 3.8). 48 bytes, no gap. */
typedef struct VBLMOSTHWMode_t {
  VBLObjectHeader2 mHeader; /* +0 */
  uint16_t mChannel;        /* +40 */
  uint16_t mDummy1;         /* +42 */
  uint16_t mHWMode;         /* +44 */
  uint16_t mHWModeMask;     /* +46 */
} VBLMOSTHWMode;

/* Type 35, MOST register (MOST section 3.9). 72 bytes, no gap. */
typedef struct VBLMOSTReg_t {
  VBLObjectHeader2 mHeader; /* +0 */
  uint16_t mChannel;        /* +40 */
  uint8_t mSubType;         /* +42 */
  uint8_t mDummy1;          /* +43 */
  uint32_t mHandle;         /* +44 */
  uint32_t mOffset;         /* +48 */
  uint16_t mChip;           /* +52 */
  uint16_t mRegDataLen;     /* +54 */
  uint8_t mRegData[16];     /* +56 */
} VBLMOSTReg;

/* Type 36, MOST general register (MOST section 3.10). 64 bytes, no gap. */
typedef struct VBLMOSTGenReg_t {
  VBLObjectHeader2 mHeader; /* +0 */
  uint16_t mChannel;        /* +40 */
  uint8_t mSubType;         /* +42 */
  uint8_t mDummy1;          /* +43 */
  uint32_t mHandle;         /* +44 */
  uint16_t mRegId;          /* +48 */
  uint16_t mDummy2;         /* +50 */
  uint32_t mDummy3;         /* +52 */
  uint64_t mRegValue;       /* +56 */
} VBLMOSTGenReg;

/* Type 37, MOST network state (MOST section 3.11). 48 bytes, no gap. */
typedef struct VBLMOSTNetState_t {
  VBLObjectHeader2 mHeader; /* +0 */
  uint16_t mChannel;        /* +40 */
  uint16_t mStateNew;       /* +42 */
  uint16_t mStateOld;       /* +44 */
  uint16_t mDummy1;         /* +46 */
} VBLMOSTNetState;

/* Type 38, MOST data lost (MOST section 3.12). 72 bytes, no gap. */
typedef struct VBLMOSTDataLost_t {
  VBLObjectHeader2 mHeader;      /* +0 */
  uint16_t mChannel;             /* +40 */
  uint16_t mDummy1;              /* +42 */
  uint32_t mInfo;                /* +44 */
  uint32_t mLostMsgsCtrl;        /* +48 */
  uint32_t mLostMsgsAsync;       /* +52 */
  uint64_t mLastGoodTimeStampNS; /* +56 */
  uint64_t mNextGoodTimeStampNS; /* +64 */
} VBLMOSTDataLost;

/* Type 39, MOST trigger (MOST section 3.13). 56 bytes, no gap. */
typedef struct VBLMOSTTrigger_t {
  VBLObjectHeader2 mHeader;       /* +0 */
  uint16_t mChannel;              /* +40 */
  uint16_t mDummy1;               /* +42 */
  uint16_t mMode;                 /* +44 */
  uint16_t mHW;                   /* +46 */
  uint32_t mPreviousTriggerValue; /* +48 */
  uint32_t mCurrentTriggerValue;  /* +52 */
} VBLMOSTTrigger;

/* Type 67, MOST statistic ex (MOST section 3.14). 56 bytes, 52..55 tail
 * padding. */
typedef struct VBLMOSTStatisticEx_t {
  VBLObjectHeader2 mHeader; /* +0 */
  uint16_t mChannel;        /* +40 */
  uint16_t mDummy1;         /* +42 */
  uint32_t mCodingErrors;   /* +44 */
  uint32_t mFrameCounter;   /* +48 */
} VBLMOSTStatisticEx;

/* Type 68, MOST Tx light (MOST section 3.15). 48 bytes, 44..47 tail
 * padding. */
typedef struct VBLMOSTTxLight_t {
  VBLObjectHeader2 mHeader; /* +0 */
  uint16_t mChannel;        /* +40 */
  uint16_t mState;          /* +42 */
} VBLMOSTTxLight;

/* Type 69, MOST allocation table (MOST section 3.16): mLength bytes of
 * table data. 56 bytes, 44..47 an alignment gap. */
typedef struct VBLMOSTAllocTab_t {
  VBLObjectHeader2 mHeader; /* +0 */
  uint16_t mChannel;        /* +40 */
  uint16_t mLength;         /* +42 */
  uint8_t* mTableData;      /* +48 */
} VBLMOSTAllocTab;

/* Type 70, MOST stress (MOST section 3.17). 48 bytes, no gap. */
typedef struct VBLMOSTStress_t {
  VBLObjectHeader2 mHeader; /* +0 */
  uint16_t mChannel;        /* +40 */
  uint16_t mState;          /* +42 */
  uint16_t mMode;           /* +44 */
  uint16_t mDummy1;         /* +46 */
} VBLMOSTStress;

/* Type 76, MOST150 message (MOST section 3.18): mMsgLen bytes of message.
 * 80 bytes, 68..71 an alignment gap. */
typedef struct VBLMOST150Message_t {
  VBLObjectHeader2 mHeader; /* +0 */
  uint16_t mChannel;        /* +40 */
  uint8_t mDir;             /* +42 */
  uint8_t mDummy1;          /* +43 */
  uint32_t mSourceAdr;      /* +44 */
  uint32_t mDestAdr;        /* +48 */
  uint8_t mTransferType;    /* +52 */
  uint8_t mState;           /* +53 */
  uint8_t mAckNack;         /* +54 */
  uint8_t mDummy2;          /* +55 */
  uint32_t mCRC;            /* +56 */
  uint8_t mPAck;            /* +60 */
  uint8_t mCAck;            /* +61 */
  uint8_t mPriority;        /* +62 */
  uint8_t mPIndex;          /* +63 */
  uint32_t mMsgLen;         /* +64 */
  uint8_t* mMsg;            /* +72 */
} VBLMOST150Message;

/* Type 77, MOST150 packet (MOST section 3.19): as type 76, mPktDataLength
 * bytes of packet data in place of the message. 80 bytes, 68..71 an
 * alignment gap. */
typedef struct VBLMOST150Pkt_t {
  VBLObjectHeader2 mHeader; /* +0 */
  uint16_t mChannel;        /* +40 */
  uint8_t mDir;             /* +42 */
  uint8_t mDummy1;          /* +43 */
  uint32_t mSourceAdr;      /* +44 */
  uint32_t mDestAdr;        /* +48 */
  uint8_t mTransferType;    /* +52 */
  uint8_t mState;           /* +53 */
  uint8_t mAckNack;         /* +54 */
  uint8_t mDummy2;          /* +55 */
  uint32_t mCRC;            /* +56 */
  uint8_t mPAck;            /* +60 */
  uint8_t mCAck;            /* +61 */
  uint8_t mPriority;        /* +62 */
  uint8_t mPIndex;          /* +63 */
  uint32_t mPktDataLength;  /* +64 */
  uint8_t* mPktData;        /* +72 */
} VBLMOST150Pkt;

/* Type 78, MOST Ethernet packet (MOST section 3.20): mPktDataLength bytes
 * of packet data; the MAC addresses are 64-bit members. 88 bytes; 44..47 an
 * alignment gap. */
typedef struct VBLMOSTEthernetPkt_t {
  VBLObjectHeader2 mHeader; /* +0 */
  uint16_t mChannel;        /* +40 */
  uint8_t mDir;             /* +42 */
  uint8_t mDummy1;          /* +43 */
  uint64_t mSourceMacAdr;   /* +48 */
  uint64_t mDestMacAdr;     /* +56 */
  uint8_t mTransferType;    /* +64 */
  uint8_t mState;           /* +65 */
  uint8_t mAckNack;         /* +66 */
  uint8_t mDummy2;          /* +67 */
  uint32_t mCRC;            /* +68 */
  uint8_t mPAck;            /* +72 */
  uint8_t mCAck;            /* +73 */
  uint16_t mDummy3;         /* +74 */
  uint32_t mPktDataLength;  /* +76 */
  uint8_t* mPktData;        /* +80 */
} VBLMOSTEthernetPkt;

/* Type 79, MOST150 message fragment (MOST section 3.21): mFirstDataLen
 * bytes of first data. 88 bytes, 76..79 an alignment gap. */
typedef struct VBLMOST150MessageFragment_t {
  VBLObjectHeader2 mHeader;   /* +0 */
  uint16_t mChannel;          /* +40 */
  uint8_t mDummy1;            /* +42 */
  uint8_t mAckNack;           /* +43 */
  uint32_t mValidMask;        /* +44 */
  uint32_t mSourceAdr;        /* +48 */
  uint32_t mDestAdr;          /* +52 */
  uint8_t mPAck;              /* +56 */
  uint8_t mCAck;              /* +57 */
  uint8_t mPriority;          /* +58 */
  uint8_t mPIndex;            /* +59 */
  uint32_t mCRC;              /* +60 */
  uint32_t mDataLen;          /* +64 */
  uint32_t mDataLenAnnounced; /* +68 */
  uint32_t mFirstDataLen;     /* +72 */
  uint8_t* mFirstData;        /* +80 */
} VBLMOST150MessageFragment;

/* Type 80, MOST150 packet fragment (MOST section 3.22): the layout of type
 * 79, a structure type of its own. 88 bytes, 76..79 an alignment gap. */
typedef struct VBLMOST150PktFragment_t {
  VBLObjectHeader2 mHeader;   /* +0 */
  uint16_t mChannel;          /* +40 */
  uint8_t mDummy1;            /* +42 */
  uint8_t mAckNack;           /* +43 */
  uint32_t mValidMask;        /* +44 */
  uint32_t mSourceAdr;        /* +48 */
  uint32_t mDestAdr;          /* +52 */
  uint8_t mPAck;              /* +56 */
  uint8_t mCAck;              /* +57 */
  uint8_t mPriority;          /* +58 */
  uint8_t mPIndex;            /* +59 */
  uint32_t mCRC;              /* +60 */
  uint32_t mDataLen;          /* +64 */
  uint32_t mDataLenAnnounced; /* +68 */
  uint32_t mFirstDataLen;     /* +72 */
  uint8_t* mFirstData;        /* +80 */
} VBLMOST150PktFragment;

/* Type 81, MOST Ethernet packet fragment (MOST section 3.23): mFirstDataLen
 * bytes of first data; the MAC addresses are 64-bit members. 96 bytes,
 * 84..87 an alignment gap. */
typedef struct VBLMOSTEthernetPktFragment_t {
  VBLObjectHeader2 mHeader;   /* +0 */
  uint16_t mChannel;          /* +40 */
  uint8_t mDummy1;            /* +42 */
  uint8_t mAckNack;           /* +43 */
  uint32_t mValidMask;        /* +44 */
  uint64_t mSourceMacAdr;     /* +48 */
  uint64_t mDestMacAdr;       /* +56 */
  uint8_t mPAck;              /* +64 */
  uint8_t mCAck;              /* +65 */
  uint16_t mDummy2;           /* +66 */
  uint32_t mCRC;              /* +68 */
  uint32_t mDataLen;          /* +72 */
  uint32_t mDataLenAnnounced; /* +76 */
  uint32_t mFirstDataLen;     /* +80 */
  uint8_t* mFirstData;        /* +88 */
} VBLMOSTEthernetPktFragment;

/* Type 82, MOST system event (MOST section 3.24; the identifier is 2 bytes
 * wide). 56 bytes, 52..55 tail padding. */
typedef struct VBLMOSTSystemEvent_t {
  VBLObjectHeader2 mHeader; /* +0 */
  uint16_t mChannel;        /* +40 */
  uint16_t mId;             /* +42 */
  uint32_t mValue;          /* +44 */
  uint32_t mValueOld;       /* +48 */
} VBLMOSTSystemEvent;

/* Type 83, MOST50/150 allocation table (MOST section 3.25): mLength bytes
 * of table data. 56 bytes, no gap. */
typedef struct VBLMOST150AllocTab_t {
  VBLObjectHeader2 mHeader; /* +0 */
  uint16_t mChannel;        /* +40 */
  uint16_t mEventModeFlags; /* +42 */
  uint16_t mFreeBytes;      /* +44 */
  uint16_t mLength;         /* +46 */
  uint8_t* mTableData;      /* +48 */
} VBLMOST150AllocTab;

/* Type 84, MOST50 message (MOST section 3.26): mMsgLen bytes of message.
 * 80 bytes, 68..71 an alignment gap. */
typedef struct VBLMOST50Message_t {
  VBLObjectHeader2 mHeader; /* +0 */
  uint16_t mChannel;        /* +40 */
  uint8_t mDir;             /* +42 */
  uint8_t mDummy1;          /* +43 */
  uint32_t mSourceAdr;      /* +44 */
  uint32_t mDestAdr;        /* +48 */
  uint8_t mTransferType;    /* +52 */
  uint8_t mState;           /* +53 */
  uint8_t mAckNack;         /* +54 */
  uint8_t mDummy2;          /* +55 */
  uint32_t mCRC;            /* +56 */
  uint8_t mDummy3;          /* +60 */
  uint8_t mDummy4;          /* +61 */
  uint8_t mPriority;        /* +62 */
  uint8_t mDummy5;          /* +63 */
  uint32_t mMsgLen;         /* +64 */
  uint8_t* mMsg;            /* +72 */
} VBLMOST50Message;

/* Type 85, MOST50 packet (MOST section 3.27): as type 84, mPktDataLength
 * bytes of packet data in place of the message. 80 bytes, 68..71 an
 * alignment gap. */
typedef struct VBLMOST50Pkt_t {
  VBLObjectHeader2 mHeader; /* +0 */
  uint16_t mChannel;        /* +40 */
  uint8_t mDir;             /* +42 */
  uint8_t mDummy1;          /* +43 */
  uint32_t mSourceAdr;      /* +44 */
  uint32_t mDestAdr;        /* +48 */
  uint8_t mTransferType;    /* +52 */
  uint8_t mState;           /* +53 */
  uint8_t mAckNack;         /* +54 */
  uint8_t mDummy2;          /* +55 */
  uint32_t mCRC;            /* +56 */
  uint8_t mDummy3;          /* +60 */
  uint8_t mDummy4;          /* +61 */
  uint8_t mPriority;        /* +62 */
  uint8_t mDummy5;          /* +63 */
  uint32_t mPktDataLength;  /* +64 */
  uint8_t* mPktData;        /* +72 */
} VBLMOST50Pkt;

/* Type 95, MOST ECL (MOST section 3.28; its one reserved member is
 * mDummy2). 48 bytes, no gap. */
typedef struct VBLMOSTEcl_t {
  VBLObjectHeader2 mHeader; /* +0 */
  uint16_t mChannel;        /* +40 */
  uint16_t mMode;           /* +42 */
  uint16_t mEclState;       /* +44 */
  uint16_t mDummy2;         /* +46 */
} VBLMOSTEcl;

/* ------------------------------------------------------------------------ */
/* TPDiag object structure (TPDiag section 3.1; docs/format-notes.md        */
/* sections 12.6 and 17)                                                    */
/* ------------------------------------------------------------------------ */

/* Type 119, diagnostic request interpretation (TPDiag section 3.1): three
 * qualifiers of 8-bit text, each counted by its length member. 80 bytes, no
 * gap. */
typedef struct VBLDiagRequestInterpretation_t {
  VBLObjectHeader mHeader;          /* +0 */
  uint32_t mDiagDescriptionHandle;  /* +32 */
  uint32_t mDiagVariantHandle;      /* +36 */
  uint32_t mDiagServiceHandle;      /* +40 */
  uint32_t mEcuQualifierLength;     /* +44 */
  uint32_t mVariantQualifierLength; /* +48 */
  uint32_t mServiceQualifierLength; /* +52 */
  char* mEcuQualifier;              /* +56 */
  char* mVariantQualifier;          /* +64 */
  char* mServiceQualifier;          /* +72 */
} VBLDiagRequestInterpretation;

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
BLFX_C_API BLHANDLE BLFX_CALL BLCreateFile(const char* fileName, uint32_t access);
BLFX_C_API BLHANDLE BLFX_CALL BLCreateFileW(const wchar_t* fileName, uint32_t access);
BLFX_C_API BLHANDLE BLFX_CALL BLCreateFileEx(const char* fileName, uint32_t access,
                                             const char* provider, const char* host);
BLFX_C_API BLHANDLE BLFX_CALL BLCreateFileExW(const wchar_t* fileName, uint32_t access,
                                              const wchar_t* provider, const wchar_t* host);
BLFX_C_API int BLFX_CALL BLCloseHandle(BLHANDLE handle);

/* Writing. */
BLFX_C_API int BLFX_CALL BLSetApplication(BLHANDLE handle, uint8_t applicationId, uint8_t major,
                                          uint8_t minor, uint8_t build);
BLFX_C_API int BLFX_CALL BLSetWriteOptions(BLHANDLE handle, uint32_t compressionLevel,
                                           uint32_t flags);
BLFX_C_API int BLFX_CALL BLSetMeasurementStartTime(BLHANDLE handle, SYSTEMTIME* startTime);
/* The start with its nanoseconds and time zone (BINLOG manual section 2.20;
 * docs/format-notes.md sections 2, 3 and 18): any non-zero
 * timezoneInfoValid or isDST counts as 1; the UTC offset (minutes, east
 * positive) and daylight saving are written only with a valid time zone;
 * startTimeNs is written as given, also 1000000 and above. The later of
 * this call and BLSetMeasurementStartTime wins whole: that one clears the
 * nanoseconds and the time zone. A null startTime or a read handle
 * returns 0. */
BLFX_C_API int BLFX_CALL BLSetMeasurementStartTime2(BLHANDLE handle, SYSTEMTIME* startTime,
                                                    uint32_t startTimeNs, uint8_t timezoneInfoValid,
                                                    int16_t utcOffset, uint8_t isDST);
BLFX_C_API int BLFX_CALL BLWriteObject(BLHANDLE handle, VBLObjectHeaderBase* object);
BLFX_C_API int BLFX_CALL BLFlushFileBuffers(BLHANDLE handle, uint32_t flags);
/* A comment attribute (docs/format-notes.md sections 15 and 18). On a write
 * handle: stored, one per name (a later set of a name replaces its value),
 * and written at close in 2-byte units on every platform, in ascending
 * order of the names' UTF-16 code units; 0, nothing stored, for a unit
 * with no 2-byte form (a 4-byte wchar_t of surrogate value or above
 * U+10FFFF), a version field below 4010600, a set past the size limit
 * of the C++ writer's set_comment_attribute, or a busy, closed or failed
 * writer. On a read handle: 1, the
 * attribute listed by that handle's getters (a name the file holds
 * replaced), the file untouched. A null name or value returns 0. The
 * getters below answer on both kinds of handle. */
BLFX_C_API int BLFX_CALL BLSetCommentAttributeString(BLHANDLE handle, const wchar_t* name,
                                                     const wchar_t* value);
/* A metadata document (BINLOG manual section 2.29; docs/format-notes.md
 * sections 12.1, 15 and 18): written in chunks of at most 2048 bytes, each
 * a type-65 object of source 2, and listed in the closing tail written at
 * close. Any type byte is accepted, before and after objects. Returns 0,
 * writing nothing, for a null data pointer, a length of 0 or of 2^24 and
 * more (the reference library accepts such a length but keeps only its
 * low 24 bits), a read handle, a writer whose version field is below
 * 4010600, a document that would make the closing tail larger than blfx's
 * reader accepts by default, and a busy, closed, closing or failed
 * writer. */
BLFX_C_API int BLFX_CALL BLWriteMetadata(BLHANDLE handle, const char* data, uint32_t length, uint8_t type);

/* Reading. */
BLFX_C_API int BLFX_CALL BLPeekObject(BLHANDLE handle, VBLObjectHeaderBase* base);
BLFX_C_API int BLFX_CALL BLPeekTimestamp(BLHANDLE handle, const VBLObjectHeaderBase* base,
                                         uint64_t* timestampNs);
BLFX_C_API int BLFX_CALL BLSkipObject(BLHANDLE handle, VBLObjectHeaderBase* base);
BLFX_C_API int BLFX_CALL BLReadObjectSecure(BLHANDLE handle, VBLObjectHeaderBase* object,
                                            size_t size);
BLFX_C_API int BLFX_CALL BLReadObject(BLHANDLE handle, VBLObjectHeaderBase* object);
/* The parts a sized read of a structure with pointer members hands out
 * (the memory its pointers name) belong to the handle: they stay valid
 * until BLFreeObject releases them or the handle is closed, a close from
 * another thread included, whichever comes first. BLFreeObject reads the
 * structure's type number and the pointer members that lay within the size
 * the last sized read into that same address was given, refused and failed
 * reads included (nothing at all when that size was below 16); for an
 * address no sized read was given (a buffer only a peek wrote), it reads
 * the type's whole structure, which must then be there
 * (docs/format-notes.md section 18). */
BLFX_C_API int BLFX_CALL BLFreeObject(BLHANDLE handle, VBLObjectHeaderBase* object);
/* The seek's progress callback receives `argument` and a progress value from
 * 0 to 1, and returns 0 to go on or anything else to cancel. It is a C
 * callback: it must not throw. The handle is busy until the seek returns:
 * any function the callback calls on the same handle returns 0 at once and
 * does nothing (BLCloseHandle included, which leaves the handle open);
 * other handles can be used, as long as no other thread's seek calls back
 * into this handle at the same time, which would deadlock both
 * (docs/format-notes.md section 16). */
BLFX_C_API int BLFX_CALL BLSeekTime(BLHANDLE handle, uint64_t timestampNs, void* argument,
                                    int(BLFX_CALLBACK_CALL* callback)(void*, float),
                                    uint16_t periodMs);
/* The metadata documents of a read handle's file (BINLOG manual section
 * 2.30; docs/format-notes.md sections 15 and 18), as the reference library
 * finds them: those the closing tail's list names, in its order, else the
 * type-65 objects of source 2 at the start of the data. The callback
 * receives each document in a buffer of length + 1 bytes, the last a NUL
 * that is not counted in `length`, valid only during that call, the
 * document's type, and `context`; it returns 0 to stop or anything else to
 * go on. It is a C callback: it must not throw. Returns 1 on a read handle
 * with a callback, also when entries name no document, a container is
 * damaged, the file cannot be read or the enumeration's work bound is
 * reached (the documents found before are delivered); 0 for a write
 * handle, a null callback, or when memory for a document's copy or for the
 * enumeration could not be allocated (the documents delivered before stay
 * delivered). The handle's read position, an object
 * announced by BLPeekObject and objects read before are untouched. While
 * it runs, any function the callback calls on the same handle returns 0 at
 * once and does nothing (BLCloseHandle included, which leaves the handle
 * open). */
typedef int(BLFX_CALLBACK_CALL* BLEnumMetadataCallback)(const char* data, uint32_t length, uint8_t type,
                                                         void* context);
BLFX_C_API int BLFX_CALL BLEnumMetadata(BLHANDLE handle, BLEnumMetadataCallback callback, void* context);

/* Statistics and comment attributes. */
BLFX_C_API int BLFX_CALL BLGetFileStatistics(BLHANDLE handle, VBLFileStatistics* statistics);
BLFX_C_API int BLFX_CALL BLGetFileStatisticsEx(BLHANDLE handle, VBLFileStatisticsEx* statistics);
BLFX_C_API int BLFX_CALL BLGetNumCommentAttributes(BLHANDLE handle, uint32_t* count);
BLFX_C_API int BLFX_CALL BLGetCommentAttributeName(BLHANDLE handle, uint32_t index,
                                                   wchar_t* name, uint32_t* sizeInBytes);
BLFX_C_API int BLFX_CALL BLGetCommentAttributeString(BLHANDLE handle, const wchar_t* name,
                                                     wchar_t* value, uint32_t* sizeInBytes);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
/* The callback interfaces of the Ex2 create functions (C++ only;
 * docs/format-notes.md section 19). The caller implements one, owns the
 * object and keeps it alive while the handle is open. Each is one
 * virtual-table pointer: the message method is the first slot, the extended
 * interface's event method the second. Neither declares a destructor, so
 * deleting a derived object through an IBLCallback* is undefined: do not.
 * An override takes exactly these parameter types and is not const; it may
 * add noexcept. */
struct IBLCallback {
  enum BLMessageType { eDefault = 0, eSimple = 1, eAskStop = 2, eAskStopFurther = 3 };
  enum BLMessageLevel { eInfo = 0, eWarning = 1, eError = 2 };
  virtual void OutputMessage(BLMessageType type, BLMessageLevel level, const char* text) = 0;
};

struct IBLCallback2 : public IBLCallback {
  enum BLEvent { eUnknownEvent = 0, eStreamConnected = 1, eStreamBroken = 2, eStreamInit = 3 };
  virtual void SignalEvent(BLHANDLE handle, BLEvent event) = 0;
};

extern "C" {
/* As BLCreateFileEx and BLCreateFileExW. The callback may be null; the
 * handle keeps it while open and blfx never calls it, as the reference
 * library was never seen to (docs/format-notes.md section 19). */
BLFX_C_API BLHANDLE BLFX_CALL BLCreateFileEx2(const char* fileName, uint32_t access,
                                              const char* provider, const char* host,
                                              IBLCallback* callback);
BLFX_C_API BLHANDLE BLFX_CALL BLCreateFileEx2W(const wchar_t* fileName, uint32_t access,
                                               const wchar_t* provider, const wchar_t* host,
                                               IBLCallback* callback);
/* As BLCreateFileEx2W, with a provider-info pointer after the provider
 * (BINLOG manual section 2.8). blfx never reads through providerInfo: any
 * value, null or not, opens the file as BLCreateFileEx2W does. */
BLFX_C_API BLHANDLE BLFX_CALL BLCreateFileEx3W(const wchar_t* fileName, uint32_t access,
                                               const wchar_t* provider, void* providerInfo,
                                               const wchar_t* host, IBLCallback* callback);
}
#endif

#endif /* BLFX_BINLOG_COMPAT_H */
