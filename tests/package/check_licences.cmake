# Installs the blfx build in BLFX_BUILD_DIR to WORK_DIR/prefix and checks the
# licence texts: share/licenses/blfx/LICENSE is the repository's LICENSE byte
# for byte; share/licenses/blfx/zlib-LICENSE is vendors/zlib/LICENSE exactly
# when ZLIB_TARGET (BLFX_ZLIB_TARGET) is blfx_zlib, and
# share/licenses/blfx/zlib-ng-LICENSE is vendors/zlib-ng/LICENSE.md exactly
# when it is zlib-ng; each is absent otherwise.
file(REMOVE_RECURSE ${WORK_DIR})
set(_prefix ${WORK_DIR}/prefix)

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

set(_dir ${_prefix}/${DATAROOTDIR}/licenses/blfx)

function(blfx_expect_same_file installed source)
  if(NOT EXISTS ${installed})
    message(FATAL_ERROR "the install holds no ${installed}")
  endif()
  file(READ ${installed} _got HEX)
  file(READ ${source} _want HEX)
  if(NOT _got STREQUAL _want)
    message(FATAL_ERROR "${installed} differs from ${source}")
  endif()
endfunction()

blfx_expect_same_file(${_dir}/LICENSE ${SOURCE_DIR}/LICENSE)
if(ZLIB_TARGET STREQUAL "blfx_zlib")
  blfx_expect_same_file(${_dir}/zlib-LICENSE ${SOURCE_DIR}/vendors/zlib/LICENSE)
elseif(EXISTS ${_dir}/zlib-LICENSE)
  message(FATAL_ERROR "the vendored zlib is not built in (${ZLIB_TARGET}), but the install holds "
                      "${_dir}/zlib-LICENSE")
endif()
if(ZLIB_TARGET STREQUAL "zlib-ng")
  blfx_expect_same_file(${_dir}/zlib-ng-LICENSE ${SOURCE_DIR}/vendors/zlib-ng/LICENSE.md)
elseif(EXISTS ${_dir}/zlib-ng-LICENSE)
  message(FATAL_ERROR "the vendored zlib-ng is not built in (${ZLIB_TARGET}), but the install holds "
                      "${_dir}/zlib-ng-LICENSE")
endif()
message(STATUS "licence texts installed as expected in ${_dir}")
