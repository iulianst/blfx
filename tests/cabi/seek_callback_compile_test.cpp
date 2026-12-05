/* The seek's progress callback as a program for the reference library
 * passes it: a function declared with no calling-convention keyword
 * (docs/format-notes.md sections 16 and 20). On 32-bit Windows the reference
 * library calls the callback with the C convention while its functions are
 * __stdcall, so BLSeekTime's callback parameter must be a C-convention
 * pointer there: a __stdcall one would refuse such a function here, and a
 * callback forced to match it would be called with the stack cleaned twice.
 * The target compiles this file only, and is never linked or run: compiling
 * it is the test.
 */
#include <blfx/binlog_compat.h>

#include <cstddef>
#include <cstdint>
#include <tuple>
#include <type_traits>

void blfx_seek_callback_compile();

namespace {

/* A progress callback as such a program writes it: no keyword. */
int progress(void* argument, float value) {
  (void)argument;
  return value < 0.5f ? 0 : 1;
}

/* BLSeekTime's fourth parameter, through its function type (__stdcall on
 * 32-bit Windows, which the plain form does not match). */
template <class F>
struct seek_parameters;
#if defined(_WIN32) && !defined(_WIN64)
template <class R, class... A>
struct seek_parameters<R __stdcall(A...)> {
#else
template <class R, class... A>
struct seek_parameters<R(A...)> {
#endif
  using callback = typename std::tuple_element<3, std::tuple<A...>>::type;
  static constexpr std::size_t count = sizeof...(A);
};

using seek_callback_type = seek_parameters<decltype(BLSeekTime)>::callback;

}  // namespace

static_assert(seek_parameters<decltype(BLSeekTime)>::count == 5, "BLSeekTime takes five parameters");
static_assert(std::is_same<seek_callback_type, int (*)(void*, float)>::value,
              "the progress callback is a pointer to a function declared with no convention keyword");
#if defined(_WIN32) && !defined(_WIN64)
static_assert(std::is_same<seek_callback_type, int(__cdecl*)(void*, float)>::value,
              "the progress callback is __cdecl on 32-bit Windows");
static_assert(!std::is_same<seek_callback_type, int(__stdcall*)(void*, float)>::value,
              "the progress callback is not __stdcall on 32-bit Windows");
#endif

/* The callback passed by name and through a pointer spelled with no
 * keyword, without a cast. */
void blfx_seek_callback_compile() {
  int (*as_written)(void*, float) = progress;
  BLHANDLE handle = BLCreateFile("a.blf", GENERIC_READ);
  BLSeekTime(handle, 0, nullptr, progress, 0);
  BLSeekTime(handle, 1000, &handle, as_written, 10);
  BLSeekTime(handle, 2000, nullptr, nullptr, 0);
  BLCloseHandle(handle);
}
