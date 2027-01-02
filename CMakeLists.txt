cmake_minimum_required(VERSION 3.21)

project(blfx VERSION 0.4.0 LANGUAGES C CXX) # x-release-please-version

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------
set(BLFX_CXX_STANDARD "20" CACHE STRING "C++ standard blfx is built with (20 or 23)")
set_property(CACHE BLFX_CXX_STANDARD PROPERTY STRINGS "20" "23")
if(NOT BLFX_CXX_STANDARD STREQUAL "20" AND NOT BLFX_CXX_STANDARD STREQUAL "23")
  message(FATAL_ERROR "BLFX_CXX_STANDARD must be 20 or 23, not '${BLFX_CXX_STANDARD}'")
endif()

option(BLFX_BUILD_SHARED "Build blfx as a shared library" OFF)
option(BLFX_WITH_C_ABI "Build the binlog-style C interface (blfx/binlog_compat.h, blfx/blfx_ext.h)" ON)
option(BLFX_USE_VENDORED_ZLIB "Build zlib from vendors/zlib instead of find_package(ZLIB)" OFF)
# Three values. AUTO, the default, is ON unless BLFX_USE_VENDORED_ZLIB is ON;
# it is decided anew at every configure, so a build folder configured with the
# default can be switched with -DBLFX_USE_VENDORED_ZLIB=ON or =OFF alone. No
# cache entry is made when a parent project has set a normal variable (as
# option() does).
if(NOT DEFINED BLFX_USE_VENDORED_ZLIB_NG OR DEFINED CACHE{BLFX_USE_VENDORED_ZLIB_NG})
  set(BLFX_USE_VENDORED_ZLIB_NG AUTO CACHE STRING
      "Build zlib-ng (native API) from vendors/zlib-ng instead of using zlib (AUTO: ON unless BLFX_USE_VENDORED_ZLIB is ON)")
  set_property(CACHE BLFX_USE_VENDORED_ZLIB_NG PROPERTY STRINGS AUTO ON OFF)
endif()
option(BLFX_BUILD_FUZZERS "Build the fuzz targets (Clang, libFuzzer)" OFF)
option(BLFX_ORACLE_TESTS "Build the differential test against a licensed library (local only)" OFF)
option(BLFX_REALFILE_TESTS "Build the structure check over local real logs (local only)" OFF)
option(BLFX_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(BLFX_EXPERIMENTAL_WIN32 "Allow the experimental 32-bit Windows build" OFF)
# A project that adds blfx with add_subdirectory gets neither blfx's tests
# nor its install rules unless it asks for them; built on its own, blfx has
# both (BUILD_TESTING then decides the tests, as before).
option(BLFX_BUILD_TESTS "Build blfx's tests (default: ON when blfx is the top-level project)"
       ${PROJECT_IS_TOP_LEVEL})
option(BLFX_INSTALL "Generate blfx's install rules (default: ON when blfx is the top-level project)"
       ${PROJECT_IS_TOP_LEVEL})
set(BLFX_SANITIZE "" CACHE STRING
    "Sanitizers to enable: 'address;undefined' (GCC/Clang) or 'address' (MSVC); empty for none")

if(BLFX_SANITIZE)
  set(_blfx_debug_views_default ON)
else()
  set(_blfx_debug_views_default OFF)
endif()
option(BLFX_DEBUG_VIEWS "Check object views for use after invalidation (ON by default with sanitizers)"
       ${_blfx_debug_views_default})

# blfx links one compression library: the vendored zlib-ng (the default) or
# zlib, found or vendored. From here on BLFX_USE_VENDORED_ZLIB_NG is ON or OFF,
# in blfx's own scope only.
string(TOUPPER "${BLFX_USE_VENDORED_ZLIB_NG}" _blfx_zlib_ng)
if(NOT _blfx_zlib_ng MATCHES "^(AUTO|ON|OFF|YES|NO|TRUE|FALSE|Y|N|1|0)$")
  message(FATAL_ERROR "blfx: BLFX_USE_VENDORED_ZLIB_NG is '${BLFX_USE_VENDORED_ZLIB_NG}'; it takes AUTO, ON or OFF.")
endif()
if(_blfx_zlib_ng STREQUAL "AUTO")
  if(BLFX_USE_VENDORED_ZLIB)
    set(BLFX_USE_VENDORED_ZLIB_NG OFF)
  else()
    set(BLFX_USE_VENDORED_ZLIB_NG ON)
  endif()
endif()
if(BLFX_USE_VENDORED_ZLIB AND BLFX_USE_VENDORED_ZLIB_NG)
  message(FATAL_ERROR "blfx: BLFX_USE_VENDORED_ZLIB and BLFX_USE_VENDORED_ZLIB_NG cannot both be ON; "
                      "blfx links either zlib or zlib-ng.")
endif()

# ---------------------------------------------------------------------------
# Platform guards. They come before any find_package so that they fire first.
# ---------------------------------------------------------------------------
# The differential test loads a licensed library from a path given at run
# time; it is local only, never part of CI, an install or a release. The
# CI refusal comes first and keeps its wording: a CI check looks for it.
if(BLFX_ORACLE_TESTS)
  if(DEFINED ENV{CI} OR DEFINED ENV{GITHUB_ACTIONS})
    message(FATAL_ERROR
      "blfx: BLFX_ORACLE_TESTS=ON is refused in CI (CI or GITHUB_ACTIONS is set): the differential "
      "test against a licensed library runs only locally.")
  endif()
  # It compares a library built without sanitizers, so it is built without
  # them too; it links blfx statically, so that its own functions cannot be
  # interposed by the library's; and it calls the C interface.
  if(NOT "${BLFX_SANITIZE}" STREQUAL "")
    message(FATAL_ERROR "blfx: the differential test needs a build without sanitizers "
                        "(BLFX_SANITIZE is '${BLFX_SANITIZE}').")
  endif()
  if(BLFX_BUILD_SHARED)
    message(FATAL_ERROR "blfx: the differential test needs a static blfx (BLFX_BUILD_SHARED=OFF).")
  endif()
  if(NOT BLFX_WITH_C_ABI)
    message(FATAL_ERROR "blfx: the differential test needs the C interface (BLFX_WITH_C_ABI=ON).")
  endif()
  if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "blfx: the differential test runs on 64-bit targets only.")
  endif()
