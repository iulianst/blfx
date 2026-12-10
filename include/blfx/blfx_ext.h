/** @file
 * blfx's own C functions beside its binlog-compatible C interface
 * (blfx/binlog_compat.h, which this header includes): calls the reference
 * library does not have, on the same handles. C99 and C++; installed and
 * built only with the C interface (BLFX_WITH_C_ABI). */
#ifndef BLFX_BLFX_EXT_H
#define BLFX_BLFX_EXT_H

#include <blfx/binlog_compat.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Whether closing the write handle `handle` (BLCloseHandle) has the
 * operating system write its file to disk (fsync on POSIX, FlushFileBuffers
 * on Windows) before it returns: on by default. `on` 0 turns the sync off,
 * any other value on. Off, every byte still reaches the file, but when the
 * close returns the file may not be on disk yet (a crash or power loss can
 * lose it), and an error the operating system meets writing it back later
 * (a full disk, an I/O error) is not reported by the close.
 * BLFlushFileBuffers with bit 1 set (flag 2 or 3) always syncs. Takes
 * effect at the close.
 * Returns 1 on success, also for a write handle whose writer has failed (a
 * failed write or flush): the close still applies the setting, and 1 says
 * nothing about the writer's health. Returns 0, changing nothing, for a
 * null handle, a value that was never a handle, a closed handle and a read
 * handle (the handle a seek's progress callback runs on is a read handle:
 * refused at once; other handles can be used from the callback). */
BLFX_C_API int BLFX_CALL blfx_set_sync_on_close(BLHANDLE handle, int on);

#ifdef __cplusplus
}
#endif

#endif
