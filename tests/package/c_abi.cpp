// The installed binlog-compatible C header and blfx's own C header,
// included from C++.
#include <blfx/binlog_compat.h>
#include <blfx/blfx_ext.h>

#include <type_traits>

int blfx_consumer_c_abi_cpp();

int blfx_consumer_c_abi_cpp() {
  static_assert(std::is_same_v<decltype(APPTEXT_TRACELINE_FLAGS(1, 1, 1)), unsigned int>);
#if defined(_WIN32) && !defined(_WIN64)
  static_assert(std::is_same_v<decltype(&BLCloseHandle), int(__stdcall*)(void*)>);
#else
  static_assert(std::is_same_v<decltype(&BLCloseHandle), int (*)(void*)>);
#endif
  if (BL_OBJ_SIGNATURE != 0x4A424F4C || CAN_FD_MSG_FLAGS(1, 1, 1) != 7 ||
      APPTEXT_TRACELINE_FLAGS(1, 1, 1) != 0x31u) {
    return 1;
  }
  if (sizeof(VBLVarObjectHeader) != 32 || BLINVALID_HANDLE_VALUE == nullptr) {
    return 2;
  }
  if (blfx_set_sync_on_close(nullptr, 1) != 0) {
    return 3;
  }
  return 0;
}