endif()
# The structure check reads real logs from a directory named at run time; it
# is local only, never part of CI, an install or a release.
if(BLFX_REALFILE_TESTS AND (DEFINED ENV{CI} OR DEFINED ENV{GITHUB_ACTIONS}))
  message(FATAL_ERROR
    "blfx: BLFX_REALFILE_TESTS=ON is refused in CI (CI or GITHUB_ACTIONS is set): the structure "
    "check over real logs runs only locally.")
endif()
# A sanitizer's report prints memory and paths, outside the check's fixed
# output, so the check is built without sanitizers (as the differential test).
if(BLFX_REALFILE_TESTS AND NOT "${BLFX_SANITIZE}" STREQUAL "")
  message(FATAL_ERROR "blfx: the structure check over real logs needs a build without sanitizers "
                      "(BLFX_SANITIZE is '${BLFX_SANITIZE}').")
endif()
if(CMAKE_SIZEOF_VOID_P EQUAL 4 AND NOT (WIN32 AND BLFX_EXPERIMENTAL_WIN32))
  message(FATAL_ERROR
    "blfx: 32-bit builds are not supported. 32-bit Windows is an experimental target; "
    "configure with -DBLFX_EXPERIMENTAL_WIN32=ON to build it on purpose.")
endif()
# The 32-bit Windows target asked for (the option, or vcpkg's x86-windows
# triplet) needs a 32-bit compiler: from a 64-bit developer environment
# MSVC would build 64-bit code against 32-bit libraries.
if((BLFX_EXPERIMENTAL_WIN32 OR VCPKG_TARGET_TRIPLET MATCHES "^x86-windows") AND NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR
    "blfx: BLFX_EXPERIMENTAL_WIN32=ON or the x86-windows triplet asks for the 32-bit Windows target, "
    "but the compiler builds ${CMAKE_SIZEOF_VOID_P}-byte pointers. Configure from an x86 developer "
    "environment (vcvars32.bat, or the x86 Native Tools Command Prompt) in a fresh build directory.")
endif()
if(CMAKE_CXX_BYTE_ORDER STREQUAL "BIG_ENDIAN")
  message(FATAL_ERROR "blfx: big-endian hosts are not supported.")
