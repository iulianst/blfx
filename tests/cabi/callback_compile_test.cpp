/* The Ex2 callback interfaces as a program written for the reference
 * library uses them (docs/format-notes.md section 19): the overrides such a
 * program writes compile and make an instantiable class, the interfaces have
 * the shape the reference interface has, and the Ex2 create functions take
 * exactly an IBLCallback*. The target compiles this file only, and is never
 * linked or run: compiling it is the test. Each positive check has a name of
 * its own (a class, a function or an assert message), so that a change of
 * the header that breaks one names it in the compiler's error.
 */
#include <blfx/binlog_compat.h>

#include <cstddef>
#include <cstdint>
#include <tuple>
#include <type_traits>

void blfx_callback_compile();

namespace {

/* The parameter types of a create function, through its function type. On
 * 32-bit Windows the create functions are __stdcall, which the plain form
 * does not match (docs/format-notes.md section 20). */
template <class F>
struct function_parameters;
#if defined(_WIN32) && !defined(_WIN64)
template <class R, class... A>
struct function_parameters<R __stdcall(A...)> {
#else
template <class R, class... A>
struct function_parameters<R(A...)> {
#endif
  template <std::size_t I>
  using at = typename std::tuple_element<I, std::tuple<A...>>::type;
  static constexpr std::size_t count = sizeof...(A);
};

/* The convention of the create functions: __stdcall on 32-bit Windows,
 * none elsewhere. The interfaces' methods keep the default member-function
 * convention everywhere: an override written with no keyword compiles. */
#if defined(_WIN32) && !defined(_WIN64)
#define BLFX_CC_STDCALL __stdcall
#else
#define BLFX_CC_STDCALL
#endif

template <class T, class = void>
struct has_event_enum : std::false_type {};
template <class T>
struct has_event_enum<T, std::void_t<typename T::BLEvent>> : std::true_type {};

/* An override of the message method as a program for the reference library
 * writes it. */
struct message_override : IBLCallback {
  void OutputMessage(IBLCallback::BLMessageType type, IBLCallback::BLMessageLevel level,
                     const char* text) override {
    (void)type;
    (void)level;
    (void)text;
  }
};

/* The same, declared noexcept (an override may add it). */
struct message_override_noexcept : IBLCallback {
  void OutputMessage(IBLCallback::BLMessageType, IBLCallback::BLMessageLevel, const char*) noexcept override {}
};

/* The same without the override keyword. */
struct message_override_unmarked : IBLCallback {
  void OutputMessage(BLMessageType, BLMessageLevel, const char*) {}
};

/* Both methods of the extended interface, the message enums spelled
 * through it. */
struct event_override : IBLCallback2 {
  void OutputMessage(IBLCallback2::BLMessageType, IBLCallback2::BLMessageLevel, const char*) override {}
  void SignalEvent(BLHANDLE handle, IBLCallback2::BLEvent event) override {
    (void)handle;
    (void)event;
  }
};

/* The event method with the handle spelled void*, and noexcept. */
struct event_override_void_handle : IBLCallback2 {
  void OutputMessage(BLMessageType, BLMessageLevel, const char*) noexcept override {}
  void SignalEvent(void*, BLEvent) noexcept override {}
};

/* Only the event method: still abstract. */
struct event_only : IBLCallback2 {
  void SignalEvent(BLHANDLE, BLEvent) override {}
};

}  // namespace

/* The interfaces' shape. */
static_assert(std::is_base_of<IBLCallback, IBLCallback2>::value, "IBLCallback2 derives from IBLCallback");
static_assert(std::is_convertible<IBLCallback2*, IBLCallback*>::value, "IBLCallback2* converts to IBLCallback*");
static_assert(std::is_abstract<IBLCallback>::value, "IBLCallback is abstract");
static_assert(std::is_abstract<IBLCallback2>::value, "IBLCallback2 is abstract");
static_assert(std::is_polymorphic<IBLCallback>::value, "IBLCallback is polymorphic");
static_assert(!std::has_virtual_destructor<IBLCallback>::value, "IBLCallback has no virtual destructor");
static_assert(!std::has_virtual_destructor<IBLCallback2>::value, "IBLCallback2 has no virtual destructor");
static_assert(sizeof(IBLCallback) == sizeof(void*), "IBLCallback is one pointer");
static_assert(sizeof(IBLCallback2) == sizeof(void*), "IBLCallback2 is one pointer");
static_assert(std::is_abstract<event_only>::value, "overriding only SignalEvent leaves the class abstract");

/* The methods' exact types: the parameters, a void result, not const, not
 * noexcept. */
static_assert(std::is_same<decltype(&IBLCallback::OutputMessage),
                           void (IBLCallback::*)(IBLCallback::BLMessageType, IBLCallback::BLMessageLevel,
                                                 const char*)>::value,
              "OutputMessage's type");
static_assert(std::is_same<decltype(&IBLCallback2::SignalEvent),
                           void (IBLCallback2::*)(void*, IBLCallback2::BLEvent)>::value,
              "SignalEvent's type");

/* The enums: nested, their enumerators' values, 4 bytes; the event enum only
 * in the extended interface, the message enums reachable through it. */
static_assert(!has_event_enum<IBLCallback>::value, "IBLCallback has no BLEvent");
static_assert(has_event_enum<IBLCallback2>::value, "IBLCallback2 has BLEvent");
static_assert(std::is_same<IBLCallback2::BLMessageType, IBLCallback::BLMessageType>::value, "BLMessageType");
static_assert(std::is_same<IBLCallback2::BLMessageLevel, IBLCallback::BLMessageLevel>::value, "BLMessageLevel");
static_assert(sizeof(IBLCallback::BLMessageType) == 4 && sizeof(IBLCallback::BLMessageLevel) == 4 &&
                  sizeof(IBLCallback2::BLEvent) == 4,
              "the enums are 4 bytes");
static_assert(IBLCallback::eDefault == 0 && IBLCallback::eSimple == 1 && IBLCallback::eAskStop == 2 &&
                  IBLCallback::eAskStopFurther == 3,
              "BLMessageType's values");
static_assert(IBLCallback::eInfo == 0 && IBLCallback::eWarning == 1 && IBLCallback::eError == 2,
              "BLMessageLevel's values");
static_assert(IBLCallback2::eUnknownEvent == 0 && IBLCallback2::eStreamConnected == 1 &&
                  IBLCallback2::eStreamBroken == 2 && IBLCallback2::eStreamInit == 3,
              "BLEvent's values");

/* The create functions' types, their last parameter exactly IBLCallback*. */
using ex2_parameters = function_parameters<decltype(BLCreateFileEx2)>;
using ex2w_parameters = function_parameters<decltype(BLCreateFileEx2W)>;
static_assert(ex2_parameters::count == 5 && ex2w_parameters::count == 5, "Ex2 takes five parameters");
static_assert(std::is_same<ex2_parameters::at<4>, IBLCallback*>::value, "Ex2's callback parameter is IBLCallback*");
static_assert(std::is_same<ex2w_parameters::at<4>, IBLCallback*>::value, "Ex2W's callback parameter is IBLCallback*");
static_assert(std::is_same<decltype(&BLCreateFileEx2),
                           void* (BLFX_CC_STDCALL*)(const char*, unsigned int, const char*, const char*, IBLCallback*)>::value,
              "BLCreateFileEx2's type");
static_assert(std::is_same<decltype(&BLCreateFileEx2W),
                           void* (BLFX_CC_STDCALL*)(const wchar_t*, unsigned int, const wchar_t*, const wchar_t*, IBLCallback*)>::value,
              "BLCreateFileEx2W's type");
using ex3w_parameters = function_parameters<decltype(BLCreateFileEx3W)>;
static_assert(ex3w_parameters::count == 6, "Ex3W takes six parameters");
static_assert(std::is_same<ex3w_parameters::at<3>, void*>::value, "Ex3W's provider-info parameter is void*");
static_assert(std::is_same<ex3w_parameters::at<5>, IBLCallback*>::value, "Ex3W's callback parameter is IBLCallback*");
static_assert(std::is_same<decltype(&BLCreateFileEx3W),
                           void* (BLFX_CC_STDCALL*)(const wchar_t*, unsigned int, const wchar_t*, void*, const wchar_t*,
                                                    IBLCallback*)>::value,
              "BLCreateFileEx3W's type");

/* Instantiable overrides, passed to the create functions without a cast:
 * an IBLCallback* and an IBLCallback2* to both. */
void blfx_callback_compile() {
  message_override message;
  message_override_noexcept message_noexcept;
  message_override_unmarked message_unmarked;
  event_override event;
  event_override_void_handle event_void_handle;
  IBLCallback* as_basic = &message;
  IBLCallback2* as_extended = &event;
  BLHANDLE ex2_basic = BLCreateFileEx2("a.blf", GENERIC_READ, nullptr, nullptr, as_basic);
  BLHANDLE ex2_extended = BLCreateFileEx2("a.blf", GENERIC_READ, nullptr, nullptr, as_extended);
  BLHANDLE ex2w_basic = BLCreateFileEx2W(L"a.blf", GENERIC_READ, nullptr, nullptr, &message_noexcept);
  BLHANDLE ex2w_extended = BLCreateFileEx2W(L"a.blf", GENERIC_READ, nullptr, nullptr, &event_void_handle);
  BLHANDLE ex2_none = BLCreateFileEx2("a.blf", GENERIC_READ, nullptr, nullptr, nullptr);
  BLHANDLE ex2_unmarked = BLCreateFileEx2("a.blf", GENERIC_READ, nullptr, nullptr, &message_unmarked);
  BLHANDLE ex3w_extended = BLCreateFileEx3W(L"a.blf", GENERIC_READ, nullptr, nullptr, nullptr, as_extended);
  BLHANDLE ex3w_basic = BLCreateFileEx3W(L"a.blf", GENERIC_READ, nullptr, nullptr, nullptr, &message_noexcept);
  as_basic->OutputMessage(IBLCallback::eSimple, IBLCallback::eWarning, "text");
  as_extended->OutputMessage(IBLCallback2::eAskStop, IBLCallback2::eError, "text");
  as_extended->SignalEvent(ex2_extended, IBLCallback2::eStreamConnected);
  BLCloseHandle(ex2_basic);
  BLCloseHandle(ex2_extended);
  BLCloseHandle(ex2w_basic);
  BLCloseHandle(ex2w_extended);
  BLCloseHandle(ex2_none);
  BLCloseHandle(ex2_unmarked);
  BLCloseHandle(ex3w_extended);
  BLCloseHandle(ex3w_basic);
}
