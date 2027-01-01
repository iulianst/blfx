# Installs the blfx build in BLFX_BUILD_DIR to WORK_DIR/prefix, then configures
# and builds the consumer project against it with the parent build's
# generator, compilers, build type, toolchain file and triplet.
# MODE=build, system_zlib and system_zlib_static build and RUN the consumer and
# fail on any error (system_zlib links the system zlib beside blfx's own;
# system_zlib_static asks FindZLIB for its static library).
# MODE=examples has the repository's examples/ as its consumer: it builds and
# runs the C++ and C ones, in the order of examples/README.md, and compares the
# counts in their output, which do not depend on the compression library.
# MODE=force_cxx20 compiles the consumer as C++20 and only prints the output;
# the test's pass regex judges it.
# NO_ZLIB (set when blfx has a vendored library inside) makes every
# find_package(ZLIB) of the consumer fail, as on a machine without zlib.
# C_ABI is the blfx build's BLFX_WITH_C_ABI: the install must hold
# blfx/binlog_compat.h and blfx/blfx_ext.h exactly when it is ON, and the
# consumer then also compiles a C and a C++ file that include both. In
# MODE=build a probe calling blfx_set_sync_on_close without any blfx header
# must link when C_ABI is ON and fail to link, naming that function, when it
# is OFF (the library holds no C interface then).
# INSTALLED_DIR is the parent's VCPKG_INSTALLED_DIR (empty without vcpkg): the
# consumer uses the same installed packages, in classic mode (it has no
# manifest), so a manifest-mode parent's packages are found too, and on
# Windows their DLLs are put on the run's PATH. EXPECTED_VERSION, when set,
# is the version the installed version header must report.
file(REMOVE_RECURSE ${WORK_DIR})
set(_prefix ${WORK_DIR}/prefix)
set(_build ${WORK_DIR}/build)

set(_config_args "")
if(NOT "${CONFIG}" STREQUAL "")
  set(_config_args --config "${CONFIG}")
endif()

execute_process(
  COMMAND ${CMAKE_COMMAND} --install ${BLFX_BUILD_DIR} --prefix ${_prefix} ${_config_args}
  RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "installing blfx failed (exit ${rc})")
endif()
foreach(_name binlog_compat.h blfx_ext.h)
  if(C_ABI AND NOT EXISTS ${_prefix}/include/blfx/${_name})
    message(FATAL_ERROR "BLFX_WITH_C_ABI is ON, but the install holds no blfx/${_name}")
  elseif(NOT C_ABI AND EXISTS ${_prefix}/include/blfx/${_name})
    message(FATAL_ERROR "BLFX_WITH_C_ABI is OFF, but the install holds blfx/${_name}")
  endif()
endforeach()
if(C_ABI)
  set(_consumer_c_abi ON)
else()
  set(_consumer_c_abi OFF)
endif()

set(_args -S ${CONSUMER_SOURCE_DIR} -B ${_build} -G "${GENERATOR}" "-DCMAKE_PREFIX_PATH=${_prefix}"
          "-DBLFX_CONSUMER_C_ABI=${_consumer_c_abi}")
if(NOT "${C_COMPILER}" STREQUAL "")
  list(APPEND _args "-DCMAKE_C_COMPILER=${C_COMPILER}")
endif()
if(NOT "${CXX_COMPILER}" STREQUAL "")
  list(APPEND _args "-DCMAKE_CXX_COMPILER=${CXX_COMPILER}")
endif()
if(NOT "${BUILD_TYPE}" STREQUAL "")
  list(APPEND _args "-DCMAKE_BUILD_TYPE=${BUILD_TYPE}")
endif()
if(NOT "${TOOLCHAIN_FILE}" STREQUAL "")
  list(APPEND _args "-DCMAKE_TOOLCHAIN_FILE=${TOOLCHAIN_FILE}")
endif()
if(NOT "${TRIPLET}" STREQUAL "")
  list(APPEND _args "-DVCPKG_TARGET_TRIPLET=${TRIPLET}")
endif()
if(NOT "${INSTALLED_DIR}" STREQUAL "")
  list(APPEND _args "-DVCPKG_INSTALLED_DIR=${INSTALLED_DIR}" -DVCPKG_MANIFEST_MODE=OFF)
endif()
if(NOT "${EXPECTED_VERSION}" STREQUAL "")
  list(APPEND _args "-DBLFX_EXPECTED_VERSION=${EXPECTED_VERSION}")
endif()
if(NOT "${SANITIZE}" STREQUAL "")
  # A sanitized static blfx needs the sanitizer runtime in the consumer's link.
  if(COMPILER_IS_MSVC)
    set(_san_flags "/fsanitize=address")
  else()
    set(_san_flags "-fsanitize=${SANITIZE} -fno-sanitize-recover=all")  # SANITIZE is comma-separated
  endif()
  list(APPEND _args "-DCMAKE_CXX_FLAGS_INIT=${_san_flags}" "-DCMAKE_EXE_LINKER_FLAGS_INIT=${_san_flags}")
endif()
if(NO_ZLIB)
  list(APPEND _args -DCMAKE_DISABLE_FIND_PACKAGE_ZLIB=ON)
endif()
if(MODE STREQUAL "force_cxx20")
  list(APPEND _args -DBLFX_CONSUMER_FORCE_CXX20=ON)
elseif(MODE STREQUAL "system_zlib")
  list(APPEND _args -DBLFX_CONSUMER_SYSTEM_ZLIB=ON)
