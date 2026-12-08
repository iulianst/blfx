cmake_minimum_required(VERSION 3.21)
project(blfx_package_consumer LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(BLFX_CONSUMER_FORCE_CXX20
  "Compile as C++20 even when blfx::blfx asks for a newer standard" OFF)
option(BLFX_CONSUMER_SYSTEM_ZLIB
  "Also link the system zlib and check that it and blfx's own zlib stay apart" OFF)
option(BLFX_CONSUMER_EXPECT_STATIC_ZLIB
  "Fail unless the system zlib found is a static library" OFF)
option(BLFX_CONSUMER_C_ABI
  "Also compile a C and a C++ file that include blfx/binlog_compat.h and blfx/blfx_ext.h (blfx built with its C interface)" OFF)
set(BLFX_EXPECTED_VERSION "" CACHE STRING
  "X.Y.Z the installed blfx's version header must report (empty: not checked)")
if(NOT BLFX_EXPECTED_VERSION STREQUAL "" AND NOT BLFX_EXPECTED_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
  message(FATAL_ERROR "BLFX_EXPECTED_VERSION must be X.Y.Z, not '${BLFX_EXPECTED_VERSION}'")
endif()

find_package(blfx CONFIG REQUIRED)

add_executable(blfx_consumer main.cpp)
# One fixed output directory for every generator, so the driver can run it.
set_target_properties(blfx_consumer PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin$<0:>)
target_link_libraries(blfx_consumer PRIVATE blfx::blfx)
if(NOT BLFX_EXPECTED_VERSION STREQUAL "")
  target_compile_definitions(blfx_consumer PRIVATE "BLFX_CONSUMER_EXPECTED_VERSION=\"${BLFX_EXPECTED_VERSION}\"")
endif()
# A call to blfx's own C function with no blfx header, built only on request
# (run_consumer.cmake): it links exactly when blfx has its C interface.
add_executable(blfx_consumer_ext_probe EXCLUDE_FROM_ALL ext_symbol_probe.cpp)
target_link_libraries(blfx_consumer_ext_probe PRIVATE blfx::blfx)
if(BLFX_CONSUMER_C_ABI)
  target_sources(blfx_consumer PRIVATE c_abi.c c_abi.cpp)
  target_compile_definitions(blfx_consumer PRIVATE BLFX_CONSUMER_C_ABI=1)
endif()
if(BLFX_CONSUMER_SYSTEM_ZLIB)
  find_package(ZLIB REQUIRED)
  target_link_libraries(blfx_consumer PRIVATE ZLIB::ZLIB)
  # Whether that zlib is a shared library, classed by the library files
  # themselves, so the program can also check which module each side's zlib
  # lives in (and fails, check 11 or 15, if this class is wrong). On Windows
  # an import library and a static one share the .lib suffix: only an import
  # library holds __IMPORT_DESCRIPTOR_<dll> in its symbol table.
  set(_system_zlib_files "")
  foreach(_prop IMPORTED_LOCATION IMPORTED_LOCATION_RELEASE IMPORTED_LOCATION_DEBUG)
    get_target_property(_file ZLIB::ZLIB ${_prop})
    if(_file)
      list(APPEND _system_zlib_files "${_file}")
    endif()
  endforeach()
  if(NOT _system_zlib_files)
    message(FATAL_ERROR "ZLIB::ZLIB names no library file to class as shared or static")
  endif()
  set(_system_zlib_shared "")
  foreach(_file IN LISTS _system_zlib_files)
    if(WIN32)
      file(STRINGS "${_file}" _import REGEX "__IMPORT_DESCRIPTOR_" LIMIT_COUNT 1)
      if(_import)
        set(_this 1)
      else()
        set(_this 0)
      endif()
    elseif(_file MATCHES "\\.a$")
      set(_this 0)
    elseif(_file MATCHES "\\.(so|dylib)(\\.[0-9]+)*$")
      set(_this 1)
    else()
      message(FATAL_ERROR "cannot class the system zlib ${_file} as shared or static")
    endif()
    if(NOT _system_zlib_shared STREQUAL "" AND NOT _system_zlib_shared STREQUAL _this)
      message(FATAL_ERROR "the system zlib files disagree on shared or static: ${_system_zlib_files}")
    endif()
    set(_system_zlib_shared ${_this})
  endforeach()
  message(STATUS "system zlib shared: ${_system_zlib_shared} (${_system_zlib_files})")
  # Static mode must really link a static zlib: FindZLIB honours
  # ZLIB_USE_STATIC_LIBS only from CMake 3.24, and a shared fallback would
  # pass the test without testing it.
  if(BLFX_CONSUMER_EXPECT_STATIC_ZLIB AND _system_zlib_shared)
    message(FATAL_ERROR "a static system zlib was requested, but FindZLIB found a shared one: "
                        "${_system_zlib_files}")
  endif()
  target_compile_definitions(blfx_consumer PRIVATE
    BLFX_CONSUMER_SYSTEM_ZLIB=1 BLFX_CONSUMER_SYSTEM_ZLIB_SHARED=${_system_zlib_shared})
endif()
if(BLFX_CONSUMER_FORCE_CXX20)
  # blfx::blfx exports cxx_std_23 when blfx is C++23, which raises this target
  # to C++23; the explicit flag comes after CMake's own and wins.
  if(MSVC)
    target_compile_options(blfx_consumer PRIVATE /std:c++20)
  else()
    target_compile_options(blfx_consumer PRIVATE -std=c++20)
  endif()
endif()
