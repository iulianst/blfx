// A C++ program that may define BL_WCHAR (on the command line) before it
// includes the binlog-compatible header. Compiled only.
#include <blfx/binlog_compat.h>

#include <cstddef>

std::size_t blfx_wchar_probe_cpp();

std::size_t blfx_wchar_probe_cpp() {
#if defined(BLFX_PROBE_ASSIGN_CHAR16)
  // A program written for a 2-byte text type: char16_t text assigned to
  // each text member and to BL_LPWSTR.
  static char16_t text[] = u"probe";
  VBLTestStructure s{};
  s.mExecutingObjectName = text;
  s.mName = text;
  s.mText = text;
  BL_LPWSTR p = text;
  return sizeof s + (p != nullptr ? 1u : 0u);
#else
  VBLTestStructure s{};
  return sizeof(BL_WCHAR) + sizeof(BL_LPWSTR) + sizeof s.mName[0];
#endif
}
