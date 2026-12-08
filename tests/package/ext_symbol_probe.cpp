// Calls blfx's own C function without including any blfx header: it links
// only when the installed blfx was built with its C interface. Built on its
// own by run_consumer.cmake (not part of the consumer's default build),
// which expects the link to succeed with the C interface and to fail, naming
// the function, without it. Never run.
#if defined(_WIN32) && !defined(_WIN64)
#define BLFX_PROBE_CALL __stdcall
#else
#define BLFX_PROBE_CALL
#endif

extern "C" int BLFX_PROBE_CALL blfx_set_sync_on_close(void* handle, int on);

int main() { return blfx_set_sync_on_close(nullptr, 0); }
