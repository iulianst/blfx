// Built only when BLFX_SANITIZE includes "undefined": proves that an
// undefined-behaviour report ends the process, so it cannot leave a test green.
#include <gtest/gtest.h>

#include <climits>

namespace {
// volatile keeps the compiler from folding the overflow away.
volatile int g_lhs = INT_MAX;
volatile int g_rhs = 1;

void overflow_signed() {
  volatile int sum = g_lhs + g_rhs;
  static_cast<void>(sum);
}
}  // namespace

TEST(SanitizerSelfTest, UndefinedBehaviourEndsTheProcess) {
  EXPECT_DEATH(overflow_signed(), "signed integer overflow");
}
