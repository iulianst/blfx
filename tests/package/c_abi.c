/* The installed binlog-compatible C header, included from C as a program
 * written for the reference library's C interface does: its constants,
 * macros and types, and one call into the library's C interface that needs
 * no file (a null file name opens nothing), so the program also links
 * against the interface's functions; and blfx's own C header, with one call
 * on a null handle (refused with 0). */
#include <blfx/binlog_compat.h>
#include <blfx/blfx_ext.h>

int blfx_consumer_c_abi_c(void);

int blfx_consumer_c_abi_c(void) {
  if (BL_OBJ_SIGNATURE != 0x4A424F4C || BL_OBJ_TYPE_CAN_FD_MESSAGE_64 != 101) {
    return 1;
  }
  if (CAN_MSG_FLAGS_EXT(1, 1, 1, 1) != 0xE1 || APPTEXT_DBCHANNELINFO_FLAGS(2, 0x0B, 3, 1) != 0x010B0302u) {
    return 2;
  }
  if (sizeof(VBLObjectHeader) != 32 || sizeof(VBLFileStatisticsEx) != 136 || sizeof(SYSTEMTIME) != 16) {
    return 3;
  }
  if (BLCreateFile(NULL, GENERIC_READ) != BLINVALID_HANDLE_VALUE) {
    return 4;
  }
  if (blfx_set_sync_on_close(NULL, 0) != 0) {
    return 5;
  }
  return 0;
}
