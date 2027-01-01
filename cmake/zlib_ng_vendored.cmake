# blfx_add_vendored_zlib_ng(): builds the vendored zlib-ng (vendors/zlib-ng,
# upstream zlib-ng/zlib-ng pinned at release 2.3.3) with its own CMake, as
# blfx's static, position-independent target `zlib-ng` (file and export name
# blfx_zlibng), native API only (zng_* names, ZLIBNG_NATIVE_API).
#
# zlib-ng's CMake runs inside blfx's configure, so it is held to fixed
# limits, set as normal variables inside this function (they reach
# zlib-ng's option() calls through CMP0077 and its CACHE entries through
# CMP0126, and never leak out of the function): static only, no tests,
# fuzzers, benchmarks or utilities (and so no download), no gz file
# functions, no zlib-compatible API or alias targets, no install rules, no
# native instructions (runtime CPU detection instead), no sanitizer of its
# own and no symbol prefix. After add_subdirectory the function checks that
# zlib-ng added no subdirectory and exactly the one target, and that it left
# the cache's build type as it was; any change there fails the configure.
# Out-of-source configuring writes nothing into the submodule (a test
# checks it stays clean).
function(blfx_add_vendored_zlib_ng)
  set(_dir ${PROJECT_SOURCE_DIR}/vendors/zlib-ng)
  if(NOT EXISTS ${_dir}/zlib-ng.h.in)
    # Never a silent fallback to another library. The indented lines keep
    # CMake from wrapping the commands.
    message(FATAL_ERROR
      "blfx: zlib-ng, the compression library blfx is built with by default, is missing: the submodule "
      "vendors/zlib-ng is not checked out. Either check it out:\n"
      "  git -C \"${PROJECT_SOURCE_DIR}\" submodule update --init vendors/zlib-ng\n"
      "or build blfx with an installed zlib (1.2.12 or later) instead:\n"
      "  -DBLFX_USE_VENDORED_ZLIB_NG=OFF\n")
  endif()
  # zlib-ng's CMake makes these global target names. A project that already
  # has one (its own zlib-ng) would otherwise fail inside zlib-ng's CMake.
  foreach(_name zlib-ng zlib-ng-static zlib-ng::zlib zlib-ng::zlibstatic)
    if(TARGET ${_name})
      message(FATAL_ERROR
        "blfx: this project already has a target ${_name}, so blfx cannot build its own zlib-ng beside it. "
        "Build blfx with zlib instead: set BLFX_USE_VENDORED_ZLIB_NG to OFF (an installed zlib) or "
        "BLFX_USE_VENDORED_ZLIB to ON (the submodule vendors/zlib).")
    endif()
  endforeach()

  set(BUILD_SHARED_LIBS OFF)
  set(BUILD_TESTING OFF)
  set(ZLIB_COMPAT OFF)
  set(ZLIB_ALIASES OFF)
  set(WITH_GZFILEOP OFF)
  set(WITH_NATIVE_INSTRUCTIONS OFF)
  set(WITH_RUNTIME_CPU_DETECTION ON)
  set(WITH_FUZZERS OFF)
  set(WITH_BENCHMARKS OFF)
  set(WITH_BENCHMARK_APPS OFF)
  set(WITH_GTEST OFF)
  set(INSTALL_UTILS OFF)
  set(SKIP_INSTALL_ALL ON)
  set(WITH_SANITIZER None)
  set(ZLIB_SYMBOL_PREFIX "")
  # Every zlib-ng option that changes what it writes or which streams it
  # accepts, or how it is compiled beyond blfx's own choice, is fixed here
  # at zlib-ng's default (or off), so neither a cache entry nor a parent
  # project can change blfx's results on hostile input: strict or lenient
  # distance checking, the deflate strategies, the reduced-memory variant,
  # the generic fallbacks, IBM Z's hardware deflate and inflate, coverage
  # and maintainer flags. The x86, ARM and other SIMD switches are left as
  # they are: they pick faster code for the same results.
  set(WITH_INFLATE_STRICT OFF)
  set(WITH_INFLATE_ALLOW_INVALID_DIST OFF)
  set(WITH_NEW_STRATEGIES ON)
  set(WITH_REDUCED_MEM OFF)
  set(WITH_OPTIM ON)
  set(WITH_ALL_FALLBACKS OFF)
  set(WITH_CRC32_CHORBA ON)
  set(WITH_DFLTCC_DEFLATE OFF)
  set(WITH_DFLTCC_INFLATE OFF)
  set(WITH_CODE_COVERAGE OFF)
  set(WITH_MAINTAINER_WARNINGS OFF)

  # With a single-config generator and no build type, zlib-ng would force
  # the cache's CMAKE_BUILD_TYPE to Release, for blfx's whole tree and for a
  # project that adds blfx. A normal variable set here (seen by zlib-ng
  # only) keeps it from doing so; the cache entry is checked afterwards.
  if(DEFINED CACHE{CMAKE_BUILD_TYPE})
    set(_had_build_type TRUE)
    set(_build_type "$CACHE{CMAKE_BUILD_TYPE}")
  else()
    set(_had_build_type FALSE)
  endif()
  get_property(_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
  if(NOT _multi_config AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
  endif()

  add_subdirectory(${_dir} ${PROJECT_BINARY_DIR}/vendors/zlib-ng)

  if(_had_build_type)
    if(NOT DEFINED CACHE{CMAKE_BUILD_TYPE} OR NOT "$CACHE{CMAKE_BUILD_TYPE}" STREQUAL "${_build_type}")
      message(FATAL_ERROR "blfx: configuring vendors/zlib-ng changed the cached CMAKE_BUILD_TYPE "
                          "from '${_build_type}' to '$CACHE{CMAKE_BUILD_TYPE}'.")
    endif()
  elseif(DEFINED CACHE{CMAKE_BUILD_TYPE})
    message(FATAL_ERROR "blfx: configuring vendors/zlib-ng set the cached CMAKE_BUILD_TYPE "
                        "to '$CACHE{CMAKE_BUILD_TYPE}'.")
  endif()

  # Everything zlib-ng's tests, fuzzers and benchmarks bring (GoogleTest and
  # other downloads) comes through a subdirectory, whose targets the
  # directory's own target list does not show; so no subdirectory at all.
  get_property(_subdirs DIRECTORY ${_dir} PROPERTY SUBDIRECTORIES)
  if(_subdirs)
    message(FATAL_ERROR "blfx: vendors/zlib-ng added subdirectories (${_subdirs}); blfx builds "
                        "its library only.")
  endif()
  get_property(_targets DIRECTORY ${_dir} PROPERTY BUILDSYSTEM_TARGETS)
  if(NOT "${_targets}" STREQUAL "zlib-ng")
    message(FATAL_ERROR "blfx: vendors/zlib-ng defined the targets '${_targets}'; blfx expects "
                        "exactly one, zlib-ng.")
  endif()

  # blfx's own names for the file and the exported target (never zlib's or
  # zlib-ng's, so they cannot be mistaken for, or clash with, a zlib the
  # consumer installs), no Debug postfix (zlib-ng adds "d" under MSVC), and
  # position-independent code, so a shared blfx can link it.
  set_target_properties(zlib-ng PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    C_VISIBILITY_PRESET hidden
    OUTPUT_NAME blfx_zlibng
    EXPORT_NAME blfx_zlibng
    DEBUG_POSTFIX "")

  # zlib-ng compiles Debug builds with ZLIB_DEBUG (a directory-wide compile
  # option, copied to the target), whose checks can end the host process;
  # blfx never builds zlib-ng's debug checks in, as it builds none of zlib's.
  get_target_property(_options zlib-ng COMPILE_OPTIONS)
  if(_options)
    list(FILTER _options EXCLUDE REGEX "ZLIB_DEBUG")
    set_target_properties(zlib-ng PROPERTIES COMPILE_OPTIONS "${_options}")
  endif()
  foreach(_property COMPILE_OPTIONS COMPILE_DEFINITIONS)
    get_target_property(_values zlib-ng ${_property})
    if(_values MATCHES "ZLIB_DEBUG")
      message(FATAL_ERROR "blfx: vendors/zlib-ng still compiles with ZLIB_DEBUG (${_property}).")
    endif()
  endforeach()

  # zlib-ng turns warnings into errors on MSVC (/WX among its directory-wide
  # warning flags, copied to the target). A warning that a newer compiler
  # finds in zlib-ng's sources must not fail blfx's build, so the zlib-ng
  # target never treats warnings as errors: /WX, -WX, -Werror and
  # -Werror=<warning> are dropped from its options, and CMake's own
  # COMPILE_WARNING_AS_ERROR (set from CMAKE_COMPILE_WARNING_AS_ERROR) is off.
  get_target_property(_options zlib-ng COMPILE_OPTIONS)
  if(_options)
    list(FILTER _options EXCLUDE REGEX "^[-/]WX$|^-Werror(=|$)")
    set_target_properties(zlib-ng PROPERTIES COMPILE_OPTIONS "${_options}")
  endif()
  set_target_properties(zlib-ng PROPERTIES COMPILE_WARNING_AS_ERROR OFF)
  get_target_property(_values zlib-ng COMPILE_OPTIONS)
  if(_values MATCHES "(^|[;:>])[-/]WX($|[;>])|-Werror")
    message(FATAL_ERROR "blfx: vendors/zlib-ng still treats warnings as errors (${_values}).")
  endif()

  # Nothing of zlib-ng's own interface reaches an installed consumer: blfx
  # alone includes zlib-ng.h (in the build tree), and ZLIBNG_NATIVE_API is
  # read by no header.
  get_target_property(_includes zlib-ng INTERFACE_INCLUDE_DIRECTORIES)
  list(FILTER _includes EXCLUDE REGEX "^\\$<INSTALL_INTERFACE:")
  set_target_properties(zlib-ng PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${_includes}")
  set_property(TARGET zlib-ng PROPERTY INTERFACE_COMPILE_DEFINITIONS)
endfunction()
