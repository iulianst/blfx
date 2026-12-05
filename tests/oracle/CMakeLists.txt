# The differential test against a licensed library (local only; the root
# CMakeLists.txt refuses it in CI, with sanitizers, with a shared blfx and
# without the C interface). The library is named at run time by the
# environment variable BLFX_ORACLE_LIBRARY and loaded with LoadLibraryW or
# dlopen; nothing here links to it or includes its header.
#
# The target is not built by default even with BLFX_ORACLE_TESTS=ON (build it
# with --target blfx_oracle_tests), has no install rule and is never exported.
# Its tests are not discovered at build time, so building it runs nothing.
find_package(GTest CONFIG REQUIRED)

add_executable(blfx_oracle_tests
  oracle_test.cpp
  oracle_library.cpp
  ${PROJECT_SOURCE_DIR}/tests/support/oracle_inputs.cpp)
set_target_properties(blfx_oracle_tests PROPERTIES EXCLUDE_FROM_ALL ON)
target_include_directories(blfx_oracle_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
# blfx linked statically (the root refuses a shared one) and nothing
# exported from the executable, so the library's references cannot bind to
# blfx's functions of the same names.
target_link_libraries(blfx_oracle_tests PRIVATE blfx::blfx blfx_test_support GTest::gtest ${CMAKE_DL_LIBS})
blfx_set_warnings(blfx_oracle_tests)
if(WIN32)
  target_compile_definitions(blfx_oracle_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
if(MSVC)
  set_property(SOURCE ${PROJECT_SOURCE_DIR}/tests/support/oracle_inputs.cpp APPEND PROPERTY COMPILE_OPTIONS /bigobj)
endif()

add_test(NAME blfx_oracle_tests COMMAND blfx_oracle_tests)
set_tests_properties(blfx_oracle_tests PROPERTIES LABELS "oracle;heavy")
