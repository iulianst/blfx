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

// Calls the one exported function through the public header, so a shared build
// proves the export and a static build proves BLFX_API expands to nothing.
TEST(Skeleton, ExportProbe) { EXPECT_EQ(blfx_detail_export_probe(), 0); }
