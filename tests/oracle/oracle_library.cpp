// Loading the licensed library and the interposition guard (oracle_library.hpp).
#include "oracle_library.hpp"

#include <blfx/binlog_compat.h>

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace blfx::test::oracle {
namespace {

// A function pointer's value as an object pointer, for the module lookups
// (both are 8 bytes on the 64-bit targets the test is built for).
template <class F>
const void* address_of(F f) {
  static_assert(sizeof(F) == sizeof(void*), "function and object pointers of one size");
  const void* p = nullptr;
  std::memcpy(&p, &f, sizeof p);
  return p;
}

template <class F>
F function_from(void* p) {
  static_assert(sizeof(F) == sizeof(void*), "function and object pointers of one size");
  F f = nullptr;
  std::memcpy(&f, &p, sizeof f);
  return f;
}

#if defined(_WIN32)

// The path in BLFX_ORACLE_LIBRARY, as UTF-16; empty when unset.
std::wstring library_path() {
  wchar_t* value = nullptr;
  std::size_t length = 0;
  if (_wdupenv_s(&value, &length, L"BLFX_ORACLE_LIBRARY") != 0 || value == nullptr) {
    return {};
  }
  std::wstring path(value);
  std::free(value);
  return path;
}

void* open_library(std::string& problem) {
  const std::wstring path = library_path();
  if (path.empty()) {
    problem = "BLFX_ORACLE_LIBRARY is not set: name the licensed library to compare with";
    return nullptr;
  }
  HMODULE m = LoadLibraryW(path.c_str());
  if (m == nullptr) {
    problem = "LoadLibraryW failed for the file BLFX_ORACLE_LIBRARY names (error " +
              std::to_string(GetLastError()) + ")";
  }
  return reinterpret_cast<void*>(m);
}

void* symbol(void* library, const char* name) {
  const FARPROC f = GetProcAddress(static_cast<HMODULE>(library), name);
  static_assert(sizeof f == sizeof(void*), "function and object pointers of one size");
  void* p = nullptr;
  std::memcpy(&p, &f, sizeof p);
  return p;
}

// Whether `address` lies in the module `library`.
bool in_library(void* library, const void* address) {
  HMODULE m = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          static_cast<LPCWSTR>(address), &m)) {
    return false;
  }
  return m == static_cast<HMODULE>(library);
}

#else

void* open_library(std::string& problem) {
  const char* path = std::getenv("BLFX_ORACLE_LIBRARY");
  if (path == nullptr || *path == '\0') {
    problem = "BLFX_ORACLE_LIBRARY is not set: name the licensed library to compare with";
    return nullptr;
  }
  // Local binding: the library's own references never resolve to blfx's
  // functions in the test, and its symbols are not made global.
  void* h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
  if (h == nullptr) {
    const char* why = dlerror();
    problem = std::string("dlopen failed for the file BLFX_ORACLE_LIBRARY names: ") + (why ? why : "?");
  }
  return h;
}

void* symbol(void* library, const char* name) {
  dlerror();
  return dlsym(library, name);
}

// Whether `address` lies in the file `library` was loaded from: the file
// dladdr names for it, opened again without loading, is that library.
bool in_library(void* library, const void* address) {
  Dl_info info{};
  if (dladdr(address, &info) == 0 || info.dli_fname == nullptr) {
    return false;
  }
  void* again = dlopen(info.dli_fname, RTLD_NOW | RTLD_NOLOAD);
  if (again == nullptr) {
    return false;
  }
  const bool same = again == library;
  dlclose(again);  // drops the reference RTLD_NOLOAD added
  return same;
}

#endif

}  // namespace

api blfx_api() {
  api a;
#define BLFX_ORACLE_OWN(member, function) a.member = &function;
  BLFX_ORACLE_FUNCTIONS(BLFX_ORACLE_OWN)
  BLFX_ORACLE_FUNCTIONS_59(BLFX_ORACLE_OWN)
#undef BLFX_ORACLE_OWN
  return a;
}

