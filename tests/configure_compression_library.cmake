# Which compression library a configure of blfx picks, and what it says when
# it cannot: one CASE (below) per run. Every configure is a fresh process.
#
# All cases but default_real_tree configure a copy of blfx's CMake files and
# sources whose vendors/ folders are small stand-ins written here, so they
# run in every build, whatever submodules are checked out, and quickly; the
# installed zlib is a stand-in too (a header with a version, a library file
# that is never linked). default_real_tree configures the source tree itself
# with its real vendors/zlib-ng.
#
# The library picked is read from blfx's own line "compression library
# target: <BLFX_ZLIB_TARGET>", the variable every later decision compares.
# The output is always printed. CMake wraps long messages, so whitespace is
# collapsed before a message is matched.
cmake_policy(VERSION 3.21)
file(REMOVE_RECURSE ${WORK_DIR})
set(_tree ${WORK_DIR}/blfx)
set(_build ${WORK_DIR}/build)
set(_args
  "-DCMAKE_C_COMPILER=${C_COMPILER}" "-DCMAKE_CXX_COMPILER=${CXX_COMPILER}"
  # Nothing is built: skipping the compiler's link check keeps it short.
  -DCMAKE_C_COMPILER_WORKS=ON -DCMAKE_CXX_COMPILER_WORKS=ON
  -DCMAKE_BUILD_TYPE=Release "-DBLFX_EXPERIMENTAL_WIN32=${EXPERIMENTAL_WIN32}")

function(make_tree)
  file(MAKE_DIRECTORY ${_tree})
  file(COPY ${SOURCE_DIR}/CMakeLists.txt ${SOURCE_DIR}/LICENSE ${SOURCE_DIR}/cmake
            ${SOURCE_DIR}/include ${SOURCE_DIR}/src DESTINATION ${_tree})
  # As an uninitialised submodule leaves them.
  file(MAKE_DIRECTORY ${_tree}/vendors/zlib ${_tree}/vendors/zlib-ng)
  file(WRITE ${WORK_DIR}/installed/zlib.h "#define ZLIB_VERSION \"1.3.1\"\n")
  file(WRITE ${WORK_DIR}/installed/z.lib "")
endfunction()

function(check_out_zlib)
  file(STRINGS ${_tree}/cmake/zlib_vendored.cmake _lines REGEX "[a-z0-9]+[.]c[)]?$")
  foreach(_line IN LISTS _lines)
    string(REGEX MATCH "[a-z0-9]+[.]c" _name "${_line}")
    file(WRITE ${_tree}/vendors/zlib/${_name} "")
  endforeach()
  if(NOT EXISTS ${_tree}/vendors/zlib/inflate.c)
    message(FATAL_ERROR "the sources of cmake/zlib_vendored.cmake were not found")
  endif()
  file(WRITE ${_tree}/vendors/zlib/zlib.h "")
  file(WRITE ${_tree}/vendors/zlib/LICENSE "")
endfunction()

function(check_out_zlib_ng)
  set(_dir ${_tree}/vendors/zlib-ng)
  file(WRITE ${_dir}/zlib-ng.h.in "")
  file(WRITE ${_dir}/LICENSE.md "")
  file(WRITE ${_dir}/zlib.c "")
  file(WRITE ${_dir}/CMakeLists.txt [=[
cmake_minimum_required(VERSION 3.14...3.31.0)
project(zlib LANGUAGES C)
add_library(zlib-ng zlib.c)
add_library(zlib-ng::zlib ALIAS zlib-ng)
target_include_directories(zlib-ng PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>)
]=])
endfunction()

# configure(<source dir> <argument>...): sets rc and flat.
macro(configure source)
  execute_process(COMMAND ${CMAKE_COMMAND} -S ${source} -B ${_build} -G ${GENERATOR} ${_args} ${ARGN}
    RESULT_VARIABLE rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
  message(STATUS "configure ${ARGN} (exit ${rc}):\n${_out}\n${_err}")
  string(REGEX REPLACE "[ \t\r\n]+" " " flat "${_out} ${_err}")
endmacro()

function(expect_library want source)
  configure(${source} ${ARGN})
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "the configure failed; it should have picked ${want}")
  endif()
  if(NOT flat MATCHES "compression library target: ([^ ]+)" OR NOT CMAKE_MATCH_1 STREQUAL want)
    message(FATAL_ERROR "the configure picked '${CMAKE_MATCH_1}', not ${want}")
  endif()
