find_package(GTest CONFIG REQUIRED)
include(GoogleTest)

# blfx_add_test_executable(<name> [TEST_PREFIX <prefix>] [LABELS <label list>]
# <sources...>): a GoogleTest executable with the project's warnings and
# sanitizers, its tests discovered into CTest (their names prefixed with
# <prefix> when given, each carrying the given CTest labels; several labels
# as one ;-separated argument).
function(blfx_add_test_executable name)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "TEST_PREFIX;LABELS" "")
  add_executable(${name} ${arg_UNPARSED_ARGUMENTS})
  target_link_libraries(${name} PRIVATE blfx::blfx GTest::gtest GTest::gtest_main)
  blfx_set_warnings(${name})
  blfx_enable_sanitizers(${name})
  set(_discover DISCOVERY_TIMEOUT 60)
  if(arg_TEST_PREFIX)
    list(APPEND _discover TEST_PREFIX "${arg_TEST_PREFIX}")
  endif()
  if(arg_LABELS)
    list(APPEND _discover PROPERTIES LABELS "${arg_LABELS}")
  endif()
  # A fresh executable's first start can be slow (on-access scanning).
  gtest_discover_tests(${name} ${_discover})
endfunction()

# blfx_add_skipped_test(<name> <reason>): registers <name> as a test CTest
# reports as skipped, so a test that cannot run here shows up in the results
# instead of vanishing.
function(blfx_add_skipped_test name reason)
  message(STATUS "${name} skipped: ${reason}")
  add_test(NAME ${name} COMMAND ${CMAKE_COMMAND} -E echo "blfx-skip: ${reason}")
  set_tests_properties(${name} PROPERTIES SKIP_REGULAR_EXPRESSION "blfx-skip:")
endfunction()

# The test-side BLF hand assembler. It calls zlib itself (compress2), so it
# links the tests' zlib (BLFX_TEST_ZLIB_TARGET, the root CMakeLists.txt): the
# same zlib blfx does (with the vendored one, its Z_PREFIX names), or in a
# zlib-ng build the vendored zlib.
add_library(blfx_test_support STATIC support/blf_builder.cpp)
target_include_directories(blfx_test_support PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/support)
target_link_libraries(blfx_test_support PUBLIC ${BLFX_TEST_ZLIB_TARGET})
target_compile_features(blfx_test_support PUBLIC cxx_std_${BLFX_CXX_STANDARD})
blfx_set_warnings(blfx_test_support)
blfx_enable_sanitizers(blfx_test_support)

blfx_add_test_executable(blfx_unit_tests
  unit/skeleton_test.cpp
  unit/bytes_test.cpp
  unit/result_test.cpp
  unit/encode_refusal_test.cpp
  unit/io_test.cpp
  unit/object_type_test.cpp
  unit/objects_can_test.cpp
  unit/objects_can_xl_test.cpp
  unit/objects_canfd64_test.cpp
  unit/objects_ethernet_test.cpp
  unit/objects_flexray_test.cpp
  unit/objects_general_test.cpp
  unit/objects_general_var_test.cpp
  unit/objects_lin_test.cpp
  unit/objects_lin_versioned_test.cpp
  unit/objects_most_test.cpp
  unit/objects_most_var_test.cpp
  unit/objects_test_structure_test.cpp
  unit/objects_tpdiag_test.cpp
  unit/wide_text_test.cpp
  unit/reader_test.cpp
  unit/seek_test.cpp
  unit/tail_test.cpp
  unit/timestamp_test.cpp
  unit/typed_write_hostile_test.cpp
  unit/sink_reentry_test.cpp
  unit/sink_alias_test.cpp
  unit/encode_with_test.cpp
  unit/writer_test.cpp
  unit/writer_tail_test.cpp
  unit/writer_attributes_test.cpp
  unit/metadata_test.cpp
  unit/throwing_io_test.cpp
  unit/concurrent_call_test.cpp)
target_link_libraries(blfx_unit_tests PRIVATE blfx_test_support)
# The empty zlib container's size is pinned for zlib only (zlib-ng may make
# another stream of no bytes).
if(BLFX_ZLIB_TARGET STREQUAL "zlib-ng")
  set_property(SOURCE unit/writer_tail_test.cpp APPEND PROPERTY COMPILE_DEFINITIONS BLFX_EXPECT_ZLIB_NG=1)
else()
  set_property(SOURCE unit/writer_tail_test.cpp APPEND PROPERTY COMPILE_DEFINITIONS BLFX_EXPECT_ZLIB_NG=0)
endif()
target_compile_definitions(blfx_unit_tests PRIVATE
  BLFX_TEST_PROJECT_VERSION="${PROJECT_VERSION}"
  BLFX_TEST_PROJECT_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
  BLFX_TEST_PROJECT_VERSION_MINOR=${PROJECT_VERSION_MINOR}
  BLFX_TEST_PROJECT_VERSION_PATCH=${PROJECT_VERSION_PATCH})
# The general, Ethernet, LIN, fixed-size MOST and variable-length MOST
# object tests instantiate the shared checks for fifteen, seven, nineteen,
# fifteen and eleven types, each with a blfx::visit()
# over every typed struct, and the encode_with test its checks for every
# typed struct: more sections than a default MSVC object file holds.
if(MSVC)
  set_source_files_properties(unit/objects_general_test.cpp unit/objects_ethernet_test.cpp unit/objects_lin_test.cpp
    unit/objects_most_test.cpp unit/objects_most_var_test.cpp unit/encode_with_test.cpp PROPERTIES COMPILE_OPTIONS
    /bigobj)
endif()

# The encode_with tests see where the writer placed an object in a static
# blfx only.
if(BLFX_BUILD_SHARED)
  set_property(SOURCE unit/encode_with_test.cpp APPEND PROPERTY COMPILE_DEFINITIONS BLFX_TEST_INTERNAL=0)
else()
  set_property(SOURCE unit/encode_with_test.cpp APPEND PROPERTY COMPILE_DEFINITIONS BLFX_TEST_INTERNAL=1)
endif()

if("undefined" IN_LIST BLFX_SANITIZE)
  target_sources(blfx_unit_tests PRIVATE unit/sanitizer_selftest.cpp)
endif()

# The inputs of the differential test (tests/oracle/), checked through the C
# interface in every build, where that test itself is off by default.
if(BLFX_WITH_C_ABI)
  target_sources(blfx_unit_tests PRIVATE unit/oracle_inputs_test.cpp support/oracle_inputs.cpp)
  if(WIN32)
    set_source_files_properties(unit/oracle_inputs_test.cpp support/oracle_inputs.cpp
      PROPERTIES COMPILE_DEFINITIONS "NOMINMAX;WIN32_LEAN_AND_MEAN")
  endif()
  if(MSVC)
    set_property(SOURCE support/oracle_inputs.cpp APPEND PROPERTY COMPILE_OPTIONS /bigobj)
  endif()
