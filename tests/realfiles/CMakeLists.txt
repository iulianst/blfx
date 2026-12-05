# The structure check over real logs (local only; the root CMakeLists.txt
# refuses it in CI). The directory is named at run time by the environment
# variable BLFX_REALFILE_DIR, never here: no path is recorded in the build.
#
# The target is not built by default even with BLFX_REALFILE_TESTS=ON (build
# it with --target blfx_realfile_tests), has no install rule and is never
# exported. It runs as one plain test: its output is its own count lines,
# so it is not discovered test by test. In a build with BLFX_REALFILE_TESTS=ON
# a plain ctest runs it (and it fails while BLFX_REALFILE_DIR is unset): skip
# it with ctest -LE realfile.
find_package(GTest CONFIG REQUIRED)

add_executable(blfx_realfile_tests realfile_test.cpp)
set_target_properties(blfx_realfile_tests PROPERTIES EXCLUDE_FROM_ALL ON)
target_link_libraries(blfx_realfile_tests PRIVATE blfx::blfx GTest::gtest)
blfx_set_warnings(blfx_realfile_tests)
# No sanitizers: the root CMakeLists.txt refuses BLFX_REALFILE_TESTS with
# BLFX_SANITIZE set.
# The check refuses a temporary directory inside these two trees, so that a
# copy of a real log is never written into the repository or the build.
target_compile_definitions(blfx_realfile_tests PRIVATE
  "BLFX_REALFILE_SOURCE_TREE=\"${PROJECT_SOURCE_DIR}\""
  "BLFX_REALFILE_BUILD_TREE=\"${PROJECT_BINARY_DIR}\"")

add_test(NAME blfx_realfile_tests COMMAND blfx_realfile_tests)
# No time limit (0): a directory of large logs may take longer than ctest's
# default.
set_tests_properties(blfx_realfile_tests PROPERTIES LABELS "realfile;heavy" TIMEOUT 0)