endif()
# The fuzz targets are libFuzzer programs: Clang with its GCC-style driver
# only, with the address sanitizer. They reach blfx's internal functions, so
# blfx must be static.
if(BLFX_BUILD_FUZZERS)
  if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    set(_blfx_fuzz_compiler "clang-cl")
  else()
    set(_blfx_fuzz_compiler "${CMAKE_CXX_COMPILER_ID}")
  endif()
  if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    message(FATAL_ERROR
      "blfx: BLFX_BUILD_FUZZERS needs Clang with its GNU-style driver (libFuzzer), not "
      "${_blfx_fuzz_compiler} (${CMAKE_CXX_COMPILER}); use the linux-clang-fuzz preset.")
  endif()
  if(BLFX_BUILD_SHARED)
    message(FATAL_ERROR "blfx: BLFX_BUILD_FUZZERS needs a static blfx (BLFX_BUILD_SHARED=OFF).")
  endif()
  # fuzz_cabi measures blocks with the address sanitizer's allocator, and
  # the overflows the targets exist to find are reported by it.
  if(NOT "address" IN_LIST BLFX_SANITIZE)
    message(FATAL_ERROR
      "blfx: BLFX_BUILD_FUZZERS needs the address sanitizer (BLFX_SANITIZE containing address, as the "
      "linux-clang-fuzz preset sets); BLFX_SANITIZE is '${BLFX_SANITIZE}'.")
  endif()
endif()

set(CMAKE_CXX_STANDARD ${BLFX_CXX_STANDARD})
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# blfx has no C++ modules. CMake's compiler checks can scan for them all the
# same, and with clang but no clang-scan-deps every C++ check then fails,
# whatever it checks: generate_export_header() below would export nothing.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

if(NOT DEFINED CMAKE_RUNTIME_OUTPUT_DIRECTORY)
  # One output directory so that test executables find a shared blfx on Windows.
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(GenerateExportHeader)
include(${PROJECT_SOURCE_DIR}/cmake/warnings.cmake)
include(${PROJECT_SOURCE_DIR}/cmake/sanitizers.cmake)
include(${PROJECT_SOURCE_DIR}/cmake/cabi_exports.cmake)

# ---------------------------------------------------------------------------
# blfx::result is std::expected only when blfx itself is built as C++23 and the
# standard library has it. Decided once here and recorded in blfx/config.hpp,
# so the library and every consumer see the same type.
# ---------------------------------------------------------------------------
set(BLFX_RESULT_IS_STD_EXPECTED OFF)
if(BLFX_CXX_STANDARD STREQUAL "23")
  set(_blfx_probe_dir ${PROJECT_BINARY_DIR}/blfx_expected_probe)
  file(WRITE ${_blfx_probe_dir}/expected_probe.cpp
    "#include <expected>\nint main() { std::expected<int, int> e{1}; return e.has_value() ? 0 : 1; }\n")
  try_compile(BLFX_HAVE_STD_EXPECTED ${_blfx_probe_dir}/build ${_blfx_probe_dir}/expected_probe.cpp
              CXX_STANDARD 23 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
              OUTPUT_VARIABLE _blfx_probe_output)
  if(NOT BLFX_HAVE_STD_EXPECTED)
    message(FATAL_ERROR "blfx: BLFX_CXX_STANDARD=23 needs std::expected, which this toolchain "
                        "does not provide:\n${_blfx_probe_output}")
  endif()
  set(BLFX_RESULT_IS_STD_EXPECTED ON)
endif()

# ---------------------------------------------------------------------------
# The compression library: exactly one derived variable decides which one is
# linked: BLFX_ZLIB_TARGET is zlib-ng (the vendored zlib-ng), blfx_zlib (the
# vendored zlib) or ZLIB::ZLIB. Every later decision compares it.
# ---------------------------------------------------------------------------
if(BLFX_USE_VENDORED_ZLIB_NG)
  include(${PROJECT_SOURCE_DIR}/cmake/zlib_ng_vendored.cmake)
  blfx_add_vendored_zlib_ng()
  set(BLFX_ZLIB_TARGET zlib-ng)
