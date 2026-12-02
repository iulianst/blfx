# Configures blfx afresh with clang-cl and BLFX_SANITIZE=address in a Debug
# configuration and passes only if blfx refuses it at configure time with the
# message for that generator kind:
#   KIND=single  Ninja, build type spelled "debug" (lower case);
#   KIND=multi   Ninja Multi-Config, CMAKE_CONFIGURATION_TYPES holding
#                "debug" (lower case) after another configuration.
# The output is printed either way. CMake wraps long messages, so whitespace
# is collapsed before the message is matched.
file(REMOVE_RECURSE ${WORK_DIR})
if(KIND STREQUAL "single")
  set(_gen_args -G Ninja -DCMAKE_BUILD_TYPE=debug)
  set(_expect "cannot build the Debug configuration .* Use RelWithDebInfo")
elseif(KIND STREQUAL "multi")
  set(_gen_args -G "Ninja Multi-Config" "-DCMAKE_CONFIGURATION_TYPES=RelWithDebInfo\\;debug")
  set(_expect "cannot build the Debug configuration .* Set CMAKE_CONFIGURATION_TYPES to configurations without Debug")
else()
  message(FATAL_ERROR "KIND must be single or multi, not '${KIND}'")
endif()
execute_process(
  COMMAND ${CMAKE_COMMAND} -S ${SOURCE_DIR} -B ${WORK_DIR} ${_gen_args}
          "-DCMAKE_C_COMPILER=${CLANG_CL}" "-DCMAKE_CXX_COMPILER=${CLANG_CL}"
          -DBLFX_SANITIZE=address
          # Only blfx's configure-time guard is under test: skipping the
          # compiler's link check lets it run outside a developer shell too,
          # where clang-cl compiles but the resource compiler is not on PATH.
          -DCMAKE_C_COMPILER_WORKS=ON -DCMAKE_CXX_COMPILER_WORKS=ON
          -DBUILD_TESTING=OFF -DBLFX_USE_VENDORED_ZLIB=ON
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
message(STATUS "configure (exit ${rc}):\n${out}\n${err}")
string(REGEX REPLACE "[ \t\r\n]+" " " _flat "${out} ${err}")
if(rc EQUAL 0)
  message(FATAL_ERROR "the configure succeeded; blfx should have refused it")
endif()
if(NOT _flat MATCHES "blfx: BLFX_SANITIZE with clang-cl ${_expect}")
  message(FATAL_ERROR "the configure failed without blfx's ${KIND}-config refusal")
endif()
message(STATUS "refused as expected (${KIND}-config)")
