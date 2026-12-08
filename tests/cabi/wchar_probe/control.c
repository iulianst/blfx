/* The control for the probe: the BL_WCHAR given, with the same includes and
 * flags but without blfx's header, must name a complete type. Only when this
 * compiles can a failure of the probe itself be the header's width check. */
#if defined(BLFX_PROBE_UCHAR)
#include <uchar.h>
#endif
#include <stddef.h>
#include <stdint.h>

#ifndef BL_WCHAR
#define BL_WCHAR wchar_t
#endif
typedef char blfx_wchar_probe_control[sizeof(BL_WCHAR)];
