/* A C program that may define BL_WCHAR (on the command line) before it
 * includes the binlog-compatible header. Compiled only. */
#if defined(BLFX_PROBE_UCHAR)
#include <uchar.h>
#endif
#include <blfx/binlog_compat.h>

size_t blfx_wchar_probe_c(void);

size_t blfx_wchar_probe_c(void) {
  VBLTestStructure s;
  s.mNameLength = 0;
  return sizeof(BL_WCHAR) + sizeof(BL_LPWSTR) + sizeof s.mName[0] + s.mNameLength;
}
