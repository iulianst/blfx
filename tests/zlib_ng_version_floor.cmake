# Compiles src/format/zlib_api.hpp as blfx's sources are compiled in a
# zlib-ng build (BLFX_ZLIB_NG=1), against a stub zlib-ng.h that holds only an
# older ZLIBNG_VERNUM (2.2.0), and passes only if the compile stops at the
# header's version floor: a failed compile whose output holds the floor's
# #error text. The compiler's output is printed either way.
file(REMOVE_RECURSE ${WORK_DIR})
file(MAKE_DIRECTORY ${WORK_DIR}/stub)
file(WRITE ${WORK_DIR}/stub/zlib-ng.h "#define ZLIBNG_VERNUM 0x02020000L\n")
file(WRITE ${WORK_DIR}/probe.cpp "#include \"${SOURCE_DIR}/src/format/zlib_api.hpp\"\n")
if(MSVC_FRONTEND)
  set(_cmd ${CXX_COMPILER} /nologo /std:c++20 /Zs /DBLFX_ZLIB_NG=1 /I${WORK_DIR}/stub ${WORK_DIR}/probe.cpp)
else()
  set(_cmd ${CXX_COMPILER} -std=c++20 -fsyntax-only -DBLFX_ZLIB_NG=1 -I${WORK_DIR}/stub ${WORK_DIR}/probe.cpp)
endif()
execute_process(COMMAND ${_cmd} WORKING_DIRECTORY ${WORK_DIR}
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
message(STATUS "compile (exit ${rc}):\n${out}\n${err}")
if(rc EQUAL 0)
  message(FATAL_ERROR "the header compiled against zlib-ng 2.2.0; its version floor did not stop it")
endif()
if(NOT "${out} ${err}" MATCHES "blfx needs zlib-ng 2[.]3[.]3 or later")
  message(FATAL_ERROR "the compile failed without the header's zlib-ng version floor")
endif()
message(STATUS "refused at the version floor as expected")
