/* blfx/blfx_ext.h as the only include of a C file (C99 with -pedantic on
 * GCC and Clang, the compiler's default C on MSVC and clang-cl; no NOMINMAX
 * or WIN32_LEAN_AND_MEAN): compiled, never linked or run. A build that fails
 * here is the test failing. It also pins the function's type. */
#include <blfx/blfx_ext.h>

typedef int(BLFX_CALL* blfx_ext_set_sync_on_close_fn)(BLHANDLE handle, int on);

blfx_ext_set_sync_on_close_fn blfx_ext_compile_test_function(void);

blfx_ext_set_sync_on_close_fn blfx_ext_compile_test_function(void) { return &blfx_set_sync_on_close; }