elseif(BLFX_USE_VENDORED_ZLIB)
  include(${PROJECT_SOURCE_DIR}/cmake/zlib_vendored.cmake)
  set(BLFX_ZLIB_TARGET blfx_zlib)
else()
  # 1.2.12: see the version check in src/format/zlib_codec.cpp.
  find_package(ZLIB 1.2.12 REQUIRED)
  set(BLFX_ZLIB_TARGET ZLIB::ZLIB)
endif()
# tests/configure_compression_library.cmake reads this line.
message(STATUS "blfx: compression library target: ${BLFX_ZLIB_TARGET}")

# ---------------------------------------------------------------------------
# The library
# ---------------------------------------------------------------------------
set(BLFX_GENERATED_INCLUDE_DIR ${PROJECT_BINARY_DIR}/include)

if(BLFX_BUILD_SHARED)
  add_library(blfx SHARED)
else()
  add_library(blfx STATIC)
endif()
add_library(blfx::blfx ALIAS blfx)

target_sources(blfx PRIVATE
  src/api/metadata.cpp
  src/api/object_view.cpp
  src/api/reader.cpp
  src/api/reader_peek.cpp
  src/api/writer.cpp
  src/config_check.cpp
  src/error.cpp
  src/format/container_reader.cpp
  src/format/container_writer.cpp
  src/format/file_header.cpp
  src/format/last_object_time.cpp
  src/format/metadata_scan.cpp
  src/format/object_stream.cpp
  src/format/object_writer.cpp
  src/format/seek_index.cpp
  src/format/seek_index_writer.cpp
  src/format/tail.cpp
  src/format/zlib_codec.cpp
  src/io/file_sink_registry.cpp
  src/io/memory_sink.cpp
  src/io/memory_source.cpp
  src/types/codec_can.cpp
  src/types/codec_can_xl.cpp
  src/types/codec_canfd64.cpp
  src/types/codec_common.cpp
  src/types/codec_ethernet.cpp
  src/types/codec_flexray.cpp
  src/types/codec_general.cpp
  src/types/codec_general_var.cpp
  src/types/codec_lin.cpp
  src/types/codec_most.cpp
  src/types/codec_most_var.cpp
  src/types/codec_test_structure.cpp
  src/types/codec_tpdiag.cpp
  src/types/seek_key.cpp
  src/types/timestamp.cpp
  src/types/type_table.cpp
  src/types/wide.cpp)
if(WIN32)
  target_sources(blfx PRIVATE src/io/file_source_win32.cpp)
else()
  target_sources(blfx PRIVATE src/io/file_source_posix.cpp)
endif()
if(BLFX_WITH_C_ABI)
  # binlog_api.cpp: the binlog-compatible functions (blfx/binlog_compat.h);
  # ext_api.cpp: blfx's own C functions on the same handles (blfx/blfx_ext.h).
  target_sources(blfx PRIVATE src/cabi/binlog_api.cpp src/cabi/ext_api.cpp src/cabi/compat_checks.cpp
    src/cabi/handle_lock.cpp src/cabi/handles.cpp src/cabi/memory_form.cpp src/cabi/read_blocks.cpp src/cabi/read_state.cpp)
  if(WIN32)
    # blfx/binlog_compat.h includes <windows.h> and leaves these two to its
    # includer; blfx's own sources set them for themselves only.
    target_compile_definitions(blfx PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  endif()
  if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 4 AND BLFX_BUILD_SHARED)
    # A 32-bit Windows DLL exports the C functions under their plain names
    # through a module-definition file made from the two function lists
    # (cmake/cabi_exports.cmake: binlog's names and blfx's own; BLFX_C_API is
    # empty there; docs/format-notes.md section 20).
    blfx_write_cabi_def(${PROJECT_BINARY_DIR}/blfx_cabi.def)
    target_sources(blfx PRIVATE ${PROJECT_BINARY_DIR}/blfx_cabi.def)
  endif()
