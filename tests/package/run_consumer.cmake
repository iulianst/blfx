# Installs the blfx build in BLFX_BUILD_DIR to WORK_DIR/prefix, then configures
# and builds the consumer project against it with the parent build's
# generator, compilers, build type, toolchain file and triplet.
# MODE=build, system_zlib and system_zlib_static build and RUN the consumer and
# fail on any error (system_zlib links the system zlib beside blfx's own;
# system_zlib_static asks FindZLIB for its static library).
# MODE=force_cxx20 compiles the consumer as C++20 and only prints the output;
# the test's pass regex judges it.
# C_ABI is the blfx build's BLFX_WITH_C_ABI: the install must hold
# blfx/binlog_compat.h exactly when it is ON, and the consumer then also
# compiles a C and a C++ file that include it.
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
set(_c_abi_header ${_prefix}/include/blfx/binlog_compat.h)
if(C_ABI)
  if(NOT EXISTS ${_c_abi_header})
    message(FATAL_ERROR "BLFX_WITH_C_ABI is ON, but the install holds no blfx/binlog_compat.h")
  endif()
  set(_consumer_c_abi ON)
else()
  if(EXISTS ${_c_abi_header})
    message(FATAL_ERROR "BLFX_WITH_C_ABI is OFF, but the install holds blfx/binlog_compat.h")
  endif()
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
execute_process(COMMAND ${_build}/bin/blfx_consumer
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
message(STATUS "consumer run (exit ${rc}):\n${out}\n${err}")
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "running the consumer failed (exit ${rc})")
endif()
