# The C++ and C examples, built against an installed blfx:
#   cmake -S examples -B build-examples -DCMAKE_PREFIX_PATH=<where blfx is installed>
#   cmake --build build-examples
cmake_minimum_required(VERSION 3.21)
project(blfx_examples LANGUAGES C CXX)

find_package(blfx CONFIG REQUIRED)

set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 99)

foreach(name write_log read_log list_types seek_time file_info filter_log damaged_log)
  add_executable(${name} cpp/${name}.cpp)
  target_link_libraries(${name} PRIVATE blfx::blfx)
endforeach()

# The C programs need a blfx built with its C interface (BLFX_WITH_C_ABI, on
# by default). blfx itself is C++, so CMake links them as C++ programs.
foreach(name write_log read_log seek_time file_info filter_log)
  add_executable(c_${name} c/${name}.c)
  target_link_libraries(c_${name} PRIVATE blfx::blfx)
endforeach()
