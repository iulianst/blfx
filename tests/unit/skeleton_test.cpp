#include <blfx/blfx.hpp>

#include <gtest/gtest.h>

#include <string_view>

// The test target receives the project version from CMake; the configure-time
// version header must agree with it.
TEST(Skeleton, VersionMacrosMatchProject) {
  EXPECT_EQ(BLFX_VERSION_MAJOR, BLFX_TEST_PROJECT_VERSION_MAJOR);
  EXPECT_EQ(BLFX_VERSION_MINOR, BLFX_TEST_PROJECT_VERSION_MINOR);
  EXPECT_EQ(BLFX_VERSION_PATCH, BLFX_TEST_PROJECT_VERSION_PATCH);
  EXPECT_EQ(std::string_view{BLFX_VERSION_STRING}, std::string_view{BLFX_TEST_PROJECT_VERSION});
}