elseif(MODE STREQUAL "system_zlib_static")
  list(APPEND _args -DBLFX_CONSUMER_SYSTEM_ZLIB=ON -DZLIB_USE_STATIC_LIBS=ON
                    -DBLFX_CONSUMER_EXPECT_STATIC_ZLIB=ON)
endif()

execute_process(COMMAND ${CMAKE_COMMAND} ${_args}
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
message(STATUS "consumer configure (exit ${rc}):\n${out}\n${err}")
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "configuring the consumer failed (exit ${rc})")
endif()

execute_process(COMMAND ${CMAKE_COMMAND} --build ${_build} --verbose ${_config_args}
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
message(STATUS "consumer build (exit ${rc}):\n${out}\n${err}")
if(MODE STREQUAL "force_cxx20")
  return()
endif()
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "building the consumer failed (exit ${rc})")
endif()

# Run it. A shared blfx and the system zlib DLL must be found on Windows.
if(WIN32)
  set(_path "${_prefix}/bin")
  if(NOT "${INSTALLED_DIR}" STREQUAL "" AND NOT "${TRIPLET}" STREQUAL "")
    if("${CONFIG}" STREQUAL "Debug")
      list(APPEND _path "${INSTALLED_DIR}/${TRIPLET}/debug/bin")
    endif()
    list(APPEND _path "${INSTALLED_DIR}/${TRIPLET}/bin")
  elseif(NOT "${TOOLCHAIN_FILE}" STREQUAL "" AND NOT "${TRIPLET}" STREQUAL "")
    get_filename_component(_vcpkg_root "${TOOLCHAIN_FILE}/../../.." ABSOLUTE)
    if("${CONFIG}" STREQUAL "Debug")
      list(APPEND _path "${_vcpkg_root}/installed/${TRIPLET}/debug/bin")
    endif()
    list(APPEND _path "${_vcpkg_root}/installed/${TRIPLET}/bin")
  endif()
  list(APPEND _path "$ENV{PATH}")
  set(ENV{PATH} "${_path}")
endif()
if(MODE STREQUAL "examples")
  set(_programs ${_build})
  if(EXISTS ${_build}/${CONFIG}/write_log${CMAKE_EXECUTABLE_SUFFIX})  # a multi-config generator
    set(_programs ${_build}/${CONFIG})
  endif()
  function(blfx_run_example expected program)
    execute_process(COMMAND ${_programs}/${program} ${ARGN}
      WORKING_DIRECTORY ${WORK_DIR}
      RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT rc EQUAL 0)
      message(FATAL_ERROR "${program} ${ARGN} failed (exit ${rc}):\n${out}\n${err}")
    endif()
    string(FIND "${out}" "${expected}" _at)
    if(_at EQUAL -1)
      message(FATAL_ERROR "${program} ${ARGN} did not print '${expected}':\n${out}")
    endif()
  endfunction()
  blfx_run_example("demo.blf: 10013 objects" write_log demo.blf)
  blfx_run_example("wrote c_demo.blf" c_write_log c_demo.blf)
  foreach(_file demo.blf c_demo.blf)  # each language reads the other's file too
    blfx_run_example("10000 CAN, 10 CAN FD, 2 texts, 1 others" read_log ${_file})
    blfx_run_example("10000 CAN, 10 CAN FD, 2 texts, 1 others" c_read_log ${_file})
  endforeach()
  blfx_run_example("  86 VBLCANMessage2           10000" list_types demo.blf)
  blfx_run_example("attribute     Location = Test bench 3" file_info demo.blf)
  blfx_run_example("attribute    Location = Test bench 3" c_file_info demo.blf)
  blfx_run_example("101 objects, first 5.000000 s, last 5.099000 s" seek_time demo.blf 5 5.1)
  blfx_run_example("101 objects, first 5.000000 s, last 5.099000 s" c_seek_time demo.blf 5 5.1)
  blfx_run_example("read 10013 objects, wrote 5010" filter_log demo.blf part.blf 1)
  blfx_run_example("wrote 5000 CAN messages" c_filter_log demo.blf c_part.blf 1)
  blfx_run_example("16 bytes overwritten, recover mode" damaged_log demo.blf)
  return()
endif()
execute_process(COMMAND ${_build}/bin/blfx_consumer
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
message(STATUS "consumer run (exit ${rc}):\n${out}\n${err}")
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "running the consumer failed (exit ${rc})")
endif()

if(MODE STREQUAL "build")
  execute_process(COMMAND ${CMAKE_COMMAND} --build ${_build} --target blfx_consumer_ext_probe ${_config_args}
    RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
  message(STATUS "C function probe build (exit ${rc}):\n${out}\n${err}")
  if(C_ABI AND NOT rc EQUAL 0)
    message(FATAL_ERROR "BLFX_WITH_C_ABI is ON, but a call to blfx_set_sync_on_close does not link")
  elseif(NOT C_ABI)
    if(rc EQUAL 0)
      message(FATAL_ERROR "BLFX_WITH_C_ABI is OFF, but the library holds blfx_set_sync_on_close")
    endif()
    # The link must fail because that function is missing (GNU ld, lld and
    # MSVC's wording; on 32-bit Windows the name is decorated), not for
    # another reason.
    string(REGEX MATCH "(undefined reference to|undefined symbol:|unresolved external symbol) [`'\"]?_?blfx_set_sync_on_close"
           _missing "${out}${err}")
    if(NOT _missing)
      message(FATAL_ERROR "the probe failed to build, but not for want of blfx_set_sync_on_close")
    endif()
  endif()
endif()
