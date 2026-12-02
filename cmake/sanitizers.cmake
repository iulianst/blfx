# clang-cl refuses -fsanitize=address next to the debug C runtime (/MDd) that
# CMake's Debug configuration selects, so that build would fail at the first
# compile; refuse it at configure time instead. MSVC's own cl accepts
# /fsanitize=address with Debug's /MDd and /RTC1, so it is not refused.
# A multi-config generator is refused while its configurations include Debug,
# rather than having its Debug flags rewritten behind the user's back.
if(BLFX_SANITIZE AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang"
   AND CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  get_property(_blfx_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
  string(TOUPPER "${CMAKE_BUILD_TYPE}" _blfx_build_type)
  string(TOUPPER "${CMAKE_CONFIGURATION_TYPES}" _blfx_config_types)
  if(_blfx_multi_config AND "DEBUG" IN_LIST _blfx_config_types)
    message(FATAL_ERROR
      "blfx: BLFX_SANITIZE with clang-cl cannot build the Debug configuration (clang-cl's "
      "AddressSanitizer does not support the debug C runtime). Set CMAKE_CONFIGURATION_TYPES "
      "to configurations without Debug, for example RelWithDebInfo.")
  elseif(NOT _blfx_multi_config AND _blfx_build_type STREQUAL "DEBUG")
    message(FATAL_ERROR
      "blfx: BLFX_SANITIZE with clang-cl cannot build the Debug configuration (clang-cl's "
      "AddressSanitizer does not support the debug C runtime). Use RelWithDebInfo.")
  endif()
endif()

# blfx_enable_sanitizers(<target>): applies BLFX_SANITIZE to one target.
# GCC/Clang take any list (address;undefined); MSVC supports address only.
function(blfx_enable_sanitizers target)
  if(NOT BLFX_SANITIZE)
    return()
  endif()
  if(MSVC)
    foreach(s IN LISTS BLFX_SANITIZE)
      if(NOT s STREQUAL "address")
        message(FATAL_ERROR "blfx: MSVC supports BLFX_SANITIZE=address only, not '${s}'")
      endif()
    endforeach()
    target_compile_options(${target} PRIVATE /fsanitize=address)
  else()
    list(JOIN BLFX_SANITIZE "," _list)
    # No recovery: a sanitizer report must end the process, so it fails the test.
    target_compile_options(${target} PRIVATE -fsanitize=${_list} -fno-sanitize-recover=all
                                             -fno-omit-frame-pointer)
    target_link_options(${target} PRIVATE -fsanitize=${_list} -fno-sanitize-recover=all)
  endif()
endfunction()