endif()

# Tests of blfx's internal functions include headers from src/. A shared blfx
# hides its internal symbols, so they are built against a static blfx only.
if(NOT BLFX_BUILD_SHARED)
  target_sources(blfx_unit_tests PRIVATE unit/checked_test.cpp unit/append_bytes_test.cpp
    unit/file_header_test.cpp unit/last_object_time_test.cpp unit/container_test.cpp
    unit/object_stream_test.cpp unit/writer_internal_test.cpp unit/type_table_test.cpp
    unit/codec_framework_test.cpp unit/can_layout_rows_test.cpp
    unit/general_layout_rows_test.cpp unit/ethernet_layout_rows_test.cpp unit/flexray_layout_rows_test.cpp
    unit/lin_layout_rows_test.cpp unit/most_layout_rows_test.cpp unit/tpdiag_layout_rows_test.cpp
    unit/wide_internal_test.cpp unit/seek_internal_test.cpp unit/writer_tail_internal_test.cpp unit/short_decode_test.cpp
    unit/reader_peek_test.cpp unit/tail_deferred_test.cpp
    unit/zlib_cross_test.cpp unit/metadata_write_test.cpp unit/attribute_order_test.cpp)
  # Which compression library the build asked for, checked against the one
  # the codec reports it was compiled and linked against.
  if(BLFX_ZLIB_TARGET STREQUAL "zlib-ng")
    set_property(SOURCE unit/zlib_cross_test.cpp APPEND PROPERTY COMPILE_DEFINITIONS BLFX_EXPECT_ZLIB_NG=1)
  else()
    set_property(SOURCE unit/zlib_cross_test.cpp APPEND PROPERTY COMPILE_DEFINITIONS BLFX_EXPECT_ZLIB_NG=0)
  endif()
  if(WIN32)
    target_sources(blfx_unit_tests PRIVATE unit/file_kind_win32_test.cpp unit/file_reserve_win32_test.cpp)
  endif()
  target_include_directories(blfx_unit_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
endif()

blfx_add_test_executable(blfx_hostile_tests hostile/io_hostile_test.cpp hostile/writer_hostile_test.cpp
  hostile/objects_general_var_hostile_test.cpp hostile/wide_hostile_test.cpp
  hostile/canfd64_hostile_test.cpp hostile/can_xl_hostile_test.cpp hostile/ethernet_hostile_test.cpp hostile/most_var_hostile_test.cpp
  hostile/tail_hostile_test.cpp hostile/seek_hostile_test.cpp)
target_link_libraries(blfx_hostile_tests PRIVATE blfx_test_support)
if(BLFX_WITH_C_ABI)
  target_sources(blfx_hostile_tests PRIVATE hostile/cabi_read_hostile_test.cpp
    hostile/cabi_read_pointer_hostile_test.cpp)
  if(WIN32)
    set_source_files_properties(hostile/cabi_read_hostile_test.cpp hostile/cabi_read_pointer_hostile_test.cpp
      PROPERTIES COMPILE_DEFINITIONS "NOMINMAX;WIN32_LEAN_AND_MEAN")
  endif()
endif()
if(NOT BLFX_BUILD_SHARED)
  target_sources(blfx_hostile_tests PRIVATE hostile/file_header_hostile_test.cpp
    hostile/container_hostile_test.cpp hostile/object_hostile_test.cpp
    hostile/codec_framework_hostile_test.cpp hostile/tail_region_hostile_test.cpp
    hostile/metadata_hostile_test.cpp hostile/metadata_meter_test.cpp)
  target_include_directories(blfx_hostile_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
endif()

# writer::set_sync_on_close and the registry of create_file_sink() sinks;
# their CTest names start with "sync_on_close.". The tests of blfx's internal
# seams (the count of operating-system syncs, the registry) need a static
# blfx.
blfx_add_test_executable(blfx_sync_on_close_tests TEST_PREFIX "sync_on_close."
  unit/writer_sync_on_close_test.cpp)
target_link_libraries(blfx_sync_on_close_tests PRIVATE blfx_test_support)

# A sanitizer build checks views (BLFX_DEBUG_VIEWS) by giving each typed
# write a buffer of its own, so nothing there runs the way every other build
# takes: an object built straight in the writer's container
# (src/api/writer_output.hpp). The writer and encode tests therefore run a
# second time in the AddressSanitizer builds, against blfx's C++ sources
# compiled without BLFX_DEBUG_VIEWS; their CTest names start with "in_place.".
if("address" IN_LIST BLFX_SANITIZE AND BLFX_DEBUG_VIEWS AND NOT BLFX_BUILD_SHARED AND NOT BLFX_BUILD_FUZZERS)
  function(blfx_add_in_place_tests)
    set(_include ${CMAKE_CURRENT_BINARY_DIR}/in_place_include)
    set(BLFX_DEBUG_VIEWS OFF)  # in this function only
    configure_file(${PROJECT_SOURCE_DIR}/cmake/config.hpp.in ${_include}/blfx/config.hpp @ONLY)
    get_target_property(_sources blfx SOURCES)
    list(FILTER _sources EXCLUDE REGEX "src/cabi/")
    list(TRANSFORM _sources PREPEND ${PROJECT_SOURCE_DIR}/ REGEX "^src/")
    add_library(blfx_in_place STATIC ${_sources})
    # Its config.hpp is found before the build's own.
    target_include_directories(blfx_in_place BEFORE PUBLIC ${_include} ${PROJECT_SOURCE_DIR}/include
      ${BLFX_GENERATED_INCLUDE_DIR})
    target_compile_features(blfx_in_place PUBLIC cxx_std_${BLFX_CXX_STANDARD})
    target_compile_definitions(blfx_in_place PUBLIC BLFX_STATIC_DEFINE)
    target_link_libraries(blfx_in_place PRIVATE ${BLFX_ZLIB_TARGET})
    if(BLFX_ZLIB_TARGET STREQUAL "zlib-ng")
      target_compile_definitions(blfx_in_place PRIVATE BLFX_ZLIB_NG=1)
    endif()
    blfx_set_warnings(blfx_in_place)
    blfx_enable_sanitizers(blfx_in_place)

    # Not blfx_add_test_executable(): that links the build's own blfx.
    add_executable(blfx_in_place_tests unit/encode_with_test.cpp unit/typed_write_hostile_test.cpp
      unit/writer_test.cpp)
    target_link_libraries(blfx_in_place_tests PRIVATE blfx_in_place blfx_test_support GTest::gtest GTest::gtest_main)
    target_include_directories(blfx_in_place_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
    blfx_set_warnings(blfx_in_place_tests)
    blfx_enable_sanitizers(blfx_in_place_tests)
    gtest_discover_tests(blfx_in_place_tests DISCOVERY_TIMEOUT 60 TEST_PREFIX "in_place.")
  endfunction()
  blfx_add_in_place_tests()
endif()

# A caller's sink compiled without RTTI (no_rtti_sink.cpp, -fno-rtti or
# /GR-), which the writer must take without looking at its type: its own
# executable, so only that file is built without RTTI. UndefinedBehavior-
# Sanitizer's vptr check reads type information from the object it checks
# and reports every call an instrumented blfx makes on such a sink. With
# every check fatal (-fno-sanitize-recover=all) no suppression of the
# runtime stopped that report (tried with GCC 13 and Clang 18: by type name,
# by source file, and vptr_check:* alone), so with that sanitizer it is not
# built; the AddressSanitizer-only builds (win-msvc-asan) and every
# unsanitized build run it.
if(NOT "undefined" IN_LIST BLFX_SANITIZE)
  add_executable(blfx_sync_on_close_no_rtti_tests unit/writer_no_rtti_sink_test.cpp unit/no_rtti_sink.cpp)
  target_link_libraries(blfx_sync_on_close_no_rtti_tests PRIVATE blfx::blfx blfx_test_support GTest::gtest
    GTest::gtest_main)
  blfx_set_warnings(blfx_sync_on_close_no_rtti_tests)
  blfx_enable_sanitizers(blfx_sync_on_close_no_rtti_tests)
  if(MSVC)
    set_property(SOURCE unit/no_rtti_sink.cpp APPEND PROPERTY COMPILE_OPTIONS /GR-)
  else()
    set_property(SOURCE unit/no_rtti_sink.cpp APPEND PROPERTY COMPILE_OPTIONS -fno-rtti)
  endif()
  gtest_discover_tests(blfx_sync_on_close_no_rtti_tests DISCOVERY_TIMEOUT 60 TEST_PREFIX "sync_on_close.")
else()
  blfx_add_skipped_test(sync_on_close.no_rtti
    "UndefinedBehaviorSanitizer's vptr check reports any object without RTTI")
endif()

if(NOT BLFX_BUILD_SHARED)
  target_compile_definitions(blfx_sync_on_close_tests PRIVATE BLFX_TEST_INTERNAL=1)
  target_include_directories(blfx_sync_on_close_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
else()
  target_compile_definitions(blfx_sync_on_close_tests PRIVATE BLFX_TEST_INTERNAL=0)
endif()

# Static destruction: a writer and a create_file_sink() sink with static
# storage duration, made in main() after the file-sink registry's first use,
# are destroyed at exit after anything static made in main(); the registry
# must still be there (it is never destroyed). The program's exit status is
# the test.
add_executable(blfx_static_teardown_test unit/static_teardown_main.cpp)
target_link_libraries(blfx_static_teardown_test PRIVATE blfx::blfx)
blfx_set_warnings(blfx_static_teardown_test)
blfx_enable_sanitizers(blfx_static_teardown_test)
add_test(NAME sync_on_close.static_teardown COMMAND blfx_static_teardown_test)

# Round trips through the reader and the writer (public API).
blfx_add_test_executable(blfx_roundtrip_tests roundtrip/writer_roundtrip_test.cpp)
target_link_libraries(blfx_roundtrip_tests PRIVATE blfx_test_support)

# blfx's hostile inputs as labelled files (support/hostile_corpus.hpp; public
# API and the hand assembler, so a shared blfx builds them too). The program
# blfx_hostile_corpus writes them with their manifest into a directory given
# on its command line, for comparing readers on the same files; it is built
# with the tests only and never installed. Its CTest run writes them into the
# build directory, judged by its exit status. The unit test writes them the
# same way and checks every row against blfx's C interface (when built) and
# its C++ reader in both modes.
add_executable(blfx_hostile_corpus support/blfx_hostile_corpus.cpp support/hostile_corpus.cpp)
target_link_libraries(blfx_hostile_corpus PRIVATE blfx::blfx blfx_test_support)
blfx_set_warnings(blfx_hostile_corpus)
blfx_enable_sanitizers(blfx_hostile_corpus)
add_test(NAME hostile_corpus.write
  COMMAND blfx_hostile_corpus ${CMAKE_CURRENT_BINARY_DIR}/hostile_corpus)
blfx_add_test_executable(blfx_hostile_corpus_tests TEST_PREFIX "hostile_corpus."
  unit/hostile_corpus_test.cpp support/hostile_corpus.cpp)
target_link_libraries(blfx_hostile_corpus_tests PRIVATE blfx_test_support)
if(BLFX_WITH_C_ABI)
  target_compile_definitions(blfx_hostile_corpus_tests PRIVATE BLFX_TEST_WITH_C_ABI=1)
  if(WIN32)
    target_compile_definitions(blfx_hostile_corpus_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  endif()
else()
  target_compile_definitions(blfx_hostile_corpus_tests PRIVATE BLFX_TEST_WITH_C_ABI=0)
endif()

# The binlog-compatible C interface: its header's constants, macros and
# header layouts against hand-written values, and its handle, file and
# statistics calls, object writes, peeks, skips, reads, frees, seeks and comment-attribute reads
# (public header only, so a shared blfx runs them too, apart from the internal tests below). On
# Windows the tests set NOMINMAX and WIN32_LEAN_AND_MEAN for themselves, as blfx's own sources
# do. The shared cases of the sized read and the free (cabi/secure_read_cases.inc) are compiled
# here without the counting allocator and into blfx_alloc_tests with it.
if(BLFX_WITH_C_ABI)
  blfx_add_test_executable(blfx_cabi_tests cabi/constants_test.cpp cabi/macro_results_test.cpp
    cabi/header_layout_test.cpp cabi/handles_test.cpp cabi/file_calls_test.cpp cabi/statistics_test.cpp
    cabi/write_test.cpp cabi/read_test.cpp cabi/read_pointer_test.cpp cabi/peek_timestamp_test.cpp
    cabi/free_test.cpp cabi/seek_test.cpp cabi/attributes_test.cpp cabi/ex2_test.cpp cabi/ext_test.cpp
    cabi/metadata_test.cpp)
  target_link_libraries(blfx_cabi_tests PRIVATE blfx_test_support)
  target_compile_definitions(blfx_cabi_tests PRIVATE BLFX_TEST_COUNTING_NEW=0)
  if(WIN32)
    target_compile_definitions(blfx_cabi_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  endif()
  # The handle registry's own tests and those that reach a C handle's writer
  # or read state include headers from src/: a static blfx only.
  if(NOT BLFX_BUILD_SHARED)
    target_sources(blfx_cabi_tests PRIVATE cabi/handle_lock_test.cpp cabi/handles_internal_test.cpp cabi/write_internal_test.cpp
      cabi/read_internal_test.cpp cabi/read_blocks_test.cpp cabi/x86_arith_test.cpp)
    target_include_directories(blfx_cabi_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
    # ext_test.cpp's sync counts read blfx's internal count of syncs.
    set_property(SOURCE cabi/ext_test.cpp APPEND PROPERTY COMPILE_DEFINITIONS BLFX_TEST_INTERNAL=1)
  else()
    set_property(SOURCE cabi/ext_test.cpp APPEND PROPERTY COMPILE_DEFINITIONS BLFX_TEST_INTERNAL=0)
  endif()

  # blfx/blfx_ext.h (blfx's own C functions) as the only include of a C file:
  # compiled, never linked or run, as source_compat.c (C99 with -pedantic
  # on GCC and Clang). A build that fails here is the test failing.
  add_library(blfx_ext_compile OBJECT cabi/ext_compile_test.c)
  target_link_libraries(blfx_ext_compile PRIVATE blfx::blfx)
  if(NOT MSVC)
    set_target_properties(blfx_ext_compile PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  endif()
  blfx_set_warnings(blfx_ext_compile)

  # Source compatibility: a C and a C++ file written as a binlog user writes
  # them, compiled (never linked or run) with no NOMINMAX or
  # WIN32_LEAN_AND_MEAN, the C file as C99 with -pedantic on GCC and Clang
  # and as the compiler's default C on MSVC and clang-cl. A build that fails
  # here is the test failing.
  # source_compat.cpp also checks that the function list the 32-bit Windows
  # DLL's exports are made from (cmake/cabi_exports.cmake) names each
  # function the header declares exactly once, and nothing else. The
  # header's set is read here from the header itself (each line
  # "BLFX_C_API <type> BLFX_CALL <Name>("), independently of that list.
  add_library(blfx_source_compat OBJECT cabi/source_compat.c cabi/source_compat.cpp)
  target_link_libraries(blfx_source_compat PRIVATE blfx::blfx)
  blfx_write_cabi_function_list(${CMAKE_CURRENT_BINARY_DIR}/generated/blfx_cabi_functions.inc)
  set(blfx_cabi_header ${PROJECT_SOURCE_DIR}/include/blfx/binlog_compat.h)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${blfx_cabi_header})
  file(STRINGS ${blfx_cabi_header} blfx_cabi_declarations REGEX "^BLFX_C_API .* BLFX_CALL [A-Za-z0-9_]+\\(")
  # Fail closed: every line starting with BLFX_C_API must be a declaration
  # read above, so a wrapped or differently written one cannot slip past.
  file(STRINGS ${blfx_cabi_header} blfx_cabi_api_lines REGEX "^BLFX_C_API[ \t]")
  list(LENGTH blfx_cabi_api_lines blfx_cabi_api_count)
  list(LENGTH blfx_cabi_declarations blfx_cabi_declared_count)
  if(NOT blfx_cabi_api_count EQUAL blfx_cabi_declared_count)
    message(FATAL_ERROR "blfx: ${blfx_cabi_api_count} lines of binlog_compat.h start with "
      "BLFX_C_API but ${blfx_cabi_declared_count} read as declarations; write each as "
      "\"BLFX_C_API <type> BLFX_CALL <Name>(\" on one line.")
  endif()
  set(blfx_cabi_declared "")
  foreach(line IN LISTS blfx_cabi_declarations)
    string(REGEX REPLACE "^BLFX_C_API .* BLFX_CALL ([A-Za-z0-9_]+)\\(.*$" "\\1" name "${line}")
    string(APPEND blfx_cabi_declared "BLFX_CABI_DECLARED(${name})\n")
  endforeach()
  file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/blfx_cabi_declared.inc
       CONTENT "${blfx_cabi_declared}" @ONLY)
  target_include_directories(blfx_source_compat PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
  if(NOT MSVC)
    set_target_properties(blfx_source_compat PROPERTIES
      C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  endif()
  blfx_set_warnings(blfx_source_compat)

  # The Ex2 callback interfaces as a binlog user overrides them, and the
  # interfaces' and the Ex2 functions' types: compiled only (never linked or
  # run), with no NOMINMAX or WIN32_LEAN_AND_MEAN. A build that fails here is
  # the test failing.
  add_library(blfx_cabi_callback_compile OBJECT cabi/callback_compile_test.cpp)
  target_link_libraries(blfx_cabi_callback_compile PRIVATE blfx::blfx)
  blfx_set_warnings(blfx_cabi_callback_compile)

  # The seek's progress callback as a binlog user passes it (a function with
  # no convention keyword): compiled only, never linked or run. On 32-bit
  # Windows it fails to build if the callback parameter is __stdcall.
  add_library(blfx_cabi_seek_callback_compile OBJECT cabi/seek_callback_compile_test.cpp)
  target_link_libraries(blfx_cabi_seek_callback_compile PRIVATE blfx::blfx)
  blfx_set_warnings(blfx_cabi_seek_callback_compile)

  # A program that may define BL_WCHAR before it includes the header: a small
  # project (cabi/wchar_probe) configured and built with this build's
  # generator and compilers, one C or C++ source each, beside a control
  # source with the same definitions and flags but without blfx's header.
  # The driver alone decides and prints a token only it prints; the pass
  # regex names that token (no WILL_FAIL, which would invert it):
  # PROBE_COMPILED for a probe that must compile, WIDTH_CHECK_REFUSED for one
  # the header's width check must refuse. A probe refused for any other
  # reason (a BL_WCHAR that is no type, an error elsewhere) prints neither
  # and fails its test (cabi/run_wchar_probe.cmake says how it is judged).
  # On Linux the test structure's text is the 4-byte wchar_t: a BL_WCHAR of
  # another width, or a 2-byte wchar_t (-fshort-wchar), is refused. On
  # Windows a 2-byte BL_WCHAR is the text type (char16_t text assigned to
  # the members compiles), any other width is refused. Fields: name,
  # language, BL_WCHAR ('-': not defined), extra flags (comma-separated),
  # <uchar.h> first, char16_t assignment, expected token. The two-flag rows
  # are refused only through their second flag, so each flag must reach the
  # compiler as its own option.
  if(WIN32)
    set(_blfx_wchar_probes
      "c_char16_compiles|C|char16_t||ON|OFF|PROBE_COMPILED"
      "cxx_char16_assign_compiles|CXX|char16_t||OFF|ON|PROBE_COMPILED"
      "c_4byte_refused|C|uint32_t||OFF|OFF|WIDTH_CHECK_REFUSED"
      "cxx_4byte_refused|CXX|uint32_t||OFF|OFF|WIDTH_CHECK_REFUSED"
      "c_two_flags_refused|C|-|/DBLFX_PROBE_UNUSED=1,/DBL_WCHAR=uint32_t|OFF|OFF|WIDTH_CHECK_REFUSED")
  else()
    set(_blfx_wchar_probes
      "c_default_compiles|C|-||OFF|OFF|PROBE_COMPILED"
      "c_wchar_compiles|C|wchar_t||OFF|OFF|PROBE_COMPILED"
      "cxx_wchar_compiles|CXX|wchar_t||OFF|OFF|PROBE_COMPILED"
      "c_2byte_refused|C|uint16_t||OFF|OFF|WIDTH_CHECK_REFUSED"
      "cxx_char16_refused|CXX|char16_t||OFF|OFF|WIDTH_CHECK_REFUSED"
      "c_short_wchar_refused|C|-|-fshort-wchar|OFF|OFF|WIDTH_CHECK_REFUSED"
      "c_short_wchar_uint16_refused|C|uint16_t|-fshort-wchar|OFF|OFF|WIDTH_CHECK_REFUSED"
      "c_two_flags_refused|C|-|-Wall,-DBL_WCHAR=uint16_t|OFF|OFF|WIDTH_CHECK_REFUSED")
  endif()
  foreach(_probe IN LISTS _blfx_wchar_probes)
    string(REPLACE "|" ";" _probe "${_probe}")
    list(GET _probe 0 _name)
    list(GET _probe 1 _language)
    list(GET _probe 2 _wchar)
    list(GET _probe 3 _flags)
    list(GET _probe 4 _uchar)
    list(GET _probe 5 _assign)
    list(GET _probe 6 _regex)
    add_test(NAME wchar_probe.${_name}
      COMMAND ${CMAKE_COMMAND}
              "-DPROBE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/cabi/wchar_probe"
              "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/wchar_probe/${_name}"
              "-DGENERATOR=${CMAKE_GENERATOR}"
              "-DC_COMPILER=${CMAKE_C_COMPILER}"
              "-DCXX_COMPILER=${CMAKE_CXX_COMPILER}"
              "-DBUILD_TYPE=${CMAKE_BUILD_TYPE}"
              "-DCONFIG=$<CONFIG>"
              "-DSOURCE_INCLUDE_DIR=${PROJECT_SOURCE_DIR}/include"
              "-DBINARY_INCLUDE_DIR=${BLFX_GENERATED_INCLUDE_DIR}"
              "-DLANGUAGE=${_language}" "-DWCHAR=${_wchar}" "-DFLAGS=${_flags}"
              "-DUCHAR=${_uchar}" "-DASSIGN_CHAR16=${_assign}"
              -P ${CMAKE_CURRENT_SOURCE_DIR}/cabi/run_wchar_probe.cmake)
    set_tests_properties(wchar_probe.${_name} PROPERTIES
      LABELS heavy PASS_REGULAR_EXPRESSION "${_regex}")
  endforeach()

  # The names a shared blfx exports the C functions under: each by its plain
  # name only (on 32-bit Windows through the module-definition file, never as
  # _Name@N), and on Linux no other C name. It loads the library this build
  # made; on Linux it also lists its names with nm.
  if(BLFX_BUILD_SHARED)
    blfx_add_test_executable(blfx_cabi_export_tests cabi/export_names_test.cpp)
    blfx_write_ext_function_list(${CMAKE_CURRENT_BINARY_DIR}/generated/blfx_ext_functions.inc)
    target_compile_definitions(blfx_cabi_export_tests PRIVATE
      "BLFX_TEST_LIBRARY_PATH=\"$<TARGET_FILE:blfx>\"")
    if(WIN32)
      target_compile_definitions(blfx_cabi_export_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    else()
      target_compile_definitions(blfx_cabi_export_tests PRIVATE "BLFX_TEST_NM=\"${CMAKE_NM}\"")
      target_link_libraries(blfx_cabi_export_tests PRIVATE ${CMAKE_DL_LIBS})
    endif()
    target_include_directories(blfx_cabi_export_tests PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
  else()
    blfx_add_skipped_test(blfx_cabi_export_tests "the export names are checked on a shared build only")
  endif()

  # A C program that links to blfx and calls it, in every build.
  add_executable(blfx_cabi_link_c cabi/link_c.c)
  target_link_libraries(blfx_cabi_link_c PRIVATE blfx::blfx)
  if(NOT MSVC)
    set_target_properties(blfx_cabi_link_c PROPERTIES
      C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  endif()
  blfx_set_warnings(blfx_cabi_link_c)
  blfx_enable_sanitizers(blfx_cabi_link_c)
  add_test(NAME blfx_cabi_link_c COMMAND blfx_cabi_link_c ${CMAKE_CURRENT_BINARY_DIR}/link_c.blf)

  # The extension-block macros' C expansions, run: their results read the
  # object, so source_compat.c cannot check them at compile time. C99 like
  # source_compat.c, with -Wcast-qual on GCC and Clang, since the macros take
  # a const object too. It calls no blfx function.
  add_executable(blfx_cabi_c_macros cabi/macro_results_c.c)
  target_link_libraries(blfx_cabi_c_macros PRIVATE blfx::blfx)
  if(NOT MSVC)
    set_target_properties(blfx_cabi_c_macros PROPERTIES
      C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_compile_options(blfx_cabi_c_macros PRIVATE -Wcast-qual)
  endif()
  blfx_set_warnings(blfx_cabi_c_macros)
  blfx_enable_sanitizers(blfx_cabi_c_macros)
  add_test(NAME blfx_cabi_c_macros COMMAND blfx_cabi_c_macros)

  # The object structures' sizes, alignments and member offsets against the
  # hand-written tables in cabi/layout_expected_*.h, in C++ (CabiLayout.*,
  # each member's exact type and each structure's member count too) and in C (blfx_cabi_layout_c: C99 with -pedantic on GCC
  # and Clang, the default C on MSVC and clang-cl; exits non-zero on the
  # first mismatch). Both spell every member of every structure, so they are
  # also the structures' part of the source-compatibility test: compiled, as
  # a binlog user would, with no NOMINMAX or WIN32_LEAN_AND_MEAN. They call
  # no blfx function.
  blfx_add_test_executable(blfx_cabi_layout_tests cabi/layout_test.cpp)
  add_executable(blfx_cabi_layout_c cabi/layout_test.c)
  target_link_libraries(blfx_cabi_layout_c PRIVATE blfx::blfx)
  if(NOT MSVC)
    set_target_properties(blfx_cabi_layout_c PROPERTIES
      C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  endif()
  blfx_set_warnings(blfx_cabi_layout_c)
  blfx_enable_sanitizers(blfx_cabi_layout_c)
  add_test(NAME blfx_cabi_layout_c COMMAND blfx_cabi_layout_c)
else()
  blfx_add_skipped_test(blfx_cabi_tests "BLFX_WITH_C_ABI is OFF")
  blfx_add_skipped_test(blfx_cabi_link_c "BLFX_WITH_C_ABI is OFF")
  blfx_add_skipped_test(blfx_cabi_c_macros "BLFX_WITH_C_ABI is OFF")
  blfx_add_skipped_test(blfx_cabi_layout_tests "BLFX_WITH_C_ABI is OFF")
  blfx_add_skipped_test(blfx_cabi_layout_c "BLFX_WITH_C_ABI is OFF")
  blfx_add_skipped_test(blfx_cabi_export_tests "BLFX_WITH_C_ABI is OFF")
endif()

# Replaces the global operator new (support/counting_new) to record and to
# fail chosen allocations. blfx's own allocations reach the replacement only
# when blfx is linked statically, and a sanitizer runtime brings its own
# operator new, so it is built only then. Its CTest names start with
# "alloc.", since tests shared with blfx_cabi_tests have the same gtest
# names in both.
if(NOT BLFX_BUILD_SHARED AND "${BLFX_SANITIZE}" STREQUAL "")
  blfx_add_test_executable(blfx_alloc_tests TEST_PREFIX "alloc." support/counting_new.cpp hostile/io_alloc_test.cpp
    alloc/container_alloc_test.cpp alloc/object_alloc_test.cpp alloc/writer_alloc_test.cpp
    alloc/tail_alloc_test.cpp alloc/seek_alloc_test.cpp alloc/metadata_alloc_test.cpp)
  target_include_directories(blfx_alloc_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
  target_link_libraries(blfx_alloc_tests PRIVATE blfx_test_support)
  if(WIN32)
    target_sources(blfx_alloc_tests PRIVATE alloc/file_reserve_alloc_win32_test.cpp)
  endif()
  if(BLFX_WITH_C_ABI)
    target_sources(blfx_alloc_tests PRIVATE alloc/cabi_alloc_test.cpp alloc/cabi_read_alloc_test.cpp
      alloc/cabi_free_alloc_test.cpp)
    target_compile_definitions(blfx_alloc_tests PRIVATE BLFX_TEST_COUNTING_NEW=1)
    if(WIN32)
      target_compile_definitions(blfx_alloc_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    endif()
  endif()
  # create_file_sink() makes the file-sink registry before opening the file:
  # a fresh process (nothing has made the registry yet), its exit status the
  # test.
  add_executable(blfx_registry_first_use_test alloc/registry_first_use_main.cpp support/counting_new.cpp)
  target_include_directories(blfx_registry_first_use_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support)
  target_link_libraries(blfx_registry_first_use_test PRIVATE blfx::blfx)
  blfx_set_warnings(blfx_registry_first_use_test)
  add_test(NAME sync_on_close.registry_first_use COMMAND blfx_registry_first_use_test)
else()
  blfx_add_skipped_test(blfx_alloc_tests
    "the allocation tests need a static blfx without sanitizers")
  blfx_add_skipped_test(sync_on_close.registry_first_use
    "the registry's first-use test needs a static blfx without sanitizers")
endif()

# View lifetime death tests: a span read after the next call (or kept by a
# typed write's encode_to past its write) must be a use after free
# AddressSanitizer reports, and a stale view's accessor must abort. They
# need both, and gtest death tests (fork) are run on Linux only.
# The death-test executables carry the CTest label `death`: the
# ThreadSanitizer job runs `ctest -LE death` by design, and the other Linux
# legs run them.
if(NOT WIN32 AND "address" IN_LIST BLFX_SANITIZE AND BLFX_DEBUG_VIEWS)
  blfx_add_test_executable(blfx_view_death_tests LABELS death death/view_lifetime_test.cpp
    death/typed_span_lifetime_test.cpp)
  target_link_libraries(blfx_view_death_tests PRIVATE blfx_test_support)
  # The C interface's read, an internal entry: a static blfx only.
  if(NOT BLFX_BUILD_SHARED)
    target_sources(blfx_view_death_tests PRIVATE death/c_read_lifetime_test.cpp)
    target_include_directories(blfx_view_death_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
  endif()
else()
  blfx_add_skipped_test(blfx_view_death_tests
    "the view lifetime tests need AddressSanitizer and BLFX_DEBUG_VIEWS (not on Windows)")
endif()

# Layout-row invariant death tests of the typed-decode framework: they reach
# its internal functions (a static blfx), and gtest death tests (fork) are
# run on Linux only.
if(NOT WIN32 AND NOT BLFX_BUILD_SHARED)
  blfx_add_test_executable(blfx_codec_death_tests LABELS death death/codec_invariant_test.cpp)
  target_include_directories(blfx_codec_death_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
  target_link_libraries(blfx_codec_death_tests PRIVATE blfx_test_support)
else()
  blfx_add_skipped_test(blfx_codec_death_tests
    "the layout-row death tests need a static blfx and run on Linux only")
endif()

# The writer's aborts: a writer destroyed, assigned to or moved from inside
# a typed write's encode_to, and a stale slot committed to a container
# (internal). gtest death tests (fork) are run on Linux only.
if(NOT WIN32 AND NOT BLFX_BUILD_SHARED)
  blfx_add_test_executable(blfx_writer_death_tests LABELS death death/writer_busy_test.cpp)
  target_include_directories(blfx_writer_death_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
  target_link_libraries(blfx_writer_death_tests PRIVATE blfx_test_support)
else()
  blfx_add_skipped_test(blfx_writer_death_tests
    "the writer's death tests need a static blfx and run on Linux only")
endif()

# The concurrent-call detector of BLFX_DEBUG_VIEWS builds: a call that
# changes a reader or writer, or its move or destruction, made while such a
# call runs on another thread aborts, and so does a reader's move or
# destruction from its own source's callback. What it must not stop (calls
# made again on the same thread, calls on several threads one after
# another) is in blfx_unit_tests, which the ThreadSanitizer job runs. gtest
# death tests (fork) are run on Linux only.
if(NOT WIN32 AND BLFX_DEBUG_VIEWS)
  blfx_add_test_executable(blfx_concurrent_call_death_tests LABELS death death/concurrent_call_test.cpp)
  target_link_libraries(blfx_concurrent_call_death_tests PRIVATE blfx_test_support)
else()
  blfx_add_skipped_test(blfx_concurrent_call_death_tests
    "the concurrent-call tests need BLFX_DEBUG_VIEWS and run on Linux only")
endif()

# Defines fsync to inject EINTR; it reaches blfx's call only when blfx is
# linked statically, and a sanitizer runtime may intercept fsync itself.
if(NOT WIN32 AND NOT BLFX_BUILD_SHARED AND "${BLFX_SANITIZE}" STREQUAL "")
  blfx_add_test_executable(blfx_eintr_tests hostile/io_eintr_test.cpp)
elseif(NOT WIN32)
  blfx_add_skipped_test(blfx_eintr_tests
    "the EINTR tests need a static blfx without sanitizers")
endif()

if(WIN32)
  add_subdirectory(compile)

  # Configure-time guard: clang-cl with AddressSanitizer refuses Debug, for a
  # single-config build type and for a multi-config list holding Debug.
  # clang-cl is on PATH only in a developer shell, so Visual Studio's own copy
  # is looked up too; without one the tests are registered as skipped.
  set(_blfx_clang_cl_hints "")
  set(_blfx_vswhere "$ENV{ProgramFiles\(x86\)}/Microsoft Visual Studio/Installer/vswhere.exe")
  if(EXISTS "${_blfx_vswhere}")
    execute_process(COMMAND "${_blfx_vswhere}" -latest -products * -property installationPath
      OUTPUT_VARIABLE _blfx_vs_paths OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE _blfx_vswhere_rc)
    if(_blfx_vswhere_rc EQUAL 0)
      string(REPLACE "\n" ";" _blfx_vs_paths "${_blfx_vs_paths}")
      foreach(_vs IN LISTS _blfx_vs_paths)
        string(STRIP "${_vs}" _vs)
        list(APPEND _blfx_clang_cl_hints "${_vs}/VC/Tools/Llvm/x64/bin")
      endforeach()
    endif()
  endif()
  find_program(BLFX_CLANG_CL clang-cl HINTS ${_blfx_clang_cl_hints})
  foreach(_kind single multi)
    set(_name blfx_configure_refuses_clang_cl_asan_debug)
    if(_kind STREQUAL "multi")
      string(APPEND _name _multi_config)
    endif()
    if(BLFX_CLANG_CL)
      add_test(NAME ${_name}
        COMMAND ${CMAKE_COMMAND}
                "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
                "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/clang_cl_asan_debug_${_kind}"
                "-DCLANG_CL=${BLFX_CLANG_CL}"
                "-DKIND=${_kind}"
                -P ${CMAKE_CURRENT_SOURCE_DIR}/configure_clang_cl_asan_debug.cmake)
      set_tests_properties(${_name} PROPERTIES LABELS heavy)
    else()
      blfx_add_skipped_test(${_name} "clang-cl not found (not on PATH, not in Visual Studio)")
    endif()
  endforeach()
endif()

# Installs blfx to a scratch prefix under the build tree and builds a small
# consumer against it with find_package(blfx CONFIG). Every test here runs
# cmake --install on this build tree (install_manifest.txt), so they share
# one resource lock; without install rules (BLFX_INSTALL OFF) they are
# registered as skipped, each where it would otherwise be registered.
if(NOT BLFX_INSTALL)
  set(_blfx_install_tests blfx_package_consumer blfx_install_licences blfx_examples)
  if(BLFX_CXX_STANDARD STREQUAL "23")
    list(APPEND _blfx_install_tests blfx_package_consumer_cxx20_refused)
  endif()
  if((BLFX_ZLIB_TARGET STREQUAL "blfx_zlib" OR BLFX_ZLIB_TARGET STREQUAL "zlib-ng") AND NOT BLFX_BUILD_SHARED)
    list(APPEND _blfx_install_tests blfx_package_consumer_system_zlib)
    if(NOT WIN32)
      list(APPEND _blfx_install_tests blfx_package_consumer_static_system_zlib)
    endif()
  endif()
  foreach(_name IN LISTS _blfx_install_tests)
    blfx_add_skipped_test(${_name} "BLFX_INSTALL is OFF: no install rules to test")
  endforeach()
else()
  string(REPLACE ";" "," _blfx_sanitize_csv "${BLFX_SANITIZE}")
  set(_blfx_consumer_args
    "-DBLFX_BUILD_DIR=${PROJECT_BINARY_DIR}"
    "-DCONSUMER_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/package"
    "-DGENERATOR=${CMAKE_GENERATOR}"
    "-DC_COMPILER=${CMAKE_C_COMPILER}"
    "-DCXX_COMPILER=${CMAKE_CXX_COMPILER}"
    "-DBUILD_TYPE=${CMAKE_BUILD_TYPE}"
    "-DCONFIG=$<CONFIG>"
    "-DTOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}"
    "-DTRIPLET=${VCPKG_TARGET_TRIPLET}"
    # Where vcpkg installed this build's packages: <vcpkg root>/installed in
    # classic mode, <build>/vcpkg_installed in manifest mode (as CI builds);
    # empty without the vcpkg toolchain.
    "-DINSTALLED_DIR=${VCPKG_INSTALLED_DIR}"
    "-DEXPECTED_VERSION=${PROJECT_VERSION}"
    "-DSANITIZE=${_blfx_sanitize_csv}"
    "-DC_ABI=${BLFX_WITH_C_ABI}"
    "-DCOMPILER_IS_MSVC=${MSVC}")
  add_test(NAME blfx_package_consumer
    COMMAND ${CMAKE_COMMAND} ${_blfx_consumer_args}
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/package_consumer"
            -DMODE=build
            "-DNO_ZLIB=$<NOT:$<STREQUAL:${BLFX_ZLIB_TARGET},ZLIB::ZLIB>>"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/package/run_consumer.cmake)
  set_tests_properties(blfx_package_consumer PROPERTIES LABELS heavy)

  # Builds and runs examples/ the same way.
  if(BLFX_WITH_C_ABI)
    add_test(NAME blfx_examples
      COMMAND ${CMAKE_COMMAND} ${_blfx_consumer_args}
              "-DCONSUMER_SOURCE_DIR=${PROJECT_SOURCE_DIR}/examples"
              "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/examples"
              -DMODE=examples
              -P ${CMAKE_CURRENT_SOURCE_DIR}/package/run_consumer.cmake)
    set_tests_properties(blfx_examples PROPERTIES LABELS heavy RESOURCE_LOCK blfx_install_tree)
  else()
    blfx_add_skipped_test(blfx_examples "BLFX_WITH_C_ABI is OFF: the C examples need it")
  endif()

  # Installs blfx to a scratch prefix and checks the licence texts in it.
  add_test(NAME blfx_install_licences
    COMMAND ${CMAKE_COMMAND}
            "-DBLFX_BUILD_DIR=${PROJECT_BINARY_DIR}"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/install_licences"
            "-DCONFIG=$<CONFIG>"
            "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
            "-DDATAROOTDIR=${CMAKE_INSTALL_DATAROOTDIR}"
            "-DZLIB_TARGET=${BLFX_ZLIB_TARGET}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/package/check_licences.cmake)
  set_tests_properties(blfx_package_consumer blfx_install_licences PROPERTIES
    RESOURCE_LOCK blfx_install_tree)

  if(BLFX_CXX_STANDARD STREQUAL "23")
    # A consumer compiled as C++20 against a C++23-configured blfx must stop at
    # config.hpp's #error. The regex alone decides (no WILL_FAIL, which would
    # invert it).
    add_test(NAME blfx_package_consumer_cxx20_refused
      COMMAND ${CMAKE_COMMAND} ${_blfx_consumer_args}
              "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/package_consumer_cxx20"
              -DMODE=force_cxx20
              -P ${CMAKE_CURRENT_SOURCE_DIR}/package/run_consumer.cmake)
    set_tests_properties(blfx_package_consumer_cxx20_refused PROPERTIES
      LABELS heavy
      RESOURCE_LOCK blfx_install_tree
      PASS_REGULAR_EXPRESSION "blfx was configured for C[+][+]23")
  endif()

  if((BLFX_ZLIB_TARGET STREQUAL "blfx_zlib" OR BLFX_ZLIB_TARGET STREQUAL "zlib-ng") AND NOT BLFX_BUILD_SHARED)
    # A program that links a static blfx with its vendored zlib or zlib-ng AND
    # the system zlib must link, and each side must call its own library. With
    # zlib-ng the static variant shows that a program holding a static zlib
    # and blfx's zlib-ng links, and each side calls its own library.
    add_test(NAME blfx_package_consumer_system_zlib
      COMMAND ${CMAKE_COMMAND} ${_blfx_consumer_args}
              "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/package_consumer_system_zlib"
              -DMODE=system_zlib
              -P ${CMAKE_CURRENT_SOURCE_DIR}/package/run_consumer.cmake)
    set_tests_properties(blfx_package_consumer_system_zlib PROPERTIES
      LABELS heavy RESOURCE_LOCK blfx_install_tree)
    if(NOT WIN32 AND CMAKE_VERSION VERSION_LESS 3.24)
      # FindZLIB's ZLIB_USE_STATIC_LIBS arrived in CMake 3.24.
      blfx_add_skipped_test(blfx_package_consumer_static_system_zlib
        "CMake ${CMAKE_VERSION} cannot ask FindZLIB for a static zlib (needs 3.24)")
    elseif(NOT WIN32)
      # The same with the system zlib's static library: both copies then end
      # up in one executable.
      add_test(NAME blfx_package_consumer_static_system_zlib
        COMMAND ${CMAKE_COMMAND} ${_blfx_consumer_args}
                "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/package_consumer_static_system_zlib"
                -DMODE=system_zlib_static
                -P ${CMAKE_CURRENT_SOURCE_DIR}/package/run_consumer.cmake)
      set_tests_properties(blfx_package_consumer_static_system_zlib PROPERTIES
        LABELS heavy RESOURCE_LOCK blfx_install_tree)
    endif()
  endif()
endif()  # BLFX_INSTALL

# Building a vendored library must never modify its submodule: vendors/zlib
# whenever its blfx_zlib is built (the library's zlib, or the tests' zlib of
# a zlib-ng build), vendors/zlib-ng whenever zlib-ng is (its own CMake runs
# inside blfx's configure).
if(TARGET blfx_zlib OR BLFX_ZLIB_TARGET STREQUAL "zlib-ng")
  find_package(Git REQUIRED)
endif()
if(TARGET blfx_zlib)
  add_test(NAME blfx_vendored_zlib_clean
    COMMAND ${CMAKE_COMMAND}
            "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}"
            "-DSUBMODULE_DIR=${PROJECT_SOURCE_DIR}/vendors/zlib"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_submodule_clean.cmake)
endif()
if(BLFX_ZLIB_TARGET STREQUAL "zlib-ng")
  add_test(NAME blfx_vendored_zlib_ng_clean
    COMMAND ${CMAKE_COMMAND}
            "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}"
            "-DSUBMODULE_DIR=${PROJECT_SOURCE_DIR}/vendors/zlib-ng"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_submodule_clean.cmake)
  # zlib-ng is compiled as blfx fixes it whatever its options are set to in
  # the cache (a fresh Debug configure with each set against blfx's choice).
  add_test(NAME blfx_zlib_ng_options_fixed
    COMMAND ${CMAKE_COMMAND}
            "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/zlib_ng_options_fixed"
            "-DGENERATOR=${CMAKE_GENERATOR}"
            "-DC_COMPILER=${CMAKE_C_COMPILER}"
            "-DCXX_COMPILER=${CMAKE_CXX_COMPILER}"
            "-DSYSTEM_PROCESSOR=${CMAKE_SYSTEM_PROCESSOR}"
            "-DSIZEOF_VOID_P=${CMAKE_SIZEOF_VOID_P}"
            "-DEXPERIMENTAL_WIN32=${BLFX_EXPERIMENTAL_WIN32}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/zlib_ng_pinned_options.cmake)
  set_tests_properties(blfx_zlib_ng_options_fixed PROPERTIES LABELS heavy)
endif()

# Configure-time guard: BLFX_USE_VENDORED_ZLIB and BLFX_USE_VENDORED_ZLIB_NG
# together are refused. A fresh configure of the source tree with both.
add_test(NAME blfx_configure_refuses_both_vendored_zlibs
  COMMAND ${CMAKE_COMMAND}
          "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
          "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/both_vendored_zlibs"
          "-DGENERATOR=${CMAKE_GENERATOR}"
          "-DC_COMPILER=${CMAKE_C_COMPILER}"
          "-DCXX_COMPILER=${CMAKE_CXX_COMPILER}"
          -P ${CMAKE_CURRENT_SOURCE_DIR}/configure_refuses_both_zlibs.cmake)
set_tests_properties(blfx_configure_refuses_both_vendored_zlibs PROPERTIES LABELS heavy)

# Which compression library a configure picks: the default, each option, a
# build folder configured again, a submodule that is not checked out, and
# blfx added to another project.
foreach(_case options reconfigure missing_submodule missing_zlib_submodule subproject default_real_tree)
  set(_name blfx_configure_compression_library_${_case})
  if(_case STREQUAL "default_real_tree" AND NOT EXISTS ${PROJECT_SOURCE_DIR}/vendors/zlib-ng/zlib-ng.h.in)
    blfx_add_skipped_test(${_name} "vendors/zlib-ng is not checked out")
    continue()
  endif()
  add_test(NAME ${_name}
    COMMAND ${CMAKE_COMMAND}
            -DCASE=${_case}
            "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/compression_library_${_case}"
            "-DGENERATOR=${CMAKE_GENERATOR}"
            "-DC_COMPILER=${CMAKE_C_COMPILER}"
            "-DCXX_COMPILER=${CMAKE_CXX_COMPILER}"
            "-DEXPERIMENTAL_WIN32=${BLFX_EXPERIMENTAL_WIN32}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/configure_compression_library.cmake)
  set_tests_properties(${_name} PROPERTIES LABELS heavy)
endforeach()

# Build-time guard: src/format/zlib_api.hpp refuses a zlib-ng.h older than
# the pinned release. Compiled against a stub zlib-ng.h in every build, since
# zlib-ng.h defines its version itself (no definition on the command line
# can lower it).
add_test(NAME blfx_zlib_ng_version_floor
  COMMAND ${CMAKE_COMMAND}
          "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
          "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/zlib_ng_version_floor"
          "-DCXX_COMPILER=${CMAKE_CXX_COMPILER}"
          "-DMSVC_FRONTEND=${MSVC}"
          -P ${CMAKE_CURRENT_SOURCE_DIR}/zlib_ng_version_floor.cmake)
