# Configures and builds the BL_WCHAR probe (cabi/wchar_probe) with the
# parent build's generator and compilers: BL_WCHAR defined as WCHAR ('-'
# leaves it undefined), the sources in LANGUAGE (C or CXX), FLAGS added to
# the compile (comma-separated, passed on as one argument and split by the
# probe project, so that a list separator never splits the configure's
# command line), UCHAR including <uchar.h> first,
# ASSIGN_CHAR16 assigning char16_t text to the test structure's members.
#
# The driver alone decides, and prints one of two tokens that only it prints;
# the test's pass regex names the token it expects (no WILL_FAIL):
# - PROBE_COMPILED: the probe built.
# - WIDTH_CHECK_REFUSED: the probe failed on the header's width check, which
#   needs all of:
#   1. the control (the same BL_WCHAR, includes and flags without blfx's
#      header) built, so BL_WCHAR names a complete type and the failure is
#      not an undeclared or misspelt type on the check's line;
#   2. the first error the compiler printed is on a line of
#      blfx/binlog_compat.h that declares the check, and is the negative
#      array size (or, from g++ only, the narrowing of the -1 that precedes
#      it there);
#   3. a negative array size is reported on such a line, in the compiler's
#      own words: GCC "size of array '...' is negative" (g++ "size '-1' of
#      array '...' is negative"), Clang and clang-cl "'...' declared as an
#      array with a negative size", MSVC error C2118 (matched by its number
#      alone, whatever the language of its text; MSVC does not name the
#      array).
# Anything else prints neither token, and the build's output.
# The compilers this script runs report in English: the C locale for GCC
# and Clang, VSLANG 1033 for MSVC (whose C2118 is matched by number anyway).
set(ENV{LC_ALL} C)
set(ENV{LANG} C)
set(ENV{VSLANG} 1033)
file(REMOVE_RECURSE ${WORK_DIR})
set(_args -S ${PROBE_DIR} -B ${WORK_DIR} -G "${GENERATOR}"
          "-DCMAKE_C_COMPILER=${C_COMPILER}" "-DCMAKE_CXX_COMPILER=${CXX_COMPILER}"
          # Only the compile is under test: skipping the compilers' link
          # check keeps the configure short.
          -DCMAKE_C_COMPILER_WORKS=ON -DCMAKE_CXX_COMPILER_WORKS=ON
          "-DCMAKE_BUILD_TYPE=${BUILD_TYPE}"
          "-DBLFX_SOURCE_INCLUDE_DIR=${SOURCE_INCLUDE_DIR}"
          "-DBLFX_BINARY_INCLUDE_DIR=${BINARY_INCLUDE_DIR}"
          "-DPROBE_LANGUAGE=${LANGUAGE}" "-DPROBE_WCHAR=${WCHAR}" "-DPROBE_FLAGS=${FLAGS}"
          "-DPROBE_UCHAR=${UCHAR}" "-DPROBE_ASSIGN_CHAR16=${ASSIGN_CHAR16}")
execute_process(COMMAND ${CMAKE_COMMAND} ${_args}
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "configuring the probe failed (exit ${rc}):\n${out}\n${err}")
endif()
set(_config_args "")
if(NOT "${CONFIG}" STREQUAL "")
  set(_config_args --config "${CONFIG}")
endif()

execute_process(COMMAND ${CMAKE_COMMAND} --build ${WORK_DIR} --verbose --target blfx_wchar_control ${_config_args}
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
set(_control_rc ${rc})
message(STATUS "control build (exit ${rc}):\n${out}\n${err}")

execute_process(COMMAND ${CMAKE_COMMAND} --build ${WORK_DIR} --verbose --target blfx_wchar_probe ${_config_args}
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
message(STATUS "probe build (exit ${rc}):\n${out}\n${err}")
if(rc EQUAL 0)
  message(STATUS "PROBE_COMPILED")
  return()
endif()
if(NOT _control_rc EQUAL 0)
  message(STATUS "not judged: the control did not build, so BL_WCHAR is not a complete type here")
  return()
endif()

# The lines of the header that declare the check.
file(READ ${SOURCE_INCLUDE_DIR}/blfx/binlog_compat.h _rest)
set(_check_lines "")
set(_offset 0)
while(TRUE)
  string(FIND "${_rest}" "\ntypedef char blfx_bl_wchar_width_check[" _at)
  if(_at EQUAL -1)
    break()
  endif()
  math(EXPR _at "${_at} + 1")
  string(SUBSTRING "${_rest}" 0 ${_at} _before)
  string(REGEX REPLACE "[^\n]" "" _newlines "${_before}")
  string(LENGTH "${_newlines}" _count)
  math(EXPR _offset "${_offset} + ${_count}")
  math(EXPR _line "${_offset} + 1")  # lines are counted from 1
  list(APPEND _check_lines ${_line})
  string(SUBSTRING "${_rest}" ${_at} -1 _rest)
endwhile()

set(_where "binlog_compat\\.h(:(@):[0-9]+:|\\((@)(,[0-9]+)?\\) ?:) ")
set(_negative "(size of array [^ ]*blfx_bl_wchar_width_check[^ ]* is negative|size [^ ]*-1[^ ]* of array [^ ]*blfx_bl_wchar_width_check[^ ]* is negative|[^ ]*blfx_bl_wchar_width_check[^ ]* declared as an array with a negative size|error C2118)")
set(_narrowing "narrowing conversion of [^ ]*-1[^ ]*")
string(REGEX MATCH "[^\n]*(:[0-9]+:[0-9]+: (fatal )?error|\\([0-9]+(,[0-9]+)?\\) ?: (fatal )?error)[^\n]*" _first "${out}${err}")
set(_first_ok FALSE)
set(_negative_seen FALSE)
foreach(_n IN LISTS _check_lines)
  string(REPLACE "@" "${_n}" _at_line "${_where}")
  if(_first MATCHES "${_at_line}" AND (_first MATCHES "${_negative}" OR _first MATCHES "${_narrowing}"))
    set(_first_ok TRUE)
  endif()
  if("${out}${err}" MATCHES "${_at_line}[^\n]*${_negative}")
    set(_negative_seen TRUE)
  endif()
endforeach()
if(_first_ok AND _negative_seen)
  message(STATUS "WIDTH_CHECK_REFUSED")
else()
  message(STATUS "not judged a width-check refusal: first error '${_first}'")
endif()