endif()
target_include_directories(blfx
  PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${BLFX_GENERATED_INCLUDE_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(blfx PUBLIC cxx_std_${BLFX_CXX_STANDARD})
target_link_libraries(blfx PRIVATE ${BLFX_ZLIB_TARGET})
if(BLFX_ZLIB_TARGET STREQUAL "zlib-ng")
  # src/format/zlib_api.hpp then calls zlib-ng's native API.
  target_compile_definitions(blfx PRIVATE BLFX_ZLIB_NG=1)
endif()
set_target_properties(blfx PROPERTIES
  VERSION ${PROJECT_VERSION}
  SOVERSION ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR})
if(BLFX_BUILD_SHARED)
  set_target_properties(blfx PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    C_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON)
else()
  # Static builds expand BLFX_API to nothing. The export header CMake writes
  # for a static target already does so; the definition keeps that explicit
  # for consumers of the installed package.
  target_compile_definitions(blfx PUBLIC BLFX_STATIC_DEFINE)
endif()
blfx_set_warnings(blfx)
blfx_enable_sanitizers(blfx)
if(BLFX_BUILD_FUZZERS)
  # Coverage feedback for the fuzzers comes from blfx's own code.
  target_compile_options(blfx PRIVATE -fsanitize=fuzzer-no-link)
endif()

generate_export_header(blfx
  BASE_NAME BLFX
  EXPORT_MACRO_NAME BLFX_API
  EXPORT_FILE_NAME ${BLFX_GENERATED_INCLUDE_DIR}/blfx/export.hpp)
if(BLFX_BUILD_SHARED AND NOT WIN32)
  # generate_export_header() leaves BLFX_API empty, without a word, when its
  # visibility check fails (a build directory keeps that result). The library
  # would hide every function.
  file(STRINGS ${BLFX_GENERATED_INCLUDE_DIR}/blfx/export.hpp _blfx_export_lines
       REGEX "define BLFX_API __attribute__\\(\\(visibility\\(\"default\"\\)\\)\\)")
  if(NOT _blfx_export_lines)
    message(FATAL_ERROR "blfx: CMake found no symbol visibility support in this compiler, so a "
      "shared blfx would export no function. Configure in a new build directory; if that "
      "fails too, its CMakeFiles/CMakeConfigureLog.yaml says why the check "
      "COMPILER_HAS_HIDDEN_VISIBILITY failed.")
  endif()
endif()
configure_file(cmake/version.hpp.in ${BLFX_GENERATED_INCLUDE_DIR}/blfx/version.hpp @ONLY)
configure_file(cmake/config.hpp.in ${BLFX_GENERATED_INCLUDE_DIR}/blfx/config.hpp @ONLY)

# ---------------------------------------------------------------------------
# Install and export
# ---------------------------------------------------------------------------
if(BLFX_INSTALL)
  set(_blfx_install_targets blfx)
  if(NOT BLFX_BUILD_SHARED AND BLFX_ZLIB_TARGET STREQUAL "blfx_zlib")
    # A static blfx carries its vendored zlib to the consumer's link
    # (blfx::blfx_zlib).
    list(APPEND _blfx_install_targets blfx_zlib)
  endif()
  install(TARGETS ${_blfx_install_targets}
    EXPORT blfxTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
  if(NOT BLFX_BUILD_SHARED AND BLFX_ZLIB_TARGET STREQUAL "zlib-ng")
    # The same for the vendored zlib-ng (blfx::blfx_zlibng): the library
    # only, with no include directory or definition of its own for the
    # consumer (no zlib-ng header is installed).
    install(TARGETS zlib-ng EXPORT blfxTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
  endif()
  if(BLFX_WITH_C_ABI)
    set(_blfx_c_abi_header_rule "")
  else()
    # No C interface is built, so its headers are not installed.
    set(_blfx_c_abi_header_rule PATTERN "binlog_compat.h" EXCLUDE PATTERN "blfx_ext.h" EXCLUDE)
  endif()
  install(DIRECTORY include/blfx DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h" ${_blfx_c_abi_header_rule})
  install(FILES
    ${BLFX_GENERATED_INCLUDE_DIR}/blfx/export.hpp
    ${BLFX_GENERATED_INCLUDE_DIR}/blfx/version.hpp
    ${BLFX_GENERATED_INCLUDE_DIR}/blfx/config.hpp
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/blfx)

  set(BLFX_INSTALL_CMAKEDIR ${CMAKE_INSTALL_LIBDIR}/cmake/blfx)
  install(EXPORT blfxTargets NAMESPACE blfx:: DESTINATION ${BLFX_INSTALL_CMAKEDIR})

  if(BLFX_ZLIB_TARGET STREQUAL "ZLIB::ZLIB" AND NOT BLFX_BUILD_SHARED)
    # A static blfx carries the system zlib in its link interface
    # ($<LINK_ONLY:ZLIB::ZLIB>), so the consumer must find it too. A shared
    # blfx links zlib privately and exports no zlib target; the vendored
    # libraries travel as blfx::blfx_zlib and blfx::blfx_zlibng.
    set(BLFX_CONFIG_FIND_DEPENDENCIES "find_dependency(ZLIB 1.2.12)")
  else()
    set(BLFX_CONFIG_FIND_DEPENDENCIES "")
  endif()
  configure_package_config_file(cmake/blfxConfig.cmake.in
    ${PROJECT_BINARY_DIR}/blfxConfig.cmake
    INSTALL_DESTINATION ${BLFX_INSTALL_CMAKEDIR})
  write_basic_package_version_file(${PROJECT_BINARY_DIR}/blfxConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMinorVersion)
  install(FILES
    ${PROJECT_BINARY_DIR}/blfxConfig.cmake
    ${PROJECT_BINARY_DIR}/blfxConfigVersion.cmake
    DESTINATION ${BLFX_INSTALL_CMAKEDIR})

  # Licence texts: blfx's own, and that of the vendored zlib or zlib-ng
  # whenever one is built in. That is every vendored install: a static blfx
  # ships the vendored library beside it, and a shared blfx links it
  # privately, so its code is inside the installed library.
  set(BLFX_INSTALL_LICENSEDIR ${CMAKE_INSTALL_DATAROOTDIR}/licenses/blfx)
  install(FILES LICENSE DESTINATION ${BLFX_INSTALL_LICENSEDIR})
  if(BLFX_ZLIB_TARGET STREQUAL "blfx_zlib")
    install(FILES vendors/zlib/LICENSE DESTINATION ${BLFX_INSTALL_LICENSEDIR}
      RENAME zlib-LICENSE)
  elseif(BLFX_ZLIB_TARGET STREQUAL "zlib-ng")
    install(FILES vendors/zlib-ng/LICENSE.md DESTINATION ${BLFX_INSTALL_LICENSEDIR}
      RENAME zlib-ng-LICENSE)
  endif()
endif()  # BLFX_INSTALL

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(BLFX_BUILD_TESTS)
  include(CTest)
endif()
# The zlib the tests call themselves (to make and check zlib streams): the
# library's own zlib, or in a zlib-ng build the vendored zlib (vendors/zlib,
# Z_PREFIX), so test streams always come from a pinned zlib. It is built only
# when the tests are; the library never links it.
if(BLFX_ZLIB_TARGET STREQUAL "zlib-ng")
  if(BLFX_BUILD_TESTS AND BUILD_TESTING)
    include(${PROJECT_SOURCE_DIR}/cmake/zlib_vendored.cmake)
    set(BLFX_TEST_ZLIB_TARGET blfx_zlib)
  endif()
else()
  set(BLFX_TEST_ZLIB_TARGET ${BLFX_ZLIB_TARGET})
endif()
if(BLFX_BUILD_TESTS AND BUILD_TESTING)
  add_subdirectory(tests)
endif()
if(BLFX_BUILD_FUZZERS)
  add_subdirectory(tests/fuzz)
endif()
# The differential test against a licensed library (local only, refused in CI
# above): never installed or exported, and built only on request.
if(BLFX_ORACLE_TESTS)
  if(NOT BLFX_BUILD_TESTS OR NOT BUILD_TESTING)
    message(FATAL_ERROR "blfx: the differential test needs BLFX_BUILD_TESTS=ON and BUILD_TESTING=ON.")
  endif()
  add_subdirectory(tests/oracle)
endif()
# The structure check over real logs (local only, refused in CI above): never
# installed or exported, and built only on request.
if(BLFX_REALFILE_TESTS)
  if(NOT BLFX_BUILD_TESTS OR NOT BUILD_TESTING)
    message(FATAL_ERROR "blfx: the structure check over real logs needs BLFX_BUILD_TESTS=ON and BUILD_TESTING=ON.")
  endif()
  add_subdirectory(tests/realfiles)
endif()
