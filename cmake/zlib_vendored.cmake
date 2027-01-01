# Builds the vendored zlib (vendors/zlib, upstream madler/zlib pinned at
# v1.3.1) as blfx's own static, position-independent target blfx_zlib: the
# library's zlib with BLFX_USE_VENDORED_ZLIB=ON, or the tests' own zlib in a
# build with zlib-ng (the default).
# zlib's own CMakeLists.txt is deliberately not used: configuring it renames
# zconf.h inside the source tree, which would modify the submodule.
set(_blfx_zlib_dir ${PROJECT_SOURCE_DIR}/vendors/zlib)
if(NOT EXISTS ${_blfx_zlib_dir}/zlib.h)
  if(BLFX_USE_VENDORED_ZLIB)
    set(_blfx_zlib_needed "BLFX_USE_VENDORED_ZLIB is ON")
    set(_blfx_zlib_way_out "")
  else()
    set(_blfx_zlib_needed "blfx's tests need it in a build with zlib-ng")
    set(_blfx_zlib_way_out "or build blfx without its tests:\n  -DBLFX_BUILD_TESTS=OFF\n")
  endif()
  message(FATAL_ERROR
    "blfx: the submodule vendors/zlib is not checked out (${_blfx_zlib_needed}). Check it out:\n"
    "  git -C \"${PROJECT_SOURCE_DIR}\" submodule update --init vendors/zlib\n"
    "${_blfx_zlib_way_out}")
endif()

add_library(blfx_zlib STATIC
  ${_blfx_zlib_dir}/adler32.c
  ${_blfx_zlib_dir}/compress.c
  ${_blfx_zlib_dir}/crc32.c
  ${_blfx_zlib_dir}/deflate.c
  ${_blfx_zlib_dir}/gzclose.c
  ${_blfx_zlib_dir}/gzlib.c
  ${_blfx_zlib_dir}/gzread.c
  ${_blfx_zlib_dir}/gzwrite.c
  ${_blfx_zlib_dir}/infback.c
  ${_blfx_zlib_dir}/inffast.c
  ${_blfx_zlib_dir}/inflate.c
  ${_blfx_zlib_dir}/inftrees.c
  ${_blfx_zlib_dir}/trees.c
  ${_blfx_zlib_dir}/uncompr.c
  ${_blfx_zlib_dir}/zutil.c)
target_include_directories(blfx_zlib PUBLIC
  $<BUILD_INTERFACE:${_blfx_zlib_dir}>
  $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>)
set_target_properties(blfx_zlib PROPERTIES
  POSITION_INDEPENDENT_CODE ON
  C_VISIBILITY_PRESET hidden)
# Z_PREFIX is zlib's own option (zconf.h): every zlib symbol becomes z_...,
# so this copy never clashes with, or is replaced by, another zlib in a
# consumer's link. PUBLIC so that blfx's sources call the prefixed names.
target_compile_definitions(blfx_zlib PUBLIC Z_PREFIX)
# Z_PREFIX leaves one global unrenamed: the internal message table z_errmsg,
# which a static system zlib also defines (a duplicate symbol at link time).
# Only zlib's own sources use it, so the rename is private to them.
target_compile_definitions(blfx_zlib PRIVATE z_errmsg=blfx_z_errmsg)
if(MSVC)
  target_compile_definitions(blfx_zlib PRIVATE _CRT_SECURE_NO_DEPRECATE _CRT_NONSTDC_NO_DEPRECATE)
else()
  # PUBLIC: zconf.h reads these, so blfx's sources see the same zconf.h
  # configuration as zlib's own.
  target_compile_definitions(blfx_zlib PUBLIC HAVE_UNISTD_H HAVE_STDARG_H)
endif()
