# The Python package's extension module, blfx/_blfx. Built by pyproject.toml
# (scikit-build-core); blfx and zlib-ng are compiled in.
cmake_minimum_required(VERSION 3.21)
project(blfx_python LANGUAGES C CXX)

if(NOT DEFINED SKBUILD_SOABI AND NOT DEFINED Python_EXECUTABLE AND NOT DEFINED Python_ROOT_DIR)
  message(STATUS "blfx: building for the first Python found; set Python_EXECUTABLE for another")
endif()
find_package(Python 3.9 REQUIRED COMPONENTS Interpreter Development.Module)

# blfx's own options, for a library that ends up inside one extension module.
set(BLFX_USE_VENDORED_ZLIB_NG ON CACHE BOOL "" FORCE)
set(BLFX_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(BLFX_WITH_C_ABI OFF CACHE BOOL "" FORCE)
set(BLFX_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(BLFX_INSTALL OFF CACHE BOOL "" FORCE)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/.." blfx EXCLUDE_FROM_ALL)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
Python_add_library(blfx_extension MODULE WITH_SOABI
  src/arguments.cpp src/batch.cpp src/columns.cpp src/module.cpp src/objects.cpp src/reader.cpp src/writer.cpp)
set_target_properties(blfx_extension PROPERTIES OUTPUT_NAME _blfx)
target_link_libraries(blfx_extension PRIVATE blfx::blfx)
if(MSVC)
  target_compile_options(blfx_extension PRIVATE /W4 /permissive- /utf-8 /bigobj)
else()
  target_compile_options(blfx_extension PRIVATE -Wall -Wextra)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # Nothing of blfx or zlib-ng is visible to other modules.
  target_link_options(blfx_extension PRIVATE -Wl,--exclude-libs,ALL)
endif()

blfx_enable_sanitizers(blfx_extension)  # BLFX_SANITIZE; nothing without it

install(TARGETS blfx_extension LIBRARY DESTINATION blfx)
