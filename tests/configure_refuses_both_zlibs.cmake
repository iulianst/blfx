# Configures blfx afresh with BLFX_USE_VENDORED_ZLIB=ON and
# BLFX_USE_VENDORED_ZLIB_NG=ON and passes only if blfx refuses the pair at
# configure time with its message. The output is printed either way. CMake
# wraps long messages, so whitespace is collapsed before the message is
# matched.
file(REMOVE_RECURSE ${WORK_DIR})
execute_process(
  COMMAND ${CMAKE_COMMAND} -S ${SOURCE_DIR} -B ${WORK_DIR} -G ${GENERATOR}
          "-DCMAKE_C_COMPILER=${C_COMPILER}" "-DCMAKE_CXX_COMPILER=${CXX_COMPILER}"
          # Only blfx's configure-time guard is under test: skipping the
          # compiler's link check keeps the configure short.
          -DCMAKE_C_COMPILER_WORKS=ON -DCMAKE_CXX_COMPILER_WORKS=ON
          -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
          -DBLFX_USE_VENDORED_ZLIB=ON -DBLFX_USE_VENDORED_ZLIB_NG=ON
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
message(STATUS "configure (exit ${rc}):\n${out}\n${err}")
string(REGEX REPLACE "[ \t\r\n]+" " " _flat "${out} ${err}")
file(REMOVE_RECURSE ${WORK_DIR})
if(rc EQUAL 0)
  message(FATAL_ERROR "the configure succeeded; blfx should have refused both vendored libraries")
endif()
if(NOT _flat MATCHES "blfx: BLFX_USE_VENDORED_ZLIB and BLFX_USE_VENDORED_ZLIB_NG cannot both be ON")
  message(FATAL_ERROR "the configure failed without blfx's refusal of both vendored libraries")
endif()
message(STATUS "refused as expected")
