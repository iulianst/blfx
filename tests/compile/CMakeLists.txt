# One translation unit per public header, each including <windows.h> first
# (without NOMINMAX or WIN32_LEAN_AND_MEAN), as a consumer may. A public
# header that writes min( or max( where windows.h's macros catch it fails here.
file(GLOB _blfx_public_headers CONFIGURE_DEPENDS
  ${PROJECT_SOURCE_DIR}/include/blfx/*.hpp
  ${PROJECT_SOURCE_DIR}/include/blfx/objects/*.hpp)
list(APPEND _blfx_public_headers
  ${BLFX_GENERATED_INCLUDE_DIR}/blfx/config.hpp
  ${BLFX_GENERATED_INCLUDE_DIR}/blfx/export.hpp
  ${BLFX_GENERATED_INCLUDE_DIR}/blfx/version.hpp)
if(BLFX_WITH_C_ABI)
  list(APPEND _blfx_public_headers ${PROJECT_SOURCE_DIR}/include/blfx/binlog_compat.h)
endif()

set(_blfx_tus "")
foreach(_header IN LISTS _blfx_public_headers)
  string(REGEX REPLACE "^.*/include/(blfx/.*)$" "\\1" _rel "${_header}")
  string(REPLACE "/" "_" _stem "${_rel}")
  string(REPLACE "." "_" _stem "${_stem}")
  set(_tu ${CMAKE_CURRENT_BINARY_DIR}/windows_h_first_${_stem}.cpp)
  file(CONFIGURE OUTPUT ${_tu} CONTENT "#include <windows.h>\n#include <${_rel}>\n" @ONLY)
  list(APPEND _blfx_tus ${_tu})
endforeach()

add_library(blfx_windows_h_first OBJECT ${_blfx_tus})
target_link_libraries(blfx_windows_h_first PRIVATE blfx::blfx)
blfx_set_warnings(blfx_windows_h_first)