endfunction()

# expect_refusal(<source dir> <text>... [ARGS <argument>...]): every text is
# in the message.
function(expect_refusal source)
  cmake_parse_arguments(PARSE_ARGV 1 _p "" "" "ARGS")
  configure(${source} ${_p_ARGS})
  if(rc EQUAL 0)
    message(FATAL_ERROR "the configure succeeded; blfx should have refused it")
  endif()
  foreach(_text IN LISTS _p_UNPARSED_ARGUMENTS)
    string(FIND "${flat}" "${_text}" _at)
    if(_at EQUAL -1)
      message(FATAL_ERROR "the configure failed, but its message does not say: ${_text}")
    endif()
  endforeach()
endfunction()

# A project that adds blfx, with the lines given before add_subdirectory. It
# enables C++ only, as many projects do.
function(make_parent)
  string(JOIN "\n" _lines ${ARGN})
  file(WRITE ${WORK_DIR}/parent/main.cpp "int main() {}\n")
  file(WRITE ${WORK_DIR}/parent/CMakeLists.txt
"cmake_minimum_required(VERSION 3.21)
project(parent LANGUAGES CXX)
${_lines}
add_subdirectory(\"${_tree}\" blfx)
add_executable(parent main.cpp)
target_link_libraries(parent PRIVATE blfx::blfx)
")
endfunction()

set(_zlib -DBLFX_USE_VENDORED_ZLIB=ON)
set(_no_zlib -DBLFX_USE_VENDORED_ZLIB=OFF)
set(_ng -DBLFX_USE_VENDORED_ZLIB_NG=ON)
set(_no_ng -DBLFX_USE_VENDORED_ZLIB_NG=OFF)
set(_no_tests -DBLFX_BUILD_TESTS=OFF)
set(_both "BLFX_USE_VENDORED_ZLIB and BLFX_USE_VENDORED_ZLIB_NG cannot both be ON")
set(_installed "-DZLIB_INCLUDE_DIR=${WORK_DIR}/installed" "-DZLIB_LIBRARY=${WORK_DIR}/installed/z.lib")

set(_values "it takes AUTO, ON or OFF")

if(CASE STREQUAL "default_real_tree")
  expect_library(zlib-ng ${SOURCE_DIR} ${_no_tests})

elseif(CASE STREQUAL "options")
  make_tree()
  check_out_zlib()
  check_out_zlib_ng()
  expect_library(zlib-ng ${_tree} ${_no_tests})
  expect_refusal(${_tree} "${_values}" ARGS ${_no_tests} -DBLFX_USE_VENDORED_ZLIB_NG=zlib)
  expect_refusal(${_tree} "${_values}" ARGS ${_no_tests} -DBLFX_USE_VENDORED_ZLIB_NG=)
  expect_library(blfx_zlib ${_tree} ${_no_tests} ${_zlib} -DBLFX_USE_VENDORED_ZLIB_NG=auto)
  expect_library(zlib-ng ${_tree} ${_no_tests} ${_no_zlib} -DBLFX_USE_VENDORED_ZLIB_NG=auto)
  foreach(_case "blfx_zlib|${_zlib}" "ZLIB::ZLIB|${_no_ng}" "zlib-ng|${_ng}" "zlib-ng|${_ng}|${_no_zlib}"
                "blfx_zlib|${_zlib}|${_no_ng}" "ZLIB::ZLIB|${_no_zlib}|${_no_ng}")
    string(REPLACE "|" ";" _case "${_case}")
    list(POP_FRONT _case _want)
    file(REMOVE_RECURSE ${_build})
    expect_library(${_want} ${_tree} ${_no_tests} ${_installed} ${_case})
  endforeach()
  file(REMOVE_RECURSE ${_build})
  expect_refusal(${_tree} "${_both}" ARGS ${_no_tests} ${_zlib} ${_ng})

elseif(CASE STREQUAL "reconfigure")
  # One build folder, each line's options given on top of what it remembers.
  make_tree()
  check_out_zlib()
  check_out_zlib_ng()
  expect_library(zlib-ng ${_tree} ${_no_tests} ${_installed})
  expect_library(blfx_zlib ${_tree} ${_zlib})
  expect_library(blfx_zlib ${_tree})
  expect_library(zlib-ng ${_tree} ${_no_zlib})
  expect_refusal(${_tree} "${_both}" ARGS ${_zlib} ${_ng})
  expect_library(blfx_zlib ${_tree} ${_no_ng})
  expect_library(ZLIB::ZLIB ${_tree} ${_no_zlib})
  # Asked for by name, zlib-ng is not dropped for another library.
  expect_library(zlib-ng ${_tree} ${_ng})
  expect_refusal(${_tree} "${_both}" ARGS ${_zlib})
  expect_library(blfx_zlib ${_tree} -DBLFX_USE_VENDORED_ZLIB_NG=AUTO)

elseif(CASE STREQUAL "missing_submodule")
  make_tree()
  check_out_zlib()
  set(_says "vendors/zlib-ng is not checked out" "submodule update --init vendors/zlib-ng"
            "-DBLFX_USE_VENDORED_ZLIB_NG=OFF")
  # The installed zlib is there to be found: it must not be used unasked.
  expect_refusal(${_tree} ${_says} ARGS ${_no_tests} ${_installed})
  expect_refusal(${_tree} ${_says} ARGS ${_ng})
  # The way out works in the folder that failed.
  expect_library(ZLIB::ZLIB ${_tree} ${_no_ng})
  file(REMOVE_RECURSE ${_build})
  expect_refusal(${_tree} ${_says} ARGS ${_no_tests})
  expect_library(blfx_zlib ${_tree} ${_zlib})
  file(REMOVE_RECURSE ${_build})
  expect_refusal(${_tree} ${_says} ARGS ${_no_tests})
  check_out_zlib_ng()
  expect_library(zlib-ng ${_tree})

elseif(CASE STREQUAL "missing_zlib_submodule")
  make_tree()
  check_out_zlib_ng()
  set(_says "vendors/zlib is not checked out" "submodule update --init vendors/zlib ")
  expect_refusal(${_tree} ${_says} "-DBLFX_BUILD_TESTS=OFF")
  expect_library(zlib-ng ${_tree} ${_no_tests})
  expect_refusal(${_tree} ${_says} "BLFX_USE_VENDORED_ZLIB is ON" ARGS ${_zlib})

elseif(CASE STREQUAL "subproject")
  make_tree()
  check_out_zlib()
  check_out_zlib_ng()
  # Each parent is configured twice: what the first run left in the cache
  # must not change the second's answer.
  foreach(_case "zlib-ng|" "blfx_zlib|set(BLFX_USE_VENDORED_ZLIB ON)" "ZLIB::ZLIB|set(BLFX_USE_VENDORED_ZLIB_NG OFF)"
                "zlib-ng|set(BLFX_USE_VENDORED_ZLIB_NG ON)|set(BLFX_USE_VENDORED_ZLIB OFF)"
                "zlib-ng|set(BLFX_USE_VENDORED_ZLIB_NG ON CACHE BOOL \"\" FORCE)"
                "blfx_zlib|set(BLFX_USE_VENDORED_ZLIB ON CACHE BOOL \"\" FORCE)")
    string(REPLACE "|" ";" _case "${_case}")
    list(POP_FRONT _case _want)
    make_parent(${_case})
    file(REMOVE_RECURSE ${_build})
    expect_library(${_want} ${WORK_DIR}/parent ${_installed})
    expect_library(${_want} ${WORK_DIR}/parent)
  endforeach()
  # A parent with a zlib-ng of its own.
  foreach(_name zlib-ng zlib-ng::zlib)
    make_parent("add_library(${_name} INTERFACE IMPORTED)")
    file(REMOVE_RECURSE ${_build})
    expect_refusal(${WORK_DIR}/parent "already has a target ${_name}," "BLFX_USE_VENDORED_ZLIB_NG to OFF")
    expect_library(blfx_zlib ${WORK_DIR}/parent ${_zlib})
  endforeach()

else()
  message(FATAL_ERROR "unknown CASE '${CASE}'")
endif()
file(REMOVE_RECURSE ${WORK_DIR})
message(STATUS "${CASE}: as expected")