loaded_library* loaded_library::load(std::string& problem) {
  void* h = open_library(problem);
  if (h == nullptr) {
    return nullptr;
  }
  std::unique_ptr<loaded_library> lib(new loaded_library());
  lib->handle_ = h;
#define BLFX_ORACLE_RESOLVE(member, function)                                                      \
  {                                                                                                \
    void* p = symbol(h, #function);                                                                \
    if (p == nullptr) {                                                                            \
      problem = std::string("the library has no function named ") + #function;                     \
      return nullptr;                                                                              \
    }                                                                                              \
    lib->functions_.member = function_from<decltype(&function)>(p);                                \
  }
  BLFX_ORACLE_FUNCTIONS(BLFX_ORACLE_RESOLVE)
#undef BLFX_ORACLE_RESOLVE
#define BLFX_ORACLE_RESOLVE_TYPED(member, function, type)                                         \
  {                                                                                                \
    void* p = symbol(h, #function);                                                                \
    if (p == nullptr) {                                                                            \
      problem = std::string("the library has no function named ") + #function;                     \
      return nullptr;                                                                              \
    }                                                                                              \
    lib->functions_.member = function_from<type>(p);                                               \
  }
  BLFX_ORACLE_FUNCTIONS_REFERENCE_ONLY(BLFX_ORACLE_RESOLVE_TYPED)
#undef BLFX_ORACLE_RESOLVE_TYPED
  problem = lib->guard_problem();
  if (!problem.empty()) {
    return nullptr;
  }
  return lib.release();  // kept until the process ends
}

// Every resolved function differs from blfx's function of the same name and
// lies in the loaded file; otherwise the comparison would be with blfx.
std::string loaded_library::guard_problem() const {
  const api own = blfx_api();
  std::string problem;
#define BLFX_ORACLE_GUARD(member, function)                                                        \
  if (address_of(functions_.member) == address_of(own.member)) {                                   \
    problem += std::string(#function) + " resolved to blfx's own function; ";                      \
  } else if (!in_library(handle_, address_of(functions_.member))) {                                \
    problem += std::string(#function) + " does not lie in the loaded library; ";                   \
  }
  BLFX_ORACLE_FUNCTIONS(BLFX_ORACLE_GUARD)
#undef BLFX_ORACLE_GUARD
  // blfx has none of these: each must lie in the loaded file.
#define BLFX_ORACLE_GUARD_TYPED(member, function, type)                                           \
  if (functions_.member == nullptr || !in_library(handle_, address_of(functions_.member))) {       \
    problem += std::string(#function) + " does not lie in the loaded library; ";                   \
  }
  BLFX_ORACLE_FUNCTIONS_REFERENCE_ONLY(BLFX_ORACLE_GUARD_TYPED)
#undef BLFX_ORACLE_GUARD_TYPED
  return problem;
}

// The guard of guard_problem() for the second phase's functions in `a`.
std::string loaded_library::guard_problem_59(const api& a) const {
  const api own = blfx_api();
  std::string problem;
#define BLFX_ORACLE_GUARD(member, function)                                                          if (address_of(a.member) == address_of(own.member)) {                                                problem += std::string(#function) + " resolved to blfx's own function; ";                        } else if (!in_library(handle_, address_of(a.member))) {                                             problem += std::string(#function) + " does not lie in the loaded library; ";                     }
  BLFX_ORACLE_FUNCTIONS_59(BLFX_ORACLE_GUARD)
#undef BLFX_ORACLE_GUARD
  return problem;
}

const api* loaded_library::functions_59(std::string& problem) const {
  struct resolved {
    api functions;
    std::string problem;
    bool ok = false;
  };
  static const resolved r = [this] {
    resolved out;
    out.functions = functions_;
#define BLFX_ORACLE_RESOLVE_59(member, function)                                                     {                                                                                                    void* p = symbol(handle_, #function);                                                              if (p == nullptr) {                                                                                  out.problem = std::string("the library has no function named ") + #function;                       return out;                                                                                      }                                                                                                  out.functions.member = function_from<decltype(&function)>(p);                                    }
    BLFX_ORACLE_FUNCTIONS_59(BLFX_ORACLE_RESOLVE_59)
#undef BLFX_ORACLE_RESOLVE_59
    out.problem = guard_problem_59(out.functions);
    out.ok = out.problem.empty();
    return out;
  }();
  problem = r.problem;
  return r.ok ? &r.functions : nullptr;
}

const loaded_library* loaded_library::get(std::string& problem) {
  static std::string load_problem;
  static const loaded_library* const lib = load(load_problem);
  problem = load_problem;
  return lib;
}

}  // namespace blfx::test::oracle
