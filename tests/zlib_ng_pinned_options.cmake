# Configures blfx afresh with BLFX_USE_VENDORED_ZLIB_NG=ON in a Debug build,
# with every zlib-ng option that changes its output or the streams it
# accepts set against blfx's choice on the command line, and passes only if
# the zlib-ng target is still compiled as blfx fixes it: none of those
# options' definitions or flags, no ZLIB_DEBUG, no warnings as errors (with
# CMAKE_COMPILE_WARNING_AS_ERROR on as well), and zlib-ng's own WITH_OPTIM
# definition present (so the definitions were really read). zlib-ng defines
# WITH_ALL_FALLBACKS itself unless it builds for x86_64 with SSE2, so its
# absence is required only there (SYSTEM_PROCESSOR and SIZEOF_VOID_P come
# from the calling build, SSE2 from zlib-ng's X86_SSE2 definition). The
# target's compile definitions and flags come from CMake's file API, for any
# generator.
file(REMOVE_RECURSE ${WORK_DIR})
file(WRITE ${WORK_DIR}/.cmake/api/v1/query/codemodel-v2 "")
execute_process(
  COMMAND ${CMAKE_COMMAND} -S ${SOURCE_DIR} -B ${WORK_DIR} -G ${GENERATOR}
          "-DCMAKE_C_COMPILER=${C_COMPILER}" "-DCMAKE_CXX_COMPILER=${CXX_COMPILER}"
          -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CONFIGURATION_TYPES=Debug -DBUILD_TESTING=OFF
          "-DBLFX_EXPERIMENTAL_WIN32=${EXPERIMENTAL_WIN32}"
          -DBLFX_USE_VENDORED_ZLIB=OFF -DBLFX_USE_VENDORED_ZLIB_NG=ON
          -DWITH_INFLATE_ALLOW_INVALID_DIST=ON -DWITH_INFLATE_STRICT=ON -DWITH_REDUCED_MEM=ON
          -DWITH_NEW_STRATEGIES=OFF -DWITH_OPTIM=OFF -DWITH_ALL_FALLBACKS=ON -DWITH_CRC32_CHORBA=OFF
          -DWITH_DFLTCC_DEFLATE=ON -DWITH_DFLTCC_INFLATE=ON -DWITH_CODE_COVERAGE=ON
          -DWITH_MAINTAINER_WARNINGS=ON -DWITH_SANITIZER=Address -DCMAKE_COMPILE_WARNING_AS_ERROR=ON
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
message(STATUS "configure (exit ${rc}):\n${out}\n${err}")
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "the configure failed")
endif()

file(GLOB _index ${WORK_DIR}/.cmake/api/v1/reply/index-*.json)
list(LENGTH _index _count)
if(NOT _count EQUAL 1)
  message(FATAL_ERROR "expected one file-API index, found ${_count}")
endif()
set(_reply ${WORK_DIR}/.cmake/api/v1/reply)
file(READ ${_index} _json)
string(JSON _objects LENGTH "${_json}" objects)
set(_codemodel "")
math(EXPR _last "${_objects} - 1")
foreach(i RANGE ${_last})
  string(JSON _kind GET "${_json}" objects ${i} kind)
  if(_kind STREQUAL "codemodel")
    string(JSON _codemodel GET "${_json}" objects ${i} jsonFile)
  endif()
endforeach()
if(_codemodel STREQUAL "")
  message(FATAL_ERROR "the file API wrote no codemodel")
endif()
file(READ ${_reply}/${_codemodel} _model)
string(JSON _configs LENGTH "${_model}" configurations)
set(_target_file "")
math(EXPR _last "${_configs} - 1")
foreach(c RANGE ${_last})
  string(JSON _name GET "${_model}" configurations ${c} name)
  if(_name STREQUAL "Debug")
    string(JSON _targets LENGTH "${_model}" configurations ${c} targets)
    math(EXPR _tlast "${_targets} - 1")
    foreach(t RANGE ${_tlast})
      string(JSON _tname GET "${_model}" configurations ${c} targets ${t} name)
      if(_tname STREQUAL "zlib-ng")
        string(JSON _target_file GET "${_model}" configurations ${c} targets ${t} jsonFile)
      endif()
    endforeach()
  endif()
endforeach()
if(_target_file STREQUAL "")
  message(FATAL_ERROR "no zlib-ng target in the Debug configuration")
endif()

file(READ ${_reply}/${_target_file} _target)
set(_seen "")
string(JSON _groups LENGTH "${_target}" compileGroups)
if(_groups EQUAL 0)
  message(FATAL_ERROR "the zlib-ng target has no compile groups")
endif()
math(EXPR _glast "${_groups} - 1")
foreach(g RANGE ${_glast})
  string(JSON _n ERROR_VARIABLE _e LENGTH "${_target}" compileGroups ${g} defines)
  if(NOT _e)
    math(EXPR _dlast "${_n} - 1")
    foreach(d RANGE ${_dlast})
      string(JSON _v GET "${_target}" compileGroups ${g} defines ${d} define)
      list(APPEND _seen "define ${_v}")
    endforeach()
  endif()
  string(JSON _n ERROR_VARIABLE _e LENGTH "${_target}" compileGroups ${g} compileCommandFragments)
  if(NOT _e)
    math(EXPR _flast "${_n} - 1")
    foreach(f RANGE ${_flast})
      string(JSON _v GET "${_target}" compileGroups ${g} compileCommandFragments ${f} fragment)
      list(APPEND _seen "flags ${_v}")
    endforeach()
  endif()
endforeach()
string(JOIN "\n" _text ${_seen})
message(STATUS "zlib-ng (Debug) compiles with:\n${_text}")

set(_failed FALSE)
if(NOT _text MATCHES "define WITH_OPTIM(\n|$)")
  message(SEND_ERROR "WITH_OPTIM is not defined: the definitions were not read, or WITH_OPTIM was turned off")
  set(_failed TRUE)
endif()
set(_bad_list INFLATE_ALLOW_INVALID_DISTANCE_TOOFAR_ARRR INFLATE_STRICT NO_QUICK_STRATEGY NO_MEDIUM_STRATEGY
              NO_LIT_MEM HASH_SIZE WITHOUT_CHORBA DFLTCC ZLIB_DEBUG coverage fprofile-arcs fsanitize
              "[-/]WX" "Werror")
if(SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64|x64)$" AND SIZEOF_VOID_P EQUAL 8
   AND _text MATCHES "define X86_SSE2(
|$)")
  message(STATUS "x86_64 with SSE2: WITH_ALL_FALLBACKS must be absent")
  list(APPEND _bad_list WITH_ALL_FALLBACKS)
else()
  message(STATUS "not x86_64 with SSE2 (${SYSTEM_PROCESSOR}, ${SIZEOF_VOID_P}-byte pointers): "
                 "zlib-ng may define WITH_ALL_FALLBACKS itself")
endif()
foreach(_bad IN LISTS _bad_list)
  if(_text MATCHES "${_bad}")
    message(SEND_ERROR "zlib-ng is compiled with ${_bad}")
    set(_failed TRUE)
  endif()
endforeach()
file(REMOVE_RECURSE ${WORK_DIR})
if(_failed)
  message(FATAL_ERROR "zlib-ng's options are not fixed as blfx fixes them")
endif()
message(STATUS "zlib-ng compiled as fixed")
